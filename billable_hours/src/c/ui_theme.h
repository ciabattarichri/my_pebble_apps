#pragma once
#include <pebble.h>

// Fonts and sizes that follow the watch "Text Size" setting
// (Settings > Display > Text Size), via preferred_content_size().
typedef struct {
  int level;                 // PreferredContentSize (Small .. ExtraLarge)
  GFont title, sub;          // list rows
  int16_t title_h, sub_h;    // line heights used for layout
  GFont card_name, card_time, card_line;
  int16_t card_name_h, card_time_h, card_line_h, card_h;
  GFont picker_title, picker_day;
  int16_t picker_title_h, picker_day_h;
  GFont notice;
} Theme;

extern Theme g_theme;

void theme_init(void);

// Height of a list row with a title and `sub_lines` subtitle lines
int16_t ui_cell_height(int sub_lines);
// Draws a list row: bold title + up to two subtitle lines (NULL to skip).
// `dot` draws the "running" marker on the right.
void ui_draw_cell(GContext *ctx, const Layer *cell, const char *title,
                  const char *sub1, const char *sub2, bool dot);
