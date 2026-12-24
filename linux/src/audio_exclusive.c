// ALSA's backend: the game's sound and its inputs straight to and from the sound cards, without a sound server in
// between. Two uses:
// - Exclusive mode, on any system: as the Windows game's ExclusiveMode has its device to itself (WASAPI's exclusive
//   mode). On with RS_AUDIO_EXCLUSIVE=1 (the installer's Exclusive mode), or ExclusiveMode=1 in Rocksmith.ini's
//   [Audio], the Windows game's own line. The sound server keeps its device list and what cannot be had for itself.
// - A system where no sound server answers (audio_select.c): every card through ALSA, the device list ALSA's
//   (audio_alsa.c).
//
// A card a sound server holds is asked of it first, the way JACK does: the device reservation of D-Bus
// (org.freedesktop.ReserveDevice1.Audio<card>), whose owner (PipeWire's WirePlumber, PulseAudio, JACK) lets the card
// go to a program of a higher priority and takes it back when that program's name goes, which it does when the game
// ends, or stops for any reason, with its connection to the bus. Then the card is opened through ALSA's plug layer
// (plughw: the device itself, with the conversion of the format and channels done as the samples are written; no
// buffer of its own).
//
// The output is a thread of real-time priority that asks the game for a period at a time and writes it, two
// periods kept queued in the card's buffer: the game's frames (128, or RS_AUDIO_FRAMES's 64). Each has eight
// periods' room, which costs no delay: an input's period is handed on as it comes, and the output's room is for the
// input of an interface that ties the two together (open_card). Its card: RS_AUDIO_EXCLUSIVE_OUTPUT (output_named:
// a card's number or a part of its name, and one of its outputs after a comma, as the installer's list writes them),
// else an audio interface the game has as an input (a USB card that plays as well as records), else the first card
// that plays and is not a display's (HDMI, DisplayPort). Its output is device 0 where the card has one; a graphics
// card's sound has none, and plays on the HDMI or DisplayPort output a monitor is connected to (output_device). An
// input is read the same way, from its card's device (the one the server says: a laptop's microphones are two), by
// one thread for the device whatever the number of the game's entries of it (an interface's channels are an entry
// each). In exclusive mode what cannot be had for itself goes through the server as before, said in the log, unless
// the game holds its card (the server then has none of it).
//
// Measured with an interface (a 12-channel USB mixer, a cable from its output to an input, linux/latency_test.py
// --exclusive): at 64 frames 22.0 to 25.3 ms from its input to its output through the game, as through PipeWire on
// the interface's Pro Audio profile (20 to 22.7); at 128 frames 28 to 29.7, two whole periods in the card's buffer
// where PipeWire keeps about one, so 64 frames go with it (RS_AUDIO_FRAMES=64) where the machine keeps up: a Steam
// Deck's output ran dry now and then at 64 (24.5 ms) and kept up at 128 (27.9). Periods of half the game's buffer
// ran dry all along; the input read on the output's thread (as JACK does) varied from click to click.
#define _GNU_SOURCE  // (strcasestr)
#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "rsl.h"
#include "rsl_audio.h"

static const dw_audio_backend *g_pw;  // the sound server's backend in exclusive mode, for what is not exclusive; or NULL
static const char *g_what = "ALSA";   // the log's word for this backend: "exclusive mode" or "ALSA"

// --- when it is on ---
// The game's settings file: the one a program names (rsl_audio_exclusive_ini: Learn & Play's, whose program's
// RS_NATIVE_HOME is the home both editions share), else the Mac game's, in the home's game folder.
static char g_ini[1024];
void rsl_audio_exclusive_ini(const char *path) { snprintf(g_ini, sizeof g_ini, "%s", path ? path : ""); }

static int ini_says_exclusive(void) {
  const char *home = getenv("RS_NATIVE_HOME");
  char path[1024];
  if (g_ini[0]) snprintf(path, sizeof path, "%s", g_ini);
  else if (!home || !*home) return 0;
  else snprintf(path, sizeof path, "%s/game/Rocksmith.ini", home);
  FILE *f = fopen(path, "r");
  if (!f) return 0;
  char line[256];
  int audio = 0, on = 0;
  while (fgets(line, sizeof line, f)) {
    if (line[0] == '[') audio = !strncasecmp(line, "[Audio]", 7);
    else if (audio && !strncasecmp(line, "ExclusiveMode", 13)) {
      const char *eq = strchr(line, '=');
      on = eq && atoi(eq + 1) == 1;
    }
  }
  fclose(f);
  return on;
}

int rsl_audio_exclusive_wanted(void) {
  const char *e = getenv("RS_AUDIO_EXCLUSIVE");
  if (e && *e) return *e == '1';
  return ini_says_exclusive();
}

// --- the device reservation, over the session's D-Bus (libdbus, found as the program runs) ---
// One connection of the program's own holds the cards' names, and a thread of its own answers on it: the server
// asks the holder to let a card go as soon as it has lost it (RequestRelease), and the answer, no, is what makes it
// wait for the name to come free and then take the card back. A name asked of it and not answered leaves it waiting
// for good (a card the desktop no longer had after the game).
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;
enum {
  BUS_SESSION = 0, NAME_ALLOW_REPLACEMENT = 1, NAME_REPLACE_EXISTING = 2, NAME_DO_NOT_QUEUE = 4,
  REPLY_PRIMARY_OWNER = 1, REPLY_EXISTS = 3, REPLY_ALREADY_OWNER = 4,
  TYPE_INVALID = 0, TYPE_INT32 = 'i', TYPE_BOOLEAN = 'b',
  HANDLED = 0, NOT_YET_HANDLED = 1,
};
#define PRIORITY 100  // above WirePlumber's own (-20): a game asking for its card

typedef int (*dbus_filter)(DBusConnection *, DBusMessage *, void *);
static struct {
  int (*threads_init)(void);
  DBusConnection *(*get_private)(int, void *);
  int (*request_name)(DBusConnection *, const char *, unsigned, void *);
  int (*release_name)(DBusConnection *, const char *, void *);
  DBusMessage *(*new_call)(const char *, const char *, const char *, const char *);
  DBusMessage *(*new_return)(DBusMessage *);
  int (*append_args)(DBusMessage *, int, ...);
  DBusMessage *(*send_block)(DBusConnection *, DBusMessage *, int, void *);
  int (*send)(DBusConnection *, DBusMessage *, uint32_t *);
  int (*get_args)(DBusMessage *, void *, int, ...);
  int (*is_call)(DBusMessage *, const char *, const char *);
  void (*unref)(DBusMessage *);
  void (*set_exit)(DBusConnection *, int);
  int (*add_filter)(DBusConnection *, dbus_filter, void *, void (*)(void *));
  int (*dispatch)(DBusConnection *, int);
  void (*error_init)(void *);
  void (*error_free)(void *);
  int ready;
} dbus;

