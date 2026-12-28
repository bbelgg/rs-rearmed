// Override module `detect`: the note detection's own sums, native, on Linux (busy.h has the switch, RS_NATIVE_DETECT,
// as Learn & Play's is LP_NATIVE_DETECT): what the game makes of a block of the guitar's sound and its spectra (these
// are loops_glue.c's). They decide whether a player's notes count, so nothing here is nearly the same: every number is
// the game's to the last bit, but for which NaN a NaN is, and every one of them is left where the game leaves it. Learn
// & Play's are win-x86/shims/win32_detect.c, which does its sums as the x87 did; here every step is a float, as the Mac
// game has them, four at a time where it goes over a whole spectrum.
//
// Two of Learn & Play's are among the loops: what is left of each note (note_levels) and how long one has been there
// (note_repeats). The ring that carries the guitar's sound to the detection and the search for the highest place of a
// stretch of the spectrum stand in line in the Mac game, each in functions with other work; detection_pitch has the
// latter where most of its time goes.
//
// check asks both and compares; the game's own answers count.
//
// Memory order: one thread, the detection's, has the detector. The time of its settings is another thread's: it is read
// once here and there, as the game does.
#include <math.h>
#include <stdlib.h>

#include "busy_at.h"
#include "rc_ov.h"

static busy_part part = {"RS_NATIVE_DETECT", "the note detection's sums", -1};

// --- four at a time -------------------------------------------------------------------------------------------------
typedef float v4 __attribute__((vector_size(16)));
typedef int32_t m4 __attribute__((vector_size(16)));
static inline v4 load4(const float *p) {
  v4 v;
  return memcpy(&v, p, 16), v;
}
static inline v4 all4(float x) { return (v4){x, x, x, x}; }
static inline v4 pick(m4 which, v4 a, v4 b) { return (v4)((which & (m4)a) | (~which & (m4)b)); }
static inline v4 size4(v4 a) { return (v4)((m4)a & (m4){INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX}); }
#if defined(__SSE2__)
#include <emmintrin.h>
static inline v4 roots(v4 a) { return (v4)_mm_sqrt_ps((__m128)a); }
#else
#include <arm_neon.h>
static inline v4 roots(v4 a) { return (v4)vsqrtq_f32((float32x4_t)a); }
#endif

// --- the angle of a point -------------------------------------------------------------------------------------------
// atan2 as the game has it: the quotient of the smaller by the larger, a polynomial of the ninth power, and the quarter
// the point is in. A quotient that comes out as 0 is answered by the signs alone
#define PI 0x1.921fb6p+1f
#define HALF_PI 0x1.921fb6p+0f
#define TURN 0x1.921fb6p+2f
static inline v4 angles(v4 y, v4 x) {
  const v4 none = all4(0), pi = all4(PI), quarter = all4(HALF_PI);
  const m4 steep = size4(y) > size4(x);
  const v4 r = pick(steep, x, y) / pick(steep, y, x), q = r * r;
  v4 t = q * all4(0x1.555cbep-6f) - all4(0x1.5cb46cp-4f);
  t = t * q + all4(0x1.70edc4p-3f);
  t = t * q - all4(0x1.523a08p-2f);
  t = (t * q + all4(0x1.ffee7p-1f)) * r;
  t = pick(steep, pick(r > none, quarter, -quarter) - t, t);
  const m4 below = x < none;
  t = pick((none > y) & below, t - pi, t);
  t = pick((y > none) & below, t + pi, t);
  t = pick(steep & ~((r > none) | (r < none)), pick(y > none, quarter, -quarter), t);
  t = pick(~steep & (r == none), pick(x > none, none, pi), t);
  return pick((y == none) & (x == none), none, t);
}
static inline float first_of(const rc_ctx *c, int n) { return rc_f32((uint32_t)c->x[n][0]); }
// The answer in xmm0, or with check the game's own, held to it
#define ANSWER(name, c, what, x)                                                                     \
  do {                                                                                               \
    const float mine_ = (x);                                                                         \
    busy_leave();                                                                                    \
    if (m_ == BUSY_BOTH) {                                                                           \
      BUSY_GAMES(name, c);                                                                           \
      const float own_ = first_of(c, 0);                                                             \
      busy_checked(&part, what, same_bits_or_nan(&mine_, &own_, 1));                                 \
      return;                                                                                        \
    }                                                                                                \
    ov_ret_f32(c, mine_);                                                                            \
  } while (0)
#define UNLESS_OFF(name, c)                 \
  const int m_ = busy_mode(&part);          \
  if (m_ == BUSY_OWN) {                    \
    BUSY_GAMES(name, c);                    \
    return;                                 \
  }                                         \
  busy_enter()
