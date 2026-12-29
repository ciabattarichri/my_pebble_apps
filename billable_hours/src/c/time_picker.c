#include "time_picker.h"
#include "ui_common.h"
#include "ui_theme.h"
#include "i18n.h"

typedef struct {
  Window *window;
  Layer *layer;
  char title[32];
  int hour, minute;
  int field;            // 0 = hours, 1 = minutes
  time_t initial;
  TimeResolve mode;
  time_t after;         // RESOLVE_AFTER reference
  TimePickedCallback cb;
  void *ctx;
} Picker;

typedef struct {
  GRect hours, minutes, colon;
  int title_y, day_y;
} Layout;

static time_t resolve(Picker *p) {
  if (p->mode == RESOLVE_AFTER) {
    time_t c = ui_resolve_time(p->hour, p->minute, p->after, false);
    if (c <= p->after) c += SECONDS_PER_DAY;
    return c;
  }
  return ui_resolve_time(p->hour, p->minute, p->mode == RESOLVE_PAST ? time(NULL) : p->initial,
                         p->mode == RESOLVE_PAST);
}

// Geometry of the picker
static Layout layout(Picker *p, GRect b) {
  Layout l;
  const int box_w = 60, box_h = 48;
  int cx = b.size.w / 2;
  l.title_y = PBL_IF_ROUND_ELSE(18, 4);
  // Center the HH:MM row between the title and the day/OK area
  int top = l.title_y + g_theme.picker_title_h + 14;
  int bottom = b.size.h - g_theme.picker_day_h - PBL_IF_ROUND_ELSE(24, 10) - 14;
  int cy = (top + bottom) / 2;
  l.hours = GRect(cx - 8 - box_w, cy - box_h / 2, box_w, box_h);
  l.minutes = GRect(cx + 8, cy - box_h / 2, box_w, box_h);
  l.colon = GRect(cx - 10, cy - box_h / 2 - 8, 20, box_h);
  l.day_y = cy + box_h / 2 + 16;
  return l;
}

