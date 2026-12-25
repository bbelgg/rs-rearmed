// Override module `loops`: the note detection's spectra and two of its loops, and the longest loops of the game's own
// thread, native (busy.h has the switch, RS_NATIVE_LOOPS, and the memory order). Learn & Play has its counterparts in
// win-x86/shims/win32_spectrum.c and win32_loops.c, by its own arithmetic; here each does the Mac game's sums, in its
// order, and gives its bits.
//
// Four samples at a time where the game takes one. A sum that isn't a number is made again as the processor of the game
// makes it (rc_sse.h): arm64's default NaN has the other sign, and of two NaNs the first operand's is kept.
//
// Memory order. The note detection's thread works on buffers of its own; nothing here waits for another thread or tells
// it something by the order of two writes. The crowd is the game's thread's own. A look-up writes nothing, and goes
// from a pointer to what it leads to, which arm64 reads in that order without a fence. For a request's answer another
// thread may set the mark after the text: the text is left to the game's own function, behind a fence.
#include <math.h>
#include <pthread.h>

#include "busy.h"
#include "rc_sse.h"

static busy_part part = {"RS_NATIVE_LOOPS", "the note detection's spectra and the loops", -1};

typedef float v4 __attribute__((vector_size(16), aligned(4), may_alias));
typedef uint32_t u4 __attribute__((vector_size(16), aligned(4), may_alias));
typedef int32_t i4 __attribute__((vector_size(16)));
#if defined(__clang__)
#define MIX(a, b, i, j, k, l) __builtin_shufflevector(a, b, i, j, k, l)
#else
#define MIX(a, b, i, j, k, l) __builtin_shuffle(a, b, (i4){i, j, k, l})
#endif
static inline v4 at4(const float *p) { return *(const v4 *)p; }
static inline void to4(float *p, v4 v) { *(v4 *)p = v; }
static inline v4 all4(float f) { return (v4){f, f, f, f}; }
static inline int nan4(v4 v) {
  const i4 n = v != v;
  const rc_v128 q = (rc_v128)n;
  return (q[0] | q[1]) != 0;
}
// One operation of the game's: its result, a NaN as its processor makes it
static inline float add(float a, float b) { return rc_xnanf(a + b, a, b); }
static inline float sub(float a, float b) { return rc_xnanf(a - b, a, b); }
static inline float mul(float a, float b) { return rc_xnanf(a * b, a, b); }

static inline const uint8_t *ptr_at(const void *p, size_t at) {
  return *(const uint8_t *const *)((const uint8_t *)p + at);
}
static inline float *floats_at(const void *p, size_t at) { return *(float *const *)((const uint8_t *)p + at); }
static inline int32_t i32_at(const void *p, size_t at) { return *(const int32_t *)((const uint8_t *)p + at); }
static inline float f32_at(const void *p, size_t at) { return *(const float *)((const uint8_t *)p + at); }

// --- the transform ---------------------------------------------------------------------------------------------------
// dsp_fft(work, n, back, re, im, out_re, out_im): radix 2, the places turned round first. The turning factors of a
// step come one from the two before it, as the game makes them: they are the same for every block of the step and every
// call, so they are made once.
#define FFT_BITS 16  // the game has tables of the turned places up to here
static float factors[2][2][1 << FFT_BITS];  // back, the imaginary part, half + j: those of the step of blocks of 2 half
static int factors_made[2];                 // up to which step
static pthread_mutex_t factors_lock = PTHREAD_MUTEX_INITIALIZER;
static void factors_make(int back, int bits) {
  // (by pointers: a compiler would make one call of the two, which isn't what the game calls)
  static float (*volatile const sine)(float) = sinf, (*volatile const cosine)(float) = cosf;
  pthread_mutex_lock(&factors_lock);
  for (int s = factors_made[back]; s < bits; s++) {
    const int half = 1 << s;
    const float angle = (back ? -0x1.921fb6p+2f : 0x1.921fb6p+2f) / (float)(2 * half), twice = angle * -2.0f;
    float im2 = sine(twice), im1 = sine(-angle), re2 = cosine(twice), re1 = cosine(angle);
    const float by = re1 + re1;
    float *re = factors[back][0] + half, *im = factors[back][1] + half;
    for (int j = 0; j < half; j++) {
      const float r = by * re1 - re2, i = by * im1 - im2;
      re2 = re1, re1 = re[j] = r, im2 = im1, im1 = im[j] = i;
    }
    __atomic_store_n(&factors_made[back], s + 1, __ATOMIC_RELEASE);
  }
  pthread_mutex_unlock(&factors_lock);
}
// All numbers, and small enough that no sum of a transform is too large for a float: none can be a NaN
static int calm(const float *p, uint32_t n) {
  u4 top = {0};
  for (uint32_t i = 0; i < n; i += 4) {
    const u4 v = *(const u4 *)(p + i) & 0x7fffffffu, more = (u4)(v > top);
    top = (v & more) | (top & ~more);
  }
  return top[0] < 0x71800000u && top[1] < 0x71800000u && top[2] < 0x71800000u && top[3] < 0x71800000u;  // 2^100
}
typedef struct { v4 re, im; } c4;
// A pair of a block: b turned, then a + b and a - b
#define PAIR(a, b, w)                                                 \
  do {                                                                \
    const c4 t = {w.re * b.re - w.im * b.im, b.re * w.im + b.im * w.re}; \
    b.re = a.re - t.re, b.im = a.im - t.im;                           \
    a.re = t.re + a.re, a.im = t.im + a.im;                           \
  } while (0)
