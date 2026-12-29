// The game's sound on Android: the backend of the Darwin layer's audio graph (linux/darwin/dw_audio.c) on AAudio, the
// counterpart of linux/src/audio_pulse.c, whose shape it has: the output's requests come in the phone's own size (a
// burst: 96 frames on many phones, up to 960 where AAudio goes through the older mixer), the game is asked in buffers
// of its own, and what is left over waits in a small queue. The inputs come on their own streams, with their own clocks
// (a USB cable's isn't the phone's), so the layer keeps them and hands them over as the output asks (hand_input), and
// makes up for the drift. Only 48 kHz: a phone's own rate, and the Real Tone Cable's.
//
// The output is the phone's own choice (its speaker, or what is plugged in), and follows it, but for one case: with a
// USB interface plugged in that both records and plays, Android would play through it, and some phones can't record
// from it then (Samsung's S24 to S26, and others with Android 17: google/oboe issue 2427, the second stream fails or is
// silent). The guitar comes first, so the sound goes to the headphones or the speaker of the phone (output_device). The
// Real Tone Cable plays nothing, and moves nothing. An input is one device, by AudioDeviceInfo's id: gone, its stream
// ends and is never another device's.
//
// The input's preset is Android's for speech recognition: the one every phone has to give without noise reduction and
// gain control (its compatibility definition, 5.4.2), and Oboe's default, for its low delay. "Unprocessed" is held to
// more (no echo cancelling either: 5.11), but only where a phone says it has it; elsewhere it is the plain microphone
// with whatever the phone does to that. "Performance" promises nothing about effects. All three are the same for a USB
// device on a phone whose effects are its own microphones' (read, not tried).
//
// Where AAudio goes through the older mixer the requests come in lumps, 960 frames every 20 ms (Bluetooth, a phone with
// no fast path, the emulator), and a lump asks for four buffers at once of a game that has two ready. Learn & Play then
// played some of its buffers twice, thirty a second (heard as roughness, and the song ran slower by a tenth). So from
// EVEN_FROM frames the game is asked by a clock, a buffer at a time, into a ring that the lumps are taken from. It
// costs the lump and two buffers of delay, where the delay is long anyway.
//
// One worker thread opens and closes the output, and is that clock: AAudio's callbacks may do neither. While there is
// no stream and the game wants its sound (a device went, the app is in the background), it calls the game's render on
// the clock and drops the sound, so the game's sound engine goes on, as the layer does without a backend.
//
// env: RS_AUDIO_LOG=1            what AAudio gives each stream
//      RS_AUDIO_ANDROID_SHARED=1 shared streams, not exclusive (a phone whose exclusive ones misbehave)
//      RS_AUDIO_ANDROID_MMAP=0   the older mixer's path, more delay (the same, worse)
//      RS_AUDIO_ANDROID_PRESET   the input's: recognition (default), unprocessed, performance
//      RS_AUDIO_ANDROID_BURSTS=N the output's buffer at the start, in bursts (2)
//      RS_AUDIO_OUTPUT_NODE      the output: speaker, phone (the phone's own choice whatever is plugged in: an
//      interface
//                                used both ways, where the phone can), or a part of a device's name
//      RS_AUDIO_ONLY_INPUT       the one input listed, by a part of its uid or name, as on Linux
#include "rs_audio_aaudio.h"

#include <aaudio/AAudio.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include "rs_audio_host.h"
#include "rs_audio_input.h"

// AudioDeviceInfo.TYPE_* (its values are Android's API, fixed)
enum {
  TYPE_BUILTIN_SPEAKER = 2,
  TYPE_WIRED_HEADSET = 3,
  TYPE_WIRED_HEADPHONES = 4,
  TYPE_BLUETOOTH_A2DP = 8,
  TYPE_USB_DEVICE = 11,
  TYPE_USB_ACCESSORY = 12,
  TYPE_BUILTIN_MIC = 15,
  TYPE_USB_HEADSET = 22,
  TYPE_BLE_HEADSET = 26,
};
static int usb_type(int t) { return t == TYPE_USB_DEVICE || t == TYPE_USB_ACCESSORY || t == TYPE_USB_HEADSET; }

static int64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

