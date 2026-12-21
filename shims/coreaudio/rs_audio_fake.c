// The test input (rs_audio_fake.h) and the HAL calls that list it with the system's devices (rs_audio_host.h), for
// the Mac build's audio overrides and Learn & Play's faces (win-x86/shims/audio).
//
// The device answers its properties here and keeps its I/O functions in a table. While one of them is started a
// real-time thread of its own calls each, once per I/O buffer at the device's rate: it waits for the end of the
// buffer's time on the host clock, as a device's I/O thread wakes when the hardware has filled one. The time of a
// buffer is the host's at the device's rate, scaled by the default output device's measured rate against its
// nominal one (read every 2 s, on another thread), so it keeps the output's pace as the game's queue needs; with no
// output running, the host's.
#include "rs_audio_fake.h"

#include <ctype.h>
#include <mach/mach_time.h>
#include <math.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <xlocale.h>

#include "rs_audio_host.h"

#define MAX_PROCS 16
#define MAX_WAV_FRAMES (48000u * 60u * 20u)  // 20 minutes
#define MAX_WAV_BYTES (256u << 20)
#define MIN_FRAMES 32u
#define DEFAULT_FRAMES 512u  // the HAL's, until the game sets its own
#define RATIO_EVERY_S 2

static const double k_rates[RS_AUDIO_FAKE_RATES] = {44100.0, 48000.0};

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  fputs("[audio] fake input: ", stderr);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
  va_end(ap);
}

// ------------------------------------------------------------------------------------------------
// The switch
// ------------------------------------------------------------------------------------------------
static size_t trim(const char **s, size_t n) {
  while (n && isspace((unsigned char)**s)) (*s)++, n--;
  while (n && isspace((unsigned char)(*s)[n - 1])) n--;
  return n;
}

// A number of the C locale's format, all of s.
static int number(const char *s, size_t n, float *out) {
  char buf[32], *end;
  if (!n || n >= sizeof buf) return 0;
  memcpy(buf, s, n);
  buf[n] = 0;
  float v = strtof_l(buf, &end, NULL);
  if (end == buf || *end || !isfinite(v)) return 0;
  *out = v;
  return 1;
}

static int parse_tone(const char *s, size_t n, rs_audio_fake_source *out) {
  const char *colon = memchr(s, ':', n);
  size_t nm = colon ? (size_t)(colon - s) : n;
  out->seconds = 2.0f;
  if (!number(s, nm, &out->midi) || out->midi < 0 || out->midi > 127) return 0;
  if (colon && (!number(colon + 1, n - nm - 1, &out->seconds) || out->seconds < 0.05f || out->seconds > 60))
    return 0;
  return 1;
}

static void parse_one(const char *s, size_t n, rs_audio_fake_source *out) {
  memset(out, 0, sizeof *out);
  out->kind = RS_AUDIO_FAKE_SILENCE;
  if (!n) {
    say("an empty entry is silence");
    return;
  }
  if (n == 7 && strncasecmp(s, "silence", 7) == 0) return;
  if (n >= 5 && strncasecmp(s, "tone:", 5) == 0) {
    if (parse_tone(s + 5, n - 5, out)) out->kind = RS_AUDIO_FAKE_TONE;
    else say("\"%.*s\" is not tone:MIDI[:SECONDS] (MIDI 0-127, 0.05-60 s): silence in its place", (int)n, s);
    return;
  }
  if ((n == 9 || (n > 9 && s[9] == ':')) && strncasecmp(s, "calibrate", 9) == 0) {
    out->midi = 40;
    if (n == 9 || (number(s + 10, n - 10, &out->midi) && out->midi >= 0 && out->midi <= 127))
      out->kind = RS_AUDIO_FAKE_CALIBRATE;
    else
      say("\"%.*s\" is not calibrate[:MIDI] (MIDI 0-127): silence in its place", (int)n, s);
    return;
  }
  if ((n == 4 || (n > 4 && s[4] == ':')) && strncasecmp(s, "live", 4) == 0) {
    float ch = 1;
    if (n == 4 || (number(s + 5, n - 5, &ch) && ch >= 1 && ch <= RS_AUDIO_FAKE_MAX_CHANNELS && ch == (int)ch)) {
      out->kind = RS_AUDIO_FAKE_LIVE;
      out->channel = (int)ch - 1;
    } else {
      say("\"%.*s\" is not live[:CHANNEL] (CHANNEL 1-%d): silence in its place", (int)n, s, RS_AUDIO_FAKE_MAX_CHANNELS);
    }
    return;
  }
  if (n >= sizeof out->path) {
    say("a path of %zu characters is too long: silence in its place", n);
    return;
  }
  memcpy(out->path, s, n);
  out->path[n] = 0;
  out->kind = RS_AUDIO_FAKE_WAV;
}

int rs_audio_fake_parse(const char *text, rs_audio_fake_source *out, int max) {
  if (!text) return 0;
  const char *t = text;
  size_t len = trim(&t, strlen(text));
  if (!len || (len == 1 && *t == '0')) return 0;
  int k = 0;
  for (const char *end = t + len; k < max;) {
    const char *comma = memchr(t, ',', (size_t)(end - t));
    const char *item = t;
    size_t n = trim(&item, (size_t)((comma ? comma : end) - t));
    parse_one(item, n, &out[k++]);
    if (!comma) return k;
    t = comma + 1;
  }
  say("more than %d channels named: the first %d are used", max, max);
  return k;
}

void rs_audio_fake_describe(const rs_audio_fake_source *src, char *buf, size_t n) {
  static const char *names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  if (src->kind == RS_AUDIO_FAKE_TONE) {
    int note = (int)lroundf(src->midi), cents = (int)lroundf((src->midi - (float)note) * 100);
    char off[16] = "";
    if (cents) snprintf(off, sizeof off, " %+d cents", cents);
    snprintf(buf, n, "tone:%g (%s%d%s, %.1f Hz, every %g s)", src->midi, names[note % 12], note / 12 - 1, off,
             440.0 * pow(2.0, (src->midi - 69) / 12.0), src->seconds);
  } else if (src->kind == RS_AUDIO_FAKE_CALIBRATE) {
    snprintf(buf, n, "calibrate:%g (%g s of plucks, %g s of silence)", src->midi, RS_AUDIO_FAKE_CALIBRATE_PLAY,
             RS_AUDIO_FAKE_CALIBRATE_QUIET);
  } else if (src->kind == RS_AUDIO_FAKE_WAV) {
    snprintf(buf, n, "%s", src->path);
  } else if (src->kind == RS_AUDIO_FAKE_LIVE) {
    snprintf(buf, n, "live:%d (the capture's channel %d)", src->channel + 1, src->channel + 1);
  } else {
    snprintf(buf, n, "silence");
  }
}

// ------------------------------------------------------------------------------------------------
// A plucked string: harmonics at 1/k, each decaying, the higher ones sooner; a 3 ms attack and a fade at the end
// so the note starts again without a click. Peak at RS_AUDIO_FAKE_PEAK.
// ------------------------------------------------------------------------------------------------
int rs_audio_fake_tone(float midi, float seconds, double rate, rs_audio_fake_loop *out) {
  out->s = NULL;
  out->n = 0;
  if (!(midi >= 0 && midi <= 127) || !(seconds >= 0.05f && seconds <= 60) || rate < 8000) return 0;
  double f = 440.0 * pow(2.0, (midi - 69) / 12.0), top = fmin(8000.0, 0.45 * rate);
  if (f >= top) return 0;
  uint32_t n = (uint32_t)lround(seconds * rate);
  float *s = calloc(n, sizeof *s);
  if (!s) return 0;
  double tau1 = fmin(fmax(0.5 * seconds, 0.05), 4.0);
  for (int k = 1; k <= 10 && k * f < top; k++) {
    double w = 2 * M_PI * k * f / rate, e = 1.0 / k, d = exp(-(1.0 + 0.6 * (k - 1)) / (tau1 * rate));
    for (uint32_t i = 0; i < n; i++, e *= d) s[i] += (float)(e * sin(w * i));
  }
  uint32_t attack = (uint32_t)(0.003 * rate), release = (uint32_t)fmin(0.02 * rate, n / 4.0);
  float peak = 0;
  for (uint32_t i = 0; i < n; i++) {
    if (i < attack) s[i] *= (float)i / (float)attack;
    if (n - i <= release) s[i] *= (float)(n - 1 - i) / (float)release;
    if (fabsf(s[i]) > peak) peak = fabsf(s[i]);
  }
  for (uint32_t i = 0; peak > 0 && i < n; i++) s[i] *= RS_AUDIO_FAKE_PEAK / peak;
  out->s = s;
  out->n = n;
  return 1;
}

