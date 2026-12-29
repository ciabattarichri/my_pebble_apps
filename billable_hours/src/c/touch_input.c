#include "touch_input.h"

#ifdef HAVE_TOUCH_INPUT

#define TAP_SLOP_PX 12       // a tap moves less than this
#define TAP_MAX_MS 700       // and is shorter than this
#define DRAG_START_PX 10     // vertical movement that starts a drag

typedef struct {
  Window *window;
  TouchTapHandler tap;
  TouchDragHandler drag;
  void *ctx;
} Target;

// At most a few custom windows exist; the one on top receives the input
#define MAX_TARGETS 4
static Target s_targets[MAX_TARGETS];
static Target *s_current;

static bool s_down, s_dragging, s_moved;
static GPoint s_start;
static uint32_t s_start_ms;

static uint32_t now_ms(void) {
  time_t s;
  uint16_t ms;
  time_ms(&s, &ms);
  return (uint32_t)s * 1000 + ms;
}

static void handler(const TouchEvent *e, void *unused) {
  Target *t = s_current;
  if (!t) return;
  switch (e->type) {
    case TouchEvent_Touchdown:
      s_down = true;
      s_dragging = s_moved = false;
      s_start = GPoint(e->x, e->y);
      s_start_ms = now_ms();
      break;
    case TouchEvent_PositionUpdate: {
      if (!s_down) break;
      int dx = e->x - s_start.x, dy = e->y - s_start.y;
      if (abs(dx) > TAP_SLOP_PX || abs(dy) > TAP_SLOP_PX) s_moved = true;
      if (!s_dragging && abs(dy) > DRAG_START_PX && abs(dy) > abs(dx)) s_dragging = true;
      if (s_dragging && t->drag) t->drag(dy, false, t->ctx);
      break;
    }
    case TouchEvent_Liftoff:
      if (!s_down) break;
      s_down = false;
      if (s_dragging) {
        if (t->drag) t->drag(e->y - s_start.y, true, t->ctx);
      } else if (!s_moved && now_ms() - s_start_ms < TAP_MAX_MS && t->tap) {
        t->tap(s_start, t->ctx);
      }
      break;
  }
}

static Target *find(Window *w) {
  for (int i = 0; i < MAX_TARGETS; i++) if (s_targets[i].window == w) return &s_targets[i];
  return NULL;
}

static void appear(Window *w) {
  s_current = find(w);
  s_down = false;
  touch_service_subscribe(handler, NULL);
}

static void disappear(Window *w) {
  if (s_current == find(w)) {
    s_current = NULL;
    touch_service_unsubscribe();
  }
}

bool touch_input_available(void) {
  return touch_service_is_enabled();
}

void touch_input_attach(Window *window, TouchTapHandler tap, TouchDragHandler drag, void *ctx) {
  Target *t = find(NULL);
  if (!t) return;
  t->window = window;
  t->tap = tap;
  t->drag = drag;
  t->ctx = ctx;
  window_set_touch_bridge_disabled(window, true);
}

void touch_input_window_appear(Window *w) { if (find(w)) appear(w); }

void touch_input_window_disappear(Window *w) { disappear(w); }

void touch_input_detach(Window *w) {
  disappear(w);
  Target *t = find(w);
  if (t) memset(t, 0, sizeof(*t));
}

#else

bool touch_input_available(void) { return false; }
void touch_input_attach(Window *window, TouchTapHandler tap, TouchDragHandler drag, void *ctx) {}
void touch_input_window_appear(Window *w) {}
void touch_input_window_disappear(Window *w) {}
void touch_input_detach(Window *w) {}

#endif