// (y, x)
void RC_FN(detection_angle)(rc_ctx *c) {
  UNLESS_OFF(detection_angle, c);
  ANSWER(detection_angle, c, "an angle", angles(all4(first_of(c, 0)), all4(first_of(c, 1)))[0]);
}

// --- how strong each pitch is ---------------------------------------------------------------------------------------
// The second spectrum (dsp_spectrum's) has the pitches by their periods. A half tone's period falls between two of its
// places, and a curve through the four around it gives the value there
typedef struct { float first, second, third; } curve;
static inline curve curve_of(float a, float b, float c, float d) {
  curve v;
  v.first = d / 3 + (b * 3 + -11.0f * a / 6 - c * 3 * 0.5f);
  v.second = -5.0f * b * 0.5f + a + (c + c) - d * 0.5f;
  v.third = d / 6 + (b * 0.5f - a / 6 - c * 0.5f);
  return v;
}
static inline float between(const float p[4], float t) {
  const curve v = curve_of(p[0], p[1], p[2], p[3]);
  return v.second * t * t + (v.first * t + p[0]) + v.third * t * t * t;
}
// (four places, how far from the first to the next)
void RC_FN(detection_between)(rc_ctx *c) {
  UNLESS_OFF(detection_between, c);
  const float p[4] = {first_of(c, 0), first_of(c, 1), first_of(c, 2), first_of(c, 3)};
  ANSWER(detection_between, c, "a value between places", between(p, first_of(c, 4)));
}

// The detector, as far as this file goes. A row is {.., +8 where its floats are, +0x10 how many, ..}, 0x20 long
enum { ROW_AT = 8, ROW_COUNT = 0x10, ROW = 0x20 };
enum {
  D_NEW = 0x414,       // how many samples of a block are new, a power of two
  D_SPECTRA = 0x418,   // what makes the spectra
  D_SOUND = 0x420,     // rows: the block's sound,
  D_RE = 0x440,        //   a spectrum,
  D_IM = 0x460,
  D_SIZES = 0x480,     //   how large each of its places is, now and before (the two change places every block),
  D_SIZES_1 = 0x4a0,
  D_ANGLES = 0x4c0,    //   its angle, now and the last two times (these go round),
  D_ANGLES_1 = 0x4e0,
  D_ANGLES_2 = 0x500,
  D_LAST = 0x520,      //   the last block's sizes and angles, which the next are held against,
  D_LAST_ANGLES = 0x540,
  D_FORE = 0x560,      //   the size to come, the angle before the last, and how far one turned into the other,
  D_BEFORE_ANGLES = 0x580,
  D_TURNS = 0x5a0,
  D_PITCHES = 0x5c0,   //   the second spectrum, and what comes with it
  D_PITCHES_1 = 0x5e0,
  D_STRENGTHS = 0x600, //   how strong each half tone is, now
  D_PAST_AT = 0x620,   // the past ones: the last written, how many there is room for, their rows, how many there are,
  D_PAST_ROOM = 0x624, //   and a byte, whether the oldest are written over
  D_PAST = 0x638,
  D_PAST_COUNT = 0x650,
  D_PAST_ROUND = 0x654,
  D_MEAN = 0x658,      // rows: the mean of the last ten, and one of them
  D_ONE = 0x678,
  D_HERTZ = 0x6a0,     // the hertz of each of D_PITCHES' places
  D_BOUNDS = 0x6c0,    // each half tone's places there, {the first, the last}
  D_LOUDNESS = 0xdf8,  // in decibels
  D_BLOCKS = 0xec8,    // the past answers, the last one, how many there is room for
  D_BLOCK_LAST = 0xed0,
  D_BLOCK_ROOM = 0xed4,
  D_RATE = 0xee0,      // samples a second
  D_LENGTH = 0xee4,    // a block's
  D_PERIODS = 0xee8,   // how many places of D_PITCHES there are
  D_LOUDEST = 0xeec,   // of late, in decibels: it sinks with time
  D_QUIETEST = 0xef0,  //   and this rises
  D_KIND = 0x1300,
  D_LOWEST = 0x1308,   // the lowest half tone looked at
  D_HEARD = 0x1310,
  D_SETTINGS = 0x1358, // what the detector was asked for: its time, a double, and a byte for a bass
  D_NEWS = 0x1378,     // how much of each spectrum was new: the last few, the last one, their room, how many there are
  D_NEWS_LAST = 0x1380,
  D_NEWS_ROOM = 0x1384,
  D_NEWS_COUNT = 0x138c,
  D_NEWS_SORTED = 0x1390,  // a row
  D_ONSET = 0x13b0,        // the last over the middle one, and the one before
  D_ONSET_1 = 0x13b4,
  D_CONCERT = 0x14dc,  // the a's hertz
  D_PLAIN = 0x14e0,    // a byte: no cube roots, and no half tones a little lower
  D_END = 0x14e8,
};
enum { S_TIME = 0x48, S_BASS = 0x68 };
// What is said of a block
enum {
  B_PEAK = 0x6f4, B_LEVEL = 0x6fc, B_LOUDNESS = 0x700, B_STRONGEST = 0x708, B_MEAN = 0x710, B_STRONGEST_AT = 0x718,
  B_TIME = 0x730, B_FULL = 0x750, B_FULL_LOW = 0x754, B_STRUCK = 0x794, B_ONSET = 0x799, B_SIZE = 0x7d0,
};
#define TONES 101  // half tones, the topmost 100
static inline float *row(uint64_t self, uint64_t which) { return P(r64(self + which + ROW_AT)); }
static inline double r64f(uint64_t a) { return *(const double *)P(a); }

