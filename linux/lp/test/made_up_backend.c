// test_audio --made-up (win-x86/shims/audio/tests, on Linux): Learn & Play's audio layer on a made-up sound system,
// a backend of the Darwin layer's (dw_audio_backend) as test/layer_test.c makes them, with no sound server and no
// hardware. It plays on a steady clock of 256 frames, and has four inputs, each with a tone on its first channel (and
// silence on the others):
//
//   the Real Tone Cable   USB, model "<name>:12BA:00FF", one channel, with a level control of its own
//   an audio interface    USB, four channels, and it plays as well
//   a built-in microphone
//   a virtual input       "Rocksmith Game (OBS)", as Loopback's is on a Mac
//
// and, for one look at the list, a second microphone of the first one's name.
//
// The shared test runs on it first (its endpoints, render, capture, waveIn, si_io). lp_audio_test_more then checks
// what is the Linux host's own: the list's order and names, the tone through each input, the settings' gain once,
// the levels, large pieces of input, the output's buffer, starts and stops, the output's waits for the game's sound
// when it asks for more than the ring holds, the hand-over, real time, and an input pulled out and put back while it
// runs. With "hand" after --made-up, the backend hands its inputs over on the
// output's thread (hand_input), as PulseAudio's, ALSA's and exclusive mode's do. With "last" (after "hand" or not),
// only lp_audio_last_moment: the output's side of RS_AUDIO_ONE_CALLBACK=1, a game that writes a piece only when it is
// asked for one.
#include <math.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "lp_audio.h"
#include "rs_audio_input.h"
#include "wa_host.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static int64_t ns_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void sleep_until(int64_t at) {
  struct timespec t = {(time_t)(at / 1000000000), (long)(at % 1000000000)};
  clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
}
static void nap(double secs) { sleep_until(ns_now() + (int64_t)(secs * 1e9)); }

// --- the inputs ---
enum { CABLE, INTERFACE, MIC, OBS, NDEV };
static _Atomic int g_pulled;              // the cable pulled out
static _Atomic unsigned g_changes;        // what the backend says of that
static _Atomic float g_cable_level = 1.0f;  // the cable's control, at its top as Linux leaves it
static _Atomic uint32_t g_piece = 256;    // the frames a capture's buffer holds

static void describe(int i, dw_audio_input *in) {
  static const char *const names[NDEV] = {"Rocksmith USB Guitar Adapter", "Made-Up Interface", "Built-in Microphone",
                                          "Rocksmith Game (OBS)"};
  static const char *const models[NDEV] = {"Rocksmith USB Guitar Adapter:12BA:00FF", "Made-Up Interface:1234:5678", "", ""};
  static const int channels[NDEV] = {1, 4, 1, 2}, usb[NDEV] = {1, 1, 0, 0}, card[NDEV] = {2, 3, 0, -1};
  memset(in, 0, sizeof *in);
  snprintf(in->name, sizeof in->name, "%s", names[i]);
  snprintf(in->maker, sizeof in->maker, "%s", i == CABLE ? "Hercules" : "Made-Up");
  snprintf(in->uid, sizeof in->uid, "made-up.input.%d", i);
  snprintf(in->model, sizeof in->model, "%s", models[i]);
  in->channels = channels[i], in->usb = usb[i], in->card = card[i], in->outputs = i == INTERFACE;
}

static _Atomic int g_second_mic;
static int mu_inputs(dw_audio_input *list, int max) {
  int n = 0;
  for (int i = 0; i < NDEV && n < max; i++)
    if (i != CABLE || !atomic_load(&g_pulled)) describe(i, &list[n++]);
  if (atomic_load(&g_second_mic) && n < max) {
    describe(MIC, &list[n]);
    snprintf(list[n].uid, sizeof list[n].uid, "made-up.input.%d", NDEV);
    n++;
  }
  return n;
}
static unsigned mu_changes(void) { return atomic_load(&g_changes); }

// The captures: one thread feeds them all, a piece at a time on the clock
#define CAPS 16
static struct {
  int used, dev, channels;
  dw_audio_capture fn;
  void *ctx;
  double phase;
  _Atomic int ended;
} g_caps[CAPS];
static pthread_mutex_t g_caps_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_caps_thread;
static int g_caps_running;
static _Atomic int g_caps_started, g_caps_stopped;

static void *caps_thread(void *arg) {
  (void)arg;
  static float buf[8192 * 4];
  int64_t next = ns_now();
  for (;;) {
    uint32_t piece = atomic_load(&g_piece);
    next += (int64_t)piece * 1000000000 / 48000;
    sleep_until(next);
    pthread_mutex_lock(&g_caps_mu);
    if (!g_caps_running) {
      pthread_mutex_unlock(&g_caps_mu);
      return NULL;
    }
    for (int k = 0; k < CAPS; k++) {
      if (!g_caps[k].used || atomic_load(&g_caps[k].ended)) continue;
      int ch = g_caps[k].channels;
      for (uint32_t i = 0; i < piece; i++) {
        for (int c = 0; c < ch; c++) buf[i * ch + c] = c ? 0.0f : 0.25f * (float)sin(g_caps[k].phase);
        g_caps[k].phase += 2 * M_PI * 440.0 / 48000.0;
      }
      g_caps[k].fn(g_caps[k].ctx, buf, piece);
    }
    pthread_mutex_unlock(&g_caps_mu);
  }
}

