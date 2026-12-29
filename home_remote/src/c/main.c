// Simple Home — watch side. Devices grouped in sections (one per home).
// SELECT: toggle a switch/light, or open the thermostat screen (UP/DOWN ±0.5°, SELECT to apply).
// Long SELECT: actions menu (brightness of dimmable lights, move up/down, hide, assign to a home).
// Fonts follow the watch "Text Size" setting.
#include <pebble.h>
#include "touch_input.h"

#define MAX_DEVICES 32
#define MAX_SECS 12
#define MAX_HOMES 10   // rooms/folders the user can assign a device to
#define KIND_SWITCH 0
#define KIND_THERMO 1
#define KIND_RESTORE 2
#define KIND_ALL 3   // "All on / All off" row at the top of a section
#define COLOR_ACCENT PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack)
#define COLOR_ON     PBL_IF_COLOR_ELSE(GColorIslamicGreen, GColorBlack)
#define NARROW (PBL_DISPLAY_WIDTH < 180)
#define F(key) fonts_get_system_font(key)

typedef struct {
  char name[32];
  char sub[32];
  uint8_t kind;
  uint8_t sec;
  bool on;
  int16_t setpoint; // thermostats: tenths of °C; switches: tenths of brightness %, < 0 = not dimmable
} Device;

static struct { GFont title, sub, value; int16_t title_h, sub_h; } s_th;

static Window *s_main, *s_thermo, *s_actions;
static MenuLayer *s_menu, *s_act_menu;
static Layer *s_t_layer;
static TextLayer *s_status;
static Device s_dev[MAX_DEVICES];
static int s_count = -1;   // -1 = loading
static int s_sel;          // flat index of the device being edited
static int16_t s_target;
static char s_status_buf[64] = "Loading…";
static char s_secbuf[384], s_homebuf[320];
static char *s_secs[MAX_SECS], *s_homes[MAX_HOMES];
static int s_nsec, s_nhomes;
static char s_home_labels[MAX_HOMES][28];
static char s_keep[32];   // name of the selected device, kept across a full list reload

// ---------- theme ----------
static void theme_init(void) {
  switch (preferred_content_size()) {
    case PreferredContentSizeSmall:
      s_th.title = F(FONT_KEY_GOTHIC_18_BOLD); s_th.title_h = 22;
      s_th.sub = F(FONT_KEY_GOTHIC_14);        s_th.sub_h = 17;
      break;
    case PreferredContentSizeLarge:
    case PreferredContentSizeExtraLarge:
      s_th.title = F(FONT_KEY_GOTHIC_28_BOLD); s_th.title_h = 32;
      s_th.sub = F(FONT_KEY_GOTHIC_24);        s_th.sub_h = 27;
      break;
    default:
      s_th.title = F(FONT_KEY_GOTHIC_24_BOLD); s_th.title_h = 28;
      s_th.sub = F(NARROW ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_24);
      s_th.sub_h = NARROW ? 21 : 26;
      break;
  }
  s_th.value = F(FONT_KEY_GOTHIC_24_BOLD);
}

// ---------- helpers ----------
static int split(char *buf, char **out, int max) {
  if (!buf[0]) return 0;
  int n = 0;
  out[n++] = buf;
  for (char *c = buf; *c && n < max; c++) {
    if (*c == '\n') { *c = 0; out[n++] = c + 1; }
  }
  return n;
}

static int dev_index(int sec, int row) {
  for (int i = 0; i < s_count; i++) {
    if (s_dev[i].sec == sec && row-- == 0) return i;
  }
  return -1;
}

static void fmt_temp(int16_t t, char *buf, size_t len) {
  snprintf(buf, len, "%d.%d°", t / 10, (t < 0 ? -t : t) % 10);
}

static bool dimmable(const Device *d) { return d->kind == KIND_SWITCH && d->setpoint >= 0; }

// Text of a level: "21.5°" for a thermostat, "40%" for a light.
static void fmt_level(const Device *d, int16_t v, char *buf, size_t len) {
  if (d->kind == KIND_THERMO) fmt_temp(v, buf, len);
  else snprintf(buf, len, "%d%%", v / 10);
}

