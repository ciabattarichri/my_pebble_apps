#include "data.h"
#include "i18n.h"

// ---------------------------------------------------------------------------
// Persistent storage layout
// ---------------------------------------------------------------------------
#define P_VERSION     1
#define P_ACTIVE      2
#define P_PROJ_COUNT  3
#define P_SESS_COUNT  4
// key 5 is used by i18n.c (language)
#define P_RESTORE     6    // present = fresh install, ask the phone to restore state
#define P_OPTS        7    // option bits from the phone (OPT_*)
#define OPT_NO_CONFIRM 1   // start/switch without asking
#define P_PROJ_BASE   10   // 10 .. 10+MAX_PROJECTS-1
#define P_RATES       22   // int32 cents per hour, aligned with s_projects
#define P_CURRENCY    23
#define P_MONTH       24   // MonthBase: month total up to a day, from the phone
#define P_SESS_BASE   30   // 30 .. 30+chunks-1

#define DATA_VERSION 1
#define SESS_PER_CHUNK (PERSIST_DATA_MAX_LENGTH / sizeof(Session))
#define SESS_CHUNKS ((MAX_SESSIONS + SESS_PER_CHUNK - 1) / SESS_PER_CHUNK)

// AppMessage types (key "Type")
#define MSG_HELLO    1  // phone -> watch: phone is ready
#define MSG_PROJECTS 2  // phone -> watch: project list
#define MSG_SESSION  3  // both ways: session upsert / delete
#define MSG_ACTIVE   4  // watch -> phone: running timer state
                        // phone -> watch: running timer to restore (after MSG_RESTORE)
#define MSG_RESTORE  5  // watch -> phone: "I was just (re)installed, send me my state"

// MSG_HELLO flags
#define HELLO_PHONE_EMPTY 1  // the phone lost its data: send it what the watch has

typedef enum { SEND_ACTIVE, SEND_SESSION, SEND_RESTORE, SEND_PROJECTS } SendKind;

typedef struct __attribute__((packed)) {
  uint8_t proj;
  uint32_t start;
  uint32_t id;
  uint8_t dirty;
} ActiveState;

static Project s_projects[MAX_PROJECTS];
static int32_t s_rates[MAX_PROJECTS];      // cents per hour (0 = unknown)
static char s_currency[8];

// The watch keeps only recent sessions, so the month total comes from the
// phone: hours/amount of the month before `day` (a local midnight). The watch
// adds what happened since then from its own sessions.
typedef struct __attribute__((packed)) {
  int32_t secs;
  int32_t cents;
  int32_t day;
} MonthBase;
static MonthBase s_month;
static int s_project_count;
static Session s_sessions[MAX_SESSIONS];
static int s_session_count;
static ActiveState s_active;
static DataChangedCallback s_on_change;

static bool s_phone_ready;
static bool s_sending;
static SendKind s_sending_kind;
static uint32_t s_sending_id;      // session being sent (SEND_SESSION)
static bool s_need_restore;        // fresh install: waiting for the phone's state
static bool s_restore_sent;
static bool s_upload_projects;     // phone lost its data: send it our project list
static bool s_send_stale;          // item changed again while its message was in flight
static int s_send_failures;
static AppTimer *s_retry_timer;

static void sync_next(void);

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------
static void save_projects(void) {
  persist_write_int(P_PROJ_COUNT, s_project_count);
  for (int i = 0; i < s_project_count; i++) {
    persist_write_data(P_PROJ_BASE + i, &s_projects[i], sizeof(Project));
  }
}

static void save_active(void) {
  persist_write_data(P_ACTIVE, &s_active, sizeof(s_active));
}

static void save_sessions(void) {
  persist_write_int(P_SESS_COUNT, s_session_count);
  for (int c = 0; c < (int)SESS_CHUNKS; c++) {
    int first = c * SESS_PER_CHUNK;
    if (first >= s_session_count) {
      if (persist_exists(P_SESS_BASE + c)) persist_delete(P_SESS_BASE + c);
      continue;
    }
    int n = s_session_count - first;
    if (n > (int)SESS_PER_CHUNK) n = SESS_PER_CHUNK;
    persist_write_data(P_SESS_BASE + c, &s_sessions[first], n * sizeof(Session));
  }
}

