// The note detection's spectra, native on Linux (docs/windows/DESIGN.md "Libraries"). For each block of the guitar's
// sound the detection takes the block's spectrum, and of that spectrum's cube roots another one, whose peaks are the
// pitches (an autocorrelation in which the quiet notes count for more, with what a note adds an octave below itself
// taken away again). The game has a transform of its own for that, one of complex numbers, and gives it the sound with
// zeros beside it, twice. Here it is PFFFT's transform of real numbers (linux/third_party/pffft, which stands in for
// Apple's under the Mac game as well), and only half of each spectrum is worked out, as the other half is its image.
//
// The window is the game's own to the last bit: it is taken from the game's function once for each size, and kept. The
// transforms aren't: PFFFT adds the same numbers up in another order. Both are as far from the exact sums, some
// ten-millionths of the most there is (test/spectra_compare.c has the figures).
//
// LP_NATIVE_SPECTRUM=0: the game's own. =check: both, and a difference of more than CLOSE of the most there is gets
// logged and counted, but for what the smallest floats leave open: where a sound has all but died away its powers have
// few digits left, or none, and no two transforms agree there. What this doesn't do is left to the game's own: a block
// of another length than the transform's, or with something in it that is no number.
#include <math.h>
#include <pthread.h>
#include <stdlib.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_spectrum = {"LP_NATIVE_SPECTRUM", "spectra", -1};

void RC_WFN(dsp_analysis_window)(rc_ctx *c);
void RC_WFN(dsp_spectrum)(rc_ctx *c);
void RC_WFN(dsp_end_spectrum)(rc_ctx *c);

#ifdef __linux__
#include "pffft.h"

#define CLOSE 1e-5f
#define LEAST 64u  // the sizes this takes: powers of two
#define MOST 16384u

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline float *f32(uint32_t g) { return (float *)RC32_H(g); }
static inline int mode(void) { return w32_native_mode(&w32_native_spectrum, 1); }
static inline int takes(uint32_t n) { return n >= LEAST && n <= MOST && !(n & (n - 1)); }

