// The sound engine's peak limiter, native on Linux (docs/windows/DESIGN.md "Libraries"): one gain for all channels
// ("linked"), and one for each. A sample goes out a moment after it came in, so that the gain is down before a peak is
// there: it follows the last peak for as long as the sound is held back.
//
// The sums are the game's, in its order (win32_effects.c says how), so the results are the same to the last bit, but for
// which NaN a NaN is. LP_NATIVE_SOUND=0: the game's own. =check: both, compared.
#include <stdlib.h>

#include "win32_sound.h"

w32_native w32_native_sound = {"LP_NATIVE_SOUND", "peak limiter", -1};

// --- the peak limiter ---------------------------------------------------------------------------------------------
// this: +8 {.., threshold, ratio, .., +0x1c whether the low channel is limited too}, +0x18 the channels' mask, +0x1c how
// many of them have a follower, +0x24 how many samples it is held back, +0x28 the followers, +0x2c the samples held
// back, +0x30 the place in them, +0x3c and +0x40 the speed up and down, +0x44 nothing has come yet.
// A buffer: {samples, mask, .., +12 how far a channel is from the next, +14 how many samples}
typedef struct {
  float gain, peak;
  uint32_t hold;  // how long the peak counts yet
} follower;
typedef struct {
  float threshold, slope, down, up, scale;
  uint32_t back;
} limiter;
static inline float over(const limiter *l, float peak) {
  const double d = decibels(peak) * 20 - l->threshold;
  return d > 0 ? (float)d : 0;
}
// The first block's peak, as nothing has been held back before it
static inline void first_peak(follower *f, const float *x, uint32_t n, int linked) {
  for (uint32_t k = 0; k < n; k++) {
    const float a = fabsf(x[k]);
    if (linked ? a > f->peak : a >= f->peak) f->peak = stored(a), f->hold = n - k;
  }
}
// How many of the next n samples of a channel are no louder than the peak
typedef float v4 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
static inline uint32_t under(const float *x, uint32_t n, float peak) {
  const v4 most = {peak, peak, peak, peak};
  const i4 height = {0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff};
  uint32_t k = 0;
  for (; k + 8 <= n; k += 8) {
    i4 v[2];
    memcpy(v, x + k, sizeof v);
    const i4 more = ((v4)(v[0] & height) > most) | ((v4)(v[1] & height) > most);
    uint64_t any[2];
    memcpy(any, &more, 16);
    if (any[0] | any[1]) break;
  }
  while (k < n && !(fabsf(x[k]) > peak)) k++;
  return k;
}
// n samples of the channels, `each` from one to the next, against those held back, a sample of every channel in turn;
// returns the place in these afterwards. While the peak counts, the gain goes to one number, and once it has come to
// rest it stays: then only the samples change places
#define CHANNELS 6u  // (the most a speaker setup has)
static inline __attribute__((always_inline)) uint32_t limited(const limiter *l, follower *kept, float *x, uint32_t each,
                                                              uint32_t channels, uint32_t n, float *line, uint32_t at,
                                                              int linked) {
  follower f = *kept;
  float above = over(l, f.peak), power = 0;
  int still = 0;
  for (uint32_t k = 0; k < n;) {
    uint32_t to = f.hold < l->back - at ? f.hold : l->back - at;
    to = to < n - k ? to : n - k;
    if (linked && f.peak < 0) to = 0;  // (a peak no sound makes: there even a sample that is no number is louder)
    for (uint32_t i = 0; i < channels; i++) to = under(x + i * each + k, to, f.peak);
    f.hold -= to;
    if (!to) {  // a sample that is louder, or the peak has counted long enough
      float loud = linked ? 0 : fabsf(x[k]);
      for (uint32_t i = 0; linked && i < channels; i++) loud = fabsf(x[i * each + k]) > loud ? fabsf(x[i * each + k]) : loud;
      loud = stored(loud);
      if (!f.hold || loud > f.peak) f.peak = loud, f.hold = l->back, above = over(l, loud), still = 0;
      else f.hold--;
      to = 1;
    }
    float *held = line + at * channels;
    at += to, at = at == l->back ? 0 : at;
    for (; to && !still; to--, k++, held += channels) {
      const float was = f.gain;
      f.gain = (was - above) * (above - was >= 0 ? l->up : l->down) + above;
      still = bits_of(was) == bits_of(f.gain);
      power = power_of(f.gain * l->slope, l->scale);
      for (uint32_t i = 0; i < channels; i++) {
        const float s = x[i * each + k];
        x[i * each + k] = held[i] * power, held[i] = s;
      }
    }
    for (; to; to--, k++, held += channels)
      for (uint32_t i = 0; i < channels; i++) {
        const float s = x[i * each + k];
        x[i * each + k] = held[i] * power, held[i] = s;
      }
  }
  *kept = f;
  return at;
}
static uint32_t limited_linked(const limiter *l, follower *f, float *x, uint32_t each, uint32_t channels, uint32_t n,
                               float *line, uint32_t at, int fresh) {
  if (fresh)
    for (uint32_t i = 0; i < channels; i++) first_peak(f, x + i * each, n < l->back ? n : l->back, 1);
  if (channels == 1) return limited(l, f, x, each, 1, n, line, at, 1);
  if (channels == 2) return limited(l, f, x, each, 2, n, line, at, 1);
  return limited(l, f, x, each, channels, n, line, at, 1);
}
static uint32_t limited_each(const limiter *l, follower *f, float *x, uint32_t each, uint32_t channels, uint32_t n,
                             float *line, uint32_t at, int fresh, uint32_t low) {
  if (low) {  // the low channel is held back alone
    float *y = x + (low - 1) * each, *held = line + channels * l->back;
    for (uint32_t k = 0, p = at; k < n; k++) {
      const float s = y[k];
      y[k] = held[p], held[p] = s;
      if (++p == l->back) p = 0;
    }
  }
  uint32_t end = at;
  for (uint32_t i = 0; i < channels; i++) {
    if (fresh) first_peak(f + i, x + i * each, n < l->back ? n : l->back, 0);
    end = limited(l, f + i, x + i * each, each, 1, n, line + i * l->back, at, 0);
  }
  return end;
}

