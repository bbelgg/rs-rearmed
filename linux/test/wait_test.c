// The wait for the screen (src/frame_wait.c), against a desktop made up here, with no window and no display:
//
//   how many finished pictures wait (rsl_more_waits): the graphics card draws one picture after the other, each is on the
//   screen with the first refresh a few ms after it is done and after the one before it, and the game begins its next frame
//   once no more wait than the rule says. In a time of its own.
//
//   the wait itself (rsl_show_frame, not Wayland's), in real time, with SDL's calls and the driver's made up: a picture is
//   on the screen at the refresh after its swap, and the driver's word of it comes a little later.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rsl.h"
#include "rsl_sdl.h"

const char *rsl_sdl_tag = "wait_test:";
void rsl_before_swap(int vsync) { (void)vsync; }
void rsl_after_swap(int vsync) { (void)vsync; }
int rsl_low_latency(void) { return 0; }

#define MS INT64_C(1000000)
#define SECOND (1000 * MS)
static int g_failed;
#define CHECK(ok, ...) ((ok) ? 0 : (g_failed++, printf("  FAILED: " __VA_ARGS__), printf("\n")))

typedef struct {
  rsl_queue_rule rule;
  int asked, most;                                 // the pictures that are to wait, and the most that can
  int64_t now, period, begun, gpu_free, shown[4];  // SHOWN: when the last pictures were on the screen, the newest first
  int frames, changes;
  int64_t refreshes, missed;                       // refreshes gone by, and those with no new picture
  int longer;                                      // refreshes a picture takes besides on its way to the screen (Xwayland)
} game;

// A frame whose work takes CPU and then GPU ns
static void frame(game *g, int64_t cpu, int64_t gpu) {
  int64_t drawn = g->now + cpu, begins = drawn > g->gpu_free ? drawn : g->gpu_free, done = g->gpu_free = begins + gpu;
  int64_t at = ((done + 3 * MS + g->period - 1) / g->period + g->longer) * g->period;
  if (at <= g->shown[0]) at = g->shown[0] + g->period;
  if (g->shown[0]) g->refreshes += (at - g->shown[0]) / g->period, g->missed += (at - g->shown[0]) / g->period - 1;
  for (int k = 3; k > 0; k--) g->shown[k] = g->shown[k - 1];
  g->shown[0] = at;
  int64_t free = g->shown[g->asked + g->rule.more];  // (0: none of these is under way)
  g->now = free > drawn ? free : drawn;
  g->frames++;
  int was = g->rule.more;
  g->changes += rsl_more_waits(&g->rule, g->asked, g->most, g->begun, drawn, g->now, g->period) != was;
  g->begun = g->now;
}

static void play(game *g, int64_t ns, int64_t cpu, int64_t gpu) {
  for (int64_t end = g->now + ns; g->now < end;) frame(g, cpu + rand() % (cpu / 10 + 1), gpu + rand() % (gpu / 10 + 1));
}

static game new_game(int hz, int low) {
  return (game){.asked = !low, .most = 2, .now = SECOND, .period = SECOND / hz};
}
static double missed(const game *g) { return 100.0 * (double)g->missed / (double)g->refreshes; }

// --- SDL and the driver, for the wait itself ---
#define PERIOD (SECOND / 60)
static int64_t g_on[4096], g_late;  // when each picture is on the screen, and how long after it the driver knows
static unsigned g_swaps;
static int g_vblank;  // the driver's clock is the screen's last refresh (an X server), and not the last picture's (Xwayland)