static void steps_calm(uint32_t n, int bits, const float *wr, const float *wi, float *re, float *im) {
  // blocks of 2 and of 4, n being 8 at least
  const c4 w1 = {all4(wr[1]), all4(wi[1])}, w2 = {{wr[2], wr[3], wr[2], wr[3]}, {wi[2], wi[3], wi[2], wi[3]}};
  for (uint32_t i = 0; i < n; i += 8) {
    const v4 r0 = at4(re + i), r1 = at4(re + i + 4), i0 = at4(im + i), i1 = at4(im + i + 4);
    c4 a = {MIX(r0, r1, 0, 2, 4, 6), MIX(i0, i1, 0, 2, 4, 6)}, b = {MIX(r0, r1, 1, 3, 5, 7), MIX(i0, i1, 1, 3, 5, 7)};
    PAIR(a, b, w1);
    c4 c = {MIX(a.re, b.re, 0, 4, 2, 6), MIX(a.im, b.im, 0, 4, 2, 6)};
    c4 d = {MIX(a.re, b.re, 1, 5, 3, 7), MIX(a.im, b.im, 1, 5, 3, 7)};
    PAIR(c, d, w2);
    to4(re + i, MIX(c.re, d.re, 0, 1, 4, 5)), to4(re + i + 4, MIX(c.re, d.re, 2, 3, 6, 7));
    to4(im + i, MIX(c.im, d.im, 0, 1, 4, 5)), to4(im + i + 4, MIX(c.im, d.im, 2, 3, 6, 7));
  }
  uint32_t half = 4;
  int s = 2;
  // two steps in one go over the numbers
  for (; s + 1 < bits; s += 2, half *= 4)
    for (uint32_t at = 0; at < n; at += 4 * half)
      for (uint32_t j = 0; j < half; j += 4) {
        float *r = re + at + j, *i = im + at + j;
        const c4 u = {at4(wr + half + j), at4(wi + half + j)};
        const c4 v = {at4(wr + 2 * half + j), at4(wi + 2 * half + j)};
        const c4 z = {at4(wr + 3 * half + j), at4(wi + 3 * half + j)};
        c4 a = {at4(r), at4(i)}, b = {at4(r + half), at4(i + half)};
        c4 c = {at4(r + 2 * half), at4(i + 2 * half)}, d = {at4(r + 3 * half), at4(i + 3 * half)};
        PAIR(a, b, u);
        PAIR(c, d, u);
        PAIR(a, c, v);
        PAIR(b, d, z);
        to4(r, a.re), to4(i, a.im), to4(r + half, b.re), to4(i + half, b.im);
        to4(r + 2 * half, c.re), to4(i + 2 * half, c.im), to4(r + 3 * half, d.re), to4(i + 3 * half, d.im);
      }
  if (s < bits)
    for (uint32_t j = 0; j < half; j += 4) {
      const c4 u = {at4(wr + half + j), at4(wi + half + j)};
      c4 a = {at4(re + j), at4(im + j)}, b = {at4(re + half + j), at4(im + half + j)};
      PAIR(a, b, u);
      to4(re + j, a.re), to4(im + j, a.im), to4(re + half + j, b.re), to4(im + half + j, b.im);
    }
}
static void steps_any(uint32_t n, const float *wr, const float *wi, float *re, float *im) {
  for (uint32_t half = 1; half < n; half *= 2)
    for (uint32_t at = 0; at < n; at += 2 * half)
      for (uint32_t j = 0; j < half; j++) {
        float *r = re + at + j, *i = im + at + j;
        const float w = wr[half + j], x = wi[half + j];
        const float tr = sub(mul(w, r[half]), mul(x, i[half])), ti = add(mul(r[half], x), mul(i[half], w));
        r[half] = sub(r[0], tr), i[half] = sub(i[0], ti);
        r[0] = add(tr, r[0]), i[0] = add(ti, i[0]);
      }
}
static int fft_known(const void *work, int32_t n, const float *out_re, const float *out_im) {
  const uintptr_t a = (uintptr_t)out_re, b = (uintptr_t)out_im;
  return work && n >= 2 && n <= 1 << FFT_BITS && !(n & (n - 1)) && (a < b ? b - a : a - b) >= (uintptr_t)n * 4;
}
static void fft(const void *work, int32_t n, int back, const float *re, const float *im, float *out_re, float *out_im) {
  const int bits = __builtin_ctz((unsigned)n);
  const int32_t *to = ((const int32_t *const *)ptr_at(work, 0))[bits - 1];
  back = back != 0;
  if (__atomic_load_n(&factors_made[back], __ATOMIC_ACQUIRE) < bits) factors_make(back, bits);
  // (as whole numbers: a NaN goes through as it is)
  const uint32_t *r = (const uint32_t *)re, *i = (const uint32_t *)im;
  uint32_t *or = (uint32_t *)out_re, *oi = (uint32_t *)out_im;
  if (!im) memset(out_im, 0, (size_t)n * 4);
  for (int32_t k = 0; k < n; k++) {
    or[to[k]] = r[k];
    if (im) oi[to[k]] = i[k];
  }
  const float *wr = factors[back][0], *wi = factors[back][1];
  if (n >= 8 && calm(out_re, (uint32_t)n) && (!im || calm(out_im, (uint32_t)n)))
    steps_calm((uint32_t)n, bits, wr, wi, out_re, out_im);
  else steps_any((uint32_t)n, wr, wi, out_re, out_im);
  if (back) {
    const float by = 1.0f / (float)n;
    for (int32_t k = 0; k < n / 4 * 4; k++) out_re[k] = mul(out_re[k], by), out_im[k] = mul(out_im[k], by);
  }
}
void RC_FN(dsp_fft)(rc_ctx *c) {
  const int mode = busy_mode(&part);
  OV_ARGS_OF(dsp_fft, a, c);
  const void *work = OV_PTR(a, void);
  const int32_t n = OV_I32(a);
  const int back = (uint8_t)OV_U32(a);
  const float *re = OV_PTR(a, float), *im = OV_PTR(a, float);
  float *out_re = OV_PTR(a, float), *out_im = OV_PTR(a, float);
  if (mode == BUSY_OWN || !fft_known(work, n, out_re, out_im)) {
    BUSY_GAMES(dsp_fft, c);
    return;
  }
  float *was = mode == BUSY_BOTH ? malloc((size_t)n * 8) : NULL;
  busy_enter();
  if (was) {
    fft(work, n, back, re, im, was, was + n);
    busy_leave();
    BUSY_GAMES(dsp_fft, c);
    busy_enter();
    busy_checked(&part, "a transform", !memcmp(was, out_re, (size_t)n * 4) && !memcmp(was + n, out_im, (size_t)n * 4));
    busy_leave();
    free(was);
    return;
  }
  fft(work, n, back, re, im, out_re, out_im);
  busy_leave();
  ov_ret_void(c);
}

