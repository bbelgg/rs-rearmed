// Learn & Play's window on Linux: an SDL 3 window drawn with OpenGL through EGL, the counterpart of the Mac's
// win-x86/app/lp_window.m, with the same modes, switches and log lines.
//
// The main thread has SDL's events, every change to the window, and the input. The game's thread keeps the window's
// EGL context and shows each frame from inside Present (rs_gfx_present calls lp_show), as the Mac's game thread
// presents its layer: the D3D9 layer's framebuffer 0 is a framebuffer object whose colour is a texture
// (rs_gfx_create_current), which lp_show fits to the window (letterboxed) with the Linux shell's passes, sharpens,
// grades and swaps. The context goes between threads as d3d9_ctx_egl.c has it.
//
// With the Vulkan renderer (src/renderer.c says when it is chosen) the window has no OpenGL, and the renderer
// shows each frame in it by itself: what lp_show does is its own then, no context has to be handed between threads, and the
// wait for the screen comes at the end of Present, outside the device's lock (d3d9_platform_presented).
//
// Its strong definitions replace the D3D9 layer's and win32_user32.c's weak ones: d3d9_platform_context, _resize,
// _windowed and _presented, lp_screen_size and lp_window_style.
//
// env, as on the Mac: RS_FULLSCREEN, RS_WINDOW_ANY_SHAPE, RS_METAL_RETINA, RS_METAL_SCALE, RS_FPS, RS_REARMED=0,
// LP_OFFSCREEN=1 (no window; also the way on without a display), LP_WINDOW_SCRIPT, RS_GL_SNAPSHOT_DIR and
// RS_GL_SNAPSHOT_SECS (PPM pictures here, PNG on the Mac); RS_GL_MTENGINE=1 (Mesa's own thread, as the Linux shell).
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gl_pass.h"
#include "hdr.h"
#include "lp_host.h"
#include "lp_screen.h"
#include "rs_gfx.h"
#include "rsl.h"
#include "rsl_sdl.h"
#include "rsl_vk.h"
#include "rsp_fps.h"
#include "rsp_scale.h"
#include "win32_shims.h"

#ifdef __ANDROID__
#include "rs_android.h"
void lp_android_follow_menus(void);  // android/learn-play/lp_android.c
#endif

#ifndef LP_VERSION
#define LP_VERSION "dev"
#endif

void lp_game_shape(int w, int h);                         // win32_overrides.c
void lp_request_resolution(uint32_t hwnd, int w, int h);  // win32_overrides.c: at the next PeekMessage
void d3d9_set_hidden_period(uint64_t ns);                 // d3d9_device.c
void d3d9_set_fixed_period(uint64_t ns);                  // d3d9_device.c
void d3d9_ctx_hold(void *cgl);                            // d3d9_ctx_egl.c
void w32_input_key(int mac_keycode, int down, uint32_t ch);
void w32_input_mouse_move(int32_t x, int32_t y, int32_t dx, int32_t dy);
void w32_input_mouse_wheel(int32_t delta);
void w32_input_mouse_button(int button, int down);
void w32_input_view_height(int32_t h);
void w32_input_script(void);
void w32_input_script_end(void);
void w32_input_release_all(void);
void w32_input_focus(int active);
void w32_post_input(uint32_t msg, uint32_t wp, uint32_t lp);
int rsp_scroll_event(double delta_y, int *a);         // rsp_logic.c: a wheel notch, up or down
__attribute__((weak)) void wa_default_changed(void);  // the sound layer's: the system's default output changed

static double now_s(void) { return (double)SDL_GetTicksNS() / 1e9; }

static int retina(void) { return rsl_full_resolution(); }

// The game's pixels per point at a pixel density: 1, or the density with RS_METAL_RETINA=1, at RS_METAL_SCALE.
static double game_scale(double density) { return (retina() && density > 0 ? density : 1) * rsp_metal_scale(); }

static int offscreen_asked(void) {
  const char *e = getenv("LP_OFFSCREEN");
  return e && *e && *e != '0';
}

// --- the desktop the game is told ------------------------------------------------------------------------------
static int g_headless;  // no display (LP_OFFSCREEN=1 went on without one)

#ifndef __ANDROID__
// The display a mod asked for (rs_window_screen), else the primary one: its desktop size, in the game's pixels.
static void screen_size_main(void *p) {
  int *wh = p;
  SDL_DisplayID d = 0;
  int x, y;
  SDL_Rect r;
  if (rsl_screen_asked(&x, &y)) d = rsl_screen_at(x, y, &r, &x, &y);
  if (!d) d = SDL_GetPrimaryDisplay();
  const SDL_DisplayMode *m = d ? SDL_GetDesktopDisplayMode(d) : NULL;
  if (!m || m->w <= 0 || m->h <= 0) return;
  // On Wayland the mode is in the desktop's logical units with its scale as the density; on X11 in pixels, 1.
  double s = game_scale(m->pixel_density);
  wh[0] = (int)(m->w * s);
  wh[1] = (int)(m->h * s);
}
#endif

void lp_screen_size(int *w, int *h) {
  static int cw, ch;
  if (!cw) {
    int wh[2] = {1920, 1080};
#ifdef __ANDROID__
    rs_android_screen(retina(), rsp_metal_scale(), &wh[0], &wh[1]);
#else
    if (!g_headless) SDL_RunOnMainThread(screen_size_main, wh, true);
#endif
    cw = wh[0];
    ch = wh[1];
  }
  *w = cw;
  *h = ch;
}

