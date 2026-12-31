// The mathematics of an HDR picture (rsp_hdr.h), on the CPU: PQ against ST 2084's own values, the curves (nothing
// changes up to white, always rising, never past the peak, a colour's hue kept), the dither's mean, and where the
// picture goes on screens the desktop says different things of. The same formulas in a shader are held to these by
// linux/test/hdr_gl_test.c.
#include <stdio.h>

#include "rsp_hdr.h"

static int passed, failed;
#define CHECK(ok, ...)                              \
  do {                                              \
    if (ok) passed++;                               \
    else failed++, printf("FAILED: " __VA_ARGS__), printf("\n"); \
  } while (0)
#define NEAR(got, want, by, what) \
  CHECK(fabs((double)(got) - (double)(want)) <= (by), "%s: %g, not %g", what, (double)(got), (double)(want))

// ST 2084 in doubles, from its definition (m1 = 2610/16384, m2 = 2523/4096 * 128, c1 = 3424/4096, c2 = 2413/4096 * 32,
// c3 = 2392/4096 * 32)
static double pq(double nits) {
  double y = pow(nits / 10000, 2610.0 / 16384);
  return pow((3424.0 / 4096 + 2413.0 / 4096 * 32 * y) / (1 + 2392.0 / 4096 * 32 * y), 2523.0 / 4096 * 128);
}

static void test_pq(void) {
  // (BT.2408's table 1: 203 nits are 58% of the signal, 100 are 51%, 1,000 are 75%, 4,000 are 90%)
  NEAR(rsp_pq_encode(100), 0.508078, 2e-5, "PQ of 100 nits");
  NEAR(rsp_pq_encode(203), 0.580689, 2e-5, "PQ of 203 nits");
  NEAR(rsp_pq_encode(1000), 0.751827, 2e-5, "PQ of 1,000 nits");
  NEAR(rsp_pq_encode(4000), 0.902572, 2e-5, "PQ of 4,000 nits");
  NEAR(rsp_pq_encode(10000), 1, 1e-6, "PQ of 10,000 nits");
  NEAR(rsp_pq_encode(0), 0, 1e-6, "PQ of no light");
  NEAR(rsp_pq_encode(20000), 1, 1e-6, "PQ past its end");
  CHECK(lround(rsp_pq_encode(203) * 1023.0) == 594, "203 nits: code %ld of 1023, not 594", lround(rsp_pq_encode(203) * 1023.0));
  double worst = 0, back = 0;
  for (double n = 0.01; n < 10000; n *= 1.01) {
    worst = fmax(worst, fabs(rsp_pq_encode((float)n) - pq(n)));
    back = fmax(back, fabs(rsp_pq_decode(rsp_pq_encode((float)n)) / n - 1));
  }
  CHECK(worst < 1.0 / 8192, "PQ is %g off its definition, more than an eighth of a 10-bit step", worst);
  CHECK(back < 0.002, "PQ there and back is %.3f%% off", back * 100);
}

static void test_curves(void) {
  static const float rooms[] = {1, 1.05f, 1.25f, 2, 3, 4, 5, 10};
  for (unsigned r = 0; r < sizeof rooms / sizeof *rooms; r++) {
    float room = rooms[r], top = rsp_hdr_top(room), last = -1, steepest = 0, before = 0;
    CHECK(top >= 1 && top <= 2.5f, "room %g: the lift's top is %g", room, top);
    // a lamp at white, lifted: three quarters of a small room (a dim projector's), 2.2 times white where there is more
    float lamp = rsp_hdr_end(top, room);
    if (room > 1 && room <= 2) NEAR((lamp - 1) / (room - 1), 0.753, 0.002, "a lamp's share of a small room");
    if (room >= 4) CHECK(lamp > 2.17f && lamp < 2.5f, "room %g: a lamp is %g times white", room, lamp);
    int up = 1, same = 1, within = 1;
    for (int k = 0; k <= 40000; k++) {  // the game's values 0 to 4, near the screen's own light
      float v = k / 10000.0f, l = powf(v, 2.2f), e = rsp_hdr_end(l, room);
      up &= e >= last;
      same &= v > 1 || e == l;
      within &= e <= fmaxf(room, 1) + 2e-4f;
      last = e;
    }
    CHECK(up, "room %g: the end falls somewhere", room);
    CHECK(same, "room %g: the end changes what is not above white", room);
    CHECK(within, "room %g: the end passes the peak", room);
    CHECK(rsp_hdr_end(1, room) == 1, "room %g: white is %g", room, rsp_hdr_end(1, room));
    NEAR(rsp_hdr_end(1.001f, room), 1.001, 2e-5 + (room < 1.01f ? 1e-3 : 0), "just above white");
    // the lift and the end together, on a stage's lamp in the dark: rising, no step more than 2.2 times itself
    last = -1, up = 1;
    for (int k = 0; k <= 1000; k++) {
      float v = k / 1000.0f, l = rsp_hdr_end(powf(v, 2.2f) * rsp_hdr_lift(v, 0.1f, top), room);
      up &= l >= last;
      if (k > 500) steepest = fmaxf(steepest, log2f(l / before) / (2.2f * log2f(v / ((k - 1) / 1000.0f))));
      last = before = l;
    }
    CHECK(up, "room %g: the lifted stage falls somewhere", room);
    CHECK(steepest < 2.25f, "room %g: the lift makes a step %g times its size", room, steepest);
    CHECK(rsp_hdr_lift(0.6f, 0, top) == 1 && rsp_hdr_lift(0.2f, 0, top) == 1, "room %g: the lift reaches below 0.6", room);
    CHECK(rsp_hdr_lift(1, 0.7f, top) == 1, "room %g: a bright picture is lifted", room);
    NEAR(rsp_hdr_lift(1, 0.2f, top), top, 1e-6, "a lamp in the dark");
    NEAR(rsp_hdr_lift(3, 0.2f, top), top, 1e-6, "one above white");
  }
}

