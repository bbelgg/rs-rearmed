// The game's sound to PulseAudio: the backend of the Darwin layer's audio graph (linux/darwin/dw_audio.c), a module
// of its own (libRSAudioPulse.so, linked to libpulse alone: rsl_audio.h), for a desktop that runs PulseAudio and not
// PipeWire. Every card stays shared, with more delay than PipeWire's or JACK's: what PulseAudio's buffers hold.
//
// One connection to the server for the program, on a thread of PulseAudio's (its threaded main loop), made
// real-time as it first serves a stream. The game's sound is a playback stream, stereo 32-bit float at the graph's
// rate, which PulseAudio is to ask for in steps of 128 frames (start); the game is asked in buffers of its own size,
// so the frames between the two wait in a small queue, and its sound engine renders each when asked, as PulseAudio
// can ask for several at once (on_write). An input is a record stream on a source (its monitors left out: they are
// the outputs' own sound), whose fragments are handed to the game in its buffers' size, the game's queue keeping room
// for two (capture_start). The inputs are named as their ALSA cards are; the level of one is its card's capture
// control, through ALSA.
#define _GNU_SOURCE
#include <pulse/pulseaudio.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "rsl_audio.h"

extern _Atomic int64_t rs_audio_input_arrived_ns;  // for the input queue's report (overrides/src/audio_in.c)
extern _Atomic uint32_t rs_audio_input_burst_frames;  // the largest piece of input handed over at once (the same)

// --- the connection ---
static pa_threaded_mainloop *g_loop;
static pa_context *g_ctx;
static atomic_uint g_changes;
static _Thread_local int t_realtime_asked;

static void signal_loop(void) { pa_threaded_mainloop_signal(g_loop, 0); }
static void context_state(pa_context *c, void *u) {
  (void)c, (void)u;
  signal_loop();
}
static void subscribed(pa_context *c, pa_subscription_event_type_t t, uint32_t index, void *u) {
  (void)c, (void)index, (void)u;
  pa_subscription_event_type_t kind = t & PA_SUBSCRIPTION_EVENT_TYPE_MASK;
  if (kind == PA_SUBSCRIPTION_EVENT_NEW || kind == PA_SUBSCRIPTION_EVENT_REMOVE) atomic_fetch_add(&g_changes, 1);
}

// The thread serving the streams real-time, once (it is PulseAudio's own, and serves them all)
static void realtime_once(void) {
  if (t_realtime_asked) return;
  t_realtime_asked = 1;
  int r = rsl_audio_realtime();
  fprintf(stderr, "[audio] PulseAudio's stream thread %s\n", r == 0 ? "real-time" : "not made real-time");
}

// The program's connection, made once: 1 when it is ready (the server answered within a second; never started)
static int connected(void) {
  static int state = -1;  // -1 not tried, 0 none, 1 ready
  if (state >= 0) return state;
  state = 0;
  g_loop = pa_threaded_mainloop_new();
  if (!g_loop || pa_threaded_mainloop_start(g_loop) < 0) return 0;
  pa_threaded_mainloop_lock(g_loop);
  pa_proplist *props = pa_proplist_new();
  pa_proplist_sets(props, PA_PROP_APPLICATION_NAME, "Rocksmith 2014");
  pa_proplist_sets(props, PA_PROP_APPLICATION_ID, "rs-rearmed");
  pa_proplist_sets(props, PA_PROP_MEDIA_ROLE, "game");
  g_ctx = pa_context_new_with_proplist(pa_threaded_mainloop_get_api(g_loop), "Rocksmith 2014", props);
  pa_proplist_free(props);
  if (g_ctx) {
    pa_context_set_state_callback(g_ctx, context_state, NULL);
    if (pa_context_connect(g_ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) >= 0) {
      struct timespec start, now;
      clock_gettime(CLOCK_MONOTONIC, &start);
      for (;;) {
        pa_context_state_t s = pa_context_get_state(g_ctx);
        if (s == PA_CONTEXT_READY) {
          state = 1;
          break;
        }
        if (!PA_CONTEXT_IS_GOOD(s)) break;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec - start.tv_sec >= 2) break;
        pa_threaded_mainloop_unlock(g_loop);
        usleep(10000);
        pa_threaded_mainloop_lock(g_loop);
      }
    }
  }
  if (state) {
    pa_context_set_subscribe_callback(g_ctx, subscribed, NULL);
    pa_operation *o = pa_context_subscribe(g_ctx, PA_SUBSCRIPTION_MASK_SOURCE | PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_CARD,
                                           NULL, NULL);
    if (o) pa_operation_unref(o);
  } else if (g_ctx) {
    pa_context_disconnect(g_ctx);
    pa_context_unref(g_ctx);
    g_ctx = NULL;
  }
  pa_threaded_mainloop_unlock(g_loop);
  if (!state) {
    pa_threaded_mainloop_stop(g_loop);
    pa_threaded_mainloop_free(g_loop);
    g_loop = NULL;
  }
  return state;
}

