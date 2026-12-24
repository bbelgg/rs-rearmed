// The real FFT of Wwise's convolution reverb and of its phase vocoder in Learn & Play, by Kiss FFT as its project has it
// (shims/game/third_party/kissfft-131.2.0), which the Mac game has on Linux too (overrides/src/kissfft_glue.c).
// Audiokinetic's ak_fftr is Kiss FFT, renamed, and its callers never look into a plan, which is made in their memory:
// so a plan is this library's own.
//
// LP_NATIVE_KISSFFT=0: the game's own, translated. =check: the game's own, and each transform compared with this
// library's. The Mac, iOS and iPadOS have the game's own for now (docs/windows/details/PLAN.md).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "win32_efd.h"

void RC_WFN(ak_fftr_alloc)(rc_ctx *c);
void RC_WFN(ak_fftr)(rc_ctx *c);
void RC_WFN(ak_fftri)(rc_ctx *c);

#ifndef LP_KISSFFT  // (a build without the library)
void RC_FN(ak_fftr_alloc)(rc_ctx *c) { RC_WFN(ak_fftr_alloc)(c); }
void RC_FN(ak_fftr)(rc_ctx *c) { RC_WFN(ak_fftr)(c); }
void RC_FN(ak_fftri)(rc_ctx *c) { RC_WFN(ak_fftri)(c); }
#else
#include "kiss_fftr.h"

static int mode_ = -1;  // 0 the game's own, 1 native, 2 the game's own, compared
static uint64_t n_calls, n_bad;
static int mode(void) {
  if (mode_ < 0) {
    const char *e = getenv("LP_NATIVE_KISSFFT");
    mode_ = !e || !*e ? 1 : !strcmp(e, "0") ? 0 : !strcmp(e, "check") ? 2 : 1;
    if (mode_ != 1)
      fprintf(stderr, "lp: the sound engine's Kiss FFT runs translated%s (LP_NATIVE_KISSFFT=%s)\n", mode_ ? ", checked" : "", e);
  }
  return mode_;
}

// cdecl void *(int points, int inverse, void *memory, size_t *size), size_t 32 bits
void RC_FN(ak_fftr_alloc)(rc_ctx *c) {
  if (mode() != 1) {
    RC_WFN(ak_fftr_alloc)(c);
    return;
  }
  uint32_t sp = (uint32_t)c->r[4], a[4];
  memcpy(a, RC32_H(sp + 4), sizeof a);
  size_t size = w32_rd32(a[3]);
  void *memory = a[2] ? RC32_H(a[2]) : NULL, *plan = kiss_fftr_alloc((int)a[0], (int)a[1], memory, &size);
  w32_wr32(a[3], (uint32_t)size);
  w32_guest_ret(c, plan ? a[2] : 0, 0);
}

// The game's own transform, then this library's on the same numbers. The two agree to the last bit of a float but in the
// inverse of a power of four, where the game's adds in another order: 3e-7 of the largest number there.
static void both(rc_ctx *c, const uint32_t *a, int inverse) {
  const int points = 2 * (int)w32_rd32(w32_rd32(a[0]));  // the plan's own complex one's, in both the first word
  const size_t n = (size_t)points + 2;
  static _Thread_local kiss_fftr_cfg plan[2];
  static _Thread_local int planned[2];
  float *in = malloc(n * sizeof *in), *out = malloc(n * sizeof *out);
  if (planned[inverse] != points) {
    free(plan[inverse]);
    plan[inverse] = kiss_fftr_alloc(points, inverse, NULL, NULL);
    planned[inverse] = points;
  }
  if (in) memcpy(in, RC32_H(a[1]), (inverse ? n : (size_t)points) * sizeof *in);
  if (inverse)
    RC_WFN(ak_fftri)(c);
  else
    RC_WFN(ak_fftr)(c);
  if (in && out && plan[inverse]) {
    const float *own = RC32_H(a[2]);
    float most = 0, apart = 0;
    if (inverse)
      kiss_fftri(plan[1], (const kiss_fft_cpx *)in, out);
    else
      kiss_fftr(plan[0], in, (kiss_fft_cpx *)out);
    for (size_t i = 0; i < (inverse ? (size_t)points : n); i++)
      most = fmaxf(most, fabsf(own[i])), apart = fmaxf(apart, fabsf(own[i] - out[i]));
    n_calls++;
    if (!(apart <= 1e-6f * most) && n_bad++ < 20)
      fprintf(stderr, "lp: Kiss FFT: %d points %s: %g apart, the largest number %g\n", points, inverse ? "back" : "there", apart, most);
    if (n_calls >= 1024 && !(n_calls & (n_calls - 1)))
      fprintf(stderr, "lp: Kiss FFT: %llu transforms, %llu different\n", (unsigned long long)n_calls, (unsigned long long)n_bad);
  }
  free(in), free(out);
}

// cdecl void (plan, const float *time, complex *spectrum), and (plan, const complex *spectrum, float *time)
static void run(rc_ctx *c, int inverse) {
  uint32_t sp = (uint32_t)c->r[4], a[3];
  memcpy(a, RC32_H(sp + 4), sizeof a);
  if (mode() != 1) {
    if (mode())
      both(c, a, inverse);
    else if (inverse)
      RC_WFN(ak_fftri)(c);
    else
      RC_WFN(ak_fftr)(c);
    return;
  }
  w32_fence_read();
  if (inverse)
    kiss_fftri(RC32_H(a[0]), RC32_H(a[1]), RC32_H(a[2]));
  else
    kiss_fftr(RC32_H(a[0]), RC32_H(a[1]), RC32_H(a[2]));
  w32_fence_write();
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}
void RC_FN(ak_fftr)(rc_ctx *c) { run(c, 0); }
void RC_FN(ak_fftri)(rc_ctx *c) { run(c, 1); }
#endif
