// pthreads and the scheduler. glibc's objects are no larger than Darwin's (mutex 40 bytes in 64, condition 48 in
// 48, attributes 56 in 64), so the image's own storage holds them and most calls are the host's (`same`). Here
// are the ones where a number, a size or a first use differs. Every returned error number is Darwin's.
#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "dw.h"

// --- objects with Darwin's static initializer ---
// PTHREAD_MUTEX_INITIALIZER on Darwin is a signature in the first 8 bytes, which glibc would read as a mutex held
// by someone. glibc's own objects never begin with these values, so the signature tells an object that was never
// initialized by a call, and it is made then, once, under one lock of ours.
//
// The check outside that lock reads the first 8 bytes with acquire, and the object is made beside it and put in place
// with those 8 bytes last, with release: a thread that sees the signature gone sees the whole object. On x86-64 both
// are plain moves; on arm64 another thread could otherwise see the first word cleared before the mutex's kind (the
// recursive one locked as a normal one).
#define SIG_MUTEX 0x32AAABA7ull
#define SIG_MUTEX_ERRORCHECK 0x32AAABA1ull
#define SIG_MUTEX_RECURSIVE 0x32AAABA2ull
#define SIG_COND 0x3CB0B1BBull

static pthread_mutex_t g_first_use = PTHREAD_MUTEX_INITIALIZER;

static uint64_t first_word(const void *o) { return __atomic_load_n((const uint64_t *)o, __ATOMIC_ACQUIRE); }

// the object made in made (n bytes) to o, its first 8 bytes last
static void put_made(void *o, const void *made, size_t n) {
  memcpy((char *)o + 8, (const char *)made + 8, n - 8);
  uint64_t w;
  memcpy(&w, made, 8);
  __atomic_store_n((uint64_t *)o, w, __ATOMIC_RELEASE);
}

static int mutex_sig(uint64_t sig) {
  return sig == SIG_MUTEX || sig == SIG_MUTEX_ERRORCHECK || sig == SIG_MUTEX_RECURSIVE;
}

static void make_mutex(pthread_mutex_t *m) {
  if (!mutex_sig(first_word(m))) return;
  pthread_mutex_lock(&g_first_use);
  uint64_t sig = first_word(m);
  if (mutex_sig(sig)) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, sig == SIG_MUTEX_RECURSIVE ? PTHREAD_MUTEX_RECURSIVE
                                     : sig == SIG_MUTEX_ERRORCHECK ? PTHREAD_MUTEX_ERRORCHECK : PTHREAD_MUTEX_NORMAL);
    pthread_mutex_t made;
    pthread_mutex_init(&made, &attr);
    pthread_mutexattr_destroy(&attr);
    put_made(m, &made, sizeof made);
  }
  pthread_mutex_unlock(&g_first_use);
}

static void make_cond(pthread_cond_t *c) {
  if (first_word(c) != SIG_COND) return;
  pthread_mutex_lock(&g_first_use);
  if (first_word(c) == SIG_COND) {
    pthread_cond_t made;
    pthread_cond_init(&made, NULL);
    put_made(c, &made, sizeof made);
  }
  pthread_mutex_unlock(&g_first_use);
}

int dw_pthread_mutex_lock(pthread_mutex_t *m) {
  make_mutex(m);
  return DW_ERR(pthread_mutex_lock(m));
}
DW_FUNCTION("_pthread_mutex_lock", dw_pthread_mutex_lock);

int dw_pthread_mutex_trylock(pthread_mutex_t *m) {
  make_mutex(m);
  return DW_ERR(pthread_mutex_trylock(m));
}
DW_FUNCTION("_pthread_mutex_trylock", dw_pthread_mutex_trylock);

int dw_pthread_mutex_unlock(pthread_mutex_t *m) {
  make_mutex(m);
  return DW_ERR(pthread_mutex_unlock(m));
}
DW_FUNCTION("_pthread_mutex_unlock", dw_pthread_mutex_unlock);

