// CoreAudio's devices and the audio graph: the model the game's audio code is written against, with the program's
// sound backend behind it.
//
// The game asks the hardware layer (AudioObject...) which devices there are and what they can do, builds a graph of
// audio units (AUGraph: a mixer into a device output) with a callback that Wwise fills, and for the guitar opens
// an input device with an I/O procedure. Here there is one output device, stereo at 48,000 Hz, and the inputs
// the sound backend has, each a device with an I/O procedure fed from what it captures. The graph is kept as the
// game made it, and while it runs the backend the program chose (dw_audio_set_backend: PipeWire, JACK, PulseAudio
// or ALSA, linux/src/audio_select.c) calls the game's callback for the sound and plays it. Where the backend's
// inputs come apart from its output (PulseAudio's, ALSA's), what they capture is handed to the game on the output's
// thread as it asks for its sound (the hand-over, below). With no backend (none that starts, RS_AUDIO=silent, or
// the layer's tests) a thread calls it once a buffer, on the clock, and throws the sound away, so Wwise runs, and
// the game with it; there are no inputs then.
//
// RS_AUDIO_LOG=1 logs every question once; a question with no answer is always logged once.
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dw.h"
#include "dw_audio.h"  // the types of the calls below, and the calls
#include "dw_cf.h"
#include "rs_audio_host.h"   // the Mac app's audio policy (shims/coreaudio), compiled as it is: its switches and log
#include "rs_audio_input.h"  // the guitar input's settings, the list's entries and the level

#define FOURCC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
enum {
  noErr = 0,
  kUnknownProperty = (int)FOURCC('w', 'h', 'o', '?'),
  kBadObject = (int)FOURCC('!', 'o', 'b', 'j'),
  kBadDevice = (int)FOURCC('!', 'd', 'e', 'v'),  // kAudioHardwareBadDeviceError: an AudioDevice call on no device
  kBadPropertySize = (int)FOURCC('!', 's', 'i', 'z'),
  kIllegalOperation = (int)FOURCC('n', 'o', 'p', 'e'),
  kUnspecified = (int)FOURCC('w', 'h', 'a', 't'),
};
enum { SYSTEM = 1, DEVICE_OUT = 0x101, STREAM_OUT = 0x201 };
enum { SCOPE_GLOBAL = FOURCC('g', 'l', 'o', 'b'), SCOPE_INPUT = FOURCC('i', 'n', 'p', 't'), SCOPE_OUTPUT = FOURCC('o', 'u', 't', 'p') };

static double g_rate = 48000.0;
static uint32_t g_frames;  // the device's buffer, once it is set; 0: the Mac's default (rs_audio_default_frames)

// RS_AUDIO_FRAMES, the installer's "Output device buffer": the output's buffer in frames, which then stays whatever
// the game sets, as the Mac's audio module keeps it. Unset, empty or 0: the game's own (256 unless it sets
// another). Kept within 32 and 4096, as the Mac keeps it within the device's range, and at most half the game's
// ring (128 at LatencyBuffer 1), as the Mac's module caps it: a call for more than the ring holds would run dry.
uint32_t (*dw_audio_output_cap)(void);
void (*dw_audio_output_started)(uint32_t frames);
// Called on the output's thread before the game's callbacks are asked for a buffer (linux/src/audio_glue.c: the
// sound engine's render, where RS_AUDIO_ONE_CALLBACK has it there).
void (*dw_audio_before_render)(uint32_t frames);

// RS_AUDIO_EDGE_TRACE=1: for a measurement with clicks (latency_test.py), the time from a click's edge reaching the
// layer from the backend (handed to the game's input procedure then, or kept for the hand-over) to the first loud
// sample the game hands the output's callback: the program's own share of the delay, without the sound system's and
// the hardware's. Logged a click at a time.
static int g_edge_trace = -1;
static _Atomic int64_t g_edge_in;  // when the last edge came (ns), 0: none waiting for its output
static int64_t edge_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static int edge_trace(void) {
  if (g_edge_trace < 0) {
    const char *e = getenv("RS_AUDIO_EDGE_TRACE");
    g_edge_trace = e && *e == '1';
  }
  return g_edge_trace;
}
static uint32_t out_frames(void) {
  const char *e = getenv("RS_AUDIO_FRAMES");
  long n = e && *e ? strtol(e, NULL, 10) : 0;
  uint32_t frames = n < 32 ? 32 : n > 4096 ? 4096 : (uint32_t)n;
  if (n <= 0) frames = g_frames ? g_frames : rs_audio_default_frames();
  uint32_t cap = n == 0 && e && *e ? 0 : dw_audio_output_cap ? dw_audio_output_cap() : 0;  // (RS_AUDIO_FRAMES=0: as it is)
  return cap >= 32 && frames > cap ? cap : frames;
}

// The inputs: what the backend has, each a device of its own with one input stream. A device keeps its number for
// the whole run, known by the backend's name for it, so one that goes and comes back is the same device.
// The inputs the game is shown are entries, as the Mac app's are (shims/coreaudio/rs_audio_input.h, whose rules
// these are and whose code decides them: the settings file and its switches, how many entries each device gets,
// the level): the Real Tone Cable first, then each channel of an audio interface as an input of its own
// ("HX Stomp channel 5"), then the rest, ten in all, as the game's list holds ten and does not scroll. An entry
// of a channel is a device of one channel to the game: what it hears is that channel of what the device
// captured. A device whose channel the settings name (guitar-input.ini's Channel, RS_AUDIO_INPUT_CHANNEL) is one
// entry, of that channel. RS_AUDIO_INPUT=0: the devices as they are.
#define MAX_INPUTS 32  // the entries there have been in a run (the game opens ten at most)
#define DEVICE_IN(i) (0x110 + (uint32_t)(i))
#define STREAM_IN(i) (0x210 + (uint32_t)(i))
_Static_assert(DW_AUDIO_OUTPUT == DEVICE_OUT && DW_AUDIO_INPUT_FIRST == DEVICE_IN(0) && DW_AUDIO_INPUTS == MAX_INPUTS, "dw_audio.h's numbers");
typedef struct pace pace;  // what an input has captured, kept for the hand-over (below)
typedef struct {
  dw_audio_input info;  // the device it is of
  // the entry's own: "<name> channel 5" ("<name> 2 channel 5" for a second device of the name), "<uid>#5"
  char name[176], uid[208];
  int channel;          // the channel it is (from 0), or -1: the device as it is
  int take;             // the channel the game hears of it, alone (from 0), or -1: every channel, as captured
  int shown;            // the channels the game is told it has
  float fixed;          // the settings' gain (GainDb, RS_AUDIO_INPUT_GAIN_DB), 1 without
  int order;            // its place in the list, as the entries were last counted
  int present;
  void *uid_string;     // its 'uid ': one string while it is listed, or while the game has it open (refresh_inputs)
  int started;          // the game has started it and not stopped it: its capture kept running (keep_started)
  int failing;          // its capture's starts that have failed in a row (or ended as soon as they had started)
  int64_t retry_ns;     // when its capture is tried again, after one failed (retry_wait)
  int64_t begun_ns;     // when its capture last started
  uint32_t frames;  // its buffer, as the game set it
  float volume;     // 'volm', as the game set it
  float given;      // the level the game last set (GIVEN set): put back on the cable's control at each start
  int level_given;
  float gain;       // what that is as a gain on the samples (1 where the hardware has the level)
  io_proc proc;
  void *client;
  void *capture;    // the backend's handle while it runs
  float *heard;     // room for a buffer of what the game hears, when that is not what was captured as it is
  double sample;
  rs_audio_input_stats stats;  // what the game heard, for the log's report (RS_AUDIO_LOG)
  int paced;                   // this start's captures are kept and handed over as the output asks
  pace *pace;                  // (kept, as heard is)
} input_device;
static input_device g_inputs[MAX_INPUTS];
static _Atomic int g_live[MAX_INPUTS];  // an entry handed over as the output asks: its pace and procedure set
static int g_ninputs;
static const dw_audio_backend *g_backend;
static pthread_mutex_t g_inputs_lock = PTHREAD_MUTEX_INITIALIZER;

// What the shared policy asks of its host (rs_audio_host.h): the switches' reading and the log.
int rs_audio_env_on(const char *name, int dflt) {
  const char *e = getenv(name);
  return !e || !*e ? dflt : !strchr("0nNfF", e[0]);
}
int rs_audio_log_on(void) { return rs_audio_env_on("RS_AUDIO_LOG", 0); }
void rs_audio_log(const char *fmt, ...) {
  if (!rs_audio_log_on()) return;
  va_list ap;
  va_start(ap, fmt);
  flockfile(stderr);
  fputs("[rs-audio] ", stderr);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
  funlockfile(stderr);
  va_end(ap);
}
// The calls it has for a device, and the Learn & Play edition's audio layer with it (win-x86/shims/audio, whose
// shared core asks the hardware through these: linux/lp/lp_audio.c), answered by the devices below as the game sees
// them: the inputs' entries, then the output. The Mac game's program calls none of them.
OSStatus rs_audio_hal_get(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *qdata,
                          UInt32 *size, void *data) {
  return dw_AudioObjectGetPropertyData(obj, (const prop_address *)a, qsize, qdata, size, data);
}
OSStatus rs_audio_hal_get_size(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize,
                               const void *qdata, UInt32 *size) {
  return dw_AudioObjectGetPropertyDataSize(obj, (const prop_address *)a, qsize, qdata, size);
}
OSStatus rs_audio_hal_set(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *qdata,
                          UInt32 size, const void *data) {
  return dw_AudioObjectSetPropertyData(obj, (const prop_address *)a, qsize, qdata, size, data);
}
Boolean rs_audio_hal_has(AudioObjectID obj, const AudioObjectPropertyAddress *a) {
  return dw_AudioObjectHasProperty(obj, (const prop_address *)a);
}
OSStatus rs_audio_hal_listen(AudioObjectID obj, const AudioObjectPropertyAddress *a,
                             AudioObjectPropertyListenerProc fn, void *client, int add) {
  return add ? dw_AudioObjectAddPropertyListener(obj, (const prop_address *)a, (listener_proc)fn, client)
             : dw_AudioObjectRemovePropertyListener(obj, (const prop_address *)a, (listener_proc)fn, client);
}
OSStatus rs_audio_hal_io_create(AudioObjectID dev, AudioDeviceIOProc proc, void *client, AudioDeviceIOProcID *out) {
  io_proc id = NULL;
  OSStatus r = dw_AudioDeviceCreateIOProcID(dev, (io_proc)proc, client, &id);
  if (out) *out = (AudioDeviceIOProcID)id;
  return r;
}
OSStatus rs_audio_hal_io_destroy(AudioObjectID dev, AudioDeviceIOProcID id) { return dw_AudioDeviceDestroyIOProcID(dev, (io_proc)id); }
OSStatus rs_audio_hal_start(AudioObjectID dev, AudioDeviceIOProcID id) { return dw_AudioDeviceStart(dev, (io_proc)id); }
OSStatus rs_audio_hal_stop(AudioObjectID dev, AudioDeviceIOProcID id) { return dw_AudioDeviceStop(dev, (io_proc)id); }