// The game's own window for n samples, of ones: what it multiplies each by. n long, or 0
static float *window_made(rc_ctx *c, uint32_t n) {
  float *w = pffft_aligned_malloc(4 * (size_t)n);
  const uint32_t g = w ? w32_galloc(4 * n) : 0;
  if (!g) {
    pffft_aligned_free(w);
    return 0;
  }
  for (uint32_t k = 0; k < n; k++) f32(g)[k] = 1;
  uint64_t r[8];
  memcpy(r, c->r, sizeof r);
  const uint32_t ret_to = c->ret_to, sp = (uint32_t)c->r[4] - 4;
  w32_wr32(sp, 0);
  c->r[4] = sp, c->r[0] = n, c->r[2] = g;
  RC_WFN(dsp_analysis_window)(c);
  memcpy(c->r, r, sizeof r);
  c->ret_to = ret_to;
  memcpy(w, f32(g), 4 * (size_t)n);
  w32_gfree(g, 4 * n);
  return w;
}
// What each size needs, made when it is first asked for and kept for the run: both are only read after that, by any
// thread. A size two threads ask for at once is made by both, and one of them is kept.
typedef struct { PFFFT_Setup *fft; float *window; } plan;
static const plan *plan_for(rc_ctx *c, uint32_t n) {
  static plan *plans[9];  // from LEAST to MOST
  plan **slot = &plans[__builtin_ctz(n / LEAST)], *p = __atomic_load_n(slot, __ATOMIC_ACQUIRE), *none = 0;
  if (p) return p;
  if (!(p = calloc(1, sizeof *p))) return 0;
  if ((p->window = window_made(c, n)) && (p->fft = pffft_new_setup((int)n, PFFFT_REAL)) &&
      __atomic_compare_exchange_n(slot, &none, p, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    return p;
  if (p->fft) pffft_destroy_setup(p->fft);
  pffft_aligned_free(p->window);
  free(p);
  return none;
}
// A thread's room for a transform of n: what goes in, what comes out, and PFFFT's own, n each. Freed when the thread ends
typedef struct { float *in, *out, *work; } room;
static pthread_key_t room_key;
static void room_key_made(void) { pthread_key_create(&room_key, pffft_aligned_free); }
static int room_for(uint32_t n, room *r) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  static __thread float *mine;
  static __thread uint32_t mine_n;
  if (mine_n < n) {
    float *more = pffft_aligned_malloc(3 * 4 * (size_t)n);
    if (!more) return 0;
    pthread_once(&once, room_key_made);
    pffft_aligned_free(mine);
    mine = more, mine_n = n;
    pthread_setspecific(room_key, more);
  }
  *r = (room){mine, mine + n, mine + 2 * (size_t)n};
  return 1;
}
typedef float v4 __attribute__((vector_size(16)));
static void windowed(float *to, const float *from, const float *window, uint32_t n) {
  for (uint32_t k = 0; k < n; k += 4) {
    v4 a, w;
    memcpy(&a, from + k, 16), memcpy(&w, window + k, 16);
    a = w * a;
    memcpy(to + k, &a, 16);
  }
}

// The spectrum of w->in, both halves of it, as the game's transform leaves it. 0: there is something in the sound that
// is no number, and what that does to which place is the game's own to say
static int spectrum_of(const plan *p, const room *w, uint32_t n, float *re, float *im) {
  const uint32_t half = n / 2;
  const float *s = w->out;
  pffft_transform_ordered(p->fft, w->in, w->out, w->work, PFFFT_FORWARD);
  if (!isfinite(s[0])) return 0;  // (the sum of all)
  re[0] = s[0], im[0] = 0, re[half] = s[1], im[half] = 0;
  for (uint32_t k = 1; k < half; k++) {
    re[k] = re[n - k] = s[2 * k];
    im[k] = s[2 * k + 1], im[n - k] = -s[2 * k + 1];
  }
  return 1;
}
static inline float not_below_zero(float x) { return 0 > x ? 0 : x; }  // (maxps with a zero in front)

// What the game's function is asked for: (self@edi, sound@ecx, out, re, im, whether to take the cube roots)
typedef struct {
  uint32_t self, sound, out, re, im;  // the last four: {.., the numbers' address, how many}
  uint32_t n, pitches;                // how long a block is, how many places of the second spectrum are wanted
  int rooted;
} asked;
static int asked_for(rc_ctx *c, asked *q) {
  const uint32_t sp = (uint32_t)c->r[4];
  q->self = (uint32_t)c->r[7], q->sound = (uint32_t)c->r[1];
  q->out = rd(sp + 4), q->re = rd(sp + 8), q->im = rd(sp + 12), q->rooted = (uint8_t)rd(sp + 16) != 0;
  q->n = rd(q->self), q->pitches = rd(q->self + RC_OFF(dsp_lags));
  return q->out && q->re && q->im && rd(q->sound + 8) == q->n && q->pitches < q->n && takes(q->n);
}
// Returns whether it was made. *all: the first place of the second spectrum, which is the sum of all it is made of
static int spectra(rc_ctx *c, const asked *q, float *out, float *re, float *im, float *all) {
  const uint32_t n = q->n, half = n / 2;
  const plan *p = plan_for(c, n);
  room w;
  if (!p || !room_for(n, &w)) return 0;
  windowed(w.in, f32(rd(q->sound + 4)), p->window, n);
  if (!spectrum_of(p, &w, n, re, im)) return 0;
  // the powers, or their cube roots: the same in both halves, so their spectrum has a real part alone
  float *s = w.in, *t = w.out, *kept = w.work;
  for (uint32_t k = 0; k <= half; k++) s[k] = im[k] * im[k] + re[k] * re[k];
  if (q->rooted) {
    const float third = *f32(RC_ADDR(dsp_third));
    for (uint32_t k = 0; k <= half; k++) s[k] = powf(s[k], third);
  }
  for (uint32_t k = 1; k < half; k++) s[n - k] = s[k];
  pffft_transform_ordered(p->fft, s, t, w.work, PFFFT_FORWARD);
  *all = t[0];
  for (uint32_t k = 0; k < q->pitches; k++) {
    const uint32_t j = k <= half ? k : n - k;
    out[k] = j == half ? t[1] : t[2 * j];
  }
  if (!q->rooted) return 1;
  // What is below zero goes; then at each place what the place half as far has; then what that left below zero. (As the
  // game does it: the first and the last over half a block, however many were asked for.)
  for (uint32_t k = 0; k < half; k++) kept[k] = out[k] = not_below_zero(out[k]);
  for (uint32_t k = 0; k < q->pitches; k++) {
    const double below = k & 1 ? ((double)kept[k / 2 + 1] + kept[k / 2]) * 0.5 : kept[k / 2];
    out[k] = (float)(out[k] - below);
  }
  for (uint32_t k = 0; k < half; k++) out[k] = not_below_zero(out[k]);
  return 1;
}

static float highest(const float *a, uint32_t n) {
  float most = 0;
  for (uint32_t k = 0; k < n; k++) most = fmaxf(most, fabsf(a[k]));
  return most;
}
// step: how far apart one number that goes in can be for the smallest float's sake
#define SMALLEST 0x1p-149f
#define SMALLEST_ROOT 1.12e-15f  // its cube root
static int close_to(const float *a, const float *b, uint32_t n, float most, float step) {
  static int said;
  float apart = 0;
  int same = 1;
  for (uint32_t k = 0; k < n; k++) {
    const float d = fabsf(a[k] - b[k]);
    same &= d <= CLOSE * most + (float)n * step, apart = fmaxf(apart, d);
  }
  if (!same && __atomic_fetch_add(&said, 1, __ATOMIC_RELAXED) < 20)
    fprintf(stderr, "lp: native spectra: of %u numbers, the most %g, one is %g apart\n", n, most, apart);
  return same;
}
static void compared(const char *what, const float *native, uint32_t re, uint32_t im, uint32_t n) {
  const float most = highest(native, 2 * n);
  w32_native_checked(&w32_native_spectrum, what,
                     close_to(native, f32(re), n, most, SMALLEST) && close_to(native + n, f32(im), n, most, SMALLEST));
}

// ret 0x10
static void both_spectra(rc_ctx *c, const asked *q) {
  const uint32_t n = q->n, out = rd(q->out + 4), re = rd(q->re + 4), im = rd(q->im + 4);
  float all, *mine = malloc(3 * (size_t)n * sizeof *mine);
  if (mine) memcpy(mine, f32(out), 4 * (size_t)(q->pitches > n / 2 ? q->pitches : n / 2));
  const int made = mine && spectra(c, q, mine, mine + n, mine + 2 * n, &all);
  RC_WFN(dsp_spectrum)(c);
  if (made) {
    compared("a block's spectrum", mine + n, re, im, n);
    w32_native_checked(&w32_native_spectrum, "a block's pitches",
                       close_to(mine, f32(out), q->pitches, all, q->rooted ? SMALLEST_ROOT : SMALLEST));
  }
  free(mine);
}
void RC_FN(dsp_spectrum)(rc_ctx *c) {
  const int m = mode();
  asked q;
  float all;
  if (m == W32_GAMES_OWN || !asked_for(c, &q)) {
    RC_WFN(dsp_spectrum)(c);
    return;
  }
  if (m == W32_BOTH) {
    both_spectra(c, &q);
    return;
  }
  w32_fence_write();
  if (!spectra(c, &q, f32(rd(q.out + 4)), f32(rd(q.re + 4)), f32(rd(q.im + 4)), &all)) {
    RC_WFN(dsp_spectrum)(c);
    return;
  }
  // what the function leaves in its object (what it leaves in its work arrays is nobody's)
  w32_wr32(q.self + RC_OFF(dsp_sound_count), q.n);
  w32_wr32(q.self + RC_OFF(dsp_re_count), q.n);
  w32_wr32(q.self + RC_OFF(dsp_re_now), q.re);
  w32_wr32(q.self + RC_OFF(dsp_im_now), q.im);
  w32_wr32(q.out + 8, q.pitches);
  w32_fence_read();
  w32_guest_ret(c, 0, 0x10);
}

// (self@edi, sound@edx, re, im), ret 8: the spectrum of a block's end alone, as it is, with no window
void RC_FN(dsp_end_spectrum)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], self = (uint32_t)c->r[7], n = rd(self + RC_OFF(dsp_end));
  const uint32_t to_re = rd(sp + 4), to_im = rd(sp + 8);
  const plan *p = m != W32_GAMES_OWN && to_re && to_im && takes(n) && n <= rd(self) ? plan_for(c, n) : 0;
  room w;
  if (!p || !room_for(n, &w)) {
    RC_WFN(dsp_end_spectrum)(c);
    return;
  }
  const uint32_t re = rd(to_re + 4), im = rd(to_im + 4);
  memcpy(w.in, f32(rd((uint32_t)c->r[2] + 4)) + (rd(self) - n), 4 * (size_t)n);
  if (m == W32_BOTH) {
    float *mine = malloc(2 * (size_t)n * sizeof *mine);
    const int made = mine && spectrum_of(p, &w, n, mine, mine + n);
    RC_WFN(dsp_end_spectrum)(c);
    if (made) compared("a block's end", mine, re, im, n);
    free(mine);
    return;
  }
  w32_fence_write();
  if (!spectrum_of(p, &w, n, f32(re), f32(im))) {
    RC_WFN(dsp_end_spectrum)(c);
    return;
  }
  w32_wr32(self + RC_OFF(dsp_re_count), n);
  w32_fence_read();
  w32_guest_ret(c, 0, 8);
}

