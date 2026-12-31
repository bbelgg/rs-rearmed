// The AAudio backend (android/compat/rs_audio_aaudio.c) on a made-up AAudio (aaudio_fake.c) with made-up lists of
// devices, as RsAudio.java would tell them: which inputs the game gets and how they are opened, where the output goes
// with each thing plugged in, the game's buffers in the phone's sizes with no sample lost, and streams that end.
//   cc -D'__INTRODUCED_IN(x)=' -I<a folder whose aaudio is the NDK's> ... : aaudio_unit_test.sh
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "aaudio_fake.h"
#include "rs_audio_aaudio.h"
#include "rs_audio_input.h"

static int ini_channel = -1;  // what guitar-input.ini names, which is another test's (shims/coreaudio/test)
void rs_audio_input_for(const char *name, rs_audio_input *s) {
  (void)name, memset(s, 0, sizeof *s), s->channel = ini_channel;
}

static int bad, checks;
#define CHECK(c, ...) \
  (checks++, (c) ? 0 : (bad++, printf("%s:%d: %s:", __FILE__, __LINE__, #c), printf(" " __VA_ARGS__), puts("")))

static void nap(int ms) {
  struct timespec t = {ms / 1000, ms % 1000 * 1000000L};
  nanosleep(&t, NULL);
}
#define UNTIL(c) do { for (int k = 0; k < 300 && !(c); k++) nap(10); CHECK(c); } while (0)

// AudioDeviceInfo's types
enum { SPEAKER = 2, HEADPHONES = 4, A2DP = 8, USB = 11, MIC = 15, TELEPHONY = 18, USB_HEADSET = 22 };
#define PHONE                                                                         \
  {2, SPEAKER, 0, 2, "Phone", "", 0, 0}, {5, TELEPHONY, 0, 1, "Phone", "", 0, 0},     \
      {8, MIC, 1, 2, "Phone", "bottom", 0, 0}, {9, MIC, 1, 2, "Phone", "back", 0, 0}, \
      {10, TELEPHONY, 1, 1, "Phone", "", 0, 0}
#define CABLE {21, USB, 1, 1, "Rocksmith USB Guitar Adapter", "card=1;device=0", 0x12ba, 0x00ff}
#define INTERFACE(in, out) {in, USB, 1, 8, "UMC202HD 192k", "card=1;device=0", 0x1397, 0x0507}, \
                           {out, USB, 0, 2, "UMC202HD 192k", "card=1;device=0", 0x1397, 0x0507}
#define TELL(...)                                      \
  do {                                                 \
    const rs_aaudio_device l[] = {__VA_ARGS__};        \
    rs_aaudio_devices(l, (int)(sizeof l / sizeof *l)); \
  } while (0)

static const dw_audio_backend *b;
static dw_audio_input in[16];
static int list(void) { return memset(in, 0, sizeof in), b->inputs(in, 16); }

// --- the inputs ---
static void inputs(void) {
  TELL(PHONE);
  CHECK(list() == 1, "%d inputs", list());
  CHECK(!strcmp(in[0].name, "Microphone") && !in[0].usb);
  // the cable: it alone, as the phone records from one device at a time
  TELL(PHONE, CABLE);
  CHECK(list() == 1);
  CHECK(!strcmp(in[0].name, "Rocksmith USB Guitar Adapter") && in[0].usb && in[0].channels == 1 && in[0].device == 21 &&
        !in[0].outputs);
  CHECK(!strcmp(in[0].model, "Rocksmith USB Guitar Adapter:12BA:00FF"), "%s", in[0].model);
  char uid[sizeof in[0].uid];
  strcpy(uid, in[0].uid);
  // the cable by its ids alone, whatever Android calls it, and by its name alone: the same input each time
  TELL(PHONE, {33, USB, 1, 1, "USB Audio Device", "card=2;device=0", 0x12ba, 0x00ff});
  CHECK(list() == 1 && !strcmp(in[0].name, "Rocksmith USB Guitar Adapter") && !strcmp(in[0].uid, uid) &&
        in[0].device == 33);
  TELL(PHONE, {34, USB_HEADSET, 1, 1, "USB-Audio - Hercules Rocksmith USB Guitar Adapter", "card=3;device=0", 0, 0});
  CHECK(list() == 1 && !strcmp(in[0].name, "Rocksmith USB Guitar Adapter") && !strcmp(in[0].uid, uid) &&
            in[0].device == 34,
        "%s", in[0].name);
  // two cables: two inputs, told apart
  TELL(PHONE, CABLE, {22, USB, 1, 1, "Rocksmith USB Guitar Adapter", "card=2;device=0", 0x12ba, 0x00ff});
  CHECK(list() == 2 && strcmp(in[0].uid, in[1].uid) && in[1].device == 22);
  // an interface: its name as it is, two channels of its eight, an output too
  TELL(PHONE, INTERFACE(41, 42));
  CHECK(list() == 1 && !strcmp(in[0].name, "UMC202HD 192k") && in[0].channels == 2 && in[0].outputs);
  ini_channel = 4;
  CHECK(list() == 1 && in[0].channels == 8);
  ini_channel = -1;
  // a headset by wire as well: not beside the cable; and the microphone where the settings ask for it alone
  TELL(PHONE, {12, 3, 1, 1, "Phone", "", 0, 0});
  CHECK(list() == 2);
  TELL(PHONE, {12, 3, 1, 1, "Phone", "", 0, 0}, CABLE);
  CHECK(list() == 1 && in[0].usb);
  setenv("RS_AUDIO_ONLY_INPUT", "Microphone", 1);
  CHECK(list() == 1 && !strcmp(in[0].name, "Microphone"));
  unsetenv("RS_AUDIO_ONLY_INPUT");
  rs_aaudio_microphone(0);
  CHECK(list() == 0);
  rs_aaudio_microphone(1);
}

// --- the output ---
static float next;       // the game's sound: 0, 1, 2... on the left, and the same below 0 on the right
static _Atomic int renders;
static void render(void *ctx, float *l, float *r, uint32_t n) {
  (void)ctx;
  for (uint32_t i = 0; i < n; i++) l[i] = next, r[i] = -next, next += 1;
  renders++;
}
static int on(int device) { AAudioStream *s = fake_output(); return s && s->started && s->device == device; }

static _Atomic int silent;
static void silence(void *ctx, const float *x, uint32_t n) {
  (void)ctx;
  for (uint32_t i = 0; i < n * (uint32_t)in[0].channels; i++) bad += x[i] != 0;
  silent += (int)n;
}

static void output(void) {
  TELL(PHONE);
  CHECK(!b->start(48000, 256, render, NULL));
  AAudioStream *s = fake_output();
  CHECK(on(2) && !s->asked && s->rate == 48000 && s->channels == 2 && s->float_format && s->low_latency &&
        s->exclusive && s->usage == AAUDIO_USAGE_GAME);
  CHECK(s->buffer == 192, "%d", s->buffer);
  // every size a phone may ask in: no sample lost, none twice
  static const int sizes[] = {96, 64, 960, 192, 1, 255, 256, 257, 4096, 5000, 96};
  static float buf[2 * 5000];
  float at = next;
  int wrong = 0;
  CHECK(at == 0);
  for (int k = 0; k < 400; k++) {
    int n = sizes[k % (int)(sizeof sizes / sizeof *sizes)];
    fake_play(s, buf, n);
    for (int i = 0; i < n; i++, at += 1) wrong += buf[2 * i] != at || buf[2 * i + 1] != -at;
  }
  CHECK(!wrong, "%d samples out of place", wrong);
  // gaps: a burst more each time, to eight bursts and no further
  for (int k = 0; k < 12; k++) s->xruns++, fake_play(s, buf, 96);
  CHECK(s->buffer == 8 * 96, "%d", s->buffer);
  char say[200];
  rs_aaudio_describe(say, sizeof say);
  CHECK(strstr(say, "output open") && strstr(say, "gaps 12"), "%s", say);

  // the stream ends (what it was on is gone): opened again, and the game's sound goes on meanwhile
  int opened = fake_opened, before = renders;
  fake_disconnect(s);
  UNTIL(fake_opened == opened + 1 && on(2));
  CHECK(fake_play(fake_output(), buf, 960) && renders > before && buf[2] == buf[0] + 1);

  // the cable: plays nothing, so the output isn't touched
  opened = fake_opened;
  TELL(PHONE, CABLE);
  nap(100);
  CHECK(fake_opened == opened && on(2));

  // an interface that plays too. Android moves the phone's choice to it: the stream ends; the next is on the speaker
  fake_choice = 42;
  TELL(PHONE, INTERFACE(41, 42));
  fake_disconnect(fake_output());
  UNTIL(on(2) && fake_output()->asked == 2);
  // headphones as well: on them
  TELL(PHONE, INTERFACE(41, 42), {51, HEADPHONES, 0, 2, "Phone", "", 0, 0});
  UNTIL(on(51));
  TELL(PHONE, INTERFACE(41, 42), {52, A2DP, 0, 2, "Buds", "", 0, 0});
  UNTIL(on(52));
  TELL(PHONE, INTERFACE(41, 42));
  UNTIL(on(2));
  // unplugged: the phone's choice again, and followed
  fake_choice = 2;
  TELL(PHONE);
  UNTIL(on(2) && !fake_output()->asked);

  // a headset on USB stays the phone's choice, with its microphone or not
  fake_choice = 62;
  TELL(PHONE, {61, USB_HEADSET, 1, 1, "Headset", "card=1;device=0", 0x18d1, 1},
       {62, USB_HEADSET, 0, 2, "Headset", "card=1;device=0", 0x18d1, 1});
  fake_disconnect(fake_output());
  UNTIL(on(62) && !fake_output()->asked);

  // RS_AUDIO_OUTPUT_NODE
  setenv("RS_AUDIO_OUTPUT_NODE", "phone", 1);
  fake_choice = 42;
  TELL(PHONE, INTERFACE(41, 42));
  fake_disconnect(fake_output());
  UNTIL(on(42) && !fake_output()->asked);
  setenv("RS_AUDIO_OUTPUT_NODE", "speaker", 1);
  TELL(PHONE, INTERFACE(41, 42));
  UNTIL(on(2) && fake_output()->asked == 2);
  setenv("RS_AUDIO_OUTPUT_NODE", "UMC202", 1);
  TELL(PHONE, INTERFACE(41, 42));
  UNTIL(on(42) && fake_output()->asked == 42);
  unsetenv("RS_AUDIO_OUTPUT_NODE");

  // a speaker that can't be opened: the phone's choice after two tries
  fake_refuse = 2;
  TELL(PHONE, INTERFACE(41, 42));
  UNTIL(on(42) && !fake_output()->asked);
  fake_refuse = 0, fake_choice = 2;

  // the background: closed, the game's sound on the clock; back: open
  before = renders;
  rs_aaudio_background(1);
  UNTIL(!fake_output());
  nap(300);
  CHECK(renders - before > 20 && renders - before < 120, "%d buffers in 0.3 s and a little", renders - before);
  // an input asked for meanwhile hears silence, and ends when the app is back: the layer then starts it again at once
  void *quiet = b->capture_start(&in[0], 48000, 256, silence, NULL);
  nap(300);
  CHECK(quiet && !fake_input() && !b->capture_ended(quiet) && silent > 7200 && silent < 28800, "%d frames in 0.3 s",
        silent);
  TELL(PHONE);
  rs_aaudio_background(0);
  UNTIL(on(2));
  CHECK(b->capture_ended(quiet));
  b->capture_stop(quiet);
  int then = silent;
  nap(50);
  CHECK(silent == then);
  b->stop();
  CHECK(!fake_output());
  before = renders;
  nap(50);
  CHECK(renders == before);
}

// The game stops its sound and starts it again while the stream before is on its way out, its callback still running:
// that one is silent, and the game's sound goes to the new one alone
static void two_streams(void) {
  static float buf[2 * 4096];
  TELL(PHONE);
  next = 1;
  CHECK(!b->start(48000, 256, render, NULL));
  AAudioStream *old = fake_output();
  fake_play(old, buf, 96);
  fake_hold = 1;
  rs_aaudio_background(1);
  UNTIL(fake_hold == 2);
  b->stop();
  rs_aaudio_background(0);
  next = 1;
  CHECK(!b->start(48000, 256, render, NULL));
  AAudioStream *now = fake_output();
  CHECK(now != old && now->started && old->started);
  int before = renders, wrong = 0;
  float at = 1;
  for (int k = 0; k < 20; k++) {
    CHECK(fake_play(old, buf, 480));
    for (int i = 0; i < 2 * 480; i++) wrong += buf[i] != 0;
    CHECK(fake_play(now, buf, 480));
    for (int i = 0; i < 480; i++, at += 1) wrong += buf[2 * i] != at || buf[2 * i + 1] != -at;
  }
  CHECK(!wrong && renders - before == (20 * 480 + 255) / 256, "%d samples out of place, %d buffers", wrong,
        renders - before);
  fake_hold = 0;
  UNTIL(!old->started);
  CHECK(on(2));
  b->stop();
}

// An output that asks in lumps (960 frames every 20 ms): the game is asked evenly, and no sample is lost
static int64_t asked_ns[2000];
static _Atomic int nasked;
static void render_timed(void *ctx, float *l, float *r, uint32_t n) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  if (nasked < 2000) asked_ns[nasked] = (int64_t)t.tv_sec * 1000000000 + t.tv_nsec, nasked++;
  render(ctx, l, r, n);
}
static void lumps(void) {
  static float buf[2 * 960];
  fake_burst = 960, next = 1;
  CHECK(!b->start(48000, 256, render_timed, NULL));
  int heard_from = -1, wrong = 0;
  float at = 0;
  for (int k = 0; k < 100; k++) {
    nap(20);
    fake_play(fake_output(), buf, 960);
    for (int i = 0; i < 960; i++) {
      if (!at && buf[2 * i]) at = buf[2 * i], heard_from = k;
      if (at) wrong += buf[2 * i] != at || buf[2 * i + 1] != -at, at += 1;
    }
  }
  char say[200];
  rs_aaudio_describe(say, sizeof say);
  int together = 0;  // three buffers asked for within 3 ms
  for (int i = 2; i < nasked; i++) together += asked_ns[i] - asked_ns[i - 2] < 3000000;
  CHECK(heard_from >= 0 && heard_from < 5, "heard from lump %d", heard_from);
  CHECK(!wrong && strstr(say, "gaps 0"), "%d samples out of place; %s", wrong, say);
  CHECK(together < 10, "%d times", together);
  b->stop();
  fake_burst = 96;
}

// --- an input ---
static float heard[4096];
static int nheard;
static void capture(void *ctx, const float *x, uint32_t n) {
  (void)ctx;
  memcpy(heard + nheard, x, n * sizeof *x);
  nheard += (int)n;
}

static void input(void) {
  TELL(PHONE, CABLE);
  CHECK(list() == 1);
  void *h = b->capture_start(&in[0], 48000, 256, capture, NULL);
  AAudioStream *s = fake_input();
  CHECK(h && s && s->started && s->asked == 21 && s->rate == 48000 && s->channels == 1 && s->float_format &&
        s->low_latency);
  CHECK(s->preset == AAUDIO_INPUT_PRESET_VOICE_RECOGNITION, "%d", s->preset);
  float x[3000];
  for (int i = 0; i < 3000; i++) x[i] = (float)i / 3000;
  fake_play(s, x, 3000);  // (more than the layer takes at once: in pieces)
  CHECK(nheard == 3000 && !memcmp(heard, x, sizeof x));
  CHECK(!b->capture_ended(h));
  s->device = 8;  // Android 17 moves a stream whose device goes: the phone's microphone is no guitar
  CHECK(b->capture_ended(h));
  b->capture_stop(h);
  CHECK(!fake_input());
  h = b->capture_start(&in[0], 48000, 256, capture, NULL);
  fake_disconnect(fake_input());
  CHECK(b->capture_ended(h));
  b->capture_stop(h);
  static const struct { const char *name; int preset; } presets[] = {
      {"unprocessed", AAUDIO_INPUT_PRESET_UNPROCESSED}, {"performance", AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE}};
  for (int k = 0; k < 2; k++) {
    setenv("RS_AUDIO_ANDROID_PRESET", presets[k].name, 1);
    h = b->capture_start(&in[0], 48000, 256, capture, NULL);
    CHECK(fake_input()->preset == presets[k].preset);
    b->capture_stop(h);
  }
}

int main(void) {
  b = rs_aaudio_backend();
  rs_aaudio_microphone(1);
  inputs();
  output();
  two_streams();
  lumps();
  input();
  printf("AAudio backend: %d checks, %d wrong\n", checks, bad);
  return bad != 0;
}