static void load_all(void) {
  if (persist_read_int(P_VERSION) != DATA_VERSION) {
    // Fresh install (or reinstall: uninstalling deletes the app's storage).
    // The phone keeps the history: ask it to restore the running timer etc.
    persist_write_int(P_VERSION, DATA_VERSION);
    persist_write_bool(P_RESTORE, true);
    s_need_restore = true;
    return;
  }
  s_need_restore = persist_exists(P_RESTORE);
  persist_read_data(P_RATES, s_rates, sizeof(s_rates));
  persist_read_string(P_CURRENCY, s_currency, sizeof(s_currency));
  persist_read_data(P_MONTH, &s_month, sizeof(s_month));
  s_project_count = persist_read_int(P_PROJ_COUNT);
  if (s_project_count > MAX_PROJECTS) s_project_count = MAX_PROJECTS;
  for (int i = 0; i < s_project_count; i++) {
    persist_read_data(P_PROJ_BASE + i, &s_projects[i], sizeof(Project));
  }
  if (persist_exists(P_ACTIVE)) {
    persist_read_data(P_ACTIVE, &s_active, sizeof(s_active));
  }
  s_session_count = persist_read_int(P_SESS_COUNT);
  if (s_session_count > MAX_SESSIONS) s_session_count = MAX_SESSIONS;
  for (int c = 0; c < (int)SESS_CHUNKS; c++) {
    int first = c * SESS_PER_CHUNK;
    if (first >= s_session_count) break;
    int n = s_session_count - first;
    if (n > (int)SESS_PER_CHUNK) n = SESS_PER_CHUNK;
    persist_read_data(P_SESS_BASE + c, &s_sessions[first], n * sizeof(Session));
  }
}

static void changed(void) {
  if (s_on_change) s_on_change();
}

// Mark data as "to be sent to the phone". If that same item is being sent
// right now, the message in flight is outdated: keep it dirty after delivery.
static void touch_session(Session *s) {
  s->flags |= SF_DIRTY;
  if (s_sending && s_sending_kind == SEND_SESSION && s_sending_id == s->id) s_send_stale = true;
}

static void touch_active(void) {
  s_active.dirty = 1;
  if (s_sending && s_sending_kind == SEND_ACTIVE) s_send_stale = true;
}

// ---------------------------------------------------------------------------
// Sessions helpers
// ---------------------------------------------------------------------------
static int find_session(uint32_t id) {
  for (int i = 0; i < s_session_count; i++) {
    if (s_sessions[i].id == id) return i;
  }
  return -1;
}

static void remove_at(int idx) {
  for (int i = idx; i < s_session_count - 1; i++) s_sessions[i] = s_sessions[i + 1];
  s_session_count--;
}

static bool id_in_use(uint32_t id) {
  return find_session(id) >= 0 || (s_active.proj && s_active.id == id);
}

static uint32_t new_id(void) {
  uint32_t id = (uint32_t)time(NULL);
  while (id_in_use(id)) id++;
  return id;
}

// Returns a free slot, evicting the oldest already-synced session if full.
static Session *alloc_session(void) {
  if (s_session_count >= MAX_SESSIONS) {
    int victim = -1;
    for (int pass = 0; pass < 2 && victim < 0; pass++) {
      for (int i = 0; i < s_session_count; i++) {
        if (pass == 0 && (s_sessions[i].flags & SF_DIRTY)) continue;
        if (victim < 0 || s_sessions[i].start < s_sessions[victim].start) victim = i;
      }
    }
    remove_at(victim);
  }
  Session *s = &s_sessions[s_session_count++];
  memset(s, 0, sizeof(*s));
  return s;
}

static void add_session(uint32_t id, uint8_t proj, time_t start, time_t end) {
  if (end <= start) return;
  Session *s = alloc_session();
  s->id = id;
  s->proj = proj;
  s->start = start;
  s->end = end;
  s->flags = SF_DIRTY;
}

// Latest end among recorded sessions that start before `before` (excluding `skip_id`)
static time_t prev_end(time_t before, uint32_t skip_id) {
  time_t best = 0;
  for (int i = 0; i < s_session_count; i++) {
    Session *s = &s_sessions[i];
    if (s->flags & SF_DELETED || s->id == skip_id) continue;
    if ((time_t)s->start < before && (time_t)s->end > best) best = s->end;
  }
  return best;
}

