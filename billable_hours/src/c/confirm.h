#pragma once
#include <pebble.h>

typedef void (*ConfirmCallback)(void *ctx);

// Pebble-style confirmation: `title` (e.g. "Switch to"), `subject` in big
// type (e.g. the project name), optional `detail` line. `cb` runs only if the
// user presses SELECT (DOWN / BACK cancel).
void confirm_push(const char *title, const char *subject, const char *detail,
                  ConfirmCallback cb, void *ctx);
