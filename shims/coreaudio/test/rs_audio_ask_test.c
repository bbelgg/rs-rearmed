// The Mac game's sound rendered when the output asks for it (RS_AUDIO_ONE_CALLBACK; the override module audio's
// audio_ask.c and audio_out.c, on rs_audio_bell.h): the sink's callback, with the module's before it, finds a render
// made for each of its calls, goes on without one that takes too long, and the engine's thread ends when the game stops
// it. Without the switch the thread and the callback are the game's own. Stand-ins for the game: its render, its few
// globals and its sink's callback. No device is opened.
#include <AudioToolbox/AudioToolbox.h>
#include <mach/mach_init.h>
#include <mach/semaphore.h>
#include <mach/task.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "audio.h"
#include "rs_audio_bell.h"

#define CHECK(x)                                              \
  do {                                                        \
    if (!(x)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
      exit(1);                                                \
    }                                                         \
  } while (0)
#define MS 1000000

static void sleep_ms(int ms) {
  struct timespec t = {ms / 1000, (long)(ms % 1000) * MS};
  nanosleep(&t, NULL);
}

// --- the game ---
#define GLOBALS 0x101907000ull  // the page and a half its globals of the engine are in
static uint64_t g_globals[0x2000 / 8];
uint64_t rc_slide;
static uint32_t g_block = 256;
uint32_t rs_audio_block_frames(void) { return g_block; }
uint32_t rs_audio_ring_refills(void) { return 1; }

static _Atomic int g_renders, g_slow;  // the renders begun, and how long one takes, in ms
uint64_t rc_call_guest(uint64_t fn, const uint64_t *ints, int nint, const uint64_t *dbls, int ndbl, uint64_t *ret_dbl) {
  (void)ints, (void)dbls, (void)ndbl, (void)ret_dbl;
  CHECK(fn == RC_A(RC_ADDR(ak_render_loop)) && nint == 1);
  if (atomic_load(&g_slow)) sleep_ms(atomic_load(&g_slow));
  atomic_fetch_add(&g_renders, 1);
  return 0;
}

static int g_calls, g_seen;  // of the sink's callback, and the renders made when it is called
static OSStatus sink(void *user, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *time, UInt32 bus,
                     UInt32 frames, AudioBufferList *data) {
  (void)time, (void)frames;
  CHECK(user == &g_calls && flags && bus == 3 && data);
  g_calls++, g_seen = atomic_load(&g_renders);
  return 7;
}
static double call(const AURenderCallbackStruct *cb, UInt32 frames) {  // as the graph does; how long it took, in ms
  AudioUnitRenderActionFlags flags = 0;
  AudioBufferList list = {0};
  const AudioTimeStamp time = {0};
  int64_t t = rs_audio_now_ns();
  int before = g_calls;
  CHECK(cb->inputProc(cb->inputProcRefCon, &flags, &time, 3, frames, &list) == 7 && g_calls == before + 1);
  return (double)(rs_audio_now_ns() - t) / MS;
}

static struct { uint32_t semaphore; uint8_t stop, rest[3]; } g_engine;  // the game's own, as its thread is given it
void RC_FN(ak_lengine_thread)(rc_ctx *c);  // audio_out.c's
static void *engine(void *arg) {
  uint64_t stack[8] = {0};
  rc_ctx *c = calloc(1, sizeof *c);
  (void)arg;
  c->r[4] = (uint64_t)(uintptr_t)stack;
  c->r[7] = (uint64_t)(uintptr_t)&g_engine;
  RC_FN(ak_lengine_thread)(c);
  free(c);
  return NULL;
}
static void rendered(int n) {  // N renders in all, waited for
  for (int i = 0; i < 2000 && atomic_load(&g_renders) < n; i++) sleep_ms(1);
  CHECK(atomic_load(&g_renders) == n);
}