// Earliest start among recorded sessions that start after `after` (excluding `skip_id`)
static time_t next_start(time_t after, uint32_t skip_id) {
  time_t best = 0;
  for (int i = 0; i < s_session_count; i++) {
    Session *s = &s_sessions[i];
    if (s->flags & SF_DELETED || s->id == skip_id) continue;
    if ((time_t)s->start > after && (best == 0 || (time_t)s->start < best)) best = s->start;
  }
  return best;
}

static void persist_and_sync(void) {
  save_sessions();
  save_active();
  sync_next();
  changed();
}

// ---------------------------------------------------------------------------
// Projects
// ---------------------------------------------------------------------------
int data_project_count(void) { return s_project_count; }

const Project *data_project(int index) {
  return (index >= 0 && index < s_project_count) ? &s_projects[index] : NULL;
}

const char *data_project_name(uint8_t proj_id) {
  for (int i = 0; i < s_project_count; i++) {
    if (s_projects[i].id == proj_id) return s_projects[i].name;
  }
  return tr(T_REMOVED);
}

// ---------------------------------------------------------------------------
// Active timer
// ---------------------------------------------------------------------------
uint8_t data_active_proj(void) { return s_active.proj; }
time_t data_active_start(void) { return s_active.start; }

time_t data_stop_at(time_t end) {
  if (!s_active.proj) return 0;
  time_t now = time(NULL);
  // A stop time before the start would drop the whole session: keep at least 1 minute
  if (end < (time_t)s_active.start + 60) end = s_active.start + 60;
  if (end > now) end = now;
  add_session(s_active.id, s_active.proj, s_active.start, end);
  s_active.proj = 0;
  touch_active();
  persist_and_sync();
  return end;
}

void data_start(uint8_t proj_id) {
  time_t now = time(NULL);
  if (s_active.proj) {
    add_session(s_active.id, s_active.proj, s_active.start, now);
  }
  s_active.proj = proj_id;
  s_active.start = now;
  s_active.id = new_id();
  touch_active();
  persist_and_sync();
}

void data_cancel_active(void) {
  s_active.proj = 0;
  touch_active();
  persist_and_sync();
}

time_t data_active_min_start(void) {
  // The running timer may overlap the previous session: in that case the
  // previous one gets shortened, but never below its own start (+1 min).
  time_t min = 0;
  for (int i = 0; i < s_session_count; i++) {
    Session *s = &s_sessions[i];
    if (s->flags & SF_DELETED) continue;
    if ((time_t)s->start + 60 > min) min = s->start + 60;
  }
  return min;
}

time_t data_set_active_start(time_t start) {
  if (!s_active.proj) return 0;
  time_t now = time(NULL);
  time_t min = data_active_min_start();
  if (start < min) start = min;
  if (start > now) start = now;
  // Shorten the previous session if it now overlaps
  for (int i = 0; i < s_session_count; i++) {
    Session *s = &s_sessions[i];
    if (s->flags & SF_DELETED) continue;
    if ((time_t)s->end > start) {
      s->end = start;
      touch_session(s);
    }
  }
  s_active.start = start;
  touch_active();
  persist_and_sync();
  return start;
}

// ---------------------------------------------------------------------------
// Recorded sessions
// ---------------------------------------------------------------------------
int data_recent_sessions(const Session **out, int max) {
  int n = 0;
  for (int i = 0; i < s_session_count; i++) {
    if (s_sessions[i].flags & SF_DELETED) continue;
    // insertion sort, newest first
    int j = n < max ? n : max - 1;
    if (n >= max && s_sessions[i].start <= out[max - 1]->start) continue;
    while (j > 0 && out[j - 1]->start < s_sessions[i].start) {
      out[j] = out[j - 1];
      j--;
    }
    out[j] = &s_sessions[i];
    if (n < max) n++;
  }
  return n;
}

const Session *data_session_by_id(uint32_t id) {
  int i = find_session(id);
  return i >= 0 ? &s_sessions[i] : NULL;
}

void data_session_bounds(uint32_t id, time_t *min_start, time_t *max_end) {
  int i = find_session(id);
  if (i < 0) return;
  Session *s = &s_sessions[i];
  *min_start = prev_end(s->start, id);
  time_t limit = next_start(s->start, id);
  if (s_active.proj && (limit == 0 || (time_t)s_active.start < limit)) limit = s_active.start;
  if (limit == 0) limit = time(NULL);
  *max_end = limit;
}