// The game's calibration raises the level while the player plays loud, then wants the strings muted: a pluck every half
// second near full scale, then silence, so each round of the loop has both.
int rs_audio_fake_calibrate(float midi, double rate, rs_audio_fake_loop *out) {
  rs_audio_fake_loop note;
  if (!rs_audio_fake_tone(midi, 0.5f, rate, &note)) {
    out->s = NULL;
    out->n = 0;
    return 0;
  }
  uint32_t plucks = (uint32_t)(RS_AUDIO_FAKE_CALIBRATE_PLAY / 0.5f);
  uint32_t n = plucks * note.n + (uint32_t)lround(RS_AUDIO_FAKE_CALIBRATE_QUIET * rate);
  float *s = calloc(n, sizeof *s);
  if (s)
    for (uint32_t i = 0; i < plucks * note.n; i++)
      s[i] = note.s[i % note.n] * (RS_AUDIO_FAKE_CALIBRATE_PEAK / RS_AUDIO_FAKE_PEAK);
  rs_audio_fake_loop_free(&note);
  out->s = s;
  out->n = s ? n : 0;
  return s != NULL;
}

// ------------------------------------------------------------------------------------------------
// WAV files
// ------------------------------------------------------------------------------------------------
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int fail(char *err, size_t nerr, const char *why) {
  if (err && nerr) snprintf(err, nerr, "%s", why);
  return 0;
}

