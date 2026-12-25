// The note detection's own sums, native on Linux (docs/windows/DESIGN.md "Libraries"): what the game makes of a block
// of the guitar's sound and its spectra (win32_spectrum.c). They decide whether a player's notes count, so nothing here
// is nearly the same: every number is the game's to the last bit, but for which NaN a NaN is, and every one of them is
// left where the game leaves it.
//
// The game does these sums on the x87, in double precision, and stores nearly every step as a float. A single product,
// sum, quotient or root of floats, rounded to a double and then to a float, is what the float instruction gives (a
// double has more than twice a float's digits and two more). So those are floats here, four at a time where the game
// goes over a whole spectrum. Where it adds a second number before it stores, the sum stays in doubles, in its order.
//
// LP_NATIVE_DETECT=0: the game's own. =check: both, compared.
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "rc32.h"
#include "rc32_x87.h"
#include "win32_efd.h"
#include "win32_native.h"
#include "win32_shims.h"

w32_native w32_native_detect = {"LP_NATIVE_DETECT", "note detection", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline float *f32(uint32_t g) { return (float *)RC32_H(g); }
static inline int mode(void) { return w32_native_mode(&w32_native_detect, 1); }
static inline int same_float(float a, float b) { return !memcmp(&a, &b, 4) || (isnan(a) && isnan(b)); }

// --- four at a time -----------------------------------------------------------------------------------------------
typedef float v4 __attribute__((vector_size(16)));
typedef int32_t m4 __attribute__((vector_size(16)));
static inline v4 load4(const float *p) {
  v4 v;
  return memcpy(&v, p, 16), v;
}
static inline v4 all4(float x) { return (v4){x, x, x, x}; }
static inline v4 pick(m4 which, v4 a, v4 b) { return (v4)((which & (m4)a) | (~which & (m4)b)); }
static inline v4 size4(v4 a) { return (v4)((m4)a & (m4){INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX}); }

// --- the angle of a point --------------------------------------------------------------------------------------------
// atan2 as the game has it: the quotient of the smaller by the larger, a polynomial of the eleventh power, and the
// quarter the point is in. A quotient that comes out as 0 is answered by the signs alone
#define PI 0x1.921fb6p+1f
#define HALF_PI 0x1.921fb6p+0f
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
  t = pick((y > none) & below, pi + t, t);
  t = pick(steep & ~((r > none) | (r < none)), pick(y > none, quarter, -quarter), t);
  t = pick(~steep & (r == none), pick(x > none, none, pi), t);
  return pick((y == none) & (x == none), none, t);
}
// (y, x), the caller cleans up; a float in st(0)
void RC_WFN(detection_angle)(rc_ctx *c);
void RC_FN(detection_angle)(rc_ctx *c) {
  const int m = mode();
  if (!m) {
    RC_WFN(detection_angle)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4];
  const v4 all = angles(all4(*f32(sp + 4)), all4(*f32(sp + 8)));
  w32_fence_read();
  if (m == W32_BOTH) {
    RC_WFN(detection_angle)(c);
    w32_native_checked(&w32_native_detect, "an angle", same_float(all[0], (float)ST(0)));
    return;
  }
  rc87_push(c, all[0]);
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}

// --- how strong each pitch is ----------------------------------------------------------------------------------------
// The second spectrum (win32_spectrum.c) has the pitches by their periods. A half tone's period falls between two of
// its places, and a curve through the four around it gives the value there
static inline float between(float a, float b, float c, float d, float t) {
  const double y0 = a, y1 = b, y2 = c, y3 = d;
  const float first = (float)(3.0 * y1 - 11.0 * y0 / 6.0 - 3.0 * y2 * 0.5 + y3 / 3.0);
  const float second = (float)(y0 - 5.0 * y1 * 0.5 + (y2 + y2) - y3 * 0.5);
  const float third = (float)(0.5 * y1 - y0 / 6.0 - 0.5 * y2 + y3 / 6.0);
  return (float)((double)first * t + y0 + (double)second * t * t + (double)third * t * t * t);
}
// (four places, how far from the first to the next), the caller cleans up; a float in st(0)
void RC_WFN(detection_between)(rc_ctx *c);
void RC_FN(detection_between)(rc_ctx *c) {
  const int m = mode();
  if (!m) {
    RC_WFN(detection_between)(c);
    return;
  }
  const float *a = f32((uint32_t)c->r[4] + 4);
  const float all = between(a[0], a[1], a[2], a[3], a[4]);
  w32_fence_read();
  if (m == W32_BOTH) {
    RC_WFN(detection_between)(c);
    w32_native_checked(&w32_native_detect, "a value between places", same_float(all, (float)ST(0)));
    return;
  }
  rc87_push(c, all);
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}

