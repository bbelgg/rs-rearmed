// The game's sound to PipeWire: the backend of the Darwin layer's audio graph (linux/darwin/dw_audio.c), a module
// of its own (libRSAudioPipeWire.so, linked to PipeWire's library: rsl_audio.h), which audio_select.c loads.
//
// One playback stream, stereo 32-bit float at the graph's rate, asking for the graph's buffer (256 frames at
// 48,000 Hz: 5.3 ms) as its latency; PipeWire gives what the rest of its graph allows. Its process callback runs on
// PipeWire's real-time thread and wants a count of frames of its own choosing, while the game is asked in buffers
// of its own size, as CoreAudio asks it: the frames between the two wait in a small queue.
//
// The inputs are PipeWire's capture devices: listed for the game by their cards' names, and opened as capture
// streams that feed the game's input procedure.
#define _GNU_SOURCE
#include <pipewire/pipewire.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <spa/param/audio/format-utils.h>
#include <stdatomic.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "rsl_audio.h"

static struct {
  struct pw_thread_loop *loop;
  struct pw_stream *stream;
  struct spa_hook listener;
  dw_audio_render render;
  void *ctx;
  uint32_t frames;       // the game's buffer
  float left[8192], right[8192];
  uint32_t have;         // frames waiting in the queue
  int told;
} g;

// PipeWire's time of a stream, as its callback runs: the moment its cycle began, and how far off the device is
static struct pw_time time_of(struct pw_stream *stream) {
  struct pw_time t;
  memset(&t, 0, sizeof t);
#if PW_CHECK_VERSION(0, 3, 50)  // the call with the size is 0.3.50's (Ubuntu 22.04, the AppImage's, has 0.3.48)
  pw_stream_get_time_n(stream, &t, sizeof t);
#else
  pw_stream_get_time(stream, &t);
#endif
  return t;
}

// The output's cycles (buffer_delay): the frames of one, when the last began, and its delay to the device in frames; when
// the inputs' last began, and the buffer of an input; and the last cycle both had. Streams on one clock have their cycles'
// beginnings alike to the nanosecond, and either's callback may come first in one.
static struct {
  _Atomic uint32_t frames, input_frames;
  _Atomic int64_t began, delay, input_began, shared;
} g_cycle;

static struct pw_time cycle_of(struct pw_stream *stream, _Atomic int64_t *began, _Atomic int64_t *other) {
  struct pw_time t = time_of(stream);
  atomic_store(began, t.now);
  if (t.now && atomic_load(other) == t.now) atomic_store(&g_cycle.shared, t.now);
  return t;
}

// The frames PipeWire asks for in this call: pw_buffer's `requested`, which PipeWire has from 0.3.50. The packaged
// build is made with the headers of an older one (install/Containerfile), so the field is read by its place, after
// `size`, and only where the library that runs is new enough to have it: 0 otherwise, a buffer's whole room.
static uint64_t requested_of(const struct pw_buffer *b) {
  static int has = -1;
  if (has < 0) {
    int major = 0, minor = 0, micro = 0;
    sscanf(pw_get_library_version(), "%d.%d.%d", &major, &minor, &micro);
    has = major > 0 || minor > 3 || (minor == 3 && micro >= 50);
  }
  const struct {
    struct spa_buffer *buffer;
    void *user_data;
    uint64_t size, requested;
  } *newer = (const void *)b;
  return has ? newer->requested : 0;
}

extern _Atomic int64_t rs_audio_input_arrived_ns;  // for the input queue's report (overrides/src/audio_in.c)
extern _Atomic uint32_t rs_audio_input_burst_frames;  // the largest piece of input handed over at once (the same)
extern _Atomic int rs_audio_input_burst_in_step;      // and that it comes in step with the engine's reads (the same)

