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
#include "win32_native.h"

void RC_WFN(ak_fftr_alloc)(rc_ctx *c);
void RC_WFN(ak_fftr)(rc_ctx *c);
void RC_WFN(ak_fftri)(rc_ctx *c);

#ifndef LP_KISSFFT  // (a build without the library)
void RC_FN(ak_fftr_alloc)(rc_ctx *c) { RC_WFN(ak_fftr_alloc)(c); }
void RC_FN(ak_fftr)(rc_ctx *c) { RC_WFN(ak_fftr)(c); }
void RC_FN(ak_fftri)(rc_ctx *c) { RC_WFN(ak_fftri)(c); }
#else
#include "kiss_fftr.h"

w32_native w32_native_kissfft = {.name = "LP_NATIVE_KISSFFT", .what = "Kiss FFT", .mode = -1, .original = RC_WFN(ak_fftr)};
static inline int mode(void) { return w32_native_mode(&w32_native_kissfft, 1); }

// cdecl void *(int points, int inverse, void *memory, size_t *size), size_t 32 bits
void RC_FN(ak_fftr_alloc)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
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
    w32_native_checked(&w32_native_kissfft, inverse ? "a transform back" : "a transform", apart <= 1e-6f * most);
  }
  free(in), free(out);
}

// cdecl void (plan, const float *time, complex *spectrum), and (plan, const complex *spectrum, float *time)
static void run(rc_ctx *c, int inverse) {
  uint32_t sp = (uint32_t)c->r[4], a[3];
  memcpy(a, RC32_H(sp + 4), sizeof a);
  int m = mode();
  if (m != W32_NATIVE) {
    if (m == W32_BOTH)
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
