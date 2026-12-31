// The touch screen as the games' mouse, wheel and keys. The iOS app's (ios/app/rs_ios_app.m), and a swipe as well:
//   a tap             a click where the finger came down
//   one finger held, or moved sideways  the mouse with the left button held until it lifts (a slider, a scroll bar)
//   one finger up or down, two fingers  the wheel, a step for each WHEEL_DP: a list follows the finger,
//                     and rolls on after a quick swipe
//   two-finger tap    Escape
//   three-finger tap  the key bar shown or hidden
// Plain C with the time given to it, so that a test runs it anywhere (android/test/touch_test.c). One thread.
#ifndef RS_ANDROID_TOUCH_H
#define RS_ANDROID_TOUCH_H

#include <stdint.h>

typedef struct {  // what comes out of it; x and y as the fingers' own
  void (*move)(void *u, float x, float y);
  void (*button)(void *u, int down);
  void (*wheel)(void *u, int steps);  // + up
  void (*escape)(void *u);
  void (*bar)(void *u);
  void *u;
} rs_touch_out;

void rs_touch_init(float px_per_dp, const rs_touch_out *out);
// The game looks at its mouse and keys once a frame: with frames of MS a press lasts three of them, 50 ms at least, and
// a click comes as long after the pointer got there: the Mac game's menus take some frames to see what is under it, and
// a click before that is on what was selected. Returns the press's length, for the keys made of touches too.
int rs_touch_frame(int ms);
void rs_touch_down(int64_t finger, float x, float y, int64_t ms);
void rs_touch_move(int64_t finger, float x, float y, int64_t ms);
void rs_touch_up(int64_t finger, float x, float y, int64_t ms);
void rs_touch_cancel(void);         // the system took the touch (a gesture of its own, another window)
int64_t rs_touch_tick(int64_t ms);  // what is due by now (a held finger's press, a click); ms until the next, or -1
#endif
