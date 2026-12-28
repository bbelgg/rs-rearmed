// The guest's sound waited for by the output's thread (wa_host.h): what the audio layer's hosts share of it, Core
// Audio's (wa_coreaudio.c) and the Linux edition's (linux/lp/lp_audio.c). They call it on the output's own thread, for
// each piece, before wa_stream_render_io.
//
// Mixing at the last moment (RS_AUDIO_ONE_CALLBACK=1, a trial, off; on with a block smaller than the game's 128,
// RS_WWISE_BLOCK): nothing of the game's sound is kept ready. The game is told of room only when the output asks for a
// piece (wa_ask_piece), and its write is waited for, until the host's deadline. What an input gave by then goes to the
// game first, which is given a moment to take it. The other half of it is in the game's sound engine
// (win32_lastmoment.c), which mixes that piece only then, with the guitar's sound of this moment.
// RS_AUDIO_INPUT_LEAN=1 has its buffer of that sound kept to a piece. (RS_AUDIO_LAST_MOMENT=1 is both, the name of the
// trial's first builds.)
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "rs_audio_block.h"
#include "rs_audio_host.h"
#include "wa_host.h"

// ------------------------------------------------------------------------------------------------
// The switches, each read once: the engine's half asks for each piece
// ------------------------------------------------------------------------------------------------
int wa_ask_on(void) {
  static _Atomic int on = -1;
  int v = atomic_load_explicit(&on, memory_order_relaxed);
  if (v < 0) {
    const int by_default = rs_audio_block_wanted() && rs_audio_block_wanted() < 128;
    v = rs_audio_env_on("RS_AUDIO_LAST_MOMENT", 0) || rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", by_default);
    atomic_store(&on, v);
  }
  return v;
}
int wa_ask_lean(void) {
  static _Atomic int on = -1;
  int v = atomic_load_explicit(&on, memory_order_relaxed);
  if (v < 0) {
    v = rs_audio_env_on("RS_AUDIO_LAST_MOMENT", 0) || rs_audio_env_on("RS_AUDIO_INPUT_LEAN", 0);
    atomic_store(&on, v);
  }
  return v;
}

// ------------------------------------------------------------------------------------------------
// The guest's writes
// ------------------------------------------------------------------------------------------------
// wa_render_write's call, on the game's thread: a waiting output woken
void wa_ask_written(wa_stream *s) {
  wa_pace *p = &s->pace;
  rs_audio_bell_ring(&p->writes);
  if (atomic_load_explicit(&p->say, memory_order_relaxed) && atomic_exchange(&p->say, 0))
    rs_audio_log(atomic_load(&p->spare) ? "WASAPI render: late three times in ten seconds: one piece kept ready for a while"
                                        : "WASAPI render: each piece mixed as the output asks for it again");
}

// Until the ring has FRAMES, or DEADLINE: the game told there is room, and its write waited for
void wa_wait_piece(wa_stream *s, uint32_t frames, int64_t deadline) {
  wa_pace *p = &s->pace;
  while (wa_render_queued(s) < frames) {
    uint32_t w = rs_audio_bell_count(&p->writes);
    if (p->given_up && w == p->gave_up) return;  // (no write since the last wait ran out)
    int64_t left = deadline - rs_audio_now_ns();
    if (left <= 0) {
      p->gave_up = w, p->given_up = 1;
      atomic_fetch_add_explicit(&p->missed, 1, memory_order_relaxed);
      return;
    }
    wa_stream_signal(s);
    if (wa_render_queued(s) < frames) rs_audio_bell_wait(&p->writes, w, left);
  }
}

// ------------------------------------------------------------------------------------------------
// The inputs: what they have given is with the game before it mixes
// ------------------------------------------------------------------------------------------------
// The game's own thread takes it, a moment after it is told; waited for, for half a millisecond at most, and not again
// while that thread takes nothing
#define TAKE_MOST 500000  // ns
#define INPUTS 16
static struct {
  _Atomic(wa_stream *) s;
  _Atomic int busy;  // an output's thread looks at it
} g_in[INPUTS];      // the captures that run
static rs_audio_bell g_taken;

void wa_ask_taken(wa_stream *s) {
  (void)s;
  rs_audio_bell_ring(&g_taken);
}

void wa_ask_input(wa_stream *s, int runs) {
  for (int i = 0; i < INPUTS; i++) {
    wa_stream *none = NULL, *it = s;
    if (runs ? atomic_compare_exchange_strong(&g_in[i].s, &none, s)
             : atomic_compare_exchange_strong(&g_in[i].s, &it, NULL)) {
      const struct timespec nap = {0, 100000};
      while (!runs && atomic_load(&g_in[i].busy)) nanosleep(&nap, NULL);
      return;
    }
  }
}