// (this@ecx, buffer), ret 4
static void limiter_run(rc_ctx *c, void (*own)(rc_ctx *), int linked) {
  const int m = w32_native_mode(&w32_native_sound, 1);
  const uint32_t sp = (uint32_t)c->r[4], self = (uint32_t)c->r[1], buffer = rd(sp + 4), asked = rd(self + 8);
  const uint32_t channels = linked ? (uint32_t)__builtin_popcount(rd(self + 0x18) & 0x3ffff) : rd(self + 0x1c);
  const uint32_t at = rd(self + 0x30), back = rd(self + 0x24), n = *(const uint16_t *)RC32_H(buffer + 14);
  if (!m || !channels || channels > CHANNELS || at >= back || back > 1u << 24 ||
      !(rd(RC_ADDR(sound_power_made)) & 1)) {
    own(c);
    return;
  }
  w32_fence_read();
  const uint32_t each = *(const uint16_t *)RC32_H(buffer + 12), mask = rd(buffer + 4);
  uint8_t *fresh = RC32_H(self + 0x44);
  const limiter l = {*f32(asked + 4), (float)((1 / (double)*f32(asked + 8) - 1) * 0.05), *f32(self + 0x3c),
                     *f32(self + 0x40), *f32(RC_ADDR(sound_power_scale)), back};
  const uint32_t low = !linked && !*(const uint8_t *)RC32_H(asked + 0x1c) && mask & 8 ? (uint32_t)__builtin_popcount(mask) : 0;
  float *x = f32(rd(buffer)), *line = f32(rd(self + 0x2c));
  follower *f = (follower *)f32(rd(self + 0x28));
  const uint32_t followers = linked ? 1 : channels, all = low > channels ? low : channels, lines = channels + !!low;
  if (m == W32_BOTH) {
    float *y = malloc(4 * ((size_t)all * each + n + 1)), *late = malloc(4 * (size_t)lines * back);
    follower kept[CHANNELS];
    uint32_t end = 0;
    if (y && late) {
      memcpy(y, x, 4 * ((size_t)(all - 1) * each + n)), memcpy(late, line, 4 * (size_t)lines * back);
      memcpy(kept, f, followers * sizeof *f);
      end = linked ? limited_linked(&l, kept, y, each, channels, n, late, at, *fresh)
                   : limited_each(&l, kept, y, each, channels, n, late, at, *fresh, low);
    }
    own(c);
    if (y && late) {
      int same = end == rd(self + 0x30) && !*fresh && same_floats(late, line, lines * back) &&
                 same_floats(y, x, (all - 1) * each + n);
      for (uint32_t i = 0; i < followers; i++) same &= same_floats(&kept[i].gain, &f[i].gain, 2) && kept[i].hold == f[i].hold;
      w32_native_checked(&w32_native_sound, linked ? "linked" : "each channel", same);
    }
    free(y), free(late);
    return;
  }
  w32_fence_write();
  const uint32_t end = linked ? limited_linked(&l, f, x, each, channels, n, line, at, *fresh)
                              : limited_each(&l, f, x, each, channels, n, line, at, *fresh, low);
  if (*fresh) *fresh = 0;
  w32_wr32(self + 0x30, end);
  w32_fence_read();
  w32_guest_ret(c, 0, 4);
}
void RC_WFN(sound_limiter)(rc_ctx *c);
void RC_FN(sound_limiter)(rc_ctx *c) { limiter_run(c, RC_WFN(sound_limiter), 1); }
void RC_WFN(sound_limiter_each)(rc_ctx *c);
void RC_FN(sound_limiter_each)(rc_ctx *c) { limiter_run(c, RC_WFN(sound_limiter_each), 0); }