// RS_AUDIO_EDGE_TRACE=1: once a second, where the output's callback falls against the input's in PipeWire's cycle (the
// time since the input last came) and how long PipeWire says the sound just handed it takes to reach the device
static void trace_output(void) {
  static int on = -1;
  static int64_t last;
  if (on < 0) on = getenv("RS_AUDIO_EDGE_TRACE") && *getenv("RS_AUDIO_EDGE_TRACE") == '1';
  if (!on) return;
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  int64_t t = (int64_t)now.tv_sec * 1000000000 + now.tv_nsec;
  if (t - last < 1000000000) return;
  last = t;
  int64_t in = atomic_load_explicit(&rs_audio_input_arrived_ns, memory_order_relaxed);
  struct pw_time pt = time_of(g.stream);
  unsigned long long buffered = 0;
#if PW_CHECK_VERSION(0, 3, 50)
  buffered = pt.buffered;
#endif
  double delay_ms = pt.rate.denom ? 1000.0 * (double)pt.delay * pt.rate.num / pt.rate.denom : -1;
  fprintf(stderr, "[audio] cycle: the output's callback %.2f ms after the input's; PipeWire's delay to the device %.2f ms "
          "(%lld at %u/%u), queued %llu, buffered %llu\n", in ? (double)(t - in) / 1e6 : -1.0, delay_ms, (long long)pt.delay,
          pt.rate.num, pt.rate.denom, (unsigned long long)pt.queued, buffered);
}

static void on_process(void *data) {
  (void)data;
  trace_output();
  struct pw_buffer *b = pw_stream_dequeue_buffer(g.stream);
  if (!b) return;
  struct spa_data *d = &b->buffer->datas[0];
  float *out = d->data;
  if (!out) {
    pw_stream_queue_buffer(g.stream, b);
    return;
  }
  uint32_t want = d->maxsize / (2 * sizeof(float));
  uint64_t requested = requested_of(b);
  if (requested && requested < want) want = (uint32_t)requested;
  if (want > 4096) want = 4096;
  struct pw_time t = cycle_of(g.stream, &g_cycle.began, &g_cycle.input_began);
  atomic_store_explicit(&g_cycle.frames, want, memory_order_relaxed);
  atomic_store_explicit(&g_cycle.delay, t.rate.denom ? t.delay * t.rate.num * 48000 / t.rate.denom : 0, memory_order_relaxed);
  if (!g.told) {
    g.told = 1;
    fprintf(stderr, "[audio] PipeWire asks for %u frames at a time (%.1f ms); the game is asked for %u\n", want,
            1000.0 * want / 48000.0, g.frames);
  }
  while (g.have < want) {  // the game, a buffer of its own size at a time
    g.render(g.ctx, g.left + g.have, g.right + g.have, g.frames);
    g.have += g.frames;
  }
  for (uint32_t i = 0; i < want; i++) out[2 * i] = g.left[i], out[2 * i + 1] = g.right[i];
  g.have -= want;
  memmove(g.left, g.left + want, g.have * sizeof(float));
  memmove(g.right, g.right + want, g.have * sizeof(float));
  d->chunk->offset = 0;
  d->chunk->stride = 2 * sizeof(float);
  d->chunk->size = want * 2 * sizeof(float);
  pw_stream_queue_buffer(g.stream, b);
}

static const struct pw_stream_events k_events = {PW_VERSION_STREAM_EVENTS, .process = on_process};

