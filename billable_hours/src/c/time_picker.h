#pragma once
#include <pebble.h>

typedef enum {
  RESOLVE_PAST,     // latest occurrence of HH:MM not after "now"
  RESOLVE_NEAREST,  // occurrence of HH:MM nearest to the initial value
  RESOLVE_AFTER,    // first occurrence of HH:MM after a reference time (within 24h)
} TimeResolve;

typedef void (*TimePickedCallback)(time_t t, void *ctx);

// Pushes a Pebble-style HH:MM picker. `cb` is called only on confirmation.
void time_picker_push(const char *title, time_t initial, TimeResolve mode,
                      TimePickedCallback cb, void *ctx);
// RESOLVE_AFTER: the picked time is the first HH:MM after `after`
void time_picker_push_after(const char *title, time_t initial, time_t after,
                            TimePickedCallback cb, void *ctx);