int rs_audio_dev_get(AudioObjectID dev, AudioObjectPropertySelector sel, void *out, UInt32 size) {
  prop_address a = {sel, SCOPE_GLOBAL, 0};
  uint32_t sz = size;
  return dw_AudioObjectGetPropertyData(dev, &a, 0, NULL, &sz, out) == noErr && sz == size;
}
void rs_audio_dev_name(AudioObjectID dev, char *buf, size_t n) {
  void *s = NULL;
  snprintf(buf, n, "?");
  if (rs_audio_dev_get(dev, FOURCC('l', 'n', 'a', 'm'), &s, sizeof s) && s) {
    dw_CFStringGetCString(s, buf, (long)n, kCFStringEncodingUTF8);
    dw_CFRelease(s);
  }
}
// Two inputs of one name (rs_audio_input.h): the Mac numbers a later device of the name from the system's list
// (rs_audio_host.c). Here the devices are this layer's entries, whose names have the number already (refresh_inputs),
// so there is none to add, for Learn & Play's audio layer as for the Mac game.
int rs_audio_dev_number(AudioObjectID dev) {
  (void)dev;
  return 0;
}
static int has_streams(AudioObjectID dev, uint32_t scope) {
  prop_address a = {FOURCC('s', 't', 'm', '#'), scope, 0};
  uint32_t size = 0;
  return dw_AudioObjectGetPropertyDataSize(dev, &a, 0, NULL, &size) == noErr && size > 0;
}
int rs_audio_has_input(AudioObjectID dev) { return has_streams(dev, SCOPE_INPUT); }
int rs_audio_has_output(AudioObjectID dev) { return has_streams(dev, SCOPE_OUTPUT); }
// The channels in a scope: its list of buffers ('slay'), one buffer here
int rs_audio_channels(AudioObjectID dev, AudioObjectPropertyScope scope) {
  prop_address a = {FOURCC('s', 'l', 'a', 'y'), scope, 0};
  struct { uint32_t count; audio_buffer buffer; } list = {0, {0, 0, NULL}};
  uint32_t size = sizeof list;
  if (dw_AudioObjectGetPropertyData(dev, &a, 0, NULL, &size, &list) != noErr || size < sizeof list) return 0;
  return list.count ? (int)list.buffer.channels : 0;
}

// RS_AUDIO_FRAMES, as the Mac's policy reads it (rs_audio_host.c): unset or empty = DFLT, 0 = leave the device alone
uint32_t rs_audio_frames_wanted(uint32_t dflt) {
  const char *v = getenv("RS_AUDIO_FRAMES");
  if (!v || !*v) return dflt;
  char *end;
  unsigned long n = strtoul(v, &end, 10);
  if (end == v || n > 8192) return dflt;
  return (uint32_t)n;
}

// A device's buffer ('fsiz'), as the Mac's policy sets one (rs_audio_host.c): RS_AUDIO_FRAMES (default min(256, CAP),
// or a smaller block's frames),
// kept within CAP, the device's range and 32 frames, and at most 128 on a device that has inputs; what the device
// then says it has. The output's is the output's own (out_frames); an input's, the buffer its capture is started
// with.
uint32_t rs_audio_set_device_buffer(AudioObjectID dev, uint32_t cap, const char *who) {
  if (dev == 0) return 0;
  if (cap > RS_AUDIO_INPUT_FRAMES && rs_audio_has_input(dev)) cap = RS_AUDIO_INPUT_FRAMES;
  const uint32_t dflt = rs_audio_default_frames();
  uint32_t want = rs_audio_frames_wanted(dflt < cap ? dflt : cap), n = want;
  char name[128];
  rs_audio_dev_name(dev, name, sizeof name);
  struct { double lo, hi; } r = {0, 0};
  int have_range = rs_audio_dev_get(dev, FOURCC('f', 's', 'z', '#'), &r, sizeof r);
  if (want) {
    if (n > cap) {
      rs_audio_log("warning: RS_AUDIO_FRAMES %u is more than %s can take per callback (%u); using %u", want, who,
                   cap, cap);
      n = cap;
    }
    if (have_range) {
      if (n < (uint32_t)r.lo) n = (uint32_t)r.lo;
      if (n > (uint32_t)r.hi) n = (uint32_t)r.hi;
    }
    if (n < RS_AUDIO_MIN_FRAMES) n = RS_AUDIO_MIN_FRAMES;
    prop_address a = {FOURCC('f', 's', 'i', 'z'), SCOPE_GLOBAL, 0};
    uint32_t v = n;
    int st = dw_AudioObjectSetPropertyData(dev, &a, 0, NULL, sizeof v, &v);
    if (st != noErr) rs_audio_log("%s: device %u: setting the buffer to %u frames failed (%d)", who, dev, n, st);
  }
  uint32_t applied = 0;
  rs_audio_dev_get(dev, FOURCC('f', 's', 'i', 'z'), &applied, sizeof applied);
  // the output keeps to its cap when it starts (out_frames), which may not be known yet (Learn & Play's host has it
  // once the stream is attached): what it reads back here is then RS_AUDIO_FRAMES as it was asked for
  if (dev == DEVICE_OUT && want && applied > cap) applied = cap;
  rs_audio_log("%s: device %u \"%s\": buffer %u frames (requested %u%s, range %.0f-%.0f, at most %u)", who, dev, name,
               applied, want, want ? "" : " = keep", r.lo, r.hi, cap);
  if (applied > cap)
    rs_audio_log("warning: %s: the device buffer (%u) is larger than %u: expect dropouts", who, applied, cap);
  return applied;
}

// The calling thread real-time through the backend, as its own audio threads are (rsl_audio_realtime: SCHED_RR, the
// portal, RTKit), for a thread that feeds a device: a period of FRAMES at RATE is not a setting here
void rs_audio_make_realtime(uint32_t frames, double rate, const char *who) {
  if (!frames || rate <= 0) return;
  if (dw_audio_thread_realtime() == 0) rs_audio_log("%s: real-time", who);
  else rs_audio_log("%s: not made real-time", who);
}
// Linux has no audio workgroups: a thread joins none
void rs_audio_wg_join(rs_audio_workgroup *s, AudioObjectID dev, const char *who) {
  (void)dev, (void)who;
  if (s) s->joined = 0;
}
void rs_audio_wg_leave(rs_audio_workgroup *s) {
  if (s) s->joined = 0;
}

static int cable_named(const dw_audio_input *in) {
  const char *vid = strcasestr(in->model, ":12BA:");  // "<product>:<VID>:<PID>": 12BA makes other game hardware too
  return strstr(in->name, "Rocksmith USB Guitar Adapter") || (vid && strtoul(vid + 6, NULL, 16) == 0xff) ||
         (strcasestr(in->name, "Rocksmith") && strcasestr(in->name, "Guitar Adapter"));  // (another system's name)
}

// Where a device goes in the list, as the Mac ranks it: the cable, an interface (a USB device that plays as well
// as records), the machine's own input, another (a USB microphone, a webcam), a virtual one (no hardware).
static int rank_of(const dw_audio_input *in) {
  if (cable_named(in)) return RS_AUDIO_RANK_CABLE;
  if (!in->usb) return in->card < 0 ? RS_AUDIO_RANK_VIRTUAL : RS_AUDIO_RANK_BUILT_IN;
  return in->outputs ? RS_AUDIO_RANK_INTERFACE : RS_AUDIO_RANK_OTHER;
}

// Inputs of one name told apart by the Mac's rule (rs_audio_name_number, rs_audio_input.h), as the game finds one by
// its name alone: the first by its uid keeps the name, a later one is "NAME 2"; never a cable. Not two identical
// interfaces alone: the inputs of one card have its name (a laptop's two microphones), and so have those the server
// makes of an interface's channels.
static void input_numbers(const dw_audio_input *list, int n, int *number) {
  const char *names[MAX_INPUTS], *uids[MAX_INPUTS];
  int at[MAX_INPUTS], m = 0;
  for (int i = 0; i < n; i++) {
    number[i] = 0;
    if (m < MAX_INPUTS && !cable_named(&list[i])) names[m] = list[i].name, uids[m] = list[i].uid, at[m++] = i;
  }
  for (int k = 0; k < m; k++) number[at[k]] = rs_audio_name_number(names, uids, m, k);
}

// One listing at a time: the game asks for its devices while the watch below lists them after a change, and a
// backend's listing is not made for two at once (PipeWire's keeps its state in one place: a second listing over it
// crashed in PipeWire). The captures of devices gone stop after it, outside it.
static pthread_mutex_t g_refresh_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_stopping[MAX_INPUTS];  // an entry's capture being stopped, outside the locks: not started meanwhile
static int g_stop_hung[MAX_INPUTS];  // and waited for 5 s already, in vain: not waited for again (stop_ended)
// The starts and stops of captures, by the game's calls and by the watch (keep_started), one at a time. Taken before
// g_inputs_lock; refresh_inputs stops the captures of entries gone without it (g_stopping keeps them apart).
static pthread_mutex_t g_capture_lock = PTHREAD_MUTEX_INITIALIZER;
static int hand_off_end(input_device *d);
static void hand_off_wait(void);

static void refresh_inputs(void) {
  if (!g_backend || !g_backend->inputs) return;
  enum { MAX_DEVICES = 16 };
  dw_audio_input list[MAX_DEVICES];
  pthread_mutex_lock(&g_refresh_lock);
  int n = g_backend->inputs(list, MAX_DEVICES);
  if (n > MAX_DEVICES) n = MAX_DEVICES;
  // The entries: (device, channel or -1), in the order the game is to list them.
  struct { int dev, channel; } entry[MAX_INPUTS];
  rs_audio_input settings[MAX_DEVICES];
  int number[MAX_DEVICES];
  input_numbers(list, n, number);
  int count = 0, budget = rs_audio_entries_budget();
  for (int i = 0; i < n; i++) rs_audio_input_for(list[i].name, &settings[i]);
  if (budget > 0) {
    int rank[MAX_DEVICES], want[MAX_DEVICES], got[MAX_DEVICES];
    for (int i = 0; i < n; i++) {
      rank[i] = rank_of(&list[i]);
      want[i] = rank[i] == RS_AUDIO_RANK_INTERFACE && settings[i].channel < 0 && list[i].channels >= 2 ? list[i].channels : 1;
    }
    rs_audio_entry_counts(rank, want, n, budget, got);
    for (int r = 0; r < RS_AUDIO_RANKS; r++)
      for (int i = 0; i < n; i++)
        for (int c = 0; rank[i] == r && c < got[i] && count < MAX_INPUTS; c++) entry[count].dev = i, entry[count++].channel = got[i] < 2 ? -1 : c;
  } else {
    for (int i = 0; i < n && count < MAX_INPUTS; i++) entry[count].dev = i, entry[count++].channel = -1;
  }
  pthread_mutex_lock(&g_inputs_lock);
  int was[MAX_INPUTS], now[MAX_INPUTS] = {0}, known = g_ninputs;  // (each entry's presence written once, at the end)
  for (int i = 0; i < g_ninputs; i++) was[i] = g_inputs[i].present;
  for (int k = 0; k < count; k++) {
    const dw_audio_input *in = &list[entry[k].dev];
    char uid[sizeof g_inputs[0].uid];
    if (entry[k].channel < 0) snprintf(uid, sizeof uid, "%s", in->uid);
    else snprintf(uid, sizeof uid, "%.190s#%d", in->uid, entry[k].channel + 1);
    int at = -1;
    for (int i = 0; i < g_ninputs; i++)
      if (!strcmp(g_inputs[i].uid, uid)) at = i;
    if (at < 0 && g_ninputs < MAX_INPUTS) {
      at = g_ninputs++;
      memset(&g_inputs[at], 0, sizeof g_inputs[at]);
      g_inputs[at].frames = 128;     // an input's buffer on the Mac
      g_inputs[at].volume = 0.375f;  // where the game starts a device
      g_inputs[at].gain = 1.0f;
    }
    if (at < 0) continue;
    input_device *d = &g_inputs[at];
    d->info = *in;
    snprintf(d->uid, sizeof d->uid, "%s", uid);
    d->channel = entry[k].channel;
    char name[sizeof in->name + 12];
    snprintf(name, sizeof name, "%s", in->name);
    rs_audio_number_name(name, sizeof name, number[entry[k].dev]);
    if (d->channel < 0) snprintf(d->name, sizeof d->name, "%s", name);
    else snprintf(d->name, sizeof d->name, "%.150s channel %d", name, d->channel + 1);
    // What the game hears of it: the entry's channel; else the one the settings name, of a device it then takes
    // as of one channel; else the device as it is, of which the game reads the first (or the second: its
    // MonoToStereoChannel).
    d->take = d->channel >= 0 ? d->channel : rs_audio_input_channel(&settings[entry[k].dev], (uint32_t)in->channels, in->name);
    d->shown = d->take >= 0 ? 1 : in->channels;
    d->fixed = settings[entry[k].dev].gain;
    d->order = k;
    now[at] = 1;
  }
  // An entry gone from the list loses its UID string, unless the game has it open (a procedure on it): back, it has a
  // new one, which the game's device scan takes for a device it has not tried (it tells devices apart by the string's
  // pointer; one it failed to open is not tried again). One the game has open keeps it until the game closes it: back
  // before the game has seen it gone (it looks at its list once a second at most), it is the device the game has open,
  // and its capture starts again (keep_started), where a new string would have it opened a second time, the first
  // unheard.
  char moved[MAX_INPUTS][160];
  int nmoved = 0;
  for (int i = 0; i < g_ninputs; i++) {
    g_inputs[i].present = now[i];
    if (!g_inputs[i].present && !g_inputs[i].proc) g_inputs[i].uid_string = NULL;
    if (i < known && !was[i] && now[i]) g_inputs[i].failing = 0, g_inputs[i].retry_ns = 0;  // (back: tried at once)
    if (i < known && was[i] != g_inputs[i].present && nmoved < MAX_INPUTS)
      snprintf(moved[nmoved++], sizeof moved[0], "input \"%.100s\" (device 0x%x): %s", g_inputs[i].name, DEVICE_IN(i),
               g_inputs[i].present ? "back" : g_inputs[i].capture ? "gone, its capture stopped" : "gone");
  }
  // An entry whose device has gone while it was open: its capture ends here (the game is told its device list has
  // changed, finds the device gone, and can stop nothing on what is no device any more).
  void *gone[MAX_INPUTS];
  int ngone = 0, gone_at[MAX_INPUTS], handed = 0;
  for (int i = 0; i < g_ninputs; i++)
    if (!g_inputs[i].present && g_inputs[i].capture) {
      gone_at[ngone] = i, gone[ngone++] = g_inputs[i].capture, g_inputs[i].capture = NULL;
      handed |= hand_off_end(&g_inputs[i]);
      g_stopping[i] = 1;
    }
  pthread_mutex_unlock(&g_inputs_lock);
  pthread_mutex_unlock(&g_refresh_lock);
  for (int i = 0; i < nmoved; i++) fprintf(stderr, "[audio] %s\n", moved[i]);  // (rare: always said)
  if (handed) hand_off_wait();
  for (int i = 0; i < ngone; i++) {
    g_backend->capture_stop(gone[i]);
    pthread_mutex_lock(&g_inputs_lock);
    g_stopping[gone_at[i]] = 0, g_stop_hung[gone_at[i]] = 0;
    pthread_mutex_unlock(&g_inputs_lock);
  }
}