// The detection's object, as far as this file goes. A row is five words: {.., where its floats are, how many, ..}
enum { ROW_AT = 4, ROW_COUNT = 8, ROW = 20 };
enum {
  D_NEW = 0x414,       // how many samples of a block are new, a power of two
  D_SPECTRA = 0x418,   // what makes the spectra
  D_SOUND = 0x41c,     // rows: the block's sound,
  D_RE = 0x430,        //   a spectrum,
  D_IM = 0x444,
  D_SIZES = 0x458,     //   how large each of its places is, now and before (the two change places every block),
  D_SIZES_1 = 0x46c,
  D_ANGLES = 0x480,    //   its angle, now and the last two times (these go round),
  D_ANGLES_1 = 0x494,
  D_ANGLES_2 = 0x4a8,
  D_LAST = 0x4bc,      //   the last block's sizes and angles, which the next are held against,
  D_LAST_ANGLES = 0x4d0,
  D_FORE = 0x4e4,      //   the size to come, the angle before the last, and how far one turned into the other,
  D_BEFORE_ANGLES = 0x4f8,
  D_TURNS = 0x50c,
  D_PITCHES = 0x520,   //   the second spectrum
  D_STRENGTHS = 0x548, //   how strong each half tone is, now,
  D_PAST_AT = 0x55c,   // the past ones: the last written, how many there is room for, their rows, how many there are,
  D_PAST_ROOM = 0x560, //   and a byte, whether the oldest are written over
  D_PAST = 0x56c,
  D_PAST_COUNT = 0x57c,
  D_PAST_ROUND = 0x580,
  D_MEAN = 0x584,      // rows: the mean of the last ten, and one of them
  D_ONE = 0x598,
  D_LOUDNESS = 0xce8,  // in decibels
  D_BLOCKS = 0xdb8,    // the past answers, the last one, how many there is room for
  D_BLOCK_LAST = 0xdbc,
  D_BLOCK_ROOM = 0xdc0,
  D_RATE = 0xdcc,      // samples a second
  D_LENGTH = 0xdd0,    // a block's
  D_PERIODS = 0xdd4,   // how many places of D_PITCHES there are
  D_LOUDEST = 0xdd8,   // of late, in decibels: it sinks with time
  D_QUIETEST = 0xddc,  //   and this rises
  D_KIND = 0x11ec,
  D_LOWEST = 0x11f4,   // the lowest half tone looked at
  D_HEARD = 0x11fc,
  D_SETTINGS = 0x1238, // what the detector was asked for: its time, a double, and a byte for a bass
  D_NEWS = 0x1250,     // how much of each spectrum was new: the last few, the last one, their room, how many there are
  D_NEWS_LAST = 0x1254,
  D_NEWS_ROOM = 0x1258,
  D_NEWS_COUNT = 0x1260,
  D_NEWS_SORTED = 0x1264,  // a row
  D_ONSET = 0x1278,        // the last over the middle one, and the one before
  D_ONSET_1 = 0x127c,
  D_CONCERT = 0x135c,  // the a's hertz
  D_PLAIN = 0x1360,    // a byte: no cube roots, and no half tones a little lower
  D_END = 0x1364,
};
enum { S_TIME = 0x30, S_BASS = 0x50 };
// What is said of a block
enum {
  B_PEAK = 0x6f4, B_LEVEL = 0x6fc, B_LOUDNESS = 0x700, B_STRONGEST = 0x708, B_MEAN = 0x710, B_STRONGEST_AT = 0x718,
  B_TIME = 0x730, B_FULL = 0x750, B_FULL_LOW = 0x754, B_STRUCK = 0x794, B_ONSET = 0x799, B_SIZE = 0x7d0,
};
#define TONES 101  // half tones, the topmost 100

static inline void wr(uint32_t g, uint32_t v) { w32_wr32(g, v); }
static inline uint8_t *byte(uint32_t g) { return RC32_H(g); }
static inline double f64(uint32_t g) {
  double d;
  return memcpy(&d, RC32_H(g), 8), d;
}
static inline float *row(uint32_t self, uint32_t which) { return f32(rd(self + which + ROW_AT)); }

// 2 to the power of how many octaves the half tone k is over the a, and the same for a little lower than it: pow is
// asked once for each and gives the same every time
static double octaves(int k, int lower) {
  float at = (float)k;
  if (lower) at = (float)(at - 0x1.333334p-3);
  return pow(2.0, (float)((at - 69.0) / 12.0));
}
static float tone(int k, int lower) {
  static float all[2][TONES];
  static int made;
  if (!__atomic_load_n(&made, __ATOMIC_ACQUIRE)) {
    for (int s = 0; s < 2; s++)
      for (int i = 0; i < TONES; i++) {
        float v = (float)octaves(i, s);  // (two threads at once write the same)
        __atomic_store(&all[s][i], &v, __ATOMIC_RELAXED);
      }
    __atomic_store_n(&made, 1, __ATOMIC_RELEASE);
  }
  return all[lower][k];
}
static inline int lower_tones(uint32_t self) {
  return !*byte(rd(self + D_SETTINGS) + S_BASS) && !*byte(self + D_PLAIN);
}
// 0: the period is no number an int can hold, and what comes of it the game's own to say
static inline int strength(uint32_t self, const float *pitches, int k, int lower, float *said) {
  const float hertz = tone(k, lower) * *f32(self + D_CONCERT);
  const float period = *f32(self + D_RATE) / hertz;
  if (!(period > -0x1p30f && period < 0x1p30f)) return 0;
  const int32_t most = (int32_t)rd(self + D_PERIODS);
  int32_t at = (int32_t)period - 1;
  if (at < 1) at = 1;
  if (at >= most - 3) at = most - 4;
  const float *p = pitches + at;
  *said = between(p[0], p[1], p[2], p[3], (float)((double)period - at));
  return 1;
}
// (this@eax, half tone, row), ret 8; a float in st(0)
void RC_WFN(detection_strength)(rc_ctx *c);
void RC_FN(detection_strength)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], self = (uint32_t)c->r[0], k = rd(sp + 4);
  float said;
  if (!m || k >= TONES || !strength(self, f32(rd(rd(sp + 8) + ROW_AT)), (int)k, lower_tones(self), &said)) {
    RC_WFN(detection_strength)(c);
    return;
  }
  w32_fence_read();
  if (m == W32_BOTH) {
    RC_WFN(detection_strength)(c);
    w32_native_checked(&w32_native_detect, "a half tone", same_float(said, (float)ST(0)));
    return;
  }
  rc87_push(c, said);
  w32_guest_ret(c, (uint32_t)c->r[0], 8);
}

// --- a block ---------------------------------------------------------------------------------------------------------
// What the detection makes of each block before it looks for notes: how loud it is and how that stands to the loudest
// and the quietest of late, whether a string was struck, the block's spectra, how far the new one is from what the last
// two foretold, and how strong each half tone is
#define TURN 0x1.921fb6p+2f
#define LEAST 0x1.09e6a4p-16f  // no level is under it
#define FULL -55.0             // the loudest of late, for there to be anything to compare with
#define MEAN_OF 10

