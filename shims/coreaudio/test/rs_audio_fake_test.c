// rs_audio_fake: the switch, the tone, WAV files and the test input as a device, through the HAL calls of
// rs_audio_host.h, its I/O function run in real time. No game. --off: the same calls with the switch unset. --live:
// live channels fed by a made-up capture, as iOS's RemoteIO feeds them. --cables: two cables (RS_AUDIO_FAKE_CABLES)
// beside the test input, each a device of its own, run at once.
#include "rs_audio_fake.h"

#include <mach/mach_time.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "rs_audio_host.h"
#include "rs_audio_input.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define NEAR(a, b, e) (fabs((double)(a) - (double)(b)) < (e))

// ------------------------------------------------------------------------------------------------
// The switch
// ------------------------------------------------------------------------------------------------
static void test_parse(void) {
  rs_audio_fake_source s[RS_AUDIO_FAKE_MAX_CHANNELS];
  CHECK(rs_audio_fake_parse(NULL, s, 8) == 0);
  CHECK(rs_audio_fake_parse("", s, 8) == 0);
  CHECK(rs_audio_fake_parse("  ", s, 8) == 0);
  CHECK(rs_audio_fake_parse("0", s, 8) == 0);
  CHECK(rs_audio_fake_parse("tone:35,silence", s, 8) == 2);
  CHECK(s[0].kind == RS_AUDIO_FAKE_TONE && s[0].midi == 35 && s[0].seconds == 2);
  CHECK(s[1].kind == RS_AUDIO_FAKE_SILENCE);
  CHECK(rs_audio_fake_parse(" tone:40.5:3 , /some/where/take 1.wav ,SILENCE", s, 8) == 3);
  CHECK(s[0].kind == RS_AUDIO_FAKE_TONE && s[0].midi == 40.5f && s[0].seconds == 3);
  CHECK(s[1].kind == RS_AUDIO_FAKE_WAV && !strcmp(s[1].path, "/some/where/take 1.wav"));
  CHECK(s[2].kind == RS_AUDIO_FAKE_SILENCE);
  // what isn't understood is silence, and keeps its place
  CHECK(rs_audio_fake_parse("tone:abc,tone:200,tone:40:0,tone:40:x,tone:,,tone:28", s, 8) == 7);
  for (int i = 0; i < 6; i++) CHECK(s[i].kind == RS_AUDIO_FAKE_SILENCE);
  CHECK(s[6].kind == RS_AUDIO_FAKE_TONE && s[6].midi == 28);
  // at most max
  CHECK(rs_audio_fake_parse("silence,silence,silence,silence,silence,silence,silence,silence,silence,tone:40", s, 8) ==
        8);
  // calibrate, with its note or E2
  CHECK(rs_audio_fake_parse("calibrate,CALIBRATE:28,calibrate:x,calibrate:", s, 8) == 4);
  CHECK(s[0].kind == RS_AUDIO_FAKE_CALIBRATE && s[0].midi == 40);
  CHECK(s[1].kind == RS_AUDIO_FAKE_CALIBRATE && s[1].midi == 28);
  CHECK(s[2].kind == RS_AUDIO_FAKE_SILENCE && s[3].kind == RS_AUDIO_FAKE_SILENCE);
  char d[256];
  rs_audio_fake_describe(&s[0], d, sizeof d);
  CHECK(!strcmp(d, "calibrate:40 (12 s of plucks, 15 s of silence)"));
  rs_audio_fake_parse("tone:35,tone:40.5:3,silence", s, 8);
  rs_audio_fake_describe(&s[0], d, sizeof d);
  CHECK(!strcmp(d, "tone:35 (B1, 61.7 Hz, every 2 s)"));
  rs_audio_fake_describe(&s[1], d, sizeof d);
  CHECK(strstr(d, "tone:40.5 (F2 -50 cents, 84.8 Hz, every 3 s)"));
  rs_audio_fake_describe(&s[2], d, sizeof d);
  CHECK(!strcmp(d, "silence"));
  // live, with the capture's channel or its first
  CHECK(rs_audio_fake_parse("live,LIVE:2,live:8,live:0,live:9,live:1.5,live:", s, 8) == 7);
  CHECK(s[0].kind == RS_AUDIO_FAKE_LIVE && s[0].channel == 0);
  CHECK(s[1].kind == RS_AUDIO_FAKE_LIVE && s[1].channel == 1);
  CHECK(s[2].kind == RS_AUDIO_FAKE_LIVE && s[2].channel == 7);
  for (int i = 3; i < 7; i++) CHECK(s[i].kind == RS_AUDIO_FAKE_SILENCE);
  rs_audio_fake_describe(&s[1], d, sizeof d);
  CHECK(!strcmp(d, "live:2 (the capture's channel 2)"));
  printf("parse: ok\n");
}

// ------------------------------------------------------------------------------------------------
// The tone
// ------------------------------------------------------------------------------------------------
// The size of the sound's component at f over [from, from + n).
static double level_at(const float *s, uint32_t from, uint32_t n, double f, double rate) {
  double re = 0, im = 0;
  for (uint32_t i = 0; i < n; i++) {
    re += s[from + i] * cos(2 * M_PI * f * i / rate);
    im += s[from + i] * sin(2 * M_PI * f * i / rate);
  }
  return sqrt(re * re + im * im) / n;
}

// The cents from f of the strongest component within 30 cents of it.
static int strongest_cents(const float *s, uint32_t from, uint32_t n, double f, double rate) {
  int best = -99;
  double top = -1;
  for (int c = -30; c <= 30; c++) {
    double v = level_at(s, from, n, f * pow(2.0, c / 1200.0), rate);
    if (v > top) top = v, best = c;
  }
  return best;
}

static double rms(const float *s, uint32_t from, uint32_t n) {
  double a = 0;
  for (uint32_t i = 0; i < n; i++) a += (double)s[from + i] * s[from + i];
  return sqrt(a / n);
}