static void test_hue(void) {
  rsp_hdr_screen desk = {200, 800, 1}, none = {0, 0, 0};
  rsp_hdr_plan p = rsp_hdr_plan_for(&desk, &none);
  static const float colours[][3] = {{1, 0.5f, 0.25f}, {2, 1, 0.5f}, {0.1f, 1.7f, 3}, {4, 4, 0}};
  for (unsigned c = 0; c < sizeof colours / sizeof *colours; c++) {
    float n[3], l[3];
    rsp_hdr_nits(colours[c], &p, n);
    for (int k = 0; k < 3; k++) l[k] = powf(colours[c][k], 2.2f);
    int most = l[1] > l[0] ? (l[2] > l[1] ? 2 : 1) : l[2] > l[0] ? 2 : 0;
    for (int k = 0; k < 3; k++) NEAR(n[k] / n[most], l[k] / l[most], 1e-5, "a colour's channels to each other");
    CHECK(n[most] <= p.peak * 1.0002f, "%g nits on a screen of %g", n[most], p.peak);
  }
  float white[3] = {1, 1, 1}, n[3];
  rsp_hdr_nits(white, &p, n);
  NEAR(n[0], 200, 0.01, "white");
}

static void test_noise(void) {
  double sum = 0, least = 1, most = -1;
  int w = 512, h = 512;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      double v = rsp_hdr_noise(x + 0.5f, y + 0.5f);
      sum += v, least = fmin(least, v), most = fmax(most, v);
    }
  NEAR(sum / (w * h), 0, 0.002, "the dither's mean");
  CHECK(least >= -0.5 && most <= 0.5, "the dither goes from %g to %g", least, most);
  // a value a third of the way between two steps comes out as their mean says
  double got = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) got += lround(100.3333 + rsp_hdr_noise(x + 0.5f, y + 0.5f));
  NEAR(got / (w * h), 100.3333, 0.01, "a value between two steps, dithered");
}

static void test_plan(void) {
  static const struct {
    const char *what;
    rsp_hdr_screen desk;
    float set_white, set_peak;
    int hdr;
    float white, peak, pq_white, pq_peak;
  } t[] = {
      {"an HDR screen as the desktop has it", {200, 800, 1}, 0, 0, 1, 200, 800, 203, 812},
      {"an ordinary screen", {80, 80, 0}, 0, 0, 0, 80, 80, 203, 203},
      {"an ordinary screen, brightness set", {80, 80, 0}, 120, 500, 0, 80, 80, 203, 203},
      {"a peak the desktop doesn't know", {203, 10000, 1}, 0, 0, 1, 203, 1000, 203, 1000},
      {"white set lower", {200, 800, 1}, 120, 0, 1, 120, 800, 121.8f, 812},
      {"white and peak set", {200, 800, 1}, 120, 400, 1, 120, 400, 121.8f, 406},
      {"a peak past the screen's", {200, 800, 1}, 0, 2000, 1, 200, 800, 203, 812},
      {"a peak below white", {200, 800, 1}, 250, 150, 1, 250, 250, 253.75f, 253.75f},
      {"nothing told", {0, 0, 0}, 0, 0, 0, 203, 1000, 203, 1000},
      // a projector in HDR on a desktop whose white is as bright as it gets: the player's white makes the room, but only
      // where the screen is in HDR
      {"no room over the desktop's white", {200, 200, 1}, 0, 0, 0, 200, 200, 203, 203},
      {"room over the player's", {200, 200, 1}, 100, 500, 1, 100, 200, 101.5f, 203},
      {"too little of it", {200, 200, 1}, 190, 500, 0, 200, 200, 203, 203},
      {"the player's white, not in HDR", {200, 200, 0}, 100, 500, 0, 200, 200, 203, 203},
      {"the player's white above the desktop's", {200, 230, 1}, 220, 0, 1, 220, 230, 223.3f, 233.45f},
  };
  for (unsigned k = 0; k < sizeof t / sizeof *t; k++) {
    rsp_hdr_plan p = rsp_hdr_plan_for(&t[k].desk, &(rsp_hdr_screen){.white = t[k].set_white, .peak = t[k].set_peak});
    CHECK(p.hdr == t[k].hdr, "%s: hdr %d", t[k].what, p.hdr);
    NEAR(p.white, t[k].white, 0.01, t[k].what);
    NEAR(p.peak, t[k].peak, 0.01, t[k].what);
    NEAR(p.pq_white, t[k].pq_white, 0.02, t[k].what);
    NEAR(p.pq_peak, t[k].pq_peak, 0.02, t[k].what);
    NEAR(p.room, p.peak / p.white, 1e-5, t[k].what);
  }
}

int main(void) {
  test_pq();
  test_curves();
  test_hue();
  test_noise();
  test_plan();
  printf("%d passed, %d failed\n", passed, failed);
  return failed != 0;
}