// --- a spectrum ------------------------------------------------------------------------------------------------------
// dsp_spectrum(spectra, sound, -, out, -, re, im, rooted): the sound through a window; the power at each frequency of
// the transform before (or of re and im, made anew), to the third root if asked; the transform of that. Then a second
// copy, stretched to twice its length, is taken from the first, and what is below 0 is 0.
typedef v4 (*pow4)(v4, v4);
static void powers(float *to, const float *re, const float *im, uint32_t n4, int rooted) {
  const pow4 pow_ = rooted ? *(const pow4 *)(uintptr_t)RC_GA(la_vpowf) : NULL;  // the import's place
  v4 third;
  memcpy(&third, (const void *)(uintptr_t)RC_GA(dsp_third), 16);
  for (uint32_t k = 0; k < n4; k++, to += 4, re += 4, im += 4) {
    const v4 r = at4(re), i = at4(im);
    v4 p = i * i + r * r;
    if (__builtin_expect(nan4(p), 0))
      for (int j = 0; j < 4; j++) p[j] = add(mul(i[j], i[j]), mul(r[j], r[j]));
    to4(to, rooted ? pow_(p, third) : p);
  }
}
static inline v4 not_below_0(v4 v) {  // maxps of 0 and v: v where it is a NaN or a zero
  const i4 below = v < (v4){0};
  return (v4)((u4)v & ~(u4)below);
}
static void second_taken(float *out, const float *half, int32_t n) {
  int32_t k = 0;
  for (; k + 4 <= n; k += 4) {
    const float *h = half + k / 2;
    const v4 a = {h[0], h[0], h[1], h[1]}, b = {0, h[1], 0, h[2]}, o = at4(out + k);
    const v4 mean = (a + b) * -0.5f + o, less = o - a, r = MIX(less, mean, 0, 5, 2, 7);
    if (__builtin_expect(nan4(r), 0)) break;
    to4(out + k, r);
  }
  for (; k < n; k++)
    out[k] = k & 1 ? add(mul(add(half[k / 2], half[k / 2 + 1]), -0.5f), out[k]) : sub(out[k], half[k / 2]);
}
typedef struct {  // what a spectrum is put in, and a sound
  void *own;
  float *at;
  int32_t n;
} dsp_block;
static void spectrum(rc_ctx *c, uint8_t *s, const dsp_block *sound, dsp_block *out, dsp_block *re, dsp_block *im,
                     int rooted) {
  const int32_t n = i32_at(s, 0), used = sound->n;
  float *work = floats_at(s, RC_OFF(dsp_sound));
  memcpy(work, sound->at, (size_t)used * 4);
  *(int32_t *)(s + RC_OFF(dsp_sound_count)) = used;
  busy_leave();
  c->r[4] -= 8;  // (the stack as the game's calls have it)
  c->r[7] = 2, c->r[6] = (uint64_t)(uintptr_t)work, c->r[2] = (uint32_t)n;
#if defined(__aarch64__)  // the module dsp's, or its translation where that module isn't in the program
  {
    void RC_FN(dsp_analysis_window)(rc_ctx *);
    const uint64_t back = RC_A(0x10010bc1eull);
    c->r[4] -= 8;
    memcpy((void *)(uintptr_t)c->r[4], &back, 8);
    RC_FN(dsp_analysis_window)(c);
  }
#else
  busy_call(c, RC_GA(dsp_analysis_window), 0x10010bc1eull);
#endif
  busy_enter();
  *(dsp_block **)(s + RC_OFF(dsp_re_now)) = re ? re : (dsp_block *)(s + RC_OFF(dsp_re));
  *(dsp_block **)(s + RC_OFF(dsp_im_now)) = im ? im : (dsp_block *)(s + RC_OFF(dsp_im));
  if (re || im) {
    busy_leave();
    c->r[7] = (uint64_t)(uintptr_t)s, c->r[6] = (uint64_t)(uintptr_t)(s + RC_OFF(dsp_sound) - 8), c->r[2] = 0;
    c->r[1] = (uint64_t)(uintptr_t)re, c->r[8] = (uint64_t)(uintptr_t)im;
    busy_call(c, RC_GA(dsp_forward), 0x10010bc5eull);
    busy_enter();
  }
  c->r[4] += 8;
  const dsp_block *r = (const dsp_block *)ptr_at(s, RC_OFF(dsp_re_now));
  const dsp_block *i = (const dsp_block *)ptr_at(s, RC_OFF(dsp_im_now));
  float *last = floats_at(s, RC_OFF(dsp_re) + 8);
  powers(floats_at(s, RC_OFF(dsp_sound)), r->at, i->at, (uint32_t)n / 4, rooted);
  fft(ptr_at(s, RC_OFF(dsp_fft_work)), i32_at(s, 0), 0, floats_at(s, RC_OFF(dsp_sound)), NULL, last,
      floats_at(s, RC_OFF(dsp_im) + 8));
  const int32_t lags = i32_at(s, RC_OFF(dsp_lags)), many = lags == -1 ? i32_at(s, RC_OFF(dsp_re_count)) : lags;
  memcpy(out->at, last, (size_t)many * 4);
  out->n = many;
  if (!rooted) return;
  float *half = floats_at(s, RC_OFF(dsp_half));
  const uint32_t n8 = (uint32_t)n / 4 >> 1;
  for (uint32_t k = 0; k < n8; k++) {
    const v4 v = not_below_0(at4(out->at + 4 * k));
    to4(half + 4 * k, v), to4(out->at + 4 * k, v);
  }
  second_taken(out->at, half, lags);
  for (uint32_t k = 0; k < n8; k++) to4(out->at + 4 * k, not_below_0(at4(out->at + 4 * k)));
}
void RC_FN(dsp_spectrum)(rc_ctx *c) {
  OV_ARGS_OF(dsp_spectrum, a, c);
  uint8_t *s = OV_PTR(a, uint8_t);
  const dsp_block *sound = OV_PTR(a, dsp_block);
  (void)OV_U64(a);
  dsp_block *out = OV_PTR(a, dsp_block);
  (void)OV_U64(a);
  dsp_block *re = OV_PTR(a, dsp_block), *im = OV_PTR(a, dsp_block);
  const int rooted = (uint8_t)OV_U32(a);
  const int mode = busy_mode(&part);
  busy_enter();
  const int32_t n = i32_at(s, 0);
  const float *const last = floats_at(s, RC_OFF(dsp_re) + 8), *const last_im = floats_at(s, RC_OFF(dsp_im) + 8);
  const int known = n >= 8 && fft_known(ptr_at(s, RC_OFF(dsp_fft_work)), n, last, last_im);
  busy_leave();
  if (mode != BUSY_NATIVE || !known) {  // (compared by its transform: dsp_fft)
    BUSY_GAMES(dsp_spectrum, c);
    return;
  }
  busy_enter();
  spectrum(c, s, sound, out, re, im, rooted);
  busy_leave();
  ov_ret_void(c);
}