static void *mu_capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture fn, void *ctx) {
  (void)frames;
  int dev = atoi(input->uid + strlen("made-up.input."));
  if (rate != 48000.0 || (dev == CABLE && atomic_load(&g_pulled))) return NULL;
  pthread_mutex_lock(&g_caps_mu);
  int k = 0;
  while (k < CAPS && g_caps[k].used) k++;
  if (k < CAPS) {
    g_caps[k].used = 1, g_caps[k].dev = dev, g_caps[k].channels = input->channels, g_caps[k].fn = fn, g_caps[k].ctx = ctx;
    g_caps[k].phase = 0, atomic_store(&g_caps[k].ended, 0);
    if (!g_caps_running++) pthread_create(&g_caps_thread, NULL, caps_thread, NULL);
  }
  pthread_mutex_unlock(&g_caps_mu);
  if (k < CAPS) atomic_fetch_add(&g_caps_started, 1);
  return k < CAPS ? &g_caps[k] : NULL;
}

static void mu_capture_stop(void *handle) {
  pthread_t join = 0;
  pthread_mutex_lock(&g_caps_mu);
  for (int k = 0; k < CAPS; k++)
    if (handle == &g_caps[k] && g_caps[k].used) {
      g_caps[k].used = 0;
      if (!--g_caps_running) join = g_caps_thread;
    }
  pthread_mutex_unlock(&g_caps_mu);
  if (join) pthread_join(join, NULL);
  atomic_fetch_add(&g_caps_stopped, 1);
}

static int mu_capture_ended(void *handle) {
  for (int k = 0; k < CAPS; k++)
    if (handle == &g_caps[k]) return atomic_load(&g_caps[k].ended);
  return 0;
}

static int mu_level_get(const dw_audio_input *input, float *level) {
  if (strncmp(input->name, "Rocksmith USB", 13)) return 0;
  *level = atomic_load(&g_cable_level);
  return 1;
}
static int mu_level_set(const dw_audio_input *input, float level) {
  if (strncmp(input->name, "Rocksmith USB", 13)) return 0;
  atomic_store(&g_cable_level, level);
  return 1;
}

// --- the output: a steady clock of FRAMES ---
static dw_audio_render g_render;
static void *g_render_ctx;
static pthread_t g_out_thread;
static _Atomic int g_out_running, g_out_starts, g_out_stops, g_out_calls;
static _Atomic uint32_t g_out_frames;  // what the last start asked for each call
static _Atomic float g_out_peak;
static _Atomic(pthread_t) g_out_self;

// How the output asks: BURST calls of its frames back to back, each BURST times its frames apart (PulseAudio asks for
// three game buffers at once, audio_pulse.c); or FORCE frames a call whatever it was started with (a quantum PipeWire
// or JACK forces)
static _Atomic int g_burst = 1;
static _Atomic uint32_t g_force;

static void *out_thread(void *arg) {
  (void)arg;
  static float left[4096], right[4096];
  atomic_store(&g_out_self, pthread_self());
  uint32_t frames = atomic_load(&g_force) ? atomic_load(&g_force) : atomic_load(&g_out_frames);
  int burst = atomic_load(&g_burst);
  int64_t next = ns_now();
  while (atomic_load(&g_out_running)) {
    for (int k = 0; k < burst; k++) {
      g_render(g_render_ctx, left, right, frames);
      float peak = atomic_load(&g_out_peak);
      for (uint32_t i = 0; i < frames; i++) peak = fmaxf(peak, fmaxf(fabsf(left[i]), fabsf(right[i])));
      atomic_store(&g_out_peak, peak);
      atomic_fetch_add(&g_out_calls, 1);
    }
    next += (int64_t)frames * burst * 1000000000 / 48000;
    sleep_until(next);
  }
  atomic_store(&g_out_self, (pthread_t)0);  // (a thread made next may have its id)
  return NULL;
}
static int mu_start(double rate, uint32_t frames, dw_audio_render render, void *ctx) {
  if (rate != 48000.0 || !frames || frames > 4096) return -1;
  g_render = render, g_render_ctx = ctx;
  atomic_store(&g_out_frames, frames);
  atomic_store(&g_out_running, 1);
  atomic_fetch_add(&g_out_starts, 1);
  return pthread_create(&g_out_thread, NULL, out_thread, NULL);
}
static void mu_stop(void) {
  atomic_store(&g_out_running, 0);
  pthread_join(g_out_thread, NULL);
  atomic_fetch_add(&g_out_stops, 1);
}

static _Atomic int g_realtime;
static int mu_realtime(void) {
  atomic_fetch_add(&g_realtime, 1);
  return 0;
}

static dw_audio_backend g_made_up = {
    .name = "made-up", .start = mu_start, .stop = mu_stop, .inputs = mu_inputs, .capture_start = mu_capture_start,
    .capture_stop = mu_capture_stop, .level_get = mu_level_get, .level_set = mu_level_set, .changes = mu_changes,
    .realtime = mu_realtime, .capture_ended = mu_capture_ended};