int rs_audio_fake_wav(const void *data, size_t size, double rate, rs_audio_fake_loop *out, char *err, size_t nerr) {
  const uint8_t *p = data, *fmt = NULL, *body = NULL;
  size_t nfmt = 0, nbody = 0;
  out->s = NULL;
  out->n = 0;
  if (size < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return fail(err, nerr, "not a WAV file");
  for (size_t at = 12; at + 8 <= size;) {
    size_t len = le32(p + at + 4), left = size - at - 8;
    if (len > left) len = left;  // a writer that never filled in the size, or a file cut short
    if (!memcmp(p + at, "fmt ", 4)) fmt = p + at + 8, nfmt = len;
    else if (!memcmp(p + at, "data", 4)) body = p + at + 8, nbody = len;
    at += 8 + len + (len & 1);
  }
  if (!fmt || nfmt < 16) return fail(err, nerr, "no format chunk");
  if (!body) return fail(err, nerr, "no data chunk");
  uint16_t tag = le16(fmt), ch = le16(fmt + 2), align = le16(fmt + 12), bits = le16(fmt + 14);
  uint32_t srate = le32(fmt + 4);
  if (tag == 0xfffe && nfmt >= 40) tag = le16(fmt + 24);  // WAVE_FORMAT_EXTENSIBLE: its sub-format
  if (ch != 1 && ch != 2) return fail(err, nerr, "not mono or stereo");
  if (srate != 44100 && srate != 48000) return fail(err, nerr, "not at 44.1 or 48 kHz");
  if (!((tag == 1 && (bits == 16 || bits == 24)) || (tag == 3 && bits == 32)))
    return fail(err, nerr, "not 16-bit, 24-bit or 32-bit float samples");
  if (align != ch * bits / 8) return fail(err, nerr, "its block size doesn't match its format");
  uint32_t frames = (uint32_t)(nbody / align);
  if (!frames) return fail(err, nerr, "no samples");
  if (frames > MAX_WAV_FRAMES) return fail(err, nerr, "longer than 20 minutes");
  float *mono = malloc(frames * sizeof *mono);
  if (!mono) return fail(err, nerr, "out of memory");
  for (uint32_t i = 0; i < frames; i++) {
    float sum = 0;
    for (uint16_t c = 0; c < ch; c++) {
      const uint8_t *q = body + (size_t)i * align + (size_t)c * (bits / 8);
      float v;
      if (tag == 3) memcpy(&v, q, 4);
      else if (bits == 16) v = (int16_t)le16(q) / 32768.0f;
      else v = (float)(int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24) / 2147483648.0f;
      sum += isfinite(v) ? v : 0;
    }
    mono[i] = sum / ch;
  }
  if (srate == rate) {
    out->s = mono;
    out->n = frames;
    return 1;
  }
  // At the other rate: interpolated, the loop's end leading into its start.
  uint32_t n = (uint32_t)llround((double)frames * rate / srate);
  float *s = n ? malloc(n * sizeof *s) : NULL;
  if (!s) {
    free(mono);
    return fail(err, nerr, "out of memory");
  }
  for (uint32_t i = 0; i < n; i++) {
    double x = (double)i * srate / rate;
    uint32_t a = (uint32_t)x % frames, b = (a + 1) % frames;
    float t = (float)(x - floor(x));
    s[i] = mono[a] + t * (mono[b] - mono[a]);
  }
  free(mono);
  out->s = s;
  out->n = n;
  return 1;
}

int rs_audio_fake_wav_file(const char *path, double rate, rs_audio_fake_loop *out, char *err, size_t nerr) {
  out->s = NULL;
  out->n = 0;
  FILE *f = fopen(path, "rb");
  if (!f) return fail(err, nerr, "can't be opened");
  uint8_t *buf = NULL;
  size_t n = 0, cap = 0;
  for (;;) {
    if (n == cap) {
      if (cap >= MAX_WAV_BYTES) break;
      cap = cap ? cap * 2 : 1u << 20;
      uint8_t *b = realloc(buf, cap);
      if (!b) break;
      buf = b;
    }
    size_t got = fread(buf + n, 1, cap - n, f);
    if (!got) break;
    n += got;
  }
  fclose(f);
  int ok = buf ? rs_audio_fake_wav(buf, n, rate, out, err, nerr) : fail(err, nerr, "out of memory");
  free(buf);
  return ok;
}

void rs_audio_fake_loop_free(rs_audio_fake_loop *l) {
  free(l->s);
  l->s = NULL;
  l->n = 0;
}

// ------------------------------------------------------------------------------------------------
// The devices: the test input, and the cables (RS_AUDIO_FAKE_CABLES), each with a table of I/O functions and a clock
// thread of its own
// ------------------------------------------------------------------------------------------------
typedef struct {
  AudioDeviceIOProc proc;
  void *client;
  AudioDeviceIOProcID id;
  _Atomic int state;  // 0 free, 1 registered, 2 started
} fake_proc;

typedef struct {
  fake_proc procs[MAX_PROCS];
  pthread_mutex_t mu;    // the table and the thread
  pthread_cond_t cv;     // a function started
  os_unfair_lock cycle;  // held while the functions are called
  _Atomic int started;
  _Atomic uint32_t starts;  // starts from stopped: the clock sees a stop and start between two of its periods
  int thread_made;
  pthread_t thread;
} fake_io;

#define FAKE_IO_INIT {.mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER, .cycle = OS_UNFAIR_LOCK_INIT}

static _Atomic int g_channels = -1;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static rs_audio_fake_source g_src[RS_AUDIO_FAKE_MAX_CHANNELS];
static rs_audio_fake_loop g_loop[RS_AUDIO_FAKE_MAX_CHANNELS][RS_AUDIO_FAKE_RATES];
static float g_gain = 1.0f, g_gain_db;
static pthread_once_t g_gain_once = PTHREAD_ONCE_INIT;
static _Atomic uint32_t g_rate = 48000, g_frames = DEFAULT_FRAMES;

static fake_io g_io = FAKE_IO_INIT;
static _Atomic uint64_t g_ratio_bits;  // a double: the length of a buffer's time against the nominal one

// live: the capture's ring, frames of RS_AUDIO_FAKE_MAX_CHANNELS samples; its writer the capture, its reader the clock
#define LIVE_FRAMES 8192u  // a power of two: 170 ms at 48 kHz
#define LIVE_EVERY_S 0.5   // the clock's pace set again
#define LIVE_LOG_S 10
static float g_ring[LIVE_FRAMES * RS_AUDIO_FAKE_MAX_CHANNELS];
static _Atomic uint64_t g_live_w, g_live_r;  // frames written, read
static _Atomic uint32_t g_live_burst;        // the most the capture has written at once
static _Atomic uint32_t g_live_dropped;      // frames the ring had no room for
static int g_live;                           // a channel is live
static char g_name[128] = RS_AUDIO_FAKE_NAME, g_stream_name[160] = RS_AUDIO_FAKE_NAME " input";
static char g_uid[256] = RS_AUDIO_FAKE_UID;  // these change only while the device is away and nothing has it open
static _Atomic int g_away;                   // out of the system's list (rs_audio_fake_live_away)
static _Atomic uint32_t g_swaps;             // times it came back (rs_audio_fake_live_back)
static void (*g_live_run)(int on, uint32_t rate);
static uint32_t g_live_margin = 64;

// The cables: mono, at 48 kHz alone, as the real one
typedef struct {
  fake_io io;
  rs_audio_fake_source src;
  rs_audio_fake_loop loop;  // at 48 kHz
  char uid[64], who[24];  // who: the log's name, "test cable N"
  _Atomic uint32_t rate, frames;
} fake_cable;

static _Atomic int g_ncables = -1;
static pthread_once_t g_cables_once = PTHREAD_ONCE_INIT;
static fake_cable g_cables[RS_AUDIO_FAKE_MAX_CABLES];
static const double k_cable_rate[1] = {48000.0};

static void read_gain(void) {
  const char *gv = getenv("RS_AUDIO_FAKE_GAIN_DB");
  float db = 0;
  if (gv && *gv && !number(gv, strlen(gv), &db)) say("RS_AUDIO_FAKE_GAIN_DB=%s is not a number: no gain", gv);
  if (db < -60) db = -60;
  if (db > 36) db = 36;
  g_gain_db = db;
  g_gain = powf(10.0f, db / 20.0f);
}

static void init(void) {
  const char *v = getenv("RS_AUDIO_FAKE_INPUT");
  int n = rs_audio_fake_parse(v, g_src, RS_AUDIO_FAKE_MAX_CHANNELS);
  if (!n) {
    atomic_store(&g_channels, 0);
    return;
  }
  pthread_once(&g_gain_once, read_gain);
  float db = g_gain_db;
  double one = 1.0;
  uint64_t bits;
  memcpy(&bits, &one, sizeof bits);
  atomic_store(&g_ratio_bits, bits);
  char list[1024] = "", what[1100];
  for (int c = 0; c < n; c++) {
    rs_audio_fake_describe(&g_src[c], what, sizeof what);
    snprintf(list + strlen(list), sizeof list - strlen(list), "%s%s", c ? ", " : "", what);
    if (g_src[c].kind == RS_AUDIO_FAKE_LIVE) {
      g_live = 1;
      continue;
    }
    for (int r = 0; r < RS_AUDIO_FAKE_RATES && g_src[c].kind != RS_AUDIO_FAKE_SILENCE; r++) {
      char err[128] = "";
      int ok = g_src[c].kind == RS_AUDIO_FAKE_TONE
                   ? rs_audio_fake_tone(g_src[c].midi, g_src[c].seconds, k_rates[r], &g_loop[c][r])
               : g_src[c].kind == RS_AUDIO_FAKE_CALIBRATE
                   ? rs_audio_fake_calibrate(g_src[c].midi, k_rates[r], &g_loop[c][r])
                   : rs_audio_fake_wav_file(g_src[c].path, k_rates[r], &g_loop[c][r], err, sizeof err);
      if (ok) continue;
      if (g_src[c].kind == RS_AUDIO_FAKE_WAV) say("channel %d: %s: %s: silence in its place", c + 1, g_src[c].path, err);
      else say("channel %d: %s is above what %.0f Hz holds: silence in its place", c + 1, what, k_rates[r]);
      for (int k = 0; k < RS_AUDIO_FAKE_RATES; k++) rs_audio_fake_loop_free(&g_loop[c][k]);
      g_src[c].kind = RS_AUDIO_FAKE_SILENCE;
    }
    if (g_src[c].kind != RS_AUDIO_FAKE_SILENCE)
      rs_audio_log("test input: channel %d, %s: %u frames at 48 kHz (%.2f s), looped", c + 1, what,
                   g_loop[c][1].n, g_loop[c][1].n / 48000.0);
  }
  const char *mv = getenv("RS_AUDIO_FAKE_LIVE_MARGIN");
  float margin = 64;
  if (g_live && mv && *mv && (!number(mv, strlen(mv), &margin) || margin < 0 || margin > 2048)) {
    say("RS_AUDIO_FAKE_LIVE_MARGIN=%s is not 0-2048 frames: 64", mv);
    margin = 64;
  }
  g_live_margin = (uint32_t)margin;
  if (g_live) say("\"%s\", the ring %u frames beyond a buffer of each", g_name, g_live_margin);
  if (db != 0) say("%d channel%s: %s; gain %+.1f dB", n, n == 1 ? "" : "s", list, db);
  else say("%d channel%s: %s", n, n == 1 ? "" : "s", list);
  atomic_store(&g_channels, n);
}

int rs_audio_fake_channels(void) {
  int n = atomic_load_explicit(&g_channels, memory_order_acquire);
  if (n >= 0) return n;
  pthread_once(&g_once, init);
  return atomic_load(&g_channels);
}

// A cable's entry is one of the test input's but live (there is no capture to feed it): live is silence.
static void init_cables(void) {
  rs_audio_fake_source src[RS_AUDIO_FAKE_MAX_CABLES];
  int n = rs_audio_fake_parse(getenv("RS_AUDIO_FAKE_CABLES"), src, RS_AUDIO_FAKE_MAX_CABLES);
  if (!n) {
    atomic_store(&g_ncables, 0);
    return;
  }
  pthread_once(&g_gain_once, read_gain);
  char list[1024] = "", what[1100];
  for (int k = 0; k < n; k++) {
    fake_cable *c = &g_cables[k];
    *c = (fake_cable){.io = FAKE_IO_INIT, .src = src[k], .rate = 48000, .frames = DEFAULT_FRAMES};
    snprintf(c->uid, sizeof c->uid, RS_AUDIO_FAKE_CABLE_UID "-%d", k + 1);
    snprintf(c->who, sizeof c->who, "test cable %d", k + 1);
    rs_audio_fake_describe(&c->src, what, sizeof what);
    snprintf(list + strlen(list), sizeof list - strlen(list), "%s%d: %s", k ? ", " : "", k + 1, what);
    char err[128] = "";
    int ok = c->src.kind == RS_AUDIO_FAKE_TONE ? rs_audio_fake_tone(c->src.midi, c->src.seconds, 48000, &c->loop)
             : c->src.kind == RS_AUDIO_FAKE_CALIBRATE ? rs_audio_fake_calibrate(c->src.midi, 48000, &c->loop)
             : c->src.kind == RS_AUDIO_FAKE_WAV ? rs_audio_fake_wav_file(c->src.path, 48000, &c->loop, err, sizeof err)
                                                : 1;
    if (!ok || c->src.kind == RS_AUDIO_FAKE_LIVE) {
      if (c->src.kind == RS_AUDIO_FAKE_WAV) say("cable %d: %s: %s: silence in its place", k + 1, c->src.path, err);
      else if (c->src.kind == RS_AUDIO_FAKE_LIVE) say("cable %d: live has no capture on a cable: silence", k + 1);
      else say("cable %d: %s is above what 48 kHz holds: silence in its place", k + 1, what);
      rs_audio_fake_loop_free(&c->loop);
      c->src.kind = RS_AUDIO_FAKE_SILENCE;
    }
  }
  say("%d cable%s, \"%s\": %s", n, n == 1 ? "" : "s", RS_AUDIO_FAKE_CABLE_NAME, list);
  atomic_store(&g_ncables, n);
}

int rs_audio_fake_cables(void) {
  int n = atomic_load_explicit(&g_ncables, memory_order_acquire);
  if (n >= 0) return n;
  pthread_once(&g_cables_once, init_cables);
  return atomic_load(&g_ncables);
}

static int on_fake(AudioObjectID obj) { return rs_audio_fake_is(obj) && rs_audio_fake_channels() > 0; }

// The cable obj is, or its stream; NULL when it is none of them.
static fake_cable *cable_of(AudioObjectID obj) {
  if (obj < RS_AUDIO_FAKE_CABLE_DEV(0) || obj >= RS_AUDIO_FAKE_CABLE_DEV(RS_AUDIO_FAKE_MAX_CABLES)) return NULL;
  int k = (int)(obj - RS_AUDIO_FAKE_CABLE_DEV(0)) / 2;
  return k < rs_audio_fake_cables() ? &g_cables[k] : NULL;
}

// ------------------------------------------------------------------------------------------------
// Properties
// ------------------------------------------------------------------------------------------------
// What a device's properties are made of: the test input's or a cable's.
typedef struct {
  AudioObjectID dev, stream;
  const char *name, *stream_name, *uid, *model, *who;
  UInt32 ch;
  const double *rates;
  int nrates;
  _Atomic uint32_t *rate, *frames;
  _Atomic int *started;
} fake_view;

static void view_of(AudioObjectID obj, fake_view *v) {
  fake_cable *c = cable_of(obj);
  if (c) {
    AudioObjectID dev = RS_AUDIO_FAKE_CABLE_DEV(c - g_cables);
    *v = (fake_view){dev, dev + 1, RS_AUDIO_FAKE_CABLE_NAME, RS_AUDIO_FAKE_CABLE_NAME " input", c->uid,
                     RS_AUDIO_FAKE_CABLE_MODEL, c->who, 1, k_cable_rate, 1, &c->rate, &c->frames, &c->io.started};
    return;
  }
  *v = (fake_view){RS_AUDIO_FAKE_DEV, RS_AUDIO_FAKE_STREAM, g_name, g_stream_name, g_uid, RS_AUDIO_FAKE_UID "-model",
                   "test input", (UInt32)rs_audio_fake_channels(), k_rates, RS_AUDIO_FAKE_RATES, &g_rate, &g_frames, &g_io.started};
}

typedef struct {
  UInt32 size;
  UInt32 elem;      // an array of these: a smaller buffer takes what fits; 0: exactly size
  const char *str;  // a CFString, made for each read
  union {
    UInt32 u32[64];
    Float64 f64[16];
    AudioValueRange range[8];
    AudioStreamBasicDescription asbd;
    AudioStreamRangedDescription ranged[4];
    AudioBufferList abl;
    uint8_t b[256];
  } v;
} answer;

static void u32(answer *x, UInt32 v) {
  x->size = sizeof(UInt32);
  x->v.u32[0] = v;
}

static void asbd(AudioStreamBasicDescription *f, double rate, UInt32 ch) {
  memset(f, 0, sizeof *f);
  f->mSampleRate = rate;
  f->mFormatID = kAudioFormatLinearPCM;
  f->mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
  f->mBytesPerPacket = f->mBytesPerFrame = 4 * ch;
  f->mFramesPerPacket = 1;
  f->mChannelsPerFrame = ch;
  f->mBitsPerChannel = 32;
}

// The stream's own, also asked of the device (the HAL answers them for its first stream of a scope).
static OSStatus stream_answer(const fake_view *d, AudioObjectPropertySelector sel, answer *x) {
  switch (sel) {
    case kAudioStreamPropertyVirtualFormat:
    case kAudioStreamPropertyPhysicalFormat:
      x->size = sizeof(AudioStreamBasicDescription);
      asbd(&x->v.asbd, atomic_load(d->rate), d->ch);
      return noErr;
    case kAudioStreamPropertyAvailableVirtualFormats:
    case kAudioStreamPropertyAvailablePhysicalFormats:
      x->elem = sizeof(AudioStreamRangedDescription);
      x->size = (UInt32)d->nrates * x->elem;
      for (int r = 0; r < d->nrates; r++) {
        asbd(&x->v.ranged[r].mFormat, d->rates[r], d->ch);
        x->v.ranged[r].mSampleRateRange = (AudioValueRange){d->rates[r], d->rates[r]};
      }
      return noErr;
    default:
      return kAudioHardwareUnknownPropertyError;
  }
}

static OSStatus fake_answer(AudioObjectID obj, const AudioObjectPropertyAddress *a, answer *x) {
  memset(x, 0, sizeof *x);
  if (!a) return kAudioHardwareIllegalOperationError;
  int out = a->mScope == kAudioObjectPropertyScopeOutput;
  fake_view d;
  view_of(obj, &d);
  UInt32 ch = d.ch;
  if (obj == d.stream) {
    switch (a->mSelector) {
      case kAudioObjectPropertyClass: u32(x, kAudioStreamClassID); return noErr;
      case kAudioObjectPropertyBaseClass: u32(x, kAudioObjectClassID); return noErr;
      case kAudioObjectPropertyOwner: u32(x, d.dev); return noErr;
      case kAudioObjectPropertyName: x->str = d.stream_name; return noErr;
      case kAudioStreamPropertyIsActive: u32(x, 1); return noErr;
      case kAudioStreamPropertyDirection: u32(x, 1); return noErr;
      case kAudioStreamPropertyTerminalType: u32(x, kAudioStreamTerminalTypeLine); return noErr;
      case kAudioStreamPropertyStartingChannel: u32(x, 1); return noErr;
      case kAudioStreamPropertyLatency: u32(x, 0); return noErr;
      default: return stream_answer(&d, a->mSelector, x);
    }
  }
  switch (a->mSelector) {
    case kAudioObjectPropertyClass: u32(x, kAudioDeviceClassID); return noErr;
    case kAudioObjectPropertyBaseClass: u32(x, kAudioObjectClassID); return noErr;
    case kAudioObjectPropertyOwner: u32(x, kAudioObjectSystemObject); return noErr;
    case kAudioObjectPropertyName:
    case kAudioObjectPropertyModelName: x->str = d.name; return noErr;
    case kAudioObjectPropertyManufacturer: x->str = "RS Re-ARMed"; return noErr;
    case kAudioDevicePropertyDeviceUID: x->str = d.uid; return noErr;
    case kAudioDevicePropertyModelUID: x->str = d.model; return noErr;
    case kAudioDevicePropertyTransportType: u32(x, kAudioDeviceTransportTypeUSB); return noErr;
    case kAudioDevicePropertyClockDomain: u32(x, 0); return noErr;
    case kAudioDevicePropertyDeviceIsAlive: u32(x, 1); return noErr;
    case kAudioDevicePropertyDeviceIsRunning:
    case kAudioDevicePropertyDeviceIsRunningSomewhere: u32(x, atomic_load(d.started) > 0); return noErr;
    case kAudioDevicePropertyDeviceCanBeDefaultDevice:
    case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice:
    case kAudioDevicePropertyIsHidden: u32(x, 0); return noErr;
    case kAudioDevicePropertyHogMode: u32(x, (UInt32)-1); return noErr;
    case kAudioDevicePropertyRelatedDevices: x->elem = 4; u32(x, d.dev); return noErr;
    case kAudioObjectPropertyOwnedObjects: x->elem = 4; u32(x, d.stream); return noErr;
    case kAudioDevicePropertyStreams:
      x->elem = 4;
      if (!out) u32(x, d.stream);
      return noErr;
    case kAudioDevicePropertyStreamConfiguration:
      x->size = (UInt32)offsetof(AudioBufferList, mBuffers);
      if (out) return noErr;
      x->size += sizeof(AudioBuffer);
      x->v.abl.mNumberBuffers = 1;
      x->v.abl.mBuffers[0].mNumberChannels = ch;
      x->v.abl.mBuffers[0].mDataByteSize = atomic_load(d.frames) * 4 * ch;
      return noErr;
    case kAudioDevicePropertyNominalSampleRate:
    case kAudioDevicePropertyActualSampleRate:
      x->size = sizeof(Float64);
      x->v.f64[0] = atomic_load(d.rate);
      return noErr;
    case kAudioDevicePropertyAvailableNominalSampleRates:
      x->elem = sizeof(AudioValueRange);
      x->size = (UInt32)d.nrates * x->elem;
      for (int r = 0; r < d.nrates; r++) x->v.range[r] = (AudioValueRange){d.rates[r], d.rates[r]};
      return noErr;
    case kAudioDevicePropertyBufferFrameSize: u32(x, atomic_load(d.frames)); return noErr;
    case kAudioDevicePropertyBufferFrameSizeRange:
      x->size = sizeof(AudioValueRange);
      x->v.range[0] = (AudioValueRange){MIN_FRAMES, RS_AUDIO_FAKE_MAX_FRAMES};
      return noErr;
    case kAudioDevicePropertyLatency:
    case kAudioDevicePropertySafetyOffset: u32(x, 0); return noErr;
    case kAudioDevicePropertyPreferredChannelsForStereo:
      x->size = 8;
      x->v.u32[0] = 1;
      x->v.u32[1] = ch > 1 ? 2 : 1;
      return noErr;
    case kAudioDevicePropertyIOCycleUsage:
      x->size = sizeof(Float32);
      {
        Float32 one = 1;
        memcpy(x->v.b, &one, sizeof one);
      }
      return noErr;
    default:
      return out ? kAudioHardwareUnknownPropertyError : stream_answer(&d, a->mSelector, x);
  }
}

static OSStatus fake_get(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 *size, void *data) {
  answer x;
  OSStatus st = fake_answer(obj, a, &x);
  if (st) return st;
  if (!size || !data) return kAudioHardwareIllegalOperationError;
  if (x.str) {
    if (*size < sizeof(CFStringRef)) return kAudioHardwareBadPropertySizeError;
    *(CFStringRef *)data = CFStringCreateWithCString(NULL, x.str, kCFStringEncodingUTF8);
    *size = sizeof(CFStringRef);
    return noErr;
  }
  UInt32 n = x.size;
  if (x.elem) {
    UInt32 fits = *size / x.elem * x.elem;
    if (fits < n) n = fits;
  } else if (*size < n) {
    return kAudioHardwareBadPropertySizeError;
  }
  memcpy(data, x.v.b, n);
  *size = n;
  return noErr;
}

static OSStatus set_rate(const fake_view *d, double rate) {
  for (int r = 0; r < d->nrates; r++)
    if (rate == d->rates[r]) {
      if (atomic_exchange(d->rate, (uint32_t)rate) != (uint32_t)rate) rs_audio_log("%s: %.0f Hz", d->who, rate);
      return noErr;
    }
  return kAudioDeviceUnsupportedFormatError;
}

static OSStatus fake_set(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 size, const void *data) {
  answer x;
  OSStatus st = fake_answer(obj, a, &x);
  if (st) return st;
  if (!data) return kAudioHardwareIllegalOperationError;
  fake_view d;
  view_of(obj, &d);
  switch (a->mSelector) {
    case kAudioDevicePropertyNominalSampleRate:
      if (obj != d.dev) break;
      if (size != sizeof(Float64)) return kAudioHardwareBadPropertySizeError;
      return set_rate(&d, *(const Float64 *)data);
    case kAudioStreamPropertyVirtualFormat:
    case kAudioStreamPropertyPhysicalFormat: {
      if (size != sizeof(AudioStreamBasicDescription)) return kAudioHardwareBadPropertySizeError;
      const AudioStreamBasicDescription *f = data;
      if (f->mFormatID != kAudioFormatLinearPCM || f->mChannelsPerFrame != x.v.asbd.mChannelsPerFrame)
        return kAudioDeviceUnsupportedFormatError;
      return set_rate(&d, f->mSampleRate);
    }
    case kAudioDevicePropertyBufferFrameSize: {
      if (obj != d.dev) break;
      if (size != sizeof(UInt32)) return kAudioHardwareBadPropertySizeError;
      UInt32 n = *(const UInt32 *)data;
      if (n < MIN_FRAMES) n = MIN_FRAMES;
      if (n > RS_AUDIO_FAKE_MAX_FRAMES) n = RS_AUDIO_FAKE_MAX_FRAMES;
      if (atomic_exchange(d.frames, n) != n) rs_audio_log("%s: I/O buffer %u frames", d.who, n);
      return noErr;
    }
    case kAudioDevicePropertyIOCycleUsage:
    case kAudioDevicePropertyHogMode:
      if (obj == d.dev) return noErr;  // nothing to share it with
      break;
    default:
      break;
  }
  return kAudioHardwareIllegalOperationError;
}

// ------------------------------------------------------------------------------------------------
// The HAL calls (rs_audio_host.h)
// ------------------------------------------------------------------------------------------------
#define MAX_SYS_DEVS 256

// The devices of ours in the system's list, before the system's: the test input, then the cables.
static int ours(AudioObjectID *devs) {
  int n = 0;
  if (rs_audio_fake_channels() > 0 && !atomic_load(&g_away)) devs[n++] = RS_AUDIO_FAKE_DEV;
  for (int k = 0; k < rs_audio_fake_cables(); k++) devs[n++] = RS_AUDIO_FAKE_CABLE_DEV(k);
  return n;
}

static int is_devices(AudioObjectID obj, const AudioObjectPropertyAddress *a) {
  return obj == kAudioObjectSystemObject && a && a->mSelector == kAudioHardwarePropertyDevices;
}

static int on_ours(AudioObjectID obj) { return on_fake(obj) || cable_of(obj); }

OSStatus rs_audio_hal_get(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *qdata,
                          UInt32 *size, void *data) {
  if (on_ours(obj)) return fake_get(obj, a, size, data);
  AudioObjectID mine[1 + RS_AUDIO_FAKE_MAX_CABLES];
  int k = is_devices(obj, a) ? ours(mine) : 0;
  if (k && size && data) {
    AudioObjectID devs[MAX_SYS_DEVS];
    UInt32 sz = (UInt32)(sizeof devs - k * sizeof *devs);
    OSStatus st = AudioObjectGetPropertyData(obj, a, qsize, qdata, &sz, devs + k);
    if (st) return st;
    memcpy(devs, mine, k * sizeof *devs);
    UInt32 n = sz + (UInt32)(k * sizeof *devs), fits = *size / sizeof *devs * sizeof *devs;
    if (n > fits) n = fits;
    memcpy(data, devs, n);
    *size = n;
    return noErr;
  }
  if (obj == kAudioObjectSystemObject && a && a->mSelector == kAudioHardwarePropertyTranslateUIDToDevice &&
      (rs_audio_fake_channels() > 0 || rs_audio_fake_cables() > 0) && qsize == sizeof(CFStringRef) && qdata &&
      *(CFStringRef const *)qdata && size && *size >= sizeof(AudioObjectID) && data) {
    char uid[sizeof g_uid] = "";
    CFStringGetCString(*(CFStringRef const *)qdata, uid, sizeof uid, kCFStringEncodingUTF8);
    AudioObjectID found = kAudioObjectUnknown;
    if (rs_audio_fake_channels() > 0 && !strcmp(uid, g_uid) && !atomic_load(&g_away)) found = RS_AUDIO_FAKE_DEV;
    for (int c = 0; c < rs_audio_fake_cables(); c++)
      if (!strcmp(uid, g_cables[c].uid)) found = RS_AUDIO_FAKE_CABLE_DEV(c);
    if (found != kAudioObjectUnknown) {
      *(AudioObjectID *)data = found;
      *size = sizeof(AudioObjectID);
      return noErr;
    }
  }
  return AudioObjectGetPropertyData(obj, a, qsize, qdata, size, data);
}

OSStatus rs_audio_hal_get_size(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize,
                               const void *qdata, UInt32 *size) {
  if (on_ours(obj)) {
    answer x;
    OSStatus st = fake_answer(obj, a, &x);
    if (!st && size) *size = x.str ? (UInt32)sizeof(CFStringRef) : x.size;
    return st;
  }
  OSStatus st = AudioObjectGetPropertyDataSize(obj, a, qsize, qdata, size);
  AudioObjectID mine[1 + RS_AUDIO_FAKE_MAX_CABLES];
  if (!st && size && is_devices(obj, a)) *size += (UInt32)(ours(mine) * sizeof(AudioObjectID));
  return st;
}

OSStatus rs_audio_hal_set(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *qdata,
                          UInt32 size, const void *data) {
  if (on_ours(obj)) return fake_set(obj, a, size, data);
  return AudioObjectSetPropertyData(obj, a, qsize, qdata, size, data);
}

Boolean rs_audio_hal_has(AudioObjectID obj, const AudioObjectPropertyAddress *a) {
  if (on_ours(obj)) {
    answer x;
    return fake_answer(obj, a, &x) == noErr;
  }
  return AudioObjectHasProperty(obj, a);
}

OSStatus rs_audio_hal_listen(AudioObjectID obj, const AudioObjectPropertyAddress *a,
                             AudioObjectPropertyListenerProc fn, void *client, int add) {
  if (on_ours(obj)) return noErr;
  return add ? AudioObjectAddPropertyListener(obj, a, fn, client) : AudioObjectRemovePropertyListener(obj, a, fn, client);
}

// ------------------------------------------------------------------------------------------------
// I/O
// ------------------------------------------------------------------------------------------------
static double ratio(void) {
  uint64_t bits = atomic_load_explicit(&g_ratio_bits, memory_order_relaxed);
  double r;
  memcpy(&r, &bits, sizeof r);
  return r;
}

static uint64_t to_abs(double ns) {
  static mach_timebase_info_data_t tb;
  if (!tb.denom) mach_timebase_info(&tb);
  return (uint64_t)(ns * tb.denom / tb.numer);
}

// The default output's measured rate against its nominal one, while it runs.
static void *ratio_main(void *arg) {
  (void)arg;
  pthread_setname_np("rs-audio test input clock");
  double was = 1.0;
  for (;;) {
    sleep(RATIO_EVERY_S);
    if (!atomic_load(&g_io.started) || g_live) continue;  // live: the clock follows the capture (live_read)
    AudioObjectPropertyAddress a = {kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal,
                                    kAudioObjectPropertyElementMain};
    AudioObjectID dev = kAudioObjectUnknown;
    UInt32 sz = sizeof dev;
    Float64 nominal = 0, actual = 0;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, NULL, &sz, &dev) || dev == kAudioObjectUnknown)
      continue;
    a.mSelector = kAudioDevicePropertyNominalSampleRate;
    sz = sizeof nominal;
    AudioObjectGetPropertyData(dev, &a, 0, NULL, &sz, &nominal);
    a.mSelector = kAudioDevicePropertyActualSampleRate;
    sz = sizeof actual;
    AudioObjectGetPropertyData(dev, &a, 0, NULL, &sz, &actual);
    double r = nominal > 0 && actual > 0 ? nominal / actual : 1.0;
    if (fabs(r - 1.0) > 0.005) r = 1.0;  // not running, or not a rate to go by
    uint64_t bits;
    memcpy(&bits, &r, sizeof bits);
    atomic_store(&g_ratio_bits, bits);
    if (fabs(r - was) > 2e-6) {
      if (r == 1.0) rs_audio_log("test input: its clock is the host's");
      else rs_audio_log("test input: its clock follows device %u's, %.3f Hz of %.0f", dev, actual, nominal);
      was = r;
    }
  }
  return NULL;
}