static void test_tone(void) {
  static const float notes[] = {23, 35, 40, 40.5f, 69, 88};
  for (int r = 0; r < 2; r++) {
    double rate = r ? 48000 : 44100;
    for (size_t k = 0; k < sizeof notes / sizeof *notes; k++) {
      rs_audio_fake_loop l;
      CHECK(rs_audio_fake_tone(notes[k], 2, rate, &l));
      CHECK(l.n == (uint32_t)(2 * rate));
      float peak = 0;
      for (uint32_t i = 0; i < l.n; i++) peak = fmaxf(peak, fabsf(l.s[i]));
      CHECK(NEAR(peak, RS_AUDIO_FAKE_PEAK, 1e-4));
      // no click where it starts again
      CHECK(l.s[0] == 0 && fabsf(l.s[l.n - 1]) < 1e-3f);
      // the note, in tune: the strongest component near it is at it, within a cent
      double f = 440.0 * pow(2.0, (notes[k] - 69) / 12.0);
      uint32_t from = (uint32_t)(0.01 * rate), n = (uint32_t)(0.5 * rate);
      int cents = strongest_cents(l.s, from, n, f, rate);
      CHECK(cents >= -1 && cents <= 1);
      // above a semitone off either way
      double at = level_at(l.s, from, n, f, rate);
      CHECK(at > 5 * level_at(l.s, from, n, f * pow(2.0, 1 / 12.0), rate));
      CHECK(at > 5 * level_at(l.s, from, n, f / pow(2.0, 1 / 12.0), rate));
      // it decays, and is still heard at the end
      double first = rms(l.s, from, (uint32_t)(0.2 * rate)), last = rms(l.s, l.n - (uint32_t)(0.3 * rate), (uint32_t)(0.2 * rate));
      CHECK(first > 2 * last && last > 0.01);
      rs_audio_fake_loop_free(&l);
      CHECK(!l.s && !l.n);
    }
  }
  rs_audio_fake_loop l;
  CHECK(rs_audio_fake_tone(35, 0.5f, 48000, &l) && l.n == 24000);
  rs_audio_fake_loop_free(&l);
  // calibrate: loud plucks of the note, then silence
  for (int r = 0; r < 2; r++) {
    double rate = r ? 48000 : 44100;
    uint32_t play = (uint32_t)(RS_AUDIO_FAKE_CALIBRATE_PLAY * rate), quiet = (uint32_t)(RS_AUDIO_FAKE_CALIBRATE_QUIET * rate);
    CHECK(rs_audio_fake_calibrate(40, rate, &l) && l.n == play + quiet);
    float peak = 0, after = 0;
    for (uint32_t i = 0; i < play; i++) peak = fmaxf(peak, fabsf(l.s[i]));
    for (uint32_t i = play; i < l.n; i++) after = fmaxf(after, fabsf(l.s[i]));
    CHECK(NEAR(peak, RS_AUDIO_FAKE_CALIBRATE_PEAK, 1e-3) && after == 0);
    for (uint32_t k = 0; k < play; k += (uint32_t)(0.5 * rate)) CHECK(rms(l.s, k, (uint32_t)(0.05 * rate)) > 0.1);
    CHECK(strongest_cents(l.s, (uint32_t)(0.01 * rate), (uint32_t)(0.45 * rate), 82.4069, rate) == 0);
    rs_audio_fake_loop_free(&l);
  }
  CHECK(!rs_audio_fake_calibrate(127, 48000, &l) && !l.s);
  CHECK(!rs_audio_fake_tone(127, 2, 48000, &l) && !l.s);  // above the harmonics' limit
  CHECK(!rs_audio_fake_tone(-1, 2, 48000, &l));
  CHECK(!rs_audio_fake_tone(40, 0.01f, 48000, &l));
  CHECK(!rs_audio_fake_tone(40, 61, 48000, &l));
  printf("tone: ok\n");
}

// ------------------------------------------------------------------------------------------------
// WAV files
// ------------------------------------------------------------------------------------------------
static size_t put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); return 2; }
static size_t put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); return 4; }

typedef struct {
  uint16_t tag, ch, bits;
  uint32_t rate, frames;
  int extensible, junk, streamed;  // a WAVE_FORMAT_EXTENSIBLE header, an odd chunk before it, a data size of ~0
} wav_spec;

// A WAV file in buf; sample(i, c) gives each sample. Returns its size.
static size_t make_wav(uint8_t *buf, const wav_spec *w, float (*sample)(uint32_t, uint16_t)) {
  uint8_t *p = buf;
  uint16_t align = (uint16_t)(w->ch * w->bits / 8);
  memcpy(p, "RIFF", 4), p += 8;
  memcpy(p, "WAVE", 4), p += 4;
  if (w->junk) {
    memcpy(p, "LIST", 4), p += 4;
    p += put32(p, 3);
    memcpy(p, "abc\0", 4), p += 4;  // three bytes and the pad
  }
  memcpy(p, "fmt ", 4), p += 4;
  p += put32(p, w->extensible ? 40 : 16);
  p += put16(p, w->extensible ? 0xfffe : w->tag);
  p += put16(p, w->ch);
  p += put32(p, w->rate);
  p += put32(p, w->rate * align);
  p += put16(p, align);
  p += put16(p, w->bits);
  if (w->extensible) {
    p += put16(p, 22);
    p += put16(p, w->bits);
    p += put32(p, w->ch == 1 ? 4 : 3);
    p += put16(p, w->tag);
    static const uint8_t tail[14] = {0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};
    memcpy(p, tail, 14), p += 14;
  }
  memcpy(p, "data", 4), p += 4;
  p += put32(p, w->streamed ? 0xffffffffu : w->frames * align);
  for (uint32_t i = 0; i < w->frames; i++)
    for (uint16_t c = 0; c < w->ch; c++) {
      float v = sample(i, c);
      if (w->tag == 3) memcpy(p, &v, 4), p += 4;
      else if (w->bits == 16) p += put16(p, (uint16_t)(int16_t)lrintf(v * 32767));
      else if (w->bits == 24) {
        int32_t q = (int32_t)lrintf(v * 8388607);
        p[0] = (uint8_t)q, p[1] = (uint8_t)(q >> 8), p[2] = (uint8_t)(q >> 16), p += 3;
      } else *p++ = (uint8_t)(lrintf(v * 127) + 128);
    }
  put32(buf + 4, (uint32_t)(p - buf - 8));
  return (size_t)(p - buf);
}

static float sine441(uint32_t i, uint16_t c) { (void)c; return 0.5f * (float)sin(2 * M_PI * 441 * i / 44100.0); }
static float left_right(uint32_t i, uint16_t c) { (void)i; return c ? 0.2f : 0.4f; }
static float quarter(uint32_t i, uint16_t c) { (void)i; (void)c; return 0.25f; }

static uint8_t g_wav[1 << 20];

static void wav_fails(const wav_spec *w, const char *why) {
  rs_audio_fake_loop l;
  char err[128] = "";
  size_t n = make_wav(g_wav, w, quarter);
  CHECK(!rs_audio_fake_wav(g_wav, n, 48000, &l, err, sizeof err) && !l.s);
  if (!strstr(err, why)) fprintf(stderr, "wanted \"%s\", got \"%s\"\n", why, err);
  CHECK(strstr(err, why));
}

