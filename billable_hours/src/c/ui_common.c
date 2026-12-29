#include "ui_common.h"
#include "i18n.h"

void ui_format_day(time_t t, char *buf, size_t len) {
  time_t today = time_start_of_today();
  if (t >= today && t < today + SECONDS_PER_DAY) {
    snprintf(buf, len, "%s", tr(T_TODAY));
  } else if (t >= today - SECONDS_PER_DAY && t < today) {
    snprintf(buf, len, "%s", tr(T_YESTERDAY));
  } else {
    struct tm *tm = localtime(&t);
    snprintf(buf, len, "%s %02d/%02d", tr_weekday(tm->tm_wday), tm->tm_mday, tm->tm_mon + 1);
  }
}

void ui_format_duration(int32_t secs, bool with_seconds, char *buf, size_t len) {
  if (secs < 0) secs = 0;
  int h = secs / 3600, m = (secs / 60) % 60, s = secs % 60;
  if (with_seconds) snprintf(buf, len, "%d:%02d:%02d", h, m, s);
  else snprintf(buf, len, "%d:%02d", h, m);
}

void ui_format_clock(time_t t, char *buf, size_t len) {
  struct tm *tm = localtime(&t);
  snprintf(buf, len, "%02d:%02d", tm->tm_hour, tm->tm_min);
}

time_t ui_resolve_time(int hour, int minute, time_t ref, bool past) {
  // Deliberately avoids mktime(): work relative to `ref` using the local
  // broken-down time, so the result is right whatever the timezone.
  struct tm *tm = localtime(&ref);
  int32_t ref_secs = tm->tm_hour * 3600 + tm->tm_min * 60 + tm->tm_sec;
  time_t c = ref - ref_secs + hour * 3600 + minute * 60;
  if (past) {
    if (c > ref) c -= SECONDS_PER_DAY;
    return c;
  }
  if (c - ref > SECONDS_PER_DAY / 2) c -= SECONDS_PER_DAY;
  else if (ref - c > SECONDS_PER_DAY / 2) c += SECONDS_PER_DAY;
  return c;
}