// AAudio's calls newer than the app's lowest Android (30), by name: the MMAP ones are in the library from 8.1 (Oboe
// takes them so) and in the NDK from 36, the hardware's rate from 34
static struct {
  int32_t (*set_mmap)(int32_t policy);
  bool (*is_mmap)(AAudioStream *);
  int32_t (*hw_rate)(AAudioStream *);
  int32_t (*hw_channels)(AAudioStream *);
} aa;
static void aa_load(void) {
  static atomic_int done;
  if (atomic_exchange(&done, 1)) return;
  void *lib = dlopen("libaaudio.so", RTLD_NOW);
  if (!lib) return;
  aa.set_mmap = dlsym(lib, "AAudio_setMMapPolicy");
  aa.is_mmap = dlsym(lib, "AAudioStream_isMMapUsed");
  aa.hw_rate = dlsym(lib, "AAudioStream_getHardwareSampleRate");
  aa.hw_channels = dlsym(lib, "AAudioStream_getHardwareChannelCount");
  const char *e = getenv("RS_AUDIO_ANDROID_MMAP");
  if (e && *e == '0' && aa.set_mmap) aa.set_mmap(1);  // AAUDIO_POLICY_NEVER
}

// --- the devices, as the Java half last said ---
#define MAX_DEVICES 64
static pthread_mutex_t g_list_lock = PTHREAD_MUTEX_INITIALIZER;
static rs_aaudio_device g_list[MAX_DEVICES];
static int g_nlist, g_allowed;
static atomic_uint g_changes;
static void output_look(void);
static void captures_quiet(uint32_t frames);
static void captures_say(void);

void rs_aaudio_devices(const rs_aaudio_device *list, int n) {
  if (n > MAX_DEVICES) n = MAX_DEVICES;
  pthread_mutex_lock(&g_list_lock);
  memcpy(g_list, list, (size_t)n * sizeof *list);
  g_nlist = n;
  pthread_mutex_unlock(&g_list_lock);
  atomic_fetch_add(&g_changes, 1);
  output_look();
}
void rs_aaudio_microphone(int allowed) {
  pthread_mutex_lock(&g_list_lock);
  g_allowed = allowed;
  pthread_mutex_unlock(&g_list_lock);
  atomic_fetch_add(&g_changes, 1);
  output_look();
}
static unsigned changes(void) { return atomic_load(&g_changes); }

// A device's name without what Android puts before it on some versions ("USB-Audio - Rocksmith USB Guitar Adapter")
static const char *plain_name(const rs_aaudio_device *d) {
  static const char k_usb[] = "USB-Audio - ";
  return strncmp(d->name, k_usb, sizeof k_usb - 1) ? d->name : d->name + sizeof k_usb - 1;
}

static int same_device(const rs_aaudio_device *a, const rs_aaudio_device *b) {
  return usb_type(a->type) && usb_type(b->type) && !strcmp(a->address, b->address) && !strcmp(a->name, b->name);
}

// The channels an input is opened with: a phone's fast path has two at most, and one of more goes through the older
// mixer with far more delay. So an interface of more is taken as of two, unless guitar-input.ini (or
// RS_AUDIO_INPUT_CHANNEL) names a channel past them.
static int channels_of(const rs_aaudio_device *d) {
  int n = d->channels > 0 ? d->channels : 1;
  if (n > DW_AUDIO_MAX_CHANNELS) n = DW_AUDIO_MAX_CHANNELS;
  if (n <= 2) return n;
  rs_audio_input s;
  rs_audio_input_for(plain_name(d), &s);
  return s.channel >= 2 ? n : 2;
}

static int inputs(dw_audio_input *list, int max) {
  const char *only = getenv("RS_AUDIO_ONLY_INPUT");
  int n = 0, mic = 0, usb = 0;
  pthread_mutex_lock(&g_list_lock);
  for (int i = 0; i < g_nlist && g_allowed && n < max; i++) {
    const rs_aaudio_device *d = &g_list[i];
    if (!d->is_input) continue;
    // A phone lists its microphones one by one (bottom, back): one entry, the first. Bluetooth's microphone is a
    // telephone's, and what else there is (the call's audio, a radio, the mix sent elsewhere) is no guitar.
    if (d->type == TYPE_BUILTIN_MIC ? mic++ : d->type != TYPE_WIRED_HEADSET && !usb_type(d->type)) continue;
    dw_audio_input *in = &list[n];
    memset(in, 0, sizeof *in);
    // The Real Tone Cable by its USB ids, or by its name where they can't be told (two USB sound devices on a hub),
    // named as the game looks for it (linux/src/audio_common.c does the same)
    int cable = (d->vendor == 0x12ba && d->product == 0x00ff) || strstr(d->name, "Rocksmith USB") != NULL;
    snprintf(in->name, sizeof in->name, "%s",
             cable ? "Rocksmith USB Guitar Adapter" : d->type == TYPE_BUILTIN_MIC ? "Microphone"
             : d->type == TYPE_WIRED_HEADSET ? "Headset" : plain_name(d));
    if (d->vendor || d->product)
      snprintf(in->model, sizeof in->model, "%.170s:%04X:%04X", in->name, d->vendor, d->product);
    // The uid is the same at every start, which Android's id and a USB device's card number are not: the name, and
    // which one of that name it is
    int same = 0;
    snprintf(in->uid, sizeof in->uid, "aaudio:%d:%.150s", usb_type(d->type) ? TYPE_USB_DEVICE : d->type, in->name);
    for (int k = 0; k < n; k++) same += !strncmp(list[k].uid, in->uid, strlen(in->uid));
    if (same) snprintf(in->uid + strlen(in->uid), sizeof in->uid - strlen(in->uid), "#%d", same + 1);
    in->channels = channels_of(d);
    in->usb = usb_type(d->type);
    in->card = -1;
    in->device = d->id;  // (its AudioDeviceInfo id: capture_start's)
    for (int k = 0; k < g_nlist; k++) in->outputs |= !g_list[k].is_input && same_device(&g_list[k], d);
    if (only && *only && !strstr(in->uid, only) && !strstr(in->name, only)) continue;
    usb |= in->usb;
    n++;
  }
  pthread_mutex_unlock(&g_list_lock);
  // With a USB input none but USB ones: Android records from one device at a time, and the game opens every input it is
  // shown. The phone's microphone, opened after the Real Tone Cable, ends the cable's stream (AAUDIO_ERROR_DISCONNECTED
  // on a Galaxy S25 Ultra), and the guitar is not heard.
  int kept = 0;
  for (int i = 0; i < n; i++)
    if (!usb || list[i].usb) {
      if (kept != i) list[kept] = list[i];
      kept++;
    }
  return kept;
}

