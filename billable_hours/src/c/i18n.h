#pragma once
#include <pebble.h>

// Language setting (chosen on the phone)
typedef enum { LANG_AUTO = 0, LANG_EN = 1, LANG_IT = 2 } LangSetting;

typedef enum {
  T_PROJECTS,
  T_MORE,
  T_NO_PROJECTS,
  T_SETUP_ON_PHONE,
  T_TODAY_FMT,          // "Today %s"
  T_RUNNING_TODAY_FMT,  // "Running · today %s"
  T_SINCE_FMT,          // "since %s · today %s"
  T_RECENT_SESSIONS,
  T_FIX_OR_DELETE,
  T_HOURS_FMT,          // "%s h"
  T_PHONE,
  T_SYNCED,
  T_SENDING_FMT,
  T_OFFLINE,
  T_OFFLINE_PENDING_FMT,
  T_STOP_NOW,
  T_STOP_AT,
  T_EDIT_START,
  T_EDIT_END,
  T_CANCEL_TIMER,
  T_START_NOW,
  T_STARTED_AT,
  T_DELETE,
  T_TITLE_STOPPED_AT,
  T_TITLE_STARTED_AT,
  T_TITLE_START,
  T_TITLE_END,
  T_NO_SESSIONS,
  T_OLDER_ON_PHONE,
  T_TODAY,
  T_YESTERDAY,
  T_REMOVED,
  T_IDLE_FMT,           // "Idle · today %s"
  T_ADJUSTED_FMT,       // "Adjusted to\n%s %s" (day, time)
  T_SUMMARY,
  T_SUMMARY_SUB,
  T_THIS_MONTH,
  T_THIS_PERIOD,
  T_CREATE,
  T_TITLE_NEW_START,
  T_TITLE_NEW_END,
  T_Q_ADD,
  T_OVERLAP,
  T_Q_START,
  T_Q_SWITCH,
  T_STOPS_FMT,          // "Stops %s"
  T_COUNT
} TextId;

void i18n_init(void);
void i18n_set(LangSetting setting);
const char *tr(TextId id);
const char *tr_weekday(int wday);  // 0 = Sunday
bool i18n_is_italian(void);