static void send_cmd(int cmd, int index, int setpoint, int arg) {
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
  dict_write_int32(it, MESSAGE_KEY_CMD, cmd);
  dict_write_int32(it, MESSAGE_KEY_INDEX, index);
  dict_write_int32(it, MESSAGE_KEY_SETPOINT, setpoint);
  dict_write_int32(it, MESSAGE_KEY_ARG, arg);
  app_message_outbox_send();
}

static void update_status(void) {
  if (s_count == 0) snprintf(s_status_buf, sizeof(s_status_buf), "No devices");
  layer_set_hidden(text_layer_get_layer(s_status), s_count > 0);
  text_layer_set_text(s_status, s_status_buf);
}

// ---------- drawing ----------
static int16_t cell_height(bool sub) {
  return 6 + s_th.title_h + (sub ? s_th.sub_h : 0) + 4;
}

#if defined(PBL_RECT)
// Rounded on/off switch, drawn on the right of a row.
static void draw_switch(GContext *ctx, GPoint c, bool on, bool hl) {
  GRect track = GRect(c.x - 14, c.y - 8, 28, 16);
  GColor fg = hl ? GColorWhite : (on ? COLOR_ON : GColorDarkGray);
  graphics_context_set_fill_color(ctx, fg);
  graphics_context_set_stroke_color(ctx, fg);
  graphics_context_set_stroke_width(ctx, 2);
  if (on) graphics_fill_rect(ctx, track, 8, GCornersAll);
  else graphics_draw_round_rect(ctx, track, 8);
  GColor knob = on ? (hl ? COLOR_ACCENT : GColorWhite) : fg;
  graphics_context_set_fill_color(ctx, knob);
  graphics_fill_circle(ctx, GPoint(on ? c.x + 6 : c.x - 6, c.y), 5);
}
#endif

static void draw_cell(GContext *ctx, const Layer *cell, const char *title, const char *sub,
                      const char *right, int sw /* -1 none, 0 off, 1 on */) {
  GRect b = layer_get_bounds(cell);
  bool hl = menu_cell_layer_is_highlighted(cell);
  int inset = PBL_IF_ROUND_ELSE(18, 6);
  int right_w = PBL_IF_ROUND_ELSE(0, sw >= 0 ? 36 : (right ? 52 : 0));
  int w = b.size.w - 2 * inset - right_w;
  GTextAlignment align = PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft);
  int lines_h = s_th.title_h + (sub ? s_th.sub_h : 0);
  int y = (b.size.h - lines_h) / 2 - s_th.title_h / 6;

  graphics_context_set_text_color(ctx, hl ? GColorWhite : GColorBlack);
  graphics_draw_text(ctx, title, s_th.title, GRect(inset, y, w, s_th.title_h + 6),
                     GTextOverflowModeTrailingEllipsis, align, NULL);
  if (sub) {
    graphics_context_set_text_color(ctx, hl ? GColorWhite : PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
    graphics_draw_text(ctx, sub, s_th.sub, GRect(inset, y + s_th.title_h, w, s_th.sub_h + 6),
                       GTextOverflowModeTrailingEllipsis, align, NULL);
  }
#if defined(PBL_RECT)
  int cy = b.size.h / 2;
  if (sw >= 0) draw_switch(ctx, GPoint(b.size.w - 22, cy), sw, hl);
  else if (right) {
    graphics_context_set_text_color(ctx, hl ? GColorWhite : COLOR_ACCENT);
    graphics_draw_text(ctx, right, s_th.value, GRect(b.size.w - right_w - 4, cy - 17, right_w, 30),
                       GTextOverflowModeFill, GTextAlignmentRight, NULL);
  }
#endif
}

// ---------- messaging ----------
// A new list (COUNT, then its rows in batches) is built in these staging copies and only
// shown once complete, so a reload never empties the screen or loses the selected row.
static Device s_new[MAX_DEVICES];
static int s_new_count = -1;            // -1: no new list on its way
static char s_new_secbuf[384], s_new_homebuf[320];
static char s_rowbuf[1024];
static MenuIndex s_keep_idx;

