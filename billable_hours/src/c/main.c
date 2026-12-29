#include <pebble.h>
#include "data.h"
#include "time_picker.h"
#include "ui_common.h"
#include "i18n.h"
#include "ui_theme.h"
#include "confirm.h"
#include "touch_input.h"

// ===========================================================================
// Main window: running timer + project list
// ===========================================================================
enum { SEC_ACTIVE, SEC_PROJECTS, SEC_MORE, SEC_COUNT };
enum { MORE_SUMMARY, MORE_SESSIONS, MORE_COUNT };

enum {
  ACT_STOP_NOW = 1,
  ACT_STOP_AT,
  ACT_EDIT_START,
  ACT_CANCEL,
  ACT_START_NOW,
  ACT_START_AT,
  ACT_SESS_START,
  ACT_SESS_END,
  ACT_SESS_DELETE,
  ACT_CREATE,
  ACT_CREATE_END,
};

static Window *s_main_window;
static MenuLayer *s_main_menu;
static Window *s_sess_window;
static MenuLayer *s_sess_menu;

static uint8_t s_menu_proj;        // project targeted by the action menu
static uint32_t s_menu_session;    // session targeted by the action menu

#define MAX_LISTED 40
static const Session *s_listed[MAX_LISTED];
static int s_listed_count;

static void open_sessions_window(void);
static void open_summary_window(void);
static time_t s_new_start;         // "Create...": start of the new session

// ---------------------------------------------------------------------------
// Notice: short message shown when a time had to be adjusted
// ---------------------------------------------------------------------------
static Window *s_notice_window;
static TextLayer *s_notice_text;
static AppTimer *s_notice_timer;
static char s_notice_buf[64];

static void notice_close(void *ctx) {
  s_notice_timer = NULL;
  if (s_notice_window) window_stack_remove(s_notice_window, true);
}

static void notice_click(ClickRecognizerRef r, void *ctx) { notice_close(NULL); }

static void notice_click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_SELECT, notice_click);
  window_single_click_subscribe(BUTTON_ID_UP, notice_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, notice_click);
}

static void notice_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  int h = 3 * g_theme.title_h;
  s_notice_text = text_layer_create(GRect(8, (b.size.h - h) / 2, b.size.w - 16, h));
  text_layer_set_background_color(s_notice_text, GColorClear);
  text_layer_set_text_color(s_notice_text, GColorWhite);
  text_layer_set_font(s_notice_text, g_theme.notice);
  text_layer_set_text_alignment(s_notice_text, GTextAlignmentCenter);
  text_layer_set_text(s_notice_text, s_notice_buf);
  layer_add_child(root, text_layer_get_layer(s_notice_text));
}

static void notice_unload(Window *w) {
  if (s_notice_timer) app_timer_cancel(s_notice_timer);
  s_notice_timer = NULL;
  text_layer_destroy(s_notice_text);
  window_destroy(w);
  s_notice_window = NULL;
}

static void show_notice(void) {
  if (s_notice_window) return;
  s_notice_window = window_create();
  window_set_background_color(s_notice_window, COLOR_ACCENT);
  window_set_click_config_provider(s_notice_window, notice_click_config);
  window_set_window_handlers(s_notice_window, (WindowHandlers) {
    .load = notice_load,
    .unload = notice_unload,
  });
  window_stack_push(s_notice_window, true);
  vibes_double_pulse();
  s_notice_timer = app_timer_register(2500, notice_close, NULL);
}

// Tells the user the chosen time was changed to `applied` (e.g. it would have
// overlapped another session or been in the future).
static void notify_if_adjusted(time_t requested, time_t applied) {
  if (applied == 0 || applied / 60 == requested / 60 || s_notice_window) return;
  char clock[8], day[24];
  ui_format_clock(applied, clock, sizeof(clock));
  ui_format_day(applied, day, sizeof(day));
  snprintf(s_notice_buf, sizeof(s_notice_buf), tr(T_ADJUSTED_FMT), day, clock);
  show_notice();
}

// ---------------------------------------------------------------------------
// Action menu helpers (actions run after the menu has closed, so that
// pushing a new window does not race with the closing animation)
// ---------------------------------------------------------------------------
static void action_noop(ActionMenu *m, const ActionMenuItem *a, void *ctx) {}

// ---------------------------------------------------------------------------
// "Create...": add a session by hand (start, end, confirmation)
// ---------------------------------------------------------------------------
static time_t s_new_end;

