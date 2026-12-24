// The kernel32 waits of the Win32 seam (win32_ksync.c) from host threads (w32_wait_multiple,
// w32_event_signal): a change of an object wakes the threads waiting for it and no others, an
// auto-reset event hands each SetEvent to one wait, wait-any reports the object that ended it,
// wait-all waits for all, a timeout times out, a wait keeps the objects it waits for when their
// handles are closed, PulseEvent ends the waits there are and no later one. `test_ksync herd` runs with LP_WAKE_ALL=1 and expects the other threads to be
// woken (the old behaviour, kept as a switch). On Linux, a wait that still blocks after 2 ms lets the D3D9 layer's
// OpenGL context go (w32_ctx_park), and a shorter one doesn't; and the PC's clock set back during a wait, or while a
// critical section is contended, makes neither last longer.
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "win32_handles.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define TIMEOUT 0x102u

static uint32_t event(int manual) {
  w32_obj *o;
  uint32_t h = w32_handle_new(H_EVENT, &o);
  CHECK(h && o);
  o->u.ev.manual = manual;
  return h;
}
static unsigned long wakeups(void) {
  pthread_mutex_lock(&w32_hlock);
  unsigned long n = w32_wait_wakeups;
  pthread_mutex_unlock(&w32_hlock);
  return n;
}
static double now_ms(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1e6; }

// a thread in one long wait on its own event, as most of the game's threads are in a song
static uint32_t idle_ev;
static atomic_int idle_returns;
static void *idle_waiter(void *arg) {
  (void)arg;
  uint32_t r = w32_wait_multiple(1, &idle_ev, 0, 0xffffffffu);
  CHECK(r == 0);
  atomic_fetch_add(&idle_returns, 1);
  return 0;
}

// hand-off: N SetEvents of an auto-reset event, each taken by one wait, acknowledged on another
#define HANDOFFS 2000
static uint32_t ping, pong;
static void *ponger(void *arg) {
  (void)arg;
  for (int k = 0; k < HANDOFFS; k++) {
    CHECK(w32_wait_multiple(1, &ping, 0, 5000) == 0);
    CHECK(w32_event_signal(pong));
  }
  return 0;
}

// A wait takes its references on its objects and goes on the list of waits in one hold of the lock: an object's
// references tell when a thread's wait has begun, however late the thread started (a busy or virtual Mac's may start
// much later than a fixed sleep allows). Until o has WANT, at most 5 s; one fewer while it waits, as each test starts
// one wait at a time, and fewer means an earlier wait has ended.
static int refs_of(w32_obj *o) {
  pthread_mutex_lock(&w32_hlock);
  int refs = o->refs;
  pthread_mutex_unlock(&w32_hlock);
  return refs;
}
static void wait_refs(w32_obj *o, int want) {
  for (int waited = 0;; waited++) {
    int now = refs_of(o);
    if (now == want) return;
    CHECK(now == want - 1 && waited < 5000);
    usleep(1000);
  }
}

struct multi { uint32_t hs[2]; int all; uint32_t ms; uint32_t r; double took; };
static void *multi_waiter(void *arg) {
  struct multi *m = arg;
  double t0 = now_ms();
  m->r = w32_wait_multiple(2, m->hs, m->all, m->ms);
  m->took = now_ms() - t0;
  return 0;
}

struct one { uint32_t h, ms, r; };
static void *one_waiter(void *arg) {
  struct one *w = arg;
  w->r = w32_wait_multiple(1, &w->h, 0, w->ms);
  return 0;
}
// a thread with guest memory that ends at once: what it finds must be clear, and it leaves marks
static atomic_int ender_dirty, ender_tebs;
static uint32_t ender_teb;
static void *ender(void *arg) {
  rc_ctx *c = rc32_thread_ctx();
  uint32_t sp = (uint32_t)c->r[4], teb = (uint32_t)c->fs;
  if (w32_rd32(sp - 0x1000) || w32_rd32(teb + 0x800) || w32_rd32(teb + RC32_TEB_SELF) != teb) atomic_fetch_add(&ender_dirty, 1);
  if (teb != ender_teb) atomic_fetch_add(&ender_tebs, 1);
  ender_teb = teb;
  w32_wr32(sp - 0x1000, 0xdeadbeef);
  w32_wr32(teb + 0x800, 0xdeadbeef);
  rc32_thread_end();
  return 0;
}