// An operation waited for, the main loop's lock held: the callbacks signal; a connection gone ends the wait
static void wait_for(pa_operation *o) {
  if (!o) return;
  while (pa_operation_get_state(o) == PA_OPERATION_RUNNING && PA_CONTEXT_IS_GOOD(pa_context_get_state(g_ctx)))
    pa_threaded_mainloop_wait(g_loop);
  pa_operation_unref(o);
}

// A stream connected, the lock held: 1 when ready
static void stream_state(pa_stream *s, void *u) {
  (void)s, (void)u;
  signal_loop();
}
static int wait_ready(pa_stream *s) {
  for (;;) {
    pa_stream_state_t st = pa_stream_get_state(s);
    if (st == PA_STREAM_READY) return 1;
    if (!PA_STREAM_IS_GOOD(st)) return 0;
    pa_threaded_mainloop_wait(g_loop);
  }
}

// --- the sound out ---
static struct {
  pa_stream *stream;
  dw_audio_render render;
  void *ctx;
  uint32_t frames;  // the game's buffer
  float left[8192], right[8192], both[2 * 4096];
  uint32_t have;     // frames waiting in the queue
  uint32_t step;     // what the server is to ask for at a time
  unsigned asks;     // the server's requests so far
  uint32_t lo, hi;   // the least and the most it asked for in its requests 51 to 400, when it has settled
  unsigned odd;      // those of them of another size
  unsigned long dry; // the server found the stream empty
} g;

// The server ran out of the game's sound: a gap in it
static void on_underflow(pa_stream *s, void *u) {
  (void)s, (void)u;
  unsigned long n = ++g.dry;
  if (n <= 5 || n % 100 == 0) fprintf(stderr, "[audio] PulseAudio's output ran dry (%lu so far)\n", n);
}

// The server asks for NBYTES. The log has what it asks for once it has settled (its first request fills the whole
// buffer): requests 51 to 400, about a second, their least and most and those of another size than the step asked
// for, which can have the game asked for two buffers in a row (start).
//
// PulseAudio's own server can go on to ask for more at a time for the rest of a start, up to 448 to 640 frames on a
// Linux Mint PC (most often after its output had run dry, at the main menu or in Learn a Song's list; about 384 every
// 8 ms in one start): the game is then asked for several buffers in a row, more than its ring holds at LatencyBuffer
// 1, and its engine renders each when asked (dw_audio_render_when_asked). Without that, about one call in three found
// the ring empty.
static void on_write(pa_stream *s, size_t nbytes, void *u) {
  (void)u;
  realtime_once();
  uint32_t asked = (uint32_t)(nbytes / (2 * sizeof(float)));
  if (++g.asks > 50 && g.asks <= 400) {
    if (!g.lo || asked < g.lo) g.lo = asked;
    if (asked > g.hi) g.hi = asked;
    g.odd += asked != g.step;
    if (g.asks == 400)
      fprintf(stderr, "[audio] PulseAudio asks for %u to %u frames at a time (its requests 51 to 400, %u of them not "
              "%u); the game is asked for %u\n", g.lo, g.hi, g.odd, g.step, g.frames);
  }
  while (nbytes >= 2 * sizeof(float)) {
    uint32_t want = (uint32_t)(nbytes / (2 * sizeof(float)));
    if (want > 4096) want = 4096;
    while (g.have < want) {  // the game, a buffer of its own size at a time
      g.render(g.ctx, g.left + g.have, g.right + g.have, g.frames);
      g.have += g.frames;
    }
    for (uint32_t i = 0; i < want; i++) g.both[2 * i] = g.left[i], g.both[2 * i + 1] = g.right[i];
    g.have -= want;
    memmove(g.left, g.left + want, g.have * sizeof(float));
    memmove(g.right, g.right + want, g.have * sizeof(float));
    if (pa_stream_write(s, g.both, want * 2 * sizeof(float), NULL, 0, PA_SEEK_RELATIVE) < 0) break;
    nbytes -= want * 2 * sizeof(float);
  }
}