static void test_wav(const char *dir) {
  rs_audio_fake_loop l;
  char err[128];
  // 16-bit mono at 44.1 kHz: as it is at 44.1, interpolated at 48
  wav_spec w = {1, 1, 16, 44100, 22050, 0, 0, 0};
  size_t n = make_wav(g_wav, &w, sine441);
  CHECK(rs_audio_fake_wav(g_wav, n, 44100, &l, err, sizeof err) && l.n == 22050);
  for (uint32_t i = 0; i < l.n; i++) CHECK(NEAR(l.s[i], sine441(i, 0), 1e-4));
  rs_audio_fake_loop_free(&l);
  CHECK(rs_audio_fake_wav(g_wav, n, 48000, &l, err, sizeof err) && l.n == 24000);
  CHECK(strongest_cents(l.s, 0, 24000, 441, 48000) == 0);
  CHECK(NEAR(level_at(l.s, 0, 24000, 441, 48000), 0.25, 0.01));
  rs_audio_fake_loop_free(&l);
  // stereo float, mixed to one channel; an odd chunk before the format, and a data size never filled in
  w = (wav_spec){3, 2, 32, 48000, 4800, 0, 1, 1};
  n = make_wav(g_wav, &w, left_right);
  CHECK(rs_audio_fake_wav(g_wav, n, 48000, &l, err, sizeof err) && l.n == 4800);
  for (uint32_t i = 0; i < l.n; i++) CHECK(NEAR(l.s[i], 0.3, 1e-6));
  rs_audio_fake_loop_free(&l);
  // 24-bit, and WAVE_FORMAT_EXTENSIBLE
  w = (wav_spec){1, 1, 24, 48000, 480, 1, 0, 0};
  n = make_wav(g_wav, &w, quarter);
  CHECK(rs_audio_fake_wav(g_wav, n, 44100, &l, err, sizeof err) && l.n == 441);
  for (uint32_t i = 0; i < l.n; i++) CHECK(NEAR(l.s[i], 0.25, 1e-5));
  rs_audio_fake_loop_free(&l);
  w = (wav_spec){3, 2, 32, 44100, 441, 1, 0, 0};
  n = make_wav(g_wav, &w, quarter);
  CHECK(rs_audio_fake_wav(g_wav, n, 44100, &l, err, sizeof err) && l.n == 441 && l.s[100] == 0.25f);
  rs_audio_fake_loop_free(&l);
  // what it doesn't take
  CHECK(!rs_audio_fake_wav("RIFX....WAVE", 12, 48000, &l, err, sizeof err) && strstr(err, "not a WAV file"));
  wav_fails(&(wav_spec){1, 1, 16, 22050, 100, 0, 0, 0}, "not at 44.1 or 48 kHz");
  wav_fails(&(wav_spec){1, 1, 8, 48000, 100, 0, 0, 0}, "not 16-bit, 24-bit or 32-bit float");
  wav_fails(&(wav_spec){3, 1, 16, 48000, 100, 0, 0, 0}, "not 16-bit, 24-bit or 32-bit float");
  wav_fails(&(wav_spec){1, 3, 16, 48000, 100, 0, 0, 0}, "not mono or stereo");
  wav_fails(&(wav_spec){1, 1, 16, 48000, 0, 0, 0, 0}, "no samples");
  n = make_wav(g_wav, &(wav_spec){1, 1, 16, 48000, 100, 0, 0, 0}, quarter);
  CHECK(!rs_audio_fake_wav(g_wav, 36, 48000, &l, err, sizeof err) && strstr(err, "no data chunk"));
  // from a file
  char path[1024];
  snprintf(path, sizeof path, "%s/rs_audio_fake_test.wav", dir);
  FILE *f = fopen(path, "wb");
  CHECK(f && fwrite(g_wav, 1, n, f) == n && !fclose(f));
  CHECK(rs_audio_fake_wav_file(path, 48000, &l, err, sizeof err) && l.n == 100 && NEAR(l.s[0], 0.25, 1e-4));
  rs_audio_fake_loop_free(&l);
  snprintf(path, sizeof path, "%s/not-there.wav", dir);
  CHECK(!rs_audio_fake_wav_file(path, 48000, &l, err, sizeof err) && strstr(err, "can't be opened"));
  printf("wav: ok\n");
}

// ------------------------------------------------------------------------------------------------
// The device
// ------------------------------------------------------------------------------------------------
static int system_devices(AudioObjectID *devs, int max) {
  AudioObjectPropertyAddress a = {kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                  kAudioObjectPropertyElementMain};
  UInt32 sz = (UInt32)(max * sizeof *devs);
  CHECK(rs_audio_hal_get(kAudioObjectSystemObject, &a, 0, NULL, &sz, devs) == noErr);
  UInt32 want = 0;
  CHECK(rs_audio_hal_get_size(kAudioObjectSystemObject, &a, 0, NULL, &want) == noErr);
  CHECK(want == sz || (sz == max * sizeof *devs && want > sz));
  return (int)(sz / sizeof *devs);
}

static void test_off(void) {
  CHECK(rs_audio_fake_channels() == 0);
  AudioObjectID devs[128];
  int n = system_devices(devs, 128);
  for (int i = 0; i < n; i++) CHECK(devs[i] != RS_AUDIO_FAKE_DEV);
  AudioObjectPropertyAddress a = {kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal,
                                  kAudioObjectPropertyElementMain};
  CFStringRef s = NULL;
  UInt32 sz = sizeof s;
  CHECK(rs_audio_hal_get(RS_AUDIO_FAKE_DEV, &a, 0, NULL, &sz, &s) != noErr);
  CHECK(!rs_audio_has_input(RS_AUDIO_FAKE_DEV) && !rs_audio_hal_has(RS_AUDIO_FAKE_DEV, &a));
  CHECK(rs_audio_fake_cables() == 0);
  for (int i = 0; i < n; i++) CHECK(devs[i] != RS_AUDIO_FAKE_CABLE_DEV(0));
  CHECK(!rs_audio_has_input(RS_AUDIO_FAKE_CABLE_DEV(0)));
  printf("off: %d devices, none the test input or a cable: ok\n", n);
}

static _Atomic uint32_t g_calls, g_frames, g_bad;
static _Atomic uint32_t g_peak[3];  // float bits
static _Atomic uint64_t g_last_host;

static void note_peak(int c, float v) {
  uint32_t bits, was;
  memcpy(&bits, &v, sizeof bits);
  was = atomic_load(&g_peak[c]);
  while (bits > was && !atomic_compare_exchange_weak(&g_peak[c], &was, bits)) {
  }
}

