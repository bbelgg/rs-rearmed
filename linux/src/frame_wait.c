// A frame shown, and the wait for the screen's next turn, for both programs' windows (rsl_sdl.h: rsl_show_frame): the
// Mac game's shell (shell.c) and Learn & Play's (linux/lp/lp_window.c).
//
// The wait comes once a frame is shown and before the game begins the next one, so what a game reads at a frame's
// start, its keys and its song's clock, is as new as it can be. And it is for the same thing on every desktop: while
// the game makes a frame, one finished picture waits for the screen and no more, as with the Mac's three drawables.
// So every frame has the same way to the screen, two refreshes and the desktop's own time, whatever came before it,
// and its notes keep their place against the music.
//
//   X11, and any other way than Wayland: left to itself Mesa up to 25 waits for a free picture, in the next frame, where
//   that first draws into the window. Two finished pictures wait by then, or one, or none, as the frames before have left
//   it. Here the wait is for the last picture but one to be on the screen. (Mesa from 26 on lets one wait itself.)
//
//   Wayland: SDL has it so already. It waits for the desktop's answer to the last frame (wl_surface.frame), hands
//   over this one, and the game begins the next.
//
// With low-latency presentation (RS_METAL_DRAWABLES=2) no finished picture waits: the game begins a frame as the last
// one is on the screen, or on Wayland is answered, and each is there a refresh sooner, as with the Mac's two
// drawables. The processor's and the graphics card's work on a frame then have one refresh together.
//
// A PC that can't keep to that gets its queue back (rsl_more_waits: the rule alone, for its test): where frames come late
// one picture more waits for a while, up to the two that the driver has room for. Through Xwayland low-latency
// presentation always comes to that: a picture goes to the desktop at one refresh and is on the screen at the next.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE  // (ppoll)
#endif
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rsl.h"
#include "rsl_sdl.h"

// --- how many wait: the rule ---
// As many pictures wait as are asked for, one or with low latency none, as long as the frames keep to the screen. More
// than LATE of a second's frames late, and one more waits; where one was to wait it takes two such seconds in a row, as a
// load has one. It does for ten seconds at least, and three times as long each time after, up to ten minutes, so that a PC
// which can't do with fewer is only asked again now and then. Then a second with no late frame ends it; for none to wait,
// one in which the game's part of a frame left a quarter of a refresh besides. A frame three refreshes late and longer
// than STOP besides is no late one but a stop: a load, a window no one saw. (By the refreshes alone, a slow PC's every
// frame would be one on a fast screen.)
#define SECOND INT64_C(1000000000)
#define MILLISECOND INT64_C(1000000)
#define LATE 3
#define STOP (60 * MILLISECOND)
#define HOLD_FIRST (10 * SECOND)
#define HOLD_MOST (600 * SECOND)

int rsl_more_waits(rsl_queue_rule *r, int asked, int most, int64_t begun, int64_t drawn, int64_t now, int64_t period) {
  if (!r->hold) r->hold = HOLD_FIRST, r->since = now;
  int64_t frame = r->last ? now - r->last : 0;  // (LAST 0: none before)
  r->last = now;
  if (period <= 0 || frame <= 0) return r->more;
  if (frame > period * 7 / 2 && frame > STOP) {
    r->left = 0, r->bad = 0;
    return r->more;
  }
  if (r->left <= 0) r->left = SECOND, r->late = 0, r->longest = 0;
  r->left -= frame;
  r->late += frame > period * 3 / 2;
  if (begun && drawn - begun > r->longest) r->longest = drawn - begun;
  if (r->late > LATE && asked + r->more < most && (asked + r->more == 0 || r->bad)) {
    r->more++, r->bad = 0, r->left = 0, r->since = now, r->until = now + r->hold;
    r->hold = r->hold * 3 > HOLD_MOST ? HOLD_MOST : r->hold * 3;
    return r->more;
  }
  if (r->left > 0) return r->more;
  r->bad = r->late > LATE;
  if (r->more && now >= r->until && !r->late && (asked + r->more > 1 || r->longest < period * 3 / 4)) {
    r->more--, r->since = now, r->until = now + HOLD_FIRST;
  } else if (!r->more && now - r->since > 60 * SECOND) {
    r->hold = HOLD_FIRST;
  }
  return r->more;
}

// --- Wayland: the desktop's answers, on a queue of our own ---
// libwayland-client's calls by name, from the library SDL has loaded (this program links neither).
typedef struct wl_proxy wl_proxy;
typedef struct wl_display wl_display;
typedef struct wl_event_queue wl_event_queue;
static struct {
  int state;  // 0: not looked for; 1: here; -1: not to be had (SDL's own wait stays)
  wl_display *display;
  wl_event_queue *queue;
  wl_proxy *surface;  // the window's, its events on our queue
  wl_proxy *asked;    // the answer still to come, or NULL
  const void *callback_interface;
  wl_proxy *(*constructor)(wl_proxy *, uint32_t, const void *, ...);
  int (*add_listener)(wl_proxy *, void (**)(void), void *);
  void (*destroy)(wl_proxy *);
  int (*prepare_read)(wl_display *, wl_event_queue *);
  int (*read_events)(wl_display *);
  void (*cancel_read)(wl_display *);
  int (*dispatch)(wl_display *, wl_event_queue *);
  int (*flush)(wl_display *);
  int (*fd)(wl_display *);
} g_wl;

