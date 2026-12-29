// Host-side tests for the watch data layer (data.c) and the time picker
// resolution (ui_common.c). They simulate the exact call sequences the UI
// makes, plus a fake phone that applies messages like src/pkjs/index.js does.
//
// Run:  sh tests/run_tests.sh
#include <pebble.h>
#include "data.h"
#include "i18n.h"
#include "ui_common.h"

// ===========================================================================
// Mocks
// ===========================================================================
static time_t s_now;
time_t mock_time(time_t *t) { if (t) *t = s_now; return s_now; }
time_t time_start_of_today(void) {
  struct tm tm = *localtime(&s_now);
  tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return mktime(&tm);
}

// i18n stubs (i18n.c is not under test)
const char *tr(TextId id) { return "x"; }
const char *tr_weekday(int wday) { return "Day"; }
void i18n_set(LangSetting s) {}

// ---- persist: simple key/value store (survives a simulated app restart)
typedef struct { bool used; uint32_t key; uint8_t data[256]; size_t len; } Slot;
static Slot s_store[64];
static Slot *slot(uint32_t key, bool create) {
  for (int i = 0; i < 64; i++) if (s_store[i].used && s_store[i].key == key) return &s_store[i];
  if (!create) return NULL;
  for (int i = 0; i < 64; i++) if (!s_store[i].used) { s_store[i].used = true; s_store[i].key = key; return &s_store[i]; }
  abort();
}
bool persist_exists(uint32_t key) { return slot(key, false) != NULL; }
int persist_delete(uint32_t key) { Slot *s = slot(key, false); if (s) s->used = false; return 0; }
int persist_write_data(uint32_t key, const void *buf, size_t len) {
  if (len > PERSIST_DATA_MAX_LENGTH) { printf("persist write too big: %zu\n", len); abort(); }
  Slot *s = slot(key, true); memcpy(s->data, buf, len); s->len = len; return (int)len;
}
int persist_read_data(uint32_t key, void *buf, size_t len) {
  Slot *s = slot(key, false); if (!s) return -1;
  size_t n = s->len < len ? s->len : len; memcpy(buf, s->data, n); return (int)n;
}
int persist_write_int(uint32_t key, int32_t v) { return persist_write_data(key, &v, 4); }
int persist_write_bool(uint32_t key, bool v) { return persist_write_data(key, &v, 1); }
int persist_write_string(uint32_t key, const char *str) { return persist_write_data(key, str, strlen(str) + 1); }
int persist_read_string(uint32_t key, char *buf, size_t len) {
  int n = persist_read_data(key, buf, len);
  if (n < 0) { if (len) buf[0] = 0; return n; }
  buf[len - 1] = 0; return n;
}
int32_t persist_read_int(uint32_t key) { int32_t v = 0; persist_read_data(key, &v, 4); return v; }

// ---- AppMessage
static AppMessageInboxReceived s_inbox;
static AppMessageOutboxSent s_sent;
static AppMessageOutboxFailed s_failed;
static DictionaryIterator s_out;
static bool s_out_pending;
void app_message_register_inbox_received(AppMessageInboxReceived cb) { s_inbox = cb; }
void app_message_register_outbox_sent(AppMessageOutboxSent cb) { s_sent = cb; }
void app_message_register_outbox_failed(AppMessageOutboxFailed cb) { s_failed = cb; }
AppMessageResult app_message_open(uint32_t a, uint32_t b) { return APP_MSG_OK; }
AppMessageResult app_message_outbox_begin(DictionaryIterator **it) {
  if (s_out_pending) return APP_MSG_BUSY;
  memset(&s_out, 0, sizeof(s_out)); *it = &s_out; return APP_MSG_OK;
}
AppMessageResult app_message_outbox_send(void) { s_out_pending = true; return APP_MSG_OK; }
Tuple *dict_find(const DictionaryIterator *it, uint32_t key) {
  for (int i = 0; i < it->count; i++) if (it->tuples[i].key == key) return (Tuple *)&it->tuples[i];
  return NULL;
}
static Tuple *add_tuple(DictionaryIterator *it, uint32_t key, uint16_t len) {
  Tuple *t = &it->tuples[it->count++]; memset(t, 0, sizeof(*t)); t->key = key; t->length = len; return t;
}
int dict_write_uint8(DictionaryIterator *it, uint32_t key, uint8_t v) { add_tuple(it, key, 1)->value->uint8 = v; return 0; }
int dict_write_uint32(DictionaryIterator *it, uint32_t key, uint32_t v) { add_tuple(it, key, 4)->value->uint32 = v; return 0; }
static void dict_write_int32(DictionaryIterator *it, uint32_t key, int32_t v) { add_tuple(it, key, 4)->value->int32 = v; }
int dict_write_data(DictionaryIterator *it, uint32_t key, const uint8_t *d, uint16_t len) {
  memcpy(add_tuple(it, key, len)->value->data, d, len); return 0;
}
int dict_write_cstring(DictionaryIterator *it, uint32_t key, const char *str) {
  strcpy(add_tuple(it, key, strlen(str) + 1)->value->cstring, str); return 0;
}
AppTimer *app_timer_register(uint32_t ms, AppTimerCallback cb, void *ctx) { return (AppTimer *)1; }