// --- the window and its modes (main thread) --------------------------------------------------------------------
static SDL_Window *g_win;
static SDL_GLContext g_glctx;
static uint32_t g_hwnd;           // the game's window the device is on
static int g_bw, g_bh;            // the back buffer, aspect-fit in the window
static int g_full;                // full screen of our asking (the borderless full screen of the Mac)
static int g_native;              // the desktop's own full screen (its shortcut, a window rule): macOS full screen's
static int g_force = -1;          // RS_FULLSCREEN
static int g_windowed = 1;        // the device being made is windowed (d3d9_platform_windowed)
static int g_asked_w, g_asked_h;  // the size the window asked for, until the game's Reset to it
static double g_ignore_until;     // a size of our own making until then: not the user's resize
static double g_settle_at;        // a resize that holds until then has ended (SDL has no live-resize end)
static const char *g_settle_why;
static _Atomic int g_pw, g_ph;    // the window's size in pixels, which lp_show draws to
static _Atomic int g_hidden;      // hidden, minimised or covered
static _Atomic int g_fast;        // its swaps don't wait for the display
static _Atomic int g_vk;          // the Vulkan renderer draws, and shows its frames in the window itself
static _Atomic uint64_t g_period; // ns a refresh

// Any shape (RS_WINDOW_ANY_SHAPE, on unless 0), as lp_window.m: the game draws at its back buffer's shape, and a
// window the user resizes becomes the game's resolution.
static int any_shape(void) {
  static int on = -1;
  if (on < 0) on = lp_any_shape(getenv("RS_WINDOW_ANY_SHAPE"));
  return on;
}

// The pacing Present keeps after the unlock (d3d9_present_wait): a refresh's when the window can't be seen or its
// swaps don't wait for the display, else none.
static void pace(void) {
  d3d9_set_hidden_period(atomic_load(&g_hidden) || atomic_load(&g_fast) ? atomic_load(&g_period) : 0);
}

static void set_hidden(int hidden) {
  if (atomic_exchange(&g_hidden, hidden) == hidden) return;
  if (!hidden) atomic_store(&g_fast, 0);  // measured again
  pace();
  if (atomic_load(&g_vk)) rsl_vk_state(!rsp_fps(), hidden);
  fprintf(stderr, "lp: the window is %s\n", hidden ? "hidden" : "visible");
}

static void set_refresh(void) {
  atomic_store(&g_period, (uint64_t)(1e9 / rsl_display_refresh(g_win)));
  atomic_store(&g_fast, 0);  // measured again, against this rate
  pace();
}

static void log_mode(const char *why) {
  int w = 0, h = 0;
  SDL_GetWindowSize(g_win, &w, &h);
  fprintf(stderr, "lp: window %s: %s %dx%d points, back buffer %dx%d\n", why,
          g_native ? "desktop full screen" : g_full ? "full screen" : "windowed", w, h, g_bw, g_bh);
}

// A window the user resized (once the size held), or took in or out of the desktop's full screen: its content area
// in the game's pixels becomes the game's resolution (any shape). Not our full screen: that is the desktop's size
// already, or the game's own choice.
static void follow_size(int cw, int ch, const char *why) {
  if (!any_shape() || !g_win || g_full) return;
  int w, h;
  if (!lp_follow_size(cw, ch, game_scale(SDL_GetWindowPixelDensity(g_win)), g_bw, g_bh, &w, &h)) return;
  g_asked_w = w;
  g_asked_h = h;
  lp_request_resolution(g_hwnd, w, h);
  fprintf(stderr, "lp: window %s: %dx%d asked for as the game's resolution\n", why, w, h);
}

static void follow_window(const char *why) {
  int w = 0, h = 0;
  if (g_win && SDL_GetWindowSize(g_win, &w, &h)) follow_size(w, h, why);
}

static void go_full(void) {
  if (g_full || g_native) return;  // the desktop's full screen is full screen already
  g_full = 1;
  rsl_hdr_fullscreen(1);
  rsl_place_full(g_win);  // (on Wayland, the first time: on the screen a mod asked for)
  SDL_SetWindowFullscreen(g_win, true);  // the desktop's size, no mode change
}

// a window; resize: (again) the back buffer's size, within the usable part of its display, centred
static void go_window(int resize) {
  if (g_native) {
    SDL_SetWindowFullscreen(g_win, false);  // back to the window it was
    return;
  }
  if (g_full) {
    g_full = 0;
    SDL_SetWindowFullscreen(g_win, false);
    resize = 1;
  }
  if (!resize) return;
  SDL_DisplayID d = SDL_GetDisplayForWindow(g_win);
  SDL_Rect u;
  if (!d || !SDL_GetDisplayUsableBounds(d, &u)) u = (SDL_Rect){0, 0, 1920, 1080};
  int top = 0, left = 0, bottom = 0, right = 0;
  if (!SDL_GetWindowBordersSize(g_win, &top, &left, &bottom, &right)) top = left = bottom = right = 0;
  double w, h;
  lp_fit_window(g_bw, g_bh, game_scale(SDL_GetWindowPixelDensity(g_win)), u.w - left - right, u.h - top - bottom, &w,
                &h);
  g_ignore_until = now_s() + 0.5;
  SDL_SetWindowSize(g_win, (int)w, (int)h);
  SDL_SetWindowPosition(g_win, SDL_WINDOWPOS_CENTERED_DISPLAY(d), SDL_WINDOWPOS_CENTERED_DISPLAY(d));
}