// 2 to the power of how many octaves the half tone k is over the a, and the same for a little lower than it: exp2f is
// asked once for each and gives the same every time
static float octaves(int k, int lower) {
  const float at = lower ? (float)k + -0x1.333334p-3f : (float)k;
  return exp2f((at + -69.0f) / 12.0f);
}
static float tone(int k, int lower) {
  static float all[2][TONES];
  static int made;
  if (k < 0 || k >= TONES) return octaves(k, lower);
  if (!__atomic_load_n(&made, __ATOMIC_ACQUIRE)) {
    for (int s = 0; s < 2; s++)
      for (int i = 0; i < TONES; i++) {
        const uint32_t v = rc_u32f(octaves(i, s));  // (two threads at once write the same)
        __atomic_store_n((uint32_t *)&all[s][i], v, __ATOMIC_RELAXED);
      }
    __atomic_store_n(&made, 1, __ATOMIC_RELEASE);
  }
  return all[lower][k];
}
static inline int lower_tones(uint64_t self) {
  return !r8(r64(self + D_SETTINGS) + S_BASS) && !r8(self + D_PLAIN);
}
static inline float strength(uint64_t self, const float *pitches, int k, int lower) {
  const float hertz = tone(k, lower) * rf(self + D_CONCERT), period = rf(self + D_RATE) / hertz;
  const int32_t most = (int32_t)r32(self + D_PERIODS);
  // (a period that no int holds is the last place's)
  int32_t at = period > -0x1p31f && period < 0x1p31f ? (int32_t)period - 1 : INT32_MAX;
  if (at < 1) at = 1;
  if (at >= most - 3) at = most - 4;
  return between(pitches + at, period - (float)at);
}
// (this, half tone, row)
void RC_FN(detection_strength)(rc_ctx *c) {
  UNLESS_OFF(detection_strength, c);
  const uint64_t self = c->r[7];
  ANSWER(detection_strength, c, "a half tone",
         strength(self, P(r64(c->r[2] + ROW_AT)), (int32_t)c->r[6], lower_tones(self)));
}

// --- a block --------------------------------------------------------------------------------------------------------
// What the detection makes of each block before it looks for notes: how loud it is and how that stands to the loudest
// and the quietest of late, whether a string was struck, the block's spectra, how far the new one is from what the last
// two foretold, and how strong each half tone is
#define LEAST 0x1.09e6a4p-16f  // no level is under it
#define FULL -55.0f            // the loudest of late, for there to be anything to compare with
#define MEAN_OF 10

