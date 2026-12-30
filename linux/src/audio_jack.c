// The game's sound to a JACK server: the backend of the Darwin layer's audio graph (linux/darwin/dw_audio.c), a module
// of its own (libRSAudioJack.so, linked to libjack alone: rsl_audio.h), for a system that runs JACK (jackd, JACK2)
// for its sound.
//
// One client, "Rocksmith 2014", made when the game's sound starts or an input opens, whichever is first. The game's
// sound is two output ports, connected to the system's first two playback ports (RS_AUDIO_OUTPUT_NODE: those whose
// names have that in them); JACK's process callback, on its real-time thread, wants its own buffer size, and the game
// is asked in buffers of its own size, so the frames between the two wait in a small queue. The server's rate must be
// the game's (48,000 Hz): another, and JACK is passed over for the next sound system, not played at the wrong pitch.
//
// The inputs are of two kinds:
// - JACK's physical capture ports, a device for each client they are of ("system", or what a bridge such as alsa_in
//   or zita-a2j names its card), with as many channels as it has ports; opened as input ports of the client,
//   connected from them.
// - The ALSA cards whose input JACK does not have (the Real Tone Cable, mostly: JACK holds one card), read through
//   ALSA beside it (the program's audio_exclusive.c), on their own clock.
#define _GNU_SOURCE
#include <jack/jack.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "rsl_audio.h"

extern _Atomic int64_t rs_audio_input_arrived_ns;  // for the input queue's report (overrides/src/audio_in.c)
#define GAME_RATE 48000
#define MAX_CAPTURES 8

// --- the client ---
struct capture;
static struct {
  jack_client_t *client;
  int active;
  jack_nframes_t period;
  atomic_uint changes;
  // the sound out
  jack_port_t *out[2];
  dw_audio_render render;
  void *ctx;
  uint32_t frames;  // the game's buffer
  atomic_int playing;
  float left[8192], right[8192];
  uint32_t have;
  // the open inputs of JACK's ports, read by the process callback
  struct capture *_Atomic captures[MAX_CAPTURES];
} g;

struct capture {
  int alsa;     // read through ALSA: ALSA's handle below
  void *alsa_handle;
  jack_client_t *client;  // the client its ports are of
  jack_port_t *ports[DW_AUDIO_MAX_CHANNELS];
  uint32_t channels, frames, have;
  dw_audio_capture capture;
  void *ctx;
  float queue[8192 * DW_AUDIO_MAX_CHANNELS];
};