static int start(double rate, uint32_t frames, dw_audio_render render, void *ctx) {
  if (frames < 16 || frames > 4096) return -1;
  pw_init(NULL, NULL);
  g.render = render, g.ctx = ctx, g.frames = frames, g.have = 0, g.told = 0;
  g.loop = pw_thread_loop_new("rs-audio", NULL);
  if (!g.loop) return -1;
  char latency[32], hz[16];
  snprintf(latency, sizeof latency, "%u/%u", frames, (unsigned)rate);
  snprintf(hz, sizeof hz, "1/%u", (unsigned)rate);
  struct pw_properties *props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Game",
                                                  PW_KEY_APP_NAME, "Rocksmith 2014", PW_KEY_NODE_NAME, "rs-rearmed",
                                                  PW_KEY_NODE_LATENCY, latency, PW_KEY_NODE_RATE, hz, NULL);
  // RS_AUDIO_OUTPUT_NODE: the output's node by name, where it is not to be the desktop's default (latency_test.py's
  // made-up output; PipeWire's own PIPEWIRE_NODE would send the inputs' streams there as well)
  const char *to = getenv("RS_AUDIO_OUTPUT_NODE");
  if (to && *to) pw_properties_set(props, PW_KEY_TARGET_OBJECT, to);
  g.stream = pw_stream_new_simple(pw_thread_loop_get_loop(g.loop), "Rocksmith 2014", props, &k_events, NULL);
  if (!g.stream) {
    pw_thread_loop_destroy(g.loop);
    g.loop = NULL;
    return -1;
  }
  uint8_t buffer[1024];
  struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
  const struct spa_pod *params[1];
  params[0] = spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat,
                                         &SPA_AUDIO_INFO_RAW_INIT(.format = SPA_AUDIO_FORMAT_F32, .channels = 2, .rate = (uint32_t)rate));
  if (pw_stream_connect(g.stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                        PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS, params, 1) < 0 ||
      pw_thread_loop_start(g.loop) < 0) {
    fprintf(stderr, "[audio] no PipeWire stream: the game runs without sound\n");
    pw_stream_destroy(g.stream);
    pw_thread_loop_destroy(g.loop);
    g.stream = NULL, g.loop = NULL;
    return -1;
  }
  return 0;
}

static void stop(void) {
  if (!g.loop) return;
  pw_thread_loop_stop(g.loop);
  pw_stream_destroy(g.stream);
  pw_thread_loop_destroy(g.loop);
  g.stream = NULL, g.loop = NULL;
}

// --- the inputs: PipeWire's capture devices ---
// Asked each time the game lists its devices: a short connection of its own that reads the registry's nodes of
// class Audio/Source with their properties. An ALSA device is named as its card is ("Rocksmith USB Guitar
// Adapter": the name the game knows the cable by), its maker is what the card's long name has in front of that
// ("Hercules"), and its model is the name with the USB ids, as CoreAudio's model identifier is.
//
// It never waits long: PipeWire has ASK_LIMIT to answer each round, and an error on the connection ends it; the
// game then has the inputs that had answered (a Steam Deck kept the game on its white screen, waiting for good).
#define MAX_FOUND 48  // sources and sinks
#define ASK_LIMIT 2   // seconds
static struct {
  struct pw_main_loop *loop;
  int failed, timed_out;  // the connection's error; a round PipeWire did not finish in time
  struct pw_core *core;
  struct pw_registry *registry;
  int pending;
  struct {
    struct pw_proxy *proxy;
    struct spa_hook listener;
    dw_audio_input input;
    int have;
  } nodes[MAX_FOUND];
  int n;
  int sink_cards[MAX_FOUND], nsinks;  // the ALSA cards that have an output: an input of one is an interface's
} e;

static void copy(char *to, size_t n, const char *from) { snprintf(to, n, "%s", from ? from : ""); }

