#pragma once
#include <pebble.h>

#define COLOR_ACCENT  PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack)
#define COLOR_RUNNING PBL_IF_COLOR_ELSE(GColorIslamicGreen, GColorBlack)

// "Today", "Yesterday" or "Sat 07/11" (localized)
void ui_format_day(time_t t, char *buf, size_t len);
// "2:05" (hours:minutes) or "2:05:31" with seconds
void ui_format_duration(int32_t secs, bool with_seconds, char *buf, size_t len);
// "09:12" in local time
void ui_format_clock(time_t t, char *buf, size_t len);
// Timestamp of the local time hour:minute closest to `ref`.
// past = true: latest occurrence not after `ref`; false: nearest occurrence (within 12h).
time_t ui_resolve_time(int hour, int minute, time_t ref, bool past);
