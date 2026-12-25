// What the sound engine's native effects share (win32_effects.c, win32_sound.c): the engine's quick logarithm and power,
// as it does them on the x87 and in SSE, and a float's bits.
#ifndef WIN32_SOUND_H
#define WIN32_SOUND_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline float *f32(uint32_t g) { return (float *)RC32_H(g); }
static inline uint32_t bits_of(float f) {
  uint32_t u;
  return memcpy(&u, &f, 4), u;
}
static inline float of_bits(uint32_t u) {
  float f;
  return memcpy(&f, &u, 4), f;
}
static int same_floats(const float *a, const float *b, uint32_t n) {
  int same = 1;
  for (uint32_t k = 0; k < n; k++) same &= bits_of(a[k]) == bits_of(b[k]) || (isnan(a[k]) && isnan(b[k]));
  return same;
}

// A float the x87 has loaded and stored again: a signalling NaN is a quiet one, and a number too small for the thread's
// setting (the engine's thread makes such 0) is 0. The compiler would leave the way there and back out
static inline float stored(float f) {
  double d = f;
#if defined(__SSE2__)
  __asm__("" : "+x"(d));
#elif defined(__aarch64__)
  __asm__("" : "+w"(d));
#endif
  return (float)d;
}

// (times 10 for a power, 20 for a height)
static inline double decibels(float power) {
  const uint32_t u = bits_of(power);
  const double m = of_bits((u & 0x7fffff) + 0x3f800000), q = (m - 1) / (m + 1);
  const double exponent = (double)(u >> 23 & 0xff) - 127;
  const double ln = (q * q * (double)0x1.555556p-2f + 1) * (q + q) + exponent * (double)0x1.62e43p-1f;
  return ln * (double)0x1.bcb7b2p-2f;
}
// 10 to the power of x: x times the scale and the 1's exponent, whole, is nearly the float's bits, and a square puts
// the fraction right
#define LEAST_POWER -37.0f  // under it, silence
static inline int64_t whole(double v) {  // toward 0, as fistp makes it: a number too large, or none, is the least
  return v > -0x1p63 && v < 0x1p63 ? (int64_t)v : INT64_MIN;
}
static inline float power_of(float x, float scale) {
  if (LEAST_POWER > x) return 0;
  const uint32_t u = (uint32_t)whole((double)x * scale + 1065353216.0);
  const float m = of_bits((u & 0x7fffff) + 0x3f800000);
  return ((m * 0x1.4cfe8cp-2f + 0x1.54e1bcp-6f) * m + 0x1.4e5bb6p-1f) * of_bits(u & 0xff800000);
}

#endif