static int wayland_ready(SDL_Window *window) {
  if (g_wl.state) return g_wl.state > 0;
  g_wl.state = -1;
  SDL_PropertiesID p = SDL_GetWindowProperties(window);
  g_wl.display = SDL_GetPointerProperty(p, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, NULL);
  void *surface = SDL_GetPointerProperty(p, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);
  void *lib = g_wl.display && surface ? dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_NOLOAD) : NULL;
  if (!lib) return 0;
  wl_event_queue *(*create_queue)(wl_display *) = (wl_event_queue *(*)(wl_display *))dlsym(lib, "wl_display_create_queue");
  wl_proxy *(*create_wrapper)(void *) = (wl_proxy *(*)(void *))dlsym(lib, "wl_proxy_create_wrapper");
  void (*set_queue)(wl_proxy *, wl_event_queue *) = (void (*)(wl_proxy *, wl_event_queue *))dlsym(lib, "wl_proxy_set_queue");
  g_wl.callback_interface = dlsym(lib, "wl_callback_interface");
#define F(field, name) ((g_wl.field = (__typeof__(g_wl.field))dlsym(lib, name)) != NULL)
  int all = create_queue && create_wrapper && set_queue && g_wl.callback_interface &&
            F(constructor, "wl_proxy_marshal_constructor") && F(add_listener, "wl_proxy_add_listener") &&
            F(destroy, "wl_proxy_destroy") && F(prepare_read, "wl_display_prepare_read_queue") &&
            F(read_events, "wl_display_read_events") && F(cancel_read, "wl_display_cancel_read") &&
            F(dispatch, "wl_display_dispatch_queue_pending") && F(flush, "wl_display_flush") && F(fd, "wl_display_get_fd");
#undef F
  if (!all || !(g_wl.queue = create_queue(g_wl.display)) || !(g_wl.surface = create_wrapper(surface))) return 0;
  set_queue(g_wl.surface, g_wl.queue);
  g_wl.state = 1;
  return 1;
}

static void answered(void *data, wl_proxy *callback, uint32_t time) {
  (void)data, (void)time;
  g_wl.destroy(callback);
  g_wl.asked = NULL;
}

// The next frame handed over is to be answered (one answer at a time: a window no one sees gets none)
static void wayland_ask(void) {
  static void (*const listener[])(void) = {(void (*)(void))answered};
  if (g_wl.asked) return;
  g_wl.asked = g_wl.constructor(g_wl.surface, 3 /* wl_surface.frame */, g_wl.callback_interface, NULL);
  if (g_wl.asked) g_wl.add_listener(g_wl.asked, (void (**)(void))listener, NULL);
}

// The answer waited for, 50 ms at most, as SDL has it: a hidden window's frames get none. Whether it came.
static int wayland_wait(void) {
  int64_t end = (int64_t)SDL_GetTicksNS() + 50000000;
  while (g_wl.asked) {
    if (g_wl.prepare_read(g_wl.display, g_wl.queue) != 0) {  // (events of ours are here already)
      if (g_wl.dispatch(g_wl.display, g_wl.queue) < 0) return 0;
      continue;
    }
    g_wl.flush(g_wl.display);
    int64_t left = end - (int64_t)SDL_GetTicksNS();
    struct pollfd p = {g_wl.fd(g_wl.display), POLLIN, 0};
    struct timespec t = {0, left > 0 ? left : 0};
    int n = left > 0 ? ppoll(&p, 1, &t, NULL) : 0;
    if (n <= 0) {
      g_wl.cancel_read(g_wl.display);
      if (n < 0 && errno == EINTR) continue;
      return 0;
    }
    if (g_wl.read_events(g_wl.display) < 0 || g_wl.dispatch(g_wl.display, g_wl.queue) < 0) return 0;  // (the desktop is gone)
  }
  return 1;
}

// --- elsewhere ---
// The window's next picture, asked for: its age makes the driver choose it, and wait for one where all are in use (Mesa:
// eglQuerySurface has the loader find the back buffer), with nothing drawn and no OpenGL state touched
static void next_picture(SDL_Window *window) {
  static unsigned (*query)(void *, void *, int, int *);
  static int tried;
  if (!tried++) query = (unsigned (*)(void *, void *, int, int *))SDL_EGL_GetProcAddress("eglQuerySurface");
  void *display = query ? SDL_EGL_GetCurrentDisplay() : NULL, *surface = display ? SDL_EGL_GetWindowSurface(window) : NULL;
  int age;
  if (surface && !query(display, surface, 0x313D /* EGL_BUFFER_AGE_EXT */, &age)) query = NULL;  // (a driver without it)
}