// --- the bell ---
static rs_audio_bell g_bell, g_back;
static void *ringer(void *arg) {
  (void)arg;
  for (uint32_t k = 1; k <= 20000; k++) {
    while (rs_audio_bell_count(&g_back) != k) rs_audio_bell_wait(&g_back, k - 1, 1000 * (int64_t)MS);
    rs_audio_bell_ring(&g_bell);
  }
  return NULL;
}
static void bell(void) {
  pthread_t t;
  int64_t begun = rs_audio_now_ns();
  rs_audio_bell_wait(&g_bell, 0, 20 * MS);  // no one rings: the time runs out
  CHECK(rs_audio_now_ns() - begun >= 15 * MS && !rs_audio_bell_count(&g_bell));
  rs_audio_bell_wait(&g_bell, 1, 1000 * (int64_t)MS);  // it isn't what it was: no wait
  CHECK(!pthread_create(&t, NULL, ringer, NULL));
  begun = rs_audio_now_ns();
  for (uint32_t k = 1; k <= 20000; k++) {
    rs_audio_bell_ring(&g_back);
    while (rs_audio_bell_count(&g_bell) != k) rs_audio_bell_wait(&g_bell, k - 1, 1000 * (int64_t)MS);
  }
  double each = (double)(rs_audio_now_ns() - begun) / 20000 / 1000;
  pthread_join(t, NULL);
  printf("bell: there and back in %.1f us\n", each);
  CHECK(each < 1000);  // (a ring that is lost costs a second)
}

int main(void) {
  bell();
  rc_slide = (uint64_t)(uintptr_t)g_globals - GLOBALS;
  setenv("RS_AUDIO_RT", "0", 1);
  pthread_t t;

  // the game's own way: the callback left as it is, and a render for each signal of the game's semaphore
  AURenderCallbackStruct own = {sink, &g_calls}, cb = own;
  rs_audio_output_callback(&cb);
  CHECK(cb.inputProc == sink && cb.inputProcRefCon == &g_calls && rs_audio_output_cap() == 128);
  semaphore_t s = 0;
  CHECK(semaphore_create(mach_task_self(), &s, SYNC_POLICY_FIFO, 0) == KERN_SUCCESS);
  g_engine.semaphore = s;
  CHECK(!pthread_create(&t, NULL, engine, NULL));
  rendered(1);
  semaphore_signal(s);
  rendered(2);
  CHECK(call(&cb, 4800) < 50 && g_seen == 2);
  g_engine.stop = 1;
  semaphore_signal(s);
  pthread_join(t, NULL);
  rendered(2);

  // a smaller block has the renders asked for, and the ring read whole; the switch says otherwise
  g_block = 64;
  CHECK(rs_audio_output_cap() == 64);
  setenv("RS_AUDIO_ONE_CALLBACK", "0", 1);
  CHECK(rs_audio_output_cap() == 32);
  rs_audio_output_callback(&cb);
  CHECK(cb.inputProc == sink);
  g_block = 256;
  setenv("RS_AUDIO_ONE_CALLBACK", "1", 1);
  CHECK(rs_audio_output_cap() == 128);

  // asked for: before the engine's thread runs a call is the sink's alone; then each has its render before it
  rs_audio_output_callback(&cb);
  CHECK(cb.inputProc != sink && cb.inputProcRefCon != &g_calls);
  CHECK(call(&cb, 48000) < 100 && g_seen == 2);
  // (a slow moment of the computer isn't an output that is gone)
  const int64_t a_while = atomic_load(&rs_audio_still_asking), for_ever = 3600 * 1000 * (int64_t)MS;
  atomic_store(&rs_audio_still_asking, for_ever);
  atomic_store(&g_renders, 0), g_engine.stop = 0;
  CHECK(!pthread_create(&t, NULL, engine, NULL));
  sleep_ms(30);
  CHECK(!atomic_load(&g_renders));  // (nothing before it is asked for)
  double most = 0;
  for (int k = 1; k <= 200; k++) {
    double took = call(&cb, 48000);
    CHECK(g_seen == k);
    if (took > most) most = took;
  }
  // one that takes longer: waited for three quarters of the call's 50 ms, the next call not at all, then all as before
  atomic_store(&g_slow, 400);
  double took = call(&cb, 2400), next = call(&cb, 48000);
  CHECK(took >= 36 && took < 300 && next < 200 && g_seen == 200);
  atomic_store(&g_slow, 0);
  rendered(201);
  sleep_ms(200);  // (until the thread has said so)
  call(&cb, 48000);
  CHECK(g_seen == 202);
  // no output asks any more (the game's silent one plays): a render for each signal of the game's semaphore, until one
  // does again
  atomic_store(&rs_audio_still_asking, a_while);
  rendered(203);
  semaphore_signal(s);
  rendered(204);
  atomic_store(&rs_audio_still_asking, for_ever);
  call(&cb, 48000);
  CHECK(g_seen == 205);
  // the game stops the thread: seen without its semaphore
  g_engine.stop = 1;
  pthread_join(t, NULL);
  CHECK(call(&cb, 48000) < 100 && g_seen == 205);
  printf("ask: 200 calls with their render, the slowest %.2f ms; one of 400 ms left after %.0f ms: ok\n", most, took);
  return 0;
}