typedef double d4 __attribute__((vector_size(32)));
#if defined(__SSE2__)
#include <emmintrin.h>
static inline v4 roots(v4 a) { return (v4)_mm_sqrt_ps((__m128)a); }
#elif defined(__aarch64__)
#include <arm_neon.h>
static inline v4 roots(v4 a) { return (v4)vsqrtq_f32((float32x4_t)a); }
#else
static inline v4 roots(v4 a) { return (v4){sqrtf(a[0]), sqrtf(a[1]), sqrtf(a[2]), sqrtf(a[3])}; }
#endif

// A call of the game's between its own functions, with arguments in registers too
static void game(rc_ctx *c, uint32_t fn, uint32_t eax, uint32_t ecx, uint32_t edx, uint32_t edi, const uint32_t *a,
                 int n) {
  c->r[0] = eax, c->r[7] = edi;
  w32_fence_write();
  rc32_call(c, fn, a, n, ecx, edx, 0);
  w32_fence_write();
}

// How large each place of the spectrum is, and its angle (n: a multiple of four). Returns whether one is no number
static int sizes_and_angles(const float *re, const float *im, float *size, float *angle, uint32_t n) {
  m4 odd = {0};
  for (uint32_t k = 0; k < n; k += 4) {
    const v4 x = load4(re + k), y = load4(im + k);
    const d4 xd = __builtin_convertvector(x, d4), yd = __builtin_convertvector(y, d4);
    const v4 power = __builtin_convertvector(xd * xd + yd * yd, v4), s = roots(power), a = angles(y, x);
    odd |= power != power;
    memcpy(size + k, &s, 16), memcpy(angle + k, &a, 16);
  }
  return odd[0] | odd[1] | odd[2] | odd[3];
}
static inline double whole_below(rc_ctx *c, float x) {  // floor, but for the sign of a 0, which no sum here shows
  if (!(x > -0x1p31f && x < 0x1p31f)) return w32_crt_floor(c, x);
  const double k = (int32_t)x;
  return k - (k > x);
}
static inline float turned_back(rc_ctx *c, double a, double add) {  // an angle within half a turn
  const float turns = (float)-((a + (double)PI) / TURN);
  return (float)((whole_below(c, turns) + 1.0) * TURN + add);
}
// How much of the spectrum is new: the distance of each place, where it hasn't sunk, from where the last two would have
// it, one as large and turned on as far again. The root by the old quick way, one step of it
static float news(rc_ctx *c, uint32_t self, uint32_t n) {
  const float *fore = row(self, D_FORE), *size = row(self, D_SIZES), *turns = row(self, D_TURNS);
  const float *before = row(self, D_BEFORE_ANGLES), *last = row(self, D_LAST_ANGLES);
  float sum = 0;
  for (uint32_t k = 0; k < n; k++) {
    const float was = fore[k], is = fabsf(size[k]);
    if (!(was <= is)) continue;
    const float a = (float)((double)turns[k] + before[k] - last[k]), b = turned_back(c, a, a);
    const float way = (float)(isfinite(b) ? cos(b) : w32_crt_cos(c, b));
    const float apart = (float)((double)is * is + (double)was * was - way * ((double)was * is));
    int32_t u;
    memcpy(&u, &apart, 4);
    u = (int32_t)(0x5f3759dfu - (uint32_t)(u >> 1));
    float guess;
    memcpy(&guess, &u, 4);
    const float half = 0.5f * apart, root = (float)((1.5 - (double)half * guess * guess) * guess);
    sum += apart * root;
  }
  return sum;
}
static void foretell(rc_ctx *c, uint32_t self, uint32_t n) {
  const float *size = row(self, D_LAST), *last = row(self, D_LAST_ANGLES);
  float *fore = row(self, D_FORE), *before = row(self, D_BEFORE_ANGLES), *turns = row(self, D_TURNS);
  for (uint32_t k = 0; k < n; k++) {
    fore[k] = fabsf(size[k]);
    const double turn = (double)last[k] - before[k];
    turns[k] = turned_back(c, turn, turn);
    before[k] = last[k];
  }
}
// Two rows change places: where the floats are, how many, and what comes with them
static void exchange(uint32_t self, uint32_t a, uint32_t b) {
  uint32_t x[4], y[4];
  memcpy(x, RC32_H(self + a + ROW_AT), 16), memcpy(y, RC32_H(self + b + ROW_AT), 16);
  memcpy(RC32_H(self + a + ROW_AT), y, 16), memcpy(RC32_H(self + b + ROW_AT), x, 16);
}