time_t data_session_set_start(uint32_t id, time_t start) {
  int i = find_session(id);
  if (i < 0) return 0;
  Session *s = &s_sessions[i];
  time_t min, max;
  data_session_bounds(id, &min, &max);
  if (start < min) start = min;
  if (start > (time_t)s->end - 60) start = s->end - 60;
  s->start = start;
  touch_session(s);
  persist_and_sync();
  return start;
}

time_t data_session_set_end(uint32_t id, time_t end) {
  int i = find_session(id);
  if (i < 0) return 0;
  Session *s = &s_sessions[i];
  time_t min, max;
  data_session_bounds(id, &min, &max);
  if (end > max) end = max;
  if (end < (time_t)s->start + 60) end = s->start + 60;
  s->end = end;
  touch_session(s);
  persist_and_sync();
  return end;
}

void data_session_delete(uint32_t id) {
  int i = find_session(id);
  if (i < 0) return;
  s_sessions[i].flags |= SF_DELETED;
  touch_session(&s_sessions[i]);
  persist_and_sync();
}

static int32_t overlap(time_t a0, time_t a1, time_t b0, time_t b1) {
  time_t s = a0 > b0 ? a0 : b0;
  time_t e = a1 < b1 ? a1 : b1;
  return e > s ? (int32_t)(e - s) : 0;
}

int32_t data_today_seconds(uint8_t proj_id) {
  time_t now = time(NULL);
  time_t day0 = time_start_of_today();
  int32_t total = 0;
  for (int i = 0; i < s_session_count; i++) {
    Session *s = &s_sessions[i];
    if (s->flags & SF_DELETED) continue;
    if (proj_id && s->proj != proj_id) continue;
    total += overlap(s->start, s->end, day0, now);
  }
  if (s_active.proj && (!proj_id || s_active.proj == proj_id)) {
    total += overlap(s_active.start, now, day0, now);
  }
  return total;
}

static int32_t rate_of(uint8_t proj_id) {
  for (int i = 0; i < s_project_count; i++) {
    if (s_projects[i].id == proj_id) return s_rates[i];
  }
  return 0;
}

int32_t data_project_rate(uint8_t proj_id) { return rate_of(proj_id); }
const char *data_currency(void) { return s_currency[0] ? s_currency : "\xe2\x82\xac"; }

bool data_have_rates(void) {
  for (int i = 0; i < s_project_count; i++) if (s_rates[i]) return true;
  return false;
}

// Seconds and cents worked in [from, now), from the watch's own data
static void local_totals(time_t from, int32_t *secs, int32_t *cents) {
  time_t now = time(NULL);
  int64_t c = 0;
  int32_t t = 0;
  for (int i = 0; i < s_session_count; i++) {
    Session *s = &s_sessions[i];
    if (s->flags & SF_DELETED) continue;
    int32_t o = overlap(s->start, s->end, from, now);
    t += o;
    c += (int64_t)o * rate_of(s->proj);
  }
  if (s_active.proj) {
    int32_t o = overlap(s_active.start, now, from, now);
    t += o;
    c += (int64_t)o * rate_of(s_active.proj);
  }
  *secs = t;
  *cents = (int32_t)(c / 3600);
}

void data_totals(int32_t *today_secs, int32_t *today_cents, int32_t *month_secs, int32_t *month_cents) {
  time_t day0 = time_start_of_today();
  local_totals(day0, today_secs, today_cents);
  time_t month0 = data_period_start();
  int32_t base_secs = 0, base_cents = 0;
  time_t from = month0;
  if (s_month.day >= month0 && s_month.day <= day0 + SECONDS_PER_DAY) {
    // Phone total covers [month0, s_month.day): add the rest from the watch
    base_secs = s_month.secs;
    base_cents = s_month.cents;
    from = s_month.day;
  }
  int32_t ls, lc;
  local_totals(from, &ls, &lc);
  *month_secs = base_secs + ls;
  *month_cents = base_cents + lc;
}

bool data_add_session(uint8_t proj, time_t start, time_t end) {
  time_t now = time(NULL);
  if (end > now) end = now;
  if (end - start < 60) return false;
  // Refuse overlaps: they would count the same time twice
  for (int i = 0; i < s_session_count; i++) {
    Session *s = &s_sessions[i];
    if (s->flags & SF_DELETED) continue;
    if (overlap(s->start, s->end, start, end) > 0) return false;
  }
  if (s_active.proj && overlap(s_active.start, now, start, end) > 0) return false;
  add_session(new_id(), proj, start, end);
  persist_and_sync();
  return true;
}