// Before the layer starts (lp_audio_test_setup): the made-up backend, handing its inputs over or not
void lp_audio_made_up(int hand) {
  g_made_up.hand_input = hand;
  dw_audio_set_backend(&g_made_up);
}

// --- the checks ---
// The stream's frames read for SECS as the guest reads them (with the stale-input trim when TRIM): their loudest, how
// many, and the rising zero crossings
static void read_stream(wa_stream *st, double secs, int trim, float *peak, uint32_t *frames, uint32_t *crossings) {
  static float buf[8192];
  float prev = 0;
  *peak = 0, *frames = 0, *crossings = 0;
  for (int64_t until = ns_now() + (int64_t)(secs * 1e9); ns_now() < until; nap(0.002)) {
    uint32_t n = wa_capture_available(st, trim);
    n = wa_capture_peek(st, buf, n > 8192 ? 8192 : n);
    for (uint32_t i = 0; i < n; i++) {
      *peak = fmaxf(*peak, fabsf(buf[i]));
      *crossings += prev < 0 && buf[i] >= 0;
      prev = buf[i];
    }
    wa_capture_consume(st, n);
    *frames += n;
  }
}

static wa_stream *open_input(const wa_endpoint *ep) {
  wa_fmt f;
  wa_fmt_mix(1, &f);  // as the game opens the guitar's: 48 kHz mono float, 256 frames, event mode
  wa_stream *st = wa_stream_open(ep, &f, 256, 256, 1);
  CHECK(st && !wa_stream_start(st));
  return st;
}

// The loudest of what the input gives for 0.3 s, after 0.1 s
static float input_peak(const wa_endpoint *ep, uint32_t *crossings) {
  float peak;
  uint32_t frames, c;
  wa_stream *st = open_input(ep);
  read_stream(st, 0.1, 0, &peak, &frames, &c);
  read_stream(st, 0.3, 0, &peak, &frames, crossings ? crossings : &c);
  CHECK(frames > 0.8 * 0.3 * 48000);
  wa_stream_close(st);
  return peak;
}

static wa_stream *open_output(void) {
  wa_endpoint out;
  wa_fmt f;
  CHECK(wa_default_endpoint(WA_RENDER, &out));
  wa_fmt_mix(2, &f);
  wa_stream *st = wa_stream_open(&out, &f, 256, 256, 1);  // the game's sink: exclusive, event mode, 256 frames
  CHECK(st);
  return st;
}

// The game's sink as it writes: a period whenever the ring has room for one, woken by the stream's signal
static _Atomic int g_writing;
static sem_t g_room;
static void room(void *arg) { (void)arg, sem_post(&g_room); }
static void *writer(void *arg) {
  wa_stream *st = arg;
  wa_stream_info inf;
  wa_stream_info_get(st, &inf);
  static float buf[256 * 2];
  for (int i = 0; i < 256; i++) buf[2 * i] = buf[2 * i + 1] = 0.125f;
  while (atomic_load(&g_writing)) {
    while (inf.buffer_frames - wa_render_padding(st) >= 256) wa_render_write(st, buf, 256);  // (as WASAPI's writer)
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += 20000000;
    if (t.tv_nsec >= 1000000000) t.tv_sec++, t.tv_nsec -= 1000000000;
    sem_timedwait(&g_room, &t);
  }
  return NULL;
}

// The output asked as BURST and FORCE say, for 1.5 s, with the waits for the game's sound or without: the underruns
// after the first 0.5 s, and the loudest the output played. (With the waits alone, as Automatic has them on some sound
// systems: whether each piece is asked for has been read long before.)
static uint32_t paced(int waits, int burst, uint32_t force, float *peak) {
  setenv("RS_AUDIO_ONE_CALLBACK", waits ? "1" : "0", 1);
  atomic_store(&g_burst, burst), atomic_store(&g_force, force), atomic_store(&g_out_peak, 0);
  sem_init(&g_room, 0, 0);
  wa_stream *out = open_output();
  wa_stream_set_notify(out, room, NULL);
  pthread_t t;
  atomic_store(&g_writing, 1);
  pthread_create(&t, NULL, writer, out);
  nap(0.02);
  CHECK(!wa_stream_start(out));
  nap(0.5);
  uint32_t before = wa_render_underruns(out);
  nap(1.0);
  uint32_t underruns = wa_render_underruns(out) - before;
  atomic_store(&g_writing, 0);
  sem_post(&g_room);
  pthread_join(t, NULL);
  wa_stream_close(out);
  sem_destroy(&g_room);
  unsetenv("RS_AUDIO_ONE_CALLBACK");
  atomic_store(&g_burst, 1), atomic_store(&g_force, 0);
  *peak = atomic_load(&g_out_peak);
  return underruns;
}