// The sound's level, and its highest place among the new samples (but for the last four). Returns the latter
static float levels(rc_ctx *c, uint32_t self, uint32_t said, const float *x, uint32_t n) {
  v4 sums = {0};
  for (uint32_t k = 0; k + 4 <= n; k += 4) {
    const v4 a = load4(x + k);
    sums += a * a;
  }
  const float all = (float)((double)sums[1] + sums[0] + sums[2] + sums[3]), mean = all / (float)(int32_t)n;
  const float root = mean >= 0 ? sqrtf(mean) : (float)w32_crt_sqrt(c, mean), level = root > LEAST ? root : LEAST;
  *f32(said + B_LEVEL) = level;
  *f32(said + B_LOUDNESS) = (float)log10(level) * 20.0f;
  const uint32_t fresh = rd(self + D_NEW);
  x += (int32_t)(rd(self + D_LENGTH) - fresh);
  v4 top = load4(x);
  for (uint32_t k = 0; k + 8 <= fresh; k += 4) {
    const v4 a = load4(x + k);
    top = pick(top > a, top, a);
  }
  float peak = top[1] < top[0] ? top[0] : top[1];
  if (!(top[2] < peak)) peak = top[2];
  if (!(top[3] < peak)) peak = top[3];
  if (!(LEAST < peak)) peak = LEAST;
  *f32(said + B_PEAK) = peak;
  return peak;
}
// The loudest and the quietest of late, and where the detection's own loudness lies between them, in hundredths
static void range(uint32_t self, uint32_t said) {
  float *loudest = f32(self + D_LOUDEST), *quietest = f32(self + D_QUIETEST);
  const float loudness = *f32(said + B_LOUDNESS);
  const uint32_t last = rd(self + D_BLOCKS) + rd(self + D_BLOCK_LAST) * B_SIZE;
  const double since = f64(rd(self + D_SETTINGS) + S_TIME) - f64(last + B_TIME);
  if (since > 0 && since < 1) {
    const float s = (float)since, high = *loudest - s, low = s + *quietest;
    *loudest = high, *quietest = low;
    if (loudness <= 0 && loudness > -100.0) {
      *quietest = loudness > low ? low : loudness;
      *loudest = loudness < high ? high : loudness;
    }
  }
  const double high = *loudest, low = *quietest, now = *f32(self + D_LOUDNESS);
  *f32(said + B_FULL) = (float)((now - low) * 100.0 / (high - low) + 0.0);  // (a zero without a sign)
  if (!(high >= FULL)) return;
  const float third = (float)((high - low) * 0x1.666666p-2 + low);
  float full = (float)((now - third) * 100.0 / (high - third) + 0.0);
  if (!(0 < full)) full = 0;
  if (!(full < 100)) full = 100;
  *f32(said + B_FULL_LOW) = full;
}
// Whether a string was struck, by how the highest place rose over the last block's
static void struck(uint32_t self, uint32_t said, float peak) {
  *byte(said + B_STRUCK) = 0;
  if (!(*f32(said + B_LOUDNESS) > -50.0)) return;
  const uint32_t at = rd(self + D_BLOCK_LAST), first = rd(self + D_BLOCKS), last = first + at * B_SIZE;
  const uint32_t before = first + ((int32_t)(at - 1) < 0 ? rd(self + D_BLOCK_ROOM) - 1 : at - 1) * B_SIZE;
  const float was = *f32(last + B_PEAK), step = was - *f32(before + B_PEAK), rise = peak - was;
  const int quiet = *f32(last + B_LOUDNESS) < -50.0, just = *byte(last + B_STRUCK) != 0;
  const int rose = (rise > 0 && (quiet || step < 0 || fabsf(step) < 0x1.47ae14p-4f)) || rise > 0.25f;
  const int flat = !just && fabsf(rise) < 0x1.47ae14p-4f;
  if (rose && (quiet || (!flat && (1.25 * was < peak || peak > 0.9)))) *byte(said + B_STRUCK) = 1;
  if (just && peak > was) *byte(said + B_STRUCK) = 1;
}
// What is new goes on the list of the last few; how far it is over the middle one of them says where a note begins
static void onset(rc_ctx *c, uint32_t self, uint32_t said, float much) {
  const int32_t room = (int32_t)rd(self + D_NEWS_ROOM), at = ((int32_t)rd(self + D_NEWS_LAST) + 1) % room;
  float *all = f32(rd(self + D_NEWS));
  wr(self + D_NEWS_LAST, (uint32_t)at);
  all[at] = much;
  const int32_t count = (int32_t)rd(self + D_NEWS_COUNT) + 1;
  wr(self + D_NEWS_COUNT, (uint32_t)(count < room ? count : room));
  const uint32_t sorted = rd(self + D_NEWS_SORTED + ROW_AT);
  for (int32_t k = 0, i = at; k < room; k++, i = i ? i - 1 : room - 1) f32(sorted)[k] = all[i];
  const uint32_t end = sorted + 4 * rd(self + D_NEWS_SORTED + ROW_COUNT);
  game(c, RC_ADDR(detection_sorted), 0, 0, 0, sorted, &end, 1);
  *f32(self + D_ONSET_1) = *f32(self + D_ONSET);
  const float over = f32(rd(self + D_NEWS))[rd(self + D_NEWS_LAST)] - row(self, D_NEWS_SORTED)[2];
  *f32(self + D_ONSET) = over;
  if (over > 30.0 && *f32(self + D_ONSET_1) <= 30.0) *byte(said + B_ONSET) = 1;
}
static void strengths(rc_ctx *c, uint32_t self) {
  const float *pitches = row(self, D_PITCHES);
  float *all = row(self, D_STRENGTHS);
  const int lower = lower_tones(self);
  for (int32_t k = (int32_t)rd(self + D_LOWEST); k < TONES; k++) {
    if (strength(self, pitches, k, lower, &all[k])) continue;
    game(c, RC_ADDR(detection_strength), self, 0, 0, 0, (uint32_t[]){(uint32_t)k, self + D_PITCHES}, 2);
    all[k] = (float)ST(0);
    rc87_pop(c);
  }
}
// The mean of the last ten blocks' strengths, and this block's put with them; then the strongest, and the mean of all
static void remember(uint32_t self, uint32_t said) {
  const uint32_t past = rd(self + D_PAST);
  const int32_t places = (int32_t)rd(self + D_MEAN + ROW_COUNT), room = (int32_t)rd(self + D_PAST_ROOM);
  const int32_t there = (int32_t)rd(self + D_PAST_COUNT), of = there > MEAN_OF ? MEAN_OF : there;
  float *mean = row(self, D_MEAN), *one = row(self, D_ONE);
  for (int32_t k = 0; k < places; k++) mean[k] = 0;
  for (int32_t s = 0; s < of; s++) {
    int32_t at = (int32_t)rd(self + D_PAST_AT);
    if (at != -1) {
      for (int32_t back = s < room - 1 ? s : room - 1; back > 0; back--) at = at ? at - 1 : room - 1;
      const uint32_t from = past + ROW * (uint32_t)at, n = rd(from + ROW_COUNT);
      memmove(one, f32(rd(from + ROW_AT)), 4 * (size_t)n);
      wr(self + D_ONE + ROW_COUNT, n);
    }
    for (int32_t k = 0; k < places; k++) mean[k] = one[k] + mean[k];
  }
  for (int32_t k = 0; k < places; k++) mean[k] = mean[k] / (float)of;

  const float *all = row(self, D_STRENGTHS);
  const uint32_t n = rd(self + D_STRENGTHS + ROW_COUNT);
  if (*byte(self + D_PAST_ROUND) || there < room) {
    const int32_t at = ((int32_t)rd(self + D_PAST_AT) + 1) % room;
    wr(self + D_PAST_COUNT, (uint32_t)(there + 1 < room + 1 ? there + 1 : room + 1));
    wr(self + D_PAST_AT, (uint32_t)at);
    const uint32_t to = past + ROW * (uint32_t)at;
    memmove(f32(rd(to + ROW_AT)), all, 4 * (size_t)n);
    wr(to + ROW_COUNT, n);
  }
  float most = all[0], sum = all[0];
  uint32_t which = 0;
  for (int32_t k = 1; k < (int32_t)n; k++) {
    if (most < all[k]) most = all[k], which = (uint32_t)k;
    sum += all[k];
  }
  *f32(said + B_STRONGEST) = most;
  wr(said + B_STRONGEST_AT, which);
  *f32(said + B_MEAN) = sum / (float)(int32_t)n;
}