static int64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * SECOND + t.tv_nsec;
}
static unsigned known(void) {
  unsigned n = g_swaps;
  while (n && g_on[n - 1] + g_late > now_ns()) n--;
  return n;
}
static unsigned sync_values(void *display, void *surface, uint64_t *clock, uint64_t *refresh, uint64_t *count) {
  (void)display, (void)surface;
  unsigned n = known();
  *refresh = *count = n;
  *clock = (uint64_t)(g_vblank ? now_ns() / PERIOD * PERIOD : n ? g_on[n - 1] : 0) / 1000;
  return 1;
}
static unsigned query_surface(void *display, void *surface, int what, int *value) {
  (void)display, (void)surface, (void)what;
  return (*value = 1);
}
SDL_FunctionPointer SDL_EGL_GetProcAddress(const char *name) {
  return !strcmp(name, "eglGetSyncValuesCHROMIUM") ? (SDL_FunctionPointer)sync_values
         : !strcmp(name, "eglQuerySurface")        ? (SDL_FunctionPointer)query_surface
                                                   : NULL;
}
bool SDL_GL_SwapWindow(SDL_Window *window) {
  (void)window;
  int64_t at = (now_ns() / PERIOD + 1) * PERIOD;
  if (g_swaps && at <= g_on[g_swaps - 1]) at = g_on[g_swaps - 1] + PERIOD;
  g_on[g_swaps++] = at;
  return true;
}
Uint64 SDL_GetTicksNS(void) { return (Uint64)now_ns(); }
const char *SDL_GetCurrentVideoDriver(void) { return "x11"; }
SDL_EGLDisplay SDL_EGL_GetCurrentDisplay(void) { return &g_swaps; }
SDL_EGLSurface SDL_EGL_GetWindowSurface(SDL_Window *window) { return (void)window, &g_swaps; }
bool SDL_GL_GetSwapInterval(int *interval) { return (*interval = 1); }
bool SDL_GL_SetSwapInterval(int interval) { return (void)interval, true; }
SDL_PropertiesID SDL_GetWindowProperties(SDL_Window *window) { return (void)window, 0; }
void *SDL_GetPointerProperty(SDL_PropertiesID props, const char *name, void *none) { return (void)props, (void)name, none; }

// Half a second of frames of 4 ms, after a stop (with which the rule above begins again, and it takes two seconds): how
// long after the driver knew of the last picture but one the next frame began, the middle of them, in ms
static double after_word(void) {
  double v[30];
  nanosleep(&(struct timespec){0, 100 * MS}, NULL);
  rsl_show_frame(NULL, 1, PERIOD);
  for (int i = 0; i < 30; i++) {
    nanosleep(&(struct timespec){0, 4 * MS}, NULL);
    rsl_show_frame(NULL, 1, PERIOD);
    double x = (double)(now_ns() - g_on[g_swaps - 2] - g_late) / MS;
    int j = i;
    for (; j && v[j - 1] > x; j--) v[j] = v[j - 1];
    v[j] = x;
  }
  return v[15];
}