// ===========================================================================
// Fake phone (mirrors the appmessage handler of src/pkjs/index.js)
// ===========================================================================
typedef struct { uint32_t id; int proj; time_t start, end; bool used; } PSess;
static PSess s_phone[256];
static struct { int proj; time_t start; uint32_t id; } s_phone_active;
static int s_phone_projects;          // projects stored on the phone
static int s_restore_requests;
static void phone_send_session(uint32_t id, int proj, time_t start, time_t end, int flags);
static void phone_send_active(int proj, time_t start, uint32_t id);

static uint32_t tget(DictionaryIterator *it, uint32_t key) {
  Tuple *t = dict_find(it, key); if (!t) return 0;
  return t->length == 1 ? t->value->uint8 : t->value->uint32;
}
static PSess *phone_find(uint32_t id, bool create) {
  for (int i = 0; i < 256; i++) if (s_phone[i].used && s_phone[i].id == id) return &s_phone[i];
  if (!create) return NULL;
  for (int i = 0; i < 256; i++) if (!s_phone[i].used) { s_phone[i].used = true; s_phone[i].id = id; return &s_phone[i]; }
  abort();
}
// Delivers the pending watch->phone message (if any). Returns false if none.
static bool deliver(void) {
  if (!s_out_pending) return false;
  DictionaryIterator *it = &s_out;
  int type = tget(it, MESSAGE_KEY_Type);
  if (type == 3) {
    uint32_t id = tget(it, MESSAGE_KEY_Id);
    if (tget(it, MESSAGE_KEY_Flags) & 2) { PSess *p = phone_find(id, false); if (p) p->used = false; }
    else {
      PSess *p = phone_find(id, true);
      p->proj = tget(it, MESSAGE_KEY_Proj); p->start = tget(it, MESSAGE_KEY_Start); p->end = tget(it, MESSAGE_KEY_End);
    }
  } else if (type == 4) {
    s_phone_active.proj = tget(it, MESSAGE_KEY_Proj);
    s_phone_active.start = tget(it, MESSAGE_KEY_Start);
    s_phone_active.id = tget(it, MESSAGE_KEY_Id);
  } else if (type == 2) {
    Tuple *t = dict_find(it, MESSAGE_KEY_ProjIds);
    if (!s_phone_projects && t) s_phone_projects = t->length;
  }
  s_out_pending = false;
  s_sent(it, NULL);
  if (type == 5) {
    // like sendRestore() in index.js: active timer, then today's/yesterday's sessions
    s_restore_requests++;
    int proj = s_phone_active.proj; time_t start = s_phone_active.start; uint32_t id = s_phone_active.id;
    phone_send_active(proj, start, id);
    for (int i = 0; i < 256; i++)
      if (s_phone[i].used && s_phone[i].end >= time_start_of_today() - SECONDS_PER_DAY)
        phone_send_session(s_phone[i].id, s_phone[i].proj, s_phone[i].start, s_phone[i].end, 0);
  }
  return true;
}
static void deliver_all(void) { int n = 0; while (deliver()) if (++n > 1000) abort(); }

static void phone_hello_flags(int flags) {
  DictionaryIterator it = {0};
  dict_write_int32(&it, MESSAGE_KEY_Type, 1);
  dict_write_int32(&it, MESSAGE_KEY_Flags, flags);
  s_inbox(&it, NULL);
}
static void phone_hello(void) { phone_hello_flags(0); }
static void phone_send_active(int proj, time_t start, uint32_t id) {
  DictionaryIterator it = {0};
  dict_write_int32(&it, MESSAGE_KEY_Type, 4);
  dict_write_int32(&it, MESSAGE_KEY_Proj, proj);
  dict_write_int32(&it, MESSAGE_KEY_Start, start);
  dict_write_int32(&it, MESSAGE_KEY_Id, id);
  s_inbox(&it, NULL);
}
static void phone_send_session(uint32_t id, int proj, time_t start, time_t end, int flags) {
  DictionaryIterator it = {0};
  dict_write_int32(&it, MESSAGE_KEY_Type, 3);
  dict_write_int32(&it, MESSAGE_KEY_Id, id);
  dict_write_int32(&it, MESSAGE_KEY_Proj, proj);
  dict_write_int32(&it, MESSAGE_KEY_Start, start);
  dict_write_int32(&it, MESSAGE_KEY_End, end);
  dict_write_int32(&it, MESSAGE_KEY_Flags, flags);
  s_inbox(&it, NULL);
}
static void phone_send_projects(void) {
  DictionaryIterator it = {0};
  dict_write_int32(&it, MESSAGE_KEY_Type, 2);
  Tuple *t = add_tuple(&it, MESSAGE_KEY_ProjIds, 3);
  t->value->data[0] = 1; t->value->data[1] = 2; t->value->data[2] = 200;
  t = add_tuple(&it, MESSAGE_KEY_ProjNames, 40);
  strcpy(t->value->cstring, "Alpha\nBeta\nA very very long project name");
  s_inbox(&it, NULL);
}