static void node_info(void *data, const struct pw_node_info *info) {
  int i = (int)(intptr_t)data;
  if (!info || !info->props || e.nodes[i].have) return;
  const struct spa_dict *p = info->props;
  const char *cls = spa_dict_lookup(p, "media.class"), *uid = spa_dict_lookup(p, "node.name");
  if (cls && !strcmp(cls, "Audio/Sink")) {
    const char *card = spa_dict_lookup(p, "api.alsa.pcm.card");
    if (card && e.nsinks < MAX_FOUND) e.sink_cards[e.nsinks++] = atoi(card);
    e.nodes[i].have = -1;  // (heard, and no input)
    return;
  }
  if (!cls || strcmp(cls, "Audio/Source") || !uid) return;
  // RS_AUDIO_ONLY_INPUT: the one input listed, by a part of its node's name (latency_test.py's made-up input)
  const char *only = getenv("RS_AUDIO_ONLY_INPUT");
  if (only && *only && !strstr(uid, only)) return;
  dw_audio_input *in = &e.nodes[i].input;
  const char *card = spa_dict_lookup(p, "api.alsa.card.name"), *nick = spa_dict_lookup(p, "node.nick");
  if (!card) card = spa_dict_lookup(p, "alsa.card_name");
  const char *description = spa_dict_lookup(p, "node.description");
  const char *name = card ? card : nick ? nick : description;
  const char *longname = spa_dict_lookup(p, "alsa.long_card_name"), *ids = spa_dict_lookup(p, "alsa.components");
  const char *channels = spa_dict_lookup(p, "audio.channels"), *bus = spa_dict_lookup(p, "device.bus");
  const char *alsa_card = spa_dict_lookup(p, "api.alsa.pcm.card");
  if (!alsa_card) alsa_card = spa_dict_lookup(p, "alsa.card");
  in->card = alsa_card ? atoi(alsa_card) : -1;
  const char *alsa_device = spa_dict_lookup(p, "api.alsa.pcm.device");
  if (!alsa_device) alsa_device = spa_dict_lookup(p, "alsa.device");
  in->device = alsa_device ? atoi(alsa_device) : 0;
  // A node that does not say which card it is of (SteamOS's loopback devices): the card its description names
  rsl_proc_card pc;
  int from_proc = !card && rsl_audio_proc_card(description ? description : nick, &pc);
  if (from_proc) {
    name = pc.name, longname = pc.longname, in->card = pc.number;
    if (pc.vendor && !bus) bus = "usb";
  }
  copy(in->uid, sizeof in->uid, uid);
  unsigned vendor = 0, product = 0;
  const char *vid = spa_dict_lookup(p, "device.vendor.id"), *pid = spa_dict_lookup(p, "device.product.id");
  if (ids && sscanf(ids, "USB%4x:%4x", &vendor, &product) == 2) {
  } else if (vid && pid) {
    vendor = (unsigned)strtoul(vid, NULL, 0), product = (unsigned)strtoul(pid, NULL, 0);
  } else if (from_proc && pc.vendor) {
    vendor = pc.vendor, product = pc.product;
  }
  rsl_audio_name_input(in, name, longname, vendor, product);
  in->channels = channels ? atoi(channels) : 1;
  if (in->channels < 1) in->channels = 1;
  if (in->channels > DW_AUDIO_MAX_CHANNELS) in->channels = DW_AUDIO_MAX_CHANNELS;
  in->usb = bus && !strcmp(bus, "usb");
  e.nodes[i].have = 1;
}

static const struct pw_node_events k_node_events = {PW_VERSION_NODE_EVENTS, .info = node_info};

static void registry_global(void *data, uint32_t id, uint32_t permissions, const char *type, uint32_t version, const struct spa_dict *props) {
  (void)data, (void)permissions, (void)version;
  if (strcmp(type, PW_TYPE_INTERFACE_Node) || e.n == MAX_FOUND) return;
  const char *cls = props ? spa_dict_lookup(props, "media.class") : NULL;
  if (!cls || (strcmp(cls, "Audio/Source") && strcmp(cls, "Audio/Sink"))) return;
  int i = e.n++;
  e.nodes[i].have = 0;
  e.nodes[i].proxy = pw_registry_bind(e.registry, id, type, PW_VERSION_NODE, 0);
  if (e.nodes[i].proxy) pw_proxy_add_object_listener(e.nodes[i].proxy, &e.nodes[i].listener, &k_node_events, (void *)(intptr_t)i);
}

static const struct pw_registry_events k_registry_events = {PW_VERSION_REGISTRY_EVENTS, .global = registry_global};

static void core_done(void *data, uint32_t id, int seq) {
  (void)data;
  if (id == PW_ID_CORE && seq == e.pending) pw_main_loop_quit(e.loop);
}