// How large each place of the spectrum is, and its angle
static void sizes_and_angles(const float *re, const float *im, float *size, float *angle, uint32_t n) {
  for (uint32_t k = 0; k < n; k += 4) {
    const v4 x = load4(re + k), y = load4(im + k), s = roots(x * x + y * y), a = angles(y, x);
    memcpy(size + k, &s, 16), memcpy(angle + k, &a, 16);
  }
}
// floor, but for the sign of a 0, which no sum here shows
static inline float whole_below(float x) {
  if (!(x > -0x1p31f && x < 0x1p31f)) return floorf(x);
  const float k = (float)(int32_t)x;
  return k - (float)(k > x);
}
static inline float turned_back(float a) {  // an angle within half a turn
  return (whole_below(-(a + PI) / TURN) + 1.0f) * TURN + a;
}
// How much of the spectrum is new: the distance of each place, where it hasn't sunk, from where the last two would have
// it, one as large and turned on as far again. The root by the old quick way, one step of it
static float news(uint64_t self, uint32_t n) {
  const float *fore = row(self, D_FORE), *size = row(self, D_SIZES), *turns = row(self, D_TURNS);
  const float *before = row(self, D_BEFORE_ANGLES), *last = row(self, D_LAST_ANGLES);
  float sum = 0;
  for (uint32_t k = 0; k < n; k++) {
    const float was = fore[k], is = fabsf(size[k]);
    if (!(is >= was)) continue;
    const float way = cosf(turned_back(before[k] + turns[k] - last[k]));
    const float apart = is * is + was * was - way * (is * was);
    const float guess = rc_f32(0x5f3759dfu - (uint32_t)((int32_t)rc_u32f(apart) >> 1));
    sum += (apart * -0.5f * guess * guess + 1.5f) * guess * apart;
  }
  return sum;
}
static void foretell(uint64_t self, uint32_t n) {
  const float *size = row(self, D_LAST), *last = row(self, D_LAST_ANGLES);
  float *fore = row(self, D_FORE), *before = row(self, D_BEFORE_ANGLES), *turns = row(self, D_TURNS);
  for (uint32_t k = 0; k < n; k++) {
    fore[k] = fabsf(size[k]);
    turns[k] = turned_back(last[k] - before[k]);
    before[k] = last[k];
  }
}
// Two rows change places: where the floats are, how many, and what comes with them
static void exchange(uint64_t self, uint32_t a, uint32_t b) {
  uint8_t x[0x14], y[0x14];
  memcpy(x, P(self + a + ROW_AT), sizeof x), memcpy(y, P(self + b + ROW_AT), sizeof y);
  memcpy(P(self + a + ROW_AT), y, sizeof y), memcpy(P(self + b + ROW_AT), x, sizeof x);
}