static void block(rc_ctx *c, const uint32_t *a) {
  const uint32_t self = a[0], sound = a[1], said = a[2];
  const uint32_t n = rd(sound + ROW_COUNT), samples = rd(self + D_SOUND + ROW_AT);
  *byte(self + D_HEARD) = 0;
  memmove(f32(samples), row(sound, 0), 4 * (size_t)n);
  wr(self + D_SOUND + ROW_COUNT, n);
  game(c, RC_ADDR(dsp_analysis_window), n, 0, samples, 0, 0, 0);
  const float peak = levels(c, self, said, f32(samples), n);
  range(self, said);
  if (rd(self + D_KIND) == 2) struck(self, said, peak);
  float *pitches = row(self, D_PITCHES);
  for (int32_t k = 0; k < (int32_t)rd(self + D_PITCHES + ROW_COUNT); k++) pitches[k] = 0;

  const uint32_t re = self + D_RE, im = self + D_IM;
  game(c, RC_ADDR(dsp_spectrum), 0, sound, 0, rd(self + D_SPECTRA),
       (uint32_t[]){self + D_PITCHES, re, im, (uint32_t)lower_tones(self)}, 4);
  game(c, RC_ADDR(dsp_end_spectrum), 0, 0, sound, rd(self + D_SPECTRA), (uint32_t[]){re, im}, 2);
  const uint32_t half = rd(self + D_NEW) / 2;
  exchange(self, D_SIZES, D_SIZES_1);
  exchange(self, D_ANGLES_1, D_ANGLES_2);
  exchange(self, D_ANGLES, D_ANGLES_1);
  if (sizes_and_angles(row(self, D_RE), row(self, D_IM), row(self, D_SIZES), row(self, D_ANGLES), half))
    w32_crt_sqrt(c, -NAN);  // (the C runtime's root says so in errno)
  const float much = news(c, self, half);
  foretell(c, self, half);
  onset(c, self, said, much);
  strengths(c, self);
  remember(self, said);
}

// What this doesn't do is left to the game's own: lists that aren't made yet, or whose places aren't in them
static int block_takes(uint32_t self, uint32_t sound) {
  const uint32_t n = rd(sound + ROW_COUNT), fresh = rd(self + D_NEW), room = rd(self + D_NEWS_ROOM);
  const uint32_t past = rd(self + D_PAST_ROOM), lowest = rd(self + D_LOWEST);
  return n >= 16 && n <= 65536 && fresh >= 8 && !(fresh & 7) && fresh <= rd(self + D_LENGTH) &&
         rd(self + D_LENGTH) <= n && room - 3 < 4096 && rd(self + D_NEWS_LAST) + 1 <= room && past - 1 < 4096 &&
         rd(self + D_PAST_AT) + 1 <= past && (int32_t)rd(self + D_PAST_COUNT) >= 0 && lowest < 0x7fffffff &&
         rd(self + D_PERIODS) - 5 < 65536;
}
// For the check: all that a function writes to, kept, so that the game's own can do it again
typedef struct {
  uint32_t at, bytes;
} piece;
static void pieces_copied(const piece *p, size_t n, uint8_t *kept, int back) {
  for (size_t k = 0; k < n; kept += p[k++].bytes)
    if (back) memcpy(RC32_H(p[k].at), kept, p[k].bytes);
    else memcpy(kept, RC32_H(p[k].at), p[k].bytes);
}
// (clock: a time the native code reads and another thread writes, or 0. Where it has moved on between the two, they
// were asked different things, and nothing is said of them)
static void both(rc_ctx *c, const char *what, const piece *p, size_t n, rc_fn own,
                 void (*native)(rc_ctx *, const uint32_t *), const uint32_t *a, const uint64_t *clock) {
  const uint64_t began = clock ? __atomic_load_n(clock, __ATOMIC_ACQUIRE) : 0;
  size_t bytes = 0;
  for (size_t k = 0; k < n; k++) bytes += p[k].bytes;
  uint8_t *kept = bytes ? malloc(2 * bytes) : 0;
  if (kept) {
    uint64_t r[8];
    memcpy(r, c->r, sizeof r);
    pieces_copied(p, n, kept, 0);
    native(c, a);
    pieces_copied(p, n, kept + bytes, 0);
    pieces_copied(p, n, kept, 1);
    memcpy(c->r, r, sizeof r);
  }
  own(c);
  if (!kept) return;
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  if (clock && __atomic_load_n(clock, __ATOMIC_RELAXED) != began) {
    free(kept);
    return;
  }
  pieces_copied(p, n, kept, 0);
  int same = 1;
  for (size_t k = 0; k < bytes; k += 4) {
    float x, y;
    memcpy(&x, kept + k, 4), memcpy(&y, kept + bytes + k, 4);
    same &= same_float(x, y);
  }
  w32_native_checked(&w32_native_detect, what, same);
  free(kept);
}
static inline piece a_row(uint32_t r) { return (piece){rd(r + ROW_AT), 4 * rd(r + ROW_COUNT)}; }