// An error on the connection itself ends the listing (one on a node's proxy is that node's alone)
static void core_error(void *data, uint32_t id, int seq, int res, const char *message) {
  (void)data, (void)seq;
  if (id != PW_ID_CORE) return;
  fprintf(stderr, "[audio] PipeWire: the connection failed while listing the inputs: %s (%d)\n", message ? message : "", res);
  e.failed = 1;
  pw_main_loop_quit(e.loop);
}

static const struct pw_core_events k_core_events = {PW_VERSION_CORE_EVENTS, .done = core_done, .error = core_error};

static void timed_out(void *data, uint64_t expirations) {
  (void)data, (void)expirations;
  e.timed_out = 1;
  pw_main_loop_quit(e.loop);
}

static int inputs(dw_audio_input *list, int max) {
  pw_init(NULL, NULL);
  memset(&e, 0, sizeof e);
  e.loop = pw_main_loop_new(NULL);
  struct pw_context *context = e.loop ? pw_context_new(pw_main_loop_get_loop(e.loop), NULL, 0) : NULL;
  e.core = context ? pw_context_connect(context, NULL, 0) : NULL;
  int n = 0;
  if (e.core) {
    struct spa_hook core_listener, registry_listener;
    pw_core_add_listener(e.core, &core_listener, &k_core_events, NULL);
    e.registry = pw_core_get_registry(e.core, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(e.registry, &registry_listener, &k_registry_events, NULL);
    struct pw_loop *loop = pw_main_loop_get_loop(e.loop);
    struct spa_source *timer = pw_loop_add_timer(loop, timed_out, NULL);
    for (int round = 0; round < 2 && !e.failed && !e.timed_out; round++) {  // the nodes, then what each says of itself
      struct timespec limit = {ASK_LIMIT, 0};
      if (timer) pw_loop_update_timer(loop, timer, &limit, NULL, false);
      e.pending = pw_core_sync(e.core, PW_ID_CORE, 0);
      pw_main_loop_run(e.loop);
      if (e.timed_out) {
        int silent = 0;
        for (int i = 0; i < e.n; i++) silent += !e.nodes[i].have;
        fprintf(stderr, "[audio] PipeWire did not finish answering in %d s (%s; %d audio nodes, %d of them silent): the "
                "inputs that answered are listed\n", ASK_LIMIT, round ? "each device's details" : "the list of devices",
                e.n, silent);
      }
    }
    if (timer) pw_loop_destroy_source(loop, timer);
    for (int i = 0; i < e.n; i++) {
      if (e.nodes[i].have > 0 && n < max) {
        list[n] = e.nodes[i].input;
        for (int k = 0; k < e.nsinks; k++) list[n].outputs |= list[n].card >= 0 && e.sink_cards[k] == list[n].card;
        n++;
      }
      if (e.nodes[i].proxy) pw_proxy_destroy(e.nodes[i].proxy);
    }
    pw_proxy_destroy((struct pw_proxy *)e.registry);
    pw_core_disconnect(e.core);
  }
  if (context) pw_context_destroy(context);
  if (e.loop) pw_main_loop_destroy(e.loop);
  return n;
}

// --- an open input: a capture stream on that node ---
// As for the sound out: PipeWire hands over what it has, in counts of its own, and the game's input procedure is
// called with buffers of the size the game set on the device, so the frames wait in a queue between.

struct capture {
  struct pw_thread_loop *loop;
  struct pw_stream *stream;
  dw_audio_capture capture;
  void *ctx;
  uint32_t frames, channels, have, told;
  atomic_int ended;  // its node gone (DONT_RECONNECT: the stream ends with it), or the stream failed
  float queue[8192 * DW_AUDIO_MAX_CHANNELS];
};

static void on_capture(void *data) {
  struct capture *c = data;
  struct pw_buffer *b = pw_stream_dequeue_buffer(c->stream);
  if (!b) return;
  struct spa_data *d = &b->buffer->datas[0];
  if (d->data && d->chunk->size) {
    const float *in = (const float *)((const uint8_t *)d->data + d->chunk->offset);
    uint32_t n = d->chunk->size / (c->channels * sizeof(float));
    atomic_store_explicit(&g_cycle.input_frames, c->frames, memory_order_relaxed);
    cycle_of(c->stream, &g_cycle.input_began, &g_cycle.began);
    // A quantum above the game's buffer (a Steam Deck's 256, the least it allows) comes as two slots or more at once,
    // as PulseAudio's fragments do, but in step with the engine's reads, as PipeWire's graph runs both: the input queue
    // then keeps room for such a piece, and none for one of two slots with the lean queue, whose wait takes it
    // (overrides/src/audio_in.c). The session's largest, as PulseAudio's; each capture has a thread of its own, so a
    // smaller piece on one is not to lower what another raised.
    uint32_t was = atomic_load_explicit(&rs_audio_input_burst_frames, memory_order_relaxed);
    if (n > was) {
      atomic_store_explicit(&rs_audio_input_burst_in_step, 1, memory_order_relaxed);
      while (n > was && !atomic_compare_exchange_weak_explicit(&rs_audio_input_burst_frames, &was, n,
                                                               memory_order_relaxed, memory_order_relaxed)) {
      }
    }
    if (!c->told) {
      c->told = 1;
      fprintf(stderr, "[audio] PipeWire gives the input %u frames at a time (%.1f ms); the game is given %u\n", n, 1000.0 * n / 48000.0, c->frames);
    }
    while (n) {
      uint32_t room = 8192 - c->have, take = n < room ? n : room;
      memcpy(c->queue + (size_t)c->have * c->channels, in, (size_t)take * c->channels * sizeof(float));
      c->have += take, in += (size_t)take * c->channels, n -= take;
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
  }
  pw_stream_queue_buffer(c->stream, b);
}

// A capture's stream unconnected once it was connected, or failed: ended on its own (capture_ended)
static void on_capture_state(void *data, enum pw_stream_state old, enum pw_stream_state state, const char *error) {
  struct capture *c = data;
  (void)error;
  if (state == PW_STREAM_STATE_ERROR || (state == PW_STREAM_STATE_UNCONNECTED && old != PW_STREAM_STATE_UNCONNECTED))
    atomic_store(&c->ended, 1);
}

static const struct pw_stream_events k_capture_events = {PW_VERSION_STREAM_EVENTS, .state_changed = on_capture_state,
                                                         .process = on_capture};

static void *capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx) {
  if (frames < 16 || frames > 4096) return NULL;
  pw_init(NULL, NULL);
  struct capture *c = calloc(1, sizeof *c);
  if (!c) return NULL;
  c->capture = capture, c->ctx = ctx, c->frames = frames, c->channels = (uint32_t)input->channels;
  c->loop = pw_thread_loop_new("rs-audio-in", NULL);
  char latency[32], hz[16];
  snprintf(latency, sizeof latency, "%u/%u", frames, (unsigned)rate);
  snprintf(hz, sizeof hz, "1/%u", (unsigned)rate);
  struct pw_properties *props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Game",
                                                  PW_KEY_APP_NAME, "Rocksmith 2014", PW_KEY_NODE_NAME, "rs-rearmed-input",
                                                  PW_KEY_TARGET_OBJECT, input->uid, PW_KEY_NODE_LATENCY, latency, PW_KEY_NODE_RATE, hz,
                                                  PW_KEY_STREAM_DONT_REMIX, "true",
                                                  // (its device pulled out, or not there when it starts: the input
                                                  // ends; it is not another's. "node.dont-fallback": WirePlumber 0.5
                                                  // otherwise links a stream whose device is not there to the default
                                                  // input, and keeps it there; 0.4 does neither)
                                                  PW_KEY_NODE_DONT_RECONNECT, "true", "node.dont-fallback", "true", NULL);
  c->stream = c->loop ? pw_stream_new_simple(pw_thread_loop_get_loop(c->loop), "Rocksmith 2014 guitar input", props, &k_capture_events, c) : NULL;
  uint8_t buffer[1024];
  struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
  const struct spa_pod *params[1];
  params[0] = spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat,
                                         &SPA_AUDIO_INFO_RAW_INIT(.format = SPA_AUDIO_FORMAT_F32, .channels = c->channels, .rate = (uint32_t)rate));
  if (!c->stream ||
      pw_stream_connect(c->stream, PW_DIRECTION_INPUT, PW_ID_ANY,
                        PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS, params, 1) < 0 ||
      pw_thread_loop_start(c->loop) < 0) {
    if (c->stream) pw_stream_destroy(c->stream);
    if (c->loop) pw_thread_loop_destroy(c->loop);
    free(c);
    return NULL;
  }
  return c;
}