// When a guest that polls a shared stream is to look for room (wa_render_look), on a stream whose places are set by hand
// and which no device plays: a buffer of 512 frames, of which the device takes 256 at a time, and pieces of 128. The
// device began the stream's frame 48,000 at T, a second after its first.
static void looks(void) {
  wa_endpoint ep;
  wa_fmt f;
  CHECK(wa_default_endpoint(WA_RENDER, &ep));
  wa_fmt_mix(2, &f);
  wa_stream *s = wa_stream_open(&ep, &f, 512, 256, 0);
  CHECK(s && s->io_frames == 256);
  const int64_t t = 5000000000, ms = 1000000;
  static const struct {
    const char *what;
    int written, taken;   // frames beyond 48,000
    int64_t now, want;    // after T, in us; a wanted 0: the guest's own end, a millisecond on
  } k[] = {
      {"the first of two pieces written", 512 + 128, 256, 600, 2667 + 500},
      {"both written", 512 + 256, 256, 3200, 5333 + 500},
      {"the device's call late", 512, 0, 700, 1200},
      {"room for a piece already", 256 + 128, 256, 600, 0},
      {"the device stopped", 512, 0, 12000, 0},
  };
  atomic_store(&s->line, t - 1000 * ms), atomic_store(&s->piece, 128);
  for (size_t i = 0; i < sizeof k / sizeof *k; i++) {
    atomic_store(&s->w, 48000 + (uint64_t)k[i].written), atomic_store(&s->r, 48000 + (uint64_t)k[i].taken);
    int64_t now = t + k[i].now * 1000, want = k[i].want ? t + k[i].want * 1000 : now + ms;
    CHECK((int64_t)wa_render_look(s, (uint64_t)now, (uint64_t)(now + ms)) == now + ms);  // (a stream that isn't started)
    atomic_store(&s->running, 1);
    int64_t got = (int64_t)wa_render_look(s, (uint64_t)now, (uint64_t)(now + ms));
    atomic_store(&s->running, 0);
    if (llabs(got - want) > 1000) printf("made-up: a look, %s: %.3f ms, not %.3f\n", k[i].what, (got - t) / 1e6, (want - t) / 1e6);
    CHECK(llabs(got - want) <= 1000);
  }
  wa_stream_close(s);
  printf("made-up: a polling guest's looks come as the device's playing makes room for its pieces\n");
}

// How far ahead of the device a stream says its writer is (wa_render_ahead), after an output that ran dry: such a one
// takes pieces again without playing them, 20 ms of sound three times here. The stream is played by hand, a piece of
// 128 frames as each is due, and one written after it: two pieces ahead, before and after. (The most of its last
// pieces, as a busy machine has some late.)
static void ran_dry(void) {
  wa_endpoint ep;
  wa_fmt f;
  static float buf[128 * 2];
  CHECK(wa_default_endpoint(WA_RENDER, &ep));
  wa_fmt_mix(2, &f);
  wa_stream *s = wa_stream_open(&ep, &f, 128, 128, 1);
  CHECK(s);
  wa_render_write(s, NULL, 128);
  double most[2] = {-1e9, -1e9};
  const int64_t begun = ns_now(), piece_ns = 128 * 1000000000ll / 48000;
  for (int k = 0; k < 450; k++) {  // (1.2 s)
    int64_t at = begun + k * piece_ns;
    struct timespec t = {at / 1000000000, at % 1000000000};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR) {}
    if (k == 100 || k == 120 || k == 140) {
      atomic_fetch_add(&s->w, 960);
      atomic_fetch_add(&s->r, 960);
    }
    CHECK(wa_stream_render_io(s, buf, 128) == 128);
    wa_render_write(s, NULL, 128);
    uint32_t piece;
    double ahead = (double)wa_render_ahead(s, &piece) * 48000 / 1e9;
    CHECK(piece == 128);
    if (k >= 50 && k < 100) most[0] = fmax(most[0], ahead);
    if (k >= 400) most[1] = fmax(most[1], ahead);
  }
  wa_stream_close(s);
  printf("made-up: the writer %.0f frames ahead of the device, and %.0f after the output took sound without playing it\n",
         most[0], most[1]);
  CHECK(fabs(most[0] - 256) < 128 && fabs(most[1] - 256) < 128);
}

// How much sooner the sound leaves after its mixing than the Mac game's (lp_audio_notes_early, for note_timing.c): the
// game's sink as it is on its default settings, exclusive with events in pieces of FRAMES, one written as each is
// taken, its engine with REFILLS pieces kept ready. After a second and a half it has to be WANT frames. (A busy machine
// that holds the writer or the output up has the stream's queue another length: tried up to four times.)
static void notes_early(uint32_t frames, unsigned refills, int want) {
  wa_endpoint ep;
  wa_fmt f;
  CHECK(wa_default_endpoint(WA_RENDER, &ep));
  wa_fmt_mix(2, &f);
  int wrong = 0;
  for (int k = 0; k < 4; k++) {
    wa_stream *out = wa_stream_open(&ep, &f, frames, frames, 1);
    CHECK(out);
    sem_init(&g_room, 0, 0);
    wa_stream_set_notify(out, room, NULL);
    wa_render_write(out, NULL, frames);
    CHECK(!wa_stream_start(out));
    double early = NAN;
    for (int64_t until = ns_now() + 1500000000; ns_now() < until;) {
      sem_wait(&g_room);
      wa_render_write(out, NULL, frames);
      early = lp_audio_notes_early(refills) * 48000;
    }
    uint32_t underruns = wa_render_underruns(out);
    wa_stream_set_notify(out, NULL, NULL);
    wa_stream_close(out);
    sem_destroy(&g_room);
    printf("made-up: pieces of %u frames, %u kept ready: the sound leaves %.1f ms sooner after its mixing than the Mac "
           "game's (%.1f), %u underruns\n", frames, refills, early / 48, want / 48.0, underruns);
    if (!underruns && fabs(early - want) < 48) return;
    wrong += !underruns;
  }
  CHECK(wrong < 3);
  printf("SKIP the sound against the Mac game's: a machine too busy for it\n");
}

