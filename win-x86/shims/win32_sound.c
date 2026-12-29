// What of the sound engine goes sample by sample and took its thread the longest, native on Linux
// (docs/windows/DESIGN.md "Libraries"): the peak limiter, a delay whose length is swept, the equaliser's filter, and a
// shaper of the sound by how loud it is.
//
// The sums are the game's, in its order (win32_effects.c says how), so the results are the same to the last bit, but
// for which NaN a NaN is. LP_NATIVE_SOUND=0: the game's own. =check: both, compared.
#include <stddef.h>
#include <stdlib.h>

#include "win32_sound.h"

w32_native w32_native_sound = {"LP_NATIVE_SOUND", "sound", -1};

// --- the peak limiter ---------------------------------------------------------------------------------------------
// One gain for all channels ("linked"), or one for each. A sample goes out a moment after it came in, so that the gain
// is down before a peak is there: it follows the last peak for as long as the sound is held back.
//
// this: +8 {.., threshold, ratio, .., +0x1c whether the low channel is limited too}, +0x18 the channels' mask, +0x1c
// how many of them have a follower, +0x24 how many samples it is held back, +0x28 the followers, +0x2c the samples
// held back, +0x30 the place in them, +0x3c and +0x40 the speed up and down, +0x44 nothing has come yet.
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
    to = to < 32 ? to : 32;  // (a sound that rises has the channels before it looked through again for each sample)
    if (linked && f.peak < 0) to = 0;  // (a peak no sound makes: there even a sample that is no number is louder)
    for (uint32_t i = 0; i < channels; i++) to = under(x + i * each + k, to, f.peak);
    f.hold -= to;
    if (!to) {  // a sample that is louder, or the peak has counted long enough
      float loud = linked ? 0 : fabsf(x[k]);
      for (uint32_t i = 0; linked && i < channels; i++) {
        const float a = fabsf(x[i * each + k]);
        loud = a > loud ? a : loud;
      }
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
  const uint32_t each = *(const uint16_t *)RC32_H(buffer + 12);
  if (!m || !channels || channels > CHANNELS || n > each || at >= back || back > 1u << 24 ||
      !(rd(RC_ADDR(sound_power_made)) & 1)) {  // (n > each: one channel over the next)
    own(c);
    return;
  }
  w32_fence_read();
  const uint32_t mask = rd(buffer + 4);
  uint8_t *fresh = RC32_H(self + 0x44);
  const limiter l = {*f32(asked + 4), (float)((1 / (double)*f32(asked + 8) - 1) * 0.05), *f32(self + 0x3c),
                     *f32(self + 0x40), *f32(RC_ADDR(sound_power_scale)), back};
  const int apart = !linked && !*(const uint8_t *)RC32_H(asked + 0x1c) && mask & 8;  // the low channel is
  const uint32_t low = apart ? (uint32_t)__builtin_popcount(mask) : 0;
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
      for (uint32_t i = 0; i < followers; i++)
        same &= same_floats(&kept[i].gain, &f[i].gain, 2) && kept[i].hold == f[i].hold;
      w32_native_checked(&w32_native_sound, linked ? "the limiter, linked" : "the limiter, each channel", same);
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

// --- the swept delay ----------------------------------------------------------------------------------------------
// A sound with itself of a moment before, which is read between two samples of the line, further on or less far as the
// sweep says; and what is read goes into the line again. Its three gains go to new ones in the course of a call.
// this: +0 how far back, +4 how far the sweep goes, +8 the line's samples, +0x10 the place to write, +0x14 the gains
// (into the line, of what is read, of the line's new sample), +0x20 those to come to
typedef struct {
  float in, read, line;
} gains;
static inline float between(uint32_t line, uint32_t a, uint32_t b, float part) {
  return (1 - part) * *f32(line + 4 * a) + *f32(line + 4 * b) * part;
}
static inline float swept(gains *g, const gains *step, float read, float *line, float in) {
  g->read += step->read, g->in += step->in;
  const float now = read * g->in + in;
  *line = now, g->line += step->line;
  return now * g->line + read * g->read;
}
// The place in the line stands in the sum with the sweep, and so in its rounding: as the game has it, taken by the
// line's length for the samples in a row (at least eight, clear of both ends of the line) and not for the others
static uint32_t swept_delay(uint32_t back, uint32_t depth, uint32_t size, uint32_t to, gains g, const gains *step,
                            float *sound, uint32_t n, const float *sweep, uint32_t line) {
  const uint32_t ahead = size - back, last = size - depth - 1;
  while (n) {
    const uint32_t from = (ahead + to) % size;
    uint32_t row = last - from < size - to - 1 ? last - from : size - to - 1;
    row = row < n ? row : n;
    if (from < last && from >= depth && to != size - 1 && row >= 8) {
      row &= ~7u;
      for (uint32_t k = 0; k < row; k++) {
        const double at = sweep[k] * (double)depth + (double)(from + k);
        const uint32_t a = (uint32_t)whole(at);
        const float read = between(line, a, a + 1, (float)(at - (double)a));
        sound[k] = swept(&g, step, read, f32(line + 4 * (to + k)), sound[k]);
      }
      sound += row, sweep += row, to += row, n -= row;
    } else {
      const double at = *sweep++ * (double)depth + (double)(ahead + to);
      const uint32_t a = (uint32_t)whole(at);
      const float read = between(line, a % size, (a + 1) % size, (float)(at - (double)a));
      *sound = swept(&g, step, read, f32(line + 4 * to), *sound);
      sound++, to = (to + 1) % size, n--;
    }
  }
  return to;
}
// (this@ecx, sound, samples, sweep, line), ret 0x10
void RC_WFN(sound_delay_swept)(rc_ctx *c);
void RC_FN(sound_delay_swept)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_sound, 1);
  const uint32_t sp = (uint32_t)c->r[4], self = (uint32_t)c->r[1], n = rd(sp + 8), line = rd(sp + 16);
  const uint32_t back = rd(self), depth = rd(self + 4), size = rd(self + 8), to = rd(self + 0x10);
  if (!m || !size || size > 1u << 24 || back > size || to >= size || n > 1u << 24) {
    RC_WFN(sound_delay_swept)(c);
    return;
  }
  w32_fence_read();
  float *sound = f32(rd(sp + 4));
  const float *sweep = f32(rd(sp + 12)), *has = f32(self + 0x14), *gets = f32(self + 0x20);
  // (in the object the gain of what is read comes second)
  const gains g = {has[0], has[1], has[2]};
  const gains step = {(gets[0] - has[0]) / (float)n, (gets[1] - has[1]) / (float)n, (gets[2] - has[2]) / (float)n};
  if (m == W32_BOTH) {
    float *y = malloc(4 * ((size_t)n + 1)), *held = malloc(4 * (size_t)size), *was = malloc(4 * (size_t)size);
    uint32_t end = 0;
    const int both = y && held && was;
    if (both) {  // the native one first, on the line itself, which is then put back
      memcpy(y, sound, 4 * (size_t)n), memcpy(was, f32(line), 4 * (size_t)size);
      end = swept_delay(back, depth, size, to, g, &step, y, n, sweep, line);
      memcpy(held, f32(line), 4 * (size_t)size), memcpy(f32(line), was, 4 * (size_t)size);
    }
    RC_WFN(sound_delay_swept)(c);
    if (both)
      w32_native_checked(&w32_native_sound, "the swept delay",
                         end == rd(self + 0x10) && same_floats(y, sound, n) && same_floats(held, f32(line), size));
    free(y), free(held), free(was);
    return;
  }
  w32_fence_write();
  const uint32_t end = swept_delay(back, depth, size, to, g, &step, sound, n, sweep, line);
  memcpy(f32(self + 0x14), f32(self + 0x20), 12);
  w32_wr32(self + 0x10, end);
  w32_fence_read();
  w32_guest_ret(c, 0, 0x10);
}

