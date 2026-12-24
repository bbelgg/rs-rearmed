// Override module `kissfft`: the real FFT of Wwise's convolution reverb and of its phase vocoder (harmonizer, pitch
// shifter, time stretch) in the Mac game, by Kiss FFT as its project has it (shims/game/third_party/kissfft-131.2.0).
// Audiokinetic's ak_fftr is Kiss FFT, renamed. Learn & Play's has the same three (win-x86/shims/win32_kissfft.c).
//
// A plan is made in the caller's memory, and its callers give it to these functions alone and never look into it, so it
// is this library's own.
#include "rc_ov.h"

#include "kiss_fftr.h"

_Static_assert(sizeof(kiss_fft_scalar) == 4, "floats, as the game's");

// (int points, int inverse, void *memory, size_t *size): with no memory, or too little, the size alone
void RC_FN(ak_fftr_alloc)(rc_ctx *c) {
  OV_ARGS_OF(ak_fftr_alloc, a, c);
  int points = OV_I32(a), inverse = OV_I32(a);
  void *memory = OV_PTR(a, void);
  size_t *size = OV_PTR(a, size_t);
  OV_RET_PTR(c, kiss_fftr_alloc(points, inverse, memory, size));
}
void RC_FN(ak_fftr)(rc_ctx *c) {
  OV_ARGS_OF(ak_fftr, a, c);
  kiss_fftr_cfg plan = OV_PTR(a, struct kiss_fftr_state);
  const float *in = OV_PTR(a, float);
  kiss_fft_cpx *out = OV_PTR(a, kiss_fft_cpx);
  kiss_fftr(plan, in, out);
  ov_ret_void(c);
}
void RC_FN(ak_fftri)(rc_ctx *c) {
  OV_ARGS_OF(ak_fftri, a, c);
  kiss_fftr_cfg plan = OV_PTR(a, struct kiss_fftr_state);
  const kiss_fft_cpx *in = OV_PTR(a, kiss_fft_cpx);
  float *out = OV_PTR(a, float);
  kiss_fftri(plan, in, out);
  ov_ret_void(c);
}