// The sound's level, and its highest place among the new samples (but for the last four). Returns the latter
static float levels(uint64_t self, uint64_t said, const float *x, uint32_t n) {
  v4 sums = {0};
  for (uint32_t k = 0; k + 4 <= n; k += 4) {
    const v4 a = load4(x + k);
    sums += a * a;
  }
  const float root = sqrtf((sums[3] + (sums[2] + (sums[1] + sums[0]))) / (float)(int32_t)n);
  const float level = root > LEAST ? root : LEAST;
  wf(said + B_LEVEL, level);
  wf(said + B_LOUDNESS, log10f(level) * 20.0f);
  const uint32_t fresh = r32(self + D_NEW);
  x += r32(self + D_LENGTH) - fresh;
  v4 top = load4(x);
  for (uint32_t k = 0; k + 8 <= fresh; k += 4) {
    const v4 a = load4(x + k);
    top = pick(top > a, top, a);
  }
  float peak = top[0] > top[1] ? top[0] : top[1];
  if (!(peak > top[2])) peak = top[2];
  if (!(peak > top[3])) peak = top[3];
  if (!(peak > LEAST)) peak = LEAST;
  wf(said + B_PEAK, peak);
  return peak;
}
// The loudest and the quietest of late, and where the detection's own loudness lies between them, in hundredths
static void range(uint64_t self, uint64_t said) {
  const float loudness = rf(said + B_LOUDNESS);
  const uint64_t last = r64(self + D_BLOCKS) + (uint64_t)r32(self + D_BLOCK_LAST) * B_SIZE;
  const double since = r64f(r64(self + D_SETTINGS) + S_TIME) - r64f(last + B_TIME);
  if (since > 0 && since < 1) {
    const float s = (float)since, high = rf(self + D_LOUDEST) - s, low = s + rf(self + D_QUIETEST);
    const int both = loudness <= 0 && loudness > -100.0f;
    wf(self + D_LOUDEST, both && !(high > loudness) ? loudness : high);
    wf(self + D_QUIETEST, both && !(low < loudness) ? loudness : low);
  }
  const float high = rf(self + D_LOUDEST), low = rf(self + D_QUIETEST), now = rf(self + D_LOUDNESS);
  wf(said + B_FULL, (now - low) * 100.0f / (high - low) + 0.0f);  // (a zero without a sign)
  if (!(high >= FULL)) return;
  const float third = low + (high - low) * 0x1.666666p-2f;
  float full = (now - third) * 100.0f / (high - third) + 0.0f;
  if (!(full > 0)) full = 0;
  if (!(full < 100)) full = 100;
  wf(said + B_FULL_LOW, full);
}
// Whether a string was struck, by how the highest place rose over the last block's
static void struck(uint64_t self, uint64_t said, float peak) {
  w8(said + B_STRUCK, 0);
  if (!(rf(said + B_LOUDNESS) > -50.0f)) return;
  const int32_t at = (int32_t)r32(self + D_BLOCK_LAST), ahead = (at > 0 ? at : (int32_t)r32(self + D_BLOCK_ROOM)) - 1;
  const uint64_t first = r64(self + D_BLOCKS), last = first + (uint64_t)at * B_SIZE;
  const float was = rf(last + B_PEAK), step = was - rf(first + (uint64_t)ahead * B_SIZE + B_PEAK), rise = peak - was;
  const int quiet = rf(last + B_LOUDNESS) < -50.0f, just = r8(last + B_STRUCK) != 0;
  const int rose = (rise > 0 && (quiet || step < 0 || fabsf(step) < 0x1.47ae14p-4f)) || rise > 0.25f;
  const int flat = !just && fabsf(rise) < 0x1.47ae14p-4f;
  if (rose && (quiet || (!flat && (peak > 1.25f * was || peak > 0.9)))) w8(said + B_STRUCK, 1);
  if (just && peak > was) w8(said + B_STRUCK, 1);
}
// The game's sort, the largest first: up to 16 by insertion; what there is more of goes through its own loop first,
// which leaves each no further than that from its place
static void sorted(rc_ctx *c, float *all, int64_t n) {
  if (n > 16) {
    int64_t deep = 0;
    for (int64_t k = n; k != 1; k >>= 1) deep += 2;
    c->r[2] = 0, c->r[1] = (uint64_t)deep, c->r[8] = RC_GA(detection_larger);
    call(c, RC_GA(detection_sorted), FROM(detection_block), G(all), G(all + n));
  }
  for (int64_t k = 1; k < n; k++) {
    const float x = all[k];
    int64_t at = k;
    if (k < 16 && x > all[0]) memmove(all + 1, all, 4 * (size_t)k), at = 0;
    else for (; x > all[at - 1]; at--) all[at] = all[at - 1];
    all[at] = x;
  }
}
// What is new goes on the list of the last few; how far it is over the middle one of them says where a note begins
static void onset(rc_ctx *c, uint64_t self, uint64_t said, float much) {
  const int32_t room = (int32_t)r32(self + D_NEWS_ROOM), at = ((int32_t)r32(self + D_NEWS_LAST) + 1) % room;
  float *all = P(r64(self + D_NEWS)), *in_order = row(self, D_NEWS_SORTED);
  w32(self + D_NEWS_LAST, (uint32_t)at);
  all[at] = much;
  const int32_t count = (int32_t)r32(self + D_NEWS_COUNT) + 1;
  w32(self + D_NEWS_COUNT, (uint32_t)(count > room ? room : count));
  for (int32_t k = 0, i = at; k < room; k++, i = i > 0 ? i - 1 : room - 1) in_order[k] = all[i];
  sorted(c, in_order, (int32_t)r32(self + D_NEWS_SORTED + ROW_COUNT));
  const float before = rf(self + D_ONSET), over = all[at] - in_order[2];
  wf(self + D_ONSET_1, before);
  wf(self + D_ONSET, over);
  if (over > 30.0f && before <= 30.0f) w8(said + B_ONSET, 1);
}
// The mean of the last ten blocks' strengths, and this block's put with them; then the strongest, and the mean of all
static void remember(uint64_t self, uint64_t said) {
  const uint64_t past = r64(self + D_PAST);
  const int32_t places = (int32_t)r32(self + D_MEAN + ROW_COUNT), room = (int32_t)r32(self + D_PAST_ROOM);
  const int32_t there = (int32_t)r32(self + D_PAST_COUNT), of = there > MEAN_OF ? MEAN_OF : there;
  float *mean = row(self, D_MEAN), *one = row(self, D_ONE);
  for (int32_t k = 0; k < places; k++) mean[k] = 0;
  for (int32_t s = 0; s < of; s++) {
    int32_t at = (int32_t)r32(self + D_PAST_AT);
    if (at != -1) {
      for (int32_t back = s < room - 1 ? s : room - 1; back > 0; back--) at = (at ? at : room) - 1;
      const uint64_t from = past + ROW * (uint64_t)at;
      const uint32_t n = r32(from + ROW_COUNT);
      memmove(one, P(r64(from + ROW_AT)), 4 * (size_t)n);
      w32(self + D_ONE + ROW_COUNT, n);
    }
    for (int32_t k = 0; k < places; k++) mean[k] = one[k] + mean[k];
  }
  for (int32_t k = 0; k < places; k++) mean[k] = mean[k] / (float)of;

  const float *all = row(self, D_STRENGTHS);
  const uint32_t n = r32(self + D_STRENGTHS + ROW_COUNT);
  if (r8(self + D_PAST_ROUND) || there < room) {
    const int32_t at = ((int32_t)r32(self + D_PAST_AT) + 1) % room;
    w32(self + D_PAST_COUNT, (uint32_t)(there + 1 > room + 1 ? room + 1 : there + 1));
    w32(self + D_PAST_AT, (uint32_t)at);
    const uint64_t to = past + ROW * (uint64_t)at;
    memmove(P(r64(to + ROW_AT)), all, 4 * (size_t)n);
    w32(to + ROW_COUNT, n);
  }
  float most = all[0], sum = all[0];
  uint32_t which = 0;
  for (int32_t k = 1; k < (int32_t)n; k++) {
    if (all[k] > most) most = all[k], which = (uint32_t)k;
    sum += all[k];
  }
  wf(said + B_STRONGEST, most);
  w32(said + B_STRONGEST_AT, which);
  wf(said + B_MEAN, sum / (float)(int32_t)n);
}