static int dbus_load(void) {
  if (dbus.ready) return dbus.ready > 0;
  void *lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
  dbus.ready = -1;
  if (!lib) return 0;
#define F(field, name) (dbus.field = (__typeof__(dbus.field))dlsym(lib, name)) != NULL
  if (F(threads_init, "dbus_threads_init_default") && F(get_private, "dbus_bus_get_private") &&
      F(request_name, "dbus_bus_request_name") && F(release_name, "dbus_bus_release_name") &&
      F(new_call, "dbus_message_new_method_call") && F(new_return, "dbus_message_new_method_return") &&
      F(append_args, "dbus_message_append_args") && F(send_block, "dbus_connection_send_with_reply_and_block") &&
      F(send, "dbus_connection_send") && F(get_args, "dbus_message_get_args") &&
      F(is_call, "dbus_message_is_method_call") && F(unref, "dbus_message_unref") &&
      F(set_exit, "dbus_connection_set_exit_on_disconnect") && F(add_filter, "dbus_connection_add_filter") &&
      F(dispatch, "dbus_connection_read_write_dispatch") && F(error_init, "dbus_error_init") &&
      F(error_free, "dbus_error_free"))
    dbus.ready = 1;
#undef F
  return dbus.ready > 0;
}

// A request to let a card go: no, it is the game's while it runs (the other methods: libdbus's own "unknown method")
static int answer(DBusConnection *bus, DBusMessage *message, void *data) {
  (void)data;
  if (!dbus.is_call(message, "org.freedesktop.ReserveDevice1", "RequestRelease")) return NOT_YET_HANDLED;
  DBusMessage *reply = dbus.new_return(message);
  uint32_t no = 0;
  if (reply && dbus.append_args(reply, TYPE_BOOLEAN, &no, TYPE_INVALID)) dbus.send(bus, reply, NULL);
  if (reply) dbus.unref(reply);
  return HANDLED;
}

// One thread at a time on the connection: libdbus's blocking calls (a name asked for or given back, from the game's
// threads) and a read in another thread can wait on each other for good, and did: the game's end stopped in
// dbus_bus_release_name while this thread sat in its read. So this thread only looks in now and then, without
// waiting, under the lock the calls take; a request to let a card go waits at most a tick for its answer.
static pthread_mutex_t g_bus_lock = PTHREAD_MUTEX_INITIALIZER;
#define ANSWER_TICK_NS 20000000  // 20 ms

static void *answering(void *arg) {
  DBusConnection *bus = arg;
  for (;;) {
    pthread_mutex_lock(&g_bus_lock);
    int connected = 1;
    for (int i = 0; i < 8 && connected; i++) connected = dbus.dispatch(bus, 0);  // (a message each, none waited for)
    pthread_mutex_unlock(&g_bus_lock);
    if (!connected) return NULL;
    struct timespec tick = {0, ANSWER_TICK_NS};
    nanosleep(&tick, NULL);
  }
}

static DBusConnection *g_bus;  // the program's own connection, for as long as it runs; NULL: none to be had
static struct {
  int card, users;
} g_reserved[16];
static pthread_mutex_t g_reserve_lock = PTHREAD_MUTEX_INITIALIZER;

static DBusConnection *bus_of_program(void) {
  static int tried;
  if (tried++ || !dbus_load()) return g_bus;
  dbus.threads_init();  // (the answering thread and the game's share the connection)
  uint64_t error[8];
  dbus.error_init(error);
  g_bus = dbus.get_private(BUS_SESSION, error);
  dbus.error_free(error);
  if (!g_bus) return NULL;
  dbus.set_exit(g_bus, 0);
  dbus.add_filter(g_bus, answer, NULL, NULL);
  pthread_t t;
  if (!pthread_create(&t, NULL, answering, g_bus)) pthread_detach(t);
  return g_bus;
}

// A card asked of whoever holds it (WirePlumber): its name held by the program's connection while it is in use.
// 1 held (or nobody to ask: tried as it is), 0 refused.
static int reserve(int card) {
  pthread_mutex_lock(&g_reserve_lock);
  int slot = -1;
  for (int i = 0; i < 16; i++) {
    if (g_reserved[i].users && g_reserved[i].card == card) {
      g_reserved[i].users++;
      pthread_mutex_unlock(&g_reserve_lock);
      return 1;
    }
    if (!g_reserved[i].users && slot < 0) slot = i;
  }
  DBusConnection *bus = bus_of_program();
  if (slot < 0 || !bus) {
    pthread_mutex_unlock(&g_reserve_lock);
    return slot >= 0;
  }
  char name[64], path[64];
  snprintf(name, sizeof name, "org.freedesktop.ReserveDevice1.Audio%d", card);
  snprintf(path, sizeof path, "/org/freedesktop/ReserveDevice1/Audio%d", card);
  // Taken over where its holder allows it (WirePlumber does, below a higher priority): it then removes the card as
  // it does for any program that takes it, and makes it again when the name comes free. (Asked to let it go
  // instead, it keeps the card's node names, and makes the card again under new ones: "analog-stereo.2".)
  uint64_t error[8];
  pthread_mutex_lock(&g_bus_lock);  // (the connection is this thread's until the card is had or refused)
  dbus.error_init(error);
  int r = dbus.request_name(bus, name, NAME_DO_NOT_QUEUE | NAME_REPLACE_EXISTING, error);
  dbus.error_free(error);
  int held = r == REPLY_PRIMARY_OWNER || r == REPLY_ALREADY_OWNER, asked = r == REPLY_EXISTS;
  if (asked) {  // a holder that does not allow it: asked to let it go, then taken
    DBusMessage *call = dbus.new_call(name, path, "org.freedesktop.ReserveDevice1", "RequestRelease");
    int32_t priority = PRIORITY;
    int released = 0;
    if (call && dbus.append_args(call, TYPE_INT32, &priority, TYPE_INVALID)) {
      dbus.error_init(error);
      DBusMessage *reply = dbus.send_block(bus, call, 5000, error);
      dbus.error_free(error);
      if (reply) {
        uint32_t yes = 0;  // (a D-Bus boolean is 32 bits)
        dbus.error_init(error);
        if (dbus.get_args(reply, error, TYPE_BOOLEAN, &yes, TYPE_INVALID)) released = yes != 0;
        dbus.error_free(error);
        dbus.unref(reply);
      }
    }
    if (call) dbus.unref(call);
    if (released) {
      dbus.error_init(error);
      r = dbus.request_name(bus, name, NAME_DO_NOT_QUEUE | NAME_REPLACE_EXISTING, error);
      dbus.error_free(error);
      held = r == REPLY_PRIMARY_OWNER || r == REPLY_ALREADY_OWNER;
    }
  }
  pthread_mutex_unlock(&g_bus_lock);
  if (asked)
    fprintf(stderr, "[audio] %s: card %d %s\n", g_what, card,
            held ? "let go by the desktop's sound server" : "not let go by the program that holds it");
  if (held) {
    g_reserved[slot].card = card, g_reserved[slot].users = 1;
    if (!asked) fprintf(stderr, "[audio] %s: card %d reserved for the game\n", g_what, card);
  }
  pthread_mutex_unlock(&g_reserve_lock);
  return held;
}

