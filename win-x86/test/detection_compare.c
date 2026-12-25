// Learn & Play's note detection on its own spectra and sums and on the native ones (win-x86/shims/win32_spectrum.c,
// win32_detect.c), in one process: two of the game's note detectors, one on each, fed the same guitar, and all they say
// of it compared. (spectra_compare.c holds the spectra themselves to each other and to the exact sums, detect_compare.c
// each of the sums.)
//
// First with the native spectra on both sides and the sums each its own: those do the same as the game's, so there all
// they say has to be the same to the last bit.
//
//   detection_compare IMAGE DLLS [RECORDING...]
//     IMAGE  the game's code image (lp_game.exe beside the program, build/image of an install)
//     DLLS   the folder with msvcr100.dll and msvcp100.dll
//     RECORDING  a WAV of a guitar, or of a bass with "bass" in its path, 48,000 a second, in 16 or 24 bits or floats:
//            its first three minutes, after the made-up ones: as it is, and cut by digital silences
//   env DETECTION_SHOW=1: the answers that differ; DETECTION_SEED=N: another made-up guitar
//
// Built by engine_compare.sh beside this file. The made-up guitar is plucked strings (Karplus and Strong's): every
// fret of every string, chords, bends, palm mutes, noise and silence.
#include <math.h>
#include <stddef.h>
#include <time.h>

#include "lp_game_code.h"

extern w32_native w32_native_spectrum, w32_native_detect;
static int g_exact;  // the same spectra on both sides
static void as(int native) {
  w32_native_detect.mode = native ? W32_NATIVE : W32_GAMES_OWN;
  w32_native_spectrum.mode = native || g_exact ? W32_NATIVE : W32_GAMES_OWN;
}

static uint64_t rng = 0x243f6a8885a308d3ull;
static float noise(void) {  // -1 to 1
  rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
  return (float)((double)(int64_t)rng / 9223372036854775808.0);
}

// A call of the game's with arguments in registers too, as its compiler has them between functions of its own
typedef struct {
  uint32_t eax, ecx, edx, esi, edi;
} regs;
static uint32_t call(uint32_t fn, regs r, const uint32_t *a, int n) {
  C->r[0] = r.eax, C->r[6] = r.esi, C->r[7] = r.edi;
  return rc32_call(C, fn, a, n, r.ecx, r.edx, 0);
}
#define CALL(fn, r, ...) call(fn, r, (uint32_t[]){__VA_ARGS__}, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4))
#define R(...) ((regs){__VA_ARGS__})

