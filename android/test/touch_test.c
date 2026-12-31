// The touch screen's gestures (android/app/rs_android_touch.c), anywhere: cc -Iandroid/app touch_test.c
// rs_android_touch.c -lm
#include <stdio.h>
#include <string.h>

#include "rs_android_touch.h"

static char g_log[400];
static void say(const char *s) { strcat(strcat(g_log, *g_log ? " " : ""), s); }
static void move(void *u, float x, float y) { (void)u; char b[32]; snprintf(b, sizeof b, "m%.0f,%.0f", x, y); say(b); }
static void button(void *u, int d) { (void)u; say(d ? "down" : "up"); }
static void wheel(void *u, int s) { (void)u; say(s > 0 ? "w+" : "w-"); }
static void escape(void *u) { (void)u; say("esc"); }
static void bar(void *u) { (void)u; say("bar"); }
static int g_bad;
static void expect(const char *what, const char *want) {
  if (strcmp(g_log, want)) g_bad++, printf("FAIL %s: \"%s\", not \"%s\"\n", what, g_log, want);
  else printf("ok   %s: %s\n", what, want);
  *g_log = 0;
}

int main(void) {
  rs_touch_out o = {move, button, wheel, escape, bar, NULL};
  rs_touch_init(2, &o);
  if (rs_touch_frame(16) != 50) g_bad++, printf("FAIL a press at 60 frames a second\n");
  rs_touch_down(1, 10, 10, 0), rs_touch_up(1, 11, 10, 60), rs_touch_tick(110);
  expect("a tap is a click where the finger came down", "m10,10 down up");
  rs_touch_down(1, 10, 10, 200), rs_touch_up(1, 10, 10, 202);
  if (rs_touch_tick(205) != 43) g_bad++, printf("FAIL the click's wait\n");
  rs_touch_tick(248);
  if (rs_touch_tick(252) != 46) g_bad++, printf("FAIL the click's end\n");
  rs_touch_tick(298);
  expect("a tap of 2 ms clicks three frames after the pointer moved", "m10,10 down up");
  if (rs_touch_frame(50) != 150) g_bad++, printf("FAIL a press at 20 frames a second\n");
  rs_touch_down(1, 10, 10, 300), rs_touch_up(1, 10, 10, 301), rs_touch_down(1, 90, 90, 320),
      rs_touch_up(1, 90, 90, 400), rs_touch_tick(500);
  expect("a second tap waits for no first one", "m10,10 down up m90,90 down");
  rs_touch_tick(650), expect("a press lasts three slow frames", "up");
  rs_touch_frame(16);
  rs_touch_down(1, 10, 10, 1000);
  if (rs_touch_tick(1020) != 130) g_bad++, printf("FAIL the next due\n");
  rs_touch_tick(1150), rs_touch_move(1, 10, 60, 1200), rs_touch_up(1, 10, 70, 1300);
  expect("a finger held first is a drag, up and down too", "m10,10 down m10,60 m10,70 up");
  rs_touch_down(1, 10, 10, 1400), rs_touch_move(1, 20, 12, 1410), rs_touch_move(1, 50, 14, 1420),
      rs_touch_up(1, 60, 14, 1500);
  expect("a finger moved sideways is a drag at once", "m10,10 down m50,14 m60,14 up");
  rs_touch_down(1, 10, 300, 1600);
  for (int i = 1; i <= 12; i++) rs_touch_move(1, 10, 300 - 10 * i, 1600 + 10 * i);
  rs_touch_up(1, 10, 180, 1800), rs_touch_tick(1900);
  expect("a finger swiped up 60 dp is two wheel steps down, and no click", "m10,300 w- w-");
  rs_touch_down(1, 10, 600, 1950);
  for (int i = 1; i <= 10; i++) rs_touch_move(1, 10, 600 - 30 * i, 1950 + 10 * i);
  rs_touch_up(1, 10, 300, 2055), *g_log = 0;
  int64_t t = 2055, d;
  while ((d = rs_touch_tick(t)) >= 0 && t < 9000) t += d;
  int steps = 0;
  for (const char *c = g_log; (c = strstr(c, "w-")); c++) steps++;
  if (steps < 10 || steps > 25 || t > 3500)
    g_bad++, printf("FAIL a quick swipe rolls on: %d steps, %d ms\n", steps, (int)(t - 2055));
  else printf("ok   a quick swipe rolls on: %d steps in %d ms\n", steps, (int)(t - 2055));
  *g_log = 0;
  rs_touch_down(1, 10, 600, 9000);
  for (int i = 1; i <= 10; i++) rs_touch_move(1, 10, 600 - 30 * i, 9000 + 10 * i);
  rs_touch_up(1, 10, 300, 9105), rs_touch_tick(9140), *g_log = 0;
  rs_touch_down(1, 10, 300, 9140), rs_touch_up(1, 10, 300, 9200), rs_touch_tick(9400);
  expect("a touch stops it, and clicks nothing", "");
  rs_touch_down(1, 10, 100, 12000), rs_touch_down(2, 30, 100, 12030), rs_touch_up(1, 10, 100, 12100),
      rs_touch_up(2, 30, 100, 12110);
  expect("two fingers tapped are Escape, and click nothing", "m10,100 esc");
  rs_touch_down(1, 10, 100, 13000), rs_touch_down(2, 30, 100, 13010), rs_touch_down(3, 50, 100, 13020);
  rs_touch_up(1, 10, 100, 13100), rs_touch_up(2, 30, 100, 13110), rs_touch_up(3, 50, 100, 13120);
  expect("three fingers tapped are the key bar", "m10,100 bar");
  rs_touch_down(1, 10, 300, 14000), rs_touch_down(2, 30, 300, 14010);
  for (int i = 1; i <= 12; i++)
    rs_touch_move(1, 10, 300 - 10 * i, 14010 + 10 * i), rs_touch_move(2, 30, 300 - 10 * i, 14010 + 10 * i);
  rs_touch_up(1, 10, 180, 14200), rs_touch_up(2, 30, 180, 14210);
  expect("two fingers up 60 dp are two wheel steps down, and no Escape", "m10,300 m20,275 w- w-");
  rs_touch_down(1, 10, 10, 15000), rs_touch_tick(15150), rs_touch_down(2, 90, 10, 15200), rs_touch_up(2, 90, 10, 15600),
      rs_touch_up(1, 10, 10, 15700);
  expect("a second finger lets the button go; a slow one is no tap", "m10,10 down up");
  rs_touch_down(1, 10, 10, 16000), rs_touch_tick(16170), rs_touch_cancel(), rs_touch_up(1, 10, 10, 16200);
  expect("a touch the system takes lets go", "m10,10 down up");
  printf(g_bad ? "%d FAILED\n" : "all passed\n", g_bad);
  return g_bad != 0;
}