// --- the detection's last second -------------------------------------------------------------------------------------
// note_repeats(detector, block): of the blocks of the last second, a ring, how many are marked, the newest first; the
// block has it if there are five, and a mark if the last of them was less than a fifth of a second before.
static int repeats(const uint8_t *d, const uint8_t *block, int *soon) {
  const uint32_t step = *(const uint32_t *)(d + RC_OFF(detector_step));
  const int32_t second = (int32_t)(48000u / step), kept = i32_at(d, RC_OFF(detector_count));
  const int32_t n = kept < second ? kept : second;
  const int32_t size = i32_at(d, RC_OFF(detector_room));
  const uint8_t *ring = ptr_at(d, RC_OFF(detector_blocks));
  int32_t at = i32_at(d, RC_OFF(detector_newest)), found = 0;
  double last = 0;
  if (block[RC_OFF(block_marked)]) last = *(const double *)(block + RC_OFF(block_time)), found = 1;
  for (int32_t k = 0; k < n; k++) {
    if (k) at = (at > 0 ? at : size) - 1;
    const uint8_t *b = ring + (int64_t)at * RC_OFF(block_size);
    if (!b[RC_OFF(block_marked)]) continue;
    if (found++ <= 0) last = *(const double *)(b + RC_OFF(block_time));
  }
  *soon = found && 0.2f > (float)(*(const double *)(block + RC_OFF(block_time)) - last);
  return found;
}
void RC_FN(note_repeats)(rc_ctx *c) {
  OV_ARGS_OF(note_repeats, a, c);
  const uint8_t *d = OV_PTR(a, uint8_t);
  uint8_t *block = OV_PTR(a, uint8_t);
  const int mode = busy_mode(&part);
  if (mode == BUSY_OWN || !block || !*(const uint32_t *)(d + RC_OFF(detector_step))) {
    BUSY_GAMES(note_repeats, c);
    return;
  }
  busy_enter();
  int soon;
  const int found = repeats(d, block, &soon);
  if (mode == BUSY_BOTH) {
    const uint8_t mark = soon ? 1 : block[RC_OFF(block_soon)];
    const int32_t many = found >= 5 ? found : i32_at(block, RC_OFF(block_repeats));
    busy_leave();
    BUSY_GAMES(note_repeats, c);
    busy_enter();
    busy_checked(&part, "a note's repeats",
                 mark == block[RC_OFF(block_soon)] && many == i32_at(block, RC_OFF(block_repeats)));
    busy_leave();
    return;
  }
  if (soon) block[RC_OFF(block_soon)] = 1;
  if (found >= 5) *(int32_t *)(block + RC_OFF(block_repeats)) = found;
  busy_leave();
  ov_ret_void(c);
}