static void create_confirmed(void *ctx) {
  if (data_add_session(s_menu_proj, s_new_start, s_new_end)) {
    vibes_short_pulse();
  } else {
    snprintf(s_notice_buf, sizeof(s_notice_buf), "%s", tr(T_OVERLAP));
    show_notice();
  }
}

static void ask_create(time_t start, time_t end) {
  s_new_end = end;
  char a[8], b[8], dur[12], day[24], detail[64], subject[32];
  ui_format_clock(start, a, sizeof(a));
  ui_format_clock(end, b, sizeof(b));
  ui_format_day(start, day, sizeof(day));
  ui_format_duration(end - start, false, dur, sizeof(dur));
  snprintf(detail, sizeof(detail), "%s %s-%s (%s)", day, a, b, dur);
  snprintf(subject, sizeof(subject), "%s?", data_project_name(s_menu_proj));
  confirm_push(tr(T_Q_ADD), subject, detail, create_confirmed, NULL);
}

static void time_cb(time_t t, void *ctx) {
  time_t applied = t;
  switch ((int)ctx) {
    case ACT_STOP_AT:
      applied = data_stop_at(t);
      vibes_short_pulse();
      break;
    case ACT_EDIT_START:
      applied = data_set_active_start(t);
      break;
    case ACT_START_AT:
      data_start(s_menu_proj);
      applied = data_set_active_start(t);
      vibes_short_pulse();
      break;
    case ACT_SESS_START:
      applied = data_session_set_start(s_menu_session, t);
      break;
    case ACT_SESS_END:
      applied = data_session_set_end(s_menu_session, t);
      break;
    case ACT_CREATE: {
      // Start chosen: now the end (first occurrence after the start)
      s_new_start = t;
      time_t end = t + 3600 < time(NULL) ? t + 3600 : time(NULL);
      time_picker_push_after(tr(T_TITLE_NEW_END), end, t, time_cb, (void *)ACT_CREATE_END);
      return;
    }
    case ACT_CREATE_END:
      ask_create(s_new_start, t);
      return;
  }
  notify_if_adjusted(t, applied);
}

static void action_did_close(ActionMenu *menu, const ActionMenuItem *performed, void *ctx) {
  int act = performed ? (int)action_menu_item_get_action_data(performed) : 0;
  action_menu_hierarchy_destroy(action_menu_get_root_level(menu), NULL, NULL);
  const Session *s = data_session_by_id(s_menu_session);

  switch (act) {
    case ACT_CREATE:
      time_picker_push(tr(T_TITLE_NEW_START), time(NULL) - 3600, RESOLVE_PAST, time_cb, (void *)ACT_CREATE);
      break;
    case ACT_STOP_NOW:
      data_stop_at(time(NULL));
      vibes_short_pulse();
      break;
    case ACT_STOP_AT:
      time_picker_push(tr(T_TITLE_STOPPED_AT), time(NULL), RESOLVE_PAST, time_cb, (void *)ACT_STOP_AT);
      break;
    case ACT_EDIT_START:
      time_picker_push(tr(T_TITLE_STARTED_AT), data_active_start(), RESOLVE_NEAREST,
                       time_cb, (void *)ACT_EDIT_START);
      break;
    case ACT_CANCEL:
      data_cancel_active();
      vibes_double_pulse();
      break;
    case ACT_START_NOW:
      data_start(s_menu_proj);
      vibes_short_pulse();
      break;
    case ACT_START_AT:
      time_picker_push(tr(T_TITLE_STARTED_AT), time(NULL), RESOLVE_PAST, time_cb, (void *)ACT_START_AT);
      break;
    case ACT_SESS_START:
      if (s) time_picker_push(tr(T_TITLE_START), s->start, RESOLVE_NEAREST, time_cb, (void *)ACT_SESS_START);
      break;
    case ACT_SESS_END:
      if (s) time_picker_push(tr(T_TITLE_END), s->end, RESOLVE_NEAREST, time_cb, (void *)ACT_SESS_END);
      break;
    case ACT_SESS_DELETE:
      data_session_delete(s_menu_session);
      vibes_double_pulse();
      break;
  }
}

static void open_action_menu(ActionMenuLevel *root) {
  ActionMenuConfig config = {
    .root_level = root,
    .colors = {
      .background = COLOR_ACCENT,
      .foreground = GColorWhite,
    },
    .align = ActionMenuAlignCenter,
    .did_close = action_did_close,
  };
  action_menu_open(&config);
}