static int start(double rate, uint32_t frames, dw_audio_render render, void *ctx) {
  if (frames < 16 || frames > 4096 || !connected()) return -1;
  pa_sample_spec spec = {PA_SAMPLE_FLOAT32LE, (uint32_t)rate, 2};
  pa_threaded_mainloop_lock(g_loop);  // (a stream before this one calls no more: stop)
  g.render = render, g.ctx = ctx, g.frames = frames, g.have = 0, g.asks = 0, g.lo = g.hi = 0, g.odd = 0, g.dry = 0;
  g.step = frames < 128 ? frames : 128;
  pa_proplist *props = pa_proplist_new();
  pa_proplist_sets(props, PA_PROP_MEDIA_ROLE, "game");
  pa_proplist_sets(props, "node.name", "rs-rearmed");  // (PipeWire's name for it, where it serves PulseAudio's clients)
  g.stream = pa_stream_new_with_proplist(g_ctx, "Rocksmith 2014", &spec, NULL, props);
  pa_proplist_free(props);
  int ok = 0;
  if (g.stream) {
    // The server is to ask for the game's sound 128 frames at a time (the game's buffer, where that is smaller), with
    // four such steps as the stream's latency. With PA_STREAM_ADJUST_LATENCY PulseAudio gives its sink (tlength - 2 x
    // minreq) / 2 of that and the stream the rest, here one step and three, and then asks for a step at a time: the
    // game is asked for one of its buffers at a time (at 256 frames, at every other request). (In some starts it gave
    // the stream more, 9.3 to 13.3 ms, and asked for 128 to 256 frames from the first second.) When it asks for a step,
    // the stream still holds half the latency (and the sink its share besides, where it asks for more), which is to be
    // a buffer of the game's at least, as its engine may take up to three quarters of one to render (before_render in
    // audio_glue.c): two of its buffers, where that is more than four steps (a buffer above 256 frames, as
    // RS_AUDIO_FRAMES can set from LatencyBuffer 3: at 384, 16 ms, 10.7 of it in the stream, the requests in the
    // first second 128 frames but for 3 of up to 256).
    // Measured on Linux Mint 21.3 (PulseAudio 15.99.1, an HDA card) with a client that plays silence: every request 128
    // frames, idle and with every thread of the CPU kept busy, and 8.5 ms by the stream's latency (with steps of 64: 64
    // frames idle, 64 to 96 busy). As before, with the game's buffer as the step and two of them as the latency, the
    // sink got its least (0.5 ms there) and the server asked in other sizes, 128 and 144 frames at 128, 256 to 272 at
    // 256. A request more than a buffer beyond what was left from the last has the game asked for two buffers in a row,
    // and at LatencyBuffer 1 (a ring of 256 frames, which the engine refills only once it is empty) the second can find
    // the ring empty. PipeWire's PulseAudio service asks in its graph's quantum, and keeps three steps in the stream
    // either way.
    uint32_t bytes = g.step * 2 * (uint32_t)sizeof(float);
    uint32_t latency = 4 * g.step > 2 * frames ? 4 * g.step : 2 * frames;
    pa_buffer_attr attr = {(uint32_t)-1, latency * 2 * (uint32_t)sizeof(float), (uint32_t)-1, bytes, (uint32_t)-1};
    pa_stream_set_state_callback(g.stream, stream_state, NULL);
    pa_stream_set_write_callback(g.stream, on_write, NULL);
    pa_stream_set_underflow_callback(g.stream, on_underflow, NULL);
    const char *to = getenv("RS_AUDIO_OUTPUT_NODE");  // (a sink by name, where it is not to be the default)
    ok = pa_stream_connect_playback(g.stream, to && *to ? to : NULL, &attr,
                                    PA_STREAM_ADJUST_LATENCY | PA_STREAM_AUTO_TIMING_UPDATE | PA_STREAM_INTERPOLATE_TIMING,
                                    NULL, NULL) >= 0 &&
         wait_ready(g.stream);
    if (ok) {
      const pa_buffer_attr *got = pa_stream_get_buffer_attr(g.stream);
      if (got)
        fprintf(stderr, "[audio] PulseAudio's output: %.1f ms of sound in its buffer, %.1f ms asked for at a time\n",
                1000.0 * got->tlength / (2 * sizeof(float)) / rate, 1000.0 * got->minreq / (2 * sizeof(float)) / rate);
    } else {
      pa_stream_disconnect(g.stream);
      pa_stream_unref(g.stream);
      g.stream = NULL;
    }
  }
  pa_threaded_mainloop_unlock(g_loop);
  if (!ok) fprintf(stderr, "[audio] no PulseAudio stream: the game runs without sound\n");
  return ok ? 0 : -1;
}