// --- how loud each note is -------------------------------------------------------------------------------------------
// note_levels(detector, block): three rows of the 128 notes' levels: the last (it falls slowly by the level of the
// newest block), the loudest while it sounds, and one that falls by 1 a block, or 0.01 of itself; and the highest of
// those. Too quiet or too unsure: the first two are 0.
#define NOTES 128
#define BLOCK_ROOM 20  // the notes a block has room for
typedef struct {
  int32_t note;
  float level;
} heard;
static void levels(const uint8_t *d, const uint8_t *block, float *last, float *peak, float *slow, float *highest) {
  int8_t here[NOTES], newest[NOTES];
  memset(here, -1, sizeof here), memset(newest, -1, sizeof newest);
  const heard *h = (const heard *)(block + RC_OFF(block_notes));
  for (int32_t k = i32_at(block, RC_OFF(block_note_count)); k-- > 0;)
    if (h[k].note >= 0 && h[k].note < NOTES) here[h[k].note] = (int8_t)k;
  const int32_t at = i32_at(d, RC_OFF(detector_newest));
  const uint8_t *b = ptr_at(d, RC_OFF(detector_blocks)) + (int64_t)at * RC_OFF(block_size);
  const heard *g = (const heard *)(b + RC_OFF(block_notes));
  for (int32_t k = i32_at(b, RC_OFF(block_note_count)); k-- > 0;)
    if (g[k].note >= 0 && g[k].note < NOTES) newest[g[k].note] = (int8_t)k;
  float top = 0;
  for (int k = 0; k < NOTES; k++) {
    const float s = slow[k];
    if (here[k] < 0) {
      const float part_ = mul(s, 0x1.47ae14p-7f);
      slow[k] = sub(s, 1.0f > part_ ? 1.0f : part_);
      last[k] = peak[k] = 0;
    } else {
      const float now = h[here[k]].level, was = last[k];
      if (now > peak[k]) peak[k] = now;
      slow[k] = now > s ? now : add(s, -1.0f);
      if (now > was) {
        last[k] = now;
      } else {
        const float x = newest[k] >= 0 ? rc_f32(rc_u32f(sub(g[newest[k]].level, now)) & 0x7fffffffu) : sub(was, now);
        last[k] = add(was, mul(x, -0.5f));
      }
    }
    if (slow[k] > top) top = slow[k];
  }
  *highest = top;
}
void RC_FN(note_levels)(rc_ctx *c) {
  OV_ARGS_OF(note_levels, a, c);
  uint8_t *d = OV_PTR(a, uint8_t);
  const uint8_t *block = OV_PTR(a, uint8_t);
  const int mode = busy_mode(&part);
  busy_enter();
  const int quiet = -55.0f > f32_at(d, RC_OFF(detector_loudness)) || 50.0f > f32_at(d, RC_OFF(detector_sure));
  int known = mode != BUSY_OWN;
  if (known && !quiet) {
    const int32_t at = i32_at(d, RC_OFF(detector_newest));
    known = i32_at(block, RC_OFF(block_note_count)) <= BLOCK_ROOM &&
            i32_at(ptr_at(d, RC_OFF(detector_blocks)) + (int64_t)at * RC_OFF(block_size), RC_OFF(block_note_count)) <=
                BLOCK_ROOM;
  }
  float *last = floats_at(d, RC_OFF(detector_last)), *peak = floats_at(d, RC_OFF(detector_peak));
  float *slow = floats_at(d, RC_OFF(detector_slow)), *highest = (float *)(d + RC_OFF(detector_highest));
  if (!known || (quiet && mode == BUSY_BOTH)) {
    busy_leave();
    BUSY_GAMES(note_levels, c);
    return;
  }
  if (quiet) {
    const int32_t n = i32_at(d, RC_OFF(detector_last) + 8), m = i32_at(d, RC_OFF(detector_peak) + 8);
    if (n > 0) memset(last, 0, (size_t)n * 4);
    if (m > 0) memset(peak, 0, (size_t)m * 4);
  } else if (mode == BUSY_BOTH) {
    float copy[3][NOTES], top;
    memcpy(copy[0], last, sizeof copy[0]), memcpy(copy[1], peak, sizeof copy[1]), memcpy(copy[2], slow, sizeof copy[2]);
    levels(d, block, copy[0], copy[1], copy[2], &top);
    busy_leave();
    BUSY_GAMES(note_levels, c);
    busy_enter();
    busy_checked(&part, "the notes' levels",
                 !memcmp(copy[0], last, sizeof copy[0]) && !memcmp(copy[1], peak, sizeof copy[1]) &&
                     !memcmp(copy[2], slow, sizeof copy[2]) && !memcmp(&top, highest, 4));
    busy_leave();
    return;
  } else {
    levels(d, block, last, peak, slow, highest);
  }
  busy_leave();
  ov_ret_void(c);
}

