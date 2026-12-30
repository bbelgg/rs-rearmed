// Override module `audio`, the sound engine's render: when it is made, and how long it takes (src/audio.h).
//
// As the game has it, the engine's thread renders what the sink's ring has room for, then waits for the output to take
// some, so a block waits a period or more for its playing.
//
// RS_AUDIO_ONE_CALLBACK=1 (off by default, and on with a smaller block, RS_WWISE_BLOCK; on Linux also with Steady
// latency for USB audio and with PulseAudio, linux/src/audio_glue.c): the output's callback asks the engine's thread
// for the render just before the game's sink callback reads the ring, and waits for it, three quarters of its period
// at most. A block is then rendered when the output needs it, with the input that has come by then. A render that
// takes longer (31 ms at a song's start on a Steam Deck, where they take a quarter of a millisecond) goes on here
// while the output plays on without its block, a dropout as the game's own thread has, where a render in the callback
// itself would hold up the sound system's whole cycle, the input with it.
//
// With no output that opens, or between two devices, the game plays into its silent output (0x100aa8150), whose thread
// takes a block each block's time and signals the engine's semaphore. Nothing asks then, and an engine that isn't
// run fills its queue of messages, where the game's own threads wait for room with no end. So after 100 ms
// without a callback the thread renders as the game has it, at each signal, until a callback asks again. Learn & Play
// has the same (win32_lastmoment.c).
//
// Who calls what: the output's callback rs_audio_ask_render (on Linux the Darwin layer, linux/src/audio_glue.c; on the
// Mac audio_out.c, which stands before the sink's own), the engine's thread (ak_lengine_thread in the same two files)
// rs_audio_render_asked, or rs_audio_render where the game's own way is kept. The log (RS_AUDIO_LOG=1) has each five
// seconds' renders, their time, the worst, and those the output went on without.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "audio.h"
#include "rs_audio_bell.h"

static int g_when_asked;            // RS_AUDIO_ONE_CALLBACK, as the thread started
// ns. With no callback for as long, the engine renders as the game has it (the tests set it, for a busy computer)
_Atomic int64_t rs_audio_still_asking = 100000000;
static _Atomic int g_engine_live;   // the engine's thread runs: a render may be asked of it
static rs_audio_bell g_asked;       // renders the output's callback has asked for, and those made: equal when idle
static rs_audio_bell g_made;
static _Atomic uint32_t g_ask_frames;  // the asking callback's frames, for the log's measure of a render
static _Atomic unsigned g_missed;   // renders not done within the wait, and callbacks that found one still going
static _Atomic unsigned g_busy;

// (with small blocks each is rendered as the output's callback asks for it: the ring may be read whole. Otherwise half
// of it, so that a call never asks the ring for more than it can hold)
uint32_t rs_audio_output_cap(void) {
  uint32_t ring = rs_audio_ring_refills() * AK_REFILL_FRAMES;
  return AK_REFILL_FRAMES < 256 && rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", 1) ? ring : ring / 2;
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
  int64_t t = rs_audio_now_ns();
  if (!last) last = t;
  if (t - last < (int64_t)every * 1000000000) return;
  last = t;
  if (count > 0) count--;
  struct timespec d = {ms / 1000, (long)(ms % 1000) * 1000000};
  nanosleep(&d, NULL);
}

// One render, timed: each five seconds the count, the mean and the worst, against the output's period
void rs_audio_render(const char *where, uint32_t frames) {
  static int64_t since, sum, worst;
  static unsigned count, late;
  int64_t t0 = rs_audio_now_ns();
  test_stall();
  OV_GUEST(ak_render_loop, RC_LD(uint64_t, RC_GA(ak_render_engine)));
  if (!rs_audio_log_on()) return;
  int64_t took = rs_audio_now_ns() - t0, period = (int64_t)frames * 1000000000 / 48000;
  sum += took, count++;
  if (took > worst) worst = took;
  if (frames && took > period / 2) late++;
  if (!since) since = t0;
  if (t0 - since >= 5000000000LL) {
    unsigned missed = atomic_exchange(&g_missed, 0), busy = atomic_exchange(&g_busy, 0);
    char without[96] = "";
    if (g_when_asked)
      snprintf(without, sizeof without, "; the output went on without %u, and %u more while one went on", missed, busy);
    rs_audio_log("render (%s): %u in 5 s, %.3f ms each, the worst %.3f ms; %u took over half the output's %.2f ms%s",
                 where, count, (double)sum / count / 1e6, (double)worst / 1e6, late, (double)period / 1e6, without);
    since = t0, sum = 0, worst = 0, count = 0, late = 0;
  }
}

