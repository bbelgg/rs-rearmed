// The window's size as the game's resolution (win-x86/shims/win32_overrides.c: lp_request_resolution, w32_pump), with
// no game: rc32_call is this test's, and says what was called and in which order. A size asked for while the engine
// doesn't find its shader caches (it mounts its archives) waits, the last one asked for is the one applied, once, and
// one that would wait for ever is applied after RES_WAIT_S.
//
// The whole of win32_overrides.c is compiled in, with the clock in this test's hand; what else of the game and the
// runtime it names is left unresolved (lp.mk) and never reached.
#include <time.h>
static double t_now = 100;
static int test_clock(clockid_t id, struct timespec *t) {
  (void)id;
  t->tv_sec = (time_t)t_now;
  t->tv_nsec = (long)((t_now - (double)t->tv_sec) * 1e9);
  return 0;
}
#define clock_gettime test_clock
#include "win32_overrides.c"
#undef clock_gettime

// Its variables, not its calls: a linker may leave them for the loader to find, which then doesn't start the test
uint32_t (*rs_note_timing_method)(uint32_t own, void (*after)(uint64_t object));
rs_mods_config rs_mods_cfg;
_Atomic int w32_dlc_archives_open;
_Atomic unsigned w32_dlc_archive_opens;

int rc32_mem_init(void);
int rc32_mem_commit(uint32_t g, uint32_t size);

static int found, probes, reads, applies, wsize[2], fails;
static uint32_t applied[2], mode;

uint32_t rc32_call(rc_ctx *c, uint32_t g, const uint32_t *args, int nargs, uint32_t ecx, uint32_t edx, uint32_t *hi) {
  (void)ecx, (void)edx, (void)hi;
  if (g == RC_ADDR(engine_file_access)) {
    probes++;
    const char *p = RC32_H(args[0]);
    if (nargs != 2 || args[1] || strncmp(p, "Data\\Shaders\\Generated\\", 23) || args[0] < (uint32_t)c->r[4]) fails++;
    c->r[0] = 0xabcd00u | (uint32_t)found;  // the answer is al alone
    c->r[1] = c->r[2] = 0x55;
  } else if (g == RC_ADDR(settings_read)) {
    reads++;
    uint32_t r = (uint32_t)c->r[6];
    st32(r + RC_OFF(settings_width), 1280);
    st32(r + RC_OFF(settings_height), 720);
    st32(r + RC_OFF(settings_mode), mode);
  } else if (g == RC_ADDR(settings_apply)) {
    applies++;
    applied[0] = ld32((uint32_t)c->r[0] + RC_OFF(settings_width));
    applied[1] = ld32((uint32_t)c->r[0] + RC_OFF(settings_height));
    w32_pump(c);  // the apply peeks at the messages itself
  } else {
    fails++;
  }
  return (uint32_t)c->r[0];
}
void w32_window_size(uint32_t hwnd, int w, int h) { (void)hwnd, wsize[0] = w, wsize[1] = h; }

static void is(const char *what, long got, long want) {
  if (got == want) return;
  fprintf(stderr, "lp_resize_test: %s: %ld, not %ld\n", what, got, want);
  fails++;
}

int main(void) {
  if (rc32_mem_init() || rc32_mem_commit(0x100000, 0x20000) || rc32_mem_commit(RC_ADDR(display_ratio_16_9), 8)) return 2;
  const double sixteen_nine = 1.7777777910232544;
  memcpy(RC32_H(RC_ADDR(display_ratio_16_9)), &sixteen_nine, 8);
  static rc_ctx ctx;
  rc_ctx *c = &ctx;
  for (int k = 0; k < 8; k++) c->r[k] = 0x1000u + (unsigned)k;
  c->r[4] = 0x110000;
  uint64_t before[8];
  memcpy(before, c->r, sizeof before);

  lp_request_resolution(3, 640, 360);
  w32_pump(c);
  is("calls before the device is made", probes + reads + applies, 0);
  lp_game_shape(1280, 720);  // the device's thread is this one

  for (int k = 0; k < 7; k++, t_now += 0.03) w32_pump(c);  // the frames in which the archives are mounted
  is("probes while the caches are missing", probes, 7);
  is("Resets while the caches are missing", reads + applies, 0);
  is("registers while it waits", memcmp(before, c->r, sizeof before), 0);
  lp_request_resolution(3, 800, 500);
  found = 1;
  w32_pump(c);
  is("Resets once they are found", applies, 1);
  is("the width applied", applied[0], 800);
  is("the height applied", applied[1], 500);
  is("the window's width", wsize[0], 800);
  is("registers after it", memcmp(before, c->r, sizeof before), 0);
  probes = 0;
  w32_pump(c);
  is("calls with no size asked for", probes, 0);
  is("Resets with no size asked for", applies, 1);

  found = 0;  // for good: a game folder without them
  lp_request_resolution(3, 960, 540);
  w32_pump(c);
  t_now += RES_WAIT_S - 0.1;
  w32_pump(c);
  is("Resets before the wait's end", applies, 1);
  t_now += 0.2;
  w32_pump(c);
  is("Resets after the wait's end", applies, 2);
  is("the width applied then", applied[0], 960);

  found = 1, mode = MODE_NONEXCLUSIVE;
  lp_request_resolution(3, 700, 400);
  w32_pump(c);
  is("Resets in the game's full screen", applies, 2);
  if (!fails) puts("lp_resize_test: ok");
  return fails != 0;
}