static OSStatus io_proc(AudioObjectID dev, const AudioTimeStamp *now, const AudioBufferList *in,
                        const AudioTimeStamp *in_time, AudioBufferList *out, const AudioTimeStamp *out_time,
                        void *client) {
  (void)in_time;
  (void)out_time;
  if (dev != RS_AUDIO_FAKE_DEV || client != &g_calls || !in || in->mNumberBuffers != 1 ||
      in->mBuffers[0].mNumberChannels != 3 || !out || out->mNumberBuffers != 0 ||
      !(now->mFlags & kAudioTimeStampHostTimeValid) || now->mHostTime < atomic_load(&g_last_host))
    atomic_fetch_add(&g_bad, 1);
  atomic_store(&g_last_host, now->mHostTime);
  const float *x = in->mBuffers[0].mData;
  uint32_t n = in->mBuffers[0].mDataByteSize / (3 * sizeof(float));
  for (uint32_t i = 0; i < n; i++)
    for (int c = 0; c < 3; c++) note_peak(c, fabsf(x[i * 3 + c]));
  atomic_fetch_add(&g_frames, n);
  atomic_fetch_add(&g_calls, 1);
  return noErr;
}

static float peak_of(int c) {
  uint32_t bits = atomic_load(&g_peak[c]);
  float v;
  memcpy(&v, &bits, sizeof v);
  return v;
}

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void test_device(void) {
  CHECK(rs_audio_fake_channels() == 3);
  // first in the system's list, an input of 3 channels and no outputs
  AudioObjectID devs[128];
  int n = system_devices(devs, 128);
  CHECK(n >= 1 && devs[0] == RS_AUDIO_FAKE_DEV);
  AudioObjectID two[2];
  CHECK(system_devices(two, 2) == (n < 2 ? n : 2) && two[0] == RS_AUDIO_FAKE_DEV);
  char name[128];
  rs_audio_dev_name(RS_AUDIO_FAKE_DEV, name, sizeof name);
  CHECK(!strcmp(name, RS_AUDIO_FAKE_NAME));
  CHECK(rs_audio_dev_number(RS_AUDIO_FAKE_DEV) == 0);  // of its own name: as it is
  CHECK(rs_audio_has_input(RS_AUDIO_FAKE_DEV) && !rs_audio_has_output(RS_AUDIO_FAKE_DEV));
  CHECK(rs_audio_channels(RS_AUDIO_FAKE_DEV, kAudioObjectPropertyScopeInput) == 3);
  CHECK(rs_audio_channels(RS_AUDIO_FAKE_DEV, kAudioObjectPropertyScopeOutput) == 0);
  CHECK(!rs_audio_is_cable(RS_AUDIO_FAKE_DEV));
  AudioObjectPropertyAddress a = {kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal,
                                  kAudioObjectPropertyElementMain};
  CFStringRef uid = NULL;
  UInt32 sz = sizeof uid;
  CHECK(rs_audio_hal_get(RS_AUDIO_FAKE_DEV, &a, 0, NULL, &sz, &uid) == noErr && uid);
  a.mSelector = kAudioHardwarePropertyTranslateUIDToDevice;
  AudioObjectID found = 0;
  sz = sizeof found;
  CHECK(rs_audio_hal_get(kAudioObjectSystemObject, &a, sizeof uid, &uid, &sz, &found) == noErr &&
        found == RS_AUDIO_FAKE_DEV);
  CFRelease(uid);
  // an entry per channel in the list of inputs, as an interface, before the built-in ones
  rs_audio_entry es[128];
  int m = rs_audio_input_entries(devs, n, 64, es, 128), first = -1, mine = 0;
  for (int i = 0; i < m; i++)
    if (es[i].dev == RS_AUDIO_FAKE_DEV) {
      if (first < 0) first = i;
      CHECK(es[i].channel == mine);
      mine++;
    }
  CHECK(mine == 3 && first >= 0);
  for (int i = 0; i < first; i++) CHECK(rs_audio_is_cable(es[i].dev) || rs_audio_has_output(es[i].dev));
  // rates and the I/O buffer as the game sets them
  a.mSelector = kAudioDevicePropertyNominalSampleRate;
  Float64 rate = 44100;
  CHECK(rs_audio_hal_set(RS_AUDIO_FAKE_DEV, &a, 0, NULL, sizeof rate, &rate) == noErr);
  rate = 0;
  CHECK(rs_audio_dev_get(RS_AUDIO_FAKE_DEV, kAudioDevicePropertyNominalSampleRate, &rate, sizeof rate) && rate == 44100);
  rate = 22050;
  CHECK(rs_audio_hal_set(RS_AUDIO_FAKE_DEV, &a, 0, NULL, sizeof rate, &rate) != noErr);
  rate = 48000;
  CHECK(rs_audio_hal_set(RS_AUDIO_FAKE_DEV, &a, 0, NULL, sizeof rate, &rate) == noErr);
  AudioValueRange range;
  CHECK(rs_audio_dev_get(RS_AUDIO_FAKE_DEV, kAudioDevicePropertyBufferFrameSizeRange, &range, sizeof range) &&
        range.mMinimum == 32 && range.mMaximum == 4096);
  CHECK(rs_audio_set_device_buffer(RS_AUDIO_FAKE_DEV, 128, "test") == 128);
  // its stream: float, its channels, the rate set
  a = (AudioObjectPropertyAddress){kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput,
                                   kAudioObjectPropertyElementMain};
  AudioStreamID st[4];
  sz = sizeof st;
  CHECK(rs_audio_hal_get(RS_AUDIO_FAKE_DEV, &a, 0, NULL, &sz, st) == noErr && sz == 4 && st[0] == RS_AUDIO_FAKE_STREAM);
  a.mScope = kAudioObjectPropertyScopeOutput;
  sz = sizeof st;
  CHECK(rs_audio_hal_get(RS_AUDIO_FAKE_DEV, &a, 0, NULL, &sz, st) == noErr && sz == 0);
  a = (AudioObjectPropertyAddress){kAudioStreamPropertyPhysicalFormat, kAudioObjectPropertyScopeGlobal,
                                   kAudioObjectPropertyElementMain};
  AudioStreamBasicDescription f;
  sz = sizeof f;
  CHECK(rs_audio_hal_get(RS_AUDIO_FAKE_STREAM, &a, 0, NULL, &sz, &f) == noErr && f.mFormatID == kAudioFormatLinearPCM &&
        f.mChannelsPerFrame == 3 && f.mSampleRate == 48000 && f.mBitsPerChannel == 32);
  a.mScope = kAudioObjectPropertyScopeInput;
  sz = sizeof f;
  CHECK(rs_audio_hal_get(RS_AUDIO_FAKE_DEV, &a, 0, NULL, &sz, &f) == noErr && f.mChannelsPerFrame == 3);
  a.mSelector = kAudioDevicePropertyVolumeScalar;
  CHECK(!rs_audio_hal_has(RS_AUDIO_FAKE_DEV, &a));
  CHECK(rs_audio_hal_listen(RS_AUDIO_FAKE_DEV, &a, NULL, NULL, 1) == noErr);

  // I/O: the function's address is its id the first time; another registration has one of its own
  AudioDeviceIOProcID id = NULL, other = NULL;
  CHECK(rs_audio_hal_io_create(RS_AUDIO_FAKE_DEV, io_proc, &g_calls, &id) == noErr && id == io_proc);
  CHECK(rs_audio_hal_io_create(RS_AUDIO_FAKE_DEV, io_proc, &g_calls, &other) == noErr && other && other != id);
  CHECK(rs_audio_hal_io_destroy(RS_AUDIO_FAKE_DEV, other) == noErr);
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, (AudioDeviceIOProcID)(void *)&g_bad) != noErr);
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, NULL) == noErr);
  UInt32 running = 9;
  CHECK(rs_audio_dev_get(RS_AUDIO_FAKE_DEV, kAudioDevicePropertyDeviceIsRunning, &running, sizeof running) && !running);
  double t0 = now_s();
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) == noErr);
  CHECK(rs_audio_dev_get(RS_AUDIO_FAKE_DEV, kAudioDevicePropertyDeviceIsRunning, &running, sizeof running) && running);
  usleep(600000);
  CHECK(rs_audio_hal_stop(RS_AUDIO_FAKE_DEV, id) == noErr);
  double secs = now_s() - t0;
  uint32_t calls = atomic_load(&g_calls), frames = atomic_load(&g_frames);
  printf("device: %u calls, %u frames in %.3f s (%.0f frames/s); peaks %.3f %.3f %.3f\n", calls, frames, secs,
         frames / secs, peak_of(0), peak_of(1), peak_of(2));
  // in real time at 48 kHz, 128 frames a call
  CHECK(frames == calls * 128);
  CHECK(frames > 0.85 * 48000 * secs && frames < 1.05 * 48000 * secs);
  CHECK(!atomic_load(&g_bad));
  // the tone at -6 dB, silence, and the file's 0.25 at -6 dB
  CHECK(NEAR(peak_of(0), RS_AUDIO_FAKE_PEAK * 0.501, 0.01));
  CHECK(peak_of(1) == 0);
  CHECK(NEAR(peak_of(2), 0.25 * 0.501, 0.002));
  // stopped is stopped
  usleep(50000);
  CHECK(atomic_load(&g_calls) == calls);
  // again, at 44.1 kHz and another buffer
  rate = 44100;
  a = (AudioObjectPropertyAddress){kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal,
                                   kAudioObjectPropertyElementMain};
  CHECK(rs_audio_hal_set(RS_AUDIO_FAKE_DEV, &a, 0, NULL, sizeof rate, &rate) == noErr);
  CHECK(rs_audio_set_device_buffer(RS_AUDIO_FAKE_DEV, 64, "test") == 64);
  atomic_store(&g_frames, 0);
  atomic_store(&g_calls, 0);
  t0 = now_s();
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) == noErr);
  usleep(300000);
  CHECK(rs_audio_hal_io_destroy(RS_AUDIO_FAKE_DEV, id) == noErr);  // stops it too
  secs = now_s() - t0;
  frames = atomic_load(&g_frames);
  printf("device: at 44.1 kHz, %u frames in %.3f s (%.0f frames/s)\n", frames, secs, frames / secs);
  CHECK(frames == atomic_load(&g_calls) * 64);
  CHECK(frames > 0.85 * 44100 * secs && frames < 1.05 * 44100 * secs);
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) != noErr);
  CHECK(!atomic_load(&g_bad));
  printf("device: ok\n");
}