static void bring_front(void) {
  SDL_ShowWindow(g_win);
  SDL_RaiseWindow(g_win);
}

// Alt+Enter, the Mac's Control-Command-F: our full screen goes to a window, a window into and out of the desktop's.
static void toggle(void) {
  if (g_full) {
    go_window(1);
    bring_front();
  } else if (g_native) {
    SDL_SetWindowFullscreen(g_win, false);
  } else {
    rsl_place_full(g_win);
    SDL_SetWindowFullscreen(g_win, true);  // (g_native from its event: ours set g_full first)
  }
}

// The close button: the game is asked to quit, as on the Mac (WM_CLOSE, which its window procedure takes like the
// close button on Windows); the process ends by itself when it has. One that does not answer goes after LP_QUIT_WAIT
// seconds.
#define LP_QUIT_WAIT 8
static double g_quit_at;
static void quit(void) {
  fprintf(stderr, "lp: quit from the window\n");
  w32_post_input(0x10, 0, 0);  // WM_CLOSE
  if (!g_quit_at) g_quit_at = now_s() + LP_QUIT_WAIT;
}

// The end of the process with the game's threads still running, as at its ExitProcess (w32_host_exit): the renderer's
// shader cache is saved, and no library's or DLL's clean-up runs under those threads.
static void leave(int status) {
  rsl_renderer_ended();
  rs_gfx_flush_cache(2.0);
  fflush(0);
  w32_input_script_end();
  _exit(status);
}
#ifdef __ANDROID__
// (bionic has no on_exit: atexit's last registered runs first too, without the status)
static void on_android_exit(void) { leave(0); }
#define on_exit(f, arg) ((void)(f), atexit(on_android_exit))
#endif
static void on_library_exit(int status, void *arg) {
  char who[16] = "";
  (void)arg;
  pthread_getname_np(pthread_self(), who, sizeof who);
  fprintf(stderr, "lp: exit(%d) called on the thread \"%s\", not the game's ExitProcess: the program ends\n", status, who);
  leave(status);
}