static void block_done(rc_ctx *c, uint64_t self, uint64_t sound, uint64_t said) {
  const uint32_t n = r32(sound + ROW_COUNT);
  const uint64_t samples = r64(self + D_SOUND + ROW_AT);
  w8(self + D_HEARD, 0);
  memmove(P(samples), row(sound, 0), 4 * (size_t)n);
  w32(self + D_SOUND + ROW_COUNT, n);
  c->r[2] = n;
  call(c, RC_GA(dsp_analysis_window), FROM(detection_block), 2, samples);
  const float peak = levels(self, said, P(samples), n);
  range(self, said);
  if (r32(self + D_KIND) == 2) struck(self, said, peak);
  const int32_t places = (int32_t)r32(self + D_PITCHES + ROW_COUNT);
  if (places > 0) memset(row(self, D_PITCHES), 0, 4 * (size_t)places);

  const uint64_t re = self + D_RE, im = self + D_IM, spectra = r64(self + D_SPECTRA);
  c->r[7] = spectra, c->r[6] = sound, c->r[2] = 2, c->r[1] = self + D_PITCHES, c->r[8] = self + D_PITCHES_1,
      c->r[9] = re;
  c->r[4] -= 32;  // (two more on the stack)
  w64(c->r[4], im), w64(c->r[4] + 8, (uint64_t)lower_tones(self));
  busy_leave();
  busy_call_more(c, RC_GA(dsp_spectrum), FROM(detection_block));
  busy_enter();
  c->r[4] += 32;
  c->r[2] = re, c->r[1] = im;
  call(c, RC_GA(dsp_end_spectrum), FROM(detection_block), r64(self + D_SPECTRA), sound);

  const uint32_t half = r32(self + D_NEW) / 2;
  exchange(self, D_SIZES, D_SIZES_1);
  exchange(self, D_ANGLES_1, D_ANGLES_2);
  exchange(self, D_ANGLES, D_ANGLES_1);
  sizes_and_angles(row(self, D_RE), row(self, D_IM), row(self, D_SIZES), row(self, D_ANGLES), half);
  const float much = news(self, half);
  foretell(self, half);
  onset(c, self, said, much);
  const float *pitches = row(self, D_PITCHES);
  float *all = row(self, D_STRENGTHS);
  const int lower = lower_tones(self);
  for (int32_t k = (int32_t)r32(self + D_LOWEST); k < TONES; k++) all[k] = strength(self, pitches, k, lower);
  remember(self, said);
}

