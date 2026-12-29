#pragma once
#include <pebble.h>

// Raw touch input. The touch screen is used ONLY to scroll the main list by
// dragging: the system "touch bridge" (which turns taps into SELECT presses)
// is never enabled, so an accidental tap cannot start or change anything.
#if defined(PBL_TOUCH) && defined(_PBL_API_EXISTS_touch_service_subscribe) && \
    defined(_PBL_API_EXISTS_window_set_touch_bridge_disabled)
#define HAVE_TOUCH_INPUT 1
#endif

typedef void (*TouchTapHandler)(GPoint p, void *ctx);
// dy: vertical movement since the drag started (negative = up); ended = finger lifted
typedef void (*TouchDragHandler)(int dy, bool ended, void *ctx);

// true if the watch has a touch screen and it is enabled
bool touch_input_available(void);
// Call from the window's load handler: disables the system bridge on it and
// delivers taps/drags while the window is on screen.
void touch_input_attach(Window *window, TouchTapHandler tap, TouchDragHandler drag, void *ctx);

// Call from the window's appear / disappear handlers
void touch_input_window_appear(Window *w);
void touch_input_window_disappear(Window *w);
// Call from the window's unload handler
void touch_input_detach(Window *w);