int dw_pthread_mutex_destroy(pthread_mutex_t *m) {
  make_mutex(m);
  return DW_ERR(pthread_mutex_destroy(m));
}
DW_FUNCTION("_pthread_mutex_destroy", dw_pthread_mutex_destroy);

int dw_pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
  make_cond(c);
  make_mutex(m);
  return DW_ERR(pthread_cond_wait(c, m));
}
DW_FUNCTION("_pthread_cond_wait", dw_pthread_cond_wait);

// The struct is the same; the timeout's number is not (60 on Darwin, 110 here). The time is the wall clock's, and
// Darwin works out what is left of it as the wait begins: a clock set back meanwhile doesn't make the wait longer.
// glibc's own sleeps until the wall clock is there, so what is left is waited for on the steady clock here.
int dw_pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until) {
  make_cond(c);
  make_mutex(m);
  if (until->tv_nsec < 0 || until->tv_nsec >= 1000000000L) return 22;  // EINVAL
  struct timespec wall, end;
  clock_gettime(CLOCK_REALTIME, &wall);
  clock_gettime(CLOCK_MONOTONIC, &end);
  end.tv_sec += until->tv_sec - wall.tv_sec;
  end.tv_nsec += until->tv_nsec - wall.tv_nsec;
  if (end.tv_nsec < 0) end.tv_sec--, end.tv_nsec += 1000000000L;
  if (end.tv_nsec >= 1000000000L) end.tv_sec++, end.tv_nsec -= 1000000000L;
  if (end.tv_sec < 0) end.tv_sec = 0;  // (long past)
  return DW_ERR(pthread_cond_clockwait(c, m, CLOCK_MONOTONIC, &end));
}
DW_FUNCTION("_pthread_cond_timedwait", dw_pthread_cond_timedwait);

// Darwin's wait for at most a while, which RAD's Bink library uses. glibc's waits until a time: the steady clock's.
int dw_pthread_cond_timedwait_relative_np(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *wait) {
  make_cond(c);
  make_mutex(m);
  struct timespec end;
  clock_gettime(CLOCK_MONOTONIC, &end);
  if (wait) {
    end.tv_sec += wait->tv_sec;
    end.tv_nsec += wait->tv_nsec;
    while (end.tv_nsec >= 1000000000L) end.tv_sec++, end.tv_nsec -= 1000000000L;
  }
  return DW_ERR(pthread_cond_clockwait(c, m, CLOCK_MONOTONIC, &end));
}
DW_FUNCTION("_pthread_cond_timedwait_relative_np", dw_pthread_cond_timedwait_relative_np);

int dw_pthread_cond_signal(pthread_cond_t *c) {
  make_cond(c);
  return DW_ERR(pthread_cond_signal(c));
}
DW_FUNCTION("_pthread_cond_signal", dw_pthread_cond_signal);

int dw_pthread_cond_broadcast(pthread_cond_t *c) {
  make_cond(c);
  return DW_ERR(pthread_cond_broadcast(c));
}
DW_FUNCTION("_pthread_cond_broadcast", dw_pthread_cond_broadcast);

// --- numbers ---

// A key is 8 bytes on Darwin and 4 here: all 8 are written. By value it passes either way.
int dw_pthread_key_create(unsigned long *key, void (*destructor)(void *)) {
  pthread_key_t k;
  int r = pthread_key_create(&k, destructor);
  if (!r) *key = (unsigned)k;  // (an int with its top bit set in bionic)
  return DW_ERR(r);
}
DW_FUNCTION("_pthread_key_create", dw_pthread_key_create);

// Darwin: 0 normal, 1 error-checking, 2 recursive. glibc has the last two the other way round.
int dw_pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type) {
  static const int k_type[] = {PTHREAD_MUTEX_NORMAL, PTHREAD_MUTEX_ERRORCHECK, PTHREAD_MUTEX_RECURSIVE};
  if (type < 0 || type > 2) return 22;  // EINVAL
  return DW_ERR(pthread_mutexattr_settype(attr, k_type[type]));
}
DW_FUNCTION("_pthread_mutexattr_settype", dw_pthread_mutexattr_settype);

