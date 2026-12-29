#include "confirm.h"
#include "ui_common.h"
#include "ui_theme.h"
#include "i18n.h"

// Buttons only (the touch screen is used just to scroll the main list):
// SELECT confirms, DOWN or BACK cancel.
#define BAR_W 30

typedef struct {
  Window *window;
  Layer *layer;
  char title[32], subject[32], detail[48];
  ConfirmCallback cb;
  void *ctx;
} Confirm;

static void draw_check(GContext *ctx, GPoint c) {
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_line(ctx, GPoint(c.x - 7, c.y), GPoint(c.x - 2, c.y + 5));
  graphics_draw_line(ctx, GPoint(c.x - 2, c.y + 5), GPoint(c.x + 7, c.y - 6));
}

__attribute__((unused)) static void draw_cross(GContext *ctx, GPoint c) {
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_line(ctx, GPoint(c.x - 5, c.y - 5), GPoint(c.x + 5, c.y + 5));
  graphics_draw_line(ctx, GPoint(c.x - 5, c.y + 5), GPoint(c.x + 5, c.y - 5));
}

static void update_proc(Layer *layer, GContext *ctx) {
  Confirm *c = window_get_user_data(layer_get_window(layer));
  GRect b = layer_get_bounds(layer);
  int right = PBL_IF_ROUND_ELSE(0, BAR_W);
  int inset = PBL_IF_ROUND_ELSE(24, 8);
  int w = b.size.w - 2 * inset - right;

  // Center the text block vertically
  int h = g_theme.sub_h + g_theme.title_h * 2 + (c->detail[0] ? g_theme.sub_h + 6 : 0);
  int y = (b.size.h - h) / 2 - 6;
  if (y < PBL_IF_ROUND_ELSE(20, 4)) y = PBL_IF_ROUND_ELSE(20, 4);

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, c->title, g_theme.sub, GRect(inset, y, w, g_theme.sub_h + 4),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  y += g_theme.sub_h + 2;
  graphics_draw_text(ctx, c->subject, g_theme.title, GRect(inset, y, w, g_theme.title_h * 2 + 4),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  GSize used = graphics_text_layout_get_content_size(c->subject, g_theme.title,
                                                     GRect(0, 0, w, g_theme.title_h * 2 + 4),
                                                     GTextOverflowModeWordWrap, GTextAlignmentCenter);
  y += used.h + 8;
  if (c->detail[0]) {
    graphics_draw_text(ctx, c->detail, g_theme.sub, GRect(inset, y, w, g_theme.sub_h * 2 + 4),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  }

  // Action bar: check next to SELECT, cross next to DOWN
#ifdef PBL_ROUND
  graphics_context_set_stroke_color(ctx, GColorWhite);
  draw_check(ctx, GPoint(b.size.w - 18, b.size.h / 2));
#else
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, GRect(b.size.w - BAR_W, 0, BAR_W, b.size.h), 0, GCornerNone);
  graphics_context_set_stroke_color(ctx, COLOR_ACCENT);
  draw_check(ctx, GPoint(b.size.w - BAR_W / 2, b.size.h / 2));
  draw_cross(ctx, GPoint(b.size.w - BAR_W / 2, b.size.h - 26));
#endif
}

static void select_click(ClickRecognizerRef r, void *ctx) {
  Confirm *c = ctx;
  ConfirmCallback cb = c->cb;
  void *cbctx = c->ctx;
  window_stack_remove(c->window, true);
  if (cb) cb(cbctx);
}

static void cancel_click(ClickRecognizerRef r, void *ctx) {
  Confirm *c = ctx;
  window_stack_remove(c->window, true);
}

static void click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, cancel_click);
  window_single_click_subscribe(BUTTON_ID_BACK, cancel_click);
}

static void window_load(Window *w) {
  Confirm *c = window_get_user_data(w);
  Layer *root = window_get_root_layer(w);
  c->layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(c->layer, update_proc);
  layer_add_child(root, c->layer);
}

static void window_unload(Window *w) {
  Confirm *c = window_get_user_data(w);
  layer_destroy(c->layer);
  window_destroy(w);
  free(c);
}

void confirm_push(const char *title, const char *subject, const char *detail,
                  ConfirmCallback cb, void *ctx) {
  Confirm *c = calloc(1, sizeof(Confirm));
  strncpy(c->title, title, sizeof(c->title) - 1);
  strncpy(c->subject, subject, sizeof(c->subject) - 1);
  if (detail) strncpy(c->detail, detail, sizeof(c->detail) - 1);
  c->cb = cb;
  c->ctx = ctx;
  c->window = window_create();
  window_set_background_color(c->window, COLOR_ACCENT);
  window_set_user_data(c->window, c);
  window_set_click_config_provider_with_context(c->window, click_config, c);
  window_set_window_handlers(c->window, (WindowHandlers) {
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(c->window, true);
}