static void stop(void) {
  if (!g.stream) return;
  pa_threaded_mainloop_lock(g_loop);
  // (the stream goes on asking until the server has answered its end: no more for the game, whose next start is
  // another stream's)
  pa_stream_set_write_callback(g.stream, NULL, NULL);
  pa_stream_set_underflow_callback(g.stream, NULL, NULL);
  pa_stream_disconnect(g.stream);
  pa_stream_unref(g.stream);
  g.stream = NULL;
  pa_threaded_mainloop_unlock(g_loop);
}

// --- the inputs: PulseAudio's sources, its monitors left out ---
#define MAX_FOUND 48
static struct {
  dw_audio_input *list;
  int n, max;
  int sink_cards[MAX_FOUND], nsinks;  // the ALSA cards that have an output: an input of one is an interface's
} e;

static void on_sink(pa_context *c, const pa_sink_info *i, int eol, void *u) {
  (void)c, (void)u;
  if (eol) {
    signal_loop();
    return;
  }
  const char *card = pa_proplist_gets(i->proplist, "alsa.card");
  if (card && e.nsinks < MAX_FOUND) e.sink_cards[e.nsinks++] = atoi(card);
}

static void on_source(pa_context *c, const pa_source_info *i, int eol, void *u) {
  (void)c, (void)u;
  if (eol) {
    signal_loop();
    return;
  }
  if (i->monitor_of_sink != PA_INVALID_INDEX || e.n >= e.max) return;
  const char *only = getenv("RS_AUDIO_ONLY_INPUT");  // (the one input listed, by a part of its name)
  if (only && *only && !strstr(i->name, only)) return;
  dw_audio_input *in = &e.list[e.n];
  memset(in, 0, sizeof *in);
  const char *card = pa_proplist_gets(i->proplist, "alsa.card"), *name = pa_proplist_gets(i->proplist, "alsa.card_name");
  const char *longname = pa_proplist_gets(i->proplist, "alsa.long_card_name");
  const char *bus = pa_proplist_gets(i->proplist, "device.bus");
  const char *vid = pa_proplist_gets(i->proplist, "device.vendor.id"), *pid = pa_proplist_gets(i->proplist, "device.product.id");
  in->card = card ? atoi(card) : -1;
  unsigned vendor = vid ? (unsigned)strtoul(vid, NULL, 16) : 0, product = pid ? (unsigned)strtoul(pid, NULL, 16) : 0;
  rsl_proc_card pc;
  if (!name && rsl_audio_proc_card(i->description, &pc)) {  // (a source that does not say its card)
    name = pc.name, longname = pc.longname, in->card = pc.number;
    if (pc.vendor) vendor = pc.vendor, product = pc.product, bus = "usb";
  }
  snprintf(in->uid, sizeof in->uid, "%s", i->name);
  rsl_audio_name_input(in, name ? name : i->description, longname, vendor, product);
  in->channels = i->sample_spec.channels;
  if (in->channels < 1) in->channels = 1;
  if (in->channels > DW_AUDIO_MAX_CHANNELS) in->channels = DW_AUDIO_MAX_CHANNELS;
  in->usb = bus && !strcmp(bus, "usb");
  e.n++;
}