// ===========================================================================
// Test helpers
// ===========================================================================
static int s_fail, s_checks;
#define CHECK(cond, ...) do { s_checks++; if (!(cond)) { s_fail++; \
  printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static time_t at(int day, int hour, int min) {   // local time on 2026-11-<day>
  struct tm tm = { .tm_year = 126, .tm_mon = 10, .tm_mday = day, .tm_hour = hour, .tm_min = min, .tm_isdst = -1 };
  return mktime(&tm);
}
static char *hhmm(time_t t) {
  static char buf[8][24]; static int k; k = (k + 1) % 8;
  struct tm *tm = localtime(&t);
  snprintf(buf[k], 24, "%02d/%02d %02d:%02d", tm->tm_mday, tm->tm_mon + 1, tm->tm_hour, tm->tm_min);
  return buf[k];
}
static const Session *only_session(uint8_t proj) {
  const Session *list[80]; int n = data_recent_sessions(list, 80); const Session *found = NULL;
  for (int i = 0; i < n; i++) if (list[i]->proj == proj) { if (found) return NULL; found = list[i]; }
  return found;
}
static int count_sessions(void) { const Session *l[80]; return data_recent_sessions(l, 80); }

static void reset(void) {
  memset(s_store, 0, sizeof(s_store));
  memset(s_phone, 0, sizeof(s_phone));
  memset(&s_phone_active, 0, sizeof(s_phone_active));
  s_phone_projects = 0;
  s_restore_requests = 0;
  s_out_pending = false;
  data_init(NULL);
}
// Simulates uninstall + reinstall: the watch storage is wiped, the phone keeps its data
static void reinstall_watch(void) {
  memset(s_store, 0, sizeof(s_store));
  s_out_pending = false;
  s_restore_requests = 0;
  data_init(NULL);
}
// Verifies the phone has exactly the same sessions/active state as the watch
static void check_phone_matches_watch(const char *where) {
  const Session *list[80]; int n = data_recent_sessions(list, 80);
  int pn = 0; for (int i = 0; i < 256; i++) if (s_phone[i].used) pn++;
  CHECK(pn == n, "[%s] phone has %d sessions, watch %d", where, pn, n);
  for (int i = 0; i < n; i++) {
    PSess *p = phone_find(list[i]->id, false);
    CHECK(p && p->start == (time_t)list[i]->start && p->end == (time_t)list[i]->end && p->proj == list[i]->proj,
          "[%s] session %u differs on phone (watch %s-%s, phone %s-%s)", where, list[i]->id,
          hhmm(list[i]->start), hhmm(list[i]->end), p ? hhmm(p->start) : "-", p ? hhmm(p->end) : "-");
  }
  CHECK(s_phone_active.proj == data_active_proj(), "[%s] phone active proj %d, watch %d", where,
        s_phone_active.proj, data_active_proj());
  if (data_active_proj())
    CHECK(s_phone_active.start == data_active_start(), "[%s] phone active start %s, watch %s", where,
          hhmm(s_phone_active.start), hhmm(data_active_start()));
  CHECK(data_pending_count() == 0, "[%s] %d items still pending", where, data_pending_count());
}

// ===========================================================================
// Tests
// ===========================================================================
static void test_switch_and_stop(void) {
  printf("switch project / stop now\n");
  reset();
  s_now = at(9, 9, 0);  data_start(1);
  s_now = at(9, 10, 0); data_start(2);                   // switch X -> Y
  const Session *x = only_session(1);
  CHECK(x && x->start == at(9, 9, 0) && x->end == at(9, 10, 0), "X should be 09:00-10:00");
  CHECK(data_active_proj() == 2 && data_active_start() == at(9, 10, 0), "Y running since 10:00");
  s_now = at(9, 11, 30); data_stop_at(time(NULL));
  const Session *y = only_session(2);
  CHECK(y && y->start == at(9, 10, 0) && y->end == at(9, 11, 30), "Y should be 10:00-11:30");
  CHECK(data_active_proj() == 0, "nothing running");
  CHECK(data_today_seconds(0) == 2 * 3600 + 1800, "today total 2:30, got %d", data_today_seconds(0));
}