enum { PIECES = 32 + 4096 };
static size_t pieces_of(uint32_t self, uint32_t said, piece *p) {
  static const int rows[] = {D_SOUND,    D_RE,       D_IM,       D_SIZES, D_SIZES_1,       D_ANGLES,
                             D_ANGLES_1, D_ANGLES_2, D_FORE,     D_TURNS, D_BEFORE_ANGLES, D_PITCHES,
                             D_STRENGTHS, D_MEAN,    D_ONE,      D_NEWS_SORTED};
  size_t n = 0;
  p[n++] = (piece){self + D_NEW, D_END - D_NEW};
  p[n++] = (piece){said, B_SIZE};
  for (size_t k = 0; k < sizeof rows / sizeof *rows; k++) p[n++] = a_row(self + (uint32_t)rows[k]);
  p[n++] = (piece){rd(self + D_NEWS), 4 * rd(self + D_NEWS_ROOM)};
  p[n++] = (piece){rd(self + D_PAST), ROW * rd(self + D_PAST_ROOM)};
  for (uint32_t k = 0; k < rd(self + D_PAST_ROOM); k++)
    p[n++] = (piece){rd(rd(self + D_PAST) + ROW * k + ROW_AT), 4 * rd(self + D_STRENGTHS + ROW_COUNT)};
  return n;
}
// (this, the sound {.., samples, how many}, what is said of it), ret 0xc
void RC_WFN(detection_block)(rc_ctx *c);
void RC_FN(detection_block)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], a[] = {rd(sp + 4), rd(sp + 8), rd(sp + 12)};
  if (!m || !block_takes(a[0], a[1])) {
    RC_WFN(detection_block)(c);
    return;
  }
  if (m == W32_BOTH) {
    piece *p = malloc(PIECES * sizeof *p);
    both(c, "a block", p, p ? pieces_of(a[0], a[2], p) : 0, RC_WFN(detection_block), block, a,
         (const uint64_t *)RC32_H(rd(a[0] + D_SETTINGS) + S_TIME));
    free(p);
    return;
  }
  uint64_t r[8];
  memcpy(r, c->r, sizeof r);
  w32_fence_write();
  block(c, a);
  w32_fence_read();
  memcpy(c->r, r, sizeof r);
  w32_guest_ret(c, (uint32_t)c->r[0], 12);
}

// --- the ring that carries the guitar's sound to the detection -------------------------------------------------------
// The sound's thread writes it, the detection's reads it, with no lock. Each moves its own place alone, after the
// samples it stands for; the game does so for every sample, here for as many as there are to the other's place or the
// ring's end. So the other sees the same steps, some of them at once
enum { R_FLOATS = 0, R_READ = 4, R_WRITTEN = 8, R_ROOM = 12, R_STATE = 20 };
enum { R_NOTHING = 0, R_FULL = 1, R_SOME = 2 };
static inline int ring_takes(uint32_t ring) {
  const uint32_t n = rd(ring + R_ROOM);
  return n - 1 < 0x3fffffff && rd(ring + R_READ) < n && rd(ring + R_WRITTEN) < n;
}
static uint32_t ring_moved(uint32_t ring, uint32_t samples, int32_t left, int in) {
  const uint32_t mine = ring + (in ? R_WRITTEN : R_READ), others = ring + (in ? R_READ : R_WRITTEN);
  const uint32_t room = rd(ring + R_ROOM);
  uint32_t at = rd(mine), moved = 0;
  while (left > 0) {
    const uint32_t end = rd(others);
    w32_fence_read();
    uint32_t some = (end > at ? end : room) - at;
    if (some > (uint32_t)left) some = (uint32_t)left;
    float *in_ring = f32(rd(ring + R_FLOATS)) + at, *out = f32(samples) + moved;
    memmove(in ? in_ring : out, in ? out : in_ring, 4 * (size_t)some);
    moved += some, left -= (int32_t)some, at += some;
    if (at == room) at = 0;
    w32_fence_write();
    wr(mine, at);
    w32_fence_write();
    if (at == rd(others)) {
      wr(ring + R_STATE, in ? R_FULL : R_NOTHING);
      break;
    }
  }
  w32_fence_write();
  if (rd(ring + R_WRITTEN) != rd(ring + R_READ)) wr(ring + R_STATE, R_SOME);
  w32_fence_write();
  return moved;
}
// (ring@ecx, samples, how many), ret 8: how many it was. For the check the game's own moves them, and what it moved
// has to be what lies where they came from
static void ring_moves(rc_ctx *c, rc_fn own, int in) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], ring = (uint32_t)c->r[1], samples = rd(sp + 4);
  const int32_t n = (int32_t)rd(sp + 8);
  if (!m || !ring_takes(ring)) {
    own(c);
    return;
  }
  if (m == W32_BOTH) {
    const uint32_t at = rd(ring + (in ? R_WRITTEN : R_READ));
    const uint32_t all = rd(ring + R_FLOATS), room = rd(ring + R_ROOM);
    float *there = in || n <= 0 ? 0 : malloc(4 * (size_t)n);
    for (int32_t k = 0; there && k < n; k++) there[k] = f32(all)[(at + (uint32_t)k) % room];
    own(c);
    int same = (uint32_t)c->r[0] <= (uint32_t)(n > 0 ? n : 0);
    for (uint32_t k = 0; same && k < (uint32_t)c->r[0]; k++)
      same = same_float(f32(samples)[k], in ? f32(all)[(at + k) % room] : there ? there[k] : f32(samples)[k]);
    w32_native_checked(&w32_native_detect, in ? "samples put in the ring" : "samples taken from the ring", same);
    free(there);
    return;
  }
  uint32_t moved = 0;
  if (rd(ring + R_STATE) != (in ? R_FULL : R_NOTHING)) {
    w32_fence_write();
    moved = ring_moved(ring, samples, n, in);
  }
  w32_guest_ret(c, moved, 8);
}
void RC_WFN(sound_ring_read)(rc_ctx *c);
void RC_WFN(sound_ring_write)(rc_ctx *c);
void RC_FN(sound_ring_read)(rc_ctx *c) { ring_moves(c, RC_WFN(sound_ring_read), 0); }
void RC_FN(sound_ring_write)(rc_ctx *c) { ring_moves(c, RC_WFN(sound_ring_write), 1); }