static void add_action(ActionMenuLevel *lvl, const char *label, int act) {
  action_menu_level_add_action(lvl, label, action_noop, (void *)act);
}

static void open_active_menu(void) {
  ActionMenuLevel *root = action_menu_level_create(4);
  add_action(root, tr(T_STOP_NOW), ACT_STOP_NOW);
  add_action(root, tr(T_STOP_AT), ACT_STOP_AT);
  add_action(root, tr(T_EDIT_START), ACT_EDIT_START);
  add_action(root, tr(T_CANCEL_TIMER), ACT_CANCEL);
  open_action_menu(root);
}

static void open_project_menu(uint8_t proj) {
  s_menu_proj = proj;
  ActionMenuLevel *root = action_menu_level_create(4);
  if (data_active_proj() == proj) {
    add_action(root, tr(T_STOP_NOW), ACT_STOP_NOW);
    add_action(root, tr(T_STOP_AT), ACT_STOP_AT);
    add_action(root, tr(T_EDIT_START), ACT_EDIT_START);
  } else {
    add_action(root, tr(T_START_NOW), ACT_START_NOW);
    add_action(root, tr(T_STARTED_AT), ACT_START_AT);
  }
  add_action(root, tr(T_CREATE), ACT_CREATE);
  open_action_menu(root);
}

static void open_session_menu(uint32_t id) {
  s_menu_session = id;
  ActionMenuLevel *root = action_menu_level_create(3);
  add_action(root, tr(T_EDIT_START), ACT_SESS_START);
  add_action(root, tr(T_EDIT_END), ACT_SESS_END);
  add_action(root, tr(T_DELETE), ACT_SESS_DELETE);
  open_action_menu(root);
}

// ---------------------------------------------------------------------------
// Main menu callbacks
// ---------------------------------------------------------------------------

static uint16_t main_num_sections(MenuLayer *m, void *ctx) { return SEC_COUNT; }

static uint16_t main_num_rows(MenuLayer *m, uint16_t section, void *ctx) {
  switch (section) {
    case SEC_ACTIVE: return data_active_proj() ? 1 : 0;
    case SEC_PROJECTS: return data_project_count() > 0 ? data_project_count() : 1;
    default: return MORE_COUNT;
  }
}

static int16_t main_header_height(MenuLayer *m, uint16_t section, void *ctx) {
  if (section == SEC_ACTIVE) return 0;
  return PBL_IF_RECT_ELSE(MENU_CELL_BASIC_HEADER_HEIGHT, 0);
}

static void main_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *data) {
  menu_cell_basic_header_draw(ctx, cell, tr(section == SEC_PROJECTS ? T_PROJECTS : T_MORE));
}

static int16_t main_cell_height(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (idx->section == SEC_ACTIVE) return g_theme.card_h + PBL_IF_ROUND_ELSE(8, 0);
  return ui_cell_height(1);
}

static void draw_active_card(GContext *ctx, const Layer *cell) {
  GRect b = layer_get_bounds(cell);
  bool highlighted = menu_cell_layer_is_highlighted(cell);
  graphics_context_set_fill_color(ctx, highlighted ? COLOR_ACCENT : COLOR_RUNNING);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);

  uint8_t proj = data_active_proj();
  time_t start = data_active_start();
  char elapsed[16], since[8], line[40], today[12];
  ui_format_duration(time(NULL) - start, true, elapsed, sizeof(elapsed));
  ui_format_clock(start, since, sizeof(since));
  ui_format_duration(data_today_seconds(proj), false, today, sizeof(today));
  snprintf(line, sizeof(line), tr(T_SINCE_FMT), since, today);

  const Theme *t = &g_theme;
  int inset = PBL_IF_ROUND_ELSE(20, 6);
  int w = b.size.w - 2 * inset;
  int y = PBL_IF_ROUND_ELSE(6, 0);
  GTextAlignment align = PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft);
  graphics_draw_text(ctx, data_project_name(proj), t->card_name,
                     GRect(inset, y, w, t->card_name_h + 4), GTextOverflowModeTrailingEllipsis,
                     align, NULL);
  y += t->card_name_h + 2;
  graphics_draw_text(ctx, elapsed, t->card_time, GRect(inset, y, w, t->card_time_h + 6),
                     GTextOverflowModeFill, align, NULL);
  y += t->card_time_h + 2;
  graphics_draw_text(ctx, line, t->card_line, GRect(inset, y, w, t->card_line_h + 4),
                     GTextOverflowModeTrailingEllipsis, align, NULL);
}