static void test_stopped_at(void) {
  printf("\"Stopped at...\" (forgot to stop)\n");
  reset();
  s_now = at(9, 9, 0); data_start(1);
  s_now = at(9, 18, 30);
  data_stop_at(ui_resolve_time(17, 45, time(NULL), true));
  const Session *x = only_session(1);
  CHECK(x && x->end == at(9, 17, 45), "should end 17:45, got %s", x ? hhmm(x->end) : "none");

  // Next morning: "stopped at 18:00" means yesterday 18:00
  reset();
  s_now = at(9, 9, 0); data_start(1);
  s_now = at(10, 8, 15);
  data_stop_at(ui_resolve_time(18, 0, time(NULL), true));
  x = only_session(1);
  CHECK(x && x->end == at(9, 18, 0), "should end yesterday 18:00, got %s", x ? hhmm(x->end) : "none");

  // Time before the start: must NOT lose the session
  reset();
  s_now = at(9, 9, 0); data_start(1);
  s_now = at(9, 12, 0);
  data_stop_at(ui_resolve_time(8, 30, time(NULL), true));
  x = only_session(1);
  CHECK(x != NULL, "session lost when stop time is before start");
}

static void test_edit_active_start(void) {
  printf("\"Edit start\" of the running timer\n");
  reset();
  s_now = at(9, 9, 0);  data_start(1);
  s_now = at(9, 10, 0); data_start(2);
  s_now = at(9, 11, 0);
  // Y actually started at 09:30: X must be shortened to 09:30
  time_t t = data_set_active_start(ui_resolve_time(9, 30, data_active_start(), false));
  CHECK(t == at(9, 9, 30) && data_active_start() == at(9, 9, 30), "Y should start 09:30, got %s", hhmm(t));
  const Session *x = only_session(1);
  CHECK(x && x->end == at(9, 9, 30), "X should end 09:30, got %s", x ? hhmm(x->end) : "none");
  // Moving it later leaves X alone (gap)
  t = data_set_active_start(ui_resolve_time(9, 45, data_active_start(), false));
  CHECK(t == at(9, 9, 45), "Y should start 09:45");
  x = only_session(1);
  CHECK(x && x->end == at(9, 9, 30), "X untouched");
  // Before X even started: clamped to X start + 1 min (returned value tells the UI)
  t = data_set_active_start(ui_resolve_time(8, 0, data_active_start(), false));
  CHECK(t == at(9, 9, 1), "clamped to 09:01, got %s", hhmm(t));
  // In the future: clamped to now
  t = data_set_active_start(ui_resolve_time(11, 30, data_active_start(), false));
  CHECK(t == at(9, 11, 0), "clamped to now 11:00, got %s", hhmm(t));
}

static void test_started_at(void) {
  printf("\"Started at...\" (forgot to switch)\n");
  reset();
  s_now = at(9, 9, 0); data_start(1);
  s_now = at(9, 12, 0);
  // Switched to project 2 at 11:15 but forgot to press: Started at 11:15
  data_start(2);
  data_set_active_start(ui_resolve_time(11, 15, time(NULL), true));
  const Session *x = only_session(1);
  CHECK(x && x->start == at(9, 9, 0) && x->end == at(9, 11, 15), "X 09:00-11:15, got %s-%s",
        x ? hhmm(x->start) : "-", x ? hhmm(x->end) : "-");
  CHECK(data_active_proj() == 2 && data_active_start() == at(9, 11, 15), "Y since 11:15");
  CHECK(data_today_seconds(0) == 3 * 3600, "today 3:00, got %d", data_today_seconds(0));

  // Nothing running, started at earlier time after a gap
  reset();
  s_now = at(9, 9, 0); data_start(1);
  s_now = at(9, 10, 0); data_stop_at(time(NULL));
  s_now = at(9, 14, 0); data_start(2);
  data_set_active_start(ui_resolve_time(13, 0, time(NULL), true));
  x = only_session(1);
  CHECK(x && x->end == at(9, 10, 0), "X untouched 10:00");
  CHECK(data_active_start() == at(9, 13, 0), "Y since 13:00");
}