static int rate_index(uint32_t rate) { return rate == 44100 ? 0 : 1; }

// ------------------------------------------------------------------------------------------------
// live: the capture's ring
// ------------------------------------------------------------------------------------------------
static void set_name(const char *name) {
  snprintf(g_name, sizeof g_name, "%s", name);
  snprintf(g_stream_name, sizeof g_stream_name, "%s input", name);
}

void rs_audio_fake_live_source(const char *name, const char *uid, void (*run)(int on, uint32_t rate)) {
  if (name && *name) set_name(name);
  if (uid && *uid) snprintf(g_uid, sizeof g_uid, "%s", uid);
  g_live_run = run;
}

void rs_audio_fake_live_away(void) { atomic_store(&g_away, 1); }

static int io_in_use(fake_io *io) {
  for (int i = 0; i < MAX_PROCS; i++)
    if (atomic_load(&io->procs[i].state)) return 1;
  return 0;
}

int rs_audio_fake_live_back(const char *name, const char *uid, int channels) {
  if (rs_audio_fake_channels() <= 0 || !g_live) return 0;
  if (channels < 1) channels = 1;
  if (channels > RS_AUDIO_FAKE_MAX_CHANNELS) channels = RS_AUDIO_FAKE_MAX_CHANNELS;
  pthread_mutex_lock(&g_io.mu);  // a function is registered under it
  if (io_in_use(&g_io)) {
    pthread_mutex_unlock(&g_io.mu);
    return 0;
  }
  set_name(name);
  snprintf(g_uid, sizeof g_uid, "%s", uid);
  for (int c = 0; c < channels; c++) g_src[c] = (rs_audio_fake_source){.kind = RS_AUDIO_FAKE_LIVE, .channel = c};
  atomic_store(&g_channels, channels);
  atomic_fetch_add(&g_swaps, 1);
  atomic_store(&g_away, 0);
  pthread_mutex_unlock(&g_io.mu);
  return 1;
}