// --- a stream opened ---
static int32_t preset(void) {
  const char *e = getenv("RS_AUDIO_ANDROID_PRESET");
  if (e && !strcmp(e, "unprocessed")) return AAUDIO_INPUT_PRESET_UNPROCESSED;
  if (e && !strcmp(e, "performance")) return AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE;
  return AAUDIO_INPUT_PRESET_VOICE_RECOGNITION;
}

static void say(const char *what, AAudioStream *s) {
  char line[400];
  int n = snprintf(
      line, sizeof line,
      "[audio] AAudio's %s: device %d, %d Hz, %d channels, %s%s, bursts of %d frames, buffer %d of %d", what,
      AAudioStream_getDeviceId(s), AAudioStream_getSampleRate(s), AAudioStream_getChannelCount(s),
      AAudioStream_getSharingMode(s) == AAUDIO_SHARING_MODE_EXCLUSIVE ? "exclusive" : "shared",
      AAudioStream_getPerformanceMode(s) == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY ? "" : ", not its low-latency path",
      AAudioStream_getFramesPerBurst(s), AAudioStream_getBufferSizeInFrames(s),
      AAudioStream_getBufferCapacityInFrames(s));
  if (aa.is_mmap && n < (int)sizeof line)
    n += snprintf(line + n, sizeof line - (size_t)n, ", %s", aa.is_mmap(s) ? "MMAP" : "through the mixer");
  if (aa.hw_rate && n < (int)sizeof line)
    snprintf(line + n, sizeof line - (size_t)n, "; its hardware %d Hz, %d channels", aa.hw_rate(s),
             aa.hw_channels ? aa.hw_channels(s) : 0);
  fprintf(stderr, "%s\n", line);
}

static AAudioStream *open_stream(int input, int device, double rate, int channels, AAudioStream_dataCallback data,
                                 AAudioStream_errorCallback error, void *u) {
  aa_load();
  AAudioStreamBuilder *b = NULL;
  AAudioStream *s = NULL;
  if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return NULL;
  AAudioStreamBuilder_setDirection(b, input ? AAUDIO_DIRECTION_INPUT : AAUDIO_DIRECTION_OUTPUT);
  if (device) AAudioStreamBuilder_setDeviceId(b, device);
  AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  const char *shared = getenv("RS_AUDIO_ANDROID_SHARED");
  AAudioStreamBuilder_setSharingMode(
      b, shared && *shared == '1' ? AAUDIO_SHARING_MODE_SHARED : AAUDIO_SHARING_MODE_EXCLUSIVE);
  AAudioStreamBuilder_setSampleRate(b, (int32_t)rate);
  AAudioStreamBuilder_setChannelCount(b, channels);
  AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
  if (input) {
    AAudioStreamBuilder_setInputPreset(b, preset());
  } else {
    AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
  }
  AAudioStreamBuilder_setDataCallback(b, data, u);
  AAudioStreamBuilder_setErrorCallback(b, error, u);
  aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
  AAudioStreamBuilder_delete(b);
  if (r != AAUDIO_OK) {
    fprintf(stderr, "[audio] AAudio's %s (device %d) can't be opened: %s\n", input ? "input" : "output", device,
            AAudio_convertResultToText(r));
    return NULL;
  }
  return s;
}