// The display going away while the game runs: the desktop's session ends, or its X server does. On Wayland SDL sends
// its quit event, the close button's. On X11 it is an I/O error of Xlib's, which ends the process by exit(1): in its
// own error handler, else (libX11 1.7 and newer) in the display's exit handler. Both are ours here, and the game is
// asked to quit instead, so its save is written and the exit status is its own. What still calls exit() ends as
// leave() has it (on_exit, called before every atexit): the DLLs' detach (rc32_images_fini) from a thread that is not
// the game's took the locks from under the game's own, which crashed.
static atomic_int g_display_lost;
static int x11_error(void *display) {
  (void)display;
  return 0;
}
static void x11_lost(void *display, void *arg) {
  (void)display, (void)arg;
  atomic_store(&g_display_lost, 1);
  if (atomic_load(&g_vk)) rsl_vk_gone();
}
static void watch_display(void) {
  static int once;
  if (once) return;
  once = 1;
  on_exit(on_library_exit, NULL);
  void *d = SDL_GetPointerProperty(SDL_GetWindowProperties(g_win), SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
  void *x11 = d ? dlopen("libX11.so.6", RTLD_NOW | RTLD_NOLOAD) : NULL;  // (SDL has loaded it)
  if (!x11) return;
  void *on_error = dlsym(x11, "XSetIOErrorHandler"), *on_lost = dlsym(x11, "XSetIOErrorExitHandler");
  if (!on_error || !on_lost) return;
  ((void *(*)(int (*)(void *)))on_error)(x11_error);
  ((void (*)(void *, void (*)(void *, void *), void *))on_lost)(d, x11_lost, NULL);
}

// Losing the keyboard, as the Mac's windowDidResignKey: every key goes up, and the game is told.
static void unfocus(void) {
  w32_input_release_all();
  w32_input_focus(0);
}

typedef struct {
  uint32_t hwnd, style;
} style_ask;

static void style_main(void *p) {
  style_ask a = *(style_ask *)p;
  free(p);
  int full = lp_style_full(a.style);
  if (!g_win || a.hwnd != g_hwnd || g_force >= 0) return;
  if (full == (g_full || g_native)) return;
  if (full) go_full();
  else go_window(1);
  bring_front();
  log_mode("style");
}

// The game set its window's style (win32_user32.c's SetWindowLong): popup is its full screen.
void lp_window_style(uint32_t hwnd, uint32_t style) {
  style_ask *a = malloc(sizeof *a);
  if (!a || g_headless) {
    free(a);
    return;
  }
  *a = (style_ask){hwnd, style};
  if (!SDL_RunOnMainThread(style_main, a, false)) free(a);
}

void d3d9_platform_windowed(int windowed) { g_windowed = windowed; }

typedef struct {
  uint32_t hwnd;
  int w, h;
} resize_ask;

static void resize_main(void *p) {
  resize_ask a = *(resize_ask *)p;
  free(p);
  if (!g_win || (a.w == g_bw && a.h == g_bh)) return;
  // the size the window asked for: it has that shape already, so it stays where the user put it
  int asked = a.w == g_asked_w && a.h == g_asked_h;
  g_asked_w = g_asked_h = 0;
  g_bw = a.w;
  g_bh = a.h;
  if (!g_full && !g_native && !asked) go_window(1);
  log_mode("reset");
}

// The game reset its device (d3d9_device.c's Reset) to a w x h back buffer. Scaling it to the window is lp_show's.
void d3d9_platform_resize(uint32_t hwnd, int w, int h) {
  if (any_shape()) lp_game_shape(w, h);  // the game's thread, before its next frame
  resize_ask *a = malloc(sizeof *a);
  if (!a || g_headless) {
    free(a);
    return;
  }
  *a = (resize_ask){hwnd, w, h};
  if (!SDL_RunOnMainThread(resize_main, a, false)) free(a);
}

// --- LP_WINDOW_SCRIPT: comma-separated "seconds:action" steps, the seconds after the window appeared, for
// unattended checks, as on the Mac: WxH sets the window's content size in points (and is followed as a user's
// resize), "toggle" is Alt+Enter, "quit" the close button, "unfocus" and "focus" the keyboard going and coming back,
// "audio" the system's default output changing.
#define LP_STEPS 32
static struct {
  double at, due;
  char act[64];
} g_step[LP_STEPS];
static int g_nsteps;

static void window_script(void) {
  const char *e = getenv("LP_WINDOW_SCRIPT");
  if (!e || !*e) return;
  char *s = strdup(e);
  double t0 = now_s();
  for (char *save = NULL, *t = strtok_r(s, ",", &save); t && g_nsteps < LP_STEPS; t = strtok_r(NULL, ",", &save)) {
    double at = 0;
    char act[64] = "";
    if (sscanf(t, "%lf:%63s", &at, act) != 2) continue;
    g_step[g_nsteps].at = at;
    g_step[g_nsteps].due = t0 + at;
    memcpy(g_step[g_nsteps++].act, act, sizeof act);
  }
  free(s);
}

static void run_step(int i) {
  const char *a = g_step[i].act;
  int w, h;
  if (!strcmp(a, "log")) {
    log_mode("script");
    return;
  }
  if (!strcmp(a, "toggle")) toggle();
  else if (!strcmp(a, "quit")) quit();
  else if (!strcmp(a, "audio")) {
    if (wa_default_changed) wa_default_changed();
    else fprintf(stderr, "lp: window script: no sound layer to tell\n");
  } else if (!strcmp(a, "unfocus")) unfocus();
  else if (!strcmp(a, "focus")) w32_input_focus(1);
  else if (sscanf(a, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) {
    g_ignore_until = now_s() + 0.5;
    SDL_SetWindowSize(g_win, w, h);
    follow_size(w, h, "script");  // as the end of a user's resize
  }
  fprintf(stderr, "lp: window script [%.0f] %s\n", g_step[i].at, a);
  // the mode a second later, as the Mac logs it
  if (g_nsteps < LP_STEPS) {
    g_step[g_nsteps].at = g_step[i].at;
    g_step[g_nsteps].due = now_s() + 1;
    strcpy(g_step[g_nsteps++].act, "log");
  }
}

// --- the window, made on the main thread for the game's thread ---------------------------------------------------
static int branded(void) {
  const char *rearmed = getenv("RS_REARMED");
  return !(rearmed && !strcmp(rearmed, "0"));
}

typedef struct {
  uint32_t hwnd;
  int w, h, full;
  int cw, ch;  // the content size it has, in points
} make_ask;

static void script_main(void *p) {  // LP_WINDOW_SCRIPT, once: its seconds count from a window that can be drawn in
  (void)p;
  if (!g_nsteps) window_script();
}

static void make_main(void *p) {
  make_ask *a = p;
  int first = !g_win;
  if (first) {
    const char *title = branded() ? "Rocksmith 2014 Learn & Play Re-ARMed " LP_VERSION : "Rocksmith 2014 Learn & Play";
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN;
    if (retina()) flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (atomic_load(&g_vk) && !(g_win = rsl_vk_window(title, 640, 360, flags))) atomic_store(&g_vk, 0), rsl_renderer_ended();
    if (!atomic_load(&g_vk)) {
      rsl_gl_attributes();
      flags |= SDL_WINDOW_OPENGL;
      g_win = rsl_hdr_asked() ? rsl_hdr_create_window(title, 640, 360, flags, &g_glctx) : SDL_CreateWindow(title, 640, 360, flags);
    }
    if (!g_win) {
      fprintf(stderr, "lp: no window: %s\n", SDL_GetError());
      return;
    }
    SDL_SetWindowMinimumSize(g_win, 320, 180);
    if (!atomic_load(&g_vk)) {
      if (!g_glctx) g_glctx = SDL_GL_CreateContext(g_win);
      if (!g_glctx) {
        fprintf(stderr, "lp: no OpenGL context: %s\n", SDL_GetError());
        SDL_DestroyWindow(g_win);
        g_win = NULL;
        return;
      }
      rsl_log_graphics();
      SDL_GL_MakeCurrent(g_win, NULL);  // the game's thread takes it
    }
    rsl_place_window(g_win);
    set_refresh();
    watch_display();
    // (the screen saver stays off while the window is open: SDL's default, as the Mac's NoDisplaySleep assertion)
    if (!atomic_load(&g_vk)) script_main(NULL);
  }
  g_hwnd = a->hwnd;
  g_bw = a->w;
  g_bh = a->h;
  if (a->full) go_full();
  else go_window(1);
  bring_front();
  if (first && !atomic_load(&g_vk)) rsl_hdr_start(g_win);
  int pw = 0, ph = 0;
  SDL_GetWindowSizeInPixels(g_win, &pw, &ph);
  atomic_store(&g_pw, pw);
  atomic_store(&g_ph, ph);
  rsl_vk_size(pw, ph);
  SDL_GetWindowSize(g_win, &a->cw, &a->ch);
}

static void unmake_main(void *p) {  // the Vulkan window it can't be drawn in: make_main makes OpenGL's then
  (void)p;
  SDL_DestroyWindow(g_win);
  g_win = NULL;
  g_full = g_native = 0;
}
#ifdef __ANDROID__
// The frames keep to a clock of ours: 1, and the swap doesn't wait for the display. A phone's screen changes its rate
// by itself: ours for as long as it isn't about the one asked for (RS_FPS, else 60)
static int own_clock(void) {
  static int now;
  int fps = rs_android_pace();
  if (fps != now) {
    d3d9_set_fixed_period(fps ? 1000000000ull / (uint64_t)fps : 0);
    if (fps)
      fprintf(stderr, "lp: the screen doesn't run at %d Hz: a frame every %.2f ms, vsync off\n", fps, 1000.0 / fps);
    else fprintf(stderr, "lp: the screen runs at %d Hz: the frames wait for it\n", rs_android_fps());
    now = fps;
  }
  return fps != 0;
}
static void fixed_rate(void) {}
#else
static int own_clock(void) { return rsp_fps() != 0; }

// RS_FPS: Present keeps the rate (with no window too), and the swap doesn't wait for the display.
static void fixed_rate(void) {
  static int said;
  int fps = rsp_fps();
  d3d9_set_fixed_period(fps ? 1000000000ull / (uint64_t)fps : 0);
  if (fps && !said) fprintf(stderr, "lp: RS_FPS=%d: a frame every %.2f ms, vsync off\n", fps, 1000.0 / fps);
  said = 1;
}
#endif

// The window's context, current on this thread through SDL, so that SDL's record of this thread names the window
// (SDL_GL_SwapWindow asks for that). For the first device nothing holds it: the main thread let it go. A later device
// may be made on a thread while another holds it (the presenting thread keeps it between its calls), so it is taken
// through the hand-over first (d3d9_ctx_hold, d3d9_ctx_egl.c). SDL's record may say it is current here still after
// it has been to another thread and back (CGL over EGL, which SDL doesn't see), and SDL_GL_MakeCurrent would then
// return at once: the record is cleared first.
static void *g_wcgl;  // the window's context as the devices have it (rs_gfx_cgl), once one has
static int take_context(void) {
  if (g_wcgl) d3d9_ctx_hold(g_wcgl);
  if (SDL_GL_GetCurrentContext() == g_glctx && SDL_GL_GetCurrentWindow() == g_win) SDL_GL_MakeCurrent(g_win, NULL);
  return SDL_GL_MakeCurrent(g_win, g_glctx);
}

static void lp_show(void *user, unsigned tex, int w, int h);
static void vk_presented(void);

rs_gfx_context *d3d9_platform_context(uint32_t hwnd, int w, int h) {
  if (any_shape()) lp_game_shape(w, h);  // the game's thread, before its first frame
  fixed_rate();
  if (offscreen_asked() || g_headless) return rs_gfx_create_offscreen(w, h);
  int dw, dh;
  lp_screen_size(&dw, &dh);
  g_force = lp_force_mode(getenv("RS_FULLSCREEN"));
  make_ask a = {hwnd, w, h, lp_initial_full(g_force, g_windowed, w, h, dw, dh), 0, 0};
  SDL_RunOnMainThread(make_main, &a, true);
  rs_gfx_context *ctx = NULL;
  if (g_win && atomic_load(&g_vk)) {
    ctx = rsl_vk_context(g_win, w, h, vk_presented);
    if (ctx) {
      w32_input_script();
      SDL_RunOnMainThread(script_main, NULL, true);
      rsl_vk_state(!rsp_fps(), atomic_load(&g_hidden));
      rsl_renderer_begun();
    } else {  // (the log has said why)
      rsl_renderer_ended();
      atomic_store(&g_vk, 0);
      SDL_RunOnMainThread(unmake_main, NULL, true);
      SDL_RunOnMainThread(make_main, &a, true);
    }
  }
  if (!ctx && g_win && take_context()) {
    w32_input_script();
    if (rsl_hdr_on()) rsl_hdr_gl_start();  // (before the game's first texture)
    ctx = rs_gfx_create_current(w, h, lp_show, NULL);
    if (ctx && !g_wcgl) g_wcgl = rs_gfx_cgl(ctx);
  } else if (!ctx && g_win) {
    fprintf(stderr, "lp: the window's OpenGL context can't be made current here: %s\n", SDL_GetError());
  }
  if (g_win && !ctx) w32_ctx_park(W32_PARK_BLOCK);  // (the hand-over's, held for it: the offscreen one has its own)
  fprintf(stderr, "lp: window for HWND 0x%x: %s %dx%d points, back buffer %dx%d (desktop %dx%d at %d%%%s): %s\n", hwnd,
          a.full ? "full screen" : "windowed", a.cw, a.ch, w, h, dw, dh, (int)lround(rsp_metal_scale() * 100),
          g_force < 0 ? "" : g_force ? ", RS_FULLSCREEN=1" : ", RS_FULLSCREEN=0",
          !ctx ? "no window context, offscreen" : atomic_load(&g_vk) ? "Vulkan window" : "OpenGL window");
  return ctx ? ctx : rs_gfx_create_offscreen(w, h);
}

// --- Present: the back buffer to the window (the presenting thread, the device locked, its context current) ---
// RS_GL_SNAPSHOT_DIR: the window as shown, every RS_GL_SNAPSHOT_SECS seconds (5), until <dir>/stop exists
static void snapshot(void) {
  static const char *dir;
  static double every = -1, next;
  static unsigned long n;
  if (every < 0) {
    dir = getenv("RS_GL_SNAPSHOT_DIR");
    const char *s = getenv("RS_GL_SNAPSHOT_SECS");
    every = s && atof(s) > 0 ? atof(s) : 5;
    next = now_s() + every;
  }
  n++;
  if (!dir || !*dir || now_s() < next) return;
  next = now_s() + every;
  char path[1024];
  struct stat st;
  snprintf(path, sizeof path, "%s/stop", dir);
  if (!stat(path, &st)) {
    dir = NULL;
    fprintf(stderr, "lp: snapshots stopped (%s exists)\n", path);
    return;
  }
  snprintf(path, sizeof path, "%s/frame_%06lu.ppm", dir, n);
  if (atomic_load(&g_vk)) rsl_vk_save_picture(rs_gfx_current(), path);
  else rsl_save_picture(g_win, path);
}

// --- Present on the Vulkan renderer ---
// Inside it, the device locked, the frame on its way: a mod's colour grade for the next one, and a picture
static void vk_presented(void) {
  rsl_vk_grade(rs_gfx_current());
  snapshot();
}

// At its end, the device let go: the wait for the screen, before the game reads its keys and its clock (vk_window.c). A
// screen that doesn't give the pace (no one sees the window) leaves it to d3d9_present_wait.
void d3d9_platform_presented(rs_gfx_context *ctx) {
  if (!atomic_load(&g_vk) || atomic_load(&g_display_lost)) return;
  int alone = !rsl_vk_wait(ctx, atomic_load(&g_period));
  if (atomic_exchange(&g_fast, alone) != alone) pace();
}

#ifdef __ANDROID__
// The app in the background: Android takes the window's surface, so the frames wait with the context let go
static void gate_let_go(void *u) { (void)u, SDL_GL_MakeCurrent(g_win, NULL); }
static void gate_take(void *u) {
  (void)u;
  if (!SDL_GL_MakeCurrent(g_win, g_glctx)) rs_android_lost();
  void (*fresh)(void) = (void (*)(void))rsl_gl_lib_fn("rs_system_gl_new_surface");
  if (fresh) fresh();
}
#endif

// What the picture leaves clear at the window's left and right: a phone's cut-outs, none elsewhere
static int clear_side(void) {
#ifdef __ANDROID__
  return rs_android_side();
#else
  return 0;
#endif
}

static void lp_show(void *user, unsigned tex, int w, int h) {
  (void)user;
  static int interval = -1;
#ifdef __ANDROID__
  if (rs_android_gate(gate_let_go, gate_take, NULL)) interval = -1;  // (the window's new surface has EGL's own)
#endif
  if (atomic_load(&g_display_lost)) return;  // (a swap without its X server can hold the game, which is on its way out)
  // SDL_GL_SwapWindow (rsl_show_frame) swaps only for a thread whose SDL record names the window. A thread that presents
  // for the first time has the context through the hand-over already (CGL over EGL), which SDL doesn't see: SDL's call
  // makes it so.
  if (SDL_GL_GetCurrentWindow() != g_win && !SDL_GL_MakeCurrent(g_win, g_glctx)) {
    static int said;
    if (!said++) fprintf(stderr, "lp: a Present from another thread can't be shown: %s\n", SDL_GetError());
    return;
  }
  if (!rsl_gl_calls("lp")) return;
  int ww = atomic_load(&g_pw), wh = atomic_load(&g_ph), r[4];
  if (ww <= 0 || wh <= 0) ww = w, wh = h;
  const int side = clear_side();
  lp_letterbox(w, h, ww - 2 * side, wh, r);
  r[0] += side;
  rsl_gl_saved s;
  rsl_gl_save(&s);  // (framebuffer 0 is the window's here: the driver's own call, not libRSOpenGL's)
  p_glDisable(GL_SCISSOR_TEST);
  p_glDisable(GL_FRAMEBUFFER_SRGB);
  p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  p_glClearColor(0, 0, 0, 1);
  p_glClear(GL_COLOR_BUFFER_BIT);  // the bars
  if (rsl_hdr_on()) {  // the same, in half floats, and then encoded for the screen
    rsl_hdr_show(tex, w, h, r, ww, wh);
  } else {
    rsl_fit_run(tex, w, h, r, ww, wh);
    rsl_sharpen_run(ww, wh);
    rsl_picture_grade_run(ww, wh);  // a mod's colour grade (rs_picture_grade), last
  }
  snapshot();
  // The swap with the window's framebuffer bound and its whole viewport, the game's state given back after it: an
  // overlay that draws in the swap (MangoHud) may draw into whatever is bound, and with the game's back buffer bound
  // it drew off the window (Raspberry Pi OS's MangoHud)
  p_glViewport(0, 0, ww, wh);
  int want = own_clock() ? 0 : 1;
  if (want != interval) SDL_GL_SetSwapInterval(interval = want);
#ifdef RS_GLES
  static void (*mark)(void);  // (a recording's frames: gl/glrec.c)
  static int marks;
  if (!marks++) mark = (void (*)(void))rsl_gl_lib_fn("rs_system_gl_frame");
  if (mark) mark();
#endif
#ifdef __ANDROID__
  rsl_before_swap(interval == 1);
  rs_android_swap(g_win);
  rsl_after_swap(interval == 1);
#else
  rsl_hdr_before_swap();
  // The swap, and then the wait for the screen, still in this Present: the game reads its keys and its song's clock
  // after it, as the Mac game does (frame_wait.c). A window no one can see has Present's own pacing alone.
  rsl_show_frame(g_win, interval == 1 && !atomic_load(&g_hidden), atomic_load(&g_period));
#endif
  rsl_gl_restore(&s);
  if (rsl_hdr_on()) rsl_hdr_after_show();
  // Pacing is Present's, after the unlock (d3d9_present_wait); here it is only measured: swaps that come faster than
  // the display (a compositor that does not hold them, a hidden Wayland window) for 30 frames in a row get its rate.
  static double last;
  static int quick;
  double t = now_s(), period = (double)atomic_load(&g_period) / 1e9;
#ifdef __ANDROID__
  period = 0;  // (Android's swaps do wait, for a rate that changes without a word to SDL)
#endif
  if (interval == 1 && !atomic_load(&g_fast) && !atomic_load(&g_hidden) && last > 0 && period > 0) {
    quick = t - last < 0.8 * period ? quick + 1 : 0;
    if (quick >= 30) {
      quick = 0;
      atomic_store(&g_fast, 1);
      pace();
      fprintf(stderr, "lp: the window's swaps don't wait for the display: Present keeps to %.0f Hz\n", 1 / period);
    }
  }
  last = t;
}

// --- input (main thread) -----------------------------------------------------------------------------------------
static void key_event(const SDL_KeyboardEvent *k) {
  int down = k->type == SDL_EVENT_KEY_DOWN;
  // Alt+Enter is the window's (the Mac's Control-Command-F), not the game's; F11 is the game's own toggle
  if ((k->scancode == SDL_SCANCODE_RETURN || k->scancode == SDL_SCANCODE_KP_ENTER) && (k->mod & SDL_KMOD_ALT)) {
    if (down && !k->repeat) toggle();
    return;
  }
  int modifier = rsl_mac_modifier_keycode(k->scancode);
  if (modifier >= 0) {  // a flagsChanged on the Mac: each edge with the key's own code, no repeats
    if (k->repeat) return;
    if (k->scancode == SDL_SCANCODE_CAPSLOCK) {  // the lock's state, as the Mac's flags have it
      if (down) w32_input_key(modifier, (k->mod & SDL_KMOD_CAPS) != 0, 0);
      return;
    }
    w32_input_key(modifier, down, 0);
    return;
  }
  int code = rsl_mac_keycode(k->scancode);
  if (code < 0) return;
  if (k->mod & SDL_KMOD_GUI) {  // Super, the Mac's Command: the desktop's shortcuts
    if (!down) w32_input_key(code, 0, 0);  // pressed before Super went down
    return;
  }
  uint32_t ch = (uint32_t)rsl_cocoa_character(k->scancode, k->mod);
  if (ch == '\n' || ch == 3) ch = '\r';  // Return / Enter type CR on Windows
  if (ch == 0x7f) ch = 8;                // Delete is Backspace
  w32_input_key(code, down, ch);
}

static void mouse_to_pixels(float x, float y, int32_t *px, int32_t *py, double *k) {
  int vw = 0, vh = 0;
  SDL_GetWindowSize(g_win, &vw, &vh);
  const int side = clear_side();
  lp_view_to_pixels(x - (float)side, y, vw - 2 * side, vh, g_bw, g_bh, px, py, k);
  if (*k <= 0) *k = 1;
}

static void event(const SDL_Event *e) {
#ifdef __ANDROID__
  if (rs_android_event(e)) return;
#endif
  if (!g_win) {
    if (e->type == SDL_EVENT_QUIT) quit();
    return;
  }
  switch (e->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: quit(); break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: unfocus(); break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: w32_input_focus(1); break;
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_OCCLUDED: set_hidden(1); break;
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_EXPOSED: set_hidden(0); break;
    // another screen, or this one at another rate (the desktop's settings, a laptop on battery)
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED: set_refresh(); break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      atomic_store(&g_pw, e->window.data1);
      atomic_store(&g_ph, e->window.data2);
      rsl_vk_size(e->window.data1, e->window.data2);
      break;
    case SDL_EVENT_WINDOW_RESIZED:
      if (!g_full && !g_native && now_s() >= g_ignore_until) {
        g_settle_at = now_s() + 0.3;
        g_settle_why = "resized";
      }
      break;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
      rsl_hdr_fullscreen(1);
      if (g_full) {
        rsl_screen_placed();
        break;  // ours
      }
      g_native = 1;
      rsl_screen_placed();
      g_settle_at = now_s() + 0.3;
      g_settle_why = "desktop full screen";
      break;
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
      rsl_hdr_fullscreen(0);
      if (g_native) {
        g_native = 0;
        g_settle_at = now_s() + 0.3;
        g_settle_why = "desktop full screen";
      } else if (g_full) {  // the desktop took ours away
        g_full = 0;
        log_mode("desktop");
      }
      break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: key_event(&e->key); break;
    case SDL_EVENT_MOUSE_MOTION: {
      int32_t x, y;
      double k;
      mouse_to_pixels(e->motion.x, e->motion.y, &x, &y, &k);
      w32_input_view_height(g_bh);
      w32_input_mouse_move(x, y, (int32_t)lround(e->motion.xrel / k), (int32_t)lround(e->motion.yrel / k));
      break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      int b = e->button.button == SDL_BUTTON_LEFT ? 0 : e->button.button == SDL_BUTTON_RIGHT ? 1
            : e->button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
      if (b >= 0) w32_input_mouse_button(b, e->type == SDL_EVENT_MOUSE_BUTTON_DOWN);
      break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
      int up;
      if (rsp_scroll_event(e->wheel.y, &up)) w32_input_mouse_wheel(up ? 120 : -120);
      break;
    }
    default: break;
  }
}

// --- the main thread ----------------------------------------------------------------------------------------------
static void *gfx_function(const char *name) { return dlsym(RTLD_DEFAULT, name); }  // (libRSOpenGL is linked)

void lp_window_init(void) {
  // RS_GL_MTENGINE=1 (Adv Display Settings' Multithreaded GL Engine): Mesa's own thread, read as the context is made
  const char *mt = getenv("RS_GL_MTENGINE");
  if (mt && !strcmp(mt, "1")) setenv("mesa_glthread", "true", 0);
  rsl_sdl_tag = "lp:";
  // The renderer, before the first context is made. (With one in the environment libRSOpenGL has tried it already, as it
  // was loaded, and the log has why not: it isn't asked again.)
  char home[4096];
  lp_host_home(home, sizeof home);
  const char *env = getenv("RS_GL_BACKEND");
  if (!strcmp(rsl_renderer(home), "vulkan")) {
    rsl_renderer_opens();
    if ((env && *env ? rs_gfx_backend() : rs_gfx_select(RS_GFX_VULKAN)) == RS_GFX_VULKAN && rsl_vk_chosen(gfx_function))
      atomic_store(&g_vk, 1);
    else rsl_renderer_ended();
  }
  // EGL on X11 and Wayland alike, which libRSSystemGL asks for the current context (linux/gl/system_gl.c)
  SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
  SDL_SetHint(SDL_HINT_APP_ID, "rs-rearmed");  // (stage 3's launcher names Learn & Play's own)
  rsl_hdr_prefer_wayland();
  if (SDL_Init(SDL_INIT_VIDEO)) {
#ifdef __ANDROID__
    rs_android_init();
    rs_android_ready();  // (the microphone asked for, before the game lists its inputs)
    lp_android_follow_menus();
#endif
    return;
  }
  if (offscreen_asked()) {
    fprintf(stderr, "lp: no display (%s): LP_OFFSCREEN=1, so on without a window\n", SDL_GetError());
    g_headless = 1;
    return;
  }
  char msg[512];
  snprintf(msg, sizeof msg, "Rocksmith 2014 Learn & Play found no display to open its window on: %s", SDL_GetError());
  fprintf(stderr, "lp: no display: %s\n", SDL_GetError());
  lp_host_fail(msg);
}

void lp_window_loop(void) {
  if (g_headless)
    for (;;) pause();
  for (;;) {
    SDL_Event e;
#ifdef __ANDROID__
    rs_android_wait_ms();  // (the touch screen's and the keyboard's keys that are due; every 10 ms, below)
#endif
    if (atomic_load(&g_display_lost)) {  // (nothing more is asked of a display that isn't there)
      if (!g_quit_at) {
        fprintf(stderr, "lp: the display is gone\n");
        quit();
      }
      SDL_Delay(10);
    } else if (SDL_WaitEventTimeout(&e, 10)) {
      event(&e);
      while (SDL_PollEvent(&e)) event(&e);
    }
    double t = now_s();
    for (int i = 0; i < g_nsteps; i++)
      if (g_step[i].due && t >= g_step[i].due) {
        g_step[i].due = 0;
        run_step(i);
      }
    if (g_settle_at && t >= g_settle_at) {
      g_settle_at = 0;
      log_mode(g_settle_why);
      follow_window(g_settle_why);
    }
    if (g_quit_at && t >= g_quit_at) {
      fprintf(stderr, "lp: the game did not quit in %d s\n", LP_QUIT_WAIT);
      leave(0);
    }
  }
}