static int inputs(dw_audio_input *list, int max) {
  if (!connected()) return 0;
  memset(&e, 0, sizeof e);
  e.list = list, e.max = max;
  pa_threaded_mainloop_lock(g_loop);
  wait_for(pa_context_get_sink_info_list(g_ctx, on_sink, NULL));
  wait_for(pa_context_get_source_info_list(g_ctx, on_source, NULL));
  pa_threaded_mainloop_unlock(g_loop);
  for (int i = 0; i < e.n; i++)
    for (int k = 0; k < e.nsinks; k++) list[i].outputs |= list[i].card >= 0 && e.sink_cards[k] == list[i].card;
  return e.n;
}

// --- an open input: a record stream on that source ---
struct capture {
  pa_stream *stream;
  dw_audio_capture capture;
  void *ctx;
  uint32_t frames, channels, have, told;
  float queue[8192 * DW_AUDIO_MAX_CHANNELS];
};

static void on_read(pa_stream *s, size_t nbytes, void *u) {
  (void)nbytes;
  struct capture *c = u;
  realtime_once();
  const void *data;
  size_t got;
  while (pa_stream_readable_size(s) > 0 && pa_stream_peek(s, &data, &got) >= 0 && got) {
    uint32_t n = (uint32_t)(got / (c->channels * sizeof(float)));
    if (n > atomic_load_explicit(&rs_audio_input_burst_frames, memory_order_relaxed))
      atomic_store_explicit(&rs_audio_input_burst_frames, n, memory_order_relaxed);
    if (!c->told && data) {
      c->told = 1;
      fprintf(stderr, "[audio] PulseAudio gives the input %u frames at a time (%.1f ms); the game is given %u\n", n,
              1000.0 * n / 48000.0, c->frames);
    }
    const float *in = data;  // (NULL: a hole in the stream, of silence)
    while (n) {
      uint32_t room = 8192 - c->have, take = n < room ? n : room;
      if (in) memcpy(c->queue + (size_t)c->have * c->channels, in, (size_t)take * c->channels * sizeof(float));
      else memset(c->queue + (size_t)c->have * c->channels, 0, (size_t)take * c->channels * sizeof(float));
      c->have += take, n -= take;
      if (in) in += (size_t)take * c->channels;
      uint32_t done = 0;
      while (c->have - done >= c->frames) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        atomic_store_explicit(&rs_audio_input_arrived_ns, (int64_t)now.tv_sec * 1000000000 + now.tv_nsec, memory_order_relaxed);
        c->capture(c->ctx, c->queue + (size_t)done * c->channels, c->frames);
        done += c->frames;
      }
      c->have -= done;
      memmove(c->queue, c->queue + (size_t)done * c->channels, (size_t)c->have * c->channels * sizeof(float));
      if (!take) break;
    }
    pa_stream_drop(s);
  }
}

