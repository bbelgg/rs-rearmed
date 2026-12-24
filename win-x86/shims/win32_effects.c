// Two of the sound engine's effects that go sample by sample, native on Linux (docs/windows/DESIGN.md "Libraries"): the
// filters that part the sound into bands, and an expander. Each sample needs the one before it, so nothing here is
// done four at a time. What the translated x87 code loses is around the sums: the stack's top and its tags written
// back at every compare, and the rounding set and set back for each number made whole.
//
// The sums are the game's, in its order: what it does on the x87 in double precision, with a number rounded to a float
// where the game stores one, and what it does with SSE in floats. So the results are the same to the last bit, but for
// which NaN a NaN is. LP_NATIVE_EFFECTS=0: the game's own. =check: both, compared.
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_effects = {"LP_NATIVE_EFFECTS", "sound effects", -1};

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

// --- the filters --------------------------------------------------------------------------------------------------
// Sections one after another, each of the same order (nearly always one of the first order): {the order, how many, the
// numbers of all sections, ... , +0x18 what each remembers}. A section's numbers are the order + 1 of what comes in and
// as many of what goes out, whose first isn't used
#define NOTHING 1.000000013351432e-10  // (1e-10f) added to what is remembered, and what is less than that is made 0
#define ORDERS 8u
#define SECTIONS 16u
static inline float remembered(double sum) {
  const float f = (float)(sum + NOTHING);
  return f > -NOTHING && f < NOTHING ? 0 : f;
}
static void filtered(const float *in, float *out, uint32_t n, uint32_t order, uint32_t sections, const float *numbers,
                     float *memory) {
  if (order == 1 && sections == 1) {
    const double b0 = numbers[0], b1 = numbers[1], a1 = numbers[3];
    float d = memory[0];
    for (uint32_t k = 0; k < n; k++) {
      const float x = in[k], y = (float)(b0 * x + d);
      d = remembered(b1 * x - a1 * y);
      out[k] = y;
    }
    memory[0] = d;
    return;
  }
  for (uint32_t k = 0; k < n; k++) {
    float x = in[k];
    const float *b = numbers;
    float *d = memory;
    for (uint32_t s = 0; s < sections; s++, b += 2 * (order + 1), d += order) {
      const float *a = b + order + 1, y = (float)((double)b[0] * x + d[0]);
      for (uint32_t i = 1; i < order; i++)
        d[i - 1] = (float)((double)b[i] * x + d[i] - (double)a[i] * y);
      d[order - 1] = remembered((double)b[order] * x - (double)a[order] * y);
      x = y;
    }
    out[k] = x;
  }
}
// (samples, in, out, filter), the caller cleans up
void RC_WFN(sound_filter)(rc_ctx *c);
void RC_FN(sound_filter)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_effects, 1);
  const uint32_t sp = (uint32_t)c->r[4], n = rd(sp + 4), in = rd(sp + 8), out = rd(sp + 12), filter = rd(sp + 16);
  const uint32_t order = m && n ? rd(filter) : 0, all = order ? rd(filter + 4) : 0, sections = all ? all : 1;
  if (!order || order > ORDERS || sections > SECTIONS) {
    RC_WFN(sound_filter)(c);
    return;
  }
  const float *numbers = f32(rd(filter + 8));
  float *memory = f32(rd(filter + 0x18));
  w32_fence_read();
  if (m == W32_BOTH) {
    float d[ORDERS * SECTIONS], *y = malloc(4 * (size_t)n);
    memcpy(d, memory, 4 * order * sections);
    if (y) filtered(f32(in), y, n, order, sections, numbers, d);
    RC_WFN(sound_filter)(c);
    if (y)
      w32_native_checked(&w32_native_effects, "a filter",
                         same_floats(y, f32(out), n) && same_floats(d, memory, order * sections));
    free(y);
    return;
  }
  w32_fence_write();
  filtered(f32(in), f32(out), n, order, sections, numbers, memory);
  w32_fence_read();
  w32_guest_ret(c, 0, 0);
}

// --- the expander -------------------------------------------------------------------------------------------------
// How loud the sound has been of late, in decibels, by a quick logarithm; how far that is below the threshold, followed
// with one speed up and another down; and the gain for it, by a quick power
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
typedef struct {
  float threshold, slope, down, up, speed, scale;
} expander;
static void expanded(const expander *x, float *p, uint32_t n, float *followed, float *power) {
  float gain = *followed, loud = *power;
  for (uint32_t k = 0; k < n; k++) {
    const float s = p[k], now = s * s + 0x1.ef2d1p-84f;
    loud = (loud - now) * x->speed + now;
    const double over = x->threshold - decibels(loud) * 10;
    const float below = over > 0 ? (float)over : 0;
    gain = (gain - below) * (below - gain >= 0 ? x->up : x->down) + below;
    p[k] = s * power_of(-(gain * x->slope) * 0.05f, x->scale);
  }
  *followed = gain, *power = loud;
}
// (this@ecx, buffer, {threshold, ratio, the seconds down, up}), ret 8. When a time has changed, its speed is worked out
// first: that is left to the game's own, and the rest of the call with it
void RC_WFN(sound_expander)(rc_ctx *c);
void RC_FN(sound_expander)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_effects, 1);
  const uint32_t sp = (uint32_t)c->r[4], self = (uint32_t)c->r[1], buffer = rd(sp + 4), asked = rd(sp + 8);
  if (!m || *f32(asked + 8) != *f32(self + 0x24) || *f32(asked + 12) != *f32(self + 0x2c) ||
      !(rd(RC_ADDR(sound_power_made)) & 1)) {
    RC_WFN(sound_expander)(c);
    return;
  }
  w32_fence_read();
  uint32_t channels = rd(self + 0x10);
  if (rd(buffer + 4) & 8 && !*(const uint8_t *)RC32_H(self + 0x34)) channels--;  // (not the low one)
  const uint32_t each = *(const uint16_t *)RC32_H(buffer + 12), n = *(const uint16_t *)RC32_H(buffer + 14);
  const expander x = {*f32(asked), *f32(asked + 4) - 1, *f32(self + 0x28), *f32(self + 0x30), *f32(self + 0x1c),
                      *f32(RC_ADDR(sound_power_scale))};
  float *all = f32(rd(buffer)), *state = f32(rd(self + 0x20));
  if (m == W32_BOTH) {
    enum { MOST = 8 };
    float *y = channels <= MOST ? malloc((size_t)MOST * 4 * (n + 1u)) : 0, kept[2 * MOST];
    for (uint32_t i = 0; y && i < channels; i++) {
      memcpy(y + i * n, all + i * each, 4 * (size_t)n), memcpy(kept + 2 * i, state + 2 * i, 8);
      expanded(&x, y + i * n, n, &kept[2 * i], &kept[2 * i + 1]);
    }
    RC_WFN(sound_expander)(c);
    int same = 1;
    for (uint32_t i = 0; y && i < channels; i++)
      same &= same_floats(y + i * n, all + i * each, n) && same_floats(kept + 2 * i, state + 2 * i, 2);
    if (y) w32_native_checked(&w32_native_effects, "the expander", same);
    free(y);
    return;
  }
  w32_fence_write();
  for (uint32_t i = 0; i < channels; i++) expanded(&x, all + i * each, n, &state[2 * i], &state[2 * i + 1]);
  w32_fence_read();
  w32_guest_ret(c, 0, 8);
}