// Darwin: 1 joinable, 2 detached. glibc: 0 and 1.
int dw_pthread_attr_setdetachstate(pthread_attr_t *attr, int state) {
  if (state != 1 && state != 2) return 22;
  return DW_ERR(pthread_attr_setdetachstate(attr, state == 2 ? PTHREAD_CREATE_DETACHED : PTHREAD_CREATE_JOINABLE));
}
DW_FUNCTION("_pthread_attr_setdetachstate", dw_pthread_attr_setdetachstate);

// Darwin takes a stack size that is a whole number of its 4 KB pages and at least its PTHREAD_STACK_MIN, 8 KB.
// glibc's least is its own PTHREAD_STACK_MIN: 16 KB on x86-64, 128 KB on arm64. There the 64 KB the game asks for a
// thread it starts on a change of tone (from tone_change, as the Real Tone Cable is chosen in Path/Input) was refused,
// the game gave the thread up and went on to lock its mutex at a null pointer. A size Darwin takes is made at least the
// host's least (dw_pthread_create makes it 1 MB anyway).
int dw_pthread_attr_setstacksize(pthread_attr_t *attr, size_t size) {
  if (size % 4096 || size < 8192) return 22;
  size_t least = (size_t)PTHREAD_STACK_MIN;  // a call to sysconf in glibc from 2.34, with _GNU_SOURCE
  return DW_ERR(pthread_attr_setstacksize(attr, size < least ? least : size));
}
DW_FUNCTION("_pthread_attr_setstacksize", dw_pthread_attr_setstacksize);

// --- scheduling ---
// The game asks for a policy and a priority between 15 and 47 for its threads (macOS's range, see
// dw_sched_get_priority_min). Linux gives an ordinary thread one policy with one priority, 0, and refuses the
// real-time ones without a privilege: a thread created with one would fail to start. So what the game asks for
// is accepted and kept for it to read back, and every thread runs with the default policy.

// Darwin: 1 inherit, 2 explicit. Explicit would make glibc apply the attributes' policy and priority at creation.
int dw_pthread_attr_setinheritsched(pthread_attr_t *attr, int inherit) {
  (void)attr;
  return inherit == 1 || inherit == 2 ? 0 : 22;
}
DW_FUNCTION("_pthread_attr_setinheritsched", dw_pthread_attr_setinheritsched);

int dw_pthread_attr_getinheritsched(const pthread_attr_t *attr, int *inherit) {
  (void)attr;
  *inherit = 1;
  return 0;
}
DW_FUNCTION("_pthread_attr_getinheritsched", dw_pthread_attr_getinheritsched);

// Darwin: SCHED_OTHER 1, SCHED_RR 2, SCHED_FIFO 4.
int dw_pthread_attr_setschedpolicy(pthread_attr_t *attr, int policy) {
  (void)attr;
  return policy == 1 || policy == 2 || policy == 4 ? 0 : 22;
}
DW_FUNCTION("_pthread_attr_setschedpolicy", dw_pthread_attr_setschedpolicy);

// Darwin: 1 system, 2 process. Linux has the first alone.
int dw_pthread_attr_setscope(pthread_attr_t *attr, int scope) {
  (void)attr;
  return scope == 1 || scope == 2 ? 0 : 22;
}
DW_FUNCTION("_pthread_attr_setscope", dw_pthread_attr_setscope);

// Each thread's priority as the game last set it, for the game to read back: 31 is macOS's default.
static __thread int t_priority = 31;
static __thread int t_policy = 1;

int dw_pthread_setschedparam(pthread_t thread, int policy, const int *param) {
  if (policy != 1 && policy != 2 && policy != 4) return 22;
  if (pthread_equal(thread, pthread_self())) t_policy = policy, t_priority = *param;
  return 0;
}
DW_FUNCTION("_pthread_setschedparam", dw_pthread_setschedparam);