// ---------------------------------------------------------------------------
// Phone sync
// ---------------------------------------------------------------------------
bool data_phone_connected(void) { return s_phone_ready; }

int data_period_day(void) {
  int d = (persist_read_int(P_OPTS) >> 8) & 0xFF;
  return d < 1 ? 1 : (d > 28 ? 28 : d);
}

// Local midnight of the day containing t + 12h. Day arithmetic in whole
// days can be one hour off across a daylight saving change: this snaps the
// result back to the right midnight.
static time_t snap_midnight(time_t t) {
  t += 12 * 3600;
  struct tm *tm = localtime(&t);
  time_t m = t - (tm->tm_hour * 3600 + tm->tm_min * 60 + tm->tm_sec);
  // On the day the clock changes, the day is 23 or 25 hours long
  int h = localtime(&m)->tm_hour;
  if (h == 23) m += 3600;
  else if (h == 1) m -= 3600;
  return m;
}

time_t data_period_start(void) {
  time_t day0 = time_start_of_today();
  int first = data_period_day();
  int mday = localtime(&day0)->tm_mday;
  if (mday >= first) return snap_midnight(day0 - (mday - first) * SECONDS_PER_DAY);
  // Started in the previous month: go back to its last day, then to `first`
  time_t last_prev = snap_midnight(day0 - mday * SECONDS_PER_DAY);
  int prev_days = localtime(&last_prev)->tm_mday;
  return snap_midnight(last_prev - (prev_days - first) * SECONDS_PER_DAY);
}

bool data_confirm_enabled(void) {
  return !(persist_read_int(P_OPTS) & OPT_NO_CONFIRM);
}

int data_pending_count(void) {
  int n = s_active.dirty ? 1 : 0;
  for (int i = 0; i < s_session_count; i++) {
    if (s_sessions[i].flags & SF_DIRTY) n++;
  }
  return n;
}

static void retry_cb(void *ctx) {
  s_retry_timer = NULL;
  sync_next();
}

static void sync_next(void) {
  if (!s_phone_ready || s_sending) return;

  DictionaryIterator *it;
  if (s_need_restore && !s_restore_sent) {
    // Must go first: the phone answers with the timer it knew about
    if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
    dict_write_uint8(it, MESSAGE_KEY_Type, MSG_RESTORE);
    s_sending_kind = SEND_RESTORE;
  } else if (s_upload_projects) {
    if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
    dict_write_uint8(it, MESSAGE_KEY_Type, MSG_PROJECTS);
    uint8_t ids[MAX_PROJECTS];
    char names[MAX_PROJECTS * PROJ_NAME_LEN + 1];
    names[0] = 0;
    for (int i = 0; i < s_project_count; i++) {
      ids[i] = s_projects[i].id;
      if (i) strcat(names, "\n");
      strcat(names, s_projects[i].name);
    }
    dict_write_data(it, MESSAGE_KEY_ProjIds, ids, s_project_count);
    dict_write_cstring(it, MESSAGE_KEY_ProjNames, names);
    s_sending_kind = SEND_PROJECTS;
  } else if (s_active.dirty) {
    // Active timer first, so the phone always knows what is running
    if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
    dict_write_uint8(it, MESSAGE_KEY_Type, MSG_ACTIVE);
    dict_write_uint8(it, MESSAGE_KEY_Proj, s_active.proj);
    dict_write_uint32(it, MESSAGE_KEY_Start, s_active.start);
    dict_write_uint32(it, MESSAGE_KEY_Id, s_active.id);
    s_sending_kind = SEND_ACTIVE;
  } else {
    int idx = -1;
    for (int i = 0; i < s_session_count; i++) {
      if (s_sessions[i].flags & SF_DIRTY) { idx = i; break; }
    }
    if (idx < 0) return;
    Session *s = &s_sessions[idx];
    if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
    dict_write_uint8(it, MESSAGE_KEY_Type, MSG_SESSION);
    dict_write_uint32(it, MESSAGE_KEY_Id, s->id);
    dict_write_uint8(it, MESSAGE_KEY_Proj, s->proj);
    dict_write_uint32(it, MESSAGE_KEY_Start, s->start);
    dict_write_uint32(it, MESSAGE_KEY_End, s->end);
    dict_write_uint8(it, MESSAGE_KEY_Flags, s->flags & SF_DELETED);
    s_sending_kind = SEND_SESSION;
    s_sending_id = s->id;
  }
  if (app_message_outbox_send() == APP_MSG_OK) {
    s_sending = true;
    s_send_stale = false;
  }
}