// To the last bit, but for which NaN a NaN is: an infinity times the window's 0 has another one on arm64
static int same_samples(const float *a, const float *b, uint32_t n) {
  int same = 1;
  for (uint32_t k = 0; k < n; k++) same &= !memcmp(a + k, b + k, 4) || (isnan(a[k]) && isnan(b[k]));
  return same;
}
// (count@eax, samples@edx), plain ret: the window over a block
void RC_FN(dsp_analysis_window)(rc_ctx *c) {
  const int m = mode();
  const uint32_t n = (uint32_t)c->r[0], samples = (uint32_t)c->r[2];
  const plan *p = m != W32_GAMES_OWN && takes(n) ? plan_for(c, n) : 0;
  if (!p || m == W32_BOTH) {
    room w;
    const int made = p && room_for(n, &w);
    if (made) windowed(w.in, f32(samples), p->window, n);
    RC_WFN(dsp_analysis_window)(c);
    if (made) w32_native_checked(&w32_native_spectrum, "a window", same_samples(w.in, f32(samples), n));
    return;
  }
  w32_fence_write();
  windowed(f32(samples), f32(samples), p->window, n);
  w32_fence_read();
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}

#else  // the Mac, iPhone and iPad: Apple's vDSP could do it there (docs/windows/details/PLAN.md)
void RC_FN(dsp_spectrum)(rc_ctx *c) { RC_WFN(dsp_spectrum)(c); }
void RC_FN(dsp_end_spectrum)(rc_ctx *c) { RC_WFN(dsp_end_spectrum)(c); }
void RC_FN(dsp_analysis_window)(rc_ctx *c) { RC_WFN(dsp_analysis_window)(c); }
#endif