static void main_draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  char sub[40], dur[12];
  switch (idx->section) {
    case SEC_ACTIVE:
      draw_active_card(ctx, cell);
      return;

    case SEC_PROJECTS: {
      const Project *p = data_project(idx->row);
      if (!p) {
        ui_draw_cell(ctx, cell, tr(T_NO_PROJECTS), tr(T_SETUP_ON_PHONE), NULL, false);
        return;
      }
      bool running = data_active_proj() == p->id;
      ui_format_duration(data_today_seconds(p->id), false, dur, sizeof(dur));
      snprintf(sub, sizeof(sub), tr(running ? T_RUNNING_TODAY_FMT : T_TODAY_FMT), dur);
      ui_draw_cell(ctx, cell, p->name, sub, NULL, running);
      return;
    }

    default:
      switch (idx->row) {
        case MORE_SUMMARY:
          ui_draw_cell(ctx, cell, tr(T_SUMMARY), tr(T_SUMMARY_SUB), NULL, false);
          break;
        case MORE_SESSIONS:
          ui_draw_cell(ctx, cell, tr(T_RECENT_SESSIONS), tr(T_FIX_OR_DELETE), NULL, false);
          break;
      }
  }
}

static void confirmed_start(void *ctx) {
  data_start((uint8_t)(uintptr_t)ctx);
  vibes_short_pulse();
  if (s_main_menu) {
    menu_layer_set_selected_index(s_main_menu, MenuIndex(SEC_ACTIVE, 0), MenuRowAlignTop, false);
  }
}

static void main_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  switch (idx->section) {
    case SEC_ACTIVE:
      open_active_menu();
      break;
    case SEC_PROJECTS: {
      const Project *p = data_project(idx->row);
      if (!p) return;
      if (data_active_proj() == p->id) {
        open_project_menu(p->id);
      } else if (data_confirm_enabled()) {
        // The touch screen makes accidental taps easy: ask first
        char detail[48] = "";
        if (data_active_proj()) {
          snprintf(detail, sizeof(detail), tr(T_STOPS_FMT), data_project_name(data_active_proj()));
        }
        char subject[32];
        snprintf(subject, sizeof(subject), "%s?", p->name);
        confirm_push(tr(data_active_proj() ? T_Q_SWITCH : T_Q_START), subject, detail,
                     confirmed_start, (void *)(uintptr_t)p->id);
      } else {
        confirmed_start((void *)(uintptr_t)p->id);
      }
      break;
    }
    default:
      if (idx->row == MORE_SESSIONS) open_sessions_window();
      else if (idx->row == MORE_SUMMARY) open_summary_window();
  }
}

static void main_long_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (idx->section == SEC_PROJECTS) {
    const Project *p = data_project(idx->row);
    if (p) open_project_menu(p->id);
  } else if (idx->section == SEC_ACTIVE) {
    open_active_menu();
  }
}

// Touch screen: dragging scrolls the list (moves the selection). Taps do
// nothing: starting/switching a timer only happens with the buttons.
#define SCROLL_STEP_PX 36
static int s_scroll_done;

static void main_drag(int dy, bool ended, void *ctx) {
  int steps = -dy / SCROLL_STEP_PX;   // finger up = move down the list
  while (s_scroll_done < steps) { menu_layer_set_selected_next(s_main_menu, false, MenuRowAlignCenter, true); s_scroll_done++; }
  while (s_scroll_done > steps) { menu_layer_set_selected_next(s_main_menu, true, MenuRowAlignCenter, true); s_scroll_done--; }
  if (ended) s_scroll_done = 0;
}

static void main_window_appear(Window *w) { touch_input_window_appear(w); }
static void main_window_disappear(Window *w) { touch_input_window_disappear(w); }