// --- the sound out ---
#define EVEN_FROM 481   // a burst this long (over 10 ms) is a lump
#define EVEN_CAP 8192u  // the ring's frames, a power of two
static struct {
  pthread_mutex_t lock;
  pthread_cond_t wake;
  pthread_t worker;
  int made;                  // the worker runs
  // (lock)
  int want, dead;            // the game's graph runs; the stream ended on its own
  _Atomic int background;    // the app is in the background (written under the lock)
  AAudioStream *stream;
  double rate;
  uint32_t frames;           // the game's buffer
  int device;                // the device it was opened for, 0: the phone's choice
  int look;                  // the devices have changed: is it still the one
  int64_t retry_ns;          // when an open that failed is tried again
  int failed;
  // the thread that renders (the stream's callback, or the worker's clock: never both, as the clock runs with no
  // stream or with one that is EVEN)
  dw_audio_render render;
  void *ctx;
  _Atomic(AAudioStream *) live;  // the stream whose callback may call the game's render: one closed on its way out has
                             // its callback still, beside the next one's
  _Atomic int busy;          // callbacks in it
  float left[8192], right[8192];
  uint32_t have;             // frames waiting in the queue
  int32_t xruns;             // the stream's gaps as last seen
  _Atomic unsigned gaps;
  unsigned said;             // (lock) how many of them the log has, and when it is next looked at
  int64_t say_ns;
  int even;  // the stream asks in lumps: the clock's sound goes through the ring, about FILL frames kept
  uint32_t fill;
  int primed;                // (the callback's) the ring has been filled once
  _Atomic uint32_t w, r;     // frames written and read
  float ring[2 * EVEN_CAP];
  unsigned calls;
  int32_t lo, hi;            // the least and the most asked for, in calls 51 to 400
} g = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};

// N frames from the ring; silence for what it hasn't, counted as a gap once it has been filled
static void ring_out(float *out, uint32_t n) {
  uint32_t r = atomic_load(&g.r), have = atomic_load(&g.w) - r, take = have < n ? have : n;
  if (!g.primed && !(g.primed = have >= g.fill)) take = 0;
  for (uint32_t i = 0; i < take; i++) memcpy(out + 2 * i, g.ring + 2 * ((r + i) & (EVEN_CAP - 1)), 2 * sizeof(float));
  memset(out + 2 * take, 0, (size_t)(n - take) * 2 * sizeof(float));
  if (g.primed && take < n) atomic_fetch_add(&g.gaps, 1);
  atomic_store(&g.r, r + take);
}