int dw_pthread_getschedparam(pthread_t thread, int *policy, int *param) {
  int own = pthread_equal(thread, pthread_self());
  *policy = own ? t_policy : 1;
  *param = own ? t_priority : 31;
  return 0;
}
DW_FUNCTION("_pthread_getschedparam", dw_pthread_getschedparam);

// macOS answers 15 and 47 for every policy, and the game places its threads' priorities between the two.
int dw_sched_get_priority_min(int policy) {
  (void)policy;
  return 15;
}
DW_FUNCTION("_sched_get_priority_min", dw_sched_get_priority_min);

int dw_sched_get_priority_max(int policy) {
  (void)policy;
  return 47;
}
DW_FUNCTION("_sched_get_priority_max", dw_sched_get_priority_max);

// --- threads ---

// The error numbers. The game's code runs on the thread as it is, on a stack of the size the game asked for (the
// translated build needs larger ones; this one does not).
//
// The stack is the size the game asked for, but no smaller than 1 MB. The game asks for small ones here and there,
// sized for its own code on macOS (64 KB to 512 KB); on this host the same thread also runs the host's libraries
// under the game's calls (the C library, the OpenGL driver), and glibc takes each thread's thread-local storage out
// of its stack, refusing a stack that cannot hold it. What it refused was the audio layer's 256 KB of that, since
// gone (dw_audio.c): the game's own sizes now start, but how deep the host's libraries go on them is not measured,
// so the minimum stays.
#define DW_MIN_STACK (1u << 20)
int (*dw_thread_special)(void *(*start)(void *));
void (*dw_thread_begins)(void *(*start)(void *));
struct begun {
  void *(*start)(void *);
  void *arg;
};
static void *begin_special(void *p) {
  struct begun b = *(struct begun *)p;
  free(p);
  if (dw_thread_begins) dw_thread_begins(b.start);
  return b.start(b.arg);
}

// The threads made here that can still be joined, by handle. A handle is the address of glibc's record of the
// thread, at the top of its stack, and once the thread is joined, or has ended detached, glibc frees that stack: the
// memory may be unmapped, or another thread's. The game joins a thread again that its object has already joined, and
// detaches it after joining it (its thread object's destructor, after the object was stopped), which macOS answers
// with ESRCH, as it looks a handle up among its threads first. glibc would read the handle: with a stack of 1 MB it
// is still in glibc's cache of stacks (40 MB) and nothing seems wrong, but the translated build's are 64 MB
// (rc_thread_min_stack), never cached, and the read is a fault. So a handle is looked up here first, as on macOS.
// (A joinable thread that ends stays here until it is joined or detached, as glibc keeps its stack until then.)
static pthread_mutex_t g_threads_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t *g_threads;
static size_t g_nthreads, g_threads_cap;

static void threads_add(pthread_t t) {  // under g_threads_lock
  if (g_nthreads == g_threads_cap) {
    size_t cap = g_threads_cap ? 2 * g_threads_cap : 64;
    pthread_t *more = realloc(g_threads, cap * sizeof *more);
    if (!more) return;  // not kept: joining it is then no such thread, and it is left to end on its own
    g_threads = more, g_threads_cap = cap;
  }
  g_threads[g_nthreads++] = t;
}

static int threads_take(pthread_t t) {  // under g_threads_lock: 1 if it was there
  for (size_t i = 0; i < g_nthreads; i++)
    if (pthread_equal(g_threads[i], t)) {
      g_threads[i] = g_threads[--g_nthreads];
      return 1;
    }
  return 0;
}

