#pragma once
#include <pebble.h>

#define MAX_PROJECTS 12
#define PROJ_NAME_LEN 24
#define MAX_SESSIONS 72

// Session flags
#define SF_DIRTY   0x01  // modified on the watch, not yet sent to the phone
#define SF_DELETED 0x02  // tombstone, removed after the phone receives it

typedef struct {
  uint8_t id;                  // stable id assigned by the phone (1..255)
  char name[PROJ_NAME_LEN];
} Project;

typedef struct __attribute__((packed)) {
  uint32_t id;     // unique, never changes
  uint32_t start;  // unix time (UTC)
  uint32_t end;
  uint8_t proj;    // Project.id
  uint8_t flags;
} Session;

typedef void (*DataChangedCallback)(void);

void data_init(DataChangedCallback on_change);
void data_deinit(void);

// ---- Projects
int data_project_count(void);
const Project *data_project(int index);
const char *data_project_name(uint8_t proj_id);

// ---- Active timer
uint8_t data_active_proj(void);          // 0 = no timer running
time_t data_active_start(void);
// Starts a timer on proj_id. Stops (and records) the running one, if any.
void data_start(uint8_t proj_id);
// Stops the running timer, recording the session as ending at `end`.
// Returns the end actually applied (clamped between start + 1 min and now).
time_t data_stop_at(time_t end);
// Discards the running timer without recording anything.
void data_cancel_active(void);
// Moves the start of the running timer. Returns the value actually applied (clamped).
time_t data_set_active_start(time_t start);
// Lower bound for the start of the running timer (end of the previous activity).
time_t data_active_min_start(void);

// ---- Recorded sessions (only the recent ones are kept on the watch)
// Fills `out` with pointers to non-deleted sessions, newest first. Returns count.
int data_recent_sessions(const Session **out, int max);
const Session *data_session_by_id(uint32_t id);
// Allowed bounds when editing a session (prev/next neighbour, now, running timer)
void data_session_bounds(uint32_t id, time_t *min_start, time_t *max_end);
time_t data_session_set_start(uint32_t id, time_t start);
time_t data_session_set_end(uint32_t id, time_t end);
void data_session_delete(uint32_t id);

// Seconds worked today on proj_id (0 = all projects), running timer included.
int32_t data_today_seconds(uint8_t proj_id);

// Totals for the Summary screen (running timer included). Amounts in cents,
// computed with the hourly rates set on the phone.
void data_totals(int32_t *today_secs, int32_t *today_cents, int32_t *month_secs, int32_t *month_cents);
bool data_have_rates(void);
int32_t data_project_rate(uint8_t proj_id);   // cents per hour
const char *data_currency(void);

// Adds a session by hand. Returns false if it overlaps another session or the
// running timer, or is shorter than a minute.
bool data_add_session(uint8_t proj, time_t start, time_t end);

// ---- Phone sync
bool data_phone_connected(void);
// Ask for confirmation before starting / switching a timer (phone setting)
bool data_confirm_enabled(void);
// Billing period: first day of the month it starts on (1 = calendar month),
// and the local midnight when the current period started
int data_period_day(void);
time_t data_period_start(void);
int data_pending_count(void);