static void test_edit_sessions(void) {
  printf("edit / delete recorded sessions\n");
  reset();
  s_now = at(9, 9, 0);  data_start(1);
  s_now = at(9, 10, 0); data_start(2);
  s_now = at(9, 12, 0); data_start(1);
  s_now = at(9, 13, 0); data_stop_at(time(NULL));
  const Session *list[10]; int n = data_recent_sessions(list, 10);
  CHECK(n == 3, "3 sessions");
  CHECK(list[0]->start > list[1]->start && list[1]->start > list[2]->start, "newest first");
  const Session *mid = list[1];  // project 2, 10:00-12:00
  uint32_t id = mid->id;
  // Edit end inside bounds
  data_session_set_end(id, ui_resolve_time(11, 30, mid->end, false));
  CHECK(mid->end == at(9, 11, 30), "end 11:30, got %s", hhmm(mid->end));
  // Edit end beyond the next session start: clamped to 12:00
  time_t r = data_session_set_end(id, ui_resolve_time(12, 30, mid->end, false));
  CHECK(r == at(9, 12, 0), "end clamped to 12:00, got %s", hhmm(r));
  // Edit start before the previous session end: clamped to 10:00
  r = data_session_set_start(id, ui_resolve_time(9, 30, mid->start, false));
  CHECK(r == at(9, 10, 0), "start clamped to 10:00, got %s", hhmm(r));
  r = data_session_set_start(id, ui_resolve_time(10, 20, mid->start, false));
  CHECK(r == at(9, 10, 20) && mid->start == at(9, 10, 20), "start 10:20");
  // Start after end -> clamped to end - 1 min
  r = data_session_set_start(id, ui_resolve_time(12, 0, mid->start, false));
  CHECK(r == at(9, 11, 59), "start clamped to 11:59, got %s", hhmm(r));
  data_session_delete(id);
  CHECK(count_sessions() == 2, "deleted");
  CHECK(data_session_by_id(id) != NULL, "tombstone kept until synced");
}

static void test_resolve(void) {
  printf("time picker resolution (TZ=%s)\n", getenv("TZ"));
  time_t ref = at(9, 1, 0);
  CHECK(ui_resolve_time(23, 0, ref, false) == at(8, 23, 0), "nearest 23:00 from 01:00 = yesterday");
  CHECK(ui_resolve_time(2, 0, ref, false) == at(9, 2, 0), "nearest 02:00 from 01:00 = today");
  CHECK(ui_resolve_time(1, 0, ref, true) == at(9, 1, 0), "past: same minute is today");
  CHECK(ui_resolve_time(1, 1, ref, true) == at(8, 1, 1), "past: one minute later is yesterday");
  ref = at(9, 22, 0);
  CHECK(ui_resolve_time(9, 0, ref, false) == at(10, 9, 0), "nearest 09:00 from 22:00 = tomorrow (11h)");
  CHECK(ui_resolve_time(11, 0, ref, false) == at(9, 11, 0), "nearest 11:00 from 22:00 = today (11h)");
  CHECK(ui_resolve_time(10, 0, ref, false) == at(9, 10, 0), "nearest 10:00 from 22:00 = today (exactly 12h)");
  CHECK(ui_resolve_time(9, 59, ref, false) == at(10, 9, 59) || ui_resolve_time(9, 59, ref, false) == at(9, 9, 59),
        "boundary");
}

static void test_sync(void) {
  printf("phone sync\n");
  reset();
  phone_hello(); deliver_all();
  phone_send_projects();
  CHECK(data_project_count() == 3, "3 projects");
  CHECK(data_project(2)->id == 200, "byte ids > 127 kept");
  CHECK(strlen(data_project(2)->name) == 23, "long name truncated to 23");
  CHECK(strcmp(data_project_name(2), "Beta") == 0, "name lookup");

  s_now = at(9, 9, 0);  data_start(1); deliver_all();
  s_now = at(9, 10, 0); data_start(2); deliver_all();
  check_phone_matches_watch("after switch");

  // "Started at" right after the switch, before the first message is delivered
  s_now = at(9, 12, 0);
  data_start(1);
  data_set_active_start(at(9, 11, 30));
  deliver_all();
  check_phone_matches_watch("started-at race");

  // Edit a session while it is being sent
  s_now = at(9, 13, 0);
  data_stop_at(time(NULL));
  deliver();  // active state delivered; the new session is now in flight
  const Session *s = only_session(1) ? NULL : NULL;
  const Session *list[10]; int n = data_recent_sessions(list, 10); (void)n; s = list[0];
  data_session_set_end(s->id, at(9, 12, 45));
  deliver_all();
  check_phone_matches_watch("edit during send");

  // Delete: tombstone removed after the phone got it
  data_session_delete(s->id);
  deliver_all();
  CHECK(data_session_by_id(s->id) == NULL, "tombstone purged");
  check_phone_matches_watch("after delete");

  // Phone-side edits reach the watch
  const Session *first = list[n - 1];
  uint32_t fid = first->id;
  phone_send_session(fid, 1, at(9, 9, 5), at(9, 9, 55), 0);
  CHECK(data_session_by_id(fid)->start == at(9, 9, 5), "phone edit applied");
  CHECK(data_pending_count() == 0, "phone edit not echoed back");
  phone_send_session(424242, 2, at(9, 7, 0), at(9, 8, 0), 0);
  CHECK(data_session_by_id(424242) != NULL, "phone-created session added");
  phone_send_session(424242, 0, 0, 0, 2);
  CHECK(data_session_by_id(424242) == NULL, "phone delete applied");
  phone_send_session(55, 1, at(1, 9, 0), at(1, 10, 0), 0);
  CHECK(data_session_by_id(55) == NULL, "old phone session not stored on the watch");
}