static int inputs_wait(void) {
  int waits = 0;
  for (int i = 0; i < INPUTS && !waits; i++) {
    if (!atomic_load(&g_in[i].s)) continue;
    atomic_fetch_add(&g_in[i].busy, 1);
    wa_stream *s = atomic_load(&g_in[i].s);
    if (s) waits = wa_capture_waits(s);
    atomic_fetch_sub(&g_in[i].busy, 1);
  }
  return waits;
}
static void inputs_taken(int64_t deadline) {
  static uint32_t vain;
  static int gave_up;
  int64_t end = rs_audio_now_ns() + TAKE_MOST;
  if (end > deadline) end = deadline;
  for (;;) {
    uint32_t t = rs_audio_bell_count(&g_taken);
    if ((gave_up && t == vain) || !inputs_wait()) return;
    int64_t left = end - rs_audio_now_ns();
    if (left <= 0) {
      gave_up = 1, vain = t;
      return;
    }
    rs_audio_bell_wait(&g_taken, t, left);
  }
}

// ------------------------------------------------------------------------------------------------
// A piece, asked for
// ------------------------------------------------------------------------------------------------
// On a computer that is too busy for it (LATE pieces too late within LATE_IN), the next piece is asked for as soon as
// one is played, so that it has a whole period: a piece more of delay, for HOLD, and twice as long each time soon
// after.
#define LATE 3
#define LATE_IN 10000000000   // ns
#define HOLD 30000000000
#define HOLD_MOST 480000000000
#define TOOK_NS 250000        // the log's times, WA_TOOK of them
static void too_late(wa_pace *p, int64_t now) {
  atomic_fetch_add_explicit(&p->missed, 1, memory_order_relaxed);
  if (now - p->late_since > LATE_IN) p->late_since = now, p->late = 0;
  if (++p->late < LATE || atomic_load(&p->spare)) return;
  int64_t since = now - p->spare_until;  // (since it was last kept)
  p->hold = !p->hold || since > 4 * p->hold ? HOLD : 2 * p->hold;
  if (p->hold > HOLD_MOST) p->hold = HOLD_MOST;
  p->spare_until = now + p->hold;
  atomic_store(&p->spare, 1), atomic_store(&p->say, 1);
}

// After a request has been played: the next piece asked for already, while one is kept ready
void wa_ask_ahead(wa_stream *s, uint32_t frames) {
  wa_pace *p = &s->pace;
  if (!atomic_load_explicit(&p->spare, memory_order_relaxed)) return;
  int64_t now = rs_audio_now_ns();
  if (now > p->spare_until) {
    atomic_store(&p->spare, 0), atomic_store(&p->say, 1);
    p->late = 0;
  } else if (wa_render_queued(s) < frames) {
    wa_render_ask(s);
  }
}

// The game told of room, once, and its write waited for. Asked even where it is not waited for, after a wait in vain:
// without an ask the game writes nothing
void wa_ask_piece(wa_stream *s, uint32_t frames, int64_t deadline) {
  wa_pace *p = &s->pace;
  if (wa_render_queued(s) >= frames) return;
  const int64_t begun = rs_audio_now_ns();
  uint32_t w = rs_audio_bell_count(&p->writes);
  int vain = p->given_up && w == p->gave_up;
  if (!vain) inputs_taken(deadline);
  wa_render_ask(s);
  if (vain) return;
  atomic_fetch_add_explicit(&p->asks, 1, memory_order_relaxed);
  while (wa_render_queued(s) < frames) {
    int64_t now = rs_audio_now_ns(), left = deadline - now;
    if (left <= 0) {
      p->gave_up = w, p->given_up = 1;
      too_late(p, now);
      return;
    }
    rs_audio_bell_wait(&p->writes, w, left);
    uint32_t writes = rs_audio_bell_count(&p->writes);
    if (writes != w && wa_render_queued(s) < frames) wa_render_ask(s);  // (a write of less than was asked for)
    w = writes;
  }
  int64_t took = (rs_audio_now_ns() - begun) / TOOK_NS;
  atomic_fetch_add_explicit(&p->took_in[took < WA_TOOK ? took : WA_TOOK - 1], 1, memory_order_relaxed);
}

// ------------------------------------------------------------------------------------------------
// A stream's start and stop
// ------------------------------------------------------------------------------------------------
void wa_ask_start(wa_stream *s) {
  wa_pace *p = &s->pace;
  p->given_up = p->late = 0, p->spare_until = p->hold = 0;
  atomic_store(&p->missed, 0), atomic_store(&p->spare, 0), atomic_store(&p->asks, 0);
  for (int k = 0; k < WA_TOOK; k++) atomic_store(&p->took_in[k], 0);
}

// (after the output's thread has left it) How often the output went on without, and how long the pieces took
void wa_ask_stopped(wa_stream *s) {
  wa_pace *p = &s->pace;
  uint32_t missed = atomic_load(&p->missed), asks = atomic_load(&p->asks), n = 0;
  if (missed)
    rs_audio_log("WASAPI render: \"%s\": the output went on without the game's sound %u times", s->ep.name, missed);
  if (!asks) return;
  char text[160];
  int at = 0;
  for (int k = 0; k < WA_TOOK - 1; k++) {
    n += atomic_load(&p->took_in[k]);
    at += snprintf(text + at, sizeof text - (size_t)at, "%s%.2f ms %.2f %%", k ? ", " : "", (k + 1) * TOOK_NS / 1e6,
                   100.0 * n / asks);
  }
  rs_audio_log("WASAPI render: of %u pieces asked for, there within %s", asks, text);
}