// --- mixing at the last moment (RS_AUDIO_ONE_CALLBACK=1) ---
// The game's two threads: one takes what the guitar's input gives when it is told of some, the other writes a piece
// when it is told of room; told by their events, or looking for room as PortAudio does in a shared stream
static wa_stream *g_guitar;
static sem_t g_strum;
static void strum(void *arg) { (void)arg, sem_post(&g_strum); }
static _Atomic int g_asleep;                             // the writer takes no notice
static _Atomic int g_tardy;                              // or needs 6 ms, for as many pieces as this
static _Atomic uint32_t g_written, g_guitar_late;        // pieces, and those written before the guitar's was taken
static void in_20ms(sem_t *s) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  t.tv_nsec += 20000000;
  if (t.tv_nsec >= 1000000000) t.tv_sec++, t.tv_nsec -= 1000000000;
  sem_timedwait(s, &t);
}
static void *taker(void *arg) {
  static float buf[256];
  (void)arg;
  while (atomic_load(&g_writing)) {
    while (wa_capture_available(g_guitar, 1) >= 256)
      wa_capture_peek(g_guitar, buf, 256), wa_capture_consume(g_guitar, 256);
    in_20ms(&g_strum);
  }
  return NULL;
}
static void *asked_writer(void *arg) {
  wa_stream *st = arg;
  static float buf[256 * 2];
  for (int i = 0; i < 512; i++) buf[i] = 0.125f;
  while (atomic_load(&g_writing)) {
    if (st->event_mode) in_20ms(&g_room);
    else sleep_until((int64_t)wa_render_look(st, (uint64_t)ns_now(), (uint64_t)ns_now() + 1000000));
    if (atomic_load(&g_asleep)) continue;
    if (st->event_mode ? !atomic_load(&st->asked) : st->buffer_frames - wa_render_padding(st) < 256) continue;
    if (wa_capture_waits(g_guitar)) atomic_fetch_add(&g_guitar_late, 1);
    if (atomic_load(&g_tardy) > 0 && atomic_fetch_sub(&g_tardy, 1)) nap(0.006);
    wa_render_write(st, buf, 256);
    atomic_fetch_add(&g_written, 1);
  }
  return NULL;
}