static void select_flat(int i) {
  if (i < 0 || i >= s_count) return;
  int row = 0;
  for (int k = 0; k < i; k++) if (s_dev[k].sec == s_dev[i].sec) row++;
  menu_layer_set_selected_index(s_menu, MenuIndex(s_dev[i].sec, row), MenuRowAlignCenter, false);
}

static void commit_list(void) {
  memcpy(s_dev, s_new, sizeof(s_dev));
  s_count = s_new_count;
  s_new_count = -1;
  memcpy(s_secbuf, s_new_secbuf, sizeof(s_secbuf));
  s_nsec = split(s_secbuf, s_secs, MAX_SECS);
  memcpy(s_homebuf, s_new_homebuf, sizeof(s_homebuf));
  s_nhomes = split(s_homebuf, s_homes, MAX_HOMES);
  for (int i = 0; i < s_nhomes; i++)
    snprintf(s_home_labels[i], sizeof(s_home_labels[i]), "→ %s", s_homes[i]);
  update_status();
  menu_layer_reload_data(s_menu);
  // Same device selected as before; if it's gone, the same place in the list.
  for (int i = 0; s_keep[0] && i < s_count; i++) {
    if (strcmp(s_dev[i].name, s_keep) == 0) { select_flat(i); return; }
  }
  if (s_count > 0 && s_keep_idx.section < s_nsec) {
    uint16_t rows = 0;
    for (int i = 0; i < s_count; i++) if (s_dev[i].sec == s_keep_idx.section) rows++;
    if (rows) {
      if (s_keep_idx.row >= rows) s_keep_idx.row = rows - 1;
      menu_layer_set_selected_index(s_menu, s_keep_idx, MenuRowAlignNone, false);
    }
  }
}

// "index US sec US kind US state US setpoint US name US sub", rows separated by RS.
static int parse_rows(const char *text, Device *dst) {
  strncpy(s_rowbuf, text, sizeof(s_rowbuf) - 1);
  s_rowbuf[sizeof(s_rowbuf) - 1] = 0;
  int last = -1;
  char *row = s_rowbuf;
  while (row && *row) {
    char *next = strchr(row, '\x1e');
    if (next) *next++ = 0;
    char *f[7];
    int n = 0;
    f[n++] = row;
    for (char *c = row; *c && n < 7; c++) if (*c == '\x1f') { *c = 0; f[n++] = c + 1; }
    if (n == 7) {
      int i = atoi(f[0]);
      if (i >= 0 && i < MAX_DEVICES) {
        Device *d = &dst[i];
        d->sec = atoi(f[1]);
        d->kind = atoi(f[2]);
        d->on = atoi(f[3]);
        d->setpoint = atoi(f[4]);
        strncpy(d->name, f[5], sizeof(d->name) - 1);
        d->name[sizeof(d->name) - 1] = 0;
        strncpy(d->sub, f[6], sizeof(d->sub) - 1);
        d->sub[sizeof(d->sub) - 1] = 0;
        last = i;
      }
    }
    row = next;
  }
  return last;
}

static void inbox(DictionaryIterator *it, void *ctx) {
  Tuple *t;
  if ((t = dict_find(it, MESSAGE_KEY_ERROR))) {
    strncpy(s_status_buf, t->value->cstring, sizeof(s_status_buf) - 1);
    if (s_count > 0) vibes_short_pulse(); else update_status();
    return;
  }
  if ((t = dict_find(it, MESSAGE_KEY_COUNT))) {
    MenuIndex cur = menu_layer_get_selected_index(s_menu);
    int ci = s_count > 0 ? dev_index(cur.section, cur.row) : -1;
    if (ci >= 0) strncpy(s_keep, s_dev[ci].name, sizeof(s_keep) - 1); else s_keep[0] = 0;
    s_keep_idx = cur;
    s_new_count = t->value->int32 > MAX_DEVICES ? MAX_DEVICES : t->value->int32;
    memset(s_new, 0, sizeof(s_new));
    s_new_secbuf[0] = s_new_homebuf[0] = 0;
    if ((t = dict_find(it, MESSAGE_KEY_SECNAMES)))
      strncpy(s_new_secbuf, t->value->cstring, sizeof(s_new_secbuf) - 1);
    if ((t = dict_find(it, MESSAGE_KEY_HOMES)))
      strncpy(s_new_homebuf, t->value->cstring, sizeof(s_new_homebuf) - 1);
    if (s_new_count == 0) commit_list();
  }
  if ((t = dict_find(it, MESSAGE_KEY_ROWS))) {
    if (s_new_count >= 0) {
      if (parse_rows(t->value->cstring, s_new) >= s_new_count - 1) commit_list();
    } else {
      parse_rows(t->value->cstring, s_dev);   // updates to the list on screen
      menu_layer_reload_data(s_menu);
    }
  }
  if ((t = dict_find(it, MESSAGE_KEY_FOCUS)) && s_new_count < 0) {
    s_keep[0] = 0;
    select_flat(t->value->int32);
  }
}

