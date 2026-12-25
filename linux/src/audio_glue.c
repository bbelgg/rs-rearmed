// The game's side of the audio, for the Mac app's `audio` override module on Linux (overrides/src/audio.h):
// audio_in.c (the game's queue of input buffers, without the stale ones: RS_AUDIO_INPUT_TRIM) and audio_ring.c
// (at LatencyBuffer 1 the engine keeps two refills and only the output's ring has one) are compiled as they are.
// What they ask of the module's Mac half is here: the output's buffer as it started, which the layer tells
// (linux/darwin/dw_audio.c), and the cap the Mac's audio_out.c has on that buffer, half the ring, so that a call
// never asks the ring for more than it can hold. The module's third function, the sound engine's thread, is
// Linux's own here (below).
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "audio.h"

extern uint32_t (*dw_audio_output_cap)(void);
extern void (*dw_audio_output_started)(uint32_t frames);
extern int (*dw_thread_special)(void *(*start)(void *));
extern void (*dw_thread_begins)(void *(*start)(void *));
extern void (*dw_audio_before_render)(uint32_t frames);
extern void (*dw_audio_input_handed)(int64_t arrived_ns);
extern _Atomic int rs_audio_input_handed;       // the input queue's (audio_in.c)
extern _Atomic int64_t rs_audio_input_arrived_ns;
int dw_semaphore_wait(unsigned port);
int dw_audio_thread_realtime(void);
int dw_audio_render_when_asked(void);

_Atomic uint32_t rs_audio_out_frames;

// The inputs' peaks and clips, which the Mac's audio_chan.c logs from here: the layer has no such count yet.
void rs_audio_chan_report(void) {}

static uint32_t cap(void) {
  uint32_t ring = rs_audio_ring_refills() * AK_REFILL_FRAMES;
  // (with small blocks each is rendered as the output's callback asks for it: the ring may be read whole)
  return AK_REFILL_FRAMES < 256 && rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", 1) ? ring : ring / 2;
}

static void started(uint32_t frames) {
  atomic_store(&rs_audio_out_frames, frames);
  rs_audio_log("output: %u frames a call, the ring %u (LatencyBuffer %u)", frames, rs_audio_ring_refills() * AK_REFILL_FRAMES,
               rs_audio_ring_refills());
}

// The sound engine's thread (ak_lengine_thread), as the game has it: render what the sink's ring has room for, then
// wait for the output to take some (the sink's callback signals the semaphore). It asks the audio backend for
// real-time scheduling as it starts, as that backend's own threads have it (RS_AUDIO_RT=0: as the original, an
// ordinary thread); late, and the sound crackles.
//
// RS_AUDIO_ONE_CALLBACK=1 (off by default; on with Steady latency for USB audio, and with PulseAudio, whose server can
// ask for more of the game's buffers at once than its ring holds: dw_audio_render_when_asked): the output's callback
// asks this thread for the render just before the game's sink callback reads the ring (dw_audio_before_render), and
// waits for it, three quarters of its period at most. A block is then rendered when the output needs it, with the input
// that has come by then, where the thread renders it as soon as there is room, a period or more ahead of its playing. A
// render that takes longer (31 ms at a song's start on a Steam Deck, where they take a quarter of a millisecond) goes
// on here while the output plays on without its block, a dropout as the game's own thread has, where a render in the
// callback itself held up the sound server's whole cycle, the input with it. The log (RS_AUDIO_LOG=1) has each five
// seconds' renders, their time, the worst, and those the output went on without.
// (Where the game is translated, on arm64, the thread's start is a trampoline to the translated function: the runtime
// says which; on x86-64 it is the function, direct.c's rc_tramp_unwrap.)
static int engine_thread(void *(*start)(void *)) {
  return rc_tramp_unwrap((uint64_t)(uintptr_t)start) == RC_GA(ak_lengine_thread);
}
static void engine_thread_begins(void *(*start)(void *)) {
  (void)start;
  pthread_setname_np(pthread_self(), "rs-wwise");  // its name in the log's lines of real-time threads (audio_common.c)
  if (!rs_audio_env_on("RS_AUDIO_RT", 1)) return;
  int r = dw_audio_thread_realtime();
  rs_audio_log("Wwise thread: %s", r == 0 ? "real-time" : "not made real-time (the audio backend could not)");
}