// What the game's list would be now, as one number: which entries are there.
static uint64_t inputs_signature(void) {
  uint64_t h = 1469598103934665603ull;
  pthread_mutex_lock(&g_inputs_lock);
  for (int i = 0; i < g_ninputs; i++)
    if (g_inputs[i].present) h = (h ^ (uint64_t)(i + 1) ^ ((uint64_t)g_inputs[i].order << 8)) * 1099511628211ull;
  pthread_mutex_unlock(&g_inputs_lock);
  return h;
}

// An input's level, as the Mac app has it. The game sets a level from 0 to 1 on a device ('volm'): calibration
// raises it in small steps until the meter is right, and a profile keeps it. The Real Tone Cable has a control of
// its own for it (18 dB of range on its USB mixer), and the game's level is that control's place in its range, as
// CoreAudio's volume scalar is. On any other input the hardware's level is the player's own setting, or there is
// none: there the level is a gain of ours on what is captured, 0.375 (where the game starts a device) being
// unity and 1 being +24 dB, and it counts once calibration has run with it (rs_audio_input.h: a level saved
// before then meant nothing). RS_AUDIO_INPUT_LEVEL=0: no gain of ours.
static int is_cable(const input_device *d) { return strstr(d->info.name, "Rocksmith USB") != NULL; }
static int hardware_level(const input_device *d) {
  float level;
  return is_cable(d) && g_backend && g_backend->level_get && g_backend->level_set && g_backend->level_get(&d->info, &level);
}
// D's gain made what its level is now (the game's set of it, and a start's, one after the other: the last level wins)
static void gain_update(input_device *d) {
  int hardware = hardware_level(d);
  pthread_mutex_lock(&g_inputs_lock);
  d->gain = hardware || !rs_audio_level_on() ? 1.0f : rs_audio_level_applied(d->volume);
  pthread_mutex_unlock(&g_inputs_lock);
}

static input_device *input_of(uint32_t obj) {
  uint32_t i = obj - DEVICE_IN(0);
  return i < (uint32_t)g_ninputs && g_inputs[i].present ? &g_inputs[i] : NULL;
}

static int audio_log(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_AUDIO_LOG");
    on = e && *e && *e != '0';
  }
  return on;
}

static const char *fourcc(uint32_t v, char *buf) {
  for (int i = 0; i < 4; i++) {
    unsigned char c = (unsigned char)(v >> (24 - 8 * i));
    buf[i] = c >= 32 && c < 127 ? (char)c : '.';
  }
  buf[4] = 0;
  return buf;
}

// Each distinct question once: what (get, set, size, has), of which object, which property.
static void note(const char *what, uint32_t obj, const prop_address *a, int answered) {
  static struct {
    uint32_t obj, sel, scope;
    char what;
  } seen[256];
  static _Atomic int nseen;
  if (answered && !audio_log()) return;
  int n = atomic_load(&nseen);
  for (int i = 0; i < n; i++)
    if (seen[i].obj == obj && seen[i].sel == a->selector && seen[i].scope == a->scope && seen[i].what == what[0]) return;
  if (n < 256 && atomic_compare_exchange_strong(&nseen, &n, n + 1)) seen[n].obj = obj, seen[n].sel = a->selector, seen[n].scope = a->scope, seen[n].what = what[0];
  char s[5], c[5];
  fprintf(stderr, "[audio] %s '%s' (%s, element %u) of object 0x%x%s\n", what, fourcc(a->selector, s), fourcc(a->scope, c),
          a->element, obj, answered ? "" : ": no answer here");
}

static stream_format device_format(void) {
  // 32-bit float, packed, native endian, both channels in one buffer: what a device's stream is on the Mac
  stream_format f = {g_rate, FOURCC('l', 'p', 'c', 'm'), 0x1 | 0x8, 8, 1, 8, 2, 32, 0};
  return f;
}

#define PUT(T, v)                                \
  do {                                           \
    if (*size < sizeof(T)) return kBadPropertySize; \
    T value_ = (v);                              \
    memcpy(out, &value_, sizeof(T));             \
    *size = sizeof(T);                           \
    return noErr;                                \
  } while (0)

// An input device's answers. Its one stream is 32-bit float, the channels interleaved, as CoreAudio presents any
// device; the backend converts what the hardware gives.
static int get_input(input_device *d, uint32_t obj, const prop_address *a, uint32_t *size, void *out) {
  int input = a->scope != SCOPE_OUTPUT;  // nothing in the output scope
  stream_format f = {g_rate, FOURCC('l', 'p', 'c', 'm'), 0x1 | 0x8, 4u * (uint32_t)d->shown, 1,
                     4u * (uint32_t)d->shown, (uint32_t)d->shown, 32, 0};
  switch (a->selector) {
    case FOURCC('l', 'n', 'a', 'm'): PUT(void *, dw_cf_string(d->name));
    case FOURCC('l', 'm', 'a', 'k'): PUT(void *, dw_cf_string(d->info.maker));
    case FOURCC('u', 'i', 'd', ' '): {  // the same string each time while the entry stays (RS_AUDIO_STABLE_UIDS, as the Mac's)
      if (!rs_audio_env_on("RS_AUDIO_STABLE_UIDS", 1)) PUT(void *, dw_cf_string(d->uid));
      pthread_mutex_lock(&g_inputs_lock);
      if (d->present && !d->uid_string) d->uid_string = dw_cf_const_string(d->uid);
      void *uid = d->present ? d->uid_string : NULL;  // (gone since input_of looked: none)
      pthread_mutex_unlock(&g_inputs_lock);
      if (!uid) return kBadObject;
      PUT(void *, uid);
    }
    case FOURCC('m', 'u', 'i', 'd'):
      if (!d->info.model[0]) return kUnknownProperty;
      PUT(void *, dw_cf_string(d->info.model));
    case FOURCC('t', 'r', 'a', 'n'):
      PUT(uint32_t, d->info.usb ? FOURCC('u', 's', 'b', ' ') : d->info.card < 0 ? FOURCC('v', 'i', 'r', 't') : FOURCC('b', 'l', 't', 'n'));
    case FOURCC('l', 'i', 'v', 'n'): PUT(uint32_t, 1);
    case FOURCC('g', 'o', 'i', 'n'): PUT(uint32_t, d->capture != NULL);
    case FOURCC('n', 's', 'r', 't'): PUT(double, g_rate);
    case FOURCC('n', 's', 'r', '#'): {
      struct { double lo, hi; } range = {g_rate, g_rate};
      if (*size < sizeof range) return kBadPropertySize;
      memcpy(out, &range, sizeof range);
      *size = sizeof range;
      return noErr;
    }
    case FOURCC('f', 's', 'i', 'z'): PUT(uint32_t, d->frames);
    case FOURCC('f', 's', 'z', '#'): {
      struct { double lo, hi; } range = {16, 4096};
      if (*size < sizeof range) return kBadPropertySize;
      memcpy(out, &range, sizeof range);
      *size = sizeof range;
      return noErr;
    }
    case FOURCC('s', 'a', 'f', 't'):
    case FOURCC('l', 't', 'n', 'c'): PUT(uint32_t, 0);
    case FOURCC('s', 't', 'm', '#'):
      if (a->scope == SCOPE_OUTPUT) {
        *size = 0;
        return noErr;
      }
      PUT(uint32_t, STREAM_IN(obj - DEVICE_IN(0)));
    case FOURCC('s', 'l', 'a', 'y'): {
      if (*size < 24) return kBadPropertySize;
      struct { uint32_t count; audio_buffer buffer; } list = {a->scope == SCOPE_INPUT ? 1u : 0u, {a->scope == SCOPE_INPUT ? (uint32_t)d->shown : 0u, 0, NULL}};
      memcpy(out, &list, 24);
      *size = 24;
      return noErr;
    }
    case FOURCC('s', 'f', 'm', 't'):
    case FOURCC('p', 'f', 't', ' '):  // the hardware's own format: the same, as far as the game is told
      if (!input) return kUnknownProperty;
      PUT(stream_format, f);
    case FOURCC('v', 'o', 'l', 'm'): {  // the input's level: the cable's own control, or what the game last set
      if (!input) return kUnknownProperty;
      float level = d->volume;
      if (hardware_level(d) && g_backend->level_get(&d->info, &level)) d->volume = level;
      PUT(float, level);
    }
  }
  return kUnknownProperty;
}