// n waits on h, each begun before the next, ended by one pulse or by their timeout of ms; the first, which the pulse
// ends either way, waits 10 s, so that it is still waiting however long the others take to begin
static void pulse_waits(uint32_t h, struct one *w, int n, uint32_t ms) {
  pthread_t t[8];
  w32_obj *o = w32_handle_get(h, H_EVENT);
  int refs = refs_of(o);  // the handles'
  for (int k = 0; k < n; k++) {
    w[k] = (struct one){h, k ? ms : 10000, 0};
    pthread_create(&t[k], 0, one_waiter, &w[k]);
    wait_refs(o, refs + k + 1);
  }
  CHECK(w32_event_pulse(h));
  for (int k = 0; k < n; k++) pthread_join(t[k], 0);
}

#ifdef __linux__
// the D3D9 layer's (linux/lp/d3d9_ctx_egl.c), counted here: the waits that would let the OpenGL context go
static atomic_int parks;
void w32_ctx_park(int how) {
  if (how == W32_PARK_BLOCK) atomic_fetch_add(&parks, 1);
}
// The wall clock is 3 s ahead at its next reading and right again after it (the Makefile's --wrap=clock_gettime): a
// time worked out from that reading comes as late as if the clock had been set back by 3 s just then.
static atomic_int set_back;
int __real_clock_gettime(clockid_t clock, struct timespec *t);
int __wrap_clock_gettime(clockid_t clock, struct timespec *t) {
  int r = __real_clock_gettime(clock, t);
  if (clock == CLOCK_REALTIME && atomic_exchange(&set_back, 0)) t->tv_sec += 3;
  return r;
}

static uint32_t section;
static atomic_int in_section;
static void *holds(void *arg) {  // the section, until the thread that waits for it lets the context go: 2 s at most
  rc_ctx *c = rc32_thread_ctx();
  w32_cs_enter(c, section);
  atomic_store(&in_section, 1);
  for (int k = 0; k < 2000 && !atomic_load(&parks); k++) usleep(1000);
  w32_cs_leave(section);
  rc32_thread_end();
  return arg;
}
#endif

static uint64_t at_40(void *arg, uint64_t now, uint64_t end) {
  CHECK(end - now == 1000000);
  ++*(int *)arg;
  return now + 40000000;
}

// Critical sections first used without InitializeCriticalSection: several threads count under one, each holding it twice
static uint32_t section, counter;
static void *counts(void *arg) {
  (void)arg;
  rc_ctx *c = rc32_thread_ctx();
  for (int k = 0; k < 20000; k++) {
    w32_cs_enter(c, section), w32_cs_enter(c, section);
    w32_wr32(counter, w32_rd32(counter) + 1);
    w32_cs_leave(section), w32_cs_leave(section);
  }
  rc32_thread_end();
  return 0;
}
static int lines_logged(uint32_t debug, uint32_t lock_count) {  // by the threads' use of the section with these first two words
  int fd[2], err = dup(2), n = 0;
  char text[4096];
  CHECK(!pipe(fd) && err >= 0);
  memset(RC32_H(section), 0, 24);
  w32_wr32(section, debug), w32_wr32(section + 4, lock_count), w32_wr32(counter, 0);
  dup2(fd[1], 2), close(fd[1]);
  pthread_t t[4];
  for (int k = 0; k < 4; k++) pthread_create(&t[k], 0, counts, 0);
  for (int k = 0; k < 4; k++) pthread_join(t[k], 0);
  dup2(err, 2), close(err);  // (the pipe's last writer)
  ssize_t got = read(fd[0], text, sizeof text);
  for (ssize_t k = 0; k < got; k++) n += text[k] == '\n';
  close(fd[0]);
  CHECK(w32_rd32(counter) == 80000);
  return n;
}