// ------------------------------------------------------------------------------------------------
// live: a made-up capture of two channels (0.25 and -0.5), 256 frames a time and 0.1% fast, on a real-time thread
// ------------------------------------------------------------------------------------------------
#define CAP_FRAMES 256
static _Atomic int g_run_on = -1, g_cap_stop;
static _Atomic uint32_t g_run_rate, g_live_bad, g_live_calls, g_primed_at, g_live_dry;
static pthread_t g_cap;
static int g_cap_made;

// What runs the ring dry without its being at fault: the capture's frames or the device's clock held up, a write or
// a call more than HELD_NS past its time (with this test's threads on Linux under load, hold-ups of 3-4 ms, the two
// threads' together, have run it dry: less than the 4.8 ms a simulation of the ring puts for one late write alone). A
// Mac that keeps time holds neither up so long, and there the ring must never run dry once primed. A virtual one, as
// GitHub's are (RS_VIRTUAL_MAC, docs/mac/TESTING.md), holds both up under load, and the ring's own answer to a
// hold-up, its pace set from the hold-up's fills, lasts a pace window or two (0.5 s each): there each time it ran dry
// has to fall within HELD_AFTER_NS of a hold-up that began before it (up to 0.5 s after one, measured with the whole
// process stopped for 5-300 ms on Linux).
#define HELD_NS 2e6
#define HELD_AFTER_NS 1e9
enum { HELD_MAX = 2048, DRY_MAX = 1024 };  // more than 3 s can have: a write every 5.3 ms, a call every 2.7 ms
static _Atomic uint64_t g_held_from[HELD_MAX], g_held_to[HELD_MAX], g_dry_at[DRY_MAX];  // mach time
static _Atomic uint32_t g_held, g_cap_late, g_clock_late, g_dry_runs;
static _Atomic uint64_t g_cap_late_most, g_last_call;  // ns; the clock's last call (mach time), 0 from a start
static _Atomic int g_was_dry;
static mach_timebase_info_data_t g_tb;

static double mach_ns(uint64_t t) { return (double)t * g_tb.numer / g_tb.denom; }

static void note_held(uint64_t from, uint64_t to) {
  uint32_t i = atomic_fetch_add(&g_held, 1);
  if (i < HELD_MAX) atomic_store(&g_held_from[i], from), atomic_store(&g_held_to[i], to);
}

static void *capture_main(void *arg) {
  (void)arg;
  rs_audio_make_realtime(CAP_FRAMES, 48000, "made-up capture");
  static float buf[CAP_FRAMES * 2];
  for (int i = 0; i < CAP_FRAMES; i++) buf[2 * i] = 0.25f, buf[2 * i + 1] = -0.5f;
  uint64_t start = mach_absolute_time();
  for (uint64_t k = 1; !atomic_load(&g_cap_stop); k++) {
    uint64_t due = start + (uint64_t)(k * CAP_FRAMES / 48000.0 / 1.001 * 1e9 * g_tb.denom / g_tb.numer);
    mach_wait_until(due);
    rs_audio_fake_live_write(buf, CAP_FRAMES, 2);
    uint64_t t = mach_absolute_time(), late = t > due ? (uint64_t)mach_ns(t - due) : 0;  // its frames in the ring
    if (late > atomic_load(&g_cap_late_most)) atomic_store(&g_cap_late_most, late);
    if (late > HELD_NS) atomic_fetch_add(&g_cap_late, 1), note_held(due, t);
  }
  return NULL;
}

static void cap_join(void) {
  if (!g_cap_made) return;
  atomic_store(&g_cap_stop, 1);
  pthread_join(g_cap, NULL);
  g_cap_made = 0;
}

