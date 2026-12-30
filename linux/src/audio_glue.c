// The game's side of the audio, for the Mac app's `audio` override module on Linux (overrides/src/audio.h):
// audio_in.c (the game's queue of input buffers, without the stale ones: RS_AUDIO_INPUT_TRIM) and audio_ring.c
// (at LatencyBuffer 1 the engine keeps two refills and only the output's ring has one) are compiled as they are.
// What they ask of the module's Mac half is here: the output's buffer as it started, which the layer tells
// (linux/darwin/dw_audio.c), and the cap the Mac's audio_out.c has on that buffer, half the ring, so that a call
// never asks the ring for more than it can hold. The module's third function, the sound engine's thread, is
// Linux's own here (below), with the renders' own code shared (audio_ask.c).
#include <pthread.h>
#include <time.h>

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
int dw_semaphore_wait_ns(unsigned port, int64_t ns);
int dw_audio_thread_realtime(void);
int dw_audio_render_when_asked(void);

_Atomic uint32_t rs_audio_out_frames;

// The inputs' peaks and clips, which the Mac's audio_chan.c logs from here: the layer has no such count yet.
void rs_audio_chan_report(void) {}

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
// ask for more of the game's buffers at once than its ring holds: dw_audio_render_when_asked; with a smaller block
// too): the output's callback asks this thread for the render just before the game's sink callback reads the ring
// (dw_audio_before_render), and waits for it (audio_ask.c, which the Mac app has too).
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

void RC_FN(ak_lengine_thread)(rc_ctx *c) {
  OV_ARGS_OF(ak_lengine_thread, a, c);
  uint8_t *self = OV_PTR(a, uint8_t);  // +0 mach semaphore, +4 stop flag
  RC_ST(uint64_t, RC_GA(ak_lengine_thread_id), (uint64_t)(uintptr_t)pthread_self());
  RC_ST(uint32_t, RC_GA(ak_lengine_start_time), (uint32_t)time(NULL));
  if (rs_audio_renders_when_asked(dw_audio_render_when_asked(), "the sound system's default")) {
    rs_audio_render_asked(self + RC_OFF(ak_lengine_stop), RC_LD(uint32_t, self), dw_semaphore_wait_ns, NULL, NULL);
  } else {
    do {
      rs_audio_render("on the engine's thread", atomic_load(&rs_audio_out_frames));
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
  dw_audio_output_cap = rs_audio_output_cap;
  dw_audio_output_started = started;
  dw_thread_special = engine_thread;
  dw_thread_begins = engine_thread_begins;
  dw_audio_before_render = rs_audio_ask_render;
  dw_audio_input_handed = input_handed;
}