// ---------- level window: thermostat temperature or light brightness ----------
static void t_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  Device *d = &s_dev[s_sel];
  int cy = b.size.h / 2;
  char buf[12];

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, d->name, s_th.title, GRect(12, cy - 70, b.size.w - 24, s_th.title_h + 6),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  fmt_level(d, s_target, buf, sizeof(buf));
  graphics_draw_text(ctx, buf, F(FONT_KEY_BITHAM_42_BOLD), GRect(0, cy - 30, b.size.w, 50),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  char was[24];
  fmt_level(d, d->setpoint, buf, sizeof(buf));
  if (d->kind == KIND_SWITCH && !d->on) snprintf(was, sizeof(was), "now off");
  else snprintf(was, sizeof(was), s_target == d->setpoint ? "current" : "was %s", buf);
  graphics_draw_text(ctx, was, F(FONT_KEY_GOTHIC_18), GRect(0, cy + 22, b.size.w, 24),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  // Button hints on the right edge: ▲ up, ● apply, ▼ down
  int x = b.size.w - PBL_IF_ROUND_ELSE(22, 8);
  int ty = PBL_IF_ROUND_ELSE(cy - 50, 26), by = PBL_IF_ROUND_ELSE(cy + 50, b.size.h - 26);
  graphics_context_set_fill_color(ctx, GColorWhite);
  GPoint up[] = { {x - 5, ty + 8}, {x + 5, ty + 8}, {x, ty} };
  GPoint dn[] = { {x - 5, by - 8}, {x + 5, by - 8}, {x, by} };
  GPathInfo iu = { 3, up }, id = { 3, dn };
  GPath *pu = gpath_create(&iu), *pd = gpath_create(&id);
  gpath_draw_filled(ctx, pu);
  gpath_draw_filled(ctx, pd);
  gpath_destroy(pu);
  gpath_destroy(pd);
  graphics_fill_circle(ctx, GPoint(x, cy), 4);
}
// Thermostat: 5-32° in 0.5° steps. Brightness: 5-100% in steps of 5%, on multiples of 5.
static void t_change(int dir) {
  if (s_dev[s_sel].kind == KIND_THERMO) {
    if (dir > 0 ? s_target >= 320 : s_target <= 50) return;
    s_target += dir * 5;
  } else {
    int t = dir > 0 ? (s_target / 50 + 1) * 50 : ((s_target + 49) / 50 - 1) * 50;
    s_target = t > 1000 ? 1000 : t < 50 ? 50 : t;
  }
  layer_mark_dirty(s_t_layer);
}
static void t_up(ClickRecognizerRef r, void *c)   { t_change(1); }
static void t_down(ClickRecognizerRef r, void *c) { t_change(-1); }
static void t_select(ClickRecognizerRef r, void *c) {
  send_cmd(s_dev[s_sel].kind == KIND_THERMO ? 2 : 9, s_sel, s_target, 0);
  vibes_short_pulse();
  window_stack_pop(true);
}
static void t_clicks(void *c) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 150, t_up);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 150, t_down);
  window_single_click_subscribe(BUTTON_ID_SELECT, t_select);
}
static void t_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  window_set_background_color(w, COLOR_ACCENT);
  s_t_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_t_layer, t_draw);
  layer_add_child(root, s_t_layer);
}
static void t_unload(Window *w) { layer_destroy(s_t_layer); }