// Until WAITING of the HANDED_OVER pictures at most wait for the screen, for a tenth of a second at most. The driver
// knows how many have been there (EGL_CHROMIUM_sync_control, Mesa's on X11), but not how to wait for one: it is asked
// just after the next refresh, which is when a picture comes. Word of it can be late, so it is asked again from there on,
// each time after twice as long, and at the refresh after that. Without it, the driver's own queue stays as it is.
static void shown_but(SDL_Window *window, uint64_t handed_over, unsigned waiting, int64_t period) {
  static unsigned (*values)(void *, void *, uint64_t *, uint64_t *, uint64_t *);
  static int64_t before;  // handed over before the first picture of the driver's count, which a window made anew begins
  static int tried;
  if (!tried++) values = (__typeof__(values))SDL_EGL_GetProcAddress("eglGetSyncValuesCHROMIUM");
  for (int64_t begun = 0; values;) {
    uint64_t clock = 0, refresh = 0, count = 0;  // (when the last refresh it knows of was, in us, and that one's number)
    if (!values(SDL_EGL_GetCurrentDisplay(), SDL_EGL_GetWindowSurface(window), &clock, &refresh, &count)) {
      values = NULL;
      return;
    }
    int64_t under_way = (int64_t)handed_over - (before + (int64_t)count);
    if (under_way < 0) before += under_way, under_way = 0;
    if (under_way <= (int64_t)waiting) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    int64_t now = (int64_t)t.tv_sec * SECOND + t.tv_nsec, since = now - (int64_t)clock * 1000;
    // (this refresh's word can still come: a refresh was waited for, or has just been, or has gone by without)
    int due = begun || since < MILLISECOND || since >= period;
    if (!begun) begun = now;
    if (now - begun > SECOND / 10) {
      before += under_way - waiting;  // (a count begun again, or pictures that take this long: put right above later)
      return;
    }
    if ((since %= period) < 0) since += period;
    int64_t next = MILLISECOND / 5;
    while (next <= since + MILLISECOND / 10) next *= 2;
    if (!due || next > period / 2) next = period + MILLISECOND / 5;
    now += next - since;
    t.tv_sec = now / SECOND, t.tv_nsec = now % SECOND;
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
  }
}

// --- a frame ---
static int first_wanted(void) {  // RS_WAIT_FIRST=0: the wait and the queue as the driver and SDL have them
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_WAIT_FIRST");
    on = !(e && *e == '0');
  }
  return on;
}

void rsl_show_frame(SDL_Window *window, int vsync, uint64_t period_ns) {
  static int wayland = -1;
  if (wayland < 0) {
    const char *driver = SDL_GetCurrentVideoDriver();
    wayland = driver && !strcmp(driver, "wayland");
  }
  static rsl_queue_rule rule;
  static int64_t begun;         // the game's frame began: the end of the last call
  static uint64_t handed_over;  // the window's pictures so far
  int64_t drawn = (int64_t)SDL_GetTicksNS(), period = (int64_t)period_ns;
  int wait = vsync && first_wanted() && period > 0, seen = 1;
  int asked = wait && rsl_low_latency() && (!wayland || wayland_ready(window)) ? 0 : 1;
  int most = wayland ? 1 : 2, waiting = asked + rule.more < most ? asked + rule.more : most;  // (SDL has one wait on Wayland)
  if (wayland) {
    int interval = 0;  // (at an interval of 1 SDL waits for its own answers, at 0 for none)
    if (vsync && SDL_GL_GetSwapInterval(&interval) && interval != (waiting > 0)) SDL_GL_SetSwapInterval(waiting > 0);
    if (!waiting) wayland_ask();
  }
  rsl_before_swap(vsync);
  SDL_GL_SwapWindow(window);
  handed_over++;
  if (!rule.more) rsl_after_swap(vsync);  // low-latency presentation: the graphics card done with it
  int64_t done = (int64_t)SDL_GetTicksNS();
  if (wayland) {
    if (!waiting) seen = wayland_wait();
  } else if (wait) {
    next_picture(window);
    // (a frame that took a refresh has the last one on the screen by now, and no time to ask)
    if (!waiting || done - begun < period * 15 / 16) shown_but(window, handed_over, (unsigned)waiting, period);
  }
  int64_t now = (int64_t)SDL_GetTicksNS();
  if (!wait || !seen) {
    rule.last = 0;  // (a window no one sees: no frame of the rule's)
  } else {
    int was = rule.more;
    if (rsl_more_waits(&rule, asked, most, begun, drawn, now, period) != was)
      fprintf(stderr, "%s frames %s: %d wait%s for the screen from here\n", rsl_sdl_tag,
              rule.more > was ? "come late" : "keep to the screen again", asked + rule.more, asked + rule.more == 1 ? "s" : "");
  }
  begun = now;
}
