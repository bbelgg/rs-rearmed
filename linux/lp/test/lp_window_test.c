// Learn & Play's window on Linux (linux/lp/lp_window.c), with no game: lp_window.c on the main thread, and on a
// "game" thread the device's context over the window (d3d9_platform_context) drawn into with libRSOpenGL's calls, as
// the D3D9 layer draws, and presented (rs_gfx_present calls lp_show). With win32_input.c, the input layer the game
// reads. It checks:
//   - every key SDL has a Mac key code for reaches the game as a Windows virtual key (win32_input.c's table);
//   - the window's context is wrapped (not an offscreen one), RS_FPS's period goes to Present;
//   - each frame is shown, and saved with RS_GL_SNAPSHOT_DIR;
//   - LP_WINDOW_SCRIPT: 1000x1000 asks for that resolution (any shape), unfocus and focus reach the game, quit is its
//     WM_CLOSE;
//   - the window's context handed between threads (d3d9_ctx_egl.c), as the D3D9 layer's calls hand it
//     (lp_window_hand.c): a Present from a thread that made no device; a second device made on another thread while
//     the game's thread holds the context and presents, and presented there; that thread ending while it holds the
//     context, and the game's thread presenting again;
//   - with "lost PID" (an X server of the test's own, PID): the server ended while the game's thread presents, the game
//     is asked to quit by its WM_CLOSE, its thread goes on presenting, and the process is not ended by Xlib;
//   - with "rate": the screen goes from 60 to 40 Hz under the window while the swaps wait for nothing (SDL's offscreen
//     driver), and Present keeps to the new rate once the frames have been measured against it;
//   - all of it with the Vulkan renderer as well (RS_GL_BACKEND=vulkan), whose window has no context to hand over: a second
//     device has one of its own that shows in the same window;
//   - with "pictures" (a real window: xvfb-run), the pictures: the back buffer's four colours at their places,
//     letterboxed in a window of another shape with black bars, a Reset's new size taking the window's, and each
//     frame presented after a hand-over.
// Not here: the Win32 waits that let the context go (win32_ksync.c's, counted by its test_ksync), stood in for by
// the call they make (lpt_wait).
// SDL's offscreen driver keeps its first surface size, so its pictures are not checked (docs/linux/TESTING.md).
//
//   lp_window_test [pictures | rate | lost PID]   prints "N passed, 0 failed"
#include "gl_api.h"
#include "rs_gfx.h"

#include <SDL3/SDL.h>
#include <dirent.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "lp_host.h"
#include "lp_screen.h"
#include "rsl_sdl.h"

#ifndef GL_SCISSOR_TEST
#define GL_SCISSOR_TEST 0x0C11
#endif
#ifndef GL_COLOR_BUFFER_BIT
#define GL_COLOR_BUFFER_BIT 0x4000
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif

void d3d9_platform_windowed(int windowed);
rs_gfx_context *d3d9_platform_context(uint32_t hwnd, int w, int h);
void d3d9_platform_resize(uint32_t hwnd, int w, int h);
void d3d9_platform_presented(rs_gfx_context *ctx);
void rsl_renderer_ended(void);
void w32_input_key(int mac_keycode, int down, uint32_t ch);

static _Atomic int passed, failed;
static void check(int ok, const char *what) {
  if (ok) {
    passed++;
  } else {
    failed++;
    printf("FAIL %s\n", what);
  }
}