static void test_offline_and_restart(void) {
  printf("offline work, app restart, then sync\n");
  reset();
  s_now = at(9, 9, 0);  data_start(1);
  s_now = at(9, 10, 0); data_start(2);
  s_now = at(9, 11, 0); data_set_active_start(at(9, 10, 30));
  data_deinit();
  // app closed for hours, timer still counts
  s_now = at(9, 15, 0);
  data_init(NULL);
  CHECK(data_active_proj() == 2 && data_active_start() == at(9, 10, 30), "running timer restored");
  CHECK(data_today_seconds(2) == 4 * 3600 + 1800, "Y counted while closed: %d", data_today_seconds(2));
  CHECK(only_session(1) && only_session(1)->end == at(9, 10, 0), "X restored (Y moved later leaves a gap)");
  phone_hello(); deliver_all();
  check_phone_matches_watch("after reconnect");
}

static void test_many_sessions(void) {
  printf("storage limit (%d sessions on the watch)\n", MAX_SESSIONS);
  reset();
  phone_hello(); deliver_all();
  s_now = at(1, 8, 0);
  for (int i = 0; i < 200; i++) {
    data_start(1 + i % 3);
    s_now += 1800;
    deliver_all();
  }
  data_stop_at(time(NULL)); deliver_all();
  CHECK(count_sessions() == MAX_SESSIONS, "keeps the newest %d, has %d", MAX_SESSIONS, count_sessions());
  int pn = 0; for (int i = 0; i < 256; i++) if (s_phone[i].used) pn++;
  CHECK(pn == 200, "phone has all 200, has %d", pn);
  // offline: unsynced sessions are never evicted in favour of synced ones
  s_phone_active.proj = 0;
  memset(s_phone, 0, sizeof(s_phone));
  reset();
  s_now = at(1, 8, 0);
  for (int i = 0; i < 100; i++) { data_start(1); s_now += 600; }
  CHECK(count_sessions() == MAX_SESSIONS, "offline overflow keeps %d", MAX_SESSIONS);
}

static void test_reinstall(void) {
  printf("app deleted and reinstalled on the watch\n");
  reset();
  phone_hello(); deliver_all(); phone_send_projects();
  s_now = at(9, 9, 0);  data_start(1);
  s_now = at(9, 11, 0); data_start(2); deliver_all();
  s_now = at(9, 11, 30);
  reinstall_watch();
  CHECK(data_active_proj() == 0 && count_sessions() == 0, "watch storage wiped");
  phone_hello(); phone_send_projects(); deliver_all();
  CHECK(s_restore_requests == 1, "watch asked the phone to restore (%d)", s_restore_requests);
  CHECK(data_active_proj() == 2 && data_active_start() == at(9, 11, 0), "running timer restored");
  CHECK(count_sessions() == 1 && only_session(1) && only_session(1)->end == at(9, 11, 0), "today's session restored");
  CHECK(data_today_seconds(0) == 2 * 3600 + 1800, "today total restored: %d", data_today_seconds(0));
  check_phone_matches_watch("after restore");
  // later launches: no restore again
  data_deinit(); data_init(NULL);
  phone_hello(); deliver_all();
  CHECK(s_restore_requests == 1, "restore only once");

  printf("reinstalled and a new timer started before the phone connected\n");
  reset();
  phone_hello(); deliver_all(); phone_send_projects();
  s_now = at(9, 9, 0); data_start(1); deliver_all();
  s_now = at(9, 12, 0);
  reinstall_watch();
  phone_send_projects();
  data_start(3);                 // offline, phone not connected yet
  s_now = at(9, 12, 10);
  phone_hello(); deliver_all();
  const Session *x = only_session(1);
  CHECK(x && x->start == at(9, 9, 0) && x->end == at(9, 12, 0), "old timer closed when the new one started");
  CHECK(data_active_proj() == 3 && data_active_start() == at(9, 12, 0), "new timer kept");
  check_phone_matches_watch("restore with new timer");
}