// ---------- actions window ----------
// Rows: brightness (dimmable lights only), then 0 up, 1 down, 2 hide, then one per home, then "no home" (only if there are homes).
static int a_first(void) { return dimmable(&s_dev[s_sel]) ? 1 : 0; }
static uint16_t a_rows(MenuLayer *m, uint16_t s, void *c) { return a_first() + 3 + (s_nhomes ? s_nhomes + 1 : 0); }
static int16_t a_height(MenuLayer *m, MenuIndex *idx, void *c) { return cell_height(false); }
static void a_draw(GContext *ctx, const Layer *cell, MenuIndex *idx, void *c) {
  static const char *fixed[] = { "Move up", "Move down", "Hide" };
  int r = idx->row - a_first();
  const char *title = r < 0 ? "Brightness" : r < 3 ? fixed[r] : r - 3 < s_nhomes ? s_home_labels[r - 3] : "→ No room";
  draw_cell(ctx, cell, title, NULL, NULL, -1);
}
static void a_select(MenuLayer *m, MenuIndex *idx, void *c) {
  int r = idx->row - a_first();
  if (r < 0) {
    s_target = s_dev[s_sel].setpoint < 50 ? 50 : s_dev[s_sel].setpoint;
    window_stack_pop(false);
    window_stack_push(s_thermo, true);
    return;
  }
  if (r < 2) send_cmd(5 + r, s_sel, 0, 0);
  else if (r == 2) send_cmd(3, s_sel, 0, 0);
  else send_cmd(7, s_sel, 0, r - 3 < s_nhomes ? r - 3 : -1);
  window_stack_pop(true);
}
static void a_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_act_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_act_menu, NULL, (MenuLayerCallbacks){
    .get_num_rows = a_rows, .get_cell_height = a_height, .draw_row = a_draw, .select_click = a_select });
  menu_layer_set_highlight_colors(s_act_menu, COLOR_ACCENT, GColorWhite);
  menu_layer_set_click_config_onto_window(s_act_menu, w);
  layer_add_child(root, menu_layer_get_layer(s_act_menu));
}
static void a_unload(Window *w) { menu_layer_destroy(s_act_menu); }

// ---------- main menu ----------
static uint16_t num_sections(MenuLayer *m, void *c) { return s_count > 0 ? s_nsec : 0; }
static uint16_t num_rows(MenuLayer *m, uint16_t sec, void *c) {
  int n = 0;
  for (int i = 0; i < s_count; i++) if (s_dev[i].sec == sec) n++;
  return n;
}
static int16_t header_h(MenuLayer *m, uint16_t sec, void *c) { return MENU_CELL_BASIC_HEADER_HEIGHT; }
static void draw_header(GContext *ctx, const Layer *cell, uint16_t sec, void *c) {
  GRect b = layer_get_bounds(cell);
  graphics_context_set_text_color(ctx, COLOR_ACCENT);
  graphics_draw_text(ctx, sec < s_nsec ? s_secs[sec] : "", F(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(PBL_IF_ROUND_ELSE(0, 6), -2, b.size.w - PBL_IF_ROUND_ELSE(0, 12), b.size.h),
                     GTextOverflowModeTrailingEllipsis,
                     PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft), NULL);
}
static int16_t row_h(MenuLayer *m, MenuIndex *idx, void *c) {
  int i = dev_index(idx->section, idx->row);
  return cell_height(i >= 0 && s_dev[i].kind != KIND_RESTORE);
}

static void draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *c) {
  int i = dev_index(idx->section, idx->row);
  if (i < 0) return;
  Device *d = &s_dev[i];
  char temp[12];
  switch (d->kind) {
    case KIND_RESTORE: draw_cell(ctx, cell, d->name, NULL, NULL, -1); break;
    case KIND_THERMO:
      fmt_temp(d->setpoint, temp, sizeof(temp));
      draw_cell(ctx, cell, d->name, d->sub, temp, -1);
      break;
    default: draw_cell(ctx, cell, d->name, d->sub, NULL, d->on); break;
  }
}