// What this doesn't do is left to the game's own: lists that aren't made yet, or whose places aren't in them
static int block_takes(uint64_t self, uint64_t sound) {
  const uint32_t n = r32(sound + ROW_COUNT), fresh = r32(self + D_NEW), room = r32(self + D_NEWS_ROOM);
  const uint32_t past = r32(self + D_PAST_ROOM), lowest = r32(self + D_LOWEST),
      order = r32(self + D_NEWS_SORTED + ROW_COUNT);
  return n >= 16 && n <= 65536 && fresh >= 8 && !(fresh & 7) && fresh <= r32(self + D_LENGTH) &&
         r32(self + D_LENGTH) <= n && room - 3 < 4096 && r32(self + D_NEWS_LAST) + 1 <= room && order - 3 < 4096 &&
         past - 1 < 4096 && r32(self + D_PAST_AT) + 1 <= past && (int32_t)r32(self + D_PAST_COUNT) >= 0 &&
         lowest < 0x7fffffff && r32(self + D_PERIODS) - 5 < 65536;
}
// For the check: all that it writes to, kept, so that the game's own can do it again
enum { PIECES = 32 + 4096 };
static int pieces_of(uint64_t self, uint64_t said, block *p) {
  static const int rows[] = {D_SOUND,    D_RE,       D_IM,       D_SIZES, D_SIZES_1,       D_ANGLES,
                             D_ANGLES_1, D_ANGLES_2, D_FORE,     D_TURNS, D_BEFORE_ANGLES, D_PITCHES,
                             D_PITCHES_1, D_STRENGTHS, D_MEAN,   D_ONE,   D_NEWS_SORTED};
  int n = 0;
  p[n++] = (block){self + D_NEW, (D_END - D_NEW) / 4};
  p[n++] = (block){said, B_SIZE / 4};
  for (size_t k = 0; k < sizeof rows / sizeof *rows; k++) {
    const uint64_t r = self + (uint64_t)rows[k];
    p[n++] = (block){r64(r + ROW_AT), r32(r + ROW_COUNT)};
  }
  p[n++] = (block){r64(self + D_NEWS), r32(self + D_NEWS_ROOM)};
  p[n++] = (block){r64(self + D_PAST), ROW / 4 * r32(self + D_PAST_ROOM)};
  for (uint32_t k = 0; k < r32(self + D_PAST_ROOM); k++)
    p[n++] = (block){r64(r64(self + D_PAST) + ROW * (uint64_t)k + ROW_AT), r32(self + D_STRENGTHS + ROW_COUNT)};
  return n;
}
// (this, the sound, a row, what is said of it)
void RC_FN(detection_block)(rc_ctx *c) {
  const int m = busy_mode(&part);
  const uint64_t self = c->r[7], sound = c->r[6], said = c->r[2];
  if (m == BUSY_OWN || !block_takes(self, sound)) {
    BUSY_GAMES(detection_block, c);
    return;
  }
  if (m == BUSY_NATIVE) {
    ENTER(c);
    block_done(c, self, sound, said);
    LEAVE(c);
    ov_ret_void(c);
    return;
  }
  // (where the time has moved on between the two, they were asked different things, and nothing is said of them)
  const uint64_t *clock = P(r64(self + D_SETTINGS) + S_TIME), began = __atomic_load_n(clock, __ATOMIC_ACQUIRE);
  block *p = malloc(PIECES * sizeof *p);
  size_t words = 0;
  const int n = p ? pieces_of(self, said, p) : 0;
  for (int k = 0; k < n; k++) words += p[k].words;
  uint32_t *kept = n ? malloc(8 * words) : NULL;
  if (kept) {
    const rc_ctx was = *c;
    blocks_keep(kept, p, n);
    ENTER(c);
    block_done(c, self, sound, said);
    LEAVE(c);
    blocks_keep(kept + words, p, n), blocks_put_back(kept, p, n);
    *c = was;
  }
  BUSY_GAMES(detection_block, c);
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  if (kept && __atomic_load_n(clock, __ATOMIC_RELAXED) == began)
    busy_checked(&part, "a block", blocks_same(kept + words, p, n));
  free(kept), free(p);
}

// --- a half tone's own pitch ----------------------------------------------------------------------------------------
// The highest place of the second spectrum near a half tone, and then the highest of a curve through the places around
// it, a hundredth of a hertz at a time on either side: which pitch it is, and how strong; -1 and -1 where there is none
typedef struct { float hertz, height; } pitch;
static inline int any4(m4 a) {
  typedef int64_t l2 __attribute__((vector_size(16)));
  return (((l2)a)[0] | ((l2)a)[1]) != 0;
}
static int64_t highest_place(const float *pitches, uint32_t from, uint32_t to) {
  float best = -1;
  int64_t at = -1;
  for (uint32_t k = from; k < to;) {
    const uint32_t end = to - k >= 4 ? k + 4 : to;
    // (four that are no peak, or none over the best: most of them)
    if (to - k < 4 || any4((load4(pitches + k + 1) < load4(pitches + k)) & (load4(pitches + k) > all4(best)) &
                           (load4(pitches + (int32_t)k - 1) < load4(pitches + k))))
      for (; k < end; k++)
        if (pitches[k] > pitches[k + 1] && pitches[k] > best && pitches[k] > pitches[(int32_t)k - 1])
          best = pitches[k], at = k;
    k = end;
  }
  return at;
}
// Along the curve through p[0] to p[3], from p[1] on, n steps to p[2]; `hertz` is the first step's
static void along(pitch *best, const float *p, float hertz, int32_t n) {
  if (n <= 0) return;
  const curve v = curve_of(p[0], p[1], p[2], p[3]);
  const float step = 1.0f / (float)n;
  v4 k4 = {0, 1, 2, 3};
  for (int32_t k = 0; k < n; k += 4, k4 += all4(4)) {
    const v4 t = all4(step) * k4 + all4(1);
    const v4 s = all4(v.second) * t * t + (all4(v.first) * t + all4(p[0])) + all4(v.third) * t * t * t;
    if (!any4(s >= all4(best->height))) continue;
    for (int j = 0; j < 4 && k + j < n; j++)
      if (s[j] >= best->height) *best = (pitch){(float)(k + j) * -0x1.47ae14p-7f + hertz, s[j]};
  }
}
static pitch pitch_of(uint64_t self, int32_t half_tone) {
  const pitch none = {-1, -1};
  const uint32_t most = r32(self + D_PERIODS);
  if (half_tone < 0) return none;
  const int32_t tone_ = (int32_t)(float)half_tone;
  if ((int32_t)most <= tone_) return none;
  const uint64_t bounds = r64(self + D_BOUNDS);
  const uint32_t to = r32(bounds + 8 * (uint64_t)(int64_t)(tone_ - 1) + 4),
      from = r32(bounds + 8 * (uint64_t)(tone_ + 1));
  if (from >= to || to >= most || from >= most) return none;
  const float *pitches = row(self, D_PITCHES) , *hertz = P(r64(self + D_HERTZ));
  const int64_t at = highest_place(pitches, from, to);
  if (at < 0) return none;
  pitch best = {0, 0};
  along(&best, pitches + at - 2, hertz[at - 1], (int32_t)whole_below((hertz[at - 1] - hertz[at]) * 100 + 0.5f));
  along(&best, pitches + at - 1, hertz[at - 1], (int32_t)whole_below((hertz[at] - hertz[at + 1]) * 100 + 0.5f));
  return best;
}
// (this, nothing, half tone): the two in xmm0, and -1 for a place
void RC_FN(detection_pitch)(rc_ctx *c) {
  UNLESS_OFF(detection_pitch, c);
  const pitch is = pitch_of(c->r[7], (int32_t)c->r[2]);
  busy_leave();
  if (m_ == BUSY_BOTH) {
    BUSY_GAMES(detection_pitch, c);
    pitch own;
    memcpy(&own, &c->x[0], sizeof own);
    busy_checked(&part, "a half tone's pitch", same_bits_or_nan((const float *)&is, (const float *)&own, 2));
    return;
  }
  c->x[0] = (rc_v128){0, 0};
  memcpy(&c->x[0], &is, sizeof is);
  ov_ret_u32(c, 0xffffffffu);
}