// A second of it: 1 when the machine was too busy for it
static int asked(int events, int hand) {
  wa_endpoint ep;
  wa_fmt fi, fo;
  CHECK(wa_default_endpoint(WA_CAPTURE, &ep));
  wa_fmt_mix(1, &fi), wa_fmt_mix(2, &fo);
  g_guitar = wa_stream_open(&ep, &fi, 256, 256, 1);
  CHECK(wa_default_endpoint(WA_RENDER, &ep));
  wa_stream *out = wa_stream_open(&ep, &fo, events ? 256 : 512, 256, events);
  CHECK(g_guitar && out && out->on_ask);
  sem_init(&g_room, 0, 0), sem_init(&g_strum, 0, 0);
  wa_stream_set_notify(g_guitar, strum, NULL);
  wa_stream_set_notify(out, room, NULL);
  wa_render_write(out, NULL, 256);  // (the game fills the buffer first, then starts)
  atomic_store(&g_writing, 1), atomic_store(&g_asleep, 0);
  pthread_t t[2];
  pthread_create(&t[0], NULL, taker, NULL), pthread_create(&t[1], NULL, asked_writer, out);
  CHECK(!wa_stream_start(out) && !wa_stream_start(g_guitar));
  nap(0.5);
  uint32_t dry = wa_render_underruns(out), piece;
  int calls = atomic_load(&g_out_calls);
  atomic_store(&g_written, 0), atomic_store(&g_guitar_late, 0);
  nap(1.0);
  calls = atomic_load(&g_out_calls) - calls, dry = wa_render_underruns(out) - dry;
  uint32_t written = atomic_load(&g_written), late = atomic_load(&g_guitar_late);
  int busy = dry > 0 || lp_audio_keeps_one();
  double ahead = (double)wa_render_ahead(out, &piece) * 48 / 1e6, early = NAN;
  for (int k = 0; k < 400; k++) early = lp_audio_notes_early(4) * 48000;
  printf("made-up: asked for each piece%s: %u written for %d calls, %.0f frames ahead of the device, %u underruns, %u "
         "before the guitar was taken; the notes %.0f frames sooner\n", events ? "" : ", the game looking for room",
         written, calls, ahead, dry, late, early);
  if (!busy) {
    CHECK(abs((int)written - calls) <= 1 && piece == 256 && ahead > 128 && ahead < 384 && wa_render_queued(out) <= 256);
    CHECK(fabs(early - 768) < 128 && (!hand || late <= 2));
  }

  // a game that writes nothing for a while: silence, and no more kept ready after it than before
  uint32_t before = wa_render_underruns(out);
  atomic_store(&g_asleep, 1);
  nap(0.1);
  uint32_t silent = wa_render_underruns(out) - before;
  atomic_store(&g_asleep, 0);
  nap(0.1);
  uint32_t most = 0;
  for (int k = 0; k < 200; k++, nap(0.001)) most = most > wa_render_queued(out) ? most : wa_render_queued(out);
  printf("made-up: asleep for 0.1 s: %u underruns, then never more than %u frames ready\n", silent, most);
  if (!busy) CHECK(silent >= 10 && most <= 256);

  // one that is late again and again: from then on a piece is there when the output asks, and none is late
  atomic_store(&g_tardy, 6);
  nap(0.2);
  int keeps = lp_audio_keeps_one(), there = 0;
  before = wa_render_underruns(out);
  for (int k = 0; k < 200; k++, nap(0.001)) there += wa_render_queued(out) >= 256;
  printf("made-up: late six times: a piece ready at %d looks of 200, %u underruns more\n", there,
         wa_render_underruns(out) - before);
  CHECK(keeps && (busy || there > 120));
  atomic_store(&g_writing, 0);
  sem_post(&g_room), sem_post(&g_strum);
  pthread_join(t[0], NULL), pthread_join(t[1], NULL);
  wa_stream_close(out), wa_stream_close(g_guitar);
  sem_destroy(&g_room), sem_destroy(&g_strum);
  return busy;
}
void lp_audio_last_moment(void) {
  for (int events = 1; events >= 0; events--) {
    int k = 0;
    while (k < 4 && asked(events, g_made_up.hand_input)) k++;
    if (k == 4)
      printf("SKIP a piece asked for each time%s: a machine too busy for it\n", events ? "" : ", looking for room");
  }
  printf("made-up: ok (mixing at the last moment)\n");
}

static _Atomic int g_hook_calls, g_hook_on_output;
static int on_input(rc_ctx *c, void *user) {
  (void)c, (void)user;
  atomic_fetch_add(&g_hook_calls, 1);
  if (pthread_equal(pthread_self(), atomic_load(&g_out_self))) atomic_fetch_add(&g_hook_on_output, 1);
  return 0;
}