// as the iOS capture does: a stop never waits (it may be called from the device's own thread); a start waits for the
// capture before it, if there was one, so that the ring has one writer
static void run(int on, uint32_t rate) {
  atomic_store(&g_run_rate, rate);
  atomic_store(&g_run_on, on);
  if (on) {
    atomic_store(&g_last_call, 0);
    cap_join();
    atomic_store(&g_cap_stop, 0);
    CHECK(!pthread_create(&g_cap, NULL, capture_main, NULL));
    g_cap_made = 1;
  } else {
    atomic_store(&g_cap_stop, 1);
  }
}

// channels live:2, tone:57, live:1: -0.5, the tone, 0.25 once the ring has filled, and silence before; never silence
// again after (the ring running dry), unless the capture or the clock was held up (above)
static OSStatus io_live(AudioObjectID dev, const AudioTimeStamp *now, const AudioBufferList *in,
                        const AudioTimeStamp *in_time, AudioBufferList *out, const AudioTimeStamp *out_time,
                        void *client) {
  (void)dev, (void)now, (void)in_time, (void)out, (void)out_time, (void)client;
  const float *x = in->mBuffers[0].mData;
  uint32_t n = in->mBuffers[0].mDataByteSize / (3 * sizeof(float)), call = atomic_fetch_add(&g_live_calls, 1) + 1;
  uint64_t t = mach_absolute_time(), last = atomic_exchange(&g_last_call, t);
  if (last && mach_ns(t - last) > n / 48000.0 * 1e9 + HELD_NS) atomic_fetch_add(&g_clock_late, 1), note_held(last, t);
  int dry = 0;
  for (uint32_t i = 0; i < n; i++) {
    note_peak(1, fabsf(x[i * 3 + 1]));
    int fed = x[i * 3] == -0.5f && x[i * 3 + 2] == 0.25f, quiet = x[i * 3] == 0 && x[i * 3 + 2] == 0;
    if (!fed && !quiet) atomic_fetch_add(&g_live_bad, 1);
    if (fed && !atomic_load(&g_primed_at)) atomic_store(&g_primed_at, call);
    if (quiet && atomic_load(&g_primed_at)) {
      atomic_fetch_add(&g_live_dry, 1);
      dry = 1;
    }
  }
  if (dry && !atomic_exchange(&g_was_dry, 1)) {
    uint32_t i = atomic_fetch_add(&g_dry_runs, 1);
    if (i < DRY_MAX) atomic_store(&g_dry_at[i], t);
  }
  if (!dry) atomic_store(&g_was_dry, 0);
  return noErr;
}

static void test_live(void) {
  mach_timebase_info(&g_tb);
  rs_audio_fake_live_source("Made-up Interface", "made-up", run);
  CHECK(rs_audio_fake_channels() == 3);
  char name[128];
  rs_audio_dev_name(RS_AUDIO_FAKE_DEV, name, sizeof name);
  CHECK(!strcmp(name, "Made-up Interface"));
  CHECK(rs_audio_set_device_buffer(RS_AUDIO_FAKE_DEV, 128, "test") == 128);
  AudioDeviceIOProcID id = NULL;
  CHECK(rs_audio_hal_io_create(RS_AUDIO_FAKE_DEV, io_live, NULL, &id) == noErr);
  CHECK(atomic_load(&g_run_on) == -1);
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) == noErr);
  CHECK(atomic_load(&g_run_on) == 1 && atomic_load(&g_run_rate) == 48000);
  sleep(3);
  CHECK(rs_audio_hal_stop(RS_AUDIO_FAKE_DEV, id) == noErr);
  CHECK(atomic_load(&g_run_on) == 0);
  cap_join();
  uint32_t calls = atomic_load(&g_live_calls), primed = atomic_load(&g_primed_at);
  uint32_t runs = atomic_load(&g_dry_runs), held = atomic_load(&g_held), unexplained = 0;
  held = held < HELD_MAX ? held : HELD_MAX;
  printf("live: %u calls, the ring filled at call %u; %u frames dry, %u wrong; tone peak %.3f\n", calls, primed,
         atomic_load(&g_live_dry), atomic_load(&g_live_bad), peak_of(1));
  printf("live: ran dry %u times; held up: the capture %u times (at most %.2f ms late), the clock %u times\n", runs,
         atomic_load(&g_cap_late), atomic_load(&g_cap_late_most) / 1e6, atomic_load(&g_clock_late));
  // each time it ran dry, the last hold-up that began before it: how long before it that one ended
  for (uint32_t i = 0; i < runs; i++) {
    uint64_t at = i < DRY_MAX ? atomic_load(&g_dry_at[i]) : 0;
    double since = -1;
    for (uint32_t j = 0; j < held && at; j++) {
      uint64_t from = atomic_load(&g_held_from[j]), to = atomic_load(&g_held_to[j]);
      double d = to < at ? mach_ns(at - to) : 0;
      if (from <= at && (since < 0 || d < since)) since = d;
    }
    int excused = since >= 0 && since <= HELD_AFTER_NS;
    unexplained += !excused;
    if (i < 16) {
      if (since < 0) printf("live: ran dry with no hold-up before it\n");
      else printf("live: ran dry %.1f ms after a hold-up%s\n", since / 1e6, excused ? "" : ", too long after");
    }
  }
  CHECK(calls > 900 && primed && primed < 10);  // 375 a second; filled within a few buffers
  CHECK(!atomic_load(&g_live_bad));
  const char *virt = getenv("RS_VIRTUAL_MAC");
  if (virt && !strcmp(virt, "1")) {
    printf("live: RS_VIRTUAL_MAC, a virtual Mac: each time the ring ran dry has to follow a hold-up (%u did not)\n",
           unexplained);
    CHECK(!unexplained);
  } else {
    CHECK(!atomic_load(&g_live_dry));  // a Mac that keeps time: never, held up or not
  }
  CHECK(NEAR(peak_of(1), RS_AUDIO_FAKE_PEAK, 0.01));
  // stopped and started again at once, within one of the clock's periods: the ring starts afresh (silence while it
  // fills again), not with what the capture held from before
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) == noErr);
  sleep(1);
  atomic_store(&g_live_dry, 0);
  CHECK(rs_audio_hal_stop(RS_AUDIO_FAKE_DEV, id) == noErr && rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) == noErr);
  sleep(1);
  CHECK(rs_audio_hal_stop(RS_AUDIO_FAKE_DEV, id) == noErr);
  cap_join();
  printf("live: stopped and started at once, %u frames of silence while the ring filled again, %u wrong\n",
         atomic_load(&g_live_dry), atomic_load(&g_live_bad));
  CHECK(atomic_load(&g_live_dry) > 0 && !atomic_load(&g_live_bad));
  CHECK(rs_audio_hal_io_destroy(RS_AUDIO_FAKE_DEV, id) == noErr);
  printf("live: ok\n");
}