// A card given back: when its last user goes, its name goes, and the desktop's sound server takes the card again
static void unreserve(int card) {
  pthread_mutex_lock(&g_reserve_lock);
  for (int i = 0; i < 16; i++)
    if (g_reserved[i].users && g_reserved[i].card == card && !--g_reserved[i].users && g_bus) {
      char name[64];
      snprintf(name, sizeof name, "org.freedesktop.ReserveDevice1.Audio%d", card);
      uint64_t error[8];
      pthread_mutex_lock(&g_bus_lock);
      dbus.error_init(error);
      dbus.release_name(g_bus, name, error);
      dbus.error_free(error);
      pthread_mutex_unlock(&g_bus_lock);
    }
  pthread_mutex_unlock(&g_reserve_lock);
}

// --- the device list: the server's, and the inputs of the cards the game holds; or ALSA's ---
// In exclusive mode the server has no more of a card the game holds: its inputs would go from the list, and the game
// would lose its guitar (an interface plays the game's sound and has the guitar too). So every input the server has
// said is remembered, and one of a card the game holds stays in the list as it was, under the same identity.
//
// A card's device whose input stops on its own (read_card: pulled out, or failed) goes from the list, in every mode,
// until its reader is stopped (capture_stop), so that the game finds it gone and the card is given back: held, it
// would stay listed with nothing read from it, and the card put back would wait for its name to come free. It is then
// known again only as the server next lists it, its card's number being any card's after it was pulled out.
static dw_audio_input g_known[32];
static int g_nknown;
static pthread_mutex_t g_known_lock = PTHREAD_MUTEX_INITIALIZER;
enum { MAX_CARDS = 64 };
static atomic_uint g_card_gone[MAX_CARDS];  // a card's devices whose input stopped on its own, their readers not yet
                                            // stopped: a bit each (the last for any device past 30)
static atomic_uint g_cards_gone;            // the list's changes of this kind

static unsigned device_bit(int device) { return 1u << (device >= 0 && device < 31 ? device : 31); }
static int input_gone(int card, int device) {
  return card >= 0 && card < MAX_CARDS && (atomic_load(&g_card_gone[card]) & device_bit(device));
}

// LIST's N inputs without those whose device has gone: how many are left
static int without_gone(dw_audio_input *list, int n) {
  int kept = 0;
  for (int i = 0; i < n; i++)
    if (!input_gone(list[i].card, list[i].device)) list[kept++] = list[i];
  return kept;
}

static int card_held(int card) {
  int held = 0;
  pthread_mutex_lock(&g_reserve_lock);
  for (int i = 0; i < 16; i++) held |= g_reserved[i].users && g_reserved[i].card == card;
  pthread_mutex_unlock(&g_reserve_lock);
  return held;
}

// The server's listing is not made for two at once (PipeWire's and PulseAudio's keep their state in one place). The
// layer has a lock for its own (dw_audio.c), but start() looks for the output's card (output_card) outside that one,
// while the layer's watch may be listing the devices after a change: two at once crashed in PipeWire. Under it only
// PulseAudio's own loop is locked, whose callbacks list nothing.
static pthread_mutex_t g_listing_lock = PTHREAD_MUTEX_INITIALIZER;

static int inputs(dw_audio_input *list, int max) {
  if (!g_pw) return without_gone(list, rsl_alsa_inputs(list, max));
  pthread_mutex_lock(&g_listing_lock);
  int n = g_pw->inputs ? g_pw->inputs(list, max) : 0;
  pthread_mutex_unlock(&g_listing_lock);
  pthread_mutex_lock(&g_known_lock);
  for (int i = 0; i < n; i++) {
    if (list[i].card < 0) continue;
    int k = 0;
    while (k < g_nknown && strcmp(g_known[k].uid, list[i].uid)) k++;
    if (k == g_nknown && g_nknown < 32) g_nknown++;
    if (k < 32) g_known[k] = list[i];
  }
  // (one the server no longer lists while it lists others of its card is not the card's now: another device has its
  // number, or the card another profile)
  int listed = n;
  for (int k = 0; k < g_nknown; k++) {
    int there = 0, card_there = 0;
    for (int i = 0; i < listed; i++) there |= !strcmp(list[i].uid, g_known[k].uid), card_there |= list[i].card == g_known[k].card;
    if (!there && card_there) g_known[k].card = -1;
    else if (!there && n < max && card_held(g_known[k].card)) list[n++] = g_known[k];
  }
  pthread_mutex_unlock(&g_known_lock);
  return without_gone(list, n);
}

// An output's delay: PERIODS kept queued in its buffer. It starts with them written, and its thread wakes when no
// more than one fewer is left (play()). 1 set, 0 when the buffer has no room for them.
static int keep_queued(snd_pcm_t *pcm, unsigned periods) {
  snd_pcm_uframes_t buffer = 0, period = 0;
  if (snd_pcm_get_params(pcm, &buffer, &period) < 0 || !period || buffer < periods * period) return 0;
  snd_pcm_sw_params_t *sw;
  snd_pcm_sw_params_alloca(&sw);
  snd_pcm_sw_params_current(pcm, sw);
  snd_pcm_sw_params_set_start_threshold(pcm, sw, periods * period);
  snd_pcm_sw_params_set_avail_min(pcm, sw, buffer - (periods - 1) * period);
  return snd_pcm_sw_params(pcm, sw) == 0;
}

// --- a card opened through ALSA ---
// The log's name of a card's PCM device: "card 1", or "card 1 device 3" where it is not the card's first
static const char *pcm_name(char *name, size_t n, int card, int device) {
  if (device) snprintf(name, n, "card %d device %d", card, device);
  else snprintf(name, n, "card %d", card);
  return name;
}