static int get(uint32_t obj, const prop_address *a, uint32_t *size, void *out) {
  uint32_t sel = a->selector;
  if (obj == SYSTEM) {
    switch (sel) {
      case FOURCC('d', 'e', 'v', '#'): {  // the devices: the inputs, then the output
        refresh_inputs();
        uint32_t list[MAX_INPUTS + 1], n = 0;
        for (int place = 0; place < MAX_INPUTS; place++)  // in the list's order, whenever each entry first came
          for (int i = 0; i < g_ninputs; i++)
            if (g_inputs[i].present && g_inputs[i].order == place) list[n++] = DEVICE_IN(i);
        list[n++] = DEVICE_OUT;
        if (*size < n * 4) n = *size / 4;
        memcpy(out, list, n * 4);
        *size = n * 4;
        return noErr;
      }
      case FOURCC('d', 'O', 'u', 't'):                               // the default output
      case FOURCC('s', 'O', 'u', 't'): PUT(uint32_t, DEVICE_OUT);   // and the one for alerts
      case FOURCC('d', 'I', 'n', ' '):                               // the default input: the first, or none (kAudioObjectUnknown)
        refresh_inputs();
        for (int i = 0; i < g_ninputs; i++)
          if (g_inputs[i].present && g_inputs[i].order == 0) PUT(uint32_t, DEVICE_IN(i));
        PUT(uint32_t, 0);
    }
    return kUnknownProperty;
  }
  if (input_of(obj)) return get_input(input_of(obj), obj, a, size, out);
  if (obj >= STREAM_IN(0) && obj < STREAM_IN(MAX_INPUTS) && input_of(obj - STREAM_IN(0) + DEVICE_IN(0))) {
    input_device *d = input_of(obj - STREAM_IN(0) + DEVICE_IN(0));
    stream_format f = {g_rate, FOURCC('l', 'p', 'c', 'm'), 0x1 | 0x8, 4u * (uint32_t)d->shown, 1,
                       4u * (uint32_t)d->shown, (uint32_t)d->shown, 32, 0};
    switch (sel) {
      case FOURCC('l', 't', 'n', 'c'): PUT(uint32_t, 0);
      case FOURCC('s', 'd', 'i', 'r'): PUT(uint32_t, 1);  // an input stream
      case FOURCC('s', 'c', 'h', 'n'): PUT(uint32_t, 1);
      case FOURCC('s', 'f', 'm', 't'):
      case FOURCC('p', 'f', 't', ' '): PUT(stream_format, f);
    }
    return kUnknownProperty;
  }
  if (obj == STREAM_OUT) {
    switch (sel) {
      case FOURCC('l', 't', 'n', 'c'): PUT(uint32_t, 0);
      case FOURCC('s', 'd', 'i', 'r'): PUT(uint32_t, 0);  // an output stream
      case FOURCC('s', 'c', 'h', 'n'): PUT(uint32_t, 1);  // its first channel
      case FOURCC('s', 'f', 'm', 't'):
      case FOURCC('p', 'f', 't', ' '): PUT(stream_format, device_format());
    }
    return kUnknownProperty;
  }
  if (obj != DEVICE_OUT) return kBadObject;
  int output = a->scope != SCOPE_INPUT;  // this device has nothing in the input scope
  switch (sel) {
    case FOURCC('l', 'n', 'a', 'm'): PUT(void *, dw_cf_string("Speakers"));            // its name, a CFString the asker releases
    case FOURCC('l', 'm', 'a', 'k'): PUT(void *, dw_cf_string("RS Re-ARMed"));
    case FOURCC('u', 'i', 'd', ' '): {
      static void *uid;
      if (!uid) uid = dw_cf_const_string("rs-rearmed-output");  // (the game's thread alone asks for it)
      PUT(void *, uid);
    }
    case FOURCC('t', 'r', 'a', 'n'): PUT(uint32_t, FOURCC('b', 'l', 't', 'n'));        // built in
    case FOURCC('l', 'i', 'v', 'n'): PUT(uint32_t, 1);                                  // alive
    case FOURCC('g', 'o', 'i', 'n'): PUT(uint32_t, 0);                                  // not running for anyone else
    case FOURCC('n', 's', 'r', 't'): PUT(double, g_rate);
    case FOURCC('n', 's', 'r', '#'): {                                                  // the rates it can run at: one
      struct { double lo, hi; } range = {g_rate, g_rate};
      if (*size < sizeof range) return kBadPropertySize;
      memcpy(out, &range, sizeof range);
      *size = sizeof range;
      return noErr;
    }
    case FOURCC('f', 's', 'i', 'z'): PUT(uint32_t, out_frames());
    case FOURCC('f', 's', 'z', '#'): {
      struct { double lo, hi; } range = {16, 4096};
      if (*size < sizeof range) return kBadPropertySize;
      memcpy(out, &range, sizeof range);
      *size = sizeof range;
      return noErr;
    }
    case FOURCC('s', 'a', 'f', 't'):
    case FOURCC('l', 't', 'n', 'c'): PUT(uint32_t, 0);
    case FOURCC('s', 't', 'm', '#'):
      if (!output || a->scope == SCOPE_GLOBAL) {
        if (a->scope == SCOPE_GLOBAL) PUT(uint32_t, STREAM_OUT);
        *size = 0;
        return noErr;
      }
      PUT(uint32_t, STREAM_OUT);
    case FOURCC('s', 'l', 'a', 'y'): {  // the channels in a scope, as a list of buffers
      if (*size < 24) return kBadPropertySize;
      struct { uint32_t count; audio_buffer buffer; } list = {a->scope == SCOPE_OUTPUT ? 1u : 0u, {a->scope == SCOPE_OUTPUT ? 2u : 0u, 0, NULL}};
      memcpy(out, &list, 24);
      *size = 24;
      return noErr;
    }
    case FOURCC('s', 'f', 'm', 't'):
    case FOURCC('p', 'f', 't', ' '):
      if (!output) return kUnknownProperty;
      PUT(stream_format, device_format());
    case FOURCC('d', 'c', 'h', '2'): {  // the two channels for stereo
      if (*size < 8) return kBadPropertySize;
      uint32_t pair[2] = {1, 2};
      memcpy(out, pair, 8);
      *size = 8;
      return noErr;
    }
  }
  return kUnknownProperty;
}

int dw_AudioObjectGetPropertyData(uint32_t obj, const prop_address *a, uint32_t qsize, const void *q, uint32_t *size, void *out) {
  (void)qsize, (void)q;
  int r = get(obj, a, size, out);
  // The device scan (0x10133ccb0) releases the UID it asked for even when the read failed (0x10133d840): an entry gone
  // between its reads of the list and of the UID. An empty string in its place, which CFRelease leaves, as the Mac's.
  static void *no_uid;
  if (r != noErr && a->selector == FOURCC('u', 'i', 'd', ' ') && size && *size >= sizeof(void *) && out) {
    if (!no_uid) no_uid = dw_cf_const_string("");
    memcpy(out, &no_uid, sizeof(void *));
  }
  note("get", obj, a, r == noErr);
  return r;
}
DW_FUNCTION("_AudioObjectGetPropertyData", dw_AudioObjectGetPropertyData);

void dw_CFRelease(void *object);

int dw_AudioObjectGetPropertyDataSize(uint32_t obj, const prop_address *a, uint32_t qsize, const void *q, uint32_t *size) {
  (void)qsize, (void)q;
  uint8_t buf[256];
  uint32_t n = sizeof buf;
  int r = get(obj, a, &n, buf);
  if (r == noErr && n == sizeof(void *) && (a->selector == FOURCC('l', 'n', 'a', 'm') || a->selector == FOURCC('l', 'm', 'a', 'k') || a->selector == FOURCC('u', 'i', 'd', ' ') || a->selector == FOURCC('m', 'u', 'i', 'd')))
    dw_CFRelease(*(void **)buf);  // the string made for the size alone
  *size = r == noErr ? n : 0;
  note("size of", obj, a, r == noErr);
  return r;
}
DW_FUNCTION("_AudioObjectGetPropertyDataSize", dw_AudioObjectGetPropertyDataSize);

unsigned char dw_AudioObjectHasProperty(uint32_t obj, const prop_address *a) {
  uint8_t buf[256];
  uint32_t n = sizeof buf;
  int r = get(obj, a, &n, buf);
  if (r == noErr && n == sizeof(void *) && (a->selector == FOURCC('l', 'n', 'a', 'm') || a->selector == FOURCC('l', 'm', 'a', 'k') || a->selector == FOURCC('u', 'i', 'd', ' ') || a->selector == FOURCC('m', 'u', 'i', 'd')))
    dw_CFRelease(*(void **)buf);
  note("has", obj, a, 1);
  return r == noErr;
}
DW_FUNCTION("_AudioObjectHasProperty", dw_AudioObjectHasProperty);

int dw_AudioObjectSetPropertyData(uint32_t obj, const prop_address *a, uint32_t qsize, const void *q, uint32_t size, const void *in) {
  (void)qsize, (void)q;
  int r = kUnknownProperty;
  if (obj == SYSTEM && a->selector == FOURCC('r', 'n', 'l', 'p')) r = noErr;  // the run loop for notifications: there is none to choose
  else if (obj == DEVICE_OUT && a->selector == FOURCC('f', 's', 'i', 'z') && size == 4) {
    uint32_t frames;
    memcpy(&frames, in, 4);
    if (frames >= 16 && frames <= 4096) g_frames = frames, r = noErr;
    else r = kUnspecified;
  } else if ((obj == DEVICE_OUT || input_of(obj)) && a->selector == FOURCC('n', 's', 'r', 't') && size == 8) {
    double rate;
    memcpy(&rate, in, 8);
    r = rate == g_rate ? noErr : kUnspecified;  // one rate
  } else if (input_of(obj) && a->selector == FOURCC('f', 's', 'i', 'z') && size == 4) {
    uint32_t frames;
    memcpy(&frames, in, 4);
    if (frames >= 16 && frames <= 4096) input_of(obj)->frames = frames, r = noErr;
    else r = kUnspecified;
  } else if (input_of(obj) && a->selector == FOURCC('v', 'o', 'l', 'm') && size == 4) {
    input_device *d = input_of(obj);
    float level;
    memcpy(&level, in, 4);
    if (level < 0) level = 0;
    if (level > 1) level = 1;
    pthread_mutex_lock(&g_inputs_lock);
    d->volume = level, d->given = level, d->level_given = 1;
    pthread_mutex_unlock(&g_inputs_lock);
    if (hardware_level(d)) g_backend->level_set(&d->info, level);
    else if (rs_audio_level_on()) rs_audio_level_set((uintptr_t)d, level);  // (a run of these is calibration)
    gain_update(d);
    if (audio_log()) fprintf(stderr, "[audio] input \"%s\": level %.3f (%s)\n", d->name, (double)level, hardware_level(d) ? "the hardware's control" : "a gain of ours");
    r = noErr;
  }
  note("set", obj, a, r == noErr);
  return r;
}
DW_FUNCTION("_AudioObjectSetPropertyData", dw_AudioObjectSetPropertyData);

// Listeners. The game asks to be told when the system's list of devices changes ('dev#' of the system object),
// and then reads the list again: a cable or an interface plugged in or pulled out while it runs. CoreAudio calls
// such a listener on a thread of its own; so does this, from a watcher that asks the backend a few times a second
// whether an input may have come or gone, counts the entries again when it says so, and calls the listeners when
// the list is another. Other listeners are taken and kept: nothing else changes here that they would hear of.
#define MAX_LISTENERS 8
static struct {
  listener_proc proc;
  void *client;
} g_listeners[MAX_LISTENERS];
static pthread_mutex_t g_listeners_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int g_watching;
static unsigned g_changes_seen;  // the backend's count when the game began to listen: what comes after is news
static _Atomic uint64_t g_told;  // the list as the game was last told of it, or as it was when it began to listen
static _Atomic int64_t g_again_ns;  // when the game is told once more of the last change (watch_devices), or 0
static void keep_started(void);

// The game's listeners called: its list of devices has changed
static void tell_listeners(void) {
  static const prop_address devices = {FOURCC('d', 'e', 'v', '#'), SCOPE_GLOBAL, 0};
  for (int i = 0; i < MAX_LISTENERS; i++) {
    pthread_mutex_lock(&g_listeners_lock);
    listener_proc proc = g_listeners[i].proc;
    void *client = g_listeners[i].client;
    pthread_mutex_unlock(&g_listeners_lock);
    if (proc) proc(SYSTEM, 1, &devices, client);
  }
}

// The watch: the game told when its list of inputs changes, and the inputs it has started kept running (keep_started).
// The list told is compared with the one the game was last told of, not with the one before this listing: the game's
// own reads of its list list the devices too (get), and a change they saw first would otherwise never be told. Each
// time it is told once more 1.5 s on: the game clears its mark of a change once it has looked at its list (0x10133cbe0,
// once a second at most), so one told while it looks is lost, and a device that came meanwhile would not be opened
// till the next change. A look at a list that has not changed opens and closes nothing.
static void *watch_devices(void *arg) {
  (void)arg;
  pthread_setname_np(pthread_self(), "rs-audio-watch");
  unsigned seen = g_changes_seen;
  for (;;) {
    struct timespec nap = {0, 400000000};
    nanosleep(&nap, NULL);
    const dw_audio_backend *backend = g_backend;
    if (!backend) continue;
    unsigned now = backend->changes ? backend->changes() : seen;
    if (now == seen) {
      keep_started();
      int64_t again = atomic_load(&g_again_ns);
      if (again && edge_now() >= again && atomic_compare_exchange_strong(&g_again_ns, &again, 0)) {
        if (audio_log()) fprintf(stderr, "[audio] the game is told once more that its inputs have changed\n");
        tell_listeners();
      }
      continue;
    }
    nanosleep(&nap, NULL);  // a device's nodes come one after another: the list once they are all there
    seen = backend->changes();
    refresh_inputs();
    keep_started();
    uint64_t signature = inputs_signature();
    if (atomic_exchange(&g_told, signature) == signature) continue;
    if (audio_log()) fprintf(stderr, "[audio] the inputs have changed: the game is told\n");
    tell_listeners();
    // (not with a new UID string at each read, RS_AUDIO_STABLE_UIDS=0: each look opens every device again)
    atomic_store(&g_again_ns, rs_audio_env_on("RS_AUDIO_STABLE_UIDS", 1) ? edge_now() + 1500000000LL : 0);
  }
  return NULL;
}