static void main_window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_main_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_main_menu, NULL, (MenuLayerCallbacks) {
    .get_num_sections = main_num_sections,
    .get_num_rows = main_num_rows,
    .get_header_height = main_header_height,
    .draw_header = main_draw_header,
    .get_cell_height = main_cell_height,
    .draw_row = main_draw_row,
    .select_click = main_select,
    .select_long_click = main_long_select,
  });
  menu_layer_set_highlight_colors(s_main_menu, COLOR_ACCENT, GColorWhite);
  menu_layer_set_click_config_onto_window(s_main_menu, w);
  layer_add_child(root, menu_layer_get_layer(s_main_menu));
}

static void main_window_unload(Window *w) {
  menu_layer_destroy(s_main_menu);
  s_main_menu = NULL;
}

// ===========================================================================
// Recent sessions window
// ===========================================================================
static void reload_sessions(void) {
  s_listed_count = data_recent_sessions(s_listed, MAX_LISTED);
}

static uint16_t sess_num_rows(MenuLayer *m, uint16_t section, void *ctx) {
  return s_listed_count ? s_listed_count : 1;
}

static int16_t sess_cell_height(MenuLayer *m, MenuIndex *idx, void *ctx) {
  return ui_cell_height(2);
}

static void sess_draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  if (!s_listed_count) {
    ui_draw_cell(ctx, cell, tr(T_NO_SESSIONS), tr(T_OLDER_ON_PHONE), NULL, false);
    return;
  }
  const Session *s = s_listed[idx->row];
  char day[16], a[8], b[8], dur[12], line1[40], line2[24];
  ui_format_day(s->start, day, sizeof(day));
  ui_format_clock(s->start, a, sizeof(a));
  ui_format_clock(s->end, b, sizeof(b));
  ui_format_duration(s->end - s->start, false, dur, sizeof(dur));
  snprintf(line1, sizeof(line1), "%s · %s h", day, dur);
  snprintf(line2, sizeof(line2), "%s - %s", a, b);
  ui_draw_cell(ctx, cell, data_project_name(s->proj), line1, line2, false);
}

static void sess_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (s_listed_count) open_session_menu(s_listed[idx->row]->id);
}

static void sess_window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  reload_sessions();
  s_sess_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_sess_menu, NULL, (MenuLayerCallbacks) {
    .get_num_rows = sess_num_rows,
    .get_cell_height = sess_cell_height,
    .draw_row = sess_draw_row,
    .select_click = sess_select,
  });
  menu_layer_set_highlight_colors(s_sess_menu, COLOR_ACCENT, GColorWhite);
  menu_layer_set_click_config_onto_window(s_sess_menu, w);
  layer_add_child(root, menu_layer_get_layer(s_sess_menu));
}

static void sess_window_unload(Window *w) {
  menu_layer_destroy(s_sess_menu);
  s_sess_menu = NULL;
  window_destroy(w);
  s_sess_window = NULL;
}

static void open_sessions_window(void) {
  s_sess_window = window_create();
  window_set_window_handlers(s_sess_window, (WindowHandlers) {
    .load = sess_window_load,
    .unload = sess_window_unload,
  });
  window_stack_push(s_sess_window, true);
}

// ===========================================================================
// Summary window: today / this month (hours and amount), phone status
// ===========================================================================
enum { SUM_TODAY, SUM_MONTH, SUM_PHONE, SUM_COUNT };
static Window *s_sum_window;
static MenuLayer *s_sum_menu;

// "1.234,50 €" (Italian) or "€1,234.50" (English)
static void format_money(int32_t cents, char *buf, size_t len) {
  bool it = i18n_is_italian();
  char num[16], grouped[24];
  int32_t units = cents / 100, frac = cents % 100;
  snprintf(num, sizeof(num), "%ld", (long)units);
  int n = strlen(num), j = 0;
  for (int i = 0; i < n; i++) {
    if (i > 0 && (n - i) % 3 == 0) grouped[j++] = it ? '.' : ',';
    grouped[j++] = num[i];
  }
  grouped[j] = 0;
  if (it) snprintf(buf, len, "%s,%02ld %s", grouped, (long)frac, data_currency());
  else snprintf(buf, len, "%s%s.%02ld", data_currency(), grouped, (long)frac);
}

static void totals_line(int32_t secs, int32_t cents, char *buf, size_t len) {
  char dur[12], money[48];
  ui_format_duration(secs, false, dur, sizeof(dur));
  if (data_have_rates()) {
    format_money(cents, money, sizeof(money));
    snprintf(buf, len, "%s h · %s", dur, money);
  } else {
    snprintf(buf, len, "%s h", dur);
  }
}

