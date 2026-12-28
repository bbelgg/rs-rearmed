// Learn & Play's audio layer on Linux: the host of its shared core (win-x86/shims/audio/wa_host.h) on the Linux
// edition's sound. The Darwin layer's Core Audio (linux/darwin/dw_audio.c) is the hardware here, as it is the Mac
// game's on Linux: the inputs' entries (the Real Tone Cable first, an interface's channels, ten at most; their names,
// levels, the hand-over, retries, the watch of devices that come and go) and one output, with whichever backend
// rsl_audio_choose took (PipeWire, JACK, PulseAudio, ALSA, exclusive mode) behind them. So the sound is the Linux
// edition's own, with its switches.
//
//   render   One graph for the process, into the output: each render stream is a bus of it (four), its frames
//            rendered on the output's thread in pieces of a period at most, as two channels (mono doubled; of more
//            than two, the first two). Only 48 kHz, as nothing converts the rate.
//   capture  Each capture stream hangs off its entry's I/O procedure: one procedure an entry, which feeds the
//            streams on it (four). The entry's channel, its settings' gain and its level are in what the layer hands
//            over, so the core applies none of them again.
//
// When the output asks for more than a render stream's ring holds (PulseAudio's three game buffers at once, a quantum
// PipeWire or JACK forces, a card that tells of a period too late and then of two), a piece the ring has not got yet is
// waited for: the game is told there is room and its write is waited for, for three quarters of the request's time at
// most (RS_AUDIO_ONE_CALLBACK not set, where the Linux edition has it on, dw_audio_render_when_asked, and with ALSA; =0
// off). A wait that runs out is not tried again until the game writes, so a game that has stopped writing costs one
// wait.
//
// Mixing at the last moment (RS_AUDIO_ONE_CALLBACK=1, a trial, off; on with a smaller block, RS_WWISE_BLOCK, as in the
// Mac game): nothing of the game's sound is kept ready. The game is told of room only when the output asks for a piece,
// and its write is waited for as above, each time. What an input gave by then goes to the game first, which is given a
// moment to take it. The other half of it is in the game's sound engine (win-x86/shims/win32_lastmoment.c), which mixes
// that piece only then, with the guitar's sound of this moment. RS_AUDIO_INPUT_LEAN=1 has its buffer of that sound kept
// to a piece. (RS_AUDIO_LAST_MOMENT=1 is both, the name of the trial's first builds.)
//
// The graph runs while a render stream runs, and while a capture runs on a backend that hands its inputs over on the
// output's thread (PulseAudio, ALSA, exclusive mode), so that the guitar is heard before the game's sound starts.
#include <CoreAudio/AudioHardware.h>
#include <linux/futex.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "dw_audio.h"
#include "lp_audio.h"
#include "rs_audio_block.h"
#include "rs_audio_host.h"
#include "rs_audio_input.h"
#include "rsl.h"
#include "rsl_audio.h"
#include "wa_host.h"

extern void (*dw_audio_before_render)(uint32_t frames);  // (dw_audio.c)

// What the sound servers' modules report to (audio_pipewire.c, audio_jack.c): in the Mac game's program, its input
// queue's reader (overrides/src/audio_in.c), which this program has not. Kept, for the modules to find (-rdynamic).
_Atomic int64_t rs_audio_input_arrived_ns;
_Atomic uint32_t rs_audio_input_burst_frames;
_Atomic int rs_audio_input_burst_in_step;

#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
#define BUSES 4
#define FANOUT 4
#define PIECE 4096u  // a render stream's frames rendered at once at most (host_buf)

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;  // the streams' starts, stops, attaches and closes

// A stream's place: published by its start, emptied by its stop, which then waits for the I/O thread to leave it
typedef struct {
  _Atomic(wa_stream *) s;
  _Atomic int busy;
  int used;
} place;

static void leave_wait(place *p) {
  const struct timespec nap = {0, 100000};
  while (atomic_load(&p->busy)) nanosleep(&nap, NULL);
}

// --- render: the output's graph ---
static place g_bus[BUSES];
static _Atomic uint32_t g_bus_ring[BUSES];  // an open stream's ring, for the output's buffer (output_cap)
static graph *g_graph;
static int g_graph_on, g_renders, g_captures;  // (g_mu)