int main(int argc, char **argv) {
  int herd = argc > 1 && !strcmp(argv[1], "herd");
  if (herd) setenv("LP_WAKE_ALL", "1", 1);

  // 1. idle waiters are not woken by other objects' changes
  idle_ev = event(0);
  pthread_t idle[4];
  for (int k = 0; k < 4; k++) pthread_create(&idle[k], 0, idle_waiter, 0);
  usleep(100000);
  uint32_t busy = event(0);
  unsigned long w0 = wakeups();
  for (int k = 0; k < 1000; k++) CHECK(w32_event_signal(busy));
  usleep(50000);
  unsigned long spurious = wakeups() - w0;
  printf("1000 SetEvents of an event nobody waits for: %lu wake-ups of 4 waiting threads\n", spurious);
  if (herd) CHECK(spurious >= 4);  // each waiting thread at least once (signals coalesce)
  else CHECK(spurious == 0);
  CHECK(atomic_load(&idle_returns) == 0);

  // 2. an auto-reset event hands each SetEvent to one wait, with the idle threads still waiting
  ping = event(0);
  pong = event(0);
  pthread_t p;
  pthread_create(&p, 0, ponger, 0);
  double t0 = now_ms();
  w0 = wakeups();
  for (int k = 0; k < HANDOFFS; k++) {
    CHECK(w32_event_signal(ping));
    CHECK(w32_wait_multiple(1, &pong, 0, 5000) == 0);
  }
  pthread_join(p, 0);
  unsigned long hw = wakeups() - w0;
  printf("%d hand-offs in %.1f ms, %lu wake-ups\n", HANDOFFS, now_ms() - t0, hw);
  if (!herd) CHECK(hw <= 3 * HANDOFFS);  // the two hand-off threads only (about 2 per hand-off)
  CHECK(atomic_load(&idle_returns) == 0);

  // 3. wait-any: the index of the object that ended it
  struct multi m = {{event(0), event(1)}, 0, 5000, 0, 0};
  pthread_t t;
  pthread_create(&t, 0, multi_waiter, &m);
  usleep(50000);
  CHECK(w32_event_signal(m.hs[1]));
  pthread_join(t, 0);
  printf("wait-any: %u after %.1f ms\n", m.r, m.took);
  CHECK(m.r == 1 && m.took < 1000);

  // 4. wait-all: not before both are set
  struct multi a = {{event(1), event(1)}, 1, 5000, 0, 0};
  pthread_create(&t, 0, multi_waiter, &a);
  wait_refs(w32_handle_get(a.hs[0], H_EVENT), 2);
  usleep(50000);
  CHECK(w32_event_signal(a.hs[0]));
  usleep(100000);
  CHECK(a.took == 0);  // still waiting
  CHECK(w32_event_signal(a.hs[1]));
  pthread_join(t, 0);
  printf("wait-all: %u after %.1f ms\n", a.r, a.took);
  CHECK(a.r == 0 && a.took >= 140 && a.took < 1000);

  // 5. a timeout
  uint32_t never = event(0);
  t0 = now_ms();
  CHECK(w32_wait_multiple(1, &never, 0, 60) == TIMEOUT);
  double took = now_ms() - t0;
  printf("timeout of 60 ms after %.1f ms\n", took);
  CHECK(took >= 59 && took < 1000);

  // a short wait whose end another gives (w32_wait_until), later than its own; a long one keeps its own, and an event
  // ends either
  int asked = 0;
  w32_wait_until(at_40, &asked);
  t0 = now_ms();
  CHECK(w32_wait_multiple(1, &never, 0, 1) == TIMEOUT);
  took = now_ms() - t0;
  printf("a wait of 1 ms with an end of 40 ms given it: %.1f ms\n", took);
  CHECK(took >= 39 && took < 1000 && asked == 1);
  CHECK(w32_wait_multiple(1, &never, 0, 60) == TIMEOUT && w32_wait_multiple(1, &never, 0, 0) == TIMEOUT && asked == 1);
  uint32_t once = event(0);
  CHECK(w32_event_signal(once) && w32_wait_multiple(1, &once, 0, 1) == 0 && asked == 2);
  w32_wait_until(NULL, NULL);
  CHECK(w32_wait_multiple(1, &never, 0, 1) == TIMEOUT && asked == 2);

  // 6. a wait keeps its objects: closing their last handles frees nothing until it ends, and
  // new objects are not mistaken for them
  struct multi cl = {{event(0), event(0)}, 0, 200, 0, 0};
  w32_obj *held = w32_handle_get(cl.hs[0], H_EVENT);
  pthread_create(&t, 0, multi_waiter, &cl);
  wait_refs(held, 2);
  CHECK(w32_handle_close(cl.hs[0]) && w32_handle_close(cl.hs[1]));
  CHECK(!w32_handle_close(cl.hs[0]));
  pthread_mutex_lock(&w32_hlock);
  CHECK(held->refs == 1 && held->type == H_EVENT);  // the wait's own
  pthread_mutex_unlock(&w32_hlock);
  for (int k = 0; k < 8; k++) CHECK(w32_event_signal(event(1)));
  pthread_join(t, 0);
  printf("wait on closed handles: 0x%x after %.1f ms\n", cl.r, cl.took);
  CHECK(cl.r == TIMEOUT && cl.took >= 190);

  // 7. a wait goes on through another handle of its object when the one it named is closed
  struct multi dp = {{event(0), event(0)}, 0, 5000, 0, 0};
  uint32_t second = w32_handle_dup(dp.hs[0]);
  CHECK(second);
  pthread_create(&t, 0, multi_waiter, &dp);
  wait_refs(w32_handle_get(dp.hs[0], H_EVENT), 3);  // two handles and the wait
  CHECK(w32_handle_close(dp.hs[0]));
  CHECK(w32_event_signal(second));
  pthread_join(t, 0);
  printf("wait through a duplicate: %u after %.1f ms\n", dp.r, dp.took);
  CHECK(dp.r == 0 && dp.took < 1000);

  // 8. PulseEvent, manual-reset: every wait there is ends, and the event is left reset
  struct one w[3];
  uint32_t pm = event(1);
  pulse_waits(pm, w, 3, 5000);
  for (int k = 0; k < 3; k++) CHECK(w[k].r == 0);
  CHECK(w32_wait_multiple(1, &pm, 0, 0) == TIMEOUT);

  // 9. PulseEvent, auto-reset: the oldest wait ends, the others time out
  uint32_t pa = event(0);
  pulse_waits(pa, w, 3, 1000);  // the second and third wait while the third begins
  printf("pulse of an auto-reset event: %x %x %x\n", w[0].r, w[1].r, w[2].r);
  CHECK(w[0].r == 0 && w[1].r == TIMEOUT && w[2].r == TIMEOUT);
  CHECK(w32_wait_multiple(1, &pa, 0, 0) == TIMEOUT);

  // 10. a pulse with nobody waiting leaves nothing behind, and an event set stays reset after it
  CHECK(w32_event_pulse(pa));
  CHECK(w32_wait_multiple(1, &pa, 0, 0) == TIMEOUT);
  CHECK(w32_event_signal(pm));
  CHECK(w32_event_pulse(pm));
  CHECK(w32_wait_multiple(1, &pm, 0, 0) == TIMEOUT);
  CHECK(!w32_event_pulse(0x1000u + 4 * 16000));

  // 11. a wait-all ends on a pulse only when the other objects are set at that moment, and then
  // takes them
  struct multi pw = {{event(0), event(0)}, 1, 1000, 0, 0};
  w32_obj *pulsed = w32_handle_get(pw.hs[0], H_EVENT);
  pthread_create(&t, 0, multi_waiter, &pw);
  wait_refs(pulsed, 2);
  CHECK(w32_event_pulse(pw.hs[0]));
  pthread_join(t, 0);
  CHECK(pw.r == TIMEOUT);
  pw.ms = 5000;
  pthread_create(&t, 0, multi_waiter, &pw);
  wait_refs(pulsed, 2);
  CHECK(w32_event_signal(pw.hs[1]));  // not enough alone
  usleep(50000);
  CHECK(w32_event_pulse(pw.hs[0]));
  pthread_join(t, 0);
  printf("wait-all ended by a pulse: %u after %.1f ms\n", pw.r, pw.took);
  CHECK(pw.r == 0 && pw.took < 1000);
  CHECK(w32_wait_multiple(1, &pw.hs[1], 0, 0) == TIMEOUT);  // taken: auto-reset

  // 12. the idle threads end when their event is set
  for (int k = 0; k < 4; k++) {
    CHECK(w32_event_signal(idle_ev));
    usleep(20000);
  }
  for (int k = 0; k < 4; k++) pthread_join(idle[k], 0);
  CHECK(atomic_load(&idle_returns) == 4);
  // 13. a thread that ends leaves its stack, TEB and TLS to the next: the arena stops growing, and
  // the next thread finds them clear
  atomic_store(&ender_dirty, 0);
  uint32_t used = 0;
  for (int k = 0; k < 40; k++) {
    pthread_create(&t, 0, ender, 0);
    pthread_join(t, 0);
    if (k == 0) used = rc32_arena_used();
  }
  CHECK(rc32_arena_used() == used);
  CHECK(atomic_load(&ender_dirty) == 0);
  CHECK(atomic_load(&ender_tebs) == 1);
#ifdef __linux__
  // 14. a wait that blocks lets the OpenGL context go once, after its first 2 ms; a poll and a short wait don't
  uint32_t parked = event(0);
  atomic_store(&parks, 0);
  CHECK(w32_wait_multiple(1, &parked, 0, 0) == TIMEOUT);
  CHECK(w32_wait_multiple(1, &parked, 0, 1) == TIMEOUT);
  CHECK(atomic_load(&parks) == 0);
  CHECK(w32_wait_multiple(1, &parked, 0, 30) == TIMEOUT);
  CHECK(atomic_load(&parks) == 1);
  // 15. the wall clock set back while a wait sleeps, and in the first 2 ms of a contended critical section
  section = w32_galloc(24);
  atomic_store(&set_back, 1);
  t0 = now_ms();
  CHECK(w32_wait_multiple(1, &never, 0, 100) == TIMEOUT);
  took = now_ms() - t0;
  printf("a wait of 100 ms with the clock set back 3 s in it: %.1f ms\n", took);
  CHECK(took >= 99 && took < 1000);
  atomic_store(&parks, 0);
  pthread_create(&t, 0, holds, 0);
  while (!atomic_load(&in_section)) usleep(1000);
  atomic_store(&set_back, 1);
  w32_cs_enter(rc32_thread_ctx(), section);
  CHECK(atomic_load(&parks) == 1);  // while it was held
  w32_cs_leave(section);
  pthread_join(t, 0);
  atomic_store(&set_back, 0);
#endif
  // 15. a critical section of zeros is a fault of the program's, logged once; one initialised in its data (Wine's own
  // are: a pointer to debug information, a LockCount of -1) is as good as any, and is not
  section = w32_galloc(24), counter = w32_galloc(4);
  CHECK(lines_logged(0, 0) == 1);
  CHECK(lines_logged(0x78bc1234, 0xffffffffu) == 0);
  CHECK(lines_logged(0, 0xffffffffu) == 0);
  printf("ok%s\n", herd ? " (LP_WAKE_ALL=1)" : "");
  return 0;
}