static void test_phone_lost_data(void) {
  printf("phone lost its data, watch still has it\n");
  reset();
  phone_hello(); deliver_all(); phone_send_projects();
  s_now = at(9, 9, 0);  data_start(1);
  s_now = at(9, 10, 0); data_start(2); deliver_all();
  memset(s_phone, 0, sizeof(s_phone)); memset(&s_phone_active, 0, sizeof(s_phone_active));
  s_phone_projects = 0;
  phone_hello_flags(1); deliver_all();
  CHECK(data_project_count() == 3, "watch projects not erased");
  CHECK(s_phone_projects == 3, "phone got the projects back (%d)", s_phone_projects);
  check_phone_matches_watch("phone recovered");
}

static void phone_send_projects_with_rates(int32_t month_secs, int32_t month_cents, time_t month_day) {
  DictionaryIterator it = {0};
  dict_write_int32(&it, MESSAGE_KEY_Type, 2);
  Tuple *t = add_tuple(&it, MESSAGE_KEY_ProjIds, 2);
  t->value->data[0] = 1; t->value->data[1] = 2;
  t = add_tuple(&it, MESSAGE_KEY_ProjNames, 20);
  strcpy(t->value->cstring, "Alpha\nBeta");
  int32_t rates[2] = { 5000, 8000 };   // 50.00 and 80.00 per hour
  t = add_tuple(&it, MESSAGE_KEY_ProjRates, 8);
  memcpy(t->value->data, rates, 8);    // little endian, like the phone sends
  t = add_tuple(&it, MESSAGE_KEY_Currency, 4);
  strcpy(t->value->cstring, "EUR");
  dict_write_int32(&it, MESSAGE_KEY_MonthSecs, month_secs);
  dict_write_int32(&it, MESSAGE_KEY_MonthCents, month_cents);
  dict_write_int32(&it, MESSAGE_KEY_MonthDay, month_day);
  s_inbox(&it, NULL);
}

static void test_summary_totals(void) {
  printf("summary totals (today / month, hours and amounts)\n");
  reset();
  s_now = at(9, 9, 0);
  // Phone: 10 h worth 600.00 before today
  phone_send_projects_with_rates(10 * 3600, 60000, at(9, 0, 0));
  CHECK(data_project_rate(2) == 8000 && strcmp(data_currency(), "EUR") == 0, "rates and currency stored");
  data_start(1);
  s_now = at(9, 10, 30); data_start(2);    // 1.5 h Alpha = 75.00
  s_now = at(9, 11, 0);                    // 0.5 h Beta running = 40.00
  int32_t ts, tc, ms, mc;
  data_totals(&ts, &tc, &ms, &mc);
  CHECK(ts == 2 * 3600 && tc == 11500, "today 2:00 = 115.00 (%d s, %d c)", ts, tc);
  CHECK(ms == 12 * 3600 && mc == 71500, "month 12:00 = 715.00 (%d s, %d c)", ms, mc);
  // Next day, the phone has not updated its base yet: yesterday comes from the watch
  s_now = at(10, 9, 0);
  data_stop_at(at(9, 12, 0));
  data_totals(&ts, &tc, &ms, &mc);
  CHECK(ts == 0, "new day starts at zero");
  CHECK(ms == 13 * 3600 && mc == 79500, "month keeps yesterday: 10h + 3h, 600 + 75 + 120 (%d s, %d c)", ms, mc);
  // Next month: the old base is ignored
  s_now = at(30, 23, 0);
  phone_send_projects_with_rates(100 * 3600, 500000, at(30, 0, 0));
  s_now = at(30, 23, 0) + 2 * 3600;        // Dec 1st, 01:00
  data_totals(&ts, &tc, &ms, &mc);
  CHECK(ms == 0 && mc == 0, "new month starts at zero (%d)", ms);
}

static void test_create_session(void) {
  printf("create a session by hand\n");
  reset();
  phone_hello(); deliver_all(); phone_send_projects();
  s_now = at(9, 9, 0);  data_start(1);
  s_now = at(9, 10, 0); data_stop_at(time(NULL));
  s_now = at(9, 15, 0); data_start(2);
  s_now = at(9, 16, 0);
  CHECK(data_add_session(3, at(9, 11, 0), at(9, 12, 30)), "free slot accepted");
  CHECK(!data_add_session(3, at(9, 9, 30), at(9, 11, 30)), "overlap with a session refused");
  CHECK(!data_add_session(3, at(9, 14, 0), at(9, 15, 30)), "overlap with the running timer refused");
  CHECK(!data_add_session(3, at(9, 13, 0), at(9, 13, 0)), "empty session refused");
  CHECK(data_add_session(3, at(9, 12, 30), at(9, 13, 0)), "touching sessions are fine");
  CHECK(data_today_seconds(3) == 2 * 3600, "today on project 3: %d", data_today_seconds(3));
  deliver_all();
  check_phone_matches_watch("manual sessions synced");
}

