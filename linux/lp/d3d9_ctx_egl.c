// Learn & Play's D3D9 layer on Linux: its OpenGL context passed between threads, current on one at a time.
//
// The layer makes the device's context current on whatever thread calls in (d3d9_internal.h), which CGL and Metal
// allow on several threads at once. EGL lets a context be current on one thread only, and the window's is one
// context with one framebuffer object of the device's and one cache of its state: it can't be shared with a second
// context. So the context is handed over:
//   - the thread that presents (the device's owner, the game's thread) keeps it between its calls;
//   - another thread gets it when it calls into the device (d3d9_ctx_take, at the outermost lock), waiting until the
//     holder lets go, and always lets go when its call ends (d3d9_ctx_leave, at the outermost unlock);
//   - the owner lets go at the end of a call when another thread wants it, and before it blocks in a Win32 wait
//     (w32_ctx_park, from win32_ksync.c and win32_user32.c), so no Win32 wait can hold the context while the thread
//     it waits for needs it to go on;
//   - a thread that ends holding it lets go as it ends (a thread-specific value's destructor), and stops presenting;
//   - a later device over the window's context, made on a thread that doesn't hold it, takes it through the same
//     hand-over before it is made current there (d3d9_ctx_hold, from lp_window.c).
// The thread that holds the context has the device to itself, so the device needs no lock beside it: the game's thread,
// which makes nearly all of the thousands of calls a frame, takes no mutex in them. It keeps the device as it keeps the
// context, and gives both up when another thread asks.
// The state belongs to the context (rs_gfx_cgl: the window's EGL context, whichever wrapper of it a device has).
//
// With the Vulkan renderer there is nothing to hand over: its context can be current on several threads, one of which at a
// time calls it. So the device has its lock there, as on the Mac, and each thread makes the context current for its own
// calls (d3d9_ctx_take).
//
// env: LP_GL_LOG=1  each hand-over, and how many there were each second
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "d3d9_internal.h"
#include "rs_gfx.h"
#include "win32_shims.h"

typedef struct d3d9_hand {
  void *cgl;                 // the context's (rs_gfx_cgl)
  pthread_mutex_t m;
  pthread_cond_t cv;
  _Atomic uintptr_t holder;  // the thread it is current on (thread_id), 0 none
  _Atomic uintptr_t owner;   // the thread that presents: it keeps the context between its calls
  _Atomic int wanted;        // threads waiting for it
  int reserved;              // let go for a thread that waits: one of those takes it next, not a newcomer
  unsigned long passes;      // hand-overs, for LP_GL_LOG
} hand;

#define HANDS 16
static hand g_hands[HANDS];
static int g_nhands;
static pthread_mutex_t g_hands_mu = PTHREAD_MUTEX_INITIALIZER;

static _Thread_local char t_id;          // its address names the thread
static _Thread_local int t_depth;        // this thread's calls into the device, one inside another
static _Thread_local hand *t_held;       // the context this thread holds, NULL none
static uintptr_t thread_id(void) { return (uintptr_t)&t_id; }

static int gl_log(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("LP_GL_LOG");
    on = e && *e == '1';
  }
  return on;
}

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + t.tv_nsec / 1e9;
}

static int no_hand(void) {  // (asked once: whoever calls has a device or its context, and so the renderer is settled)
  static _Atomic int none = -1;
  int n = atomic_load_explicit(&none, memory_order_relaxed);
  if (n < 0) atomic_store(&none, n = rs_gfx_backend() == RS_GFX_VULKAN);
  return n;
}

static hand *hand_of(void *cgl) {
  pthread_mutex_lock(&g_hands_mu);
  hand *h = NULL;
  for (int k = 0; k < g_nhands && !h; k++)
    if (g_hands[k].cgl == cgl) h = &g_hands[k];
  if (!h) {
    if (g_nhands == HANDS) {
      fprintf(stderr, "d3d9: more than %d OpenGL contexts: the last one's hand-over state is shared\n", HANDS);
      h = &g_hands[HANDS - 1];
    } else {
      h = &g_hands[g_nhands++];
      h->cgl = cgl;
      pthread_mutex_init(&h->m, NULL);
      pthread_cond_init(&h->cv, NULL);
    }
  }
  pthread_mutex_unlock(&g_hands_mu);
  return h;
}

// A thread that ends holding the context lets it go, and one that presented no longer does: its id would stay the
// holder or owner, which no other thread could take the context from, and which a later thread's t_id at the same
// address would take for its own. Any thread, the Win32 layer's or not, through glibc's thread_local destructors,
// which run before the thread-specific values' destructors, EGL's among them: let go from one of those, after EGL's
// own had run, the context came out upside down on the next thread to take it (Mesa, on the Bazzite PC).
extern int __cxa_thread_atexit_impl(void (*fn)(void *), void *obj, void *dso);
extern void *__dso_handle;
static void let_go(hand *h, const char *why);
static _Thread_local int t_at_end;  // thread_ends is registered for this thread
static void thread_ends(void *v) {
  (void)v;
  pthread_mutex_lock(&g_hands_mu);
  int n = g_nhands;
  pthread_mutex_unlock(&g_hands_mu);
  for (int k = 0; k < n; k++) {
    uintptr_t me = thread_id();
    atomic_compare_exchange_strong(&g_hands[k].owner, &me, 0);
  }
  if (t_held) let_go(t_held, "its thread ended");
}
static void at_end(void) {  // this thread holds a context or presents
  if (!t_at_end) t_at_end = !__cxa_thread_atexit_impl(thread_ends, NULL, &__dso_handle);
}
static void held(hand *h) {
  t_held = h;
  at_end();
}