// Another input plugged in while the game has the device open: out of the list, still running until it is closed, then
// listed as the new one.
static void uid_of(char *buf, size_t n) {
  CFStringRef s = NULL;
  CHECK(rs_audio_dev_get(RS_AUDIO_FAKE_DEV, kAudioDevicePropertyDeviceUID, &s, sizeof s) && s);
  CFStringGetCString(s, buf, (CFIndex)n, kCFStringEncodingUTF8);
  CFRelease(s);
}

static OSStatus io_mono(AudioObjectID dev, const AudioTimeStamp *now, const AudioBufferList *in,
                        const AudioTimeStamp *in_time, AudioBufferList *out, const AudioTimeStamp *out_time,
                        void *client) {
  (void)dev, (void)now, (void)in_time, (void)out, (void)out_time, (void)client;
  if (in->mBuffers[0].mNumberChannels != 1) atomic_fetch_add(&g_live_bad, 1);
  else if (*(const float *)in->mBuffers[0].mData == 0.25f) atomic_store(&g_primed_at, 1);
  atomic_fetch_add(&g_live_calls, 1);
  return noErr;
}

static int listed(void) {
  AudioObjectID devs[128];
  int n = system_devices(devs, 128);
  for (int i = 0; i < n; i++)
    if (devs[i] == RS_AUDIO_FAKE_DEV) return 1;
  return 0;
}

static void test_another(void) {
  char uid[256], name[128];
  AudioDeviceIOProcID id = NULL;
  CHECK(!rs_audio_fake_in_use() && listed());
  CHECK(rs_audio_hal_io_create(RS_AUDIO_FAKE_DEV, io_live, NULL, &id) == noErr && rs_audio_fake_in_use());
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) == noErr);
  rs_audio_fake_live_away();
  CHECK(!listed());
  uid_of(uid, sizeof uid);
  CHECK(!strcmp(uid, "made-up"));
  atomic_store(&g_live_calls, 0);
  usleep(200000);
  CHECK(atomic_load(&g_live_calls) > 0);
  CHECK(rs_audio_hal_stop(RS_AUDIO_FAKE_DEV, id) == noErr && rs_audio_fake_in_use());
  CHECK(rs_audio_hal_io_destroy(RS_AUDIO_FAKE_DEV, id) == noErr && !rs_audio_fake_in_use());
  CHECK(atomic_load(&g_run_on) == 0);
  cap_join();
  // opened again at the last moment, as the old one: nothing changes until it is closed
  CHECK(rs_audio_hal_io_create(RS_AUDIO_FAKE_DEV, io_live, NULL, &id) == noErr);
  CHECK(!rs_audio_fake_live_back("Rocksmith USB Guitar Adapter", "cable", 1) && !listed());
  uid_of(uid, sizeof uid);
  CHECK(!strcmp(uid, "made-up") && rs_audio_fake_channels() == 3);
  CHECK(rs_audio_hal_io_destroy(RS_AUDIO_FAKE_DEV, id) == noErr);
  CHECK(rs_audio_fake_live_back("Rocksmith USB Guitar Adapter", "cable", 1));
  CHECK(listed());
  uid_of(uid, sizeof uid);
  rs_audio_dev_name(RS_AUDIO_FAKE_DEV, name, sizeof name);
  CHECK(!strcmp(uid, "cable") && !strcmp(name, "Rocksmith USB Guitar Adapter"));
  CHECK(rs_audio_is_cable(RS_AUDIO_FAKE_DEV));
  CHECK(rs_audio_channels(RS_AUDIO_FAKE_DEV, kAudioObjectPropertyScopeInput) == 1);
  // it runs as the new one, of one channel, the capture's first
  atomic_store(&g_live_bad, 0);
  atomic_store(&g_primed_at, 0);
  CHECK(rs_audio_hal_io_create(RS_AUDIO_FAKE_DEV, io_mono, NULL, &id) == noErr);
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, id) == noErr && atomic_load(&g_run_on) == 1);
  usleep(500000);
  CHECK(rs_audio_hal_io_destroy(RS_AUDIO_FAKE_DEV, id) == noErr);
  cap_join();
  CHECK(atomic_load(&g_primed_at) && !atomic_load(&g_live_bad));
  printf("live: another input in its place: ok\n");
}

// ------------------------------------------------------------------------------------------------
// Cables: RS_AUDIO_FAKE_CABLES=tone:40,tone:52 beside a test input of one channel
// ------------------------------------------------------------------------------------------------
#define CABLE_KEEP 24000  // the first half second each cable gives
static float g_cable_s[2][CABLE_KEEP];
static _Atomic uint32_t g_cable_n[2], g_cable_bad;

static OSStatus io_cable(AudioObjectID dev, const AudioTimeStamp *now, const AudioBufferList *in,
                         const AudioTimeStamp *in_time, AudioBufferList *out, const AudioTimeStamp *out_time,
                         void *client) {
  (void)now, (void)in_time, (void)out, (void)out_time;
  int k = (int)(intptr_t)client;
  if (dev != RS_AUDIO_FAKE_CABLE_DEV(k) || in->mNumberBuffers != 1 || in->mBuffers[0].mNumberChannels != 1)
    atomic_fetch_add(&g_cable_bad, 1);
  const float *x = in->mBuffers[0].mData;
  uint32_t n = in->mBuffers[0].mDataByteSize / sizeof(float), had = atomic_load(&g_cable_n[k]);
  for (uint32_t i = 0; i < n && had + i < CABLE_KEEP; i++) g_cable_s[k][had + i] = x[i];
  atomic_store(&g_cable_n[k], had + n);
  return noErr;
}

