// The Mac game's sound rendered as the output asks for it (overrides/src/audio_ask.c, RS_AUDIO_ONE_CALLBACK), without
// a game: a render for each ask. With no output that asks, as with the game's silent output, a render for each signal
// of the game's own semaphore, so that the engine's queue is never left to fill up; and as asked again after.
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../overrides/src/audio_ask.c"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

uint64_t rc_slide;
int rs_audio_env_on(const char *name, int dflt) { (void)name; return dflt; }
int rs_audio_log_on(void) { return 0; }
void rs_audio_log(const char *fmt, ...) { (void)fmt; }
uint32_t rs_audio_block_frames(void) { return 64; }
uint32_t rs_audio_ring_refills(void) { return 4; }

static uint64_t globals[0x2000 / 8];  // the page and a half that the engine's address is in
static _Atomic int renders;
uint64_t rc_call_guest(uint64_t fn, const uint64_t *ints, int nint, const uint64_t *dbls, int ndbl, uint64_t *ret_dbl) {
  (void)ints, (void)dbls, (void)ndbl, (void)ret_dbl;
  CHECK(fn == RC_A(RC_ADDR(ak_render_loop)) && nint == 1);
  atomic_fetch_add(&renders, 1);
  return 0;
}

// the game's semaphore
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int count;
static void signal_it(int n) {
  pthread_mutex_lock(&mu);
  count += n;
  pthread_mutex_unlock(&mu);
}
static void nap(int ms) {
  struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
  nanosleep(&t, NULL);
}
static int signalled(uint32_t port, int64_t ns) {
  CHECK(port == 77);
  for (int64_t end = rs_audio_now_ns() + ns;; nap(1)) {
    pthread_mutex_lock(&mu);
    int there = count > 0;
    count -= there;
    pthread_mutex_unlock(&mu);
    if (there || rs_audio_now_ns() >= end) return there;
  }
}

static uint8_t stop;
static void *engine(void *arg) {
  rs_audio_render_asked(&stop, 77, signalled, NULL, NULL);
  return arg;
}
static void rendered(int n) {  // N renders in all, waited for, and no more
  for (int i = 0; i < 5000 && atomic_load(&renders) < n; i++) nap(1);
  nap(30);
  CHECK(atomic_load(&renders) == n);
}

// (the thread then takes no slow moment of the computer for an output that is gone)
#define FOR_EVER (3600 * 1000000000LL)

int main(void) {
  pthread_t t;
  const int64_t a_while = atomic_load(&rs_audio_still_asking);
  rc_slide = (uint64_t)(uintptr_t)globals - (RC_ADDR(ak_render_engine) & ~0xfffull);
  signal_it(1000);  // (those of an output that played before)
  CHECK(!pthread_create(&t, NULL, engine, NULL));

  // no output asks: one render, though the semaphore was signalled before, then one for each signal
  rendered(1);
  for (int n = 2; n < 10; n++) signal_it(1), rendered(n);

  // an output asks: each ask has its render, and the signal that its callback gives makes none
  atomic_store(&rs_audio_still_asking, FOR_EVER);
  atomic_store(&renders, 0);
  for (int n = 1; n <= 50; n++) {
    rs_audio_ask_render(48000);
    CHECK(atomic_load(&renders) == n);
    signal_it(1);
    if (n % 10 == 0) nap(5);
  }
  // it has gone: one again, and one for each signal; and back
  atomic_store(&rs_audio_still_asking, a_while);
  rendered(51);
  signal_it(1), rendered(52);
  atomic_store(&rs_audio_still_asking, FOR_EVER);
  rs_audio_ask_render(48000);
  CHECK(atomic_load(&renders) == 53);

  __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
  pthread_join(t, NULL);
  rs_audio_ask_render(48000);  // (no engine: not waited for)
  CHECK(atomic_load(&renders) == 53);
  puts("audio_ask: ok");
  return 0;
}