// --- what lp_window.c calls that the game's program has elsewhere ---
static char g_dir[64];
void lp_host_home(char *home, size_t n) { snprintf(home, n, "%s", g_dir); }
static _Atomic int asked_w, asked_h;
static _Atomic uint64_t fixed_ns, hidden_ns;
static _Atomic int own_pace;  // (how often Present was given back to the swaps)
void lp_game_shape(int w, int h) { (void)w, (void)h; }
void lp_request_resolution(uint32_t hwnd, int w, int h) { (void)hwnd, asked_w = w, asked_h = h; }
void d3d9_set_hidden_period(uint64_t ns) { hidden_ns = ns, own_pace += !ns; }
static _Atomic int screen_hz = 60;  // (the Makefile's --wrap: the screen's rate is the test's)
double __wrap_rsl_display_refresh(SDL_Window *window) { return (void)window, screen_hz; }
void d3d9_set_fixed_period(uint64_t ns) { fixed_ns = ns; }
void lp_host_fail(const char *msg) {
  printf("FAIL lp_host_fail: %s\n", msg);
  fflush(0);
  _exit(1);
}
// win32_user32.c's, which win32_input.c posts to
static pthread_mutex_t post_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t posted_msg[64], posted_wp[64];
static int nposted, close_posted, focus_lost, focus = -1;
void w32_post_input(uint32_t msg, uint32_t wp, uint32_t lp) {
  (void)lp;
  pthread_mutex_lock(&post_mu);
  if (nposted < 64) posted_msg[nposted] = msg, posted_wp[nposted] = wp;
  nposted++;
  if (msg == 0x10) close_posted++;
  pthread_mutex_unlock(&post_mu);
}
void w32_user_focus(int active) {
  pthread_mutex_lock(&post_mu);
  focus = active;
  if (!active) focus_lost++;
  pthread_mutex_unlock(&post_mu);
}
#include "rc_hook.h"
int wa_si_io_hook(rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order) { (void)pre, (void)post, (void)user, (void)order; return -1; }

// Every key with a Mac key code: a WM_KEYDOWN with a virtual key, then a WM_KEYUP. But the keys the Mac's table has
// no virtual key for (win32_input.c): Help (Insert here), Clear (Num Lock), the keypad's =, F13 to F20, which reach the
// game on the Mac neither.
static int mac_unmapped(int mac) {
  static const int k[] = {0x72, 0x47, 0x51, 0x69, 0x6b, 0x71, 0x6a, 0x40, 0x4f, 0x50, 0x5a};
  for (size_t i = 0; i < sizeof k / sizeof *k; i++)
    if (k[i] == mac) return 1;
  return 0;
}
static void keys(void) {
  int n = 0, bad = 0;
  for (int sc = 0; sc < SDL_SCANCODE_COUNT; sc++) {
    int mac = rsl_mac_keycode((SDL_Scancode)sc);
    if (mac < 0) mac = rsl_mac_modifier_keycode((SDL_Scancode)sc);
    if (mac < 0 || mac_unmapped(mac)) continue;
    n++;
    nposted = 0;
    w32_input_key(mac, 1, 0);
    int down = nposted >= 1 && posted_msg[0] == 0x100 && posted_wp[0];
    w32_input_key(mac, 0, 0);
    if (!down || nposted < 2 || posted_msg[1] != 0x101) {
      bad++;
      printf("  scancode %d (%s): Mac key 0x%02x has no virtual key\n", sc, SDL_GetScancodeName((SDL_Scancode)sc), mac);
    }
  }
  char what[128];
  snprintf(what, sizeof what, "each of the %d keys the Mac's table has reaches the game as a virtual key", n);
  check(n > 90 && !bad, what);
}

// --- the game's thread ---
static int g_pictures;
static int g_frame;