static void on_long(MenuLayer *m, MenuIndex *idx, void *c) {
  int i = dev_index(idx->section, idx->row);
  if (i < 0 || s_dev[i].kind == KIND_RESTORE || s_dev[i].kind == KIND_ALL) return;
  s_sel = i;
  window_stack_push(s_actions, true);
}

static void on_select(MenuLayer *m, MenuIndex *idx, void *c) {
  int i = dev_index(idx->section, idx->row);
  if (i < 0) return;
  Device *d = &s_dev[i];
  if (d->kind == KIND_RESTORE) { send_cmd(4, i, 0, 0); return; }
  if (d->kind == KIND_THERMO) {
    s_sel = i;
    s_target = d->setpoint;
    window_stack_push(s_thermo, true);
    return;
  }
  d->on = !d->on;  // optimistic
  if (d->kind == KIND_ALL) {
    // Every switch of the section follows; the phone confirms each row.
    snprintf(d->sub, sizeof(d->sub), "%s", d->on ? "Turning on…" : "Turning off…");
    send_cmd(8, i, 0, 0);
  } else {
    char *dot = strstr(d->sub, " · ");
    if (dot) snprintf(dot, sizeof(d->sub) - (dot - d->sub), " · %s", d->on ? "On…" : "Off…");
    send_cmd(1, i, 0, 0);
  }
  menu_layer_reload_data(s_menu);
}

// Touch (Pebble Time 2 / Round 2): dragging scrolls the list. Taps do nothing: devices are
// only ever switched with the SELECT button, so a brush of the screen can't turn anything on.
#define SCROLL_STEP_PX 36
static int s_scroll_done;
static void main_drag(int dy, bool ended, void *ctx) {
  int steps = -dy / SCROLL_STEP_PX;   // finger up = move down the list
  while (s_scroll_done < steps) { menu_layer_set_selected_next(s_menu, false, MenuRowAlignCenter, true); s_scroll_done++; }
  while (s_scroll_done > steps) { menu_layer_set_selected_next(s_menu, true, MenuRowAlignCenter, true); s_scroll_done--; }
  if (ended) s_scroll_done = 0;
}
static void main_appear(Window *w) { touch_input_window_appear(w); }
static void main_disappear(Window *w) { touch_input_window_disappear(w); }

static void main_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  s_menu = menu_layer_create(b);
  menu_layer_set_callbacks(s_menu, NULL, (MenuLayerCallbacks){
    .get_num_sections = num_sections, .get_num_rows = num_rows,
    .get_header_height = header_h, .draw_header = draw_header, .get_cell_height = row_h,
    .draw_row = draw_row, .select_click = on_select, .select_long_click = on_long });
  menu_layer_set_highlight_colors(s_menu, COLOR_ACCENT, GColorWhite);
  menu_layer_set_click_config_onto_window(s_menu, w);
  layer_add_child(root, menu_layer_get_layer(s_menu));

  s_status = text_layer_create(GRect(10, b.size.h / 2 - 30, b.size.w - 20, 60));
  text_layer_set_text_alignment(s_status, GTextAlignmentCenter);
  text_layer_set_font(s_status, s_th.title);
  layer_add_child(root, text_layer_get_layer(s_status));
  update_status();
  if (touch_input_available()) touch_input_attach(w, NULL, main_drag, NULL);
}
static void main_unload(Window *w) {
  touch_input_detach(w);
  menu_layer_destroy(s_menu);
  text_layer_destroy(s_status);
}

int main(void) {
  theme_init();
  s_main = window_create();
  window_set_window_handlers(s_main, (WindowHandlers){ .load = main_load, .unload = main_unload,
                                                       .appear = main_appear, .disappear = main_disappear });
  s_thermo = window_create();
  window_set_window_handlers(s_thermo, (WindowHandlers){ .load = t_load, .unload = t_unload });
  window_set_click_config_provider(s_thermo, t_clicks);
  s_actions = window_create();
  window_set_window_handlers(s_actions, (WindowHandlers){ .load = a_load, .unload = a_unload });
  app_message_register_inbox_received(inbox);
  app_message_open(1200, 64);
  window_stack_push(s_main, true);
  app_event_loop();
  window_destroy(s_actions);
  window_destroy(s_thermo);
  window_destroy(s_main);
}