int dw_AudioObjectAddPropertyListener(uint32_t obj, const prop_address *a, listener_proc proc, void *client) {
  note("listen for", obj, a, 1);
  if (obj != SYSTEM || a->selector != FOURCC('d', 'e', 'v', '#') || !proc) return noErr;
  pthread_mutex_lock(&g_listeners_lock);
  for (int i = 0; i < MAX_LISTENERS; i++)
    if (!g_listeners[i].proc) {
      g_listeners[i].proc = proc, g_listeners[i].client = client;
      break;
    }
  pthread_mutex_unlock(&g_listeners_lock);
  refresh_inputs();
  atomic_store(&g_told, inputs_signature());
  atomic_store(&g_again_ns, 0);  // (a listener begins with the list as it is)
  if (!atomic_exchange(&g_watching, 1)) {
    g_changes_seen = g_backend && g_backend->changes ? g_backend->changes() : 0;
    pthread_t t;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1 << 20);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &attr, watch_devices, NULL)) atomic_store(&g_watching, 0);
    pthread_attr_destroy(&attr);
  }
  return noErr;
}
DW_FUNCTION("_AudioObjectAddPropertyListener", dw_AudioObjectAddPropertyListener);

int dw_AudioObjectRemovePropertyListener(uint32_t obj, const prop_address *a, listener_proc proc, void *client) {
  if (obj == SYSTEM && a->selector == FOURCC('d', 'e', 'v', '#')) {
    pthread_mutex_lock(&g_listeners_lock);
    for (int i = 0; i < MAX_LISTENERS; i++)
      if (g_listeners[i].proc == proc && g_listeners[i].client == client) g_listeners[i].proc = NULL;
    pthread_mutex_unlock(&g_listeners_lock);
  }
  return noErr;
}
DW_FUNCTION("_AudioObjectRemovePropertyListener", dw_AudioObjectRemovePropertyListener);