// --- the equaliser's filter ---------------------------------------------------------------------------------------
// One band over every channel: five numbers (of the sample, the two before it, and the two that went out before), and
// of each channel those four samples. Two channels go side by side
static inline __attribute__((always_inline)) void band(const float *by, float *kept, float *x, uint32_t each,
                                                       uint32_t n, uint32_t lanes) {
  v4 b[5], m[4] = {{0}};
  for (int i = 0; i < 5; i++) b[i] = (v4){by[i], by[i], by[i], by[i]};
  for (uint32_t i = 0; i < 4 * lanes; i++) m[i & 3][i >> 2] = kept[i];
  v4 in1 = m[0], in2 = m[1], out1 = m[2], out2 = m[3];
  for (uint32_t k = 0; k < n; k++) {
    const v4 in = {x[k], lanes > 1 ? x[each + k] : 0};
    const v4 out = out1 * b[3] + (out2 * b[4] + (in1 * b[1] + (in2 * b[2] + in * b[0])));
    in2 = in1, in1 = in, out2 = out1, out1 = out;
    x[k] = out[0];
    if (lanes > 1) x[each + k] = out[1];
  }
  m[0] = in1, m[1] = in2, m[2] = out1, m[3] = out2;
  for (uint32_t i = 0; i < 4 * lanes; i++) kept[i] = m[i & 3][i >> 2];
}
static void bands(const float *by, float *kept, float *x, uint32_t each, uint32_t n, uint32_t channels) {
  uint32_t i = 0;
  for (; i + 2 <= channels; i += 2) band(by, kept + 4 * i, x + i * each, each, n, 2);
  if (i < channels) band(by, kept + 4 * i, x + i * each, each, n, 1);
}
// (numbers@eax, samples kept@edi, buffer, channels), the caller cleans up
void RC_WFN(parametric_eq_biquad)(rc_ctx *c);
void RC_FN(parametric_eq_biquad)(rc_ctx *c) {
  enum { MOST = 18 };
  const int m = w32_native_mode(&w32_native_sound, 1);
  const uint32_t sp = (uint32_t)c->r[4], buffer = rd(sp + 4), channels = rd(sp + 8);
  const uint32_t each = *(const uint16_t *)RC32_H(buffer + 12), n = *(const uint16_t *)RC32_H(buffer + 14);
  if (!m || channels > MOST || n > each) {
    RC_WFN(parametric_eq_biquad)(c);
    return;
  }
  w32_fence_read();
  const float *by = f32((uint32_t)c->r[0]);
  float *kept = f32((uint32_t)c->r[7]), *x = f32(rd(buffer));
  if (m == W32_BOTH) {
    float *y = malloc(4 * ((size_t)channels * each + 1)), after[4 * MOST];
    if (y) {
      memcpy(y, x, 4 * (size_t)channels * each), memcpy(after, kept, 16 * (size_t)channels);
      bands(by, after, y, each, n, channels);
    }
    RC_WFN(parametric_eq_biquad)(c);
    if (y)
      w32_native_checked(&w32_native_sound, "the equaliser",
                         same_floats(y, x, channels * each) && same_floats(after, kept, 4 * channels));
    free(y);
    return;
  }
  w32_fence_write();
  bands(by, kept, x, each, n, channels);
  w32_fence_read();
  w32_guest_ret(c, 0, 0);
}