int dw_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *arg) {
  size_t size = 0;
  int detached = 0, r;
  if (attr) pthread_attr_getdetachstate(attr, &detached);
  if (dw_thread_special && dw_thread_special(start)) {  // a thread with something to do as it starts (dw.h)
    struct begun *b = malloc(sizeof *b);
    if (b) {
      b->start = start, b->arg = arg;
      start = begin_special, arg = b;
    }
  }
  // held until the thread is kept: one that detaches itself as it starts finds itself here
  pthread_mutex_lock(&g_threads_lock);
  if (attr && !pthread_attr_getstacksize(attr, &size) && size < DW_MIN_STACK) {
    pthread_attr_t larger = *attr;  // the game's own is left as it set it
    pthread_attr_setstacksize(&larger, DW_MIN_STACK);
    r = pthread_create(thread, &larger, start, arg);
  } else {
    r = pthread_create(thread, attr, start, arg);
  }
  if (!r && detached != PTHREAD_CREATE_DETACHED) threads_add(*thread);
  pthread_mutex_unlock(&g_threads_lock);
  if (r) dw_log("pthread_create failed: %d (a stack of %zu bytes asked for)", r, size);
  return DW_ERR(r);
}
DW_FUNCTION("_pthread_create", dw_pthread_create);

// A handle that is not one of the threads above (zero, a thread already joined or detached) is no such thread, as
// macOS answers, where glibc would read the handle. The first few are logged.
static int stale(const char *what, pthread_t thread) {
  static int logged;
  if (thread && __atomic_fetch_add(&logged, 1, __ATOMIC_RELAXED) < 4)
    dw_log("pthread_%s: %#lx is no thread to %s (joined or detached already): no such thread", what,
           (unsigned long)thread, what);
  return 3;  // ESRCH
}

int dw_pthread_join(pthread_t thread, void **result) {
  pthread_mutex_lock(&g_threads_lock);
  int known = threads_take(thread);
  pthread_mutex_unlock(&g_threads_lock);
  if (!known) return stale("join", thread);
  int r = pthread_join(thread, result);
  if (r) {  // not joined (the thread itself, EDEADLK): it can still be
    pthread_mutex_lock(&g_threads_lock);
    threads_add(thread);
    pthread_mutex_unlock(&g_threads_lock);
  }
  return DW_ERR(r);
}
DW_FUNCTION("_pthread_join", dw_pthread_join);

int dw_pthread_detach(pthread_t thread) {
  pthread_mutex_lock(&g_threads_lock);
  int known = threads_take(thread), r = known ? pthread_detach(thread) : 0;
  pthread_mutex_unlock(&g_threads_lock);
  return known ? DW_ERR(r) : stale("detach", thread);
}
DW_FUNCTION("_pthread_detach", dw_pthread_detach);

// On Darwin it names the calling thread and takes the name alone; Linux keeps 15 characters.
int dw_pthread_setname_np(const char *name) {
  char buf[16];
  strncpy(buf, name ? name : "", sizeof buf - 1);
  buf[sizeof buf - 1] = 0;
  return DW_ERR(pthread_setname_np(pthread_self(), buf));
}
DW_FUNCTION("_pthread_setname_np", dw_pthread_setname_np);

int dw_pthread_yield_np(void) {
  sched_yield();
  return 0;
}
DW_FUNCTION("_pthread_yield_np", dw_pthread_yield_np);

// pthread_mach_thread_np: the thread's Mach port, which the game uses as a number for the thread. The kernel's
// thread id is that here; for another thread than the caller glibc gives it from 2.42 on, and before that a
// number made of the thread's handle stands in.
unsigned dw_pthread_mach_thread_np(pthread_t thread) {
  if (!thread) return 0;  // the game asks for a thread it has not made (yet): no port, as macOS answers
  if (pthread_equal(thread, pthread_self())) return (unsigned)syscall(SYS_gettid);
  static int (*gettid_np)(pthread_t);
  static int looked;
  if (!looked) gettid_np = (int (*)(pthread_t))dlsym(RTLD_DEFAULT, "pthread_gettid_np"), looked = 1;
  if (gettid_np) return (unsigned)gettid_np(thread);
  uint64_t h = (uint64_t)thread * 0x9e3779b97f4a7c15ull;
  return (unsigned)(h >> 33) | 0x40000000u;
}
DW_FUNCTION("_pthread_mach_thread_np", dw_pthread_mach_thread_np);