// The output's callback, before the game's sink reads the ring: a render asked of the engine's thread, and waited for
// three quarters of the callback's period at most. One still going from before is not waited for: the sink reads
// what the ring has, as it does when the game's own thread is late.
void rs_audio_ask_render(uint32_t frames) {
  if (!atomic_load_explicit(&g_engine_live, memory_order_acquire)) return;
  uint32_t made = rs_audio_bell_count(&g_made);
  if (rs_audio_bell_count(&g_asked) != made) {
    atomic_fetch_add_explicit(&g_busy, 1, memory_order_relaxed);
    return;
  }
  uint32_t ask = made + 1;
  atomic_store_explicit(&g_ask_frames, frames, memory_order_relaxed);
  atomic_store(&g_asked.count, ask);
  rs_audio_bell_wake(&g_asked);
  // (RS_AUDIO_TEST_PATIENT=1: for a test that has all day, so that a busy computer changes nothing of the sound)
  static int patient = -1;
  if (patient < 0) patient = getenv("RS_AUDIO_TEST_PATIENT") != NULL;
  int64_t deadline = rs_audio_now_ns() + (patient ? 2000000000 : (int64_t)frames * 1000000000 / 48000 * 3 / 4);
  while ((made = rs_audio_bell_count(&g_made)) != ask) {
    int64_t left = deadline - rs_audio_now_ns();
    if (left <= 0) {
      atomic_fetch_add_explicit(&g_missed, 1, memory_order_relaxed);
      return;
    }
    rs_audio_bell_wait(&g_made, made, left);
  }
}

// Whether the renders are made when the output asks for them. BY_DEFAULT: without the switch, and why, for the log
int rs_audio_renders_when_asked(int by_default, const char *why) {
  int small = AK_REFILL_FRAMES < 256;  // (small blocks go with it)
  g_when_asked = rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", by_default || small);
  const char *set = getenv("RS_AUDIO_ONE_CALLBACK");
  if (g_when_asked)
    rs_audio_log("Wwise renders when the output's callback asks (RS_AUDIO_ONE_CALLBACK%s%s)", set && *set ? "" : ", ",
                 set && *set ? "" : small ? "with small blocks" : why);
  return g_when_asked;
}

// The engine's thread: each render when the output's callback asks for it, until the game sets STOP. That is looked at
// every 20 ms besides (the game sets it and signals the semaphore its own thread waits on, PORT, which this one
// doesn't). BEFORE: called before each render, or NULL. SIGNALLED: the platform's wait for that semaphore, NS at most:
// 1 when it was signalled. It is waited for while nothing asks (above); of the signals until then, one for each of the
// output's callbacks, none is left.
void rs_audio_render_asked(const uint8_t *stop, uint32_t port, int (*signalled)(uint32_t port, int64_t ns),
                           void (*before)(void *), void *user) {
  int64_t last = rs_audio_now_ns();
  int alone = 0;  // nothing asks: the game's own way
  atomic_store(&g_engine_live, 1);
  for (;;) {
    uint32_t asked = rs_audio_bell_count(&g_asked);
    if (asked != rs_audio_bell_count(&g_made)) {
      if (alone) rs_audio_log("Wwise renders when the output's callback asks again");
      if (before) before(user);
      rs_audio_render("asked by the output's callback", atomic_load_explicit(&g_ask_frames, memory_order_relaxed));
      atomic_store(&g_made.count, asked);
      rs_audio_bell_wake(&g_made);
      last = rs_audio_now_ns(), alone = 0;
      continue;
    }
    if (RC_LD(uint8_t, stop)) break;
    if (!alone && rs_audio_now_ns() - last < atomic_load_explicit(&rs_audio_still_asking, memory_order_relaxed)) {
      rs_audio_bell_wait(&g_asked, asked, 20000000);
      continue;
    }
    if (!alone) {
      alone = 1;
      rs_audio_log("no output has asked for sound for a while: Wwise renders as the game has it, until one does");
      while (signalled(port, 0)) {
      }
    } else if (!signalled(port, 20000000)) {
      continue;
    }
    if (rs_audio_bell_count(&g_asked) != asked || RC_LD(uint8_t, stop)) continue;
    if (before) before(user);
    rs_audio_render("on the engine's thread, nothing asks", AK_REFILL_FRAMES);
  }
  atomic_store_explicit(&g_engine_live, 0, memory_order_release);
}