// --- four filters one after the other ------------------------------------------------------------------------------
// FutzBox's first: each sample goes through all four. {five numbers of each, .., +0x60 of each the two samples that
// came in before and the two that went out, ..}
typedef struct {
  float k[4][5], unused[4];
  struct { float in1, in2, out1, out2, unused[2]; } was[4];
} cascade;
_Static_assert(offsetof(cascade, was) == 0x60 && sizeof(cascade) == 0xc0, "as the game lays it out");
static void cascaded(cascade *s, const float *in, float *out, uint32_t n) {
  float now[4], last[4], out1[4], out2[4];
  for (int i = 0; i < 4; i++)
    now[i] = s->was[i].in1, last[i] = s->was[i].in2, out1[i] = s->was[i].out1, out2[i] = s->was[i].out2;
  for (uint32_t j = 0; j < n; j++) {
    float x = in[j];
    for (int i = 0; i < 4; i++) {
      const float *k = s->k[i];
      const float y = x * k[0] + now[i] * k[1] + last[i] * k[2] - out1[i] * k[3] - out2[i] * k[4];
      last[i] = now[i], now[i] = x, out2[i] = out1[i], out1[i] = x = y;
    }
    out[j] = x;
  }
  for (int i = 0; i < 4; i++)
    s->was[i].in1 = now[i], s->was[i].in2 = last[i], s->was[i].out1 = out1[i], s->was[i].out2 = out2[i];
}
// (how many@ecx, out@edx, this, in), the caller cleans up; out may be in
void RC_WFN(biquad_cascade)(rc_ctx *c);
void RC_FN(biquad_cascade)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_sound, 1);
  const uint32_t sp = (uint32_t)c->r[4], self = rd(sp + 4), from = rd(sp + 8), to = (uint32_t)c->r[2];
  const uint32_t n = (uint32_t)c->r[1], size = 4 * n;
#define APART(a, an, b, bn) ((a) + (an) <= (b) || (b) + (bn) <= (a))
  if (!m || n >> 24 || !APART(from, size, self, sizeof(cascade)) || !APART(to, size, self, sizeof(cascade)) ||
      (from != to && !APART(from, size, to, size))) {
    RC_WFN(biquad_cascade)(c);
    return;
  }
#undef APART
  w32_fence_read();
  cascade *s = RC32_H(self);
  if (m == W32_BOTH) {
    float *y = malloc(size + 4);
    cascade after = *s;
    if (y) cascaded(&after, f32(from), y, n);
    RC_WFN(biquad_cascade)(c);
    if (y)
      w32_native_checked(&w32_native_sound, "four filters",
                         same_floats(y, f32(to), n) && same_floats((float *)&after, (float *)s, sizeof after / 4));
    free(y);
    return;
  }
  w32_fence_write();
  cascaded(s, f32(from), f32(to), n);
  w32_fence_read();
  w32_guest_ret(c, self, 0);
}

