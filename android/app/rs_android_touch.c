#include "rs_android_touch.h"

#include <math.h>
#include <string.h>

// The button goes down HOLD_MS after the touch, so that a swipe, or the first finger of a two-finger gesture, clicks
// nothing; a finger that lifts before is a click of its own.
enum { HOLD_MS = 150, CLICK_MS = 50, CLICK_MOST = 300, TAP_MS = 300, WHEEL_DP = 28, SLOP_DP = 10, FINGERS = 10 };
enum { ROLL_MS = 16, ROLL_FADE_MS = 400, STILL_MS = 60 };  // a swipe that rests this long at its end doesn't roll on
#define ROLL_LEAST 0.25f  // dp a ms: a slower list stands still

static rs_touch_out g_out;
static float g_dp = 1;
static int g_frame = 16, g_click = CLICK_MS;
static struct { int64_t id; float x, y, x0, y0; } g_f[FINGERS];
static int g_n;
static int64_t g_mouse;                   // the finger that is the mouse, or -1
static int g_pressed;                     // the button is down
static int64_t g_press_at, g_release_at;  // due, or -1
static int g_clicking;                    // the press due is a click's: the finger has lifted
static int g_most, g_moved;  // of this gesture (from the first finger to the last's end): the most fingers, any moved
static int64_t g_since;
static float g_wheel, g_mid;  // the wheel's rest, and the fingers' height as last seen
static int g_wheeling;
static float g_speed;   // of the swipe, px a ms: over its last moves, and what is left of it once the fingers are off
static int64_t g_at;    // the move or the roll before
static int g_rolling;   // a list still rolls after a quick swipe; the touch that stops it clicks nothing

void rs_touch_init(float px_per_dp, const rs_touch_out *out) {
  g_out = *out;
  g_dp = px_per_dp > 0 ? px_per_dp : 1;
  g_n = 0, g_mouse = -1, g_pressed = 0, g_press_at = g_release_at = -1, g_wheeling = g_clicking = g_rolling = 0;
}

int rs_touch_frame(int ms) {
  g_frame = ms < 1 ? 1 : ms > CLICK_MOST / 3 ? CLICK_MOST / 3 : ms;
  return g_click = 3 * g_frame > CLICK_MS ? 3 * g_frame : CLICK_MS;
}

static int find(int64_t id) {
  for (int i = 0; i < g_n; i++)
    if (g_f[i].id == id) return i;
  return -1;
}

static void press(void) {
  g_press_at = -1, g_pressed = 1;
  g_out.button(g_out.u, 1);
}
static void release(void) {
  if (g_pressed) g_out.button(g_out.u, 0);
  g_pressed = 0, g_release_at = -1;
}
// a second finger came, or the touch was taken: the mouse lets go where it was
static void mouse_drop(void) {
  release();
  g_mouse = -1, g_press_at = -1, g_clicking = 0;
}

static void wheel_by(float d) {
  g_wheel += d;
  float step = WHEEL_DP * g_dp;
  // fingers going up bring up what is below
  for (; g_wheel <= -step; g_wheel += step) g_out.wheel(g_out.u, -1);
  for (; g_wheel >= step; g_wheel -= step) g_out.wheel(g_out.u, 1);
}
static void wheel_to(float y, int64_t ms) {
  float d = y - g_mid, dt = ms > g_at ? (float)(ms - g_at) : 1;
  g_speed = ms - g_at > STILL_MS ? d / dt : g_speed + (d / dt - g_speed) * (dt > 30 ? 1 : dt / 30);
  g_mid = y, g_at = ms;
  wheel_by(d);
}