// --- the engine's shared strings ------------------------------------------------------------------------------------
// (No sum of the detection's, but as small a thing.) Every name the engine keeps is in one table once: 513 lists of
// texts by a number made of the characters, under a lock whose owner and depth the game keeps after it. A text has its
// length in the two bytes at -8
enum { TEXT_LISTS = 513, TEXT_LIST = 0x18, LOCK_BY = 0x40, LOCK_TIMES = 0x48 };
static uint64_t text_find(uint64_t table, uint64_t text, uint64_t length) {
  const signed char *t = P(text);
  uint32_t hash = 0, k = (uint32_t)length & ~3u;
  for (; k; k--) hash = hash * 33 + (uint32_t)*t++;
  while (*t) hash = hash * 33 + (uint32_t)*t++;
  const uint64_t list = table + TEXT_LIST * (uint64_t)(hash % TEXT_LISTS), first = r64(list),
      n = (r64(list + 8) - first) >> 3;
  for (uint64_t i = 0; i < n; i++) {
    const uint64_t one = r64(first + 8 * i);
    if (one == text) return one;
    if (one && r16(one - 8) == length && !strcmp(P(one), P(text))) return one;
  }
  return 0;
}
static void texts_locked(uint64_t table) {
  busy_leave();
  ((int (*)(uint64_t))P(r64(RC_GA(mutex_lock_at))))(table + RC_OFF(shared_text_lock));
  busy_enter();
}
static void texts_let_go(uint64_t table) {
  busy_leave();
  ((int (*)(uint64_t))P(r64(RC_GA(mutex_unlock_at))))(table + RC_OFF(shared_text_lock));
  busy_enter();
}
// (table, text, its length): the table's own of the same text, or none
BUSY_PLAIN_OWN(shared_text_find)
static int shared_text_find_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t lock = a[0] + RC_OFF(shared_text_lock);
  (void)c;
  texts_locked(a[0]);
  w64(lock + LOCK_BY, ((uint64_t (*)(void))P(r64(RC_GA(thread_self_at))))());
  const uint32_t times = r32(lock + LOCK_TIMES);
  w32(lock + LOCK_TIMES, times + 1);
  *r = text_find(a[0], a[1], a[2]);
  w32(lock + LOCK_TIMES, times);
  texts_let_go(a[0]);
  return 1;
}
static uint64_t shared_text_find_both(rc_ctx *c, const uint64_t a[6]) {
  texts_locked(a[0]);  // (the game's own takes the lock once more)
  const uint64_t is = text_find(a[0], a[1], a[2]), own = shared_text_find_own(c, a);
  busy_checked(&part, "a shared text", is == own);
  texts_let_go(a[0]);
  return own;
}
BUSY_PLAIN(shared_text_find, part)