static void capture_stop(void *handle) {
  struct capture *c = handle;
  pw_thread_loop_stop(c->loop);
  pw_stream_destroy(c->stream);
  pw_thread_loop_destroy(c->loop);
  free(c);
}

// The input's own level: its ALSA card's capture control (the program's: audio_alsa.c).
static int level_get(const dw_audio_input *input, float *level) { return rsl_alsa_level_get(input->card, level); }
static int level_set(const dw_audio_input *input, float level) { return rsl_alsa_level_set(input->card, level); }

// --- inputs that come and go ---
// A connection kept for the registry alone: every audio node that appears or goes raises a count, which the layer
// looks at while the game listens for changes of its device list (dw.h).
static struct {
  struct pw_thread_loop *loop;
  struct pw_context *context;
  struct pw_core *core;
  struct pw_registry *registry;
  struct spa_hook listener;
  uint32_t nodes[256];
  int n;
  atomic_uint count;
  int started;
} w;

static void watch_global(void *data, uint32_t id, uint32_t permissions, const char *type, uint32_t version, const struct spa_dict *props) {
  (void)data, (void)permissions, (void)version;
  if (strcmp(type, PW_TYPE_INTERFACE_Node)) return;
  const char *cls = props ? spa_dict_lookup(props, "media.class") : NULL;
  if (!cls || (strcmp(cls, "Audio/Source") && strcmp(cls, "Audio/Sink"))) return;
  if (w.n < (int)(sizeof w.nodes / sizeof *w.nodes)) w.nodes[w.n++] = id;
  atomic_fetch_add(&w.count, 1);
}