// --- the crowd's sprites ---------------------------------------------------------------------------------------------
// They are drawn in the order of their layer (the flags' top four bits), their material, their picture and how far
// away they are, and are sorted anew each frame by one pass of insertion, which stops after 4,000 changes: a quicker
// sort would then leave another order. From one frame to the next hardly any changes place, so the time goes on
// looking: at the material and the picture only where it comes to them, fetched ahead.
#define SPRITES 2048
#define CHANGES 4000
#define HAS_PICTURE 0x4000000u
typedef struct {
  float far;
  uint32_t a, b, kept;  // (the last stays where it is when two change places)
  const uint8_t *material;
  uint8_t *picture;  // its first word: the sprite that shows it
  uint64_t e;
  uint32_t flags, kept_too;
} sprite;
_Static_assert(sizeof(sprite) == RC_OFF(sprite_size) && offsetof(sprite, far) == RC_OFF(sprite_far) &&
                   offsetof(sprite, material) == RC_OFF(sprite_material) &&
                   offsetof(sprite, picture) == RC_OFF(sprite_picture) &&
                   offsetof(sprite, flags) == RC_OFF(sprite_flags),
               "a sprite of the crowd's");
static inline uint64_t picture_of(const sprite *s) {
  return s->flags & HAS_PICTURE ? *(const uint64_t *)(s->picture + RC_OFF(picture_order)) : 0;
}
// Whether a, which comes after b, belongs before it
static inline int goes_before(const sprite *a, const sprite *b) {
  if ((a->flags ^ b->flags) >> 28) return a->flags >> 28 > b->flags >> 28;
  if (a->material != b->material) {
    const uint32_t oa = a->material ? *(const uint32_t *)(a->material + RC_OFF(material_order)) : 5;
    const uint32_t ob = b->material ? *(const uint32_t *)(b->material + RC_OFF(material_order)) : 5;
    return oa != ob ? oa < ob : (uintptr_t)a->material > (uintptr_t)b->material;
  }
  const uint64_t pa = picture_of(a), pb = picture_of(b);
  return pa != pb ? pa > pb : a->far > b->far;
}
static int crowd_sorted(sprite *s) {
  int changes = 0;
  for (int k = 1; k < SPRITES; k++) {
    if (k + 8 < SPRITES) __builtin_prefetch(s[k + 8].picture + RC_OFF(picture_order));
    for (int at = k; at && goes_before(&s[at], &s[at - 1]); at--) {
      const sprite a = s[at], b = s[at - 1];
      s[at] = b, s[at].kept = a.kept, s[at].kept_too = a.kept_too;
      s[at - 1] = a, s[at - 1].kept = b.kept, s[at - 1].kept_too = b.kept_too;
      if (changes == CHANGES) return changes;
      changes++;
    }
  }
  return changes;
}
void RC_FN(crowd_sort)(rc_ctx *c) {
  OV_ARGS_OF(crowd_sort, a, c);
  const uint8_t *crowd = OV_PTR(a, uint8_t);
  const int mode = busy_mode(&part);
  if (mode == BUSY_OWN) {
    BUSY_GAMES(crowd_sort, c);
    return;
  }
  busy_enter();
  sprite *s = (sprite *)(uintptr_t)ptr_at(crowd, RC_OFF(crowd_sprites));
  const int on = crowd[RC_OFF(crowd_shown)];
  sprite *was = on && mode == BUSY_BOTH ? malloc(SPRITES * sizeof *was) : NULL;
  if (was) {
    memcpy(was, s, SPRITES * sizeof *was);
    crowd_sorted(was);
    busy_leave();
    BUSY_GAMES(crowd_sort, c);
    busy_enter();
    busy_checked(&part, "the crowd's order", !memcmp(was, s, SPRITES * sizeof *was));
    busy_leave();
    free(was);
    return;
  }
  if (on && crowd_sorted(s))
    for (int k = 0; k < SPRITES; k++) *(sprite **)s[k].picture = &s[k];
  busy_leave();
  ov_ret_void(c);
}