static void test_cables(void) {
  CHECK(rs_audio_fake_channels() == 1 && rs_audio_fake_cables() == 2);
  AudioObjectID devs[128], a0 = RS_AUDIO_FAKE_CABLE_DEV(0), a1 = RS_AUDIO_FAKE_CABLE_DEV(1);
  int n = system_devices(devs, 128);
  // the test input, then the two cables, then the system's
  CHECK(n >= 3 && devs[0] == RS_AUDIO_FAKE_DEV && devs[1] == a0 && devs[2] == a1);
  for (int i = 3; i < n; i++) CHECK(devs[i] != a0 && devs[i] != a1);
  char uid[2][256];
  for (int k = 0; k < 2; k++) {
    AudioObjectID d = RS_AUDIO_FAKE_CABLE_DEV(k);
    char name[128];
    rs_audio_dev_name(d, name, sizeof name);
    // a cable by its name and by its model's vendor and product, as the game and rs_audio_is_cable tell one
    CHECK(!strcmp(name, "Rocksmith USB Guitar Adapter") && rs_audio_is_cable(d));
    CHECK(rs_audio_dev_number(d) == 0);  // two of one name, but cables: never numbered
    CHECK(rs_audio_has_input(d) && !rs_audio_has_output(d));
    CHECK(rs_audio_channels(d, kAudioObjectPropertyScopeInput) == 1);
    CFStringRef s = NULL;
    CHECK(rs_audio_dev_get(d, kAudioDevicePropertyDeviceUID, &s, sizeof s) && s);
    CFStringGetCString(s, uid[k], sizeof uid[k], kCFStringEncodingUTF8);
    AudioObjectPropertyAddress a = {kAudioHardwarePropertyTranslateUIDToDevice, kAudioObjectPropertyScopeGlobal,
                                    kAudioObjectPropertyElementMain};
    AudioObjectID found = 0;
    UInt32 sz = sizeof found;
    CHECK(rs_audio_hal_get(kAudioObjectSystemObject, &a, sizeof s, &s, &sz, &found) == noErr && found == d);
    CFRelease(s);
    UInt32 transport = 0;
    CHECK(rs_audio_dev_get(d, kAudioDevicePropertyTransportType, &transport, sizeof transport) &&
          transport == kAudioDeviceTransportTypeUSB);
    // 48 kHz alone, as the real one
    Float64 rate = 0;
    CHECK(rs_audio_dev_get(d, kAudioDevicePropertyNominalSampleRate, &rate, sizeof rate) && rate == 48000);
    a = (AudioObjectPropertyAddress){kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain};
    rate = 44100;
    CHECK(rs_audio_hal_set(d, &a, 0, NULL, sizeof rate, &rate) != noErr);
    rate = 48000;
    CHECK(rs_audio_hal_set(d, &a, 0, NULL, sizeof rate, &rate) == noErr);
    CHECK(rs_audio_set_device_buffer(d, 128, "test") == 128);
  }
  CHECK(strcmp(uid[0], uid[1]) != 0);
  CHECK(!strcmp(uid[0], "rs-rearmed-test-cable-1") && !strcmp(uid[1], "rs-rearmed-test-cable-2"));
  // the cables first in the list of inputs, an entry each, in their order; the test input's after
  rs_audio_entry es[128];
  int m = rs_audio_input_entries(devs, n, 64, es, 128);
  CHECK(m >= 3 && es[0].dev == a0 && es[1].dev == a1);
  int fake = 0;
  for (int i = 2; i < m; i++) {
    CHECK(es[i].dev != a0 && es[i].dev != a1);
    fake += es[i].dev == RS_AUDIO_FAKE_DEV;
  }
  CHECK(fake == 1);
  // both at once, each its own note: E2 on the first, E3 on the second
  AudioDeviceIOProcID id[2] = {NULL, NULL};
  for (int k = 0; k < 2; k++) {
    CHECK(rs_audio_hal_io_create(RS_AUDIO_FAKE_CABLE_DEV(k), io_cable, (void *)(intptr_t)k, &id[k]) == noErr);
    CHECK(id[k] == io_cable);  // its first registration on each device
  }
  CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_DEV, io_cable) != noErr);  // not the test input's
  double t0 = now_s();
  for (int k = 0; k < 2; k++) CHECK(rs_audio_hal_start(RS_AUDIO_FAKE_CABLE_DEV(k), id[k]) == noErr);
  UInt32 running = 0;
  CHECK(rs_audio_dev_get(a1, kAudioDevicePropertyDeviceIsRunning, &running, sizeof running) && running);
  CHECK(rs_audio_dev_get(RS_AUDIO_FAKE_DEV, kAudioDevicePropertyDeviceIsRunning, &running, sizeof running) && !running);
  usleep(700000);
  CHECK(rs_audio_hal_stop(a0, id[0]) == noErr);
  uint32_t n0 = atomic_load(&g_cable_n[0]);
  usleep(50000);
  CHECK(atomic_load(&g_cable_n[0]) == n0 && atomic_load(&g_cable_n[1]) > n0);  // one stopped, the other runs on
  CHECK(rs_audio_hal_io_destroy(a1, id[1]) == noErr && rs_audio_hal_io_destroy(a0, id[0]) == noErr);
  double secs = now_s() - t0;
  uint32_t n1 = atomic_load(&g_cable_n[1]);
  printf("cables: %u and %u frames in %.3f s; uids %s, %s\n", n0, n1, secs, uid[0], uid[1]);
  CHECK(!atomic_load(&g_cable_bad));
  CHECK(n0 > 0.85 * 48000 * 0.7 && n0 >= CABLE_KEEP && n1 > n0);
  double e2 = 82.4069, e3 = 164.8138;
  uint32_t from = 480, len = 19200;
  for (int k = 0; k < 2; k++) {
    double at2 = level_at(g_cable_s[k], from, len, e2, 48000), at3 = level_at(g_cable_s[k], from, len, e3, 48000);
    printf("cables: cable %d: at E2 %.4f, at E3 %.4f\n", k + 1, at2, at3);
    // the first's E2 is there and E3 below its harmonic; the second has no E2 at all
    if (k == 0) CHECK(at2 > 0.05 && strongest_cents(g_cable_s[k], from, len, e2, 48000) == 0);
    else CHECK(at3 > 0.05 && at2 < 0.1 * at3 && strongest_cents(g_cable_s[k], from, len, e3, 48000) == 0);
  }
  printf("cables: ok\n");
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "--off")) {
    unsetenv("RS_AUDIO_FAKE_INPUT");
    unsetenv("RS_AUDIO_FAKE_CABLES");
    test_off();
    printf("ok\n");
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "--cables")) {
    setenv("RS_AUDIO_FAKE_INPUT", "tone:57", 1);
    setenv("RS_AUDIO_FAKE_CABLES", "tone:40, tone:52", 1);
    setenv("RS_AUDIO_LOG", "1", 1);
    test_cables();
    printf("ok\n");
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "--live")) {
    setenv("RS_AUDIO_FAKE_INPUT", "live:2,tone:57,live", 1);
    setenv("RS_AUDIO_LOG", "1", 1);
    test_live();
    test_another();
    printf("ok\n");
    return 0;
  }
  const char *tmp = getenv("TMPDIR");
  char dir[1024];
  snprintf(dir, sizeof dir, "%s", tmp && *tmp ? tmp : "/tmp");
  test_parse();
  test_tone();
  test_wav(dir);
  // the device: a tone, silence and a file of 0.25 (the last one test_wav wrote), at -6 dB
  char sw[1200];
  snprintf(sw, sizeof sw, "tone:57,silence,%s/rs_audio_fake_test.wav", dir);
  setenv("RS_AUDIO_FAKE_INPUT", sw, 1);
  setenv("RS_AUDIO_FAKE_GAIN_DB", "-6", 1);
  test_device();
  printf("ok\n");
  return 0;
}
