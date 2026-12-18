// Host test of the game window's rules (win-x86/app/lp_screen.c): the mode a style or a back
// buffer means, the RS_FULLSCREEN override, the window size on a small screen, the pointer
// mapping into a letterboxed back buffer, RS_WINDOW_ANY_SHAPE and the resolution a resized window
// asks for, and the rectangle a back buffer fills in a window (Linux's letterbox). Prints "N passed, 0 failed".
//
//   cc -I win-x86/app win-x86/test/lp_screen_test.c win-x86/app/lp_screen.c -o lp_screen_test
#include <stdio.h>

#include "lp_screen.h"

static int passed, failed;
#define CHECK(c, ...)                         \
  do {                                        \
    if (c) passed++;                          \
    else {                                    \
      failed++;                               \
      printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      printf(__VA_ARGS__);                    \
      printf("\n");                           \
    }                                         \
  } while (0)

int main(void) {
  // RS_FULLSCREEN
  CHECK(lp_force_mode(NULL) == -1 && lp_force_mode("") == -1, "unset: the game decides");
  CHECK(lp_force_mode("1") == 1 && lp_force_mode("yes") == 1, "1: full screen");
  CHECK(lp_force_mode("0") == 0, "0: windowed");

  // the styles the game sets (seen in its runs): Fullscreen=1 and Fullscreen=0
  CHECK(lp_style_full(0x90000000u), "WS_POPUP | WS_VISIBLE is full screen");
  CHECK(!lp_style_full(0x10ca0000u), "caption, sysmenu, minimize box is a window");
  CHECK(!lp_style_full(0x00ca0000u), "the creation style is a window");
  CHECK(!lp_style_full(0x80c00000u), "a popup with a caption is a window");

  // a new device: the desktop-sized back buffer of Fullscreen=1, the 1280x720 of Fullscreen=0
  CHECK(lp_initial_full(-1, 1, 1470, 956, 1470, 956), "desktop-sized back buffer: full screen");
  CHECK(!lp_initial_full(-1, 1, 1280, 720, 1470, 956), "1280x720 on 1470x956: windowed");
  CHECK(lp_initial_full(-1, 0, 1280, 720, 1470, 956), "a full-screen device (Fullscreen=2): full screen");
  CHECK(!lp_initial_full(0, 1, 1470, 956, 1470, 956), "RS_FULLSCREEN=0 wins");
  CHECK(!lp_initial_full(0, 0, 1280, 720, 1470, 956), "RS_FULLSCREEN=0 wins over a full-screen device");
  CHECK(lp_initial_full(1, 1, 1280, 720, 1470, 956), "RS_FULLSCREEN=1 wins");

  // window sizes: 1280x720 fits a 1470x956-point screen as it is (content area 1470x894)
  double w, h;
  lp_fit_window(1280, 720, 1, 1470, 894, &w, &h);
  CHECK(w == 1280 && h == 720, "1280x720 at 1x: %gx%g", w, h);
  // the old bug: a 1920x1080 window on that screen; now shrunk, aspect kept
  lp_fit_window(1920, 1080, 1, 1470, 894, &w, &h);
  CHECK(w == 1470 && h == 826, "1920x1080 shrunk to 1470x826: %gx%g", w, h);
  // a desktop-sized back buffer windowed (RS_FULLSCREEN=0 with Fullscreen=1): height-bound
  lp_fit_window(1470, 956, 1, 1470, 894, &w, &h);
  CHECK(w == 1374 && h == 894, "1470x956 into 1470x894: %gx%g", w, h);
  // RS_METAL_RETINA=1: pixels at scale 2 are half as many points
  lp_fit_window(2560, 1440, 2, 1470, 894, &w, &h);
  CHECK(w == 1280 && h == 720, "2560x1440 at 2x: %gx%g", w, h);
  lp_fit_window(0, 0, 0, 0, 0, &w, &h);
  CHECK(w >= 1 && h >= 1, "degenerate sizes stay positive");
  // RS_METAL_SCALE: game pixels at 0.5 and 0.75 per point are twice and 4/3 as many points
  lp_fit_window(640, 360, 0.5, 1470, 894, &w, &h);
  CHECK(w == 1280 && h == 720, "640x360 at 0.5: %gx%g", w, h);
  lp_fit_window(960, 540, 0.75, 1470, 894, &w, &h);
  CHECK(w == 1280 && h == 720, "960x540 at 0.75: %gx%g", w, h);

  // the pointer: a 1280x720 back buffer in a 1000x400 view is 711x400 points, 144.5 points in
  int32_t x, y;
  double k;
  lp_view_to_pixels(500, 200, 1000, 400, 1280, 720, &x, &y, &k);
  CHECK(x == 640 && y == 360, "centre -> centre: %d,%d", x, y);
  CHECK(k > 0.555 && k < 0.556, "scale 400/720: %g", k);
  lp_view_to_pixels(10, 10, 1000, 400, 1280, 720, &x, &y, &k);
  CHECK(x == 0 && y == 18, "left bar clamps to column 0: %d,%d", x, y);
  lp_view_to_pixels(999, 399.9, 1000, 400, 1280, 720, &x, &y, &k);
  CHECK(x == 1279 && y == 719, "bottom right clamps: %d,%d", x, y);
  // same shape: one to one at 1x
  lp_view_to_pixels(100.5, 50.5, 1280, 720, 1280, 720, &x, &y, &k);
  CHECK(x == 100 && y == 50 && k == 1, "1:1: %d,%d %g", x, y, k);
  // a full screen of another shape (1280x720 on 1470x956): bars top and bottom
  lp_view_to_pixels(735, 64, 1470, 956, 1280, 720, &x, &y, &k);
  CHECK(x == 640 && y == 0, "top bar clamps to row 0: %d,%d", x, y);

  // RS_WINDOW_ANY_SHAPE: on unless 0, n or f, as on the Mac
  CHECK(lp_any_shape(NULL) && lp_any_shape("") && lp_any_shape("1") && lp_any_shape("yes"), "on by default");
  CHECK(!lp_any_shape("0") && !lp_any_shape("no") && !lp_any_shape("false") && !lp_any_shape("N"), "0, no, false: off");

  // a resized window's resolution: whole points at 1x, whole pixels at 2x
  int rw, rh;
  CHECK(lp_follow_size(1152, 720, 1, 1280, 720, &rw, &rh) && rw == 1152 && rh == 720, "16:10 window: %dx%d", rw, rh);
  CHECK(!lp_follow_size(1280, 720, 1, 1280, 720, &rw, &rh), "the back buffer's own size asks for nothing");
  CHECK(lp_follow_size(1279.5, 719.5, 1, 1280, 720, &rw, &rh) && rw == 1279 && rh == 719, "half points: %dx%d", rw, rh);
  CHECK(!lp_follow_size(1280, 720, 2, 2560, 1440, &rw, &rh), "RS_METAL_RETINA=1: pixels, 2560x1440 is the same");
  CHECK(lp_follow_size(1470, 956, 2, 2560, 1440, &rw, &rh) && rw == 2940 && rh == 1912, "macOS full screen at 2x: %dx%d", rw, rh);
  CHECK(lp_follow_size(0.4, 0, 0, 1280, 720, &rw, &rh) && rw == 1 && rh == 1, "never below 1x1: %dx%d", rw, rh);
  // RS_METAL_SCALE: whole pixels of the window's points at the scale
  CHECK(lp_follow_size(641, 361, 0.5, 1280, 720, &rw, &rh) && rw == 320 && rh == 180, "641x361 at 0.5: %dx%d", rw, rh);
  CHECK(lp_follow_size(641, 361, 0.75, 1280, 720, &rw, &rh) && rw == 480 && rh == 270, "641x361 at 0.75: %dx%d", rw,
        rh);
  CHECK(!lp_follow_size(1280, 720, 0.5, 640, 360, &rw, &rh), "at 0.5 a 1280x720 window is the 640x360 back buffer");

  // the upscale: a back buffer to the screen's pixels, no more than the screen has (lp_output_size)
  CHECK(lp_output_size(1470, 956, 2, 1, 1470, 956, &rw, &rh) && rw == 2940 && rh == 1912, "points at 2x: %dx%d", rw,
        rh);
  CHECK(lp_output_size(1280, 720, 2, 1, 1470, 956, &rw, &rh) && rw == 2560 && rh == 1440, "a window at 2x: %dx%d", rw,
        rh);
  CHECK(!lp_output_size(2940, 1912, 2, 2, 1470, 956, &rw, &rh) && rw == 2940, "RS_METAL_RETINA=1: the pixels already");
  CHECK(!lp_output_size(1280, 720, 1, 1, 1920, 1080, &rw, &rh), "a 1x screen: nothing to scale");
  // a back buffer larger than the screen in points (Fullscreen=2 at 1920x1080, RS_D3D9_DISPLAY): capped
  CHECK(lp_output_size(1920, 1080, 2, 1, 1470, 956, &rw, &rh) && rw == 2940 && rh == 1654, "capped: %dx%d", rw, rh);
  CHECK(lp_output_size(735, 478, 2, 0.5, 1470, 956, &rw, &rh) && rw == 2940 && rh == 1912, "0.5 at 2x: %dx%d", rw, rh);
  CHECK(lp_output_size(1102, 717, 2, 0.75, 1470, 956, &rw, &rh) && rw == 2939 && rh == 1912, "0.75 at 2x: %dx%d", rw,
        rh);
  CHECK(lp_output_size(640, 360, 1, 0.5, 1280, 720, &rw, &rh) && rw == 1280 && rh == 720, "0.5 at 1x: %dx%d", rw, rh);
  CHECK(lp_output_size(1280, 720, 2, 1, 0, 0, &rw, &rh) && rw == 2560, "no screen: no cap");
  CHECK(!lp_output_size(0, 0, 2, 1, 1470, 956, &rw, &rh), "degenerate sizes: nothing");
  // more pixels than the screen has (supersampling): scaled down to them
  CHECK(lp_output_size(2560, 1440, 1, 2, 1280, 720, &rw, &rh) && rw == 1280 && rh == 720, "2 at 1x: %dx%d", rw, rh);
  CHECK(lp_output_size(1920, 1080, 1, 1.5, 1280, 720, &rw, &rh) && rw == 1280 && rh == 720, "1.5 at 1x: %dx%d", rw,
        rh);
  CHECK(lp_output_size(5880, 3824, 2, 4, 1470, 956, &rw, &rh) && rw == 2940 && rh == 1912,
        "RS_METAL_RETINA=1 at 2: %dx%d", rw, rh);
  CHECK(lp_output_size(2205, 1434, 2, 1.5, 1470, 956, &rw, &rh) && rw == 2940 && rh == 1912,
        "1.5 at 2x: still fewer than the screen's, up: %dx%d", rw, rh);
  CHECK(lp_output_size(1920, 1080, 1, 1, 1280, 720, &rw, &rh) && rw == 1280 && rh == 720,
        "a back buffer larger than a 1x screen: down to it, %dx%d", rw, rh);

  // the rectangle a back buffer fills in a window, letterboxed (Linux draws it so): x, y from the bottom left
  int r[4];
  lp_letterbox(1280, 720, 1920, 1080, r);
  CHECK(r[0] == 0 && r[1] == 0 && r[2] == 1920 && r[3] == 1080, "the same shape fills it: %d,%d %dx%d", r[0], r[1], r[2],
        r[3]);
  lp_letterbox(1280, 720, 1000, 1000, r);
  CHECK(r[0] == 0 && r[1] == 218 && r[2] == 1000 && r[3] == 563, "a taller window: bars above and below: %d,%d %dx%d",
        r[0], r[1], r[2], r[3]);
  lp_letterbox(800, 600, 1920, 1080, r);
  CHECK(r[0] == 240 && r[1] == 0 && r[2] == 1440 && r[3] == 1080, "a wider window: bars left and right: %d,%d %dx%d",
        r[0], r[1], r[2], r[3]);
  lp_letterbox(1280, 720, 801, 601, r);
  CHECK(r[0] == 0 && r[1] == 75 && r[2] == 801 && r[3] == 451, "odd sizes, whole pixels, centred: %d,%d %dx%d", r[0],
        r[1], r[2], r[3]);
  lp_letterbox(1920, 1080, 1280, 720, r);
  CHECK(r[0] == 0 && r[1] == 0 && r[2] == 1280 && r[3] == 720, "a larger back buffer, the same shape: %d,%d %dx%d", r[0],
        r[1], r[2], r[3]);
  lp_letterbox(0, 0, 640, 480, r);
  CHECK(r[0] == 0 && r[1] == 0 && r[2] == 640 && r[3] == 480, "nothing to show: the whole window");

  printf("%d passed, %d failed\n", passed, failed);
  return failed != 0;
}