static time_t date(int y, int mon, int day, int hour) {   // any local date
  struct tm tm = { .tm_year = y - 1900, .tm_mon = mon - 1, .tm_mday = day, .tm_hour = hour, .tm_isdst = -1 };
  return mktime(&tm);
}

static void phone_send_opts(int32_t opts, int32_t month_secs, int32_t month_cents, time_t month_day) {
  DictionaryIterator it = {0};
  dict_write_int32(&it, MESSAGE_KEY_Type, 2);
  Tuple *t = add_tuple(&it, MESSAGE_KEY_ProjIds, 2);
  t->value->data[0] = 1; t->value->data[1] = 2;
  t = add_tuple(&it, MESSAGE_KEY_ProjNames, 20);
  strcpy(t->value->cstring, "Alpha\nBeta");
  int32_t rates[2] = { 5000, 8000 };
  t = add_tuple(&it, MESSAGE_KEY_ProjRates, 8);
  memcpy(t->value->data, rates, 8);
  dict_write_int32(&it, MESSAGE_KEY_Opts, opts);
  dict_write_int32(&it, MESSAGE_KEY_MonthSecs, month_secs);
  dict_write_int32(&it, MESSAGE_KEY_MonthCents, month_cents);
  dict_write_int32(&it, MESSAGE_KEY_MonthDay, month_day);
  s_inbox(&it, NULL);
}

static void test_billing_period(void) {
  printf("billing period starting on a chosen day\n");
  reset();
  s_now = date(2026, 11, 9, 10);
  CHECK(data_period_day() == 1 && data_period_start() == date(2026, 11, 1, 0), "default: calendar month");
  phone_send_opts(15 << 8, 0, 0, 0);
  CHECK(data_period_day() == 15, "period day 15 received");
  CHECK(data_period_start() == date(2026, 10, 15, 0), "Nov 9 -> period from Oct 15");
  s_now = date(2026, 11, 15, 0) + 60;
  CHECK(data_period_start() == date(2026, 11, 15, 0), "Nov 15 -> new period starts");
  s_now = date(2026, 11, 14, 23);
  CHECK(data_period_start() == date(2026, 10, 15, 0), "Nov 14 still in the old period");
  s_now = date(2027, 1, 5, 9);
  CHECK(data_period_start() == date(2026, 12, 15, 0), "Jan 5 -> Dec 15 of the year before");
  phone_send_opts(28 << 8, 0, 0, 0);
  s_now = date(2026, 3, 10, 9);
  CHECK(data_period_start() == date(2026, 2, 28, 0), "day 28 across February");
  s_now = date(2026, 3, 31, 9);
  CHECK(data_period_start() == date(2026, 3, 28, 0), "day 28 at the end of March");
  phone_send_opts(1 | (15 << 8), 0, 0, 0);
  CHECK(!data_confirm_enabled() && data_period_day() == 15, "options bits independent");

  // Totals: phone base covers Oct 15 .. Nov 8; the watch adds Nov 9
  s_now = date(2026, 11, 9, 9);
  phone_send_opts(15 << 8, 20 * 3600, 100000, date(2026, 11, 9, 0));
  data_start(1);
  s_now = date(2026, 11, 9, 11);
  int32_t ts, tc, ms, mc;
  data_totals(&ts, &tc, &ms, &mc);
  CHECK(ms == 22 * 3600 && mc == 110000, "period total 22h / 1100.00 (%d, %d)", ms, mc);
  // New period: the old base no longer counts
  data_stop_at(time(NULL));
  s_now = date(2026, 11, 15, 10);
  data_totals(&ts, &tc, &ms, &mc);
  CHECK(ms == 0, "new period starts from zero (%d)", ms);
}

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  test_resolve();
  test_switch_and_stop();
  test_stopped_at();
  test_edit_active_start();
  test_started_at();
  test_edit_sessions();
  test_sync();
  test_offline_and_restart();
  test_many_sessions();
  test_reinstall();
  test_phone_lost_data();
  test_summary_totals();
  test_create_session();
  test_billing_period();
  printf("\n%d checks, %d failed\n", s_checks, s_fail);
  return s_fail ? 1 : 0;
}