static void outbox_sent(DictionaryIterator *it, void *ctx) {
  s_sending = false;
  s_send_failures = 0;
  if (s_sending_kind == SEND_RESTORE) {
    s_restore_sent = true;
  } else if (s_sending_kind == SEND_PROJECTS) {
    s_upload_projects = false;
  } else if (s_send_stale) {
    // changed while in flight: leave it dirty, it will be sent again
  } else if (s_sending_kind == SEND_ACTIVE) {
    s_active.dirty = 0;
    save_active();
  } else {
    int i = find_session(s_sending_id);
    if (i >= 0) {
      if (s_sessions[i].flags & SF_DELETED) remove_at(i);
      else s_sessions[i].flags &= ~SF_DIRTY;
      save_sessions();
    }
  }
  sync_next();
  changed();
}

static void outbox_failed(DictionaryIterator *it, AppMessageResult reason, void *ctx) {
  s_sending = false;
  if (++s_send_failures >= 3) {
    // Phone unreachable: stop retrying until it says hello again (the phone
    // sends a hello every time the app or the connection comes back).
    s_phone_ready = false;
    s_send_failures = 0;
    changed();
    return;
  }
  if (!s_retry_timer) s_retry_timer = app_timer_register(3000, retry_cb, NULL);
}

static int32_t tuple_int(DictionaryIterator *it, uint32_t key) {
  Tuple *t = dict_find(it, key);
  if (!t) return 0;
  switch (t->length) {
    case 1: return t->value->int8;
    case 2: return t->value->int16;
    default: return t->value->int32;
  }
}

static void apply_projects(DictionaryIterator *it) {
  Tuple *ids = dict_find(it, MESSAGE_KEY_ProjIds);
  Tuple *names = dict_find(it, MESSAGE_KEY_ProjNames);
  int n = ids ? ids->length : 0;
  if (n > MAX_PROJECTS) n = MAX_PROJECTS;
  const uint8_t *id_bytes = ids ? (const uint8_t *)ids->value : NULL;
  const char *p = names ? names->value->cstring : "";
  for (int i = 0; i < n; i++) {
    s_projects[i].id = id_bytes[i];
    const char *nl = strchr(p, '\n');
    int len = nl ? nl - p : (int)strlen(p);
    if (len >= PROJ_NAME_LEN) len = PROJ_NAME_LEN - 1;
    memcpy(s_projects[i].name, p, len);
    s_projects[i].name[len] = 0;
    p = nl ? nl + 1 : p + strlen(p);
  }
  s_project_count = n;
  // Hourly rates (int32 cents, little endian, same order as ProjIds)
  Tuple *rates = dict_find(it, MESSAGE_KEY_ProjRates);
  memset(s_rates, 0, sizeof(s_rates));
  if (rates) {
    const uint8_t *b = (const uint8_t *)rates->value;
    for (int i = 0; i < n && (i + 1) * 4 <= rates->length; i++) {
      s_rates[i] = (int32_t)(b[i * 4] | (b[i * 4 + 1] << 8) | (b[i * 4 + 2] << 16) | ((uint32_t)b[i * 4 + 3] << 24));
    }
  }
  persist_write_data(P_RATES, s_rates, sizeof(s_rates));
  Tuple *cur = dict_find(it, MESSAGE_KEY_Currency);
  if (cur) {
    strncpy(s_currency, cur->value->cstring, sizeof(s_currency) - 1);
    s_currency[sizeof(s_currency) - 1] = 0;
    persist_write_string(P_CURRENCY, s_currency);
  }
  Tuple *ms = dict_find(it, MESSAGE_KEY_MonthSecs);
  Tuple *mc = dict_find(it, MESSAGE_KEY_MonthCents);
  Tuple *md = dict_find(it, MESSAGE_KEY_MonthDay);
  if (ms && mc && md) {
    s_month.secs = ms->value->int32;
    s_month.cents = mc->value->int32;
    s_month.day = md->value->int32;
    persist_write_data(P_MONTH, &s_month, sizeof(s_month));
  }
  Tuple *opts = dict_find(it, MESSAGE_KEY_Opts);
  if (opts) persist_write_int(P_OPTS, opts->length == 1 ? opts->value->uint8 : opts->value->int32);
  Tuple *lang = dict_find(it, MESSAGE_KEY_Lang);
  if (lang) i18n_set((LangSetting)lang->value->uint8);
  // Remove stale keys
  for (int i = n; i < MAX_PROJECTS; i++) {
    if (persist_exists(P_PROJ_BASE + i)) persist_delete(P_PROJ_BASE + i);
  }
  save_projects();
}