// The output asks for N frames, two channels interleaved
static aaudio_data_callback_result_t on_write(AAudioStream *s, void *u, void *data, int32_t n) {
  (void)u;
  float *out = data;
  atomic_fetch_add(&g.busy, 1);
  if (atomic_load(&g.live) != s) {
    memset(out, 0, (size_t)n * 2 * sizeof(float));
    atomic_fetch_sub(&g.busy, 1);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }
  if (++g.calls > 50 && g.calls <= 400) {
    if (!g.lo || n < g.lo) g.lo = n;
    if (n > g.hi) g.hi = n;
    if (g.calls == 400)
      fprintf(stderr, "[audio] AAudio asks for %d to %d frames at a time; the game is asked for %u\n", g.lo, g.hi,
              g.frames);
  }
  if (g.even) ring_out(out, (uint32_t)n);
  for (int32_t left = g.even ? 0 : n; left > 0;) {
    uint32_t want = left > 4096 ? 4096 : (uint32_t)left;
    while (g.have < want) {  // the game, a buffer of its own size at a time
      g.render(g.ctx, g.left + g.have, g.right + g.have, g.frames);
      g.have += g.frames;
    }
    for (uint32_t i = 0; i < want; i++) out[2 * i] = g.left[i], out[2 * i + 1] = g.right[i];
    g.have -= want;
    memmove(g.left, g.left + want, g.have * sizeof(float));
    memmove(g.right, g.right + want, g.have * sizeof(float));
    out += 2 * want, left -= (int32_t)want;
  }
  // A gap: a burst more in the buffer, up to eight (what Oboe's latency tuner does). The first second's are the
  // start's, and don't count.
  int32_t x = AAudioStream_getXRunCount(s);
  if (x > g.xruns) {
    int32_t burst = AAudioStream_getFramesPerBurst(s), size = AAudioStream_getBufferSizeInFrames(s);
    atomic_fetch_add(&g.gaps, (unsigned)(x - g.xruns));
    if (g.calls > 200 && size < 8 * burst) AAudioStream_setBufferSizeInFrames(s, size + burst);
    g.xruns = x;
  }
  atomic_fetch_sub(&g.busy, 1);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

// A thread of AAudio's own: the stream is over (its device gone, or the phone's choice another), and the worker is to
// open one again. The stream may be neither closed nor stopped here.
static void on_output_error(AAudioStream *s, void *u, aaudio_result_t error) {
  (void)u;
  pthread_mutex_lock(&g.lock);
  if (s == g.stream) {
    fprintf(stderr, "[audio] AAudio's output ended (%s): opened again\n", AAudio_convertResultToText(error));
    g.dead = 1, g.retry_ns = 0;
    pthread_cond_broadcast(&g.wake);
  }
  pthread_mutex_unlock(&g.lock);
}

// The first output of a type, or 0 (g_list_lock)
static int output_of(int type) {
  for (int i = 0; i < g_nlist; i++)
    if (!g_list[i].is_input && g_list[i].type == type) return g_list[i].id;
  return 0;
}

// The output's device, or 0: the phone's choice. With an interface that records and plays (TYPE_USB_DEVICE; Android has
// a type of its own for a headset, which stays the phone's choice) one that isn't USB, in the order of what a player
// has on: headphones by wire, by Bluetooth, the speaker.
static int output_device(void) {
  static const int instead[] = {TYPE_WIRED_HEADSET, TYPE_WIRED_HEADPHONES, TYPE_BLE_HEADSET, TYPE_BLUETOOTH_A2DP,
                                TYPE_BUILTIN_SPEAKER};
  const char *e = getenv("RS_AUDIO_OUTPUT_NODE");
  int id = 0, both = 0;
  if (e && !strcmp(e, "phone")) return 0;
  pthread_mutex_lock(&g_list_lock);
  if (e && !strcmp(e, "speaker")) id = output_of(TYPE_BUILTIN_SPEAKER);
  else if (e && *e)
    for (int i = 0; i < g_nlist && !id; i++)
      if (!g_list[i].is_input && strstr(g_list[i].name, e)) id = g_list[i].id;
  for (int i = 0; i < g_nlist && g_allowed && !id; i++)
    for (int k = 0; k < g_nlist; k++)
      both |= g_list[i].type == TYPE_USB_DEVICE && g_list[i].is_input && !g_list[k].is_input &&
              same_device(&g_list[i], &g_list[k]);
  for (size_t i = 0; i < sizeof instead / sizeof *instead && both && !id; i++) id = output_of(instead[i]);
  pthread_mutex_unlock(&g_list_lock);
  return id;
}

// The render's thread gone from it, once live is NULL
static void leave_wait(void) {
  const struct timespec nap = {0, 100000};
  while (atomic_load(&g.busy)) nanosleep(&nap, NULL);
}

static void output_close(void) {  // (lock)
  AAudioStream *s = g.stream;
  if (!s) return;
  atomic_store(&g.live, NULL);
  leave_wait();
  g.stream = NULL;
  pthread_mutex_unlock(&g.lock);  // (AAudio waits for its callbacks, the error's among them)
  AAudioStream_requestStop(s);
  AAudioStream_close(s);
  pthread_mutex_lock(&g.lock);
}

static int output_open(void) {  // (lock)
  g.dead = 0;
  int device = g.failed < 2 ? output_device() : 0;  // (one that won't open: the phone's choice)
  AAudioStream *s = open_stream(0, device, g.rate, 2, on_write, on_output_error, NULL);
  if (!s) return -1;
  g.device = device, g.look = 0;
  const char *e = getenv("RS_AUDIO_ANDROID_BURSTS");
  int bursts = e && atoi(e) > 0 ? atoi(e) : 2;
  AAudioStream_setBufferSizeInFrames(s, bursts * AAudioStream_getFramesPerBurst(s));
  g.xruns = 0, g.calls = 0, g.lo = g.hi = 0;
  uint32_t burst = (uint32_t)AAudioStream_getFramesPerBurst(s);
  g.fill = burst + 2 * g.frames;
  g.even = burst >= EVEN_FROM && g.fill + 2 * g.frames <= EVEN_CAP;
  g.primed = 0;
  atomic_store(&g.w, 0), atomic_store(&g.r, 0);
  g.stream = s;
  atomic_store(&g.live, s);
  aaudio_result_t r = AAudioStream_requestStart(s);
  if (r != AAUDIO_OK) {
    fprintf(stderr, "[audio] AAudio's output can't be started: %s\n", AAudio_convertResultToText(r));
    output_close();
    return -1;
  }
  say("output", s);
  if (g.even)
    fprintf(stderr, "[audio] AAudio asks in lumps: the game is asked for %u frames at a time by a clock, %u kept\n",
            g.frames, g.fill);
  return 0;
}

// The devices are others: the worker sees to it that the output is on the right one
static void output_look(void) {
  pthread_mutex_lock(&g.lock);
  g.look = 1;
  pthread_cond_broadcast(&g.wake);
  pthread_mutex_unlock(&g.lock);
}

// The gaps there were since they were last said: once a minute, every ten seconds with RS_AUDIO_LOG=1 (lock)
static void say_gaps(void) {
  unsigned gaps = atomic_load(&g.gaps);
  if (gaps != g.said)
    fprintf(stderr, "[audio] AAudio's output: %u gaps more, %u since it was started; its buffer %d frames now\n",
            gaps - g.said, gaps, AAudioStream_getBufferSizeInFrames(g.stream));
  g.said = gaps, g.say_ns = now_ns() + (getenv("RS_AUDIO_LOG") ? 10 : 60) * 1000000000LL;
}

static void *worker(void *arg) {
  (void)arg;
  pthread_setname_np(pthread_self(), "rs-aaudio");
  setpriority(PRIO_PROCESS, 0, -16);  // (its clock is the game's sound for a while: Android's THREAD_PRIORITY_AUDIO)
  int64_t next = 0;
  pthread_mutex_lock(&g.lock);
  for (;;) {
    if (g.stream && g.look) {
      g.look = 0;
      int device = output_device();
      if (device ? device != AAudioStream_getDeviceId(g.stream) : g.device != 0) {
        fprintf(stderr, "[audio] the devices have changed: the output goes to %s (device %d)\n",
                device ? "another" : "the phone's choice", device);
        g.dead = 1, g.retry_ns = 0;
      }
    }
    if (g.stream && (g.dead || g.background || !g.want)) {
      output_close();
      pthread_cond_broadcast(&g.wake);  // (stop's)
      continue;
    }
    if (g.want && !g.background && !g.stream && now_ns() >= g.retry_ns) {
      if (!output_open()) {
        g.failed = 0;
        continue;
      }
      if (g.failed < 5) g.failed++;
      g.retry_ns = now_ns() + (100000000LL << g.failed);  // 0.2 to 3.2 s
    }
    if (g.stream && now_ns() >= g.say_ns) say_gaps();
    captures_say();
    if (g.want && (!g.stream || g.even)) {  // the clock: a buffer of the game's, dropped, or into the ring
      int64_t now = now_ns(), step = (int64_t)(1e9 * g.frames / g.rate);
      if (next < now - 100000000 || next > now + 2 * step) next = now;
      g.have = 0;
      g.render(g.ctx, g.left, g.right, g.frames);
      if (g.stream) {
        uint32_t w = atomic_load(&g.w), kept = w - atomic_load(&g.r);
        if (kept + g.frames <= EVEN_CAP) {  // (full: the stream asks for nothing)
          for (uint32_t i = 0; i < g.frames; i++) {
            float *to = g.ring + 2 * ((w + i) & (EVEN_CAP - 1));
            to[0] = g.left[i], to[1] = g.right[i];
          }
          atomic_store(&g.w, w + g.frames);
        }
        step += kept + g.frames <= g.fill ? -step / 8 : step / 8;  // (as the phone's clock goes)
      } else
        captures_quiet(g.frames);
      next += step;
      int64_t left = next - now_ns();
      pthread_mutex_unlock(&g.lock);
      if (left > 0) {
        struct timespec t = {0, (long)left};
        nanosleep(&t, NULL);
      }
      pthread_mutex_lock(&g.lock);
      continue;
    }
    struct timespec until;  // nothing to do till something changes, but for the log
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 5;
    pthread_cond_timedwait(&g.wake, &g.lock, &until);
  }
  return NULL;
}

static int start(double rate, uint32_t frames, dw_audio_render render, void *ctx) {
  if (frames < 16 || frames > 4096) return -1;
  pthread_mutex_lock(&g.lock);
  g.rate = rate, g.frames = frames, g.render = render, g.ctx = ctx, g.have = 0, g.failed = 0, g.retry_ns = 0;
  // The first open here, so that the log's lines come in order, and its failure is no error: the worker goes on trying
  if (!g.background && output_open()) g.retry_ns = now_ns() + 200000000;
  g.want = 1;
  if (!g.made) g.made = !pthread_create(&g.worker, NULL, worker, NULL);
  int ok = g.made;
  pthread_cond_broadcast(&g.wake);
  pthread_mutex_unlock(&g.lock);
  return ok ? 0 : -1;
}

// (once it returns, the game's render is not called: the worker renders under the lock, and has closed the stream)
static void stop(void) {
  pthread_mutex_lock(&g.lock);
  g.want = 0;
  pthread_cond_broadcast(&g.wake);
  while (g.stream) pthread_cond_wait(&g.wake, &g.lock);
  unsigned gaps = atomic_exchange(&g.gaps, 0);
  g.said = 0;
  pthread_mutex_unlock(&g.lock);
  if (gaps) fprintf(stderr, "[audio] AAudio's output had %u gaps\n", gaps);
}

// --- an open input ---
struct capture {
  AAudioStream *stream;      // NULL: asked for in the background, so it hears silence and ends with that
  dw_audio_capture capture;
  void *ctx;
  int channels, device;
  _Atomic int live, busy, ended;
  _Atomic uint32_t peak;     // the loudest sample since the log last had it: a float's bits
  int64_t say_ns;            // when the log has it next
  int told;                  // the most the log has said of it: 1 nothing at all, 2 next to nothing, 3 a signal
  struct capture *next;
};
static pthread_mutex_t g_captures_lock = PTHREAD_MUTEX_INITIALIZER;
static struct capture *g_captures;

// The inputs asked for in the background are given silence, on the clock that asks the game for its sound: with nothing
// from an input for ten seconds the game stops it, and starts it again no more (Learn & Play, seen on the emulator).
static void captures_quiet(uint32_t frames) {
  static const float none[1024 * DW_AUDIO_MAX_CHANNELS];
  pthread_mutex_lock(&g_captures_lock);
  for (struct capture *c = g_captures; c; c = c->next)
    for (uint32_t left = c->stream ? 0 : frames; left;) {
      uint32_t n = left > 1024 ? 1024 : left;
      c->capture(c->ctx, none, n);
      left -= n;
    }
  pthread_mutex_unlock(&g_captures_lock);
}

// How loud each input comes in, so that a log tells a guitar that isn't heard from one that doesn't come in: ten
// seconds after its start, again once there is more of it, and every ten seconds with RS_AUDIO_LOG=1
static void captures_say(void) {
  int64_t now = now_ns();
  pthread_mutex_lock(&g_captures_lock);
  for (struct capture *c = g_captures; c; c = c->next) {
    if (!c->stream || now < c->say_ns) continue;
    uint32_t bits = atomic_exchange(&c->peak, 0);
    float peak;
    memcpy(&peak, &bits, sizeof peak);
    int is = peak <= 0 ? 1 : peak < 0.001f ? 2 : 3;
    if (is > c->told || getenv("RS_AUDIO_LOG"))
      fprintf(stderr, "[audio] AAudio's input (device %d): %s, its loudest %.5f of 1 in ten seconds\n", c->device,
              is == 1 ? "nothing but silence" : is == 2 ? "next to nothing" : "a signal", peak);
    if (is > c->told) c->told = is;
    c->say_ns = now + 10000000000LL;
  }
  pthread_mutex_unlock(&g_captures_lock);
}

static aaudio_data_callback_result_t on_read(AAudioStream *s, void *u, void *data, int32_t n) {
  (void)s;
  struct capture *c = u;
  const float *in = data;
  atomic_store(&c->busy, 1);
  uint32_t bits = atomic_load(&c->peak);
  float peak;
  memcpy(&peak, &bits, sizeof peak);
  for (size_t i = 0; i < (size_t)n * (size_t)c->channels; i++) {
    float x = in[i] < 0 ? -in[i] : in[i];
    if (x > peak) peak = x;
  }
  memcpy(&bits, &peak, sizeof bits);
  atomic_store(&c->peak, bits);
  while (n > 0 && atomic_load(&c->live)) {
    uint32_t take = n > 1024 ? 1024 : (uint32_t)n;
    c->capture(c->ctx, in, take);
    in += (size_t)take * (size_t)c->channels, n -= (int32_t)take;
  }
  atomic_store(&c->busy, 0);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void on_input_error(AAudioStream *s, void *u, aaudio_result_t error) {
  (void)s;
  struct capture *c = u;
  fprintf(stderr, "[audio] AAudio's input (device %d) ended: %s\n", c->device, AAudio_convertResultToText(error));
  atomic_store(&c->ended, 1);
}

static void capture_stop(void *handle) {
  struct capture *c = handle;
  const struct timespec nap = {0, 100000};
  pthread_mutex_lock(&g_captures_lock);
  for (struct capture **p = &g_captures; *p; p = &(*p)->next)
    if (*p == c) {
      *p = c->next;
      break;
    }
  pthread_mutex_unlock(&g_captures_lock);
  atomic_store(&c->live, 0);
  while (atomic_load(&c->busy)) nanosleep(&nap, NULL);
  if (c->stream) AAudioStream_requestStop(c->stream), AAudioStream_close(c->stream);
  free(c);
}

static void *capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture,
                           void *ctx) {
  (void)frames;  // (each piece handed on as it comes: the layer keeps it)
  struct capture *c = calloc(1, sizeof *c);
  if (!c) return NULL;
  c->capture = capture, c->ctx = ctx, c->channels = input->channels, c->device = input->device;
  // In the background one without a stream: a start that fails would have the layer try again later and later, up to
  // half a minute after the app is back (dw_audio.c: retry_wait). This one it has started again within half a second.
  if (atomic_load(&g.background)) {
    pthread_mutex_lock(&g_captures_lock);
    c->next = g_captures, g_captures = c;
    pthread_mutex_unlock(&g_captures_lock);
    return c;
  }
  c->stream = open_stream(1, input->device, rate, input->channels, on_read, on_input_error, c);
  if (!c->stream) {
    free(c);
    return NULL;
  }
  // (a buffer of four bursts read from: some phones' USB inputs crackle with fewer, google/oboe issue 1687)
  AAudioStream_setBufferSizeInFrames(c->stream, 4 * AAudioStream_getFramesPerBurst(c->stream));
  atomic_store(&c->live, 1);
  c->say_ns = now_ns() + 10000000000LL;
  pthread_mutex_lock(&g_captures_lock);
  c->next = g_captures, g_captures = c;
  pthread_mutex_unlock(&g_captures_lock);
  if (atomic_load(&g.background)) atomic_store(&c->ended, 1);  // (it went there meanwhile)
  aaudio_result_t r = AAudioStream_requestStart(c->stream);
  if (r != AAUDIO_OK) {
    fprintf(stderr, "[audio] AAudio's input (device %d) can't be started: %s\n", c->device,
            AAudio_convertResultToText(r));
    capture_stop(c);
    return NULL;
  }
  say("input", c->stream);
  return c;
}

// Ended: AAudio said so; or the stream has gone over to another device (Android can move one whose device goes, and
// the built-in microphone is not the guitar); or the app is in the background
static int capture_ended(void *handle) {
  struct capture *c = handle;
  if (!c->stream) return !atomic_load(&g.background);
  if (atomic_load(&c->ended)) return 1;
  aaudio_stream_state_t st = AAudioStream_getState(c->stream);
  if (st == AAUDIO_STREAM_STATE_DISCONNECTED) return 1;
  int now = AAudioStream_getDeviceId(c->stream);
  if (c->device && now && now != c->device) {
    fprintf(stderr, "[audio] AAudio's input was moved from device %d to %d: ended\n", c->device, now);
    atomic_store(&c->ended, 1);
    return 1;
  }
  return 0;
}

void rs_aaudio_background(int on) {
  pthread_mutex_lock(&g.lock);
  atomic_store(&g.background, on);
  g.retry_ns = 0, g.failed = 0;
  pthread_cond_broadcast(&g.wake);
  pthread_mutex_unlock(&g.lock);
  if (on) {
    pthread_mutex_lock(&g_captures_lock);
    for (struct capture *c = g_captures; c; c = c->next) atomic_store(&c->ended, 1);
    pthread_mutex_unlock(&g_captures_lock);
  }
  atomic_fetch_add(&g_changes, 1);
}

// SCHED_FIFO is the system's to give, to AAudio's own callbacks alone; an app's thread can have the highest of the
// ordinary priorities (Android's THREAD_PRIORITY_URGENT_AUDIO), which is what its own Java audio threads run at
static int realtime(void) { return setpriority(PRIO_PROCESS, 0, -19) ? -1 : 0; }

unsigned rs_aaudio_gaps(void) { return atomic_load(&g.gaps); }
void rs_aaudio_describe(char *out, int n) {
  pthread_mutex_lock(&g.lock);
  int64_t frame = 0, t = 0;
  double ms = -1;
  if (g.stream && AAudioStream_getTimestamp(g.stream, CLOCK_MONOTONIC, &frame, &t) == AAUDIO_OK)
    ms = (double)(AAudioStream_getFramesWritten(g.stream) - frame) * 1000 / g.rate - (double)(now_ns() - t) / 1e6;
  snprintf(out, (size_t)n, "output %s, calls %u, gaps %u, buffer %d, delay by its timestamps %.1f ms",
           g.stream ? "open"
           : g.want ? "on the clock"
                    : "off",
           g.calls, atomic_load(&g.gaps), g.stream ? AAudioStream_getBufferSizeInFrames(g.stream) : 0, ms);
  pthread_mutex_unlock(&g.lock);
}

static const dw_audio_backend k_backend = {
    "AAudio", start, stop, inputs, capture_start, capture_stop,
    NULL, NULL,  // (no level control of an input's is an app's to set: the layer's own gain)
    changes, realtime,
    1,  // render when asked: a request can be more than the game's ring holds
    1,  // the inputs handed over as the output asks
    capture_ended};
const dw_audio_backend *rs_aaudio_backend(void) { return &k_backend; }
const dw_audio_backend *rs_android_audio(void) { return &k_backend; }  // (rsl_audio_choose's, on Android)