void rs_touch_down(int64_t id, float x, float y, int64_t ms) {
  rs_touch_tick(ms);
  if (find(id) >= 0 || g_n == FINGERS) return;
  int stops = g_rolling;
  g_rolling = 0;
  if (!g_n) {
    if (g_clicking && g_press_at >= 0) press();  // (the click before, not made yet)
    release();
    g_speed = 0, g_at = ms;
    g_most = 0, g_moved = 0, g_since = ms, g_wheeling = g_clicking = 0;
  }
  g_f[g_n].id = id, g_f[g_n].x = g_f[g_n].x0 = x, g_f[g_n].y = g_f[g_n].y0 = y;
  if (++g_n > g_most) g_most = g_n;
  if (g_n == 1 && stops) {
    g_mouse = id, g_press_at = -1, g_wheeling = 1, g_moved = 1;  // (a swipe goes on from there)
    g_wheel = 0, g_mid = y;
  } else if (g_n == 1) {
    g_mouse = id, g_press_at = ms + HOLD_MS;
    g_wheel = 0, g_mid = y;
    g_out.move(g_out.u, x, y);
  } else {
    mouse_drop();
    g_wheeling = 0, g_wheel = 0, g_mid = (g_f[0].y + g_f[1].y) / 2;
  }
}

void rs_touch_move(int64_t id, float x, float y, int64_t ms) {
  rs_touch_tick(ms);
  int i = find(id);
  if (i < 0) return;
  g_f[i].x = x, g_f[i].y = y;
  float dx = x - g_f[i].x0, dy = y - g_f[i].y0;
  if (hypotf(dx, dy) > SLOP_DP * g_dp) g_moved = 1;
  if (id == g_mouse) {
    if (g_wheeling) wheel_to(y, ms);
    else if (g_pressed) g_out.move(g_out.u, x, y);
    else if (g_moved && fabsf(dy) > fabsf(dx)) g_wheeling = 1, g_press_at = -1, wheel_to(y, ms);
    else if (g_moved) press(), g_out.move(g_out.u, x, y);  // (pressed where it came down: the pointer is there)
    return;
  }
  if (g_n != 2 || g_most != 2) return;
  float mid = (g_f[0].y + g_f[1].y) / 2;
  if (!g_wheeling) {
    if (!g_moved) return;
    g_wheeling = 1;
    g_out.move(g_out.u, (g_f[0].x + g_f[1].x) / 2, mid);  // the wheel is the list's that the fingers are on
  }
  wheel_to(mid, ms);
}

void rs_touch_up(int64_t id, float x, float y, int64_t ms) {
  rs_touch_tick(ms);
  int i = find(id);
  if (i < 0) return;
  int64_t since = g_since;
  if (g_n == 1 && g_wheeling && ms - g_at <= STILL_MS && fabsf(g_speed) > ROLL_LEAST * g_dp) g_rolling = 1, g_at = ms;
  memmove(&g_f[i], &g_f[i + 1], (size_t)(g_n - 1 - i) * sizeof g_f[0]);
  g_n--;
  if (id == g_mouse) {
    if (g_pressed) {
      g_out.move(g_out.u, x, y);
      release();
    } else if (!g_wheeling) {  // a tap: a click
      g_clicking = 1, g_press_at = since + 3 * g_frame > ms ? since + 3 * g_frame : ms;
      rs_touch_tick(ms);
    }
    g_mouse = -1;
  }
  if (g_n || g_moved || ms - g_since > TAP_MS) return;
  if (g_most == 2) g_out.escape(g_out.u);
  if (g_most == 3) g_out.bar(g_out.u);
}

void rs_touch_cancel(void) {
  mouse_drop();
  g_rolling = 0;
  g_n = 0, g_most = 0;
}

int64_t rs_touch_tick(int64_t ms) {
  if (g_press_at >= 0 && ms >= g_press_at) {
    press();
    if (g_clicking) g_clicking = 0, g_release_at = ms + g_click;
  }
  if (g_release_at >= 0 && ms >= g_release_at) release();
  if (g_rolling) {
    for (; g_rolling && ms - g_at >= ROLL_MS; g_at += ROLL_MS) {
      wheel_by(g_speed * ROLL_MS);
      g_speed *= 1 - (float)ROLL_MS / ROLL_FADE_MS;
      if (fabsf(g_speed) < ROLL_LEAST * g_dp) g_rolling = 0;
    }
    if (g_rolling) return ROLL_MS - (ms - g_at);
  }
  int64_t due = g_press_at >= 0 ? g_press_at : g_release_at;
  return due < 0 ? -1 : due - ms;
}