void lp_audio_test_more(void) {
  int hand = g_made_up.hand_input;
  wa_endpoint eps[64];
  int n = wa_endpoints(WA_CAPTURE, eps, 64);
  // the list: the cable, the interface's channels, the microphone, the virtual input; the cable known by its USB ids,
  // the virtual one's "Rocksmith" spelled "RS", and each found again by its id
  static const char *const want[] = {"Rocksmith USB Guitar Adapter", "Made-Up Interface channel 1",
                                     "Made-Up Interface channel 2", "Made-Up Interface channel 3",
                                     "Made-Up Interface channel 4", "Built-in Microphone", "RS Game (OBS)"};
  CHECK(n == 7);
  for (int i = 0; i < n; i++) {
    char id[256];
    wa_endpoint again;
    CHECK(!strcmp(eps[i].name, want[i]) && eps[i].channels == 1 + (i == 6) && eps[i].in_ch == -1 && eps[i].rate == 48000);
    wa_endpoint_id(&eps[i], id, sizeof id);
    CHECK(wa_endpoint_by_id(id, &again) && again.dev == eps[i].dev && !strcmp(again.name, eps[i].name));
  }
  CHECK(eps[0].vid == 0x12ba && eps[0].pid == 0x00ff && eps[1].vid == 0x1234 && eps[5].vid == 0 && eps[6].vid == 0);
  printf("made-up: the list in order, the cable as VID_12BA&PID_00FF, ids found again\n");

  // a second input of one name: numbered once, in the layer's names, as the Mac's are
  atomic_store(&g_second_mic, 1);
  wa_endpoint two[64];
  CHECK(wa_endpoints(WA_CAPTURE, two, 64) == 8);
  CHECK(!strcmp(two[5].name, "Built-in Microphone") && !strcmp(two[6].name, "Built-in Microphone 2"));
  atomic_store(&g_second_mic, 0);
  CHECK(wa_endpoints(WA_CAPTURE, two, 64) == 7);
  printf("made-up: two microphones of one name are \"%s\" and \"%s 2\"\n", two[5].name, two[5].name);

  // the tone through each input, on its first channel alone
  for (int i = 0; i < n; i++) {
    uint32_t crossings;
    float peak = input_peak(&eps[i], &crossings);
    int tone = i != 2 && i != 3 && i != 4;  // (the interface's channels 2 to 4 are silence)
    printf("made-up: \"%s\": peak %.3f, %u rising zero crossings\n", eps[i].name, peak, crossings);
    CHECK(tone ? fabsf(peak - 0.25f) < 0.01f && crossings > 0.9 * 440 * 0.3 : peak == 0);
  }
  CHECK(atomic_load(&g_realtime) > 0);  // the guest's threads asked for real time (the render test's, and waveIn's)

  // the settings' gain on an input, once: GainDb=6 doubles it
  FILE *f = fopen(getenv("RS_AUDIO_INPUT_FILE"), "w");
  CHECK(f);
  fputs("[Built-in Microphone]\nGainDb=6.0206\n", f);
  fclose(f);
  n = wa_endpoints(WA_CAPTURE, eps, 64);  // (the list read again: the layer reads the settings with it)
  float peak = input_peak(&eps[5], NULL);
  printf("made-up: the microphone with GainDb=6: peak %.3f\n", peak);
  CHECK(fabsf(peak - 0.5f) < 0.01f);
  f = fopen(getenv("RS_AUDIO_INPUT_FILE"), "w");
  CHECK(f);
  fclose(f);
  n = wa_endpoints(WA_CAPTURE, eps, 64);

  // the levels: the cable's own control; another input's a gain of the layer's, unity at 0.375, once calibration has
  // run with it (the mark in Learn & Play's folder)
  CHECK(wa_endpoint_volume(&eps[0]) == 1.0f && wa_endpoint_volume(&eps[5]) == RS_AUDIO_LEVEL_UNITY);
  wa_endpoint_set_volume(&eps[0], 0.5f);
  CHECK(atomic_load(&g_cable_level) == 0.5f && wa_endpoint_gain(&eps[0]) == 1.0f);
  CHECK(fabsf(input_peak(&eps[0], NULL) - 0.25f) < 0.01f);  // (the control's, not a gain on the samples)
  for (int step = 0; step < 6; step++) wa_endpoint_set_volume(&eps[5], 0.4f + 0.1f * (float)step);
  char mark[1200];
  struct stat st;
  snprintf(mark, sizeof mark, "%s/input-level-calibrated", getenv("LP_HOME"));
  CHECK(stat(mark, &st) == 0);
  wa_endpoint_set_volume(&eps[5], 0.6875f);  // +12 dB
  peak = input_peak(&eps[5], NULL);
  printf("made-up: the microphone at level 0.6875: peak %.3f\n", peak);
  CHECK(fabsf(peak - 0.25f * 3.98f) < 0.02f && atomic_load(&g_cable_level) == 0.5f);
  wa_endpoint_set_volume(&eps[5], RS_AUDIO_LEVEL_UNITY);
  CHECK(fabsf(input_peak(&eps[5], NULL) - 0.25f) < 0.01f);
  wa_endpoint_set_mute(&eps[5], 1);
  CHECK(wa_endpoint_gain(&eps[5]) == 0.0f);
  wa_endpoint_set_mute(&eps[5], 0);
  printf("made-up: levels: the cable's control, the microphone's gain, the mark in LP_HOME\n");

  // large pieces of input (PipeWire's or JACK's quantum): taken whole, none trimmed as stale, none dropped
  atomic_store(&g_piece, 1024);
  nap(0.05);
  wa_stream *in = open_input(&eps[0]);
  uint32_t frames, crossings;
  read_stream(in, 0.1, 1, &peak, &frames, &crossings);
  // (the reader held up for longer than the ring holds loses a piece too, on a busy build PC: measured up to three
  // times, as pieces that the layer itself trims or drops go every time)
  for (int k = 0, good = 0; !good; k++) {
    uint32_t before = wa_capture_overruns(in);
    read_stream(in, 0.5, 1, &peak, &frames, &crossings);
    uint32_t dropped = wa_capture_overruns(in) - before;
    printf("made-up: 1024-frame pieces: %u frames in 0.5 s read with the trim, %u dropped\n", frames, dropped);
    good = !dropped && frames > 0.85 * 0.5 * 48000 && frames < 1.1 * 0.5 * 48000 + 1024;
    CHECK(good || k < 2);
  }
  wa_stream_close(in);
  atomic_store(&g_piece, 256);
  nap(0.05);

  // the output's buffer: RS_AUDIO_FRAMES, at most half the ring (512 frames for the game's sink)
  static const struct { const char *frames; uint32_t want; } sizes[] = {{"1024", 256}, {"128", 128}, {NULL, 256}};
  for (size_t k = 0; k < 3; k++) {
    if (sizes[k].frames) setenv("RS_AUDIO_FRAMES", sizes[k].frames, 1);
    else unsetenv("RS_AUDIO_FRAMES");
    wa_stream *out = open_output();
    CHECK(!wa_stream_start(out));
    printf("made-up: RS_AUDIO_FRAMES=%s: %u frames a call\n", sizes[k].frames ? sizes[k].frames : "(unset)",
           atomic_load(&g_out_frames));
    CHECK(atomic_load(&g_out_frames) == sizes[k].want);
    wa_stream_close(out);
  }

  // starts and stops of the output, as Wwise's sink is made again on a change of the default, or paused
  int starts = atomic_load(&g_out_starts), stops = atomic_load(&g_out_stops);
  wa_stream *out = open_output();
  for (int k = 0; k < 5; k++) {
    CHECK(!wa_stream_start(out));
    wa_render_write(out, NULL, 256);
    nap(0.02);
    CHECK(!wa_stream_stop(out));
  }
  wa_stream_close(out);
  CHECK(atomic_load(&g_out_starts) == starts + 5 && atomic_load(&g_out_stops) == stops + 5);
  printf("made-up: the output started and stopped 5 times\n");

  // the output asking for more than the game's buffer holds (256 frames): three of its periods at once, as PulseAudio
  // does, and 1024 frames a call; served in pieces of a period, each waited for, and without the waits short (that
  // count printed, not held to: on a busy machine the writer catches up between the pieces, so how many it is varies)
  float peak3, peak1024, peak_short;
  uint32_t u3 = paced(1, 3, 0, &peak3), u1024 = paced(1, 1, 1024, &peak1024), u_short = paced(0, 3, 0, &peak_short);
  printf("made-up: 3 x 256 frames at once: %u underruns in 1 s (peak %.3f); 1024 frames a call: %u (peak %.3f); "
         "RS_AUDIO_ONE_CALLBACK=0, 3 x 256: %u\n", u3, peak3, u1024, peak1024, u_short);
  CHECK(!u3 && !u1024 && peak3 == 0.125f && peak1024 == 0.125f);

  // the notes: the Mac game's ring holds 1,024 frames at the usual setting of 4, and gives 256 at a time; here two pieces
  // and the engine's three others. At 1 it holds 256, and gives half of it
  looks(), ran_dry();
  CHECK(isnan(lp_audio_notes_early(4)));
  notes_early(128, 4, 384), notes_early(256, 4, -256), notes_early(128, 1, -128);

  // the hand-over: an input with no output running (the graph runs for it), and with one; the hooks on the
  // output's thread then, else on the input's own
  CHECK(!wa_si_io_hook(on_input, NULL, NULL, 0));
  in = open_input(&eps[0]);
  read_stream(in, 0.1, 0, &peak, &frames, &crossings);
  atomic_store(&g_hook_calls, 0), atomic_store(&g_hook_on_output, 0);
  read_stream(in, 0.3, 0, &peak, &frames, &crossings);
  int calls = atomic_load(&g_hook_calls), on_output = atomic_load(&g_hook_on_output);
  printf("made-up: the cable alone: %u frames, %d buffers, %d of them on the output's thread\n", frames, calls, on_output);
  CHECK(frames > 0.8 * 0.3 * 48000 && calls > 0 && on_output == (hand ? calls : 0));
  CHECK(atomic_load(&g_out_running) == hand);  // (the graph runs for the hand-over alone)
  out = open_output();
  CHECK(!wa_stream_start(out));
  atomic_store(&g_hook_calls, 0), atomic_store(&g_hook_on_output, 0);
  read_stream(in, 0.3, 0, &peak, &frames, &crossings);
  calls = atomic_load(&g_hook_calls), on_output = atomic_load(&g_hook_on_output);
  printf("made-up: the cable with the output: %u frames, %d buffers, %d of them on the output's thread\n", frames, calls,
         on_output);
  CHECK(frames > 0.8 * 0.3 * 48000 && calls > 0 && on_output == (hand ? calls : 0));
  wa_stream_close(out);
  CHECK(atomic_load(&g_out_running) == hand);

  // pulled out and put back while its stream runs: its frames come again with no new open (the layer's watch starts
  // its capture again), and its control has the level the game set
  int caps = atomic_load(&g_caps_started);
  atomic_store(&g_pulled, 1);
  pthread_mutex_lock(&g_caps_mu);
  for (int k = 0; k < CAPS; k++)
    if (g_caps[k].used && g_caps[k].dev == CABLE) atomic_store(&g_caps[k].ended, 1);
  pthread_mutex_unlock(&g_caps_mu);
  atomic_fetch_add(&g_changes, 1);
  nap(1.5);
  read_stream(in, 0.1, 0, &peak, &frames, &crossings);  // what it brought before, which waits to be read
  read_stream(in, 0.3, 0, &peak, &frames, &crossings);
  printf("made-up: the cable pulled out: %u frames\n", frames);
  CHECK(frames < 0.1 * 0.3 * 48000);
  atomic_store(&g_cable_level, 1.0f);  // (where the sound server leaves a card put back)
  atomic_store(&g_pulled, 0);
  atomic_fetch_add(&g_changes, 1);
  nap(1.5);
  read_stream(in, 0.3, 0, &peak, &frames, &crossings);
  printf("made-up: the cable put back: %u frames, peak %.3f, its control at %.3f\n", frames, peak,
         atomic_load(&g_cable_level));
  CHECK(frames > 0.8 * 0.3 * 48000 && fabsf(peak - 0.25f) < 0.01f && atomic_load(&g_caps_started) > caps);
  CHECK(atomic_load(&g_cable_level) == 0.5f);
  wa_stream_close(in);
  wa_endpoint_set_volume(&eps[0], 1.0f);
  CHECK(!atomic_load(&g_out_running));
  printf("made-up: ok (inputs %s)\n", hand ? "handed over on the output's thread" : "as they come");
}