static int64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000LL + t.tv_nsec;
}

// The card's PCM DEVICE for STREAM, float samples of CHANNELS at RATE, periods of FRAMES, two of them: NULL when it
// cannot be had (still held by another program a second after it was asked for)
static snd_pcm_t *open_card(int card, int device, snd_pcm_stream_t stream, unsigned channels, unsigned rate,
                            snd_pcm_uframes_t frames) {
  char dev[32], name[32];
  snprintf(dev, sizeof dev, "plughw:%d,%d", card, device);
  pcm_name(name, sizeof name, card, device);
  snd_pcm_t *pcm = NULL;
  int err = -EBUSY;
  for (int tries = 0; tries < 20 && err == -EBUSY; tries++) {  // (the server closes it as it lets it go)
    err = snd_pcm_open(&pcm, dev, stream, 0);
    if (err == -EBUSY) {
      struct timespec t = {0, 50000000};
      nanosleep(&t, NULL);
    }
  }
  if (err < 0) {
    fprintf(stderr, "[audio] %s: %s's %s could not be opened: %s\n", g_what, name,
            stream == SND_PCM_STREAM_PLAYBACK ? "output" : "input", snd_strerror(err));
    return NULL;
  }
  snd_pcm_hw_params_t *hw;
  snd_pcm_hw_params_alloca(&hw);
  // Room for eight periods either way. An input's is only room for a late read, each period handed on as it comes.
  // The output keeps two periods in it, its delay (play() waits for the second to be begun before it writes the
  // next): the rest is there because an interface whose input is clocked by its output's (implicit feedback, as a
  // USB mixer's) gives the input the output's buffer, and two periods of input overran whenever a read was late.
  snd_pcm_uframes_t period = frames, buffer = frames * 8;
  unsigned r = rate;
  int dir = 0;
  if ((err = snd_pcm_hw_params_any(pcm, hw)) < 0 ||
      (err = snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0 ||
      (err = snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_FLOAT_LE)) < 0 ||
      (err = snd_pcm_hw_params_set_channels(pcm, hw, channels)) < 0 ||
      (err = snd_pcm_hw_params_set_rate_near(pcm, hw, &r, &dir)) < 0 ||
      (err = snd_pcm_hw_params_set_period_size_near(pcm, hw, &period, &dir)) < 0 ||
      (err = snd_pcm_hw_params_set_buffer_size_near(pcm, hw, &buffer)) < 0 || (err = snd_pcm_hw_params(pcm, hw)) < 0) {
    fprintf(stderr, "[audio] %s: %s takes no %u channels at %u Hz: %s\n", g_what, name, channels, rate,
            snd_strerror(err));
    snd_pcm_close(pcm);
    return NULL;
  }
  snd_pcm_sw_params_t *sw;
  snd_pcm_sw_params_alloca(&sw);
  snd_pcm_sw_params_current(pcm, sw);
  int playback = stream == SND_PCM_STREAM_PLAYBACK;
  snd_pcm_uframes_t queued = buffer < 2 * period ? buffer : 2 * period;  // the output's delay: what it keeps queued
  // (the output starts with its two periods written, and its thread wakes when no more than one is left)
  snd_pcm_sw_params_set_start_threshold(pcm, sw, playback ? queued : 1);
  snd_pcm_sw_params_set_avail_min(pcm, sw, playback ? buffer - queued + period : period);
  snd_pcm_sw_params(pcm, sw);
  fprintf(stderr, "[audio] %s: %s's %s opened, %u channels at %u Hz, periods of %lu frames (%.1f ms), "
          "a buffer of %lu%s\n", g_what, name, playback ? "output" : "input", channels, r,
          (unsigned long)period, 1000.0 * period / r, (unsigned long)buffer, playback ? ", two periods queued" : "");
  return pcm;
}

// A run of xruns told now and then, not on each (the thread is a real-time one), with when: seconds since the sound
// started, to put beside what the player heard
static struct timespec g_began;
static double seconds_in(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (double)(now.tv_sec - g_began.tv_sec) + (double)(now.tv_nsec - g_began.tv_nsec) / 1e9;
}
static void xrun(const char *what, int card, atomic_ulong *count) {
  unsigned long n = atomic_fetch_add(count, 1) + 1;
  double at = seconds_in();
  if (n <= 5 || n % 100 == 0)
    fprintf(stderr, "[audio] %s: card %d's %s ran %s (%lu so far), %.1f s into the sound\n", g_what, card, what,
            strcmp(what, "output") ? "over" : "dry", n, at);
}

// --- a measure of the delay in exclusive mode (linux/latency_test.py --exclusive) ---
// The card is the game's, so the test cannot play or record on it through PipeWire: this does both, as the test does
// through PipeWire otherwise. RS_AUDIO_EXCLUSIVE_TEST=FILE: from RS_AUDIO_EXCLUSIVE_TEST_AFTER seconds after the
// output starts, twelve clicks on the output's left, 0.75 s apart (latency_test.py's: a kilohertz for 15 ms, its first
// sample loud), the game's own left silent all along, so what it plays never comes back to what it hears; and the
// two channels a cable from that output comes back on (RS_AUDIO_EXCLUSIVE_TEST_LOOP, "3,4") recorded from its card's
// input, written to FILE as a WAV of two channels when the clicks are done.
#define TEST_CLICKS 12
#define TEST_GAP 0.75
static struct {
  const char *file;
  int left, right;          // the loop's channels, from 0
  double after;             // seconds from the output's start to the first click
  uint64_t played;          // the output's frames so far
  uint64_t start, end;      // the clicks' frames on the output's clock
  int16_t *rec;             // the recording: its frames, two channels
  size_t nrec, room;
  int written;
} g_test;

static void test_init(unsigned rate) {
  const char *f = getenv("RS_AUDIO_EXCLUSIVE_TEST"), *loop = getenv("RS_AUDIO_EXCLUSIVE_TEST_LOOP");
  const char *after = getenv("RS_AUDIO_EXCLUSIVE_TEST_AFTER");
  if (!f || !*f) return;
  int l = 3, r = 4;
  if (loop) sscanf(loop, "%d,%d", &l, &r);
  g_test.file = f, g_test.left = l - 1, g_test.right = r - 1;
  g_test.after = after ? atof(after) : 10;
  g_test.start = (uint64_t)(g_test.after * rate);
  g_test.end = g_test.start + (uint64_t)((TEST_CLICKS + 1) * TEST_GAP * rate);
  g_test.room = (size_t)((TEST_CLICKS + 3) * TEST_GAP * rate);
  g_test.rec = calloc(g_test.room * 2, sizeof *g_test.rec);
  fprintf(stderr, "[audio] exclusive mode test: clicks from %.0f s on the output's left, channels %d and %d recorded to %s\n",
          g_test.after, l, r, f);
}