static int g_one_callback;          // RS_AUDIO_ONE_CALLBACK, as the thread started
static _Atomic int g_engine_live;   // the engine thread runs: a render may be asked of it
static _Atomic uint32_t g_asked;    // renders the output's callback has asked for, and those made: equal when idle
static _Atomic uint32_t g_made;
static _Atomic uint32_t g_ask_frames;  // the asking callback's frames, for the log's measure of a render
static _Atomic unsigned g_missed;   // renders not done within the wait, and callbacks that found one still going
static _Atomic unsigned g_busy;

static void futex_wait(_Atomic uint32_t *word, uint32_t was, int64_t ns) {
  struct timespec t = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
  syscall(SYS_futex, (uint32_t *)word, FUTEX_WAIT_PRIVATE, was, &t, NULL, 0);
}
static void futex_wake(_Atomic uint32_t *word) { syscall(SYS_futex, (uint32_t *)word, FUTEX_WAKE_PRIVATE, INT_MAX, NULL, NULL, 0); }

static int64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

// RS_AUDIO_TEST_STALL=MS[,SECONDS[,COUNT]]: a render held MS milliseconds before it begins, once each SECONDS
// (default 5), COUNT times (default: for the whole run), as a slow render at a song's start is, for a test of what
// the output and the input queue do meanwhile and after
static void test_stall(void) {
  static int ms = -1, every = 5, count = -1;
  static int64_t last;
  if (ms < 0) {
    const char *v = getenv("RS_AUDIO_TEST_STALL"), *c = v ? strchr(v, ',') : NULL;
    ms = v ? atoi(v) : 0;
    if (c) every = atoi(c + 1), c = strchr(c + 1, ',');
    if (c) count = atoi(c + 1);
    if (ms > 0) rs_audio_log("test: a render held %d ms each %d s, %d times (RS_AUDIO_TEST_STALL; -1: throughout)", ms,
                             every, count);
  }
  if (ms <= 0 || count == 0) return;
  int64_t t = now_ns();
  if (!last) last = t;
  if (t - last < (int64_t)every * 1000000000) return;
  last = t;
  if (count > 0) count--;
  struct timespec d = {ms / 1000, (long)(ms % 1000) * 1000000};
  nanosleep(&d, NULL);
}

// One render, timed: each five seconds the count, the mean and the worst, against the output's period
static void render_timed(const char *where, uint32_t frames) {
  static int64_t since, sum, worst;
  static unsigned count, late;
  int64_t t0 = now_ns();
  test_stall();
  OV_GUEST(ak_render_loop, RC_LD(uint64_t, RC_GA(ak_render_engine)));
  if (!rs_audio_log_on()) return;
  int64_t took = now_ns() - t0, period = (int64_t)frames * 1000000000 / 48000;
  sum += took, count++;
  if (took > worst) worst = took;
  if (frames && took > period / 2) late++;
  if (!since) since = t0;
  if (t0 - since >= 5000000000LL) {
    unsigned missed = atomic_exchange(&g_missed, 0), busy = atomic_exchange(&g_busy, 0);
    if (g_one_callback)
      rs_audio_log("render (%s): %u in 5 s, %.3f ms each, the worst %.3f ms; %u took over half the output's %.2f ms; "
                   "the output went on without %u, and %u more while one went on", where, count, (double)sum / count / 1e6,
                   (double)worst / 1e6, late, (double)period / 1e6, missed, busy);
    else
      rs_audio_log("render (%s): %u in 5 s, %.3f ms each, the worst %.3f ms; %u took over half the output's %.2f ms", where,
                   count, (double)sum / count / 1e6, (double)worst / 1e6, late, (double)period / 1e6);
    since = t0, sum = 0, worst = 0, count = 0, late = 0;
  }
}