// --- the strongest pitch of a stretch --------------------------------------------------------------------------------
enum { D_BOUNDS = 0x5c4, D_VALUES = 0x5b0 };  // each half tone's periods, {least, most}; and what a peak's row says
static inline int any4(m4 a) {
  typedef int64_t l2 __attribute__((vector_size(16)));
  return (((l2)a)[0] | ((l2)a)[1]) != 0;
}
typedef struct {
  float value, height;
  int32_t at;
} peak_found;
static peak_found highest_peak(const float *pitches, const float *values, uint32_t from, uint32_t to) {
  peak_found best = {-1, -1, -1};
  for (uint32_t k = from; k < to;) {
    if (to - k >= 4) {  // four that are no peak, or none over the best: most of them
      const v4 here = load4(pitches + k);
      if (!any4((load4(pitches + k + 1) < here) & (load4(pitches + (int32_t)k - 1) < here) &
                (all4(best.height) < here))) {
        k += 4;
        continue;
      }
    }
    for (const uint32_t end = to - k >= 4 ? k + 4 : to; k < end; k++) {
      const float here = pitches[k];
      if (pitches[k + 1] < here && pitches[(int32_t)k - 1] < here && best.height < here)
        best = (peak_found){values[k], here, (int32_t)k};
    }
  }
  return best;
}
// (this@ecx, the lowest half tone@edx, {value, height, place}, the highest), ret 8
void RC_WFN(detection_peak)(rc_ctx *c);
void RC_FN(detection_peak)(rc_ctx *c) {
  const int m = mode();
  if (!m) {
    RC_WFN(detection_peak)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4], self = (uint32_t)c->r[1], out = rd(sp + 4);
  const int32_t low = (int32_t)c->r[2], high = (int32_t)rd(sp + 8), n = (int32_t)rd(self + D_PERIODS);
  peak_found best = {-1, -1, -1};
  if (low >= 0 && high >= 0 && high < n && low < n) {
    const uint32_t bounds = rd(self + D_BOUNDS);
    const uint32_t to = rd(bounds + 8 * (uint32_t)low - 4), from = rd(bounds + 8 * (uint32_t)high + 8);
    if (to < (uint32_t)n && from < (uint32_t)n)
      best = highest_peak(row(self, D_PITCHES), f32(rd(self + D_VALUES)), from, to);
  }
  w32_fence_read();
  if (m == W32_BOTH) {
    RC_WFN(detection_peak)(c);
    const float *own = f32(out);
    w32_native_checked(&w32_native_detect, "a stretch's highest peak",
                       same_float(own[0], best.value) && same_float(own[1], best.height) &&
                           rd(out + 8) == (uint32_t)best.at);
    return;
  }
  w32_fence_write();
  memcpy(RC32_H(out), &best, sizeof best);
  w32_guest_ret(c, out, 8);
}

// --- how long a note has been there ----------------------------------------------------------------------------------
// Of the last second's blocks, how many have the mark at 0x7b5; the first of them, the newest, says since when. The
// game goes back to each from the last one, a step at a time, so its work grows with the square of the blocks
enum { B_STILL = 0x7a0, B_FRESH = 0x7a4, B_MARKED = 0x7b5, D_PLAYED = 0xdc8 };
static void marked(rc_ctx *c, const uint32_t *a) {
  const uint32_t self = a[0], said = a[1], rate = 48000 / rd(self + D_NEW), first = rd(self + D_BLOCKS);
  const int32_t played = (int32_t)rd(self + D_PLAYED), room = (int32_t)rd(self + D_BLOCK_ROOM);
  const int32_t of = played < (int32_t)rate ? played : (int32_t)rate;
  int32_t at = (int32_t)rd(self + D_BLOCK_LAST), count = 0;
  double since = 0;
  (void)c;
  if (*byte(said + B_MARKED) == 1) count = 1, since = f64(said + B_TIME);
  for (int32_t k = 0; k < of; k++, at = at ? at - 1 : room - 1) {
    const uint32_t one = first + (uint32_t)at * B_SIZE;
    if (!*byte(one + B_MARKED)) continue;
    if (count++ < 1) since = f64(one + B_TIME);
  }
  if (!count) return;
  if ((float)(f64(said + B_TIME) - since) < 0x1.99999ap-3) *byte(said + B_FRESH) = 1;
  if (count >= 5) wr(said + B_STILL, (uint32_t)count);
}
// (this@edi, what is said of the block, or none), ret 4
void RC_WFN(detection_marked)(rc_ctx *c);
void RC_FN(detection_marked)(rc_ctx *c) {
  const int m = mode();
  const uint32_t a[] = {(uint32_t)c->r[7], rd((uint32_t)c->r[4] + 4)}, room = rd(a[0] + D_BLOCK_ROOM);
  if (!m || !rd(a[0] + D_NEW) || room - 1 > 0xffff || rd(a[0] + D_BLOCK_LAST) >= room) {
    RC_WFN(detection_marked)(c);
    return;
  }
  if (m == W32_BOTH) {
    both(c, "the blocks marked", &(piece){a[1], B_SIZE}, a[1] != 0, RC_WFN(detection_marked), marked, a, 0);
    return;
  }
  w32_fence_write();
  if (a[1]) marked(c, a);
  w32_fence_read();
  w32_guest_ret(c, (uint32_t)c->r[0], 4);
}