// the back buffer's four quadrants: bottom left red, bottom right green, top left blue, top right white
static void draw(int w, int h) {
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glEnable(GL_SCISSOR_TEST);
  static const float c[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
  for (int q = 0; q < 4; q++) {
    glScissor(q & 1 ? w / 2 : 0, q & 2 ? h / 2 : 0, w - w / 2, h - h / 2);
    glClearColor(c[q][0], c[q][1], c[q][2], 1);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  glDisable(GL_SCISSOR_TEST);
}

// The picture of frame N (RS_GL_SNAPSHOT_DIR, every frame): its size, and its pixels top row first; NULL if none
static unsigned char *picture(int n, int *w, int *h) {
  char path[128];
  snprintf(path, sizeof path, "%s/frame_%06d.ppm", g_dir, n);
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  unsigned char *px = NULL;
  if (fscanf(f, "P6 %d %d 255", w, h) == 2 && fgetc(f) != EOF && *w > 0 && *h > 0) {
    px = malloc((size_t)*w * *h * 3);
    if (px && fread(px, 3, (size_t)*w * *h, f) != (size_t)*w * *h) {
      free(px);
      px = NULL;
    }
  }
  fclose(f);
  return px;
}

static int is(const unsigned char *p, int r, int g, int b) {
  return abs(p[0] - r) <= 8 && abs(p[1] - g) <= 8 && abs(p[2] - b) <= 8;
}

// One frame: drawn, presented; its picture checked against a back buffer of bw x bh in a ww x wh window when asked
static void frame(rs_gfx_context *c, int bw, int bh, int ww, int wh, const char *what) {
  draw(bw, bh);
  rs_gfx_present(c);
  d3d9_platform_presented(c);
  g_frame++;
  int w = 0, h = 0;
  unsigned char *px = picture(g_frame, &w, &h);
  if (what) {
    char m[256];
    snprintf(m, sizeof m, "%s: frame %d saved", what, g_frame);
    check(px != NULL, m);
    if (px && g_pictures) {
      snprintf(m, sizeof m, "%s: the window is %dx%d (%dx%d)", what, ww, wh, w, h);
      check(w == ww && h == wh, m);
      int r[4];
      lp_letterbox(bw, bh, w, h, r);
      int top = h - r[1] - r[3];  // the picture's rows from the top
      const unsigned char *bl = px + ((size_t)(top + r[3] * 3 / 4) * w + r[0] + r[2] / 4) * 3;
      const unsigned char *br = px + ((size_t)(top + r[3] * 3 / 4) * w + r[0] + r[2] * 3 / 4) * 3;
      const unsigned char *tl = px + ((size_t)(top + r[3] / 4) * w + r[0] + r[2] / 4) * 3;
      const unsigned char *tr = px + ((size_t)(top + r[3] / 4) * w + r[0] + r[2] * 3 / 4) * 3;
      snprintf(m, sizeof m, "%s: the four colours at their places (%d,%d %dx%d)", what, r[0], r[1], r[2], r[3]);
      check(is(bl, 255, 0, 0) && is(br, 0, 255, 0) && is(tl, 0, 0, 255) && is(tr, 255, 255, 255), m);
      if (r[1] > 4) {
        snprintf(m, sizeof m, "%s: black bars above and below", what);
        check(is(px + ((size_t)2 * w + w / 2) * 3, 0, 0, 0) && is(px + ((size_t)(h - 3) * w + w / 2) * 3, 0, 0, 0), m);
      }
    }
  }
  free(px);
  char path[128];
  snprintf(path, sizeof path, "%s/frame_%06d.ppm", g_dir, g_frame);
  unlink(path);
}

static void frames_until(double t0, double until, rs_gfx_context *c, int bw, int bh) {
  while ((double)SDL_GetTicksNS() / 1e9 - t0 < until) {
    frame(c, bw, bh, 0, 0, NULL);
    SDL_Delay(15);
  }
}

// --- the window's context between threads ---
typedef struct d3d9_device d3d9_device;
d3d9_device *lpt_device(rs_gfx_context *ctx);  // lp_window_hand.c
void lpt_lock(d3d9_device *d);
void lpt_unlock(d3d9_device *d);
void lpt_wait(void);
void d3d9_ctx_owner(d3d9_device *d);  // d3d9_ctx_egl.c: this thread presents, as d3d9_dev_present has it

static rs_gfx_context *g_c;
static _Atomic int g_step;

// A frame of DEV's, presented as Present does: the device locked, this thread its presenter. (Two devices' presents come
// one after the other, as the frames are counted: with OpenGL the context's hand-over has it so, with Vulkan this does.)
static void present(d3d9_device *dev, rs_gfx_context *c, int ww, int wh, const char *what) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
  int vk = rs_gfx_backend() == RS_GFX_VULKAN;
  if (vk) pthread_mutex_lock(&one);
  lpt_lock(dev);
  d3d9_ctx_owner(dev);
  frame(c, 800, 600, ww, wh, what);
  lpt_unlock(dev);
  if (vk) pthread_mutex_unlock(&one);
}

// A thread that made no device presents the game's: SDL's record of it doesn't name the window
static void *presenter(void *arg) {
  present(arg, g_c, 800, 600, "a Present from a thread that made no device");
  lpt_wait();
  atomic_store(&g_step, 1);
  return NULL;
}

// A thread makes a second device over the window while the game's thread holds its context and presents; it
// presents that device, then once the game's thread no longer calls, ends holding the context (it presents last)
static void *second(void *arg) {
  (void)arg;
  rs_gfx_context *c2 = d3d9_platform_context(0x10010, 800, 600);
  check(c2 && (rs_gfx_backend() == RS_GFX_VULKAN ? c2 != g_c : rs_gfx_cgl(c2) == rs_gfx_cgl(g_c)),
        "a second device made on another thread: over the window's context");
  if (c2) {
    d3d9_device *d2 = lpt_device(c2);
    present(d2, c2, 800, 600, "a Present of the second device, from its thread");
    lpt_wait();
    atomic_store(&g_step, 2);
    while (atomic_load(&g_step) != 3) SDL_Delay(1);
    present(d2, c2, 0, 0, NULL);
  } else {
    atomic_store(&g_step, 2);
  }
  return NULL;
}

// The game's thread presents until the other thread has done its step
static void game_until(d3d9_device *d, int step) {
  while (atomic_load(&g_step) < step) {
    present(d, g_c, 0, 0, NULL);
    SDL_Delay(5);
  }
}

static void hand_overs(rs_gfx_context *c) {
  g_c = c;
  d3d9_device *d = lpt_device(c);
  present(d, c, 0, 0, NULL);  // the game's thread presents, and keeps the context
  pthread_t t;
  if (pthread_create(&t, NULL, presenter, d)) return;
  game_until(d, 1);
  pthread_join(t, NULL);
  present(d, c, 800, 600, "the game's thread presents again after another thread's Present");
  if (pthread_create(&t, NULL, second, NULL)) return;
  game_until(d, 2);
  lpt_wait();  // the game's thread waits for the other to end
  atomic_store(&g_step, 3);
  pthread_join(t, NULL);
  present(d, c, 800, 600, "the game's thread presents after the other ended holding the context");
}

// The X server ended under the window ("lost PID")
static pid_t g_server;
static int closes(void) {
  pthread_mutex_lock(&post_mu);
  int n = close_posted;
  pthread_mutex_unlock(&post_mu);
  return n;
}
static void lost(rs_gfx_context *c, double t0) {
  frames_until(t0, 1, c, 1280, 720);
  check(!closes(), "no WM_CLOSE while the X server runs");
  check(!kill(g_server, SIGKILL), "the X server ended");
  for (int k = 0; k < 300 && !closes(); k++) frame(c, 1280, 720, 0, 0, NULL), SDL_Delay(10);
  check(closes() == 1, "the X server gone: the game's WM_CLOSE");
  double t = (double)SDL_GetTicksNS() / 1e9;
  frames_until(t, 1, c, 1280, 720);  // the game's way out, whose thread still presents
  check(closes() == 1, "and once only");
}

// The screen's rate changed under the window ("rate")
static int g_rate;
static int kept_to(rs_gfx_context *c, int hz) {  // whether Present comes to keep a refresh of HZ, within 3000 frames
  for (int k = 0; k < 3000 && hidden_ns != (uint64_t)(1e9 / hz); k++) frame(c, 320, 180, 0, 0, NULL), SDL_Delay(1);
  return hidden_ns == (uint64_t)(1e9 / hz);
}
static void rate(void) {
  rs_gfx_context *c = d3d9_platform_context(0x10010, 320, 180);
  check(c != NULL, "the device's context");
  if (!c) return;
  check(kept_to(c, 60), "swaps that wait for nothing: Present keeps to the screen's 60 Hz");
  own_pace = 0, screen_hz = 40;
  SDL_Event e = {.type = SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED};
  SDL_PushEvent(&e);
  check(kept_to(c, 40), "the screen at 40 Hz from now on: Present keeps to that");
  check(own_pace == 1, "once the frames had been measured against it");
}

static void *game(void *arg) {
  (void)arg;
  d3d9_platform_windowed(1);
  if (g_rate) {
    rate();
    goto out;
  }
  rs_gfx_context *c = d3d9_platform_context(0x10010, 1280, 720);
  double t0 = (double)SDL_GetTicksNS() / 1e9;  // (the script's seconds count from about here)
  check(c != NULL && rs_gfx_current() == c, "the device's context, current on the game's thread");
  check(fixed_ns == 1000000000ull / 30, "RS_FPS=30: Present keeps a frame every 33.3 ms");
  if (!c) goto out;
  if (g_server) {
    lost(c, t0);
    goto out;
  }
  frames_until(t0, 0.6, c, 1280, 720);
  frame(c, 1280, 720, 1280, 720, "1280x720 in its own window");
  frames_until(t0, 1.5, c, 1280, 720);  // the script's 1000x1000 at 1 s
  check(asked_w == 1000 && asked_h == 1000, "LP_WINDOW_SCRIPT 1000x1000: that resolution asked of the game");
  frame(c, 1280, 720, 1000, 1000, "1280x720 in a 1000x1000 window");
  // the game's Reset to 800x600: the window takes its size
  d3d9_platform_resize(0x10010, 800, 600);
  rs_gfx_resize(c, 800, 600);
  frames_until(t0, 2.1, c, 800, 600);
  frame(c, 800, 600, 800, 600, "a Reset to 800x600");
  frames_until(t0, 3.2, c, 800, 600);  // unfocus at 2.2, focus at 2.5, quit at 2.8
  pthread_mutex_lock(&post_mu);
  check(focus_lost >= 1 && focus == 1, "unfocus and focus reach the game");
  check(close_posted == 1, "quit: the game's WM_CLOSE");
  pthread_mutex_unlock(&post_mu);
  hand_overs(c);
out:
  rsl_renderer_ended();
  rmdir(g_dir);
  printf("%d passed, %d failed\n", passed, failed);
  fflush(0);
  _exit(failed ? 1 : 0);
}

int main(int argc, char **argv) {
  g_pictures = argc > 1 && !strcmp(argv[1], "pictures");
  if (argc > 2 && !strcmp(argv[1], "lost")) g_server = (pid_t)atoi(argv[2]);
  g_rate = argc > 1 && !strcmp(argv[1], "rate");
  keys();
  snprintf(g_dir, sizeof g_dir, "/tmp/lp_window_test.XXXXXX");
  if (!mkdtemp(g_dir)) return 1;
  if (!g_rate) setenv("RS_GL_SNAPSHOT_DIR", g_dir, 1);
  setenv("RS_GL_SNAPSHOT_SECS", "0.001", 1);
  if (!g_server && !g_rate) setenv("LP_WINDOW_SCRIPT", "1:1000x1000,2.2:unfocus,2.5:focus,2.8:quit", 1);
  setenv("RS_FULLSCREEN", "0", 1);
  setenv("RS_FPS", g_rate ? "0" : "30", 1);
  unsetenv("LP_OFFSCREEN");
  unsetenv("RS_METAL_SCALE");
  unsetenv("RS_METAL_SHARPEN");
  alarm(30);  // (a hand-over that never comes)
  lp_window_init();
  pthread_t t;
  if (pthread_create(&t, NULL, game, NULL)) return 1;
  lp_window_loop();
  return 1;
}