// The output's callback, before the game's sink reads the ring: a render asked of the engine thread, and waited for
// three quarters of the callback's period at most. One still going from before is not waited for: the sink reads
// what the ring has, as it does when the game's own thread is late.
static void before_render(uint32_t frames) {
  if (!atomic_load_explicit(&g_engine_live, memory_order_acquire)) return;
  uint32_t made = atomic_load_explicit(&g_made, memory_order_acquire);
  if (atomic_load_explicit(&g_asked, memory_order_relaxed) != made) {
    atomic_fetch_add_explicit(&g_busy, 1, memory_order_relaxed);
    return;
  }
  uint32_t ask = made + 1;
  atomic_store_explicit(&g_ask_frames, frames, memory_order_relaxed);
  atomic_store_explicit(&g_asked, ask, memory_order_release);
  futex_wake(&g_asked);
  // (RS_AUDIO_TEST_PATIENT=1: for a test that has all day, so that a busy computer changes nothing of the sound)
  static int patient = -1;
  if (patient < 0) patient = getenv("RS_AUDIO_TEST_PATIENT") != NULL;
  int64_t deadline = now_ns() + (patient ? 2000000000 : (int64_t)frames * 1000000000 / 48000 * 3 / 4);
  while ((made = atomic_load_explicit(&g_made, memory_order_acquire)) != ask) {
    int64_t left = deadline - now_ns();
    if (left <= 0) {
      atomic_fetch_add_explicit(&g_missed, 1, memory_order_relaxed);
      return;
    }
    futex_wait(&g_made, made, left);
  }
}

void RC_FN(ak_lengine_thread)(rc_ctx *c) {
  OV_ARGS_OF(ak_lengine_thread, a, c);
  uint8_t *self = OV_PTR(a, uint8_t);  // +0 mach semaphore, +4 stop flag
  RC_ST(uint64_t, RC_GA(ak_lengine_thread_id), (uint64_t)(uintptr_t)pthread_self());
  RC_ST(uint32_t, RC_GA(ak_lengine_start_time), (uint32_t)time(NULL));
  int by_default = dw_audio_render_when_asked() || AK_REFILL_FRAMES < 256;  // (small blocks go with it)
  g_one_callback = rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", by_default);
  if (g_one_callback) {
    // each render when the output's callback asks for it; the stop flag looked at every 20 ms besides (the game sets
    // it and signals the semaphore, which this thread no longer waits on)
    const char *set = getenv("RS_AUDIO_ONE_CALLBACK");
    rs_audio_log("Wwise renders when the output's callback asks (RS_AUDIO_ONE_CALLBACK%s)",
                 set && *set ? "" : AK_REFILL_FRAMES < 256 ? ", with small blocks" : ", the sound system's default");
    atomic_store(&g_engine_live, 1);
    for (;;) {
      uint32_t asked = atomic_load_explicit(&g_asked, memory_order_acquire);
      if (asked != atomic_load_explicit(&g_made, memory_order_relaxed)) {
        render_timed("asked by the output's callback", atomic_load_explicit(&g_ask_frames, memory_order_relaxed));
        atomic_store_explicit(&g_made, asked, memory_order_release);
        futex_wake(&g_made);
        continue;
      }
      if (RC_LD(uint8_t, self + RC_OFF(ak_lengine_stop))) break;
      futex_wait(&g_asked, asked, 20000000);
    }
    atomic_store_explicit(&g_engine_live, 0, memory_order_release);
  } else {
    do {
      render_timed("on the engine's thread", atomic_load(&rs_audio_out_frames));
      dw_semaphore_wait(RC_LD(uint32_t, self));
    } while (!RC_LD(uint8_t, self + RC_OFF(ak_lengine_stop)));
  }
  ov_ret_u32(c, 0);
}

// An input handed over as the output asks (dw_audio.c's hand-over): the queue's reader keeps what a block reads, and
// has when the sound handed last came, for its report
static void input_handed(int64_t arrived_ns) {
  atomic_store_explicit(&rs_audio_input_handed, 1, memory_order_relaxed);
  if (arrived_ns) atomic_store_explicit(&rs_audio_input_arrived_ns, arrived_ns, memory_order_relaxed);
}

__attribute__((constructor)) static void audio_glue_init(void) {
  dw_audio_output_cap = cap;
  dw_audio_output_started = started;
  dw_thread_special = engine_thread;
  dw_thread_begins = engine_thread_begins;
  dw_audio_before_render = before_render;
  dw_audio_input_handed = input_handed;
}