// --- short look-ups, asked for all the time --------------------------------------------------------------------------
// mesh_stream_of(mesh's streams, name, number): the place of the stream of that meaning, or -1
typedef struct {
  uint64_t a;
  const void *name;
  uint32_t number, b;
} meaning;
void RC_FN(mesh_stream_of)(rc_ctx *c) {
  OV_ARGS_OF(mesh_stream_of, a, c);
  const uint8_t *streams = OV_PTR(a, uint8_t);
  const void *const *name = OV_PTR(a, const void *);
  const uint32_t number = OV_U32(a);
  const int mode = busy_mode(&part);
  if (mode == BUSY_OWN) {
    BUSY_GAMES(mesh_stream_of, c);
    return;
  }
  busy_enter();
  // (the number before where they are, as the game reads them)
  const uint32_t *many = (const uint32_t *)(ptr_at(streams, RC_OFF(streams_format)) + RC_OFF(format_count));
  const uint32_t n = __atomic_load_n(many, __ATOMIC_ACQUIRE);
  uint32_t found = 0xffffffffu;
  if (n) {
    const meaning *m = (const meaning *)ptr_at(streams, RC_OFF(streams_meanings));
    const void *const wanted = *name;
    for (uint32_t k = 0; k < n; k++)
      if (m[k].name == wanted && m[k].number == number) {
        found = k;
        break;
      }
  }
  busy_leave();
  if (mode == BUSY_BOTH) {
    BUSY_GAMES(mesh_stream_of, c);
    busy_checked(&part, "a mesh's stream", (uint32_t)c->r[0] == found);
    return;
  }
  ov_ret_u32(c, found);
}