uint32_t rs_audio_fake_live_swaps(void) { return atomic_load_explicit(&g_swaps, memory_order_relaxed); }

int rs_audio_fake_in_use(void) { return io_in_use(&g_io); }

void rs_audio_fake_live_write(const float *frames, uint32_t n, uint32_t channels) {
  enum { M = RS_AUDIO_FAKE_MAX_CHANNELS };
  uint64_t w = atomic_load_explicit(&g_live_w, memory_order_relaxed);
  uint32_t room = LIVE_FRAMES - (uint32_t)(w - atomic_load_explicit(&g_live_r, memory_order_acquire));
  if (n > atomic_load_explicit(&g_live_burst, memory_order_relaxed)) atomic_store(&g_live_burst, n);
  if (n > room) {
    atomic_fetch_add_explicit(&g_live_dropped, n - room, memory_order_relaxed);
    n = room;
  }
  uint32_t ch = channels < M ? channels : M;
  for (uint32_t i = 0; i < n; i++) {
    float *f = &g_ring[((w + i) & (LIVE_FRAMES - 1)) * M];
    for (uint32_t c = 0; c < M; c++) f[c] = c < ch ? frames[(size_t)i * channels + c] : 0;
  }
  atomic_store_explicit(&g_live_w, w + n, memory_order_release);
}