// A device's own I/O procedure: the guitar's input. The game makes one on an input device and starts it; from then
// it is called on the backend's audio thread with each buffer the device captured, as CoreAudio calls it: the
// input as a list of one buffer, and no output (or on the output's thread, as it asks: the hand-over, below). One on
// the output device is taken and never called: the game's sound goes through the graph below.
static void pace_push(pace *p, const float *samples, uint32_t frames);
static uint32_t pace_channels(const pace *p);
static void input_captured(void *ctx, const float *samples, uint32_t frames) {
  input_device *d = ctx;
  io_proc proc = d->proc;
  if (!proc) return;
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  time_stamp when = {.sample_time = d->sample, .host_time = (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec,
                     .rate_scalar = 1.0, .flags = 1 | 2 | 4};
  // What the game hears: one channel of what was captured, where the entry is of one; the level's gain and the
  // settings', kept within -1 and 1 as an interface's converter keeps a sample.
  float *heard = d->heard;
  uint32_t channels = (uint32_t)d->info.channels, shown = (uint32_t)d->shown, clips = 0;
  float gain = d->gain * d->fixed, peak = 0;
  if (!heard || frames > 4096) {
    // (no room: as captured)
  } else if (d->take >= 0) {
    for (uint32_t i = 0; i < frames; i++) heard[i] = rs_audio_input_apply(samples[i * channels + (uint32_t)d->take], gain, &peak, &clips);
    samples = heard;
  } else if (gain != 1.0f) {
    for (uint32_t i = 0; i < frames * channels; i++) heard[i] = rs_audio_input_apply(samples[i], gain, &peak, &clips);
    samples = heard;
  }
  // The loudest the game heard each second, and the samples clipped, as the Mac's log has them (the level's gain
  // included: calibration's work is seen in it)
  if (samples == heard) {
    rs_audio_input_note(&d->stats, peak, clips, frames);
    rs_audio_input_report(&d->stats, 48000, d->name);
  }
  if (edge_trace()) {
    static int64_t last;
    int64_t t = edge_now();
    for (uint32_t i = 0; i < frames && t - last > 300000000; i++)
      if (samples[i * shown] > 0.1f || samples[i * shown] < -0.1f) {
        last = t;
        atomic_store(&g_edge_in, t);
      }
  }
  if (d->paced) {  // kept for the hand-over, as the game is to hear it (its channels as the input started)
    if (shown == pace_channels(d->pace)) pace_push(d->pace, samples, frames);
    return;
  }
  struct { uint32_t count; audio_buffer buffer; } input = {1, {shown, frames * 4u * shown, (void *)(uintptr_t)samples}};
  struct { uint32_t count; audio_buffer buffer; } output = {0, {0, 0, NULL}};
  proc(DEVICE_IN(d - g_inputs), &when, &input, &when, &output, &when, d->client);
  d->sample += frames;
}

// --- the hand-over ---
// Where a backend's input comes on a clock or a thread of its own, apart from its output's (hand_input: PulseAudio,
// whose server times the input's fragments and the output's requests apart; ALSA's cards, each read by a thread of
// its own), what an input captures is not handed to the game as it comes. The layer keeps it, as the game is to hear
// it, and hands it over on the output's thread before the game's sound engine renders (graph_render): one of the
// input's buffers for each buffer's worth of frames the output asks for. The engine then finds in the game's queue
// what a block reads each time it renders, where an input that came as it pleased left it a slot short or a slot
// over by turns, which the queue's reader ran empty on or dropped (and the queue's reader keeps no slot beyond what a
// block reads: dw_audio_input_handed). Measured on a Linux Mint PC through PulseAudio, the input came 48 to 96
// frames at a time and the output asked for 128, and the queue ran empty or trimmed a few times to some thousands of
// times a minute, by the start.
//
// The hand-over starts once two of the input's buffers are kept, fading in. A buffer short when the output asks (the
// input late, or its clock slower than the output's) is made of the last one handed, played back and forth (backwards,
// crossfaded into it forwards: it begins where that one ended and ends where the next begins), up to eight in a row;
// where the input has stopped (nothing for 25 ms), the next fades to silence, and the hand-over starts again from two
// buffers kept. Buffers never needed (the least kept when the output asked, over two seconds at a time, a buffer or
// more over what a hand-over takes, twice running: the input's clock faster, or the input come in a lump) are given up,
// crossfaded into what follows; a buffer short within ten seconds of that doubles the time before the next are given
// up, to a minute at most. More than twelve kept (the output held up while the input went on) skips to the newest two,
// crossfaded. The ring keeps 0.68 s: an input whose output has stopped asking starts again from what comes once it asks
// again.
//
// The game's I/O procedure is then called on the output's thread, a mod's hooks on it with it (si_io's), with a
// buffer of the layer's own that it may change in place. RS_AUDIO_INPUT_HAND_OVER=0: every input handed to the game as
// it comes, as with PipeWire and JACK. With RS_AUDIO_LOG the log has, about every five seconds
// when it changes and once a minute, how much was kept when the output asked, and the buffers made up, given up and
// skipped.
#define PACE_CAP 32768u  // frames kept at most (0.68 s): a power of two
#define PACE_MAX_SLOT 1024u
#define PACE_FAR 12u                     // buffers kept over which the hand-over skips to the newest two
#define PACE_WINDOW_NS 2000000000LL      // the time over which the least kept is looked at
#define PACE_AGAIN_NS 10000000000LL      // a buffer short this soon after some were given up: wait longer next time
#define PACE_HOLD_MAX 32u                // windows, at most, that buffers go unneeded before they are given up
#define PACE_MADE_MAX 8u                 // buffers made up in a row at most
#define PACE_QUIET_NS 25000000LL         // the input stopped: nothing has come for this long (PulseAudio's pieces
                                         // came up to 16 ms apart on the Linux Mint PC)
struct pace {
  float *ring;               // PACE_CAP frames of `channels`
  float *out, *last;         // the buffer handed, and the last one as it was handed (the game may change its own)
  uint32_t channels, slot;   // as the input started: the game's channels and its buffer's frames
  uint32_t room;             // the channels the ring was made for
  _Atomic uint64_t w, r;     // frames ever kept, and ever handed over or given up
  _Atomic int64_t written;   // when the newest came (ns)
  _Atomic unsigned long lost;  // frames that found the ring full (no output asking), thrown away
  // the output's thread's alone, from here
  unsigned long lost_seen;
  uint32_t credit;           // frames the output has asked for that no buffer has been handed for yet
  int primed, last_ok, fade_in, short_window;
  uint32_t shorts;           // buffers made up in a row
  uint32_t drop, spare, hold, drop_least;  // buffers to give up next; windows they went unneeded; how many it takes
  uint64_t lo;               // the least kept when the output asked, this window
  uint64_t rlo, rhi, rsum, rn;  // and the least, most and mean over this report's time
  int64_t window_ns, report_ns, told_ns, dropped_ns;
  unsigned long made, dropped, skipped, restarts;
  unsigned told[3];
  unsigned long told_counts;
};
static _Atomic unsigned g_hand_seq;  // odd while the output's thread hands over: a stop waits for it to end
static _Atomic int g_handing_any;    // the entries handed over as the output asks
void (*dw_audio_input_handed)(int64_t arrived_ns);

static uint32_t pace_channels(const pace *p) { return p ? p->channels : 0; }

// The input's capture thread: FRAMES more, kept where there is room (none: thrown away, and counted)
static void pace_push(pace *p, const float *samples, uint32_t frames) {
  uint64_t w = atomic_load_explicit(&p->w, memory_order_relaxed), r = atomic_load_explicit(&p->r, memory_order_acquire);
  if (frames > PACE_CAP / 2 || w - r + frames > PACE_CAP) {
    atomic_fetch_add_explicit(&p->lost, frames, memory_order_relaxed);
    return;
  }
  for (uint32_t i = 0; i < frames;) {
    uint32_t at = (uint32_t)((w + i) & (PACE_CAP - 1)), n = PACE_CAP - at < frames - i ? PACE_CAP - at : frames - i;
    memcpy(p->ring + (size_t)at * p->channels, samples + (size_t)i * p->channels, (size_t)n * p->channels * sizeof(float));
    i += n;
  }
  atomic_store_explicit(&p->written, edge_now(), memory_order_relaxed);
  atomic_store_explicit(&p->w, w + frames, memory_order_release);
}

// A buffer's worth from frame FROM of the ring
static void pace_read(const pace *p, uint64_t from, float *dst) {
  for (uint32_t i = 0; i < p->slot;) {
    uint32_t at = (uint32_t)((from + i) & (PACE_CAP - 1)), n = PACE_CAP - at < p->slot - i ? PACE_CAP - at : p->slot - i;
    memcpy(dst + (size_t)i * p->channels, p->ring + (size_t)at * p->channels, (size_t)n * p->channels * sizeof(float));
    i += n;
  }
}

static float pace_rise(uint32_t k, uint32_t n) { return 0.5f - 0.5f * cosf(3.14159265f * ((float)k + 0.5f) / (float)n); }

// OUT faded out into what INTO has, over the buffer
static void pace_crossfade(const pace *p, float *out, const float *into) {
  for (uint32_t k = 0; k < p->slot; k++) {
    float w = pace_rise(k, p->slot);
    for (uint32_t c = 0; c < p->channels; c++) {
      size_t i = (size_t)k * p->channels + c;
      out[i] = out[i] * (1.0f - w) + into[i] * w;
    }
  }
}

// What was kept when the output asked: the window's least, which says when buffers go unneeded, and the log's report
static void pace_note(const input_device *d, pace *p, uint64_t have, int64_t now) {
  if (have < p->lo) p->lo = have;
  if (have < p->rlo) p->rlo = have;
  if (have > p->rhi) p->rhi = have;
  p->rsum += have, p->rn++;
  if (now - p->window_ns < PACE_WINDOW_NS) return;
  uint32_t over = p->lo != UINT64_MAX && p->lo >= p->slot ? (uint32_t)((p->lo - p->slot) / p->slot) : 0;
  if (p->short_window || !over) {
    p->spare = 0;
  } else {
    p->drop_least = p->spare && p->drop_least < over ? p->drop_least : over;
    if (++p->spare >= p->hold) p->drop = p->drop_least, p->spare = 0;
  }
  p->lo = UINT64_MAX, p->short_window = 0, p->window_ns = now;
  if (now - p->report_ns < 5000000000LL) return;
  unsigned mean = (unsigned)(p->rsum * 10 / (p->rn ? p->rn : 1) / 48), lo = (unsigned)(p->rlo * 10 / 48),
           hi = (unsigned)(p->rhi * 10 / 48);
  unsigned long counts = p->made + p->dropped + p->skipped + p->restarts;
  if (audio_log() && (mean != p->told[0] || lo != p->told[1] || hi != p->told[2] || counts != p->told_counts ||
                      now - p->told_ns >= 60000000000LL)) {
    fprintf(stderr, "[audio] input \"%s\": %u.%u ms of it kept when the output asks (%u.%u to %u.%u); %lu buffers made "
            "up, %lu given up, %lu skips, %lu new starts so far\n", d->name, mean / 10, mean % 10, lo / 10, lo % 10,
            hi / 10, hi % 10, p->made, p->dropped, p->skipped, p->restarts);
    p->told[0] = mean, p->told[1] = lo, p->told[2] = hi, p->told_counts = counts, p->told_ns = now;
  }
  p->rlo = UINT64_MAX, p->rhi = 0, p->rsum = 0, p->rn = 0, p->report_ns = now;
}

// One buffer handed to the game's I/O procedure, as the output asks
static void hand_one(input_device *d, pace *p, io_proc proc, int64_t now) {
  uint32_t S = p->slot, C = p->channels;
  uint64_t w = atomic_load_explicit(&p->w, memory_order_acquire), r = atomic_load_explicit(&p->r, memory_order_relaxed);
  int64_t written = atomic_load_explicit(&p->written, memory_order_relaxed);
  unsigned long lost = atomic_load_explicit(&p->lost, memory_order_relaxed);
  if (lost != p->lost_seen) {  // the ring ran full while no output asked: from what comes next
    p->lost_seen = lost;
    r = w;
    if (p->primed) p->restarts++;
    p->primed = 0, p->last_ok = 0;
    atomic_store_explicit(&p->r, r, memory_order_release);
  }
  uint64_t have = w - r;
  if (!p->primed) {
    if (have < 2 * (uint64_t)S) return;  // nothing handed until two are kept
    p->primed = 1, p->fade_in = 1, p->shorts = 0, p->drop = 0, p->spare = 0;
  }
  pace_note(d, p, have, now);
  int fresh = 1;
  if (have > (uint64_t)PACE_FAR * S) {  // held up: on from the newest two, crossfaded
    pace_read(p, r, p->out);
    pace_read(p, w - 2 * (uint64_t)S, p->last);
    pace_crossfade(p, p->out, p->last);
    r = w - S;
    p->skipped++, p->drop = 0, p->spare = 0;
  } else if (p->drop && have >= (uint64_t)(p->drop + 1) * S) {  // the ones not needed given up, crossfaded
    pace_read(p, r, p->out);
    pace_read(p, r + (uint64_t)p->drop * S, p->last);
    pace_crossfade(p, p->out, p->last);
    r += (uint64_t)(p->drop + 1) * S;
    p->dropped += p->drop, p->dropped_ns = now, p->drop = 0;
  } else if (have >= S) {
    pace_read(p, r, p->out);
    r += S;
  } else if (p->last_ok) {  // short: the last one back and forth; faded out where the input has stopped, and a new start
    int ends = p->shorts && (p->shorts >= PACE_MADE_MAX || now - written > PACE_QUIET_NS);
    for (uint32_t k = 0; k < S; k++) {
      float u = pace_rise(k, S), gain = ends ? 1.0f - u : 1.0f;
      for (uint32_t c = 0; c < C; c++)
        p->out[(size_t)k * C + c] = (p->last[(size_t)(S - 1 - k) * C + c] * (1.0f - u) + p->last[(size_t)k * C + c] * u) * gain;
    }
    fresh = 0, p->short_window = 1, p->drop = 0;
    if (ends) {
      p->primed = 0, p->last_ok = 0, p->shorts = 0, p->restarts++;
    } else {
      p->shorts++, p->made++;
      memcpy(p->last, p->out, (size_t)S * C * sizeof(float));
    }
    if (p->dropped_ns && now - p->dropped_ns < PACE_AGAIN_NS && p->hold < PACE_HOLD_MAX) p->hold *= 2;
    p->dropped_ns = 0;
  } else {
    return;
  }
  if (fresh) {
    if (p->fade_in) {
      for (uint32_t k = 0; k < S; k++)
        for (uint32_t c = 0; c < C; c++) p->out[(size_t)k * C + c] *= pace_rise(k, S);
      p->fade_in = 0;
    }
    p->shorts = 0, p->last_ok = 1;
    memcpy(p->last, p->out, (size_t)S * C * sizeof(float));
    atomic_store_explicit(&p->r, r, memory_order_release);
    // the newest of it came about as long before the newest kept as what is still kept lasts
    if (dw_audio_input_handed) dw_audio_input_handed(written - (int64_t)((w - r) * 1000000000ull / 48000));
  }
  if (!proc) return;
  time_stamp when = {.sample_time = d->sample, .host_time = (uint64_t)now, .rate_scalar = 1.0, .flags = 1 | 2 | 4};
  struct { uint32_t count; audio_buffer buffer; } input = {1, {C, S * 4u * C, p->out}};
  struct { uint32_t count; audio_buffer buffer; } output = {0, {0, 0, NULL}};
  proc(DEVICE_IN(d - g_inputs), &when, &input, &when, &output, &when, d->client);
  d->sample += S;
}

// The output's thread, before the game renders: each entry handed over as the output asks gets a buffer for each
// buffer's worth of the FRAMES asked for
static void hand_over(uint32_t frames) {
  if (!atomic_load(&g_handing_any)) return;
  atomic_fetch_add(&g_hand_seq, 1);
  int64_t now = edge_now();
  for (int i = 0; i < MAX_INPUTS; i++) {
    if (!atomic_load(&g_live[i])) continue;
    input_device *d = &g_inputs[i];
    pace *p = d->pace;
    io_proc proc = d->proc;
    for (p->credit += frames; p->credit >= p->slot; p->credit -= p->slot) hand_one(d, p, proc, now);
  }
  atomic_fetch_add(&g_hand_seq, 1);
}

// The hand-over to D made ready for a start of it, as the game is to hear it now: 0 where there is no room
static int pace_ready(input_device *d) {
  uint32_t channels = d->shown > 0 ? (uint32_t)d->shown : 1, slot = d->frames;
  if (slot < 16 || slot > PACE_MAX_SLOT) return 0;
  pace *p = d->pace;
  if (!p && !(p = d->pace = calloc(1, sizeof *p))) return 0;
  if (p->room < channels) {  // (the smaller ones not freed: a hand-over the last stop gave up waiting for may read them)
    p->ring = malloc((size_t)PACE_CAP * channels * sizeof(float));
    p->out = malloc((size_t)PACE_MAX_SLOT * channels * sizeof(float));
    p->last = malloc((size_t)PACE_MAX_SLOT * channels * sizeof(float));
    p->room = p->ring && p->out && p->last ? channels : 0;
    if (!p->room) return 0;
    memset(p->ring, 0, (size_t)PACE_CAP * channels * sizeof(float));  // (its pages in now, not on the audio threads)
    memset(p->out, 0, (size_t)PACE_MAX_SLOT * channels * sizeof(float));
    memset(p->last, 0, (size_t)PACE_MAX_SLOT * channels * sizeof(float));
  }
  p->channels = channels, p->slot = slot;
  atomic_store(&p->w, 0), atomic_store(&p->r, 0), atomic_store(&p->written, 0), atomic_store(&p->lost, 0);
  p->lost_seen = 0, p->credit = 0, p->primed = 0, p->last_ok = 0, p->shorts = 0, p->fade_in = 0, p->short_window = 0;
  p->drop = 0, p->spare = 0, p->hold = 2, p->drop_least = 0;
  p->lo = p->rlo = UINT64_MAX, p->rhi = 0, p->rsum = 0, p->rn = 0;
  p->window_ns = p->report_ns = p->told_ns = edge_now(), p->dropped_ns = 0;
  p->made = p->dropped = p->skipped = p->restarts = 0;
  memset(p->told, 0, sizeof p->told), p->told_counts = 0;
  return 1;
}

// The hand-over to D ended (under g_inputs_lock, where its capture is taken): 1 when it was handed over, and then no
// hand-over to it is begun once hand_off_wait has returned
static int hand_off_end(input_device *d) {
  if (!atomic_exchange(&g_live[d - g_inputs], 0)) return 0;
  atomic_fetch_sub(&g_handing_any, 1);
  return 1;
}

// The output's thread waited for, if it is handing over: it reads an entry's ring and calls its procedure. 5 s at
// most, said in the log (the output's thread held up in a hook of a mod's, or in a write to the log)
static void hand_off_wait(void) {
  unsigned seq = atomic_load(&g_hand_seq);
  if (!(seq & 1)) return;
  const struct timespec nap = {0, 100000};
  for (int i = 0; i < 50000; i++) {
    if (atomic_load(&g_hand_seq) != seq) return;
    nanosleep(&nap, NULL);
  }
  fprintf(stderr, "[audio] an input stopped while the output's thread was still handing it over, 5 s on\n");
}

// An entry's capture being stopped elsewhere (refresh_inputs, keep_started), waited for: 5 s at most, and once for a
// stop (a capture stop that hangs holds up the game's thread once, not at every call on the entry). 1 once it has
// ended, 0 when it is still under way.
static int stop_ended(uint32_t i) {
  const struct timespec nap = {0, 100000};
  int64_t until = edge_now() + 5000000000LL;
  for (;;) {
    pthread_mutex_lock(&g_inputs_lock);
    int stopping = g_stopping[i], hung = g_stop_hung[i], now_hung = stopping && !hung && edge_now() >= until;
    if (now_hung) g_stop_hung[i] = 1;
    pthread_mutex_unlock(&g_inputs_lock);
    if (!stopping) return 1;
    if (now_hung) fprintf(stderr, "[audio] the capture of device 0x%x was still being stopped 5 s on\n", DEVICE_IN(i));
    if (hung || now_hung) return 0;
    nanosleep(&nap, NULL);
  }
}

// An AudioDevice call on an input not in the list now (pulled out; the game still has its number): CoreAudio's
// answer, '!dev', once the capture the list's change stopped has ended, as a stop on a Mac has. The game counts a
// stop and a procedure's end as done on noErr or '!dev' alone (0x10133aef0, 0x10133ae10): short of that, its
// SoundInput stays open in a slot of its list that it has freed, and no device opens there again. A stop (LET_GO 1)
// is the game letting it stop: not kept running; the procedure's end (2), letting it go: back, it is a device the
// game has not seen.
static int not_there(const char *call, uint32_t device, int let_go) {
  uint32_t i = device - DEVICE_IN(0);
  char name[sizeof g_inputs[0].name] = "";
  pthread_mutex_lock(&g_inputs_lock);
  int known = i < (uint32_t)g_ninputs, gone = known && !g_inputs[i].present;
  if (known) memcpy(name, g_inputs[i].name, sizeof name);
  if (gone && let_go) g_inputs[i].started = 0;
  if (gone && let_go == 2) g_inputs[i].uid_string = NULL;
  pthread_mutex_unlock(&g_inputs_lock);
  if (known) {
    stop_ended(i);
    fprintf(stderr, "[audio] %s on input \"%s\" (device 0x%x), which has gone: no such device\n", call, name, device);
  }
  return kBadDevice;
}

// How long an input whose capture has failed FAILING times in a row waits to be tried again: 2 s, then twice as long
// each time, 30 s at most. An input listed that can't be had (its card held by another program) is not tried a few
// times a second for the whole run, each try holding up the game's own starts and stops (an ALSA card busy: 1 s).
static int64_t retry_wait(int failing) {
  int64_t ns = 2000000000LL << (failing < 2 ? 0 : failing < 5 ? failing - 1 : 4);
  return ns < 30000000000LL ? ns : 30000000000LL;
}

// D's capture started for the game, its hand-over with it (under g_capture_lock; D listed, with a procedure, and not
// running): 1 when it has. One that fails is tried again later (keep_started, retry_wait); said in the log the first
// time in a row, and once one after that has kept running. The level the game last set is put back on the cable's
// control first: a cable put back has the level its sound server keeps for the card (in exclusive mode the server
// never saw the game's, as the card was the game's), and the game sets none when it opens it again, or when the
// capture is started again without it (keep_started).
static int capture_begin(input_device *d) {
  gain_update(d);
  if (!d->heard) d->heard = malloc(sizeof(float) * 4096 * DW_AUDIO_MAX_CHANNELS);  // (kept: an entry is opened again and again)
  d->paced = g_backend->hand_input && rs_audio_env_on("RS_AUDIO_INPUT_HAND_OVER", 1) && pace_ready(d);
  pthread_mutex_lock(&g_inputs_lock);
  dw_audio_input info = d->info;  // (refresh_inputs may write it meanwhile)
  int level_given = d->level_given;
  float given = d->given;
  pthread_mutex_unlock(&g_inputs_lock);
  if (level_given && hardware_level(d)) g_backend->level_set(&info, given);
  void *capture = g_backend->capture_start(&info, g_rate, d->frames, input_captured, d);
  if (capture && d->paced && dw_audio_input_handed) dw_audio_input_handed(0);
  int64_t now = edge_now();
  pthread_mutex_lock(&g_inputs_lock);
  void *late = capture && !d->present ? capture : NULL;  // (gone meanwhile: the list's change stopped nothing of it)
  if (capture && !late) {
    d->capture = capture, d->begun_ns = now, d->retry_ns = 0;
    if (d->paced) {
      atomic_store(&g_live[d - g_inputs], 1);
      atomic_fetch_add(&g_handing_any, 1);
    }
  }
  if (!capture) d->failing++, d->retry_ns = now + retry_wait(d->failing);
  int failing = d->failing;
  pthread_mutex_unlock(&g_inputs_lock);
  if (late) g_backend->capture_stop(late);
  if (!capture && failing == 1)
    fprintf(stderr, "[audio] input \"%s\": could not be started: tried again while it is listed, after 2 s, then less often\n", d->name);
  else if (capture && !late && !failing && audio_log())
    fprintf(stderr, "[audio] input \"%s\": started, %u frames a call%s\n", d->name, d->frames,
            d->paced ? ", handed to the game as the output asks" : "");
  return capture && !late;
}

// D's capture stopped (under g_capture_lock), its hand-over ended first: what it was, or NULL
static void *capture_end(input_device *d) {
  pthread_mutex_lock(&g_inputs_lock);
  void *capture = d->capture;
  d->capture = NULL;
  int handed = capture && hand_off_end(d);
  if (capture) g_stopping[d - g_inputs] = 1;
  pthread_mutex_unlock(&g_inputs_lock);
  if (capture) {
    if (handed) hand_off_wait();
    g_backend->capture_stop(capture);
    pthread_mutex_lock(&g_inputs_lock);
    g_stopping[d - g_inputs] = 0, g_stop_hung[d - g_inputs] = 0;
    pthread_mutex_unlock(&g_inputs_lock);
  }
  return capture;
}

// The inputs the game has started kept running (the watch's thread, a few times a second): one listed again after
// it was pulled out, before the game saw it gone; one whose capture could not be started; one whose capture ended on
// its own (its device gone and back between two listings, or failed). On a Mac the device itself would go on; the
// game starts an input once and then only stops it. A capture that ends within 2 s of its start counts as a start
// that failed (a stream connected and then refused: PipeWire's session manager's answer comes after the start), and
// one that fails is tried again later (retry_wait), as are the other entries of its device meanwhile, which would
// fail the same way. The captures that ended are all stopped first, then the starts made: the entries of one device
// may share what reads it (an interface's channels, in ALSA and exclusive mode), which goes with the last of them.
static void keep_started(void) {
  const dw_audio_backend *backend = g_backend;
  if (!backend || !backend->capture_start) return;
  int again[MAX_INPUTS] = {0};  // an entry whose capture had run and ended: started again at once
  for (int i = 0; i < MAX_INPUTS; i++) {
    pthread_mutex_lock(&g_capture_lock);
    pthread_mutex_lock(&g_inputs_lock);
    input_device *d = &g_inputs[i];
    int64_t now = edge_now();
    int due = i < g_ninputs && d->started && d->present && d->proc && !g_stopping[i];
    int ended = due && d->capture && backend->capture_ended && backend->capture_ended(d->capture);
    int ran = due && d->capture && now - d->begun_ns >= 2000000000LL;  // (as long as that: it was running)
    int back = ran && !ended && d->failing;                            // (started again after failing: said once)
    if (ran) d->failing = 0;
    int soon = ended && !ran, first = soon && !d->failing;
    if (soon) d->failing++, d->retry_ns = now + retry_wait(d->failing);
    again[i] = ended && ran;
    pthread_mutex_unlock(&g_inputs_lock);
    if (back) fprintf(stderr, "[audio] input \"%s\": started (tried again)\n", d->name);
    if (first)
      fprintf(stderr, "[audio] input \"%s\": its capture ended as soon as it had started: tried again while it is "
                      "listed, after 2 s, then less often\n", d->name);
    if (ended) capture_end(d);
    pthread_mutex_unlock(&g_capture_lock);
  }
  char failed[sizeof g_inputs[0].info.uid] = "";  // a device whose start failed in this round, and when it is tried again
  int failed_count = 0;
  int64_t failed_retry = 0;
  for (int i = 0; i < MAX_INPUTS; i++) {
    pthread_mutex_lock(&g_capture_lock);
    pthread_mutex_lock(&g_inputs_lock);
    input_device *d = &g_inputs[i];
    int start = i < g_ninputs && d->started && d->present && d->proc && !d->capture && !g_stopping[i] &&
                edge_now() >= d->retry_ns;
    if (start && failed[0] && !strcmp(d->info.uid, failed))
      start = 0, d->failing = failed_count, d->retry_ns = failed_retry;
    pthread_mutex_unlock(&g_inputs_lock);
    int started = start && capture_begin(d);
    if (again[i]) fprintf(stderr, "[audio] input \"%s\": its capture ended on its own%s\n", d->name, started ? ": started again" : "");
    if (start && !started) {
      pthread_mutex_lock(&g_inputs_lock);
      snprintf(failed, sizeof failed, "%s", d->info.uid);
      failed_count = d->failing, failed_retry = d->retry_ns;
      pthread_mutex_unlock(&g_inputs_lock);
    }
    pthread_mutex_unlock(&g_capture_lock);
  }
}

int dw_AudioDeviceCreateIOProcID(uint32_t device, io_proc proc, void *client, io_proc *id) {
  input_device *d = input_of(device);
  if (!d && device != DEVICE_OUT) return not_there("AudioDeviceCreateIOProcID", device, 0);
  if (d) {
    pthread_mutex_lock(&g_inputs_lock);
    d->proc = proc, d->client = client;
    pthread_mutex_unlock(&g_inputs_lock);
  }
  if (audio_log()) fprintf(stderr, "[audio] an I/O procedure on device 0x%x%s\n", device, d ? "" : ": taken, never called");
  *id = proc;
  return noErr;
}
DW_FUNCTION("_AudioDeviceCreateIOProcID", dw_AudioDeviceCreateIOProcID);

int dw_AudioDeviceDestroyIOProcID(uint32_t device, io_proc id) {
  input_device *d = input_of(device);
  if (!d && device != DEVICE_OUT) {
    // (its procedure forgotten once its capture has stopped; its client, the game's SoundInput, made once, is left)
    int r = not_there("AudioDeviceDestroyIOProcID", device, 2);
    uint32_t i = device - DEVICE_IN(0);
    pthread_mutex_lock(&g_inputs_lock);
    if (i < (uint32_t)g_ninputs && !g_inputs[i].present && !g_inputs[i].capture && !g_stopping[i]) g_inputs[i].proc = NULL;
    pthread_mutex_unlock(&g_inputs_lock);
    return r;
  }
  if (!d) return noErr;
  dw_AudioDeviceStop(device, id);
  pthread_mutex_lock(&g_inputs_lock);
  d->proc = NULL;
  pthread_mutex_unlock(&g_inputs_lock);
  return noErr;
}
DW_FUNCTION("_AudioDeviceDestroyIOProcID", dw_AudioDeviceDestroyIOProcID);

// The game's start of an input never fails while the input is there: its capture, where it can't be had now (its
// card not yet given up by the desktop's sound server, just put back), is tried again by the watch (keep_started).
// A failed start would leave the game's SoundInput half open in a free slot of its list (InputOn, 0x10133b610, closes
// nothing on a failed start), where no device opens again. Nor one on an input gone since the game opened it: it is
// started once it is back, or the game, told it has gone, stops it.
int dw_AudioDeviceStart(uint32_t device, io_proc id) {
  (void)id;
  uint32_t i = device - DEVICE_IN(0);
  if (device == DEVICE_OUT) return noErr;
  if (i >= MAX_INPUTS) return kBadDevice;
  pthread_mutex_lock(&g_capture_lock);
  pthread_mutex_lock(&g_inputs_lock);
  input_device *d = &g_inputs[i];
  int known = i < (uint32_t)g_ninputs, there = known && d->present, proc = known && d->proc != NULL;
  int can = proc && g_backend && g_backend->capture_start;
  if (can) d->started = 1;
  int start = can && there && !d->capture && !g_stopping[i];  // (a capture still stopping: the watch starts it after)
  if (start) d->failing = 0;
  pthread_mutex_unlock(&g_inputs_lock);
  if (start) capture_begin(d);
  pthread_mutex_unlock(&g_capture_lock);
  if (!known || (!there && !proc)) return kBadDevice;  // (no such device, as CoreAudio answers)
  if (!can) return kIllegalOperation;
  if (!there) fprintf(stderr, "[audio] input \"%s\" (device 0x%x) started while it is gone: it starts once it is back\n", d->name, device);
  return noErr;
}
DW_FUNCTION("_AudioDeviceStart", dw_AudioDeviceStart);

int dw_AudioDeviceStop(uint32_t device, io_proc id) {
  (void)id;
  input_device *d = input_of(device);
  if (!d) return device == DEVICE_OUT ? noErr : not_there("AudioDeviceStop", device, 1);
  pthread_mutex_lock(&g_capture_lock);
  pthread_mutex_lock(&g_inputs_lock);
  d->started = 0;
  pthread_mutex_unlock(&g_inputs_lock);
  void *capture = capture_end(d);
  pthread_mutex_unlock(&g_capture_lock);
  stop_ended((uint32_t)(d - g_inputs));  // (its capture stopped by a listing meanwhile, gone and back: ended first)
  if (capture && audio_log()) fprintf(stderr, "[audio] input \"%s\": stopped\n", d->name);
  return noErr;
}
DW_FUNCTION("_AudioDeviceStop", dw_AudioDeviceStop);

// --- the graph ---
// Up to 8 units, each with a format for each of its 8 inputs and its output, and a callback on an input. The game
// makes a mixer that it feeds through a callback and connects to the output unit; what matters here is which
// callbacks there are and in what format each wants its buffers.
#define MAX_NODES 8
#define MAX_BUSES 8
struct unit {
  component desc;
  struct graph *graph;
  stream_format in[MAX_BUSES], out;
  render_proc proc[MAX_BUSES];
  void *ref[MAX_BUSES];
};

struct graph {
  unit nodes[MAX_NODES];
  int count;
  pthread_t thread;
  _Atomic int running;
  int started;
  int backend;  // started with the backend, not the silent clock
  double sample;
  float peak;
  uint32_t peak_frames;
  float (*scratch)[4096 * 2];  // the callbacks' buffers, one a bus (graph_scratch)
};

// The callbacks' buffers, made when the graph first starts and kept until it goes: off the output's thread, which
// is the only one that renders. Not thread-local: glibc gives every thread of the process its own copy of that (the
// game's, the sound server's, the driver's, a mod's), out of its stack. Written through once here, so that their
// pages are in before the first render.
static int graph_scratch(graph *g) {
  if (g->scratch) return 1;
  g->scratch = malloc(sizeof(float[MAX_BUSES][4096 * 2]));
  if (g->scratch) memset(g->scratch, 0, sizeof(float[MAX_BUSES][4096 * 2]));
  return g->scratch != NULL;
}

// What the game plays for the next FRAMES frames, as two channels: each callback of the graph is called with
// buffers in the format its unit was given, and what they fill is summed.
static void graph_render(void *ctx, float *left, float *right, uint32_t frames) {
  graph *g = ctx;
  float (*scratch)[4096 * 2] = g->scratch;
  if (frames > 4096) frames = 4096;
  hand_over(frames);  // (before the render, which reads what is handed)
  if (dw_audio_before_render) dw_audio_before_render(frames);
  memset(left, 0, frames * sizeof(float));
  memset(right, 0, frames * sizeof(float));
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  time_stamp when = {.sample_time = g->sample, .host_time = (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec,
                     .rate_scalar = 1.0, .flags = 1 | 2 | 4};  // sample time, host time and rate valid
  for (int n = 0; n < g->count; n++)
    for (uint32_t bus = 0; bus < MAX_BUSES; bus++) {
      unit *u = &g->nodes[n];
      if (!u->proc[bus]) continue;
      const stream_format *f = u->in[bus].channels ? &u->in[bus] : &u->out;
      uint32_t channels = f->channels ? f->channels : 2;
      int planar = (f->flags & 0x20) != 0, is_float = !f->format || ((f->flags & 0x1) && f->bits == 32);
      buffer_list list = {0};
      memset(scratch, 0, sizeof(float) * 2 * 4096 * (planar ? (channels > MAX_BUSES ? MAX_BUSES : channels) : 1));
      if (planar) {  // one buffer a channel
        list.count = channels > 8 ? 8 : channels;
        for (uint32_t c = 0; c < list.count; c++) list.buffers[c] = (audio_buffer){1, frames * 4, scratch[c]};
      } else {
        if (channels > 2) channels = 2;
        list.count = 1;
        list.buffers[0] = (audio_buffer){channels, frames * 4 * channels, scratch[0]};
      }
      uint32_t flags = 0;
      if (u->proc[bus](u->ref[bus], &flags, &when, bus, frames, &list) != 0 || !is_float) continue;  // an error, or a format not mixed here
      if (planar) {
        const float *l = list.buffers[0].data, *r = list.count > 1 ? list.buffers[1].data : list.buffers[0].data;
        for (uint32_t i = 0; i < frames; i++) left[i] += l[i], right[i] += r[i];
      } else {
        const float *d = list.buffers[0].data;
        for (uint32_t i = 0; i < frames; i++) left[i] += d[i * channels], right[i] += d[i * channels + (channels > 1)];
      }
    }
  int64_t edge = edge_trace() ? atomic_load(&g_edge_in) : 0;
  if (edge) {
    int64_t t = edge_now();
    for (uint32_t i = 0; i < frames; i++)
      if (left[i] > 0.02f || left[i] < -0.02f || right[i] > 0.02f || right[i] < -0.02f) {
        fprintf(stderr, "[audio] edge: %.2f ms from the input reaching the layer to the output's callback (sample %u of %u)\n",
                (double)(t - edge) / 1e6, i, frames);
        atomic_store(&g_edge_in, 0);
        break;
      }
    if (t - edge > 200000000) atomic_store(&g_edge_in, 0);  // (no answer)
  }
  g->sample += frames;
  if (audio_log()) {  // the loudest sample of each five seconds, to see that the game plays something
    float peak = g->peak;
    for (uint32_t i = 0; i < frames; i++) {
      float a = left[i] < 0 ? -left[i] : left[i], b = right[i] < 0 ? -right[i] : right[i];
      if (a > peak) peak = a;
      if (b > peak) peak = b;
    }
    g->peak = peak;
    if ((g->peak_frames += frames) >= (uint32_t)(5 * g_rate)) {
      fprintf(stderr, "[audio] the last five seconds' loudest sample: %.4f\n", (double)g->peak);
      g->peak = 0, g->peak_frames = 0;
    }
  }
}

// With no backend: the callback on the clock, the sound dropped.
static void *graph_thread(void *arg) {
  graph *g = arg;
  pthread_setname_np(pthread_self(), "rs-audio-silent");
  static float left[4096], right[4096];
  struct timespec next;
  clock_gettime(CLOCK_MONOTONIC, &next);
  while (atomic_load(&g->running)) {
    uint32_t frames = out_frames() > 4096 ? 4096 : out_frames();
    graph_render(g, left, right, frames);
    long ns = (long)(1e9 * frames / g_rate);
    next.tv_nsec += ns;
    while (next.tv_nsec >= 1000000000L) next.tv_nsec -= 1000000000L, next.tv_sec++;
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
  }
  return NULL;
}

void dw_audio_set_backend(const dw_audio_backend *backend) { g_backend = backend; }
int dw_audio_thread_realtime(void) { return g_backend && g_backend->realtime ? g_backend->realtime() : -1; }
int dw_audio_render_when_asked(void) { return g_backend && g_backend->render_when_asked; }
uint32_t dw_audio_buffer_delay(uint32_t frames) {
  return g_backend && g_backend->buffer_delay ? g_backend->buffer_delay(frames) : 0;
}
int dw_audio_hands_input(void) { return g_backend && g_backend->hand_input && rs_audio_env_on("RS_AUDIO_INPUT_HAND_OVER", 1); }

int dw_NewAUGraph(graph **out) {
  *out = calloc(1, sizeof(graph));
  return *out ? noErr : -108;  // memFullErr
}
DW_FUNCTION("_NewAUGraph", dw_NewAUGraph);

int dw_DisposeAUGraph(graph *g) {
  if (!g) return -50;  // paramErr
  dw_AUGraphStop(g);
  free(g->scratch);
  free(g);
  return noErr;
}
DW_FUNCTION("_DisposeAUGraph", dw_DisposeAUGraph);

int dw_AUGraphAddNode(graph *g, const component *desc, int32_t *node) {
  if (!g || g->count == MAX_NODES) return -50;
  unit *u = &g->nodes[g->count];
  u->desc = *desc;
  u->graph = g;
  *node = ++g->count;  // nodes are numbered from 1
  if (audio_log()) {
    char t[5], s[5];
    fprintf(stderr, "[audio] graph: node %d is a '%s' unit of kind '%s'\n", *node, fourcc(desc->type, t), fourcc(desc->subtype, s));
  }
  return noErr;
}
DW_FUNCTION("_AUGraphAddNode", dw_AUGraphAddNode);

static unit *node_of(graph *g, int32_t node) { return g && node >= 1 && node <= g->count ? &g->nodes[node - 1] : NULL; }

int dw_AUGraphNodeInfo(graph *g, int32_t node, component *desc, unit **out) {
  unit *u = node_of(g, node);
  if (!u) return -10860;  // kAUGraphErr_NodeNotFound
  if (desc) *desc = u->desc;
  if (out) *out = u;
  return noErr;
}
DW_FUNCTION("_AUGraphNodeInfo", dw_AUGraphNodeInfo);

int dw_AUGraphOpen(graph *g) { return g ? noErr : -50; }
DW_FUNCTION("_AUGraphOpen", dw_AUGraphOpen);
int dw_AUGraphClose(graph *g) { return g ? noErr : -50; }
DW_FUNCTION("_AUGraphClose", dw_AUGraphClose);
int dw_AUGraphInitialize(graph *g) { return g ? noErr : -50; }
DW_FUNCTION("_AUGraphInitialize", dw_AUGraphInitialize);

int dw_AUGraphConnectNodeInput(graph *g, int32_t from, uint32_t output, int32_t to, uint32_t input) {
  if (!node_of(g, from) || !node_of(g, to)) return -10860;
  if (audio_log()) fprintf(stderr, "[audio] graph: node %d output %u feeds node %d input %u\n", from, output, to, input);
  return noErr;
}
DW_FUNCTION("_AUGraphConnectNodeInput", dw_AUGraphConnectNodeInput);

int dw_AUGraphSetNodeInputCallback(graph *g, int32_t node, uint32_t input, const render_callback *cb) {
  unit *u = node_of(g, node);
  if (!u || input >= MAX_BUSES) return -10860;
  u->ref[input] = cb->ref;
  u->proc[input] = cb->proc;
  if (audio_log()) fprintf(stderr, "[audio] graph: the game fills node %d input %u\n", node, input);
  return noErr;
}
DW_FUNCTION("_AUGraphSetNodeInputCallback", dw_AUGraphSetNodeInputCallback);

int dw_AUGraphStart(graph *g) {
  if (!g) return -50;
  if (g->started) return noErr;
  if (!graph_scratch(g)) return -108;  // memFullErr
  if (g_backend && g_backend->start(g_rate, out_frames(), graph_render, g) == 0) {
    g->backend = 1;
  } else {
    atomic_store(&g->running, 1);
    if (pthread_create(&g->thread, NULL, graph_thread, g)) {
      atomic_store(&g->running, 0);
      return kUnspecified;
    }
  }
  g->started = 1;
  if (dw_audio_output_started) dw_audio_output_started(out_frames());
  if (audio_log())
    fprintf(stderr, "[audio] graph: started, %s, %u frames a call at %.0f Hz\n", g->backend ? g_backend->name : "silent", out_frames(), g_rate);
  return noErr;
}
DW_FUNCTION("_AUGraphStart", dw_AUGraphStart);

int dw_AUGraphStop(graph *g) {
  if (!g) return -50;
  if (!g->started) return noErr;
  if (g->backend) {
    g_backend->stop();
    g->backend = 0;
  } else {
    atomic_store(&g->running, 0);
    pthread_join(g->thread, NULL);
  }
  g->started = 0;
  return noErr;
}
DW_FUNCTION("_AUGraphStop", dw_AUGraphStop);

// A unit's properties: the stream formats are kept (8: kAudioUnitProperty_StreamFormat), the rest is accepted.
int dw_AudioUnitSetProperty(unit *u, uint32_t id, uint32_t scope, uint32_t element, const void *data, uint32_t size) {
  if (!u) return -50;
  if (id == 8 && size == sizeof(stream_format)) {
    if (scope == 1 && element < MAX_BUSES) memcpy(&u->in[element], data, size);  // kAudioUnitScope_Input
    else if (scope == 2) memcpy(&u->out, data, size);                            // kAudioUnitScope_Output
  }
  if (audio_log()) {
    char t[5];
    fprintf(stderr, "[audio] unit '%s': property %u set (scope %u, element %u, %u bytes)\n", fourcc(u->desc.subtype, t), id, scope, element, size);
    if (id == 8 && size == sizeof(stream_format)) {
      const stream_format *f = data;
      fprintf(stderr, "[audio]   format: %.0f Hz, %u channels, %u bits, flags 0x%x, %u bytes a frame\n", f->rate, f->channels, f->bits, f->flags, f->bytes_per_frame);
    }
  }
  return noErr;
}
DW_FUNCTION("_AudioUnitSetProperty", dw_AudioUnitSetProperty);

int dw_AudioUnitSetParameter(unit *u, uint32_t id, uint32_t scope, uint32_t element, float value, uint32_t offset) {
  (void)id, (void)scope, (void)element, (void)value, (void)offset;
  return u ? noErr : -50;
}
DW_FUNCTION("_AudioUnitSetParameter", dw_AudioUnitSetParameter);

int dw_AudioUnitUninitialize(unit *u) { return u ? noErr : -50; }
DW_FUNCTION("_AudioUnitUninitialize", dw_AudioUnitUninitialize);

int dw_AudioOutputUnitStop(unit *u) { return u ? dw_AUGraphStop(u->graph) : -50; }
DW_FUNCTION("_AudioOutputUnitStop", dw_AudioOutputUnitStop);