// A std::map by a number: the node that has it, or null
static const uint8_t *tree_node(const uint8_t *tree, uint32_t key) {
  const uint8_t *found = NULL;
  for (const uint8_t *n = ptr_at(tree, RC_OFF(tree_parent)); n;) {
    if (*(const uint32_t *)(n + RC_OFF(tree_key)) >= key) found = n, n = ptr_at(n, RC_OFF(tree_left));
    else n = ptr_at(n, RC_OFF(tree_right));
  }
  return found && *(const uint32_t *)(found + RC_OFF(tree_key)) <= key ? found : NULL;
}
void RC_FN(numbered_find)(rc_ctx *c) {
  OV_ARGS_OF(numbered_find, a, c);
  const uint8_t *of = OV_PTR(a, uint8_t);
  const uint32_t key = OV_U32(a);
  const int mode = busy_mode(&part);
  if (mode == BUSY_OWN) {
    BUSY_GAMES(numbered_find, c);
    return;
  }
  busy_enter();
  const uint8_t *n = tree_node(of + RC_OFF(numbered_tree), key);
  const uint64_t value = n ? (uint64_t)(uintptr_t)ptr_at(n, RC_OFF(tree_value)) : 0;
  busy_leave();
  if (mode == BUSY_BOTH) {
    BUSY_GAMES(numbered_find, c);
    busy_checked(&part, "what a number stands for", c->r[0] == value);
    return;
  }
  ov_ret_u64(c, value);
}
// numbered_or_made(of, thing): what `of` has for the thing's number. The game's own makes it where there is none.
void RC_FN(numbered_or_made)(rc_ctx *c) {
  OV_ARGS_OF(numbered_or_made, a, c);
  const uint8_t *of = OV_PTR(a, uint8_t), *thing = OV_PTR(a, uint8_t);
  const int mode = busy_mode(&part);
  if (mode == BUSY_OWN) {
    BUSY_GAMES(numbered_or_made, c);
    return;
  }
  busy_enter();
  const uint8_t *n = tree_node(of + RC_OFF(made_tree), *(const uint32_t *)(thing + RC_OFF(thing_number)));
  const uint64_t value = n ? (uint64_t)(uintptr_t)ptr_at(n, RC_OFF(tree_value)) : 0;
  busy_leave();
  if (!n || mode == BUSY_BOTH) {
    BUSY_GAMES(numbered_or_made, c);
    if (n) busy_checked(&part, "what was made for a number", c->r[0] == value);
    return;
  }
  ov_ret_u64(c, value);
}
// sphere_followed(followers, object, key): an object's sphere, and the one its follower has. They are nearly always the
// same, and there is nothing to do; if not, the game's own does it.
void RC_FN(sphere_followed)(rc_ctx *c) {
  OV_ARGS_OF(sphere_followed, a, c);
  const uint8_t *of = OV_PTR(a, uint8_t);
  const uint8_t *const *object = OV_PTR(a, const uint8_t *);
  const uint64_t *key = OV_PTR(a, uint64_t);
  if (busy_mode(&part) != BUSY_NATIVE) {  // (nothing to compare: what the native one does is nothing)
    BUSY_GAMES(sphere_followed, c);
    return;
  }
  busy_enter();
  const uint8_t *found = NULL, *n = ptr_at(of, RC_OFF(followers_tree) + RC_OFF(tree_parent));
  if (n) {
    const uint64_t wanted = *key;
    while (n) {
      if (*(const uint64_t *)(n + RC_OFF(tree_key)) >= wanted) found = n, n = ptr_at(n, RC_OFF(tree_left));
      else n = ptr_at(n, RC_OFF(tree_right));
    }
    if (found && *(const uint64_t *)(found + RC_OFF(tree_key)) > wanted) found = NULL;
  }
  const uint8_t *f = found ? ptr_at(found, RC_OFF(tree_value)) : NULL;
  int same = 1;
  if (f) {
    const float *s = (const float *)(*object + RC_OFF(followed_sphere));
    const float *had = (const float *)(f + RC_OFF(follower_centre));
    same = had[0] == s[0] && had[1] == s[1] && had[2] == s[2] && f32_at(f, RC_OFF(follower_radius)) == s[3];
  }
  busy_leave();
  if (same) ov_ret_void(c);
  else BUSY_GAMES(sphere_followed, c);
}

// steam_request_of(requests, number, string): whether that request's answer has come, and the string is it. Asked of
// every pack of the shop's in turn, and nearly always there is none.
void RC_FN(steam_request_of)(rc_ctx *c) {
  OV_ARGS_OF(steam_request_of, a, c);
  const uint8_t *steam = OV_PTR(a, uint8_t);
  const uint32_t number = OV_U32(a);
  const int mode = busy_mode(&part);
  if (mode == BUSY_OWN) {
    BUSY_GAMES(steam_request_of, c);
    return;
  }
  busy_enter();
  const uint8_t *const *k = (const uint8_t *const *)ptr_at(steam, RC_OFF(requests));
  const uint8_t *const *end = (const uint8_t *const *)ptr_at(steam, RC_OFF(requests) + 8);
  while (k != end && !(*k && *(const uint32_t *)*k == number && (*k)[RC_OFF(request_answered)])) k++;
  const int found = k != end;
  busy_leave();
  if (found || mode == BUSY_BOTH) {  // (the text is put in the string by the game's own)
    BUSY_GAMES(steam_request_of, c);
    if (mode == BUSY_BOTH) busy_checked(&part, "a request's answer", (uint8_t)c->r[0] == found);
    return;
  }
  ov_ret_u32(c, 0);
}