// --- the level shaper ---------------------------------------------------------------------------------------------
// How far a sample is over a threshold, followed, looks a number up in a table, between two of its places; that is
// followed in its turn, with one speed up and another down, and is the sample's gain. Then a kink for what is low, the
// range from -1 to 1, and a filter; and some of the sample as it came is put to it
typedef struct {
  float x0[2], threshold, x1, now_by, before_by, back_by;
  float up, down, more, x2, low;  // +0x1c
  float in0, in1, in2, out1, out2, x3[3];
  float first, came, above, level;  // +0x50; the last three and what is marked so are what it remembers
  float shift, gain /* so */, x4, all, bend;
  float y1, y2, z1, z2 /* so */, x5[2];  // +0x74
  float last, wet, dry, table[];         // +0x8c
} shaper;
_Static_assert(offsetof(shaper, up) == 0x1c && offsetof(shaper, first) == 0x50 && offsetof(shaper, y1) == 0x74 &&
                   offsetof(shaper, last) == 0x8c && offsetof(shaper, table) == 0x98, "the game's");
static void shaped(shaper *s, uint32_t state, const float *in, float *out, uint32_t n) {
  float came = s->came, above = s->above, level = s->level, gain = s->gain;
  float y1 = s->y1, y2 = s->y2, z1 = s->z1, z2 = s->z2;
  for (uint32_t k = 0; k < n; k++) {
    came = in[k] * s->first;
    const float height = fabsf(came), most = height < 1 ? height : 1, was = above, more = most - s->threshold;
    above = more > 0 ? more : 0;
    level = (was * s->before_by + above * s->now_by) * 0.5f - level * s->back_by;
    const float place = level * 255;
    const int fits = place > -0x1p31f && place < 0x1p31f;
    const int32_t at = fits ? (int32_t)place : INT32_MIN;
    double floor_of = at;
    if (!fits) floor_of = floor(place);
    else floor_of -= floor_of > place;
    const float part = (float)((double)place - floor_of + 0.0);  // (+ 0: a -0 less its floor is 0)
    if (at < 0) {  // the table read before its start is this state
      s->came = came, s->above = above, s->level = level, s->gain = gain;
      s->y1 = y1, s->y2 = y2, s->z1 = z1, s->z2 = z2;
    }
    const uint32_t table = state + (uint32_t)offsetof(shaper, table) + 4 * (uint32_t)at;
    const float to = *f32(table + 4) * part - (part - s->shift) * *f32(table) - gain;
    gain = (level * s->more + (0 > to ? s->down : s->up)) * to + gain;
    const float x = gain * came * s->all, bent = (s->low > x ? s->bend : 0) * x + x;
    const float under = bent < 1 ? bent : 1, y = under > -1 ? under : -1;
    const float z = y2 * s->in2 + (y1 * s->in1 + s->in0 * y) - z1 * s->out1 - z2 * s->out2;
    y2 = y1, y1 = y, z2 = z1, z1 = z;
    out[k] = s->dry * came + s->wet * (z * s->last);
  }
  s->came = came, s->above = above, s->level = level, s->gain = gain;
  s->y1 = y1, s->y2 = y2, s->z1 = z1, s->z2 = z2;
}
// (state, in, out, samples), the caller cleans up
void RC_WFN(sound_shaper)(rc_ctx *c);
void RC_FN(sound_shaper)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_sound, 1);
  const uint32_t sp = (uint32_t)c->r[4], state = rd(sp + 4), n = rd(sp + 16);
  if (!m || !n || n > 1u << 24) {
    RC_WFN(sound_shaper)(c);
    return;
  }
  w32_fence_read();
  shaper *s = (shaper *)f32(state);
  float *in = f32(rd(sp + 8)), *out = f32(rd(sp + 12));
  if (m == W32_BOTH) {
    enum { STATE = offsetof(shaper, table) / 4 };
    float *y = malloc(4 * (size_t)n), was[STATE], after[STATE];
    if (y) {  // the native one first, on the state itself, which is then put back
      memcpy(was, s, sizeof was);
      shaped(s, state, in, y, n);
      memcpy(after, s, sizeof was), memcpy(s, was, sizeof was);
    }
    RC_WFN(sound_shaper)(c);
    if (y)
      w32_native_checked(&w32_native_sound, "the shaper",
                         same_floats(y, out, n) && same_floats(after, (const float *)s, STATE));
    free(y);
    return;
  }
  w32_fence_write();
  shaped(s, state, in, out, n);
  w32_fence_read();
  w32_guest_ret(c, 0, 0);
}