static double cpu(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// --- the detectors -------------------------------------------------------------------------------------------------
#define RATE 48000
#define HOP 512
#define SERVICE 0x1ee057cu  // detection_service: its detectors at +0x10, by the input, of 0 and of 2
#define SERVICE_HOLDER 0x1ee0bfcu
#define TONE_CONTEXT 0x1ee14ccu
#define BINDING 0x1ed87b0u  // input_binding: the input of each slot of the sound input
#define SOUND_IN 0x1f0c2d8u  // the game's sound input, made when first asked for
#define SOUND_IN_MADE 0x1f0f4f0u
#define SAID 0x5e8u  // in a detection: what it says of the last block
#define SAID_WORDS (0x7d0 / 4)
static uint32_t g_detector[2], g_vector, g_samples;
static double g_time;

static uint64_t rate(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, (void)a, RATE; }
static uint64_t none(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, (void)a, 0; }
static const w32_slot k_sound_in[] = {
    {"0", 0, 0, none},  {"1", 0, 0, none},  {"2", 0, 0, none},    {"3", 0, 0, none},    {"4", 0, 0, none},
    {"5", 0, 0, none},  {"6", 0, 0, none},  {"7", 0, 0, none},    {"8", 0, 0, none},    {"9", 0, 0, none},
    {"10", 0, 0, none}, {"11", 0, 0, none}, {"rate", 1, 0, rate}, {"feed", 2, 0, none},
};
static uint32_t detector(int input, int how) {  // how: 1 a guitar, 2 a bass
  uint32_t d = galloc(0xc0);
  CALL(0x106b740, R(.eax = d), (uint32_t)input);  // detector_init
  w32_wr32(d + 0x64, (uint32_t)how);
  // What detector_tune makes, blocks of 4,096, one every 512 samples, and has begin
  CALL(0x106baf0, R(0), d);
  call(0x105dd30, R(.ecx = w32_rd32(d + 4)), NULL, 0);
  call(0x13f4530, R(.eax = w32_rd32(d + 0xc)), NULL, 0);
  return d;
}
static void detectors(int how) {
  static int begun;
  if (!begun++) {
    *(uint8_t *)RC32_H(SOUND_IN_MADE) |= 1;
    w32_wr32(SOUND_IN, w32_vtable(k_sound_in, SLOTS(k_sound_in), W32_THISCALL, 0));
    w32_wr32(SERVICE, galloc(0x40)), w32_wr32(SERVICE_HOLDER, galloc(0x400));
    // (a context with no profile in it, and by way of four objects no settings of the song's)
    uint32_t o = TONE_CONTEXT;
    static const uint32_t k_way[] = {0, 0x14, 0x10, 0, 0x14};
    for (int k = 0; k < SLOTS(k_way); k++) w32_wr32(o + k_way[k], galloc(0x40)), o = w32_rd32(o + k_way[k]);
    w32_wr32(BINDING, 0), w32_wr32(BINDING + 4, 2);
    g_samples = galloc(HOP * 4), g_vector = galloc(20);
    w32_wr32(g_vector + 4, g_samples), w32_wr32(g_vector + 8, HOP);
  }
  g_time = 0;
  for (int s = 0; s < 2; s++)
    as(s), g_detector[s] = detector(2 * s, how), w32_wr32(w32_rd32(SERVICE) + 0x10 + 4 * (uint32_t)s, g_detector[s]);
}
static void put_float(uint32_t g, double x) {
  float f = (float)x;
  memcpy(RC32_H(g), &f, 4);
}
static double took[2];
static double g_nudge;  // the second one's samples off by this much of themselves, for the control
static void feed(const float *samples) {
  float x[HOP];
  g_time += (double)HOP / RATE;
  put_float(w32_rd32(SERVICE_HOLDER) + 0xd8, g_time);  // the song's place
  for (int s = 0; s < 2; s++) {
    for (int i = 0; i < HOP; i++) x[i] = s ? (float)(samples[i] * (1 + g_nudge * noise())) : samples[i];
    memcpy(RC32_H(g_samples), x, sizeof x);
    as(g_nudge ? 0 : s);
    memcpy(RC32_H(g_detector[s] + 0x30), &g_time, 8), memcpy(RC32_H(g_detector[s] + 0x38), &g_time, 8);
    // (it makes its answer on the stack and leaves some of it unwritten: so the same lies there for both)
    memset(RC32_H((uint32_t)C->r[4] - 0x8000), 0, 0x8000);
    double t = cpu();
    CALL(0x106beb0, R(.esi = g_detector[s]), g_vector);
    took[s] += cpu() - t;
  }
}

// What the two said of the block: numbers, which may be a rounding apart, and answers, the notes found and the marks
// set, which have to be the same. The notes are lists, the strongest first, so where two are as strong as each other
// to four digits their order is a matter of rounding: a tie.
static uint64_t blocks, sounding, notes_apart, ties, answers_apart, asked, yes, judged_apart, bits_apart;
static double most_apart;
static const struct {
  int at, n;
} k_lists[] = {{0x0c, 1}, {0x14, 1}, {0x1c, 20}, {0xc0, 20}, {0x164, 10}, {0x5bc, 10}, {0x610, 10}};
#define TIED 1e-3
static float number(uint32_t w) {
  float f;
  return memcpy(&f, &w, 4), f;
}
static double apart(uint32_t a, uint32_t b) {
  const double x = number(a), y = number(b);
  return fabs(x - y) / fmax(1, fmax(fabs(x), fabs(y)));
}
static int is_number(uint32_t w) {  // (an answer is a small whole number or -1, none of these)
  return !w || (isfinite(number(w)) && fabsf(number(w)) > 1e-20f);
}
// Is a's note k in b's list, as strong there, or as strong as the last of it?
static int tied(const uint32_t *a, const uint32_t *b, int list, int k) {
  const int at = k_lists[list].at / 4, n = k_lists[list].n;
  for (int i = 0; i < n; i++)
    if (b[at + 2 * i] == a[at + 2 * k]) return apart(b[at + 2 * i + 1], a[at + 2 * k + 1]) < TIED;
  return apart(b[at + 2 * n - 1], a[at + 2 * k + 1]) < TIED;
}
static void said_compare(void) {
  uint32_t a[SAID_WORDS], b[SAID_WORDS];
  uint8_t in_list[SAID_WORDS] = {0};
  memcpy(a, RC32_H(w32_rd32(g_detector[0] + 4) + SAID), sizeof a),
      memcpy(b, RC32_H(w32_rd32(g_detector[1] + 4) + SAID), sizeof b);
  blocks++, sounding += (int32_t)a[3] > 0;
  for (int k = 0; g_exact && k < SAID_WORDS; k++)
    if (a[k] != b[k] && !(isnan(number(a[k])) && isnan(number(b[k])))) {
      bits_apart++;
      if (getenv("DETECTION_SHOW"))
        printf("block %llu, word 0x%x: %08x (%g), %08x (%g)\n", (unsigned long long)blocks, 4 * k, a[k], number(a[k]),
               b[k], number(b[k]));
    }
  for (int l = 0; l < SLOTS(k_lists); l++)
    for (int k = 0; k < k_lists[l].n; k++) {
      const int at = k_lists[l].at / 4 + 2 * k;
      in_list[at] = 1;
      if (a[at] == b[at]) continue;
      in_list[at + 1] = 1;  // (another note's strength)
      if (k_lists[l].n == 1) notes_apart++;  // the note itself
      if (tied(a, b, l, k) && tied(b, a, l, k)) ties++;
      else {
        answers_apart++;
        if (getenv("DETECTION_SHOW"))
          printf("block %llu, list 0x%x, place %d: note %d (%g), %d (%g)\n", (unsigned long long)blocks, k_lists[l].at,
                 k, (int)a[at], number(a[at + 1]), (int)b[at], number(b[at + 1]));
      }
    }
  for (int k = 0; k < SAID_WORDS; k++) {
    if (a[k] == b[k] || in_list[k]) continue;
    const double d = is_number(a[k]) && is_number(b[k]) ? apart(a[k], b[k]) : 1;
    if (d < 0.01) most_apart = fmax(most_apart, d);
    else {
      answers_apart++;
      if (getenv("DETECTION_SHOW"))
        printf("block %llu, word 0x%x: %08x (%g), %08x (%g)\n", (unsigned long long)blocks, 4 * k, a[k], number(a[k]),
               b[k], number(b[k]));
    }
  }
}

// The game's judge of a note (what 0x13371a0 keeps for each note of a song as it comes by): the note, its place in time
// and how far off it may be played, begun once (0x1339510) and asked after every block (0x1339530)
enum { PLAIN = 0x800000, TREMOLO = 0x10, HARMONIC = 0x20, PALM = 0x40, SLAP = 0x80, HAMMER = 0x200 };
enum { BEND = 0x1000, SUSTAIN = 0x2000, DEAD = 0x20000, CHORD = 0x2 };
typedef struct {
  uint32_t at[2], note, chord;
  int midi;
} judge;
static const int k_open[2][6] = {{40, 45, 50, 55, 59, 64}, {28, 33, 38, 43, 47, 52}};
static judge judge_new(int how, uint32_t marks, int string, int fret, const int *chord) {
  judge j = {.note = galloc(0x200), .midi = k_open[how == 2][string] + fret};
  w32_wr32(j.note, marks), put_float(j.note + 0xc, g_time);
  *(uint8_t *)RC32_H(j.note + 0x10) = (uint8_t)string, *(uint8_t *)RC32_H(j.note + 0x11) = (uint8_t)fret;
  *(uint8_t *)RC32_H(j.note + 0x2e) = *(uint8_t *)RC32_H(j.note + 0x2f) = 0xff;
  if (marks & (SUSTAIN | BEND | TREMOLO)) put_float(j.note + 0x3c, 0.6);
  if (marks & BEND) {
    put_float(j.note + 0x40, 1);
    w32_wr32(j.note + 0x1c4, 2);
    put_float(j.note + 0x44, g_time), put_float(j.note + 0x50, g_time + 0.3), put_float(j.note + 0x54, 1);
  }
  if (chord) {
    j.chord = galloc(0x48);
    for (int k = 0; k < 6; k++) {
      *(uint8_t *)RC32_H(j.chord + 4 + (uint32_t)k) = chord[k] < 0 ? 0xff : (uint8_t)chord[k];
      *(uint8_t *)RC32_H(j.chord + 0xa + (uint32_t)k) = 0xff;
      w32_wr32(j.chord + 0x10 + 4 * (uint32_t)k,
               chord[k] < 0 ? 0xffffffffu : (uint32_t)(k_open[how == 2][k] + chord[k]));
    }
  }
  for (int s = 0; s < 2; s++) {
    uint32_t g = j.at[s] = galloc(0x2c);
    w32_wr32(g, (uint32_t)j.midi), put_float(g + 4, g_time), put_float(g + 8, -0.1), put_float(g + 0xc, 0.15),
        w32_wr32(g + 0x10, 0xffffffffu);
    w32_wr32(g + 0x14, 2 * (uint32_t)s), w32_wr32(g + 0x18, j.note), w32_wr32(g + 0x1c, j.chord),
        w32_wr32(g + 0x24, (uint32_t)how);
    as(g_nudge ? 0 : s);
    if (marks & (SUSTAIN | BEND | TREMOLO) && !chord) {
      call(0x1339510, R(.esi = g), NULL, 0);
      const uint32_t matcher = w32_rd32(g_detector[s] + 0xc), id = w32_rd32(g + 0x10),
                     at = id < 100 ? w32_rd32(matcher + 0x4bfa8 + 4 * id) : 100;
      // (what the song's settings say: how far off)
      if (at < 100) put_float(matcher + at * 0xc28 + 8 + 0x14, 0.15), put_float(matcher + at * 0xc28 + 8 + 0x18, 0.1);
    }
  }
  return j;
}
static void judge_ask(const judge *j) {
  int said[2];
  for (int s = 0; s < 2; s++) {
    as(g_nudge ? 0 : s);
    w32_wr32(j->at[s], (uint32_t)j->midi);  // (an open string's is moved by the capo)
    said[s] = call(0x1339530, R(.esi = j->at[s]), NULL, 0) & 0xff;
  }
  asked++, yes += said[0] != 0;
  if (said[0] != said[1]) {
    judged_apart++;
    if (judged_apart <= 20 && getenv("DETECTION_SHOW"))
      printf("block %llu, note %d marks %x: %d, %d\n", (unsigned long long)blocks, j->midi, w32_rd32(j->note), said[0],
             said[1]);
  }
}
static void judge_end(judge *j) {
  for (int s = 0; s < 2; s++)
    as(g_nudge ? 0 : s), call(0x13394d0, R(.esi = j->at[s]), NULL, 0), w32_gfree(j->at[s], 0x2c);
  w32_gfree(j->note, 0x200);
  if (j->chord) w32_gfree(j->chord, 0x48);
}

// --- a guitar ------------------------------------------------------------------------------------------------------
#define STRINGS 6
typedef struct {
  float line[8192];
  int length, at;
  double loss, level, step, pos;  // step: how fast the line is read, 1 at its own pitch
} string;
static string g_string[STRINGS];
static void pluck(string *s, double midi, double level, double loss) {
  const double period = RATE / (440 * pow(2, (midi - 69) / 12));
  s->length = (int)(period - 0.5), s->at = 0, s->loss = loss, s->level = level, s->pos = 0;
  s->step = s->length / (period - 0.5);
  const int pick = s->length / 7 + 1;  // near the bridge
  float white[8192];
  for (int i = 0; i < s->length; i++) white[i] = noise();
  for (int i = 0; i < s->length; i++) s->line[i] = 0.5f * (white[i] - white[(i + s->length - pick) % s->length]);
}
static float string_next(string *s, double bend) {  // bend: in half tones
  if (!s->length || s->level <= 0) return 0;
  s->pos += s->step * pow(2, bend / 12);
  while (s->pos >= 1) {
    const int next = s->at + 1 < s->length ? s->at + 1 : 0;
    s->line[s->at] = (float)(s->loss * 0.5) * (s->line[s->at] + s->line[next]);
    s->at = next, s->pos -= 1;
  }
  const int next = s->at + 1 < s->length ? s->at + 1 : 0;
  return (float)(s->level * (s->line[s->at] * (1 - s->pos) + s->line[next] * s->pos));
}
// SECONDS of the strings as they ring, with a bend that comes in over 0.3 s, a hum, a hiss, and the judges asked
static void ring(double seconds, double bend, double hum, double hiss, judge *j, int judges) {
  static double hum_at;
  float block[HOP];
  for (int b = 0; b < (int)(seconds * RATE / HOP); b++) {
    for (int i = 0; i < HOP; i++) {
      const double t = (b * HOP + i) / (double)RATE;
      double x = hiss * noise() + hum * sin(hum_at += 2 * M_PI * 50 / RATE);
      for (int k = 0; k < STRINGS; k++) x += string_next(&g_string[k], bend * fmin(1, t / 0.3));
      block[i] = (float)fmax(-1, fmin(1, x));
    }
    feed(block), said_compare();
    for (int k = 0; k < judges; k++) judge_ask(&j[k]);
  }
}
static void quiet(void) {
  for (int k = 0; k < STRINGS; k++) g_string[k].level = 0;
}
static void counts_begin(void) {
  blocks = sounding = notes_apart = ties = answers_apart = asked = yes = judged_apart = bits_apart = 0;
  most_apart = took[0] = took[1] = 0;
}
static void counts_say(const char *what, int cut) {
#define N(x) (unsigned long long)(x)
  printf(
      "%s, %.0f s: %llu blocks, a note in %llu, another note in %llu; the game's judge asked %llu times, yes %llu, "
      "another answer %llu; in the lists of "
      "weaker notes %llu another, %llu ties the other way round; the numbers at most %.1e apart; CPU time a block %.0f "
      "us, %.0f\n",
      what, (double)blocks * HOP / RATE, N(blocks), N(sounding), N(notes_apart), N(asked), N(yes), N(judged_apart),
      N(answers_apart), N(ties), most_apart, took[0] / (double)blocks * 1e6, took[1] / (double)blocks * 1e6);
  if (g_nudge) return;
  if (g_exact) {
    CHECK(!bits_apart && !judged_apart, "%s: %llu words of the answers another, on the same spectra", what,
          N(bits_apart));
    return;
  }
  // Where the last of a sound goes over into digital silence the notes found are weak ones, and which it is may hang on
  // a rounding, and now and then the judge's answer with it, as in the control.
  CHECK(judged_apart * 3000 <= (cut ? asked : 0), "%s: another judgement", what);
  CHECK(notes_apart * 1000 <= (cut ? blocks : 0), "%s: another note", what);
  CHECK(answers_apart * (cut ? 10 : 50) <= blocks, "%s: more than a rounding's difference in the weaker notes", what);
}

static void guitar(int how) {
  detectors(how);
  quiet();
  ring(0.3, 0, 0, 1e-5, NULL, 0);
  const int strings = how == 2 ? 4 : 6;
  for (int string = 0; string < strings; string++)
    for (int fret = 0; fret <= 22; fret++) {
      static const uint32_t k_marks[] = {PLAIN,
                                         PLAIN | SUSTAIN,
                                         PLAIN | PALM,
                                         PLAIN | HAMMER,
                                         PLAIN | HARMONIC,
                                         PLAIN | TREMOLO | SUSTAIN,
                                         PLAIN | BEND | SUSTAIN,
                                         PLAIN | SLAP,
                                         PLAIN | DEAD};
      const int kind = (string * 23 + fret) % 9;  // the note played in the way the song asks for, or not
      judge j[14];
      int n = 0;
      for (int k = 0; k < SLOTS(k_marks); k++) j[n++] = judge_new(how, k_marks[k], string, fret, NULL);
      for (int off = -2; off <= 2; off++)
        if (off && fret + off >= 0) j[n++] = judge_new(how, PLAIN, string, fret + off, NULL);
      if (kind != 3) quiet();
      const double detune = 0.08 * noise(), level = 0.05 + 0.3 * fabs(noise());
      if (kind == 8) {
        for (int k = 0; k < 6; k++) ring(0.05, 0, 0.002, k % 2 ? 1e-4 : 0.05, j, n);  // a dead string: bursts
      } else {
        pluck(&g_string[string], k_open[how == 2][string] + fret + detune, level, kind == 2 ? 0.95 : 0.998);
        for (int k = 0; k < (kind == 5 ? 6 : 1); k++) {
          if (k) pluck(&g_string[string], k_open[how == 2][string] + fret + detune, level, 0.998);
          ring(kind == 5 ? 0.08 : 0.4, kind == 6 ? 1 : 0, kind == 7 ? 0.01 : 0.0005, 1e-4, j, n);
        }
      }
      for (int k = 0; k < n; k++) judge_end(&j[k]);
    }
  if (how == 2) return;
  static const int k_chords[][6] = {{0, 2, 2, 1, 0, 0},    {0, 2, 2, 0, 0, 0},    {-1, 0, 2, 2, 2, 0},
                                    {-1, 0, 2, 2, 1, 0},   {-1, -1, 0, 2, 3, 2},  {-1, -1, 0, 2, 3, 1},
                                    {3, 2, 0, 0, 0, 3},    {-1, 3, 2, 0, 1, 0},   {1, 3, 3, 2, 1, 1},
                                    {5, 7, 7, -1, -1, -1}, {-1, 7, 9, 9, -1, -1}, {8, 10, 10, 9, 8, 8}};
  for (int c = 0; c < 2 * SLOTS(k_chords); c++) {
    const int *played = k_chords[c % SLOTS(k_chords)];
    judge j[4];
    for (int k = 0; k < 4; k++)
      j[k] = judge_new(how, CHORD | (k & 1 ? SUSTAIN : 0), 0, 0, k_chords[(c + (k >> 1)) % SLOTS(k_chords)]);
    quiet();
    for (int k = 0; k < 6; k++)
      if (played[k] >= 0)
        pluck(&g_string[k], k_open[0][k] + played[k] + 0.05 * noise(), 0.08 + 0.1 * fabs(noise()),
              c >= SLOTS(k_chords) ? 0.96 : 0.998);
    ring(0.8, 0, 0.0005, 1e-4, j, 4);
    for (int k = 0; k < 4; k++) judge_end(&j[k]);
  }
  quiet();
  ring(1, 0, 0.02, 1e-3, NULL, 0);  // a hum, then silence
  ring(1, 0, 0, 0, NULL, 0);
}

// --- a recording ---------------------------------------------------------------------------------------------------
static uint32_t le32(const uint8_t *p) {
  return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static float *wav(const char *path, size_t *frames) {  // the mean of its channels
  FILE *f = fopen(path, "rb");
  uint8_t h[12], c[8], fmt[40] = {0};
  float *out = NULL;
  if (!f || fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
    return fprintf(stderr, "%s: no WAV\n", path), NULL;
  while (!out && fread(c, 1, 8, f) == 8) {
    uint32_t n = le32(c + 4);
    if (!memcmp(c, "fmt ", 4) && n >= 16) {
      const uint32_t k = n < sizeof fmt ? n : sizeof fmt;
      if (fread(fmt, 1, k, f) != k || fseek(f, (long)(n - k + (n & 1)), SEEK_CUR)) break;
    } else if (!memcmp(c, "data", 4)) {
      const int channels = fmt[2], bits = fmt[14], kind = fmt[0] == 0xfe ? fmt[24] : fmt[0], size = bits / 8;
      if (!channels || !((kind == 1 && (bits == 16 || bits == 24)) || (kind == 3 && bits == 32)) ||
          le32(fmt + 4) != RATE) {
        fprintf(stderr, "%s: not 48,000 a second in 16 or 24 bits or floats\n", path);
        break;
      }
      size_t most = (size_t)RATE * 180;
      *frames = n / (uint32_t)(channels * size) < most ? n / (uint32_t)(channels * size) : most;
      uint8_t *raw = malloc(*frames * (size_t)(channels * size));
      *frames = fread(raw, (size_t)(channels * size), *frames, f);
      out = malloc((*frames + 1) * sizeof *out);
      for (size_t i = 0; i < *frames; i++) {
        double sum = 0;
        for (int k = 0; k < channels; k++) {
          const uint8_t *p = raw + (i * (size_t)channels + (size_t)k) * (size_t)size;
          float v;
          if (bits == 16) sum += (int16_t)(p[0] | p[1] << 8) / 32768.0;
          else if (bits == 24)
            sum += (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) / 2147483648.0;
          else memcpy(&v, p, 4), sum += v;
        }
        out[i] = (float)(sum / channels);
      }
      free(raw);
    } else if (fseek(f, (long)(n + (n & 1)), SEEK_CUR)) {
      break;
    }
  }
  fclose(f);
  return out;
}
// A recording cut by digital silences, as a noise gate or a muted cable gives them: 1 to 4 seconds, then up to 2 of none
static float *cut_by_silences(float *x, size_t *frames) {
  float *out = calloc(2 * *frames + 1, sizeof *out);
  size_t to = 0;
  for (size_t at = 0; at < *frames;) {
    size_t n = (size_t)(RATE * (2.5 + 1.5 * noise()));
    if (n > *frames - at) n = *frames - at;
    if (to + n > 2 * *frames) break;
    memcpy(out + to, x + at, n * sizeof *x);
    at += n, to += n + (size_t)(RATE * (1.1 + 0.9 * noise()));
  }
  free(x);
  *frames = to < 2 * *frames ? to : 2 * *frames;
  return out;
}
static void recording(const char *path, int how, int cut) {
  size_t frames = 0;
  float *x = wav(path, &frames);
  CHECK(x && frames > RATE, "%s: not read", path);
  if (!x) return;
  if (cut) x = cut_by_silences(x, &frames);
  detectors(how);
  // a second at a time, asked about every note of the neck
  for (size_t at = 0; at + HOP * 94 <= frames; at += HOP * 94) {
    judge j[60];
    int n = 0;
    for (int string = 0; string < (how == 2 ? 4 : 6); string++)
      for (int fret = string ? 5 : 0; fret <= (string == 5 ? 20 : 4) + (string ? 5 : 0); fret++)
        if (n < SLOTS(j)) j[n++] = judge_new(how, fret % 4 == 3 ? PLAIN | SUSTAIN : PLAIN, string, fret, NULL);
    for (int b = 0; b < 94; b++) {
      feed(x + at + (size_t)b * HOP), said_compare();
      if (b % 4 == 3)
        for (int k = 0; k < n; k++) {
          for (int s = 0; s < 2; s++) put_float(j[k].at[s] + 4, g_time - 0.1);
          judge_ask(&j[k]);
        }
    }
    for (int k = 0; k < n; k++) judge_end(&j[k]);
  }
  free(x);
}

static int g_recordings;
static char **g_recording;
static void run(void) {
  const char *seed = getenv("DETECTION_SEED");
  if (seed) rng += strtoull(seed, NULL, 0) * 0xbf58476d1ce4e5b9ull;
  static const char *const k_pass[] = {", on the same spectra", "", ", the control"};
  for (int pass = 0; pass < 3; pass++) {
    // the control: the game's own twice, the second given samples a float's last digit or so apart
    g_exact = pass == 0, g_nudge = pass == 2 ? 0x1p-23 : 0;
    for (int how = 1; how <= 2; how++) {
      counts_begin(), guitar(how);
      char what[80];
      snprintf(what, sizeof what, "%s%s", how == 1 ? "a made-up guitar" : "a made-up bass", k_pass[pass]);
      counts_say(what, 0);
    }
    for (int k = 0; k < 2 * g_recordings; k++) {
      const char *path = g_recording[k / 2];
      counts_begin(), recording(path, strstr(path, "bass") ? 2 : 1, k & 1);
      char what[80];
      snprintf(what, sizeof what, "recording %d%s%s", k / 2 + 1, k & 1 ? ", cut by silences" : "", k_pass[pass]);
      counts_say(what, k & 1);
    }
  }
}
int main(int argc, char **argv) {
  g_recordings = argc > 3 ? argc - 3 : 0, g_recording = argv + 3;
  return start(argc, argv, run);
}