// This thread lets go of the context it holds.
static void let_go(hand *h, const char *why) {
  rs_gfx_make_current(NULL);  // (EGL flushes it first)
  t_held = NULL;
  pthread_mutex_lock(&h->m);
  atomic_store(&h->holder, 0);
  h->reserved = atomic_load(&h->wanted) > 0;
  h->passes++;
  pthread_cond_broadcast(&h->cv);
  pthread_mutex_unlock(&h->m);
  if (gl_log()) fprintf(stderr, "d3d9: the OpenGL context let go (%s)\n", why);
}

// D's, looked up at its first call (by any thread: each finds the same)
static hand *device_hand(d3d9_device *d) {
  hand *h = __atomic_load_n(&d->hand, __ATOMIC_ACQUIRE);
  if (!h) __atomic_store_n(&d->hand, h = hand_of(rs_gfx_cgl(d->ctx)), __ATOMIC_RELEASE);
  return h;
}

void d3d9_ctx_owner(d3d9_device *d) {
  if (no_hand()) return;
  hand *h = device_hand(d);
  uintptr_t me = thread_id();
  if (atomic_load(&h->owner) != me) {
    atomic_store(&h->owner, me);
    at_end();
  }
}

// This thread waits until no other holds the context, then holds it.
static void take(hand *h) {
  uintptr_t me = thread_id();
  if (atomic_load(&h->owner) != me) {
    static atomic_int said;
    if (!atomic_exchange(&said, 1))
      fprintf(stderr, "d3d9: a second thread calls the device: on Linux its OpenGL context passes between the threads "
                      "(LP_GL_LOG=1 logs it)\n");
  }
  pthread_mutex_lock(&h->m);
  int waited = 0;
  double t0 = 0, said = 1;
  while ((atomic_load(&h->holder) && atomic_load(&h->holder) != me) || (h->reserved && !waited)) {
    if (!waited++) {
      atomic_fetch_add(&h->wanted, 1);
      t0 = now_s();
    }
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    ts.tv_nsec += 100000000;
    if (ts.tv_nsec >= 1000000000) ts.tv_sec++, ts.tv_nsec -= 1000000000;
    pthread_cond_clockwait(&h->cv, &h->m, CLOCK_MONOTONIC, &ts);
    double t = now_s() - t0;
    if (t >= said) {
      fprintf(stderr, "d3d9: a thread has waited %.0f s for the OpenGL context, which another thread holds\n", t);
      said = said < 1.5 ? 5 : said + 5;
    }
  }
  if (waited) atomic_fetch_sub(&h->wanted, 1);
  atomic_store(&h->holder, me);
  h->reserved = 0;
  if (gl_log()) {
    static double last;
    static unsigned long last_passes;
    double t = now_s();
    fprintf(stderr, "d3d9: the OpenGL context taken by %s thread%s\n",
            atomic_load(&h->owner) == me ? "the presenting" : "another", waited ? " after a wait" : "");
    if (t - last >= 1) {
      fprintf(stderr, "d3d9: %lu hand-overs of the OpenGL context in the last second\n", h->passes - last_passes);
      last = t;
      last_passes = h->passes;
    }
  }
  pthread_mutex_unlock(&h->m);
}

// The device for this thread's call (d3d9_dev_lock). The usual one is the presenting thread's, which holds the context
// still: t_held says so, as no other thread takes it away.
void d3d9_ctx_take(d3d9_device *d) {
  if (no_hand()) {
    pthread_mutex_lock(&d->mu);
    if (rs_gfx_current() != d->ctx) rs_gfx_make_current(d->ctx);
    return;
  }
  if (t_depth++ > 0) return;
  hand *h = device_hand(d);
  if (t_held != h) {
    int mine = atomic_load(&h->holder) == thread_id();  // (held beside another window's context)
    if (!mine) take(h);
    held(h);
    if (mine && rs_gfx_current() == d->ctx) return;
  } else if (rs_gfx_current() == d->ctx) {
    return;
  }
  rs_gfx_make_current(d->ctx);  // (just taken, or another wrapper of the same context was current)
}

// A device about to be made over a context that has one already (CGL: rs_gfx_cgl of the other's), on this thread:
// it takes the context through the hand-over, outside any device's call, and holds it as the presenter does between
// its calls, for the caller to make it current. The device's next call keeps it; w32_ctx_park lets it go.
void d3d9_ctx_hold(void *cgl) {
  if (t_depth > 0 || !cgl || no_hand()) return;
  hand *h = hand_of(cgl);
  if (atomic_load(&h->holder) != thread_id()) take(h);
  held(h);
}

// The end of the call (d3d9_dev_unlock)
void d3d9_ctx_leave(d3d9_device *d) {
  if (no_hand()) {
    pthread_mutex_unlock(&d->mu);
    return;
  }
  if (--t_depth > 0) return;
  hand *h = t_held;
  if (!h) return;
  if (atomic_load(&h->owner) == thread_id() && !atomic_load(&h->wanted)) return;  // the presenter keeps it
  let_go(h, atomic_load(&h->owner) == thread_id() ? "another thread wants it" : "a call from another thread ended");
}

// Before a Win32 wait blocks (w32_ctx_park, win32_shims.h): the context this thread holds outside the device goes,
// for any wait (W32_PARK_BLOCK), or only when another thread waits for it (W32_PARK_YIELD: Sleep(0), SwitchToThread).
void w32_ctx_park(int how) {
  hand *h = t_held;
  if (!h || t_depth > 0) return;
  if (how == W32_PARK_YIELD && !atomic_load(&h->wanted)) return;
  let_go(h, how == W32_PARK_YIELD ? "a yield while another thread wants it" : "a Win32 wait");
}