static uint16_t sum_num_rows(MenuLayer *m, uint16_t section, void *ctx) { return SUM_COUNT; }
static int16_t sum_cell_height(MenuLayer *m, MenuIndex *idx, void *ctx) { return ui_cell_height(1); }

static void sum_draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  int32_t ts, tc, ms, mc;
  data_totals(&ts, &tc, &ms, &mc);
  char sub[72];
  switch (idx->row) {
    case SUM_TODAY:
      totals_line(ts, tc, sub, sizeof(sub));
      ui_draw_cell(ctx, cell, tr(T_TODAY), sub, NULL, false);
      break;
    case SUM_MONTH:
      totals_line(ms, mc, sub, sizeof(sub));
      ui_draw_cell(ctx, cell, tr(data_period_day() == 1 ? T_THIS_MONTH : T_THIS_PERIOD), sub, NULL, false);
      break;
    default: {
      int pending = data_pending_count();
      if (data_phone_connected()) {
        snprintf(sub, sizeof(sub), tr(pending ? T_SENDING_FMT : T_SYNCED), pending);
      } else {
        snprintf(sub, sizeof(sub), tr(pending ? T_OFFLINE_PENDING_FMT : T_OFFLINE), pending);
      }
      ui_draw_cell(ctx, cell, tr(T_PHONE), sub, NULL, false);
    }
  }
}

static void sum_window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_sum_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_sum_menu, NULL, (MenuLayerCallbacks) {
    .get_num_rows = sum_num_rows,
    .get_cell_height = sum_cell_height,
    .draw_row = sum_draw_row,
  });
  menu_layer_set_highlight_colors(s_sum_menu, COLOR_ACCENT, GColorWhite);
  menu_layer_set_click_config_onto_window(s_sum_menu, w);
  layer_add_child(root, menu_layer_get_layer(s_sum_menu));
}

static void sum_window_unload(Window *w) {
  menu_layer_destroy(s_sum_menu);
  s_sum_menu = NULL;
  window_destroy(w);
  s_sum_window = NULL;
}

static void open_summary_window(void) {
  s_sum_window = window_create();
  window_set_window_handlers(s_sum_window, (WindowHandlers) {
    .load = sum_window_load,
    .unload = sum_window_unload,
  });
  window_stack_push(s_sum_window, true);
}

// ===========================================================================
// App
// ===========================================================================
static void on_data_changed(void) {
  if (s_main_menu) menu_layer_reload_data(s_main_menu);
  if (s_sess_menu) {
    reload_sessions();
    menu_layer_reload_data(s_sess_menu);
  }
  if (s_sum_menu) menu_layer_reload_data(s_sum_menu);
}

static void tick_handler(struct tm *t, TimeUnits changed) {
  if (s_main_menu && data_active_proj()) layer_mark_dirty(menu_layer_get_layer(s_main_menu));
  if (s_sum_menu && data_active_proj()) layer_mark_dirty(menu_layer_get_layer(s_sum_menu));
}

// Launcher glance: shows the running project and its elapsed time
static void glance_reload(AppGlanceReloadSession *session, size_t limit, void *ctx) {
  if (limit < 1) return;
  char text[96];
  if (data_active_proj()) {
    snprintf(text, sizeof(text), "%s · {time_since(%ld)|format('%%T')}",
             data_project_name(data_active_proj()), (long)data_active_start());
  } else {
    char dur[12];
    ui_format_duration(data_today_seconds(0), false, dur, sizeof(dur));
    snprintf(text, sizeof(text), tr(T_IDLE_FMT), dur);
  }
  AppGlanceSlice slice = {
    .layout = { .icon = APP_GLANCE_SLICE_DEFAULT_ICON, .subtitle_template_string = text },
    .expiration_time = APP_GLANCE_SLICE_NO_EXPIRATION,
  };
  app_glance_add_slice(session, slice);
}

static void init(void) {
  i18n_init();
  theme_init();
  data_init(on_data_changed);
  s_main_window = window_create();
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load,
    .appear = main_window_appear,
    .disappear = main_window_disappear,
    .unload = main_window_unload,
  });
  if (touch_input_available()) touch_input_attach(s_main_window, NULL, main_drag, NULL);
  window_stack_push(s_main_window, true);
  tick_timer_service_subscribe(SECOND_UNIT, tick_handler);
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  data_deinit();
  app_glance_reload(glance_reload, NULL);
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