// The clock's side of the ring, from one start of the device to its stop.
typedef struct {
  int primed;                      // the ring has reached its fill since the start or since it ran dry
  double integral;                 // frames a second the capture's clock is ahead of the host's, as learned
  uint64_t sum;                    // the fill before each read, since the pace was set
  uint32_t reads, frames;          // reads and frames since then
  uint32_t lo, hi, log_frames;     // the fill's range, and frames, since the last log
  uint64_t log_sum, log_reads;
  uint32_t dry, skipped, dropped;  // since the last log
} live_state;

static void set_ratio(double r) {
  uint64_t bits;
  memcpy(&bits, &r, sizeof bits);
  atomic_store(&g_ratio_bits, bits);
}

// n frames of the capture into out (frames of RS_AUDIO_FAKE_MAX_CHANNELS samples), or silence while the ring fills.
// The ring is kept at a buffer of each and the margin: the clock reads faster or slower, by up to 0.5%, as the fill
// is above or below that (proportional and integral, set every LIVE_EVERY_S, settling in about half a minute).
static void live_read(float *out, uint32_t n, uint32_t rate, live_state *st) {
  enum { M = RS_AUDIO_FAKE_MAX_CHANNELS };
  uint64_t w = atomic_load_explicit(&g_live_w, memory_order_acquire), r = atomic_load(&g_live_r);
  uint32_t fill = (uint32_t)(w - r), burst = atomic_load_explicit(&g_live_burst, memory_order_relaxed);
  uint32_t target = n + burst / 2 + g_live_margin;
  if (fill > target + LIVE_FRAMES / 2) {  // held up (the app in the background, a stall): back to the fill
    st->skipped += fill - target;
    r = w - target;
    fill = target;
    st->sum = 0;  // and the pace from what it holds now: the fills before were the stall's
    st->reads = st->frames = 0;
  }
  if (!st->primed && fill >= target) {
    st->primed = 1;
  } else if (st->primed && fill < n) {
    st->primed = 0;
    st->dry++;
  }
  if (st->primed) {
    for (uint32_t i = 0; i < n; i++) memcpy(out + (size_t)i * M, &g_ring[((r + i) & (LIVE_FRAMES - 1)) * M], M * 4);
    atomic_store_explicit(&g_live_r, r + n, memory_order_release);
    st->sum += fill;
    st->reads++;
    st->log_sum += fill;
    st->log_reads++;
    if (fill < st->lo) st->lo = fill;
    if (fill > st->hi) st->hi = fill;
  } else {
    memset(out, 0, (size_t)n * M * sizeof *out);
    atomic_store_explicit(&g_live_r, r, memory_order_release);
  }
  st->frames += n;
  if (st->frames >= LIVE_EVERY_S * rate) {
    double dt = (double)st->frames / rate, most = 0.005 * rate, u = 0;
    if (st->reads) {
      double err = (double)st->sum / st->reads - target, p = 0.2 * err;
      // the integral learns the capture's clock against the host's; while the pace is at its limit and the error
      // would take it further (a hold-up's frames being read off) it waits, or it would keep the clock reading fast
      // once they are gone, and run the ring dry every few seconds until it had unlearned it
      if (fabs(p + st->integral) < most || (err > 0) != (p + st->integral > 0))
        st->integral = fmax(-most, fmin(most, st->integral + 0.02 * err * dt));
      u = fmax(-most, fmin(most, p + st->integral));
    }
    set_ratio(rate / (rate + u));
    st->sum = 0;
    st->reads = st->frames = 0;
  }
  st->log_frames += n;
  if (st->log_frames >= LIVE_LOG_S * rate && rs_audio_log_on()) {
    uint32_t dropped = atomic_exchange_explicit(&g_live_dropped, 0, memory_order_relaxed);
    if (st->log_reads)
      rs_audio_log("test input: live ring %u/%.0f/%u frames (least/mean/most) for %u, clock %+.0f ppm; ran dry %u, "
                   "skipped %u, dropped %u frames", st->lo, (double)st->log_sum / st->log_reads, st->hi, target,
                   (1.0 / ratio() - 1.0) * 1e6, st->dry, st->skipped, dropped);
    else
      rs_audio_log("test input: live ring: nothing from the capture in %d s (dropped %u frames)", LIVE_LOG_S, dropped);
    st->lo = UINT32_MAX;
    st->hi = st->log_frames = st->dry = st->skipped = 0;
    st->log_sum = st->log_reads = 0;
  }
}