int main(void) {
  // room to spare: as many wait as are asked for, all along, with nothing missed
  for (int low = 0; low < 2; low++) {
    game g = new_game(60, low);
    play(&g, 600 * SECOND, 5 * MS, 4 * MS);
    CHECK(!g.missed && !g.changes && g.frames > 35900, "a light game, low %d: %.2f%% missed, %d changes", low, missed(&g),
          g.changes);
  }

  // the processor nearly a refresh, which one waiting is enough for; low latency goes back to that
  game g = new_game(60, 0);
  play(&g, 600 * SECOND, 14 * MS, 4 * MS);
  CHECK(!g.missed && !g.changes, "a busy processor: %.2f%% missed, %d changes", missed(&g), g.changes);
  g = new_game(60, 1);
  play(&g, 1800 * SECOND, 10 * MS, 8 * MS);
  CHECK(missed(&g) < 0.1, "low latency at its limit: %.2f%% missed, %d changes", missed(&g), g.changes);
  // and in a lighter part after it none waits again, ten minutes on at the latest
  play(&g, 700 * SECOND, 3 * MS, 3 * MS);
  CHECK(!g.rule.more, "lighter again: one still waits");
  g.missed = 0;
  play(&g, 60 * SECOND, 3 * MS, 3 * MS);
  CHECK(!g.missed, "and then %d missed", (int)g.missed);

  // the graphics card just too slow for the screen: two wait nearly all the time, and it is as busy as with two all along
  g = new_game(60, 0);
  play(&g, 1800 * SECOND, 12 * MS, 17 * MS);
  game two = new_game(60, 0);
  two.asked = 2;
  play(&two, 1800 * SECOND, 12 * MS, 17 * MS);
  CHECK(g.rule.more == 1 && missed(&g) < missed(&two) + 0.5, "a busy graphics card: %.1f%% missed, %.1f%% with two, %d changes",
        missed(&g), missed(&two), g.changes);
  CHECK(!two.changes, "two waiting: no more can");

  // a heavy place now and then: the time between the tries grows, so that they are few
  g = new_game(60, 1);
  for (int i = 0; i < 60; i++) play(&g, 20 * SECOND, 3 * MS, 3 * MS), play(&g, 10 * SECOND, 10 * MS, 8 * MS);
  CHECK(missed(&g) < 0.5, "heavy and light in turn for half an hour: %.2f%% missed, %d changes", missed(&g), g.changes);

  // single hitches, and loads (a tenth of a second and more without a frame), change nothing; nor does a load of a second
  // full of late frames where one waits
  for (int low = 0; low < 2; low++) {
    g = new_game(60, low);
    for (int i = 0; i < 100; i++) {
      play(&g, 3 * SECOND, 5 * MS, 4 * MS);
      frame(&g, i % 10 ? 40 * MS : 2500 * MS, 4 * MS);
      for (int k = 0; !low && k < 6; k++) frame(&g, 100 * MS, 4 * MS), frame(&g, 45 * MS, 4 * MS);
    }
    CHECK(!g.changes, "hitches and loads, low %d: %d changes", low, g.changes);
  }

  // low latency after a start whose first frames are late: none waits again ten seconds on
  g = new_game(60, 1);
  for (int i = 0; i < 8; i++) frame(&g, 30 * MS, 4 * MS);
  play(&g, 15 * SECOND, 8 * MS, 3 * MS);
  CHECK(!g.rule.more && g.changes == 2, "a rough start: %d changes", g.changes);

  // low latency through Xwayland, where a picture is on the screen a refresh later: one waits all but a few frames of it
  g = new_game(60, 1);
  g.longer = 1;
  play(&g, 3600 * SECOND, 5 * MS, 4 * MS);
  CHECK(missed(&g) < 0.05 && g.rule.more == 1 && g.changes < 24, "through Xwayland: %.3f%% missed, %d changes", missed(&g),
        g.changes);

  // low latency on a fast screen: a refresh too short for a frame, which shows by the late ones alone (a few tries,
  // further and further apart), and one that is long enough
  g = new_game(144, 1);
  play(&g, 600 * SECOND, 3 * MS, 2 * MS);
  CHECK(missed(&g) < 0.1, "144 Hz: %.2f%% missed, %d changes", missed(&g), g.changes);
  g = new_game(120, 1);
  play(&g, 60 * SECOND, 2 * MS, 2 * MS);
  CHECK(!g.changes && !g.missed, "120 Hz: %.2f%% missed, %d changes", missed(&g), g.changes);

  // a screen far faster than the graphics card, straight and through Xwayland: every frame is late, and is no load, so two
  // wait and the card is as busy as with two all along
  for (int longer = 0; longer < 2; longer++) {
    g = new_game(240, 0), two = new_game(240, 0);
    two.asked = 2, two.longer = g.longer = longer;
    play(&g, 600 * SECOND, 19 * MS / 2, 12 * MS);
    play(&two, 600 * SECOND, 19 * MS / 2, 12 * MS);
    CHECK(g.rule.more == 1 && g.frames > two.frames * 0.99, "240 Hz, %d longer: %.1f frames a second, %.1f with two", longer,
          g.frames / 600.0, two.frames / 600.0);
  }

  // the wait ends soon after the driver knows, however late that is after the refresh, and not a refresh later (on a busy
  // machine this program itself runs late: tried again)
  for (g_vblank = 0; g_vblank < 2; g_vblank++) {
    for (int k = 0; k < 4; k++) {
      static const double late[] = {0, 0.5, 1.5, 4};
      double after = 0;
      g_late = (int64_t)(late[k] * MS);
      for (int tries = 0; tries < 5 && (after = after_word(), after < 0 || after > 0.5 + 1.1 * late[k]); tries++) {
      }
      printf("wait_test: word of a picture %.1f ms after its refresh, %s: the next frame begins %.2f ms after it\n", late[k],
             g_vblank ? "the screen's clock" : "the last picture's", after);
      CHECK(after >= 0 && after < 3 + 1.1 * late[k], "the next frame begins %.2f ms after the word of a picture", after);
    }
  }

  if (g_failed) return printf("wait_test: %d failed\n", g_failed), 1;
  printf("wait_test: the wait for the screen: all passed\n");
  return 0;
}