static void watch_global_remove(void *data, uint32_t id) {
  (void)data;
  for (int i = 0; i < w.n; i++)
    if (w.nodes[i] == id) {
      w.nodes[i] = w.nodes[--w.n];
      atomic_fetch_add(&w.count, 1);
      return;
    }
}

static const struct pw_registry_events k_watch_events = {PW_VERSION_REGISTRY_EVENTS, .global = watch_global, .global_remove = watch_global_remove};

static pthread_once_t g_watch_once = PTHREAD_ONCE_INIT;
static void watch_start(void) {
  pw_init(NULL, NULL);
  w.loop = pw_thread_loop_new("rs-audio-watch", NULL);
  w.context = w.loop ? pw_context_new(pw_thread_loop_get_loop(w.loop), NULL, 0) : NULL;
  w.core = w.context ? pw_context_connect(w.context, NULL, 0) : NULL;
  if (w.core) {
    w.registry = pw_core_get_registry(w.core, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(w.registry, &w.listener, &k_watch_events, NULL);
  }
  if (w.loop) pw_thread_loop_start(w.loop);
}

static unsigned changes(void) {
  pthread_once(&g_watch_once, watch_start);
  return atomic_load(&w.count);
}

static int realtime(void) { return rsl_audio_realtime(); }  // (the program's: audio_common.c)
static int capture_ended(void *handle) { return atomic_load(&((struct capture *)handle)->ended); }

// A device plays a piece a cycle after it was asked for; an output made of software may keep none, which its delay says. A
// cycle is as long as the smallest buffer asked for by those on one clock, the game's input too when it runs on the
// output's; or what another program or PipeWire itself keeps it at.
static uint32_t buffer_delay(uint32_t frames) {
  const uint32_t cycle = atomic_load(&g_cycle.frames);
  if (atomic_load(&g_cycle.delay) < cycle / 2) return 0;
  const int shared = atomic_load(&g_cycle.began) - atomic_load(&g_cycle.shared) < 1000000000;
  const uint32_t input = shared ? atomic_load(&g_cycle.input_frames) : 0;
  uint32_t ours = g.frames;
  if (input && ours > input) ours = input;
  if (input && frames > input) frames = input;
  if (!cycle || cycle == ours) return frames;
  return (cycle > ours) == (cycle > frames) ? cycle : frames;
}

static const dw_audio_backend k_backend = {"PipeWire", start,     stop,    inputs,   capture_start, capture_stop,
                                           level_get,  level_set, changes, realtime, 0,
                                           0,  // its graph runs the input and the output: handed as captured
                                           capture_ended, buffer_delay};

// --- the module ---
// PipeWire answers, and has sound: a node of audio (a desktop on PulseAudio may run PipeWire for its screen alone).
// Asked of its registry within RUNNING_LIMIT.
#define RUNNING_LIMIT 1  // second
static struct {
  struct pw_main_loop *loop;
  int pending, audio, done;
} r;

static void running_global(void *data, uint32_t id, uint32_t permissions, const char *type, uint32_t version,
                           const struct spa_dict *props) {
  (void)data, (void)id, (void)permissions, (void)version;
  const char *cls = props ? spa_dict_lookup(props, "media.class") : NULL;
  if (!strcmp(type, PW_TYPE_INTERFACE_Node) && cls && !strncmp(cls, "Audio/", 6)) r.audio++;
}
static const struct pw_registry_events k_running_events = {PW_VERSION_REGISTRY_EVENTS, .global = running_global};
static void running_done(void *data, uint32_t id, int seq) {
  (void)data;
  if (id == PW_ID_CORE && seq == r.pending) pw_main_loop_quit(r.loop);
}
static void running_error(void *data, uint32_t id, int seq, int res, const char *message) {
  (void)data, (void)seq, (void)res, (void)message;
  if (id == PW_ID_CORE) pw_main_loop_quit(r.loop);
}
static const struct pw_core_events k_running_core = {PW_VERSION_CORE_EVENTS, .done = running_done, .error = running_error};
static void running_timeout(void *data, uint64_t expirations) {
  (void)data, (void)expirations;
  pw_main_loop_quit(r.loop);
}

__attribute__((visibility("default"))) int rs_audio_module_running(void) {
  pw_init(NULL, NULL);
  memset(&r, 0, sizeof r);
  r.loop = pw_main_loop_new(NULL);
  struct pw_context *context = r.loop ? pw_context_new(pw_main_loop_get_loop(r.loop), NULL, 0) : NULL;
  struct pw_core *core = context ? pw_context_connect(context, NULL, 0) : NULL;
  if (core) {
    struct spa_hook core_listener, registry_listener;
    pw_core_add_listener(core, &core_listener, &k_running_core, NULL);
    struct pw_registry *registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(registry, &registry_listener, &k_running_events, NULL);
    struct pw_loop *loop = pw_main_loop_get_loop(r.loop);
    struct spa_source *timer = pw_loop_add_timer(loop, running_timeout, NULL);
    struct timespec limit = {RUNNING_LIMIT, 0};
    if (timer) pw_loop_update_timer(loop, timer, &limit, NULL, false);
    r.pending = pw_core_sync(core, PW_ID_CORE, 0);
    pw_main_loop_run(r.loop);
    if (timer) pw_loop_destroy_source(loop, timer);
    pw_proxy_destroy((struct pw_proxy *)registry);
    pw_core_disconnect(core);
  }
  if (context) pw_context_destroy(context);
  if (r.loop) pw_main_loop_destroy(r.loop);
  if (core && !r.audio) fprintf(stderr, "[audio] PipeWire answers, but has no sound devices (it runs for something else here)\n");
  return core && r.audio;
}

__attribute__((visibility("default"))) const dw_audio_backend *rs_audio_module_backend(void) { return &k_backend; }