static void *capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx) {
  if (frames < 16 || frames > 4096 || !connected()) return NULL;
  struct capture *c = calloc(1, sizeof *c);
  if (!c) return NULL;
  c->capture = capture, c->ctx = ctx, c->frames = frames, c->channels = (uint32_t)input->channels;
  pa_sample_spec spec = {PA_SAMPLE_FLOAT32LE, (uint32_t)rate, (uint8_t)c->channels};
  // A layout for any number of channels: PulseAudio's own goes up to eight, and a stream of more without one (an
  // interface of twelve) is refused. The rest are aux channels; the stream takes the source's by their number anyway.
  pa_channel_map map;
  pa_channel_map_init_extend(&map, (unsigned)c->channels, PA_CHANNEL_MAP_DEFAULT);
  pa_threaded_mainloop_lock(g_loop);
  pa_proplist *props = pa_proplist_new();
  pa_proplist_sets(props, PA_PROP_MEDIA_ROLE, "game");
  pa_proplist_sets(props, "node.name", "rs-rearmed-input");
  c->stream = pa_stream_new_with_proplist(g_ctx, "Rocksmith 2014 guitar input", &spec, &map, props);
  pa_proplist_free(props);
  int ok = 0;
  if (c->stream) {
    pa_buffer_attr attr = {(uint32_t)-1, (uint32_t)-1, (uint32_t)-1, (uint32_t)-1,
                           frames * c->channels * (uint32_t)sizeof(float)};  // fragments of the game's buffer
    pa_stream_set_state_callback(c->stream, stream_state, NULL);
    pa_stream_set_read_callback(c->stream, on_read, c);
    // (the source's channels as they are, never remixed; its device pulled out, the input ends: it is not another's)
    ok = pa_stream_connect_record(c->stream, input->uid, &attr,
                                  PA_STREAM_ADJUST_LATENCY | PA_STREAM_DONT_MOVE | PA_STREAM_NO_REMIX_CHANNELS) >= 0 &&
         wait_ready(c->stream);
    // Two of the game's buffers as the input's burst at the least, so that the queue keeps a slot more beside its spare
    // (audio_in.c). The server times the input's fragments and the output's requests apart, and where it asks for
    // several of the output's buffers at once the engine reads the queue as often in a row. On a Linux Mint PC, without
    // the slot, a start asked for 128 frames at a time throughout and the queue trimmed and ran empty by turns 5,400
    // and 5,000 times or more in two minutes, and in one that went on to ask for more at a time it did so about 60
    // times a second; with the slot, seven of nine starts trimmed 2 to 53 times and ran empty 1 to 31, and two whose
    // output had run dry trimmed about 12 and 43 times a second and ran empty about 9 and 26. The sound read is then
    // older, 3 to 6 ms on average where it was 2 to 4. (Under the lock, as on_read raises it too.)
    if (ok && 2 * frames > atomic_load_explicit(&rs_audio_input_burst_frames, memory_order_relaxed))
      atomic_store_explicit(&rs_audio_input_burst_frames, 2 * frames, memory_order_relaxed);
    if (!ok) {
      pa_stream_disconnect(c->stream);
      pa_stream_unref(c->stream);
    }
  }
  pa_threaded_mainloop_unlock(g_loop);
  if (!ok) {
    free(c);
    return NULL;
  }
  return c;
}

static void capture_stop(void *handle) {
  struct capture *c = handle;
  pa_threaded_mainloop_lock(g_loop);
  pa_stream_set_read_callback(c->stream, NULL, NULL);
  pa_stream_disconnect(c->stream);
  pa_stream_unref(c->stream);
  pa_threaded_mainloop_unlock(g_loop);
  free(c);
}

static int level_get(const dw_audio_input *input, float *level) { return rsl_alsa_level_get(input->card, level); }
static int level_set(const dw_audio_input *input, float level) { return rsl_alsa_level_set(input->card, level); }
static unsigned changes(void) { return connected() ? atomic_load(&g_changes) : 0; }
static int realtime(void) { return rsl_audio_realtime(); }

static const dw_audio_backend k_backend = {"PulseAudio", start,     stop,    inputs,   capture_start, capture_stop,
                                           level_get,    level_set, changes, realtime, 1};  // render when asked

__attribute__((visibility("default"))) int rs_audio_module_running(void) { return connected(); }
__attribute__((visibility("default"))) const dw_audio_backend *rs_audio_module_backend(void) { return &k_backend; }