#define TOOK 8  // the times a piece took that the log tells apart, each a quarter of a millisecond
// The waits for the game's sound (RS_AUDIO_ONE_CALLBACK): each bus's stream's writes counted, a waiter woken by one
static struct {
  _Atomic uint32_t writes;
  _Atomic int waiting;
  uint32_t gave_up;   // the writes when a wait last ran out (the output's thread's)
  int given_up;
  _Atomic uint32_t missed;  // waits that ran out, since the stream started
  // mixing at the last moment (the output's thread's, but for what the log has)
  int late;                 // pieces that came too late since LATE_SINCE
  int64_t late_since, spare_until, hold;  // until when one is kept ready, and for how long the next time
  _Atomic int spare, say;   // one is kept ready; to be said
  _Atomic uint32_t asks, took_in[TOOK];   // the pieces asked for and waited for, by how long each took
} g_pace[BUSES];
static int g_waits;  // set as the graph starts (g_mu)
#define TOOK_NS 250000

static int64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

// wa_render_write's call, on the game's thread: a waiting output woken
static void written(wa_stream *s) {
  int b = s->host_slot - 1;
  if (b < 0 || b >= BUSES) return;
  atomic_fetch_add(&g_pace[b].writes, 1);
  if (atomic_load(&g_pace[b].waiting)) syscall(SYS_futex, &g_pace[b].writes, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
  if (atomic_load_explicit(&g_pace[b].say, memory_order_relaxed) && atomic_exchange(&g_pace[b].say, 0))
    rs_audio_log(atomic_load(&g_pace[b].spare)
                     ? "WASAPI render: late three times in ten seconds: one piece kept ready for a while"
                     : "WASAPI render: each piece mixed as the output asks for it again");
}

// Until the ring has FRAMES, or DEADLINE: the game told there is room, and its write waited for
static void wait_for(int b, wa_stream *s, uint32_t frames, int64_t deadline) {
  while (wa_render_queued(s) < frames) {
    uint32_t w = atomic_load(&g_pace[b].writes);
    if (g_pace[b].given_up && w == g_pace[b].gave_up) return;  // (no write since the last wait ran out)
    int64_t left = deadline - now_ns();
    if (left <= 0) {
      g_pace[b].gave_up = w, g_pace[b].given_up = 1;
      atomic_fetch_add_explicit(&g_pace[b].missed, 1, memory_order_relaxed);
      return;
    }
    wa_stream_signal(s);
    atomic_store(&g_pace[b].waiting, 1);
    if (wa_render_queued(s) < frames && atomic_load(&g_pace[b].writes) == w) {
      struct timespec t = {(time_t)(left / 1000000000), (long)(left % 1000000000)};
      syscall(SYS_futex, &g_pace[b].writes, FUTEX_WAIT_PRIVATE, w, &t, NULL, 0);
    }
    atomic_store(&g_pace[b].waiting, 0);
  }
}

// Mixing at the last moment: the game told of room, once, and its write waited for. Asked even where it is not waited
// for, after a wait in vain: without an ask the game writes nothing
//
// On a computer that is too busy for it (LATE pieces too late within LATE_IN), the next piece is asked for as soon as
// one is played, so that it has a whole period: a piece more of delay, for HOLD, and twice as long each time soon
// after.
#define LATE 3
#define LATE_IN 10000000000   // ns
#define HOLD 30000000000
#define HOLD_MOST 480000000000
static void inputs_taken(int64_t deadline);
static void too_late(int b, int64_t now) {
  atomic_fetch_add_explicit(&g_pace[b].missed, 1, memory_order_relaxed);
  if (now - g_pace[b].late_since > LATE_IN) g_pace[b].late_since = now, g_pace[b].late = 0;
  if (++g_pace[b].late < LATE || atomic_load(&g_pace[b].spare)) return;
  int64_t since = now - g_pace[b].spare_until;  // (since it was last kept)
  g_pace[b].hold = !g_pace[b].hold || since > 4 * g_pace[b].hold ? HOLD : 2 * g_pace[b].hold;
  if (g_pace[b].hold > HOLD_MOST) g_pace[b].hold = HOLD_MOST;
  g_pace[b].spare_until = now + g_pace[b].hold;
  atomic_store(&g_pace[b].spare, 1), atomic_store(&g_pace[b].say, 1);
}
// After a request has been played: the next piece asked for already, while one is kept ready
static void ask_ahead(int b, wa_stream *s, uint32_t frames) {
  if (!atomic_load_explicit(&g_pace[b].spare, memory_order_relaxed)) return;
  int64_t now = now_ns();
  if (now > g_pace[b].spare_until) {
    atomic_store(&g_pace[b].spare, 0), atomic_store(&g_pace[b].say, 1);
    g_pace[b].late = 0;
  } else if (wa_render_queued(s) < frames) {
    wa_render_ask(s);
  }
}
int lp_audio_keeps_one(void) {  // (for the test)
  int n = 0;
  for (int b = 0; b < BUSES; b++) n += atomic_load(&g_pace[b].spare);
  return n;
}
static void ask_for(int b, wa_stream *s, uint32_t frames, int64_t deadline) {
  if (wa_render_queued(s) >= frames) return;
  const int64_t begun = now_ns();
  uint32_t w = atomic_load(&g_pace[b].writes);
  int vain = g_pace[b].given_up && w == g_pace[b].gave_up;
  if (!vain) inputs_taken(deadline);
  wa_render_ask(s);
  if (vain) return;
  atomic_fetch_add_explicit(&g_pace[b].asks, 1, memory_order_relaxed);
  while (wa_render_queued(s) < frames) {
    int64_t now = now_ns(), left = deadline - now;
    if (left <= 0) {
      g_pace[b].gave_up = w, g_pace[b].given_up = 1;
      too_late(b, now);
      return;
    }
    atomic_store(&g_pace[b].waiting, 1);
    if (wa_render_queued(s) < frames && atomic_load(&g_pace[b].writes) == w) {
      struct timespec t = {(time_t)(left / 1000000000), (long)(left % 1000000000)};
      syscall(SYS_futex, &g_pace[b].writes, FUTEX_WAIT_PRIVATE, w, &t, NULL, 0);
    }
    atomic_store(&g_pace[b].waiting, 0);
    uint32_t writes = atomic_load(&g_pace[b].writes);
    if (writes != w && wa_render_queued(s) < frames) wa_render_ask(s);  // (a write of less than was asked for)
    w = writes;
  }
  int64_t took = (now_ns() - begun) / TOOK_NS;
  atomic_fetch_add_explicit(&g_pace[b].took_in[took < TOOK ? took : TOOK - 1], 1, memory_order_relaxed);
}
// (g_mu) How long the pieces took, as the stream stops
static void took_said(int b) {
  uint32_t asks = atomic_load(&g_pace[b].asks), n = 0;
  if (!asks) return;
  char text[160];
  int at = 0;
  for (int k = 0; k < TOOK - 1; k++) {
    n += atomic_load(&g_pace[b].took_in[k]);
    at += snprintf(text + at, sizeof text - (size_t)at, "%s%.2f ms %.2f %%", k ? ", " : "", (k + 1) * TOOK_NS / 1e6,
                   100.0 * n / asks);
  }
  rs_audio_log("WASAPI render: of %u pieces asked for, there within %s", asks, text);
}

// The output's thread: bus B's stream's next FRAMES frames, as two channels
static int bus_render(void *ref, uint32_t *flags, const time_stamp *when, uint32_t bus, uint32_t frames, buffer_list *data) {
  (void)flags, (void)when, (void)bus;
  place *p = ref;
  float *out = data->buffers[0].data;
  atomic_store(&p->busy, 1);
  wa_stream *s = atomic_load(&p->s);
  if (!s || data->count < 1 || data->buffers[0].channels != 2) {
    memset(out, 0, (size_t)frames * 2 * sizeof(float));
    atomic_store(&p->busy, 0);
    return 0;
  }
  uint32_t ch = s->fmt.channels, most = s->period_frames && s->period_frames < PIECE ? s->period_frames : PIECE;
  int b = (int)(p - g_bus);
  int64_t deadline = g_waits || s->on_ask ? now_ns() + (int64_t)frames * 1000000000 / 48000 * 3 / 4 : 0;
  for (uint32_t done = 0; done < frames;) {
    uint32_t n = frames - done < most ? frames - done : most;
    const float *x = s->host_buf;
    float *o = out + (size_t)done * 2;
    if (s->on_ask && atomic_load_explicit(&s->fed, memory_order_relaxed)) ask_for(b, s, n, deadline);
    else if (g_waits && atomic_load_explicit(&s->fed, memory_order_relaxed)) wait_for(b, s, n, deadline);
    wa_stream_render_io(s, s->host_buf, n);
    if (ch == 2) memcpy(o, x, (size_t)n * 2 * sizeof(float));
    else
      for (uint32_t i = 0; i < n; i++) o[2 * i] = x[(size_t)i * ch], o[2 * i + 1] = x[(size_t)i * ch + (ch > 1)];
    done += n;
  }
  if (s->on_ask) ask_ahead(b, s, frames < most ? frames : most);
  atomic_store(&p->busy, 0);
  return 0;
}

// --- what the notes need to know of it (overrides/mods/note_timing.h) ---
// The game's highway goes by the piece its sound engine is mixing, so its notes lie against what is heard by how long a
// piece waits to be played. lp_audio_notes_early: how much shorter that is here than in the Mac game on this sound
// system, with the same settings. In frames, from a piece's mixing to its first frame being asked for by the sound
// system, and on to its playing as far as that goes with the size of what is asked:
//
//   here   what the guest is ahead of the device after a write (wa_render_ahead, measured: the stream's ring, the
//          device's calls), and the pieces its engine keeps ready in its own sink behind that: REFILLS with the one
//          being mixed, each of what it writes at a time. Mixing at the last moment it keeps none, and what it writes
//          is what it has just mixed.
//   there  its engine keeps a ring of REFILLS pieces of 256 full (linux/src/audio_glue.c, audio_ring.c), of which the
//          output takes its buffer at a time: 256, or half the ring. A call that takes some has the next piece mixed,
//          which then has the ring before it and this call. Rendering when it is asked (RS_AUDIO_ONE_CALLBACK), it is
//          mixed before the call takes its share. With a smaller block (RS_WWISE_BLOCK) the pieces are of that, it
//          renders when it is asked unless told not to, and the ring may be read whole.
#define THEIR_PIECE 256u  // the Mac game's (AK_REFILL_FRAMES, overrides/src/audio.h)

// What the sound system asks for at a time, all the calls of one go together: smoothed, for the log and the reckoning
static _Atomic uint32_t g_request;
static void requested(uint32_t frames) {  // the output's thread, before each call of the graph
  static int64_t last;
  static uint32_t sum;
  static double mean;
  int64_t t = now_ns();
  if (t - last > (int64_t)frames * 1000000000 / 48000 / 2) {  // (a new one: this call is not on the heels of the last)
    if (sum) mean += (sum - mean) / (mean > 0 ? 64 : 1);
    atomic_store_explicit(&g_request, (uint32_t)(mean + 0.5), memory_order_relaxed);
    sum = 0;
  }
  sum += frames, last = t;
}

static uint32_t g_out_frames;  // the output's buffer, as it started (g_mu)
static void output_started(uint32_t frames) { g_out_frames = frames; }

double lp_audio_notes_early(unsigned refills) {
  static double mean;
  static int known;
  if (pthread_mutex_trylock(&g_mu)) return known ? mean : NAN;  // (a stream comes or goes: as it was)
  int64_t ahead = INT64_MIN;
  uint32_t piece = 0, held = 0, ours = g_out_frames, asked = atomic_load_explicit(&g_request, memory_order_relaxed);
  for (int b = 0; b < BUSES && ahead == INT64_MIN; b++) {  // (the first that plays: the engine has one)
    wa_stream *s = atomic_load(&g_bus[b].s);
    if (s) ahead = wa_render_ahead(s, &piece), held = s->ring_frames;
  }
  pthread_mutex_unlock(&g_mu);
  if (ahead == INT64_MIN || !piece || !asked || !ours) return known ? mean : NAN;
  if (!refills || refills > 16) refills = 4;  // (what the engine takes for 0)
  const uint32_t small = rs_audio_block_wanted(), block = small ? small : THEIR_PIECE;
  int when_asked = wa_host_asks() || rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", small || dw_audio_render_when_asked());
  uint32_t ring = refills * block, theirs = rs_audio_frames_wanted(THEIR_PIECE);
  const uint32_t most = small && when_asked ? ring : ring / 2;
  if (!theirs) theirs = THEIR_PIECE;
  if (theirs > most) theirs = most;
  // More than was asked for is the sound system's own size, and the Mac game's too
  uint32_t their_asked = asked > ours + ours / 4 && asked > theirs ? asked : theirs;
  double there = (double)their_asked + ring - block - (when_asked ? theirs : 0);
  double before = (double)ahead * 48000 / 1e9;  // (no more than the stream holds, and what is being played)
  if (before < 0) before = 0;
  if (before > held + asked) before = held + asked;
  double here = before + (double)(refills - 1) * piece;
  if (wa_host_asks()) here = before - piece;  // (the piece written was mixed just then)
  double early = (there - here + (double)dw_audio_buffer_delay(theirs) - (double)dw_audio_buffer_delay(ours)) / 48000;
  mean = known ? mean + (early - mean) / 64 : early;  // (asked once a frame of the game's: about a second)
  known = 1;
  return mean;
}

// The graph, made once: an output unit, its four inputs at 48 kHz, two channels of interleaved float (g_mu)
static int graph_make(void) {
  if (g_graph) return 0;
  graph *g = NULL;
  int32_t node = 0;
  unit *u = NULL;
  component out = {CC('a', 'u', 'o', 'u'), CC('d', 'e', 'f', ' '), CC('a', 'p', 'p', 'l'), 0, 0};
  if (dw_NewAUGraph(&g) || dw_AUGraphAddNode(g, &out, &node) || dw_AUGraphNodeInfo(g, node, NULL, &u)) return -1;
  stream_format f = {48000.0, CC('l', 'p', 'c', 'm'), 0x1 | 0x8, 8, 1, 8, 2, 32, 0};  // float, packed
  for (uint32_t b = 0; b < BUSES; b++) {
    render_callback cb = {bus_render, &g_bus[b]};
    if (dw_AudioUnitSetProperty(u, 8, 1, b, &f, sizeof f) || dw_AUGraphSetNodeInputCallback(g, node, b, &cb)) return -1;
  }
  dw_AUGraphInitialize(g);
  g_graph = g;
  return 0;
}

// The graph started or stopped as the streams need it (g_mu): 0, or the start's error
static int graph_update(void) {
  int want = g_renders > 0 || (g_captures > 0 && dw_audio_hands_input());
  if (want && !g_graph_on) {
    // (A card of the game's own, ALSA, is served by a thread of this program's, which asks for a piece a period before
    // the card needs it, so a wait costs nothing there.)
    g_waits = rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", dw_audio_render_when_asked() || dw_audio_hands_input());
    int r = graph_make() ? -1 : dw_AUGraphStart(g_graph);
    if (r) return r;
    g_graph_on = 1;
  } else if (!want && g_graph_on) {
    dw_AUGraphStop(g_graph);
    g_graph_on = 0;
  }
  return 0;
}

// The output's buffer at most half the smallest ring of an open render stream, as on the Mac (0: none open)
static uint32_t output_cap(void) {
  uint32_t cap = 0;
  for (int b = 0; b < BUSES; b++) {
    uint32_t r = atomic_load_explicit(&g_bus_ring[b], memory_order_relaxed) / 2;
    if (r && (!cap || r < cap)) cap = r;
  }
  return cap;
}

// --- capture: the entries' I/O procedures ---
typedef struct {
  io_proc proc_id;  // its procedure, while a stream has the entry attached
  int attached, started;
  place fan[FANOUT];
} entry;
static entry g_entries[DW_AUDIO_INPUTS];

// An entry's procedure: what its device gave (its channels, interleaved), to each stream on it
static int entry_io(uint32_t device, const void *now, const void *input, const void *input_time, void *output,
                    const void *output_time, void *client) {
  (void)device, (void)now, (void)input_time, (void)output, (void)output_time;
  const struct { uint32_t count; audio_buffer buffer; } *in = input;
  entry *e = client;
  if (!in || !in->count || !in->buffer.data || !in->buffer.channels) return 0;
  uint32_t ch = in->buffer.channels, frames = in->buffer.bytes / (4u * ch);
  const float *x = in->buffer.data;
  for (int k = 0; k < FANOUT; k++) {
    place *p = &e->fan[k];
    atomic_fetch_add(&p->busy, 1);  // (counted: the output's thread looks at a place too, inputs_wait)
    wa_stream *s = atomic_load(&p->s);
    if (s && s->dev_ch == ch) {
      // what one piece brings is not stale input (wa_capture_available's trim): a piece and a period kept
      uint32_t floor = frames + s->period_frames;
      if (floor > atomic_load_explicit(&s->trim_floor, memory_order_relaxed))
        atomic_store_explicit(&s->trim_floor, floor, memory_order_relaxed);
      for (uint32_t done = 0; done < frames;) {
        uint32_t n = frames - done < s->in_max ? frames - done : s->in_max;
        wa_stream_capture_io(s, x + (size_t)done * ch, n);
        done += n;
      }
    }
    atomic_fetch_sub(&p->busy, 1);
  }
  return 0;
}

// Mixing at the last moment: what the inputs have given is with the game before it mixes. Its own thread takes it, a
// moment after it is told; waited for, for half a millisecond at most, and not again while that thread takes nothing
#define TAKE_MOST 500000  // ns
static _Atomic uint32_t g_taken;
static _Atomic int g_taking;
static void taken(wa_stream *s) {
  (void)s;
  atomic_fetch_add(&g_taken, 1);
  if (atomic_load(&g_taking)) syscall(SYS_futex, &g_taken, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
}
static int inputs_wait(void) {
  int waits = 0;
  for (int i = 0; i < DW_AUDIO_INPUTS && !waits; i++)
    for (int k = 0; k < FANOUT && !waits; k++) {
      place *p = &g_entries[i].fan[k];
      if (!atomic_load(&p->s)) continue;
      atomic_fetch_add(&p->busy, 1);
      wa_stream *s = atomic_load(&p->s);
      if (s) waits = wa_capture_waits(s);
      atomic_fetch_sub(&p->busy, 1);
    }
  return waits;
}
static void inputs_taken(int64_t deadline) {
  static uint32_t vain;
  static int gave_up;
  int64_t end = now_ns() + TAKE_MOST;
  if (end > deadline) end = deadline;
  for (;;) {
    uint32_t t = atomic_load(&g_taken);
    if ((gave_up && t == vain) || !inputs_wait()) return;
    int64_t left = end - now_ns();
    if (left <= 0) {
      gave_up = 1, vain = t;
      return;
    }
    atomic_store(&g_taking, 1);
    if (atomic_load(&g_taken) == t && inputs_wait()) {
      struct timespec d = {0, (long)left};
      syscall(SYS_futex, &g_taken, FUTEX_WAIT_PRIVATE, t, &d, NULL, 0);
    }
    atomic_store(&g_taking, 0);
  }
}

// --- the seam (wa_host.h) ---
int wa_host_entries_budget(void) { return 0; }  // (the layer's 'dev#' is the list of entries already)
int wa_host_applies_input(void) { return 1; }   // (the layer has applied the channel, the gain and the level)
int wa_host_wakes_polls(void) { return 1; }
// (each read once: the engine's half asks for each piece)
int wa_host_asks(void) {
  static _Atomic int on = -1;
  int v = atomic_load_explicit(&on, memory_order_relaxed);
  if (v < 0) {
    const int by_default = rs_audio_block_wanted() && rs_audio_block_wanted() < 128;
    v = rs_audio_env_on("RS_AUDIO_LAST_MOMENT", 0) || rs_audio_env_on("RS_AUDIO_ONE_CALLBACK", by_default);
    atomic_store(&on, v);
  }
  return v;
}
int wa_host_lean(void) {
  static _Atomic int on = -1;
  int v = atomic_load_explicit(&on, memory_order_relaxed);
  if (v < 0) {
    v = rs_audio_env_on("RS_AUDIO_LAST_MOMENT", 0) || rs_audio_env_on("RS_AUDIO_INPUT_LEAN", 0);
    atomic_store(&on, v);
  }
  return v;
}
uint32_t wa_host_capture_room(void) { return 4096; }  // (a PipeWire or JACK piece: up to a quantum of 4096)

int wa_host_open(wa_stream *s) {
  s->host_slot = s->host_entry = 0;
  if (s->ep.flow == WA_CAPTURE)
    return s->ep.dev >= DW_AUDIO_INPUT_FIRST && s->ep.dev < DW_AUDIO_INPUT_FIRST + DW_AUDIO_INPUTS ? 0 : -1;
  if (s->ep.dev != DW_AUDIO_OUTPUT) return -1;
  if (s->fmt.rate != WA_RATE) {  // (no unit here to convert it, as the Mac's does)
    rs_audio_log("WASAPI render: \"%s\" at %u Hz: refused, the output plays 48000 Hz alone", s->ep.name, s->fmt.rate);
    return -1;
  }
  return 0;
}

int wa_host_attach(wa_stream *s) {
  int r = -1;
  pthread_mutex_lock(&g_mu);
  if (s->ep.flow == WA_CAPTURE) {
    uint32_t i = s->ep.dev - DW_AUDIO_INPUT_FIRST;
    entry *e = &g_entries[i];
    int k = 0;
    while (k < FANOUT && e->fan[k].used) k++;
    if (k < FANOUT && (e->attached || dw_AudioDeviceCreateIOProcID(s->ep.dev, entry_io, e, &e->proc_id) == 0)) {
      e->fan[k].used = 1;
      e->attached++;
      s->host_entry = (int)i + 1, s->host_slot = k + 1;
      s->taken = wa_host_asks() ? taken : NULL;
      r = 0;
    } else if (k == FANOUT) {
      rs_audio_log("WASAPI capture: \"%s\": %d streams open on it already", s->ep.name, FANOUT);
    }
  } else {
    int b = 0;
    while (b < BUSES && g_bus[b].used) b++;
    s->host_buf = b < BUSES ? malloc(sizeof(float) * PIECE * s->fmt.channels) : NULL;
    if (s->host_buf && !graph_make()) {
      g_bus[b].used = 1;
      atomic_store(&g_bus_ring[b], s->ring_frames);
      s->host_slot = b + 1;
      s->written = written;
      s->on_ask = wa_host_asks();
      if (s->on_ask) rs_audio_log("WASAPI render: \"%s\": each piece mixed as the output asks for it", s->ep.name);
      r = 0;
      if (s->fmt.channels > 2)
        rs_audio_log("WASAPI render: \"%s\": %u channels, of which the output plays the first two", s->ep.name,
                     s->fmt.channels);
    } else if (b == BUSES) {
      rs_audio_log("WASAPI render: %d streams open already", BUSES);
    }
  }
  pthread_mutex_unlock(&g_mu);
  return r;
}

int wa_host_start(wa_stream *s) {
  int r = 0;
  pthread_mutex_lock(&g_mu);
  if (s->host_entry) {
    entry *e = &g_entries[s->host_entry - 1];
    atomic_store(&e->fan[s->host_slot - 1].s, s);
    if (!e->started && (r = dw_AudioDeviceStart(s->ep.dev, e->proc_id)) != 0) {
      atomic_store(&e->fan[s->host_slot - 1].s, NULL);
    } else {
      e->started++;
      g_captures++;
      graph_update();  // (for the hand-over: a failed start of the output leaves the input to its own thread)
    }
  } else if (s->host_slot) {
    int b = s->host_slot - 1;
    g_pace[b].given_up = g_pace[b].late = 0, g_pace[b].spare_until = g_pace[b].hold = 0;
    atomic_store(&g_pace[b].missed, 0), atomic_store(&g_pace[b].spare, 0), atomic_store(&g_pace[b].asks, 0);
    for (int k = 0; k < TOOK; k++) atomic_store(&g_pace[b].took_in[k], 0);
    atomic_store(&g_bus[s->host_slot - 1].s, s);
    g_renders++;
    if ((r = graph_update()) != 0) {
      g_renders--;
      atomic_store(&g_bus[s->host_slot - 1].s, NULL);
    }
  } else {
    r = -1;
  }
  pthread_mutex_unlock(&g_mu);
  return r;
}

void wa_host_stop(wa_stream *s) {
  pthread_mutex_lock(&g_mu);
  if (s->host_entry) {
    entry *e = &g_entries[s->host_entry - 1];
    place *p = &e->fan[s->host_slot - 1];
    if (atomic_exchange(&p->s, NULL)) {
      leave_wait(p);
      if (!--e->started) dw_AudioDeviceStop(s->ep.dev, e->proc_id);
      g_captures--;
      graph_update();
    }
  } else if (s->host_slot) {
    place *p = &g_bus[s->host_slot - 1];
    if (atomic_exchange(&p->s, NULL)) {
      leave_wait(p);
      uint32_t missed = atomic_load(&g_pace[s->host_slot - 1].missed);
      if (missed)
        rs_audio_log("WASAPI render: \"%s\": the output went on without the game's sound %u times", s->ep.name, missed);
      took_said(s->host_slot - 1);
      g_renders--;
      graph_update();
    }
  }
  pthread_mutex_unlock(&g_mu);
}

void wa_host_close(wa_stream *s) {
  wa_host_stop(s);  // (the core closes a stream it has not stopped)
  pthread_mutex_lock(&g_mu);
  if (s->host_entry) {
    entry *e = &g_entries[s->host_entry - 1];
    e->fan[s->host_slot - 1].used = 0;
    if (!--e->attached) {
      dw_AudioDeviceDestroyIOProcID(s->ep.dev, e->proc_id);
      e->proc_id = NULL;
    }
  } else if (s->host_slot) {
    g_bus[s->host_slot - 1].used = 0;
    atomic_store(&g_bus_ring[s->host_slot - 1], 0);
  }
  s->host_entry = s->host_slot = 0;
  pthread_mutex_unlock(&g_mu);
  free(s->host_buf);
  s->host_buf = NULL;
}

// --- endpoints ---
// The defaults: the first entry, and the output. The backends follow the sound server's own default output, so
// the game is never told of a change of it.
int wa_default_endpoint(int flow, wa_endpoint *out) {
  AudioObjectPropertyAddress a = {flow == WA_CAPTURE ? kAudioHardwarePropertyDefaultInputDevice
                                                     : kAudioHardwarePropertyDefaultOutputDevice,
                                  kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  AudioObjectID dev = kAudioObjectUnknown;
  UInt32 sz = sizeof dev;
  if (rs_audio_hal_get(kAudioObjectSystemObject, &a, 0, NULL, &sz, &dev) != noErr || dev == kAudioObjectUnknown) return 0;
  return wa_fill_endpoint(dev, flow == WA_CAPTURE ? WA_CAPTURE : WA_RENDER, out);
}

void wa_watch_default_output(void (*fn)(void)) { (void)fn; }

// --- an input's level: the layer's ('volm'), the Linux edition's own ---
// The Real Tone Cable's level is its own control (put back at each start of it); another input's, the shared level
// rule as a gain of the layer's. wa_com.c keeps the mute.
int wa_host_input_levels(void) { return 1; }
float wa_host_level_get(const wa_endpoint *ep) {
  AudioObjectPropertyAddress a = {kAudioDevicePropertyVolumeScalar, kAudioObjectPropertyScopeInput, 0};
  float level = 1.f;
  UInt32 sz = sizeof level;
  return rs_audio_hal_get(ep->dev, &a, 0, NULL, &sz, &level) == noErr ? level : 1.f;
}
void wa_host_level_set(const wa_endpoint *ep, float level) {
  AudioObjectPropertyAddress a = {kAudioDevicePropertyVolumeScalar, kAudioObjectPropertyScopeInput, 0};
  rs_audio_hal_set(ep->dev, &a, 0, NULL, sizeof level, &level);
}

// --- the start ---
// The game is told nothing of its inputs' changes (WASAPI's device notifications are not answered); listening for
// them is what starts the layer's watch, which keeps a started input running when its device goes and comes back.
static OSStatus devices_changed(AudioObjectID obj, UInt32 n, const AudioObjectPropertyAddress *a, void *client) {
  (void)obj, (void)n, (void)a, (void)client;
  rs_audio_log("the inputs have changed");
  return noErr;
}

void lp_audio_use(void) {
  static int listening;
  dw_audio_output_cap = output_cap;
  dw_audio_output_started = output_started;
  dw_audio_before_render = requested;
  if (!listening++) {
    AudioObjectPropertyAddress a = {kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                    kAudioObjectPropertyElementMain};
    rs_audio_hal_listen(kAudioObjectSystemObject, &a, devices_changed, NULL, 1);
  }
}

static void setenv_default(const char *name, const char *value) {
  const char *v = getenv(name);
  if (!v || !*v) setenv(name, value, 1);
}

void lp_audio_init(const char *user_dir, const char *game_dir) {
  // The rs-rearmed home, as the Mac game's program finds it (linux/src/main.c): its guitar-input.ini is both
  // editions', as on the Mac
  char home[2048], path[2304];
  const char *e = getenv("RS_NATIVE_HOME"), *xdg = getenv("XDG_DATA_HOME"), *user = getenv("HOME");
  if (e && *e) snprintf(home, sizeof home, "%s", e);
  else if (xdg && *xdg == '/') snprintf(home, sizeof home, "%s/rs-rearmed", xdg);
  else snprintf(home, sizeof home, "%s/.local/share/rs-rearmed", user ? user : "");
  snprintf(path, sizeof path, "%s/guitar-input.ini", home);
  setenv_default("RS_AUDIO_INPUT_FILE", path);
  // Learn & Play's Rocksmith.ini: the game's own writes (win32_kfile.c's overlay), else the game's folder's
  struct stat st;
  path[0] = 0;
  if (user_dir && *user_dir) snprintf(path, sizeof path, "%s/game/Rocksmith.ini", user_dir);
  if ((!path[0] || stat(path, &st) != 0) && game_dir && *game_dir) snprintf(path, sizeof path, "%s/Rocksmith.ini", game_dir);
  if (path[0]) rsl_audio_exclusive_ini(path);
  const char *audio = getenv("RS_AUDIO");  // RS_AUDIO=silent: the game's sound asked for and dropped
  if (!(audio && !strcmp(audio, "silent"))) rsl_audio_choose();
  lp_audio_use();
}