// --- what is left of each note ---------------------------------------------------------------------------------------
// Three numbers for each of 128 notes, by the list of those just found: how strong it is of late, its strongest in this
// stretch, and a height that sinks from the strongest there was
enum { D_HELD = 0x12d8, D_TOPS = 0x12ec, D_FALLING = 0x1300, D_HIGHEST = 0x1328, D_SURE = 0xd38 };
enum { B_NOTES = 0x1c, B_NOTE_COUNT = 0xbc, NOTES = 128, NOTES_FOUND = 20 };
static void notes_by_number(uint32_t list, int8_t which[NOTES]) {  // each note's first place in the list, or -1
  memset(which, -1, NOTES);
  for (int32_t k = (int32_t)rd(list + B_NOTE_COUNT) - 1; k >= 0; k--) {
    const uint32_t note = rd(list + B_NOTES + 8 * (uint32_t)k);
    if (note < NOTES) which[note] = (int8_t)k;
  }
}
static void notes_left(rc_ctx *c, const uint32_t *a) {
  const uint32_t self = a[0], found = a[1], last = rd(self + D_BLOCKS) + rd(self + D_BLOCK_LAST) * B_SIZE;
  float *held = f32(rd(self + D_HELD)), *tops = f32(rd(self + D_TOPS));
  (void)c;
  if (*f32(self + D_LOUDEST) < FULL || *f32(self + D_SURE) < 50.0f) {
    for (int32_t k = 0; k < (int32_t)rd(self + D_HELD + 4); k++) held[k] = 0;
    for (int32_t k = 0; k < (int32_t)rd(self + D_TOPS + 4); k++) tops[k] = 0;
    return;
  }
  float *falling = f32(rd(self + D_FALLING)), highest = 0;
  int8_t now[NOTES], then[NOTES];
  notes_by_number(found, now), notes_by_number(last, then);
  for (uint32_t k = 0; k < NOTES; k++) {
    if (now[k] < 0) {
      const float step = falling[k] * 0x1.47ae14p-7f;
      falling[k] -= 1 > step ? 1 : step;
      held[k] = tops[k] = 0;
    } else {
      const float s = *f32(found + B_NOTES + 4 + 8 * (uint32_t)now[k]);
      if (s > tops[k]) tops[k] = s;
      falling[k] = falling[k] < s ? s : falling[k] - 1;
      if (held[k] < s) held[k] = s;
      else if (then[k] < 0) held[k] = (float)(held[k] - ((double)held[k] - s) * 0.5);
      else held[k] = (float)(held[k] - fabsf(*f32(last + B_NOTES + 4 + 8 * (uint32_t)then[k]) - s) * 0.5);
    }
    if (falling[k] > highest) highest = falling[k];
  }
  *f32(self + D_HIGHEST) = highest;
}
// (this, the notes just found), ret 8
void RC_WFN(detection_notes_left)(rc_ctx *c);
void RC_FN(detection_notes_left)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], a[] = {rd(sp + 4), rd(sp + 8)}, self = a[0];
  if (!m || (int32_t)rd(a[1] + B_NOTE_COUNT) > NOTES_FOUND || rd(self + D_BLOCK_LAST) >= rd(self + D_BLOCK_ROOM) ||
      (int32_t)rd(rd(self + D_BLOCKS) + rd(self + D_BLOCK_LAST) * B_SIZE + B_NOTE_COUNT) > NOTES_FOUND) {
    RC_WFN(detection_notes_left)(c);
    return;
  }
  if (m == W32_BOTH) {
    const uint32_t n = rd(self + D_HELD + 4), k = rd(self + D_TOPS + 4);
    const piece p[] = {{rd(self + D_HELD), 4 * (n > NOTES ? n : NOTES)},
                       {rd(self + D_TOPS), 4 * (k > NOTES ? k : NOTES)},
                       {rd(self + D_FALLING), 4 * NOTES},
                       {self + D_HIGHEST, 4}};
    both(c, "what is left of the notes", p, 4, RC_WFN(detection_notes_left), notes_left, a, 0);
    return;
  }
  w32_fence_write();
  notes_left(c, a);
  w32_fence_read();
  w32_guest_ret(c, (uint32_t)c->r[0], 8);
}

// --- the engine's shared strings ------------------------------------------------------------------------------------
// (No sum of the detection's, but as small a thing.) Every name the engine keeps is in one table once: 513 lists of
// texts by a number made of the characters, under a lock whose owner and depth the game keeps after it. A text has its
// length in the two bytes at -4
enum { TEXT_LISTS = 513, TEXT_LIST = 12 };
static uint32_t text_find(uint32_t table, uint32_t text, uint32_t length) {
  const signed char *t = RC32_H(text);
  uint32_t hash = 0, k = length & ~3u;
  for (; k; k--) hash = hash * 33 + (uint32_t)*t++;
  while (*t) hash = hash * 33 + (uint32_t)*t++;
  const uint32_t list = table + TEXT_LIST * (hash % TEXT_LISTS), first = rd(list), n = (rd(list + 4) - first) >> 2;
  for (k = 0; k < n; k++) {
    const uint32_t one = rd(first + 4 * k);
    uint16_t its;
    if (one == text) return one;
    if (!one || (memcpy(&its, RC32_H(one - 4), 2), its != length)) continue;
    if (!strcmp((const char *)RC32_H(one), (const char *)RC32_H(text))) return one;
  }
  return 0;
}
// (table@eax, text, its length), ret 8: the table's own of the same text, or none
void RC_WFN(shared_text_find)(rc_ctx *c);
void RC_FN(shared_text_find)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], table = (uint32_t)c->r[0], text = rd(sp + 4), length = rd(sp + 8);
  if (!m) {
    RC_WFN(shared_text_find)(c);
    return;
  }
  const uint32_t lock = table + RC_OFF(shared_text_lock);
  w32_cs_enter(c, lock);
  if (m == W32_BOTH) {  // (the game's own takes the lock once more)
    const uint32_t found = text_find(table, text, length);
    RC_WFN(shared_text_find)(c);
    w32_native_checked(&w32_native_detect, "a shared text", (uint32_t)c->r[0] == found);
    w32_cs_leave(lock);
    return;
  }
  wr(lock + RC_OFF(cs_lock_depth), rd(lock + RC_OFF(cs_lock_depth)) + 1);
  wr(lock + RC_OFF(cs_lock_owner), *w32_teb(c, RC32_TEB_TID));
  const uint32_t found = text_find(table, text, length), depth = rd(lock + RC_OFF(cs_lock_depth)) - 1;
  wr(lock + RC_OFF(cs_lock_depth), depth);
  if (!depth) wr(lock + RC_OFF(cs_lock_owner), 0);
  w32_cs_leave(lock);
  w32_guest_ret(c, found, 8);
}