// The output's left for frame N of the output (the game's own left is not played in a test)
static float test_click(uint64_t n, unsigned rate) {
  if (n < g_test.start || n >= g_test.end) return 0;
  uint64_t gap = (uint64_t)(TEST_GAP * rate), t = (n - g_test.start) % gap;
  if (n - g_test.start < gap || t >= (uint64_t)(0.015 * rate)) return 0;  // (the first gap silent, as the WAV's)
  if (t == 0) return 0.8f;
  return 0.8f * sinf(2 * 3.14159265f * 1000 * (float)t / (float)rate) * expf(-(float)t / (0.004f * (float)rate));
}

static void test_write(void) {
  if (g_test.written++ || !g_test.rec) return;
  FILE *f = fopen(g_test.file, "wb");
  if (!f) return;
  uint32_t data = (uint32_t)(g_test.nrec * 4), rate = 48000;
  uint8_t h[45] = "RIFF____WAVEfmt \x10\0\0\0\x01\0\x02\0________\x04\0\x10\0data____";  // (44, and the string's end)
  uint32_t riff = 36 + data, byte_rate = rate * 4;
  memcpy(h + 4, &riff, 4), memcpy(h + 24, &rate, 4), memcpy(h + 28, &byte_rate, 4), memcpy(h + 40, &data, 4);
  fwrite(h, 1, 44, f);
  fwrite(g_test.rec, 4, g_test.nrec, f);
  fclose(f);
  fprintf(stderr, "[audio] exclusive mode test: %zu frames recorded\n", g_test.nrec);
}

// What the card's input brought (the output's card), kept while the clicks are played and a little after
static void test_record(const float *buf, uint32_t frames, int channels) {
  if (!g_test.rec || g_test.written || g_test.right >= channels || g_test.left >= channels) return;
  if (g_test.played + 4800 < g_test.start) return;  // (from a tenth of a second before the first click's gap)
  for (uint32_t i = 0; i < frames && g_test.nrec < g_test.room; i++) {
    float l = buf[(size_t)i * channels + g_test.left], r = buf[(size_t)i * channels + g_test.right];
    g_test.rec[2 * g_test.nrec] = (int16_t)(fmaxf(-1, fminf(1, l)) * 32767);
    g_test.rec[2 * g_test.nrec + 1] = (int16_t)(fmaxf(-1, fminf(1, r)) * 32767);
    g_test.nrec++;
  }
  if (g_test.nrec >= g_test.room) test_write();
}

// --- the output ---
static struct {
  snd_pcm_t *pcm;
  int card, device;
  pthread_t thread;
  atomic_int run;
  atomic_ulong xruns;
  dw_audio_render render;
  void *ctx;
  uint32_t frames;
  int on_pw;  // the output went to PipeWire after all
  int more;   // three periods queued, not two, since a dropout (play())
} g_out;

// The calling thread real-time, as a sound server's are (the scheduler, the portal or RTKit: audio_common.c)
static void make_realtime(const char *what, int card) {
  char name[16];
  snprintf(name, sizeof name, "rs-alsa-%s", what);  // its name in the log's lines of real-time threads (audio_common.c)
  pthread_setname_np(pthread_self(), name);
  int ok = !rsl_audio_realtime();
  if (getenv("RS_AUDIO_LOG") || !ok)
    fprintf(stderr, "[audio] %s: card %d's %s thread %s\n", g_what, card, what, ok ? "real-time" : "not made real-time");
}

static void *play(void *arg) {
  (void)arg;
  make_realtime("output", g_out.card);
  uint32_t n = g_out.frames;
  float *left = calloc(n, sizeof *left), *right = calloc(n, sizeof *right), *both = calloc(2 * n, sizeof *both);
  if (left && right && both) {
    while (atomic_load(&g_out.run)) {
      g_out.render(g_out.ctx, left, right, n);
      if (g_test.file)
        for (uint32_t i = 0; i < n; i++) left[i] = test_click(g_test.played + i, 48000);
      g_test.played += n;
      for (uint32_t i = 0; i < n; i++) both[2 * i] = left[i], both[2 * i + 1] = right[i];
      // No more than one period left queued before the next is written, as with a buffer of two (its room is the
      // input's, open_card); the wait gives up now and then so that a stop is seen
      int ready;
      do ready = snd_pcm_wait(g_out.pcm, 200);
      while (ready == 0 && atomic_load(&g_out.run));
      if (ready == 0) break;
      snd_pcm_sframes_t w = ready < 0 ? ready : snd_pcm_writei(g_out.pcm, both, n);
      if (w == -EPIPE || w == -ESTRPIPE) {
        xrun("output", g_out.card, &g_out.xruns);
        snd_pcm_recover(g_out.pcm, (int)w, 1);
        // One dropout and the output keeps a period more queued for the rest of the run: a period's delay, paid only
        // where the game's sound was once late (on a Steam Deck at 128 frames, once in a song or two). Not for one in
        // the first seconds, while the game starts and every start can have one.
        if (!g_out.more && seconds_in() > 5.0 && keep_queued(g_out.pcm, 3)) {
          g_out.more = 1;
          fprintf(stderr, "[audio] %s: card %d's output keeps three periods queued from here (%.1f ms more delay)\n",
                  g_what, g_out.card, 1000.0 * n / 48000.0);
        }
      } else if (w < 0 && snd_pcm_recover(g_out.pcm, (int)w, 1) < 0) {
        fprintf(stderr, "[audio] %s: the output stopped: %s\n", g_what, snd_strerror((int)w));
        break;
      }
    }
  }
  free(left), free(right), free(both);
  return NULL;
}

// A card's number from its number, or its id (the word in brackets in /proc/asound/cards: "NVidia", "Blender"), or
// else a part of its line there (its name), or -1
static int card_named(const char *want) {
  char *end;
  long n = strtol(want, &end, 10);
  if (end != want && !*end && n >= 0) return (int)n;
  FILE *f = fopen("/proc/asound/cards", "r");
  char line[256], id[64];
  int by_id = -1, by_name = -1;
  while (f && by_id < 0 && fgets(line, sizeof line, f)) {
    int number;
    if (sscanf(line, " %d [%63[^] ]", &number, id) != 2) continue;
    if (!strcasecmp(id, want)) by_id = number;
    else if (by_name < 0 && strcasestr(line, want)) by_name = number;
  }
  if (f) fclose(f);
  return by_id >= 0 ? by_id : by_name;
}

