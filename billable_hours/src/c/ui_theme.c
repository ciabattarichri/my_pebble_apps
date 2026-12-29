#include "ui_theme.h"
#include "ui_common.h"

Theme g_theme;

#define F(key) fonts_get_system_font(key)
#define NARROW (PBL_DISPLAY_WIDTH < 180)   // 144 px wide screens

void theme_init(void) {
  PreferredContentSize size = preferred_content_size();
  if (size >= NumPreferredContentSizes) size = PreferredContentSizeMedium;
  Theme *t = &g_theme;
  t->level = size;

  switch (size) {
    case PreferredContentSizeSmall:
      t->title = F(FONT_KEY_GOTHIC_18_BOLD); t->title_h = 22;
      t->sub = F(FONT_KEY_GOTHIC_14);        t->sub_h = 17;
      t->card_name = F(FONT_KEY_GOTHIC_14_BOLD); t->card_name_h = 18;
      t->card_time = F(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM); t->card_time_h = 30;
      t->card_line = F(FONT_KEY_GOTHIC_14);  t->card_line_h = 18;
      t->picker_title = F(FONT_KEY_GOTHIC_18_BOLD); t->picker_title_h = 24;
      t->picker_day = F(FONT_KEY_GOTHIC_18); t->picker_day_h = 22;
      t->notice = F(FONT_KEY_GOTHIC_18_BOLD);
      break;

    case PreferredContentSizeLarge:
      t->title = F(FONT_KEY_GOTHIC_28_BOLD); t->title_h = 32;
      t->sub = F(FONT_KEY_GOTHIC_24);        t->sub_h = 27;
      t->card_name = F(FONT_KEY_GOTHIC_24_BOLD); t->card_name_h = 28;
      t->card_time = F(NARROW ? FONT_KEY_LECO_32_BOLD_NUMBERS : FONT_KEY_LECO_36_BOLD_NUMBERS);
      t->card_time_h = NARROW ? 36 : 40;
      t->card_line = F(NARROW ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_24);
      t->card_line_h = NARROW ? 22 : 28;
      t->picker_title = F(FONT_KEY_GOTHIC_28_BOLD); t->picker_title_h = 34;
      t->picker_day = F(FONT_KEY_GOTHIC_28); t->picker_day_h = 32;
      t->notice = F(FONT_KEY_GOTHIC_28_BOLD);
      break;

    case PreferredContentSizeExtraLarge:
      t->title = F(FONT_KEY_GOTHIC_28_BOLD); t->title_h = 32;
      t->sub = F(FONT_KEY_GOTHIC_28);        t->sub_h = 31;
      t->card_name = F(FONT_KEY_GOTHIC_28_BOLD); t->card_name_h = 32;
      t->card_time = F(NARROW ? FONT_KEY_LECO_36_BOLD_NUMBERS : FONT_KEY_LECO_42_NUMBERS);
      t->card_time_h = NARROW ? 40 : 46;
      t->card_line = F(FONT_KEY_GOTHIC_24);  t->card_line_h = 28;
      t->picker_title = F(FONT_KEY_GOTHIC_28_BOLD); t->picker_title_h = 34;
      t->picker_day = F(FONT_KEY_GOTHIC_28); t->picker_day_h = 32;
      t->notice = F(FONT_KEY_GOTHIC_28_BOLD);
      break;

    case PreferredContentSizeMedium:
    default:
      t->title = F(FONT_KEY_GOTHIC_24_BOLD); t->title_h = 28;
      // Pebble Time 2 uses larger subtitles at its default size
      t->sub = F(NARROW ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_24);
      t->sub_h = NARROW ? 21 : 26;
      t->card_name = F(FONT_KEY_GOTHIC_18_BOLD); t->card_name_h = 22;
      t->card_time = F(NARROW ? FONT_KEY_LECO_28_LIGHT_NUMBERS : FONT_KEY_LECO_32_BOLD_NUMBERS);
      t->card_time_h = NARROW ? 32 : 36;
      t->card_line = F(NARROW ? FONT_KEY_GOTHIC_14 : FONT_KEY_GOTHIC_18);
      t->card_line_h = NARROW ? 18 : 22;
      t->picker_title = F(FONT_KEY_GOTHIC_24_BOLD); t->picker_title_h = 30;
      t->picker_day = F(FONT_KEY_GOTHIC_24); t->picker_day_h = 28;
      t->notice = F(FONT_KEY_GOTHIC_24_BOLD);
      break;
  }
  t->card_h = t->card_name_h + t->card_time_h + t->card_line_h + 12;
}

int16_t ui_cell_height(int sub_lines) {
  return 6 + g_theme.title_h + sub_lines * g_theme.sub_h + 4;
}

void ui_draw_cell(GContext *ctx, const Layer *cell, const char *title,
                  const char *sub1, const char *sub2, bool dot) {
  GRect b = layer_get_bounds(cell);
  bool hl = menu_cell_layer_is_highlighted(cell);
  int inset = PBL_IF_ROUND_ELSE(18, 6);
  int dot_space = dot ? 16 : 0;
  (void)dot_space;
  int w = b.size.w - 2 * inset - PBL_IF_ROUND_ELSE(0, dot_space);
  GTextAlignment align = PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft);
  // Vertically center the block of text in the row
  int lines_h = g_theme.title_h + (sub1 ? g_theme.sub_h : 0) + (sub2 ? g_theme.sub_h : 0);
  int y = (b.size.h - lines_h) / 2 - g_theme.title_h / 6;

  graphics_context_set_text_color(ctx, hl ? GColorWhite : GColorBlack);
  graphics_draw_text(ctx, title, g_theme.title, GRect(inset, y, w, g_theme.title_h + 6),
                     GTextOverflowModeTrailingEllipsis, align, NULL);
  y += g_theme.title_h;
  if (sub1) {
    graphics_draw_text(ctx, sub1, g_theme.sub, GRect(inset, y, w, g_theme.sub_h + 6),
                       GTextOverflowModeTrailingEllipsis, align, NULL);
    y += g_theme.sub_h;
  }
  if (sub2) {
    graphics_draw_text(ctx, sub2, g_theme.sub, GRect(inset, y, w, g_theme.sub_h + 6),
                       GTextOverflowModeTrailingEllipsis, align, NULL);
  }
  if (dot) {
    graphics_context_set_fill_color(ctx, hl ? GColorWhite : COLOR_RUNNING);
    graphics_fill_circle(ctx, GPoint(b.size.w - PBL_IF_ROUND_ELSE(24, 12), b.size.h / 2), 5);
  }
}