// One buffer of every channel, interleaved, from the loops at the rate's index and the capture's frames (live); pos
// is each channel's place.
static void render(float *buf, uint32_t n, int ri, uint32_t *pos, int *last_ri, const float *live) {
  int ch = atomic_load_explicit(&g_channels, memory_order_relaxed);
  if (*last_ri != ri) {
    for (int c = 0; c < ch && *last_ri >= 0; c++)
      if (g_loop[c][*last_ri].n && g_loop[c][ri].n)
        pos[c] = (uint32_t)((uint64_t)pos[c] * g_loop[c][ri].n / g_loop[c][*last_ri].n) % g_loop[c][ri].n;
    *last_ri = ri;
  }
  for (int c = 0; c < ch; c++) {
    const rs_audio_fake_loop *l = &g_loop[c][ri];
    if (g_src[c].kind == RS_AUDIO_FAKE_LIVE) {
      for (uint32_t i = 0; i < n; i++) {
        float v = live[(size_t)i * RS_AUDIO_FAKE_MAX_CHANNELS + g_src[c].channel] * g_gain;
        buf[(size_t)i * ch + c] = v > 1 ? 1 : v < -1 ? -1 : v;
      }
      continue;
    }
    if (!l->s) {
      for (uint32_t i = 0; i < n; i++) buf[(size_t)i * ch + c] = 0;
      continue;
    }
    uint32_t p = pos[c];
    for (uint32_t i = 0; i < n; i++) {
      float v = l->s[p] * g_gain;
      buf[(size_t)i * ch + c] = v > 1 ? 1 : v < -1 ? -1 : v;
      if (++p >= l->n) p = 0;
    }
    pos[c] = p;
  }
}

// One buffer's wait on a device's clock: until the end of the next buffer's time. *base and *done are the clock's
// start and the frames since; frames, rate and r the buffer, rate and ratio they are counted at.
static uint64_t wait_buffer(uint64_t *base, uint64_t *done, uint32_t frames, uint32_t rate, double r) {
  uint64_t period = to_abs(frames * 1e9 / rate * r), due = *base + to_abs((*done + frames) * 1e9 / rate * r);
  uint64_t now = mach_absolute_time();
  if (now < due) {
    mach_wait_until(due);
  } else if (now - due > 4 * period) {  // held up (a sleep, a debugger): from now on
    *base = now - period;
    *done = 0;
    due = now;
  }
  return due;
}

// The started functions of a device called with a buffer in; ok 0 skips them.
static void call_procs(fake_io *io, AudioObjectID dev, AudioBufferList *in, double sample, uint32_t frames,
                       uint64_t due, uint64_t period, int ok) {
  AudioBufferList out = {0, {{0, 0, NULL}}};
  UInt32 flags = kAudioTimeStampSampleHostTimeValid | kAudioTimeStampRateScalarValid;
  AudioTimeStamp t_now = {.mSampleTime = sample + frames, .mHostTime = due, .mRateScalar = 1, .mFlags = flags};
  AudioTimeStamp t_in = {.mSampleTime = sample, .mHostTime = due - period, .mRateScalar = 1, .mFlags = flags};
  AudioTimeStamp t_out = t_now;
  os_unfair_lock_lock(&io->cycle);
  for (int i = 0; i < MAX_PROCS && ok; i++)
    if (atomic_load_explicit(&io->procs[i].state, memory_order_acquire) == 2)
      io->procs[i].proc(dev, &t_now, in, &t_in, &out, &t_out, io->procs[i].client);
  os_unfair_lock_unlock(&io->cycle);
}

static void *clock_main(void *arg) {
  (void)arg;
  pthread_setname_np("rs-audio test input");
  static float buf[RS_AUDIO_FAKE_MAX_FRAMES * RS_AUDIO_FAKE_MAX_CHANNELS];
  static float live[RS_AUDIO_FAKE_MAX_FRAMES * RS_AUDIO_FAKE_MAX_CHANNELS];
  live_state ls = {0};
  uint32_t pos[RS_AUDIO_FAKE_MAX_CHANNELS] = {0};
  int last_ri = -1;
  double sample = 0;
  for (;;) {
    pthread_mutex_lock(&g_io.mu);
    while (!atomic_load(&g_io.started)) pthread_cond_wait(&g_io.cv, &g_io.mu);
    uint32_t starts = atomic_load(&g_io.starts);
    int ch = rs_audio_fake_channels();  // another number only after a stop (rs_audio_fake_live_back)
    pthread_mutex_unlock(&g_io.mu);
    if (g_live) {  // what the capture holds from before is old
      memset(&ls, 0, sizeof ls);
      ls.lo = UINT32_MAX;
      atomic_store(&g_live_r, atomic_load(&g_live_w));
      atomic_store(&g_live_burst, 0);  // and its burst: one oversized buffer can't keep the latency up
      set_ratio(1.0);
    }
    uint32_t frames = 0, rate = 0;
    double r = 0;
    uint64_t base = mach_absolute_time(), done = 0;
    // live: a stop and start between two periods starts it afresh too (the ring's old frames go, above)
    while (atomic_load(&g_io.started) && (!g_live || atomic_load(&g_io.starts) == starts)) {
      uint32_t n = atomic_load(&g_frames), sr = atomic_load(&g_rate);
      double rn = ratio();
      if (n != frames || sr != rate || rn != r) {
        base += to_abs(done * 1e9 / (rate ? rate : sr) * (r ? r : rn));
        done = 0;
        if (n != frames || sr != rate) rs_audio_make_realtime(n, sr, "test input");
        frames = n;
        rate = sr;
        r = rn;
      }
      uint64_t period = to_abs(frames * 1e9 / rate * r), due = wait_buffer(&base, &done, frames, rate, r);
      if (g_live) live_read(live, frames, rate, &ls);
      render(buf, frames, rate_index(rate), pos, &last_ri, live);
      AudioBufferList in = {1, {{(UInt32)ch, frames * 4 * (UInt32)ch, buf}}};
      // not with the old channels: stopped, back with others and started within this period (rs_audio_fake_live_back)
      call_procs(&g_io, RS_AUDIO_FAKE_DEV, &in, sample, frames, due, period, ch == atomic_load(&g_channels));
      done += frames;
      sample += frames;
    }
  }
  return NULL;
}