// RS_AUDIO_EXCLUSIVE_OUTPUT: CARD, or CARD,DEVICE (the installer's list writes "NVidia,3"; ALSA's own "hw:1,3" is
// taken too), CARD as card_named takes it and DEVICE the number of one of its outputs (/proc/asound/pcm). The card,
// or -1 when no card has the name, and *DEVICE, or -1 where none is given.
static int output_named(const char *want, int *device) {
  char card[128];
  if (!strncasecmp(want, "plughw:", 7)) want += 7;
  else if (!strncasecmp(want, "hw:", 3)) want += 3;
  snprintf(card, sizeof card, "%s", want);
  *device = -1;
  char *comma = strrchr(card, ',');
  if (comma) {
    char *end;
    long d = strtol(comma + 1, &end, 10);
    if (end != comma + 1 && !*end && d >= 0) *device = (int)d, *comma = 0;
  }
  return card_named(card);
}

// The outputs of CARD from /proc/asound/pcm ("01-03: HDMI 0 : HDMI 0 : playback 1"): their devices, and NAMES (64
// bytes each) when not NULL; how many, at most MAX
static int card_outputs(int card, int *devices, char (*names)[64], int max) {
  FILE *f = fopen("/proc/asound/pcm", "r");
  char line[256];
  int n = 0;
  while (f && n < max && fgets(line, sizeof line, f)) {
    int c, d, at = 0;
    if (sscanf(line, "%d-%d: %n", &c, &d, &at) != 2 || c != card || !strstr(line, "playback")) continue;
    devices[n] = d;
    if (names) {
      const char *colon = strstr(line + at, " : ");
      int len = colon ? (int)(colon - (line + at)) : 0;
      snprintf(names[n], 64, "%.*s", len < 63 ? len : 63, line + at);
    }
    n++;
  }
  if (f) fclose(f);
  return n;
}

// Whether a monitor is connected to CARD's output DEVICE, from the card's jack control for it ("HDMI/DP,pcm=3 Jack",
// which a graphics card's sound has for each of its HDMI and DisplayPort outputs): 1, 0, or -1 where it has none
static int monitor_connected(int card, int device) {
  char name[48];
  snd_ctl_t *ctl;
  snprintf(name, sizeof name, "hw:%d", card);
  if (snd_ctl_open(&ctl, name, 0) < 0) return -1;
  snd_ctl_elem_id_t *id;
  snd_ctl_elem_value_t *value;
  snd_ctl_elem_id_alloca(&id);
  snd_ctl_elem_value_alloca(&value);
  snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_CARD);
  snprintf(name, sizeof name, "HDMI/DP,pcm=%d Jack", device);
  snd_ctl_elem_id_set_name(id, name);
  snd_ctl_elem_value_set_id(value, id);
  int on = snd_ctl_elem_read(ctl, value) < 0 ? -1 : snd_ctl_elem_value_get_boolean(value, 0) != 0;
  snd_ctl_close(ctl);
  return on;
}

// CARD's output where none was named: its device 0, as for every card that has one (a computer's own, an
// interface); a card without one, a graphics card's sound (devices 3, 7, 8 and on, one for each HDMI or DisplayPort
// output), plays on the one a monitor is connected to, else on its first, and says which
static int output_device(int card) {
  int devices[32];
  char names[32][64];
  int n = card_outputs(card, devices, names, 32), pick = -1;
  for (int i = 0; i < n; i++)
    if (devices[i] == 0) return 0;
  if (!n) return 0;  // (none in the list: device 0 as ever, whose open says what is wrong)
  for (int i = 0; i < n && pick < 0; i++)
    if (monitor_connected(card, devices[i]) == 1) pick = i;
  if (pick >= 0)
    fprintf(stderr, "[audio] %s: card %d plays on its device %d, %s, which a monitor is connected to\n", g_what, card,
            devices[pick], names[pick]);
  else
    fprintf(stderr, "[audio] %s: card %d has no device 0, and none of its outputs says a monitor is connected: it "
            "plays on its device %d, %s\n", g_what, card, devices[0], names[0]);
  return devices[pick >= 0 ? pick : 0];
}

// The first card that plays and is not a display's, from /proc/asound/pcm ("01-00: ALC897 Analog : ... : playback 1"),
// nor one that plays nowhere: ALSA's loopback card (snd-aloop, "Loopback PCM"), whose sound comes back on its own
// capture side, which an Arch desktop had as card 0 and the game played to, and the dummy card ("Dummy PCM")
static int first_playing_card(void) {
  FILE *f = fopen("/proc/asound/pcm", "r");
  char line[256];
  int found = -1;
  while (f && found < 0 && fgets(line, sizeof line, f)) {
    int card, dev;
    if (sscanf(line, "%d-%d:", &card, &dev) == 2 && dev == 0 && strstr(line, "playback") && !strcasestr(line, "HDMI") &&
        !strcasestr(line, "DisplayPort") && !strcasestr(line, " DP") && !strstr(line, "Loopback PCM") &&
        !strstr(line, "Dummy PCM"))
      found = card;
  }
  if (f) fclose(f);
  return found;
}

// The output's card, and *DEVICE when RS_AUDIO_EXCLUSIVE_OUTPUT names one (else -1: output_device's)
static int output_card(int *device) {
  const char *want = getenv("RS_AUDIO_EXCLUSIVE_OUTPUT");
  *device = -1;
  if (want && *want) {
    int c = output_named(want, device);
    if (c < 0) fprintf(stderr, "[audio] %s: no card \"%s\" (RS_AUDIO_EXCLUSIVE_OUTPUT)\n", g_what, want);
    return c;
  }
  dw_audio_input list[32];
  int n = inputs(list, 32);
  // an interface: a USB device that plays what it records (a computer's own card plays and records too, and a
  // server may list it first: PulseAudio did, and the game's sound went there and not to the interface)
  for (int i = 0; i < n; i++)
    if (list[i].outputs && list[i].usb && list[i].card >= 0) return list[i].card;
  return first_playing_card();
}