static void draw_box(GContext *ctx, GRect r, const char *txt, bool selected) {
  if (selected) {
    graphics_context_set_fill_color(ctx, COLOR_ACCENT);
    graphics_fill_rect(ctx, r, 6, GCornersAll);
  }
  graphics_context_set_text_color(ctx, selected ? GColorWhite : GColorBlack);
  GRect tr = GRect(r.origin.x, r.origin.y - 6, r.size.w, r.size.h);
  graphics_draw_text(ctx, txt, fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD), tr,
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void draw_arrow(GContext *ctx, GPoint c, bool up) {
  GPoint pts[3];
  if (up) {
    pts[0] = GPoint(c.x - 7, c.y + 4); pts[1] = GPoint(c.x + 7, c.y + 4); pts[2] = GPoint(c.x, c.y - 4);
  } else {
    pts[0] = GPoint(c.x - 7, c.y - 4); pts[1] = GPoint(c.x + 7, c.y - 4); pts[2] = GPoint(c.x, c.y + 4);
  }
  GPathInfo info = { .num_points = 3, .points = pts };
  GPath *path = gpath_create(&info);
  graphics_context_set_fill_color(ctx, GColorBlack);
  gpath_draw_filled(ctx, path);
  gpath_destroy(path);
}

static void update_proc(Layer *layer, GContext *ctx) {
  Picker *p = window_get_user_data(layer_get_window(layer));
  GRect b = layer_get_bounds(layer);
  Layout l = layout(p, b);

  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, p->title, g_theme.picker_title,
                     GRect(4, l.title_y, b.size.w - 8, g_theme.picker_title_h + 4),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  char hb[4], mb[4];
  snprintf(hb, sizeof(hb), "%02d", p->hour);
  snprintf(mb, sizeof(mb), "%02d", p->minute);
  draw_box(ctx, l.hours, hb, p->field == 0);
  draw_box(ctx, l.minutes, mb, p->field == 1);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, ":", fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD), l.colon,
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  GRect sel = p->field == 0 ? l.hours : l.minutes;
  int ax = sel.origin.x + sel.size.w / 2;
  draw_arrow(ctx, GPoint(ax, sel.origin.y - 10), true);
  draw_arrow(ctx, GPoint(ax, sel.origin.y + sel.size.h + 10), false);

  // Resolved day, so the user knows if it's today or yesterday
  char day[24];
  ui_format_day(resolve(p), day, sizeof(day));
  graphics_draw_text(ctx, day, g_theme.picker_day,
                     GRect(4, l.day_y, b.size.w - 8, g_theme.picker_day_h + 4),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

static int *field_value(Picker *p) { return p->field == 0 ? &p->hour : &p->minute; }
static int field_mod(Picker *p) { return p->field == 0 ? 24 : 60; }

static void change(Picker *p, int delta) {
  int *v = field_value(p);
  *v = ((*v + delta) % field_mod(p) + field_mod(p)) % field_mod(p);
  layer_mark_dirty(p->layer);
}

static void confirm(Picker *p) {
  time_t t = resolve(p);
  TimePickedCallback cb = p->cb;
  void *cbctx = p->ctx;
  window_stack_remove(p->window, true);
  if (cb) cb(t, cbctx);
}

static void up_click(ClickRecognizerRef r, void *ctx) { change(ctx, 1); }
static void down_click(ClickRecognizerRef r, void *ctx) { change(ctx, -1); }

static void select_click(ClickRecognizerRef r, void *ctx) {
  Picker *p = ctx;
  if (p->field == 0) {
    p->field = 1;
    layer_mark_dirty(p->layer);
    return;
  }
  confirm(p);
}

static void back_click(ClickRecognizerRef r, void *ctx) {
  Picker *p = ctx;
  if (p->field == 1) {
    p->field = 0;
    layer_mark_dirty(p->layer);
  } else {
    window_stack_remove(p->window, true);
  }
}

static void click_config(void *ctx) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 120, up_click);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 120, down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click);
}

static void window_load(Window *w) {
  Picker *p = window_get_user_data(w);
  Layer *root = window_get_root_layer(w);
  p->layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(p->layer, update_proc);
  layer_add_child(root, p->layer);
}

static void window_unload(Window *w) {
  Picker *p = window_get_user_data(w);
  layer_destroy(p->layer);
  window_destroy(w);
  free(p);
}

static Picker *picker_create(const char *title, time_t initial, TimeResolve mode,
                             TimePickedCallback cb, void *ctx);

void time_picker_push_after(const char *title, time_t initial, time_t after,
                            TimePickedCallback cb, void *ctx) {
  Picker *p = picker_create(title, initial, RESOLVE_AFTER, cb, ctx);
  p->after = after;
  window_stack_push(p->window, true);
}

void time_picker_push(const char *title, time_t initial, TimeResolve mode,
                      TimePickedCallback cb, void *ctx) {
  window_stack_push(picker_create(title, initial, mode, cb, ctx)->window, true);
}

static Picker *picker_create(const char *title, time_t initial, TimeResolve mode,
                             TimePickedCallback cb, void *ctx) {
  Picker *p = calloc(1, sizeof(Picker));
  strncpy(p->title, title, sizeof(p->title) - 1);
  struct tm *tm = localtime(&initial);
  p->hour = tm->tm_hour;
  p->minute = tm->tm_min;
  p->initial = initial;
  p->mode = mode;
  p->cb = cb;
  p->ctx = ctx;
  p->window = window_create();
  window_set_user_data(p->window, p);
  window_set_click_config_provider_with_context(p->window, click_config, p);
  window_set_window_handlers(p->window, (WindowHandlers) {
    .load = window_load,
    .unload = window_unload,
  });
  return p;
}