// A session created/edited/deleted from the phone
static void apply_session(DictionaryIterator *it) {
  uint32_t id = (uint32_t)tuple_int(it, MESSAGE_KEY_Id);
  int flags = tuple_int(it, MESSAGE_KEY_Flags);
  int i = find_session(id);
  if (flags & SF_DELETED) {
    if (i >= 0) remove_at(i);
  } else {
    time_t start = tuple_int(it, MESSAGE_KEY_Start);
    time_t end = tuple_int(it, MESSAGE_KEY_End);
    // Keep only recent sessions on the watch (2 days)
    if (i < 0 && end < time_start_of_today() - SECONDS_PER_DAY) return;
    Session *s = i >= 0 ? &s_sessions[i] : alloc_session();
    s->id = id;
    s->proj = tuple_int(it, MESSAGE_KEY_Proj);
    s->start = start;
    s->end = end;
    s->flags = 0;
  }
  save_sessions();
}

// The phone's answer to MSG_RESTORE: the timer that was running before the
// (re)install. Sessions of the last days arrive as normal MSG_SESSION messages.
static void apply_restore(DictionaryIterator *it) {
  if (!s_need_restore) return;
  uint8_t proj = tuple_int(it, MESSAGE_KEY_Proj);
  time_t start = (uint32_t)tuple_int(it, MESSAGE_KEY_Start);
  uint32_t id = (uint32_t)tuple_int(it, MESSAGE_KEY_Id);
  if (proj) {
    if (!s_active.proj) {
      s_active.proj = proj;
      s_active.start = start;
      s_active.id = id;
    } else if (id != s_active.id && start < (time_t)s_active.start) {
      // A new timer was started before the phone answered: the old one ran
      // until then.
      add_session(id, proj, start, s_active.start);
    }
  }
  s_need_restore = false;
  persist_delete(P_RESTORE);
  save_sessions();
  touch_active();
  save_active();
}

static void inbox_received(DictionaryIterator *it, void *ctx) {
  switch (tuple_int(it, MESSAGE_KEY_Type)) {
    case MSG_HELLO:
      s_phone_ready = true;
      s_restore_sent = false;
      if ((tuple_int(it, MESSAGE_KEY_Flags) & HELLO_PHONE_EMPTY) && s_project_count > 0) {
        // The phone lost its storage: give it back the projects and every
        // session still on the watch.
        s_upload_projects = true;
        for (int i = 0; i < s_session_count; i++) s_sessions[i].flags |= SF_DIRTY;
      }
      // Always tell the phone what is running (unless we are about to ask it
      // what was running: that answer must come first)
      if (!s_need_restore) touch_active();
      break;
    case MSG_ACTIVE:
      apply_restore(it);
      break;
    case MSG_PROJECTS:
      apply_projects(it);
      break;
    case MSG_SESSION:
      apply_session(it);
      break;
  }
  sync_next();
  changed();
}

// ---------------------------------------------------------------------------
void data_init(DataChangedCallback on_change) {
  s_on_change = on_change;
  s_project_count = s_session_count = 0;
  memset(s_rates, 0, sizeof(s_rates));
  memset(&s_month, 0, sizeof(s_month));
  s_currency[0] = 0;
  memset(&s_active, 0, sizeof(s_active));
  s_phone_ready = s_sending = s_send_stale = false;
  s_need_restore = s_restore_sent = s_upload_projects = false;
  s_send_failures = 0;
  s_retry_timer = NULL;
  load_all();
  app_message_register_inbox_received(inbox_received);
  app_message_register_outbox_sent(outbox_sent);
  app_message_register_outbox_failed(outbox_failed);
  app_message_open(1024, 512);
}

void data_deinit(void) {
  save_sessions();
  save_active();
}