static void capture_process(struct capture *c, jack_nframes_t n) {
  const float *in[DW_AUDIO_MAX_CHANNELS];
  for (uint32_t ch = 0; ch < c->channels; ch++) in[ch] = jack_port_get_buffer(c->ports[ch], n);
  uint32_t at = 0;
  while (at < n) {
    uint32_t room = 8192 - c->have, take = n - at < room ? n - at : room;
    for (uint32_t i = 0; i < take; i++)
      for (uint32_t ch = 0; ch < c->channels; ch++) c->queue[(size_t)(c->have + i) * c->channels + ch] = in[ch][at + i];
    c->have += take, at += take;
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

static int process(jack_nframes_t n, void *arg) {
  (void)arg;
  for (int i = 0; i < MAX_CAPTURES; i++) {
    struct capture *c = atomic_load_explicit(&g.captures[i], memory_order_acquire);
    if (c) capture_process(c, n);
  }
  if (!g.out[0] || !g.out[1]) return 0;
  float *l = jack_port_get_buffer(g.out[0], n), *r = jack_port_get_buffer(g.out[1], n);
  if (!atomic_load_explicit(&g.playing, memory_order_acquire) || n > 4096) {
    memset(l, 0, n * sizeof *l), memset(r, 0, n * sizeof *r);
    return 0;
  }
  while (g.have < n) {  // the game, a buffer of its own size at a time
    g.render(g.ctx, g.left + g.have, g.right + g.have, g.frames);
    g.have += g.frames;
  }
  memcpy(l, g.left, n * sizeof *l), memcpy(r, g.right, n * sizeof *r);
  g.have -= n;
  memmove(g.left, g.left + n, g.have * sizeof(float));
  memmove(g.right, g.right + n, g.have * sizeof(float));
  return 0;
}

// A device's port come or gone: a physical one (the client's own ports, made as the game opens its inputs, are not a
// change of its device list, and told as one they would have it open them again)
static void registered(jack_port_id_t port, int yes, void *arg) {
  (void)yes, (void)arg;
  jack_port_t *p = g.client ? jack_port_by_id(g.client, port) : NULL;
  if (!p || (jack_port_flags(p) & JackPortIsPhysical)) atomic_fetch_add(&g.changes, 1);
}

static void shutdown_cb(void *arg) {
  (void)arg;
  fprintf(stderr, "[audio] JACK: the server went away: the game's sound with it\n");
  // The client's ports went with it: a next client registers its own, and its process callback finds none of this
  // one's captures (each is still freed by its capture_stop, which leaves the dead client's ports alone)
  atomic_store_explicit(&g.playing, 0, memory_order_release);
  g.out[0] = g.out[1] = NULL;
  for (int i = 0; i < MAX_CAPTURES; i++) atomic_store_explicit(&g.captures[i], NULL, memory_order_release);
  g.client = NULL;
}

// Long enough for a process callback under way to finish (three periods): what it was using can go after this
static void wait_out_process(void) {
  jack_client_t *client = g.client;
  if (client) usleep((useconds_t)(3000000.0 * g.period / jack_get_sample_rate(client)) + 1000);
}

// The client, made and activated once: NULL without a server
static jack_client_t *client(void) {
  if (g.client) return g.client;
  jack_status_t status;
  g.client = jack_client_open("Rocksmith 2014", JackNoStartServer, &status);
  if (!g.client) return NULL;
  jack_set_process_callback(g.client, process, NULL);
  jack_set_port_registration_callback(g.client, registered, NULL);
  jack_on_shutdown(g.client, shutdown_cb, NULL);
  g.period = jack_get_buffer_size(g.client);
  if (jack_activate(g.client)) {
    jack_client_close(g.client);
    g.client = NULL;
    return NULL;
  }
  g.active = 1;
  fprintf(stderr, "[audio] JACK: %u frames a period at %u Hz (%.1f ms)\n", g.period, jack_get_sample_rate(g.client),
          1000.0 * g.period / jack_get_sample_rate(g.client));
  return g.client;
}

// --- the sound out ---
static int start(double rate, uint32_t frames, dw_audio_render render, void *ctx) {
  if (frames < 16 || frames > 4096 || !client()) return -1;
  if (jack_get_sample_rate(g.client) != (jack_nframes_t)rate) {
    fprintf(stderr, "[audio] JACK runs at %u Hz, the game at %.0f: no sound\n", jack_get_sample_rate(g.client), rate);
    return -1;
  }
  g.render = render, g.ctx = ctx, g.frames = frames, g.have = 0;
  if (!g.out[0]) g.out[0] = jack_port_register(g.client, "out_left", JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
  if (!g.out[1]) g.out[1] = jack_port_register(g.client, "out_right", JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
  if (!g.out[0] || !g.out[1]) return -1;
  atomic_store_explicit(&g.playing, 1, memory_order_release);
  const char *want = getenv("RS_AUDIO_OUTPUT_NODE");
  const char **to = jack_get_ports(g.client, want && *want ? want : NULL, JACK_DEFAULT_AUDIO_TYPE,
                                   JackPortIsInput | (want && *want ? 0 : JackPortIsPhysical));
  int connected = 0;
  for (int i = 0; to && to[i] && i < 2; i++)
    connected += !jack_connect(g.client, jack_port_name(g.out[i]), to[i]);
  if (to && to[0] && !to[1]) connected += !jack_connect(g.client, jack_port_name(g.out[1]), to[0]);  // (a mono output)
  fprintf(stderr, "[audio] JACK: the game's sound to %s%s\n", to && to[0] ? to[0] : "nothing (no playback ports)",
          to && to[1] ? " and the next" : "");
  if (to) jack_free(to);
  (void)connected;
  return 0;
}

// (the graph that renders is freed once this returns: a render under way finishes first)
static void stop(void) {
  atomic_store_explicit(&g.playing, 0, memory_order_release);
  wait_out_process();
}

// --- the inputs ---
// JACK's physical capture ports, a device for each client: "system:capture_1" is of "system"
static int jack_inputs(dw_audio_input *list, int max) {
  if (!client()) return 0;
  const char **ports = jack_get_ports(g.client, NULL, JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput | JackPortIsPhysical);
  int n = 0;
  for (int i = 0; ports && ports[i]; i++) {
    const char *colon = strchr(ports[i], ':'), *only = getenv("RS_AUDIO_ONLY_INPUT");
    size_t len = colon ? (size_t)(colon - ports[i]) : strlen(ports[i]);
    if (only && *only && !strstr(ports[i], only)) continue;  // (the one input listed, by a part of its port's name)
    int k = 0;
    while (k < n && (strlen(list[k].uid) - 5 != len || strncmp(list[k].uid + 5, ports[i], len))) k++;
    if (k == n) {
      if (n == max) continue;
      dw_audio_input *in = &list[n++];
      memset(in, 0, sizeof *in);
      snprintf(in->uid, sizeof in->uid, "jack:%.*s", (int)len, ports[i]);
      char name[128];
      snprintf(name, sizeof name, "%.*s", (int)len, ports[i]);
      rsl_proc_card pc;  // (a bridge's client named as its card is: "Rocksmith USB Guitar Adapter")
      if (rsl_audio_proc_card(name, &pc)) {
        rsl_audio_name_input(in, pc.name, pc.longname, pc.vendor, pc.product);
        in->card = pc.number, in->usb = pc.vendor != 0;
      } else {
        rsl_audio_name_input(in, !strcmp(name, "system") ? "JACK" : name, NULL, 0, 0);
        in->card = -1;
      }
      in->outputs = !strcmp(name, "system");  // (JACK's own card plays as well as records)
    }
    if (list[k].channels < DW_AUDIO_MAX_CHANNELS) list[k].channels++;
  }
  if (ports) jack_free(ports);
  return n;
}

static int inputs(dw_audio_input *list, int max) {
  int n = jack_inputs(list, max);
  dw_audio_input alsa[32];
  int m = rsl_alsa_inputs(alsa, 32);
  for (int i = 0; i < m && n < max; i++) {
    int dup = 0;  // (a card JACK has, or one a bridge brings into JACK already)
    for (int k = 0; k < n && !dup; k++) dup = list[k].card >= 0 && list[k].card == alsa[i].card;
    if (!dup && rsl_alsa_input_free(alsa[i].card)) list[n++] = alsa[i];
  }
  return n;
}

static void *capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx) {
  if (frames < 16 || frames > 4096) return NULL;
  struct capture *c = calloc(1, sizeof *c);
  if (!c) return NULL;
  c->capture = capture, c->ctx = ctx, c->frames = frames, c->channels = (uint32_t)input->channels;
  if (strncmp(input->uid, "jack:", 5)) {  // an ALSA card beside JACK
    c->alsa = 1;
    c->alsa_handle = rsl_alsa_capture_start(input, rate, frames, capture, ctx);
    if (!c->alsa_handle) {
      free(c);
      return NULL;
    }
    return c;
  }
  if (!client() || jack_get_sample_rate(g.client) != (jack_nframes_t)rate) {
    free(c);
    return NULL;
  }
  c->client = g.client;
  const char *group = input->uid + 5;
  char prefix[200];
  snprintf(prefix, sizeof prefix, "%s:", group);
  const char **from = jack_get_ports(g.client, NULL, JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput | JackPortIsPhysical);
  uint32_t ch = 0;
  static atomic_uint serial;
  unsigned s = atomic_fetch_add(&serial, 1);
  for (int i = 0; from && from[i] && ch < c->channels; i++) {
    if (strncmp(from[i], prefix, strlen(prefix))) continue;
    char name[64];
    snprintf(name, sizeof name, "in%u_%u", s, ch + 1);
    c->ports[ch] = jack_port_register(g.client, name, JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
    if (!c->ports[ch] || jack_connect(g.client, from[i], jack_port_name(c->ports[ch]))) break;
    ch++;
  }
  if (from) jack_free(from);
  int slot = -1;
  for (int i = 0; i < MAX_CAPTURES && slot < 0; i++) {
    struct capture *none = NULL;
    if (ch == c->channels && atomic_compare_exchange_strong(&g.captures[i], &none, c)) slot = i;
  }
  if (slot < 0) {
    for (uint32_t k = 0; k < c->channels; k++)
      if (c->ports[k]) jack_port_unregister(g.client, c->ports[k]);
    free(c);
    return NULL;
  }
  return c;
}

static void capture_stop(void *handle) {
  struct capture *c = handle;
  if (c->alsa) {
    rsl_alsa_capture_stop(c->alsa_handle);
    free(c);
    return;
  }
  for (int i = 0; i < MAX_CAPTURES; i++) {
    struct capture *was = c;
    atomic_compare_exchange_strong(&g.captures[i], &was, NULL);
  }
  wait_out_process();  // (a process callback that had it finishes within a period or two)
  for (uint32_t k = 0; k < c->channels; k++)
    if (c->ports[k] && g.client && g.client == c->client) jack_port_unregister(g.client, c->ports[k]);
  free(c);
}

static int level_get(const dw_audio_input *input, float *level) { return rsl_alsa_level_get(input->card, level); }
static int level_set(const dw_audio_input *input, float level) { return rsl_alsa_level_set(input->card, level); }
static unsigned changes(void) { return atomic_load(&g.changes) + rsl_alsa_changes(); }
static int realtime(void) { return rsl_audio_realtime(); }
// A capture ended on its own: a card read beside JACK whose reader stopped (pulled out, or failed)
static int capture_ended(void *handle) {
  struct capture *c = handle;
  return c->alsa && rsl_alsa_capture_ended(c->alsa_handle);
}

static const dw_audio_backend k_backend = {"JACK",    start,     stop,    inputs,   capture_start, capture_stop,
                                           level_get, level_set, changes, realtime, 0,
                                           0,  // handed as captured: its ports come in its cycle (and a cable read beside it, for now)
                                           capture_ended,
                                           NULL};  // (its delay is the server's own periods)

// A server answers, at the game's rate
__attribute__((visibility("default"))) int rs_audio_module_running(void) {
  jack_status_t status;
  jack_client_t *probe = jack_client_open("rs-rearmed-probe", JackNoStartServer, &status);
  if (!probe) return 0;
  jack_nframes_t rate = jack_get_sample_rate(probe);
  jack_client_close(probe);
  if (rate != GAME_RATE) fprintf(stderr, "[audio] JACK runs at %u Hz, and the game needs %u: passed over\n", rate, GAME_RATE);
  return rate == GAME_RATE;
}
__attribute__((visibility("default"))) const dw_audio_backend *rs_audio_module_backend(void) { return &k_backend; }