static int start(double rate, uint32_t frames, dw_audio_render render, void *ctx) {
  if (frames < 16 || frames > 4096) return -1;
  g_out.render = render, g_out.ctx = ctx, g_out.frames = frames, g_out.on_pw = 0, g_out.more = 0;
  clock_gettime(CLOCK_MONOTONIC, &g_began);
  if (!g_test.file) test_init((unsigned)rate);
  g_out.card = output_card(&g_out.device);
  if (g_out.card >= 0 && g_out.device < 0) g_out.device = output_device(g_out.card);
  if (g_out.card >= 0 && reserve(g_out.card)) {
    g_out.pcm = open_card(g_out.card, g_out.device, SND_PCM_STREAM_PLAYBACK, 2, (unsigned)rate, frames);
    if (g_out.pcm) {
      atomic_store(&g_out.run, 1);
      if (!pthread_create(&g_out.thread, NULL, play, NULL)) return 0;
      snd_pcm_close(g_out.pcm);
      g_out.pcm = NULL;
    }
    unreserve(g_out.card);
  }
  if (!g_pw) {
    fprintf(stderr, "[audio] %s: no card to play on: the game runs without sound\n", g_what);
    return -1;
  }
  fprintf(stderr, "[audio] %s: the output goes through %s\n", g_what, g_pw->name);
  g_out.on_pw = 1;
  return g_pw->start(rate, frames, render, ctx);
}

static void stop(void) {
  if (g_test.file) test_write();
  if (g_out.on_pw) {
    g_pw->stop();
    g_out.on_pw = 0;
    return;
  }
  if (!g_out.pcm) return;
  atomic_store(&g_out.run, 0);
  pthread_join(g_out.thread, NULL);
  snd_pcm_drop(g_out.pcm);
  snd_pcm_close(g_out.pcm);
  g_out.pcm = NULL;
  unreserve(g_out.card);
}

// --- the inputs: one reader of a card for all the game's entries of it ---
#define MAX_LISTENERS 32
typedef struct reader {
  int card, device, channels;  // the PCM device it reads, which every entry of it shares
  int64_t opened_ns;           // when it was opened
  _Atomic int64_t gone_ns;     // when its read stopped on its own
  snd_pcm_t *pcm;
  pthread_t thread;
  atomic_int run;
  atomic_int gone;  // its card pulled out: its thread has ended
  atomic_ulong xruns;
  uint32_t frames;
  pthread_mutex_t lock;  // the listeners
  struct {
    dw_audio_capture capture;
    void *ctx;
  } listener[MAX_LISTENERS];
  int nlisteners;
} reader;
static void deliver(reader *r, const float *buf, uint32_t got);

static reader *g_readers[16];
static pthread_mutex_t g_readers_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
  int exclusive;  // a listener of a reader here; else PipeWire's handle
  reader *r;
  int slot;
  void *pw;
} capture_handle;

static void *read_card(void *arg) {
  reader *r = arg;
  make_realtime("input", r->card);
  float *buf = calloc((size_t)r->frames * (size_t)r->channels, sizeof *buf);
  while (buf && atomic_load(&r->run)) {
    snd_pcm_sframes_t got = snd_pcm_readi(r->pcm, buf, r->frames);
    if (got == -EPIPE || got == -ESTRPIPE) {
      xrun("input", r->card, &r->xruns);
      snd_pcm_recover(r->pcm, (int)got, 1);
      snd_pcm_start(r->pcm);
      continue;
    }
    if (got < 0) {
      if (snd_pcm_recover(r->pcm, (int)got, 1) < 0) {
        if (atomic_load(&r->run)) {  // (else capture_stop ended the read: nothing to say)
          char name[32];
          fprintf(stderr, "[audio] %s: %s's input stopped: %s\n", g_what, pcm_name(name, sizeof name, r->card, r->device),
                  snd_strerror((int)got));
          atomic_store(&r->gone_ns, now_ns());
          if (r->card < MAX_CARDS) atomic_fetch_or(&g_card_gone[r->card], device_bit(r->device));
          atomic_store(&r->gone, 1);
          atomic_fetch_add(&g_cards_gone, 1);
        }
        break;
      }
      continue;
    }
    deliver(r, buf, (uint32_t)got);
  }
  free(buf);
  return NULL;
}

static void deliver(reader *r, const float *buf, uint32_t got) {
  pthread_mutex_lock(&r->lock);
  for (int i = 0; i < MAX_LISTENERS; i++)
    if (r->listener[i].capture) r->listener[i].capture(r->listener[i].ctx, buf, got);
  pthread_mutex_unlock(&r->lock);
  if (g_test.file && r->card == g_out.card) test_record(buf, got, r->channels);
}

// A device whose input stopped on its own within 2 s of its opening (one that can't run: its stream fails at once)
// is not opened again for a while: 2 s, then twice as long each time, 30 s at most. Its stop takes it off the list
// and back (without_gone), and the layer tries an input put back at once. (Under g_readers_lock.)
static struct {
  int card, device, streak;
  int64_t not_before;
} g_quick[16];
static void quick_note(int card, int device, int quick) {
  int at = -1, free_at = -1;
  for (int i = 0; i < 16; i++) {
    if (g_quick[i].streak && g_quick[i].card == card && g_quick[i].device == device) at = i;
    if (!g_quick[i].streak && free_at < 0) free_at = i;
  }
  if (!quick) {
    if (at >= 0) g_quick[at].streak = 0;
    return;
  }
  if (at < 0 && (at = free_at) < 0) return;
  int streak = ++g_quick[at].streak;
  g_quick[at].card = card, g_quick[at].device = device;
  int64_t wait = 2000000000LL << (streak < 2 ? 0 : streak < 5 ? streak - 1 : 4);
  g_quick[at].not_before = now_ns() + (wait < 30000000000LL ? wait : 30000000000LL);
  char name[32];
  if (streak == 1)
    fprintf(stderr, "[audio] %s: %s's input stopped as soon as it had started: opened again after 2 s, then less often\n",
            g_what, pcm_name(name, sizeof name, card, device));
}
static int quick_wait(int card, int device) {
  for (int i = 0; i < 16; i++)
    if (g_quick[i].streak && g_quick[i].card == card && g_quick[i].device == device) return now_ns() < g_quick[i].not_before;
  return 0;
}