// A cable's clock: the host's, at 48 kHz, one channel of its loop.
static void *cable_main(void *arg) {
  fake_cable *c = arg;
  int k = (int)(c - g_cables);
  char who[32];
  snprintf(who, sizeof who, "test cable %d", k + 1);
  pthread_setname_np(who);
  static float bufs[RS_AUDIO_FAKE_MAX_CABLES][RS_AUDIO_FAKE_MAX_FRAMES];
  float *buf = bufs[k];
  uint32_t pos = 0;
  double sample = 0;
  for (;;) {
    pthread_mutex_lock(&c->io.mu);
    while (!atomic_load(&c->io.started)) pthread_cond_wait(&c->io.cv, &c->io.mu);
    pthread_mutex_unlock(&c->io.mu);
    uint32_t frames = 0, rate = atomic_load(&c->rate);
    uint64_t base = mach_absolute_time(), done = 0;
    while (atomic_load(&c->io.started)) {
      uint32_t n = atomic_load(&c->frames);
      if (n != frames) {
        base += to_abs(done * 1e9 / rate);
        done = 0;
        rs_audio_make_realtime(n, rate, who);
        frames = n;
      }
      uint64_t period = to_abs(frames * 1e9 / rate), due = wait_buffer(&base, &done, frames, rate, 1.0);
      for (uint32_t i = 0; i < frames; i++) {
        float v = c->loop.s ? c->loop.s[pos] * g_gain : 0;
        buf[i] = v > 1 ? 1 : v < -1 ? -1 : v;
        if (c->loop.s && ++pos >= c->loop.n) pos = 0;
      }
      AudioBufferList in = {1, {{1, frames * 4, buf}}};
      call_procs(&c->io, RS_AUDIO_FAKE_CABLE_DEV(k), &in, sample, frames, due, period, 1);
      done += frames;
      sample += frames;
    }
  }
  return NULL;
}

// The table of the device dev is, NULL when it is none of ours.
static fake_io *io_of(AudioObjectID dev) {
  fake_cable *c = cable_of(dev);
  if (c) return dev == RS_AUDIO_FAKE_CABLE_DEV(c - g_cables) ? &c->io : NULL;
  return on_fake(dev) ? &g_io : NULL;
}

// The log's name of a device's table: the cables' are the first member of theirs.
static const char *who_of(fake_io *io) { return io == &g_io ? "test input" : ((fake_cable *)(void *)io)->who; }

static int on_clock(fake_io *io) { return io->thread_made && pthread_equal(pthread_self(), io->thread); }
static void cycle_lock(fake_io *io) {
  if (!on_clock(io)) os_unfair_lock_lock(&io->cycle);
}
static void cycle_unlock(fake_io *io) {
  if (!on_clock(io)) os_unfair_lock_unlock(&io->cycle);
}

static fake_proc *proc_of(fake_io *io, AudioDeviceIOProcID id) {
  for (int i = 0; i < MAX_PROCS; i++)
    if (atomic_load(&io->procs[i].state) && io->procs[i].id == id) return &io->procs[i];
  return NULL;
}

OSStatus rs_audio_hal_io_create(AudioObjectID dev, AudioDeviceIOProc proc, void *client, AudioDeviceIOProcID *out) {
  fake_io *io = io_of(dev);
  if (!io) return AudioDeviceCreateIOProcID(dev, proc, client, out);
  if (!proc || !out) return kAudioHardwareIllegalOperationError;
  pthread_mutex_lock(&io->mu);
  int k = -1;
  for (int i = 0; i < MAX_PROCS && k < 0; i++)
    if (!atomic_load(&io->procs[i].state)) k = i;
  if (k >= 0) {
    io->procs[k].proc = proc;
    io->procs[k].client = client;
    // the function itself, as the HAL gives it the first time; another registration of it gets an id of its own
    io->procs[k].id = proc_of(io, proc) ? (AudioDeviceIOProcID)(void *)&io->procs[k] : proc;
    *out = io->procs[k].id;
    atomic_store(&io->procs[k].state, 1);
  }
  pthread_mutex_unlock(&io->mu);
  if (k < 0) {
    rs_audio_log("%s: more than %d I/O functions", who_of(io), MAX_PROCS);
    return kAudioHardwareIllegalOperationError;
  }
  rs_audio_log("%s: I/O function %d registered", who_of(io), k);
  return noErr;
}

static OSStatus stop(fake_io *io, AudioDeviceIOProcID id) {
  fake_proc *p = proc_of(io, id);
  if (!p) return id ? kAudioHardwareIllegalOperationError : noErr;
  cycle_lock(io);  // when it returns, the function isn't running and won't be called again
  int was = atomic_exchange(&p->state, 1);
  cycle_unlock(io);
  if (was == 2) {
    if (atomic_fetch_sub(&io->started, 1) == 1 && io == &g_io && g_live && g_live_run) g_live_run(0, 0);
    rs_audio_log("%s: I/O function %d stopped", who_of(io), (int)(p - io->procs));
  }
  return noErr;
}

OSStatus rs_audio_hal_io_destroy(AudioObjectID dev, AudioDeviceIOProcID id) {
  fake_io *io = io_of(dev);
  if (!io) return AudioDeviceDestroyIOProcID(dev, id);
  int mine = on_clock(io);  // from its own function, as rs_audio_hal_stop
  if (!mine) pthread_mutex_lock(&io->mu);
  fake_proc *p = proc_of(io, id);
  if (p) {
    stop(io, id);
    atomic_store(&p->state, 0);
  }
  if (!mine) pthread_mutex_unlock(&io->mu);
  return p ? noErr : kAudioHardwareIllegalOperationError;
}

OSStatus rs_audio_hal_start(AudioObjectID dev, AudioDeviceIOProcID id) {
  fake_io *io = io_of(dev);
  if (!io) return AudioDeviceStart(dev, id);
  if (!id) return noErr;  // the device without a function of the caller's: nothing to do here
  fake_cable *c = cable_of(dev);
  pthread_mutex_lock(&io->mu);
  fake_proc *p = proc_of(io, id);
  OSStatus st = kAudioHardwareIllegalOperationError;
  if (p) {
    st = noErr;
    if (!io->thread_made) {
      pthread_t t;
      io->thread_made = !pthread_create(&io->thread, NULL, c ? cable_main : clock_main, c);
      if (io->thread_made && !c && !pthread_create(&t, NULL, ratio_main, NULL)) pthread_detach(t);
      if (!io->thread_made) st = kAudioHardwareUnspecifiedError;
    }
    if (!st && atomic_exchange(&p->state, 2) != 2) {
      // the capture's rate is the one at the start; the game sets it before it starts the device
      if (!atomic_fetch_add(&io->started, 1)) {
        atomic_fetch_add(&io->starts, 1);
        if (!c && g_live && g_live_run) g_live_run(1, atomic_load(&g_rate));
      }
      pthread_cond_broadcast(&io->cv);
      rs_audio_log("%s: I/O function %d started, %u frames at %u Hz", who_of(io), (int)(p - io->procs),
                   c ? atomic_load(&c->frames) : atomic_load(&g_frames), c ? atomic_load(&c->rate) : atomic_load(&g_rate));
    }
  }
  pthread_mutex_unlock(&io->mu);
  return st;
}

OSStatus rs_audio_hal_stop(AudioObjectID dev, AudioDeviceIOProcID id) {
  fake_io *io = io_of(dev);
  if (!io) return AudioDeviceStop(dev, id);
  if (on_clock(io)) return stop(io, id);  // from its own function: the table's lock may be held by a caller waiting
  pthread_mutex_lock(&io->mu);
  OSStatus st = stop(io, id);
  pthread_mutex_unlock(&io->mu);
  return st;
}