// An input opened: from its card, else (FALLBACK, exclusive mode) through the server
static void *capture_open(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx,
                          int fallback) {
  capture_handle *h = calloc(1, sizeof *h);
  if (!h) return NULL;
  reader *r = NULL;
  int waiting = 0;
  if (input->card >= 0) {
    pthread_mutex_lock(&g_readers_lock);
    int busy = 0;  // the device read already for another input of other channels: not opened twice
    for (int i = 0; i < 16 && !r && !busy; i++) {  // (one reader of the device for all its entries; none that has gone)
      reader *o = g_readers[i];
      if (!o || o->card != input->card || o->device != input->device || atomic_load(&o->gone)) continue;
      if (o->channels == input->channels) r = o;
      else busy = 1;
    }
    waiting = !r && !busy && quick_wait(input->card, input->device);
    if (!r && !busy && !waiting && !input_gone(input->card, input->device) && reserve(input->card)) {
      snd_pcm_t *pcm = open_card(input->card, input->device, SND_PCM_STREAM_CAPTURE, (unsigned)input->channels,
                                 (unsigned)rate, frames);
      int slot = -1;
      for (int i = 0; i < 16 && slot < 0; i++)
        if (!g_readers[i]) slot = i;
      if (pcm && slot >= 0 && (r = calloc(1, sizeof *r))) {
        r->card = input->card, r->device = input->device, r->channels = input->channels, r->pcm = pcm, r->frames = frames;
        r->opened_ns = now_ns();
        pthread_mutex_init(&r->lock, NULL);
        atomic_store(&r->run, 1);  // (the input starts with its thread's first read: none overruns before it)
        if (pthread_create(&r->thread, NULL, read_card, r)) {
          free(r);
          r = NULL;
        } else {
          g_readers[slot] = r;
        }
      }
      if (!r) {
        if (pcm) snd_pcm_close(pcm);
        unreserve(input->card);
      }
    }
    if (r) {
      pthread_mutex_lock(&r->lock);
      for (int i = 0; i < MAX_LISTENERS && !h->exclusive; i++)
        if (!r->listener[i].capture) {
          r->listener[i].capture = capture, r->listener[i].ctx = ctx;
          r->nlisteners++;
          h->exclusive = 1, h->r = r, h->slot = i;
        }
      pthread_mutex_unlock(&r->lock);
    }
    pthread_mutex_unlock(&g_readers_lock);
  }
  if (h->exclusive) return h;
  if (waiting || input_gone(input->card, input->device)) {  // (its reader not yet stopped, or one ended at once: later)
    free(h);
    return NULL;
  }
  // (a card the game holds, for its sound or another input: the server has none of it, or has it suspended)
  if (!fallback || !g_pw || (input->card >= 0 && card_held(input->card))) {
    fprintf(stderr, "[audio] %s: input \"%s\" could not be opened\n", g_what, input->name);
    free(h);
    return NULL;
  }
  fprintf(stderr, "[audio] %s: input \"%s\" goes through %s\n", g_what, input->name, g_pw->name);
  h->pw = g_pw->capture_start(input, rate, frames, capture, ctx);
  if (!h->pw) {
    free(h);
    return NULL;
  }
  return h;
}

static void *capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx) {
  return capture_open(input, rate, frames, capture, ctx, 1);
}

void *rsl_alsa_capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx) {
  return capture_open(input, rate, frames, capture, ctx, 0);
}

static void capture_stop(void *handle) {
  capture_handle *h = handle;
  if (!h) return;
  if (!h->exclusive) {
    g_pw->capture_stop(h->pw);
    free(h);
    return;
  }
  reader *r = h->r;
  pthread_mutex_lock(&g_readers_lock);
  pthread_mutex_lock(&r->lock);
  r->listener[h->slot].capture = NULL;
  int left = --r->nlisteners;
  pthread_mutex_unlock(&r->lock);
  if (!left) {  // the card's last entry closed: its reader goes, and the card back to the desktop
    atomic_store(&r->run, 0);
    snd_pcm_drop(r->pcm);  // (wakes a read that waits)
    pthread_join(r->thread, NULL);
    snd_pcm_close(r->pcm);
    for (int i = 0; i < 16; i++)
      if (g_readers[i] == r) g_readers[i] = NULL;
    unreserve(r->card);
    int gone = atomic_load(&r->gone);
    quick_note(r->card, r->device, gone && atomic_load(&r->gone_ns) - r->opened_ns < 2000000000LL);
    if (gone) {  // its device known again only as the server lists it next, and listed again
      pthread_mutex_lock(&g_known_lock);
      for (int k = 0; k < g_nknown; k++)
        if (g_known[k].card == r->card && g_known[k].device == r->device) g_known[k].card = -1;
      pthread_mutex_unlock(&g_known_lock);
      if (r->card < MAX_CARDS) atomic_fetch_and(&g_card_gone[r->card], ~device_bit(r->device));
      atomic_fetch_add(&g_cards_gone, 1);
    }
    pthread_mutex_destroy(&r->lock);
    free(r);
  }
  pthread_mutex_unlock(&g_readers_lock);
  free(h);
}

void rsl_alsa_capture_stop(void *handle) { capture_stop(handle); }
static int capture_ended(void *handle);
int rsl_alsa_capture_ended(void *handle) { return capture_ended(handle); }

// --- the backend ---
static int level_get(const dw_audio_input *input, float *level) { return rsl_alsa_level_get(input->card, level); }
static int level_set(const dw_audio_input *input, float level) { return rsl_alsa_level_set(input->card, level); }
static unsigned changes(void) {
  return (g_pw && g_pw->changes ? g_pw->changes() : rsl_alsa_changes()) + atomic_load(&g_cards_gone);
}
// An input's capture ended on its own: its card's reader stopped (pulled out, or failed), or the server's
static int capture_ended(void *handle) {
  capture_handle *h = handle;
  if (!h) return 0;
  if (h->exclusive) return atomic_load(&h->r->gone);
  return g_pw && g_pw->capture_ended && g_pw->capture_ended(h->pw);
}
static int realtime(void) { return rsl_audio_realtime(); }
static dw_audio_backend g_backend;

// The game's piece is written when one is left in the card's buffer, a period after it was made: two periods from then to
// its playing, three since a dropout (play)
static uint32_t buffer_delay(uint32_t frames) {
  if (g_out.on_pw) return g_pw->buffer_delay ? g_pw->buffer_delay(frames) : 0;
  return (uint32_t)(2 + g_out.more) * frames;
}

const dw_audio_backend *rsl_audio_alsa(const dw_audio_backend *server, int exclusive) {
  g_pw = exclusive ? server : NULL;
  g_what = exclusive ? "exclusive mode" : "ALSA";
  g_backend = (dw_audio_backend){exclusive ? "ALSA (exclusive mode)" : "ALSA", start, stop, inputs, capture_start,
                                 capture_stop, level_get, level_set, changes, realtime, 0,
                                 1,  // the inputs handed over as the output asks: a card is read on a thread of its own
                                 capture_ended, buffer_delay};
  if (exclusive)
    fprintf(stderr, "[audio] exclusive mode: the sound cards are opened for the game alone, through ALSA%s%s\n",
            server ? "; the device list is " : "", server ? server->name : "");
  return &g_backend;
}
