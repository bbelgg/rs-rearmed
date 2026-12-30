// Override module `effects`: the busiest sums of the Mac game's sound engine (Wwise), natively, on Linux
// (busy.h says how such a module works). RS_NATIVE_EFFECTS=0 is the game's own.
//
// Each computes what the game's code does, to the last bit: its sums in their order, each in single precision, none
// joined into one rounding. What differs is what is asked beside them. The translation asks after every sum whether it
// is a NaN, as an ARM processor makes another one than x86's. A sum of a NaN is a NaN, so here a step's last results
// are asked alone: where one is a NaN, the step is made again with x86's rule at every sum (EXACT), before anything of
// it is written.
//
// Memory order: each works on its effect's own state and on the block of sound it was given, on the thread that mixes,
// waits for nothing, and tells other threads nothing by what it writes, so fences at its two edges are enough. The
// translation of most is relaxed in the same way (names/relaxed.list); of peak_limiter_linked, dc_filter,
// dc_filter_gain, delay_swap and flanger_delay it isn't, and has a fence at every read and write.
//
// RS_NATIVE_EFFECTS=check runs both, one after the other from the same state, and compares every byte either may write
// (the lines `parts` below); the sound goes on with the game's own.
#include <math.h>

#include "busy.h"
#include "rc_sse.h"

static busy_part effects = {"RS_NATIVE_EFFECTS", "the sound effects", -1};
// What a call may write, for `check`: a function of each effect fills it in
typedef struct {
  void *p;
  size_t n;
} effect_part;
typedef int (*effect_parts)(const rc_ctx *c, effect_part *v);
enum { PARTS = 8 };
static _Thread_local int effect_inside;  // 1 + BUSY_OWN or BUSY_NATIVE: what a call within a compared one runs

static __attribute__((noinline)) void effect_both(rc_ctx *c, const char *name, rc_fn native, effect_parts parts) {
  static _Thread_local uint8_t *kept;
  static _Thread_local size_t room;
  effect_part v[PARTS];
  busy_enter();
  const int n = parts(c, v);
  size_t all = 0, at = 0;
  int same = 1;
  for (int i = 0; i < n; i++) all += v[i].n;
  if (room < 2 * all) free(kept), kept = malloc(room = 2 * all);
  if (!kept) {  // (no memory to compare in: the game's own alone)
    room = 0;
    effect_inside = 1 + BUSY_OWN;
    native(c);
    effect_inside = 0;
    return;
  }
  const rc_ctx before = *c;
  for (int i = 0; i < n; at += v[i++].n) memcpy(kept + at, v[i].p, v[i].n);
  effect_inside = 1 + BUSY_NATIVE;
  native(c);
  for (int i = 0; i < n; at += v[i++].n) memcpy(kept + at, v[i].p, v[i].n);
  at = 0;
  for (int i = 0; i < n; at += v[i++].n) memcpy(v[i].p, kept + at, v[i].n);
  *c = before;
  effect_inside = 1 + BUSY_OWN;
  native(c);
  effect_inside = 0;
  for (int i = 0; i < n; at += v[i++].n) same &= !memcmp(v[i].p, kept + at, v[i].n);
  busy_leave();
  busy_checked(&effects, name, same);
}
// The game's own where that is asked for, or both
#define EFFECT_OR_GAMES(name, c)                                                     \
  const int mode_ = effect_inside ? effect_inside - 1 : busy_mode(&effects);         \
  if (mode_ == BUSY_OWN) {                                                           \
    BUSY_GAMES(name, c);                                                             \
    return;                                                                          \
  }                                                                                  \
  if (__builtin_expect(mode_ == BUSY_BOTH, 0)) return effect_both(c, #name, RC_FN(name), parts_##name)
#define ARG0(c, T) ((T *)(uintptr_t)(c)->r[7])
#define ARG1(c, T) ((T *)(uintptr_t)(c)->r[6])
#define ARG2(c, T) ((T *)(uintptr_t)(c)->r[2])
#define ARG3(c, T) ((T *)(uintptr_t)(c)->r[1])
#define ARG_N(c, r_) ((size_t)(uint32_t)(c)->r[r_])
#define PARTS_OF(name) static int parts_##name(const rc_ctx *c, effect_part *v)
#define PARTS_ARE(...)                                      \
  const effect_part all_[] = {__VA_ARGS__};                 \
  _Static_assert(sizeof all_ <= PARTS * sizeof *v, "parts"); \
  memcpy(v, all_, sizeof all_);                             \
  return (int)(sizeof all_ / sizeof *all_)

// --- sums: x is 0 for plain ones, EXACT for x86's NaN (the first operand's, else the second's, else the negative one)
#define EXACT 1
typedef rc_vf4 v4;
typedef float v2 __attribute__((vector_size(8), aligned(4)));
typedef float v4u __attribute__((vector_size(16), aligned(4), may_alias));
RC_AI float add(float a, float b, int x) { return x ? rc_xnanf(a + b, a, b) : a + b; }
RC_AI float sub(float a, float b, int x) { return x ? rc_xnanf(a - b, a, b) : a - b; }
RC_AI float mul(float a, float b, int x) { return x ? rc_xnanf(a * b, a, b) : a * b; }
RC_AI float quo(float a, float b, int x) { return x ? rc_xnanf(a / b, a, b) : a / b; }
RC_AI v4 add4(v4 a, v4 b, int x) { return x ? (v4)rc_addps((rc_v128)a, (rc_v128)b) : a + b; }
RC_AI v4 sub4(v4 a, v4 b, int x) { return x ? (v4)rc_subps((rc_v128)a, (rc_v128)b) : a - b; }
RC_AI v4 mul4(v4 a, v4 b, int x) { return x ? (v4)rc_mulps((rc_v128)a, (rc_v128)b) : a * b; }
RC_AI v4 get4(const float *p) { return (v4) * (const v4u *)p; }
RC_AI void put4(float *p, v4 v) { *(v4u *)p = (v4u)v; }
RC_AI v4 all4(float f) { return (v4){f, f, f, f}; }
typedef int32_t v4i __attribute__((vector_size(16), aligned(8)));
#ifdef __clang__
#define SHUF(a, b, i, j, k, l) __builtin_shufflevector(a, b, i, j, k, l)
#else  // (gcc 11, the release's, has no __builtin_shufflevector)
#define SHUF(a, b, i, j, k, l) __builtin_shuffle(a, b, (v4i){i, j, k, l})
#endif
RC_AI int odd(float f) { return __builtin_expect(f != f, 0); }
RC_AI int odd4i(v4i same) {  // a lane that wasn't the same as itself
#if defined(__aarch64__)
  return __builtin_expect(vminvq_u32((uint32x4_t)same) == 0, 0);
#else
  return __builtin_expect(__builtin_ia32_movmskps((__m128)same) != 15, 0);
#endif
}
RC_AI int odd4(v4 v) { return odd4i((v4i)(v == v)); }
// The sum of a vector's lanes as the game takes it: (3 + 1) + (2 + 0)
RC_AI float sum4(v4 v, int x) {
  return add(add(v[3], v[1], x), add(v[2], v[0], x), x);
}

// --- the equalizer's filter ------------------------------------------------------------------------------------------
// A block of sound: its channels one after the other, `room` floats apart, n of them in use
typedef struct {
  float *p;
  uint32_t mask, state;
  uint16_t room, n;
} sound;
_Static_assert(offsetof(sound, mask) == 8 && offsetof(sound, room) == 0x10 && offsetof(sound, n) == 0x12, "sound");

static inline effect_part sound_part(const sound *s, size_t channels) {
  return (effect_part){s->p, channels ? 4 * (s->room * (channels - 1) + s->n) : 0};
}

typedef struct {
  float x1, x2, y1, y2;
} biquad_memory;
RC_AI float eq_step(const float *k, float x, float x1, float x2, float y1, float y2, int e) {
  const float y = add(add(mul(x1, k[1], e), mul(x2, k[2], e), e), mul(y1, k[3], e), e);
  return add(add(y, mul(y2, k[4], e), e), mul(x, k[0], e), e);
}
static void eq_channel(float *p, uint32_t n, const float *k, biquad_memory *m) {
  float x1 = m->x1, x2 = m->x2, y1 = m->y1, y2 = m->y2;
  for (uint32_t i = 0; i < n; i++) {
    const float x = p[i];
    float y = eq_step(k, x, x1, x2, y1, y2, 0);
    if (odd(y)) y = eq_step(k, x, x1, x2, y1, y2, EXACT);
    x2 = x1, x1 = x, y2 = y1, y1 = y;
    p[i] = y;
  }
  *m = (biquad_memory){x1, x2, y1, y2};
}
// Two channels side by side: a sample waits for the one before it, not for the other channel's
static void eq_two(float *p, float *q, uint32_t n, const float *k, biquad_memory *m) {
  v2 x1 = {m[0].x1, m[1].x1}, x2 = {m[0].x2, m[1].x2}, y1 = {m[0].y1, m[1].y1}, y2 = {m[0].y2, m[1].y2};
  const v2 k0 = {k[0], k[0]}, k1 = {k[1], k[1]}, k2 = {k[2], k[2]}, k3 = {k[3], k[3]}, k4 = {k[4], k[4]};
  for (uint32_t i = 0; i < n; i++) {
    const v2 x = {p[i], q[i]};
    v2 y = (((x1 * k1 + x2 * k2) + y1 * k3) + y2 * k4) + x * k0;
    if (odd(y[0]) || odd(y[1]))
      for (int c = 0; c < 2; c++) y[c] = eq_step(k, x[c], x1[c], x2[c], y1[c], y2[c], EXACT);
    x2 = x1, x1 = x, y2 = y1, y1 = y;
    p[i] = y[0], q[i] = y[1];
  }
  for (int c = 0; c < 2; c++) m[c] = (biquad_memory){x1[c], x2[c], y1[c], y2[c]};
}
PARTS_OF(parametric_eq_biquad) {
  PARTS_ARE(sound_part(ARG0(c, sound), ARG_N(c, 1)), {ARG2(c, void), sizeof(biquad_memory) * ARG_N(c, 1)});
}
void RC_FN(parametric_eq_biquad)(rc_ctx *c) {
  EFFECT_OR_GAMES(parametric_eq_biquad, c);
  OV_ARGS_OF(parametric_eq_biquad, a, c);
  const sound *s = OV_PTR(a, const sound);
  const float *asked = OV_PTR(a, const float);
  biquad_memory *m = OV_PTR(a, biquad_memory);
  const uint32_t channels = OV_U32(a);
  busy_enter();
  if (channels) {
    const float k[5] = {asked[0], asked[1], asked[2], asked[3], asked[4]};
    const size_t room = s->room, n = s->n;
    float *p = s->p;
    uint32_t i = 0;
    if (room >= n)
      for (; i + 2 <= channels; i += 2) eq_two(p + room * i, p + room * (i + 1), n, k, m + i);
    for (; i < channels; i++) eq_channel(p + room * i, n, k, m + i);
  }
  busy_leave();
  ov_ret_void(c);
}

// --- the expander ----------------------------------------------------------------------------------------------------
typedef struct {
  uint8_t before[0x24];
  uint32_t channels, rate;
  uint32_t more;
  float power;  // how much of the power before is kept
  uint32_t more2;
  struct {
    float gain, power;
  } *was;  // a channel's
  float attack, attack_keeps, release, release_keeps;
  uint8_t low_too;  // the low-frequency channel, the last, too
} expander;
_Static_assert(offsetof(expander, channels) == 0x24 && offsetof(expander, power) == 0x30 &&
               offsetof(expander, was) == 0x38 && offsetof(expander, attack) == 0x40 &&
               offsetof(expander, low_too) == 0x50, "expander");
typedef struct {
  float threshold, ratio, attack, release;
} expander_asked;

// How much is kept from one sample to the next so that a change takes `time` seconds: expf(-2.2 / (rate * time)), the
// game's own import
static float expander_keeps(uint32_t rate, float time) {
  float (*const exp_)(float) = *(float (**)(float))(uintptr_t)RC_GA(la_expf);
  return exp_(quo(rc_f32(0xc00ccccd), mul((float)(int64_t)rate, time, EXACT), EXACT));
}
typedef struct {
  float x, power, gain;
} expander_made;
RC_AI expander_made expander_step(float x, float power, float gain, float keeps, float attack, float release,
                                  float threshold, float slope, int e) {
  const float ln2 = rc_f32(0x3f317218), db = rc_f32(0x408af968), third = rc_f32(0x3eaaaaab);
  const float now = add(mul(x, x, e), rc_f32(0x15f79688), e);  // 1e-25: no logarithm of nothing
  power = add(mul(sub(power, now, e), keeps, e), now, e);
  // The power in dB, below 0 dB as a positive number: its exponent, and a series for its mantissa
  const uint32_t u = rc_u32f(power);
  const float m = rc_f32((u & 0x7fffff) | 0x3f800000);
  const float t = quo(m - 1.0f, m + 1.0f, e);  // (a mantissa: neither is a NaN)
  const float low = mul(add(mul(mul(t, t, e), third, e), 1.0f, e), mul(t, -2.0f, e), e);
  float want = add(mul(add(mul(127.0f - (float)(int32_t)(u >> 23 & 0xff), ln2, e), low, e), db, e), threshold, e);
  want = rc_maxf(want, 0.0f);
  const float by = 0.0f <= sub(want, gain, e) ? release : attack;
  gain = add(mul(sub(gain, want, e), by, e), want, e);
  // 10^(dB / 20): the exponent and the mantissa of a number made as an integer
  const float down = mul(gain, slope, e);
  float scale = 0.0f;
  if (mul(down, rc_f32(0xbd4ccccd), e) >= -37.0f) {
    const uint32_t i = (uint32_t)rc_cvtt_f32_i64(add(mul(down, rc_f32(0xc9aa152d), e), rc_f32(0x4e7e0000), e));
    const float f = rc_f32((i & 0x7fffff) | 0x3f800000);
    const float g = add(mul(add(mul(f, rc_f32(0x3ea67f46), e), rc_f32(0x3caa70de), e), f, e), rc_f32(0x3f272ddb), e);
    scale = mul(rc_f32(i & 0xff800000), g, e);
  }
  return (expander_made){mul(x, scale, e), power, gain};
}
static __attribute__((noinline, cold)) expander_made expander_exact(float x, float power, float gain, float keeps,
                                                                    float attack, float release, float threshold,
                                                                    float slope) {
  return expander_step(x, power, gain, keeps, attack, release, threshold, slope, EXACT);
}
PARTS_OF(expander_gain) {
  expander *s = ARG0(c, expander);
  PARTS_ARE({s, sizeof *s}, {s->was, sizeof *s->was * s->channels}, sound_part(ARG1(c, sound), s->channels));
}
void RC_FN(expander_gain)(rc_ctx *c) {
  EFFECT_OR_GAMES(expander_gain, c);
  OV_ARGS_OF(expander_gain, a, c);
  expander *s = OV_PTR(a, expander);
  const sound *b = OV_PTR(a, const sound);
  const expander_asked *asked = OV_PTR(a, const expander_asked);
  busy_enter();
  const float threshold = asked->threshold, ratio = asked->ratio;
  if (asked->attack < s->attack || asked->attack > s->attack) {  // (a NaN is no change)
    s->attack = asked->attack;
    s->attack_keeps = expander_keeps(s->rate, asked->attack);
  }
  if (asked->release < s->release || asked->release > s->release) {
    s->release = asked->release;
    s->release_keeps = expander_keeps(s->rate, asked->release);
  }
  const float attack = s->attack_keeps, release = s->release_keeps, keeps = s->power;
  const uint32_t channels = s->channels - ((b->mask & 8) && !s->low_too);
  if (channels) {
    const float slope = add(ratio, -1.0f, EXACT);
    const size_t room = b->room, n = b->n;
    for (uint32_t i = 0; i < channels; i++) {
      float *p = b->p + room * i;
      float gain = s->was[i].gain, power = s->was[i].power;
      for (size_t j = 0; j < n; j++) {
        expander_made m = expander_step(p[j], power, gain, keeps, attack, release, threshold, slope, 0);
        if (odd(m.x) || odd(m.power) || odd(m.gain))
          m = expander_exact(p[j], power, gain, keeps, attack, release, threshold, slope);
        p[j] = m.x, power = m.power, gain = m.gain;
      }
      s->was[i].power = power, s->was[i].gain = gain;
    }
  }
  busy_leave();
  ov_ret_void(c);
}

// --- the room reverb -------------------------------------------------------------------------------------------------
// The feedback delay network: four delay lines, a one-pole filter after each, and each line fed with all of them
typedef struct {
  struct {
    uint32_t size, more;
    float *p;
    uint32_t at, more2;
  } line[4];
  struct {
    float was, in, back;
  } filter[4];
} network;
_Static_assert(offsetof(network, filter) == 0x60 && sizeof(((network *)0)->line[0]) == 0x18, "network");

RC_AI v4 network_of(const network *s, size_t field) {
  const float *f = (const float *)((const char *)s->filter + field);
  return (v4){f[0], f[3], f[6], f[9]};
}
typedef struct {
  v4 y[4];  // y[f]: the four filters' at the frame f
  v4 u[4];  // u[l]: the four frames of the filter l
} network_made;
RC_AI network_made network_filter(const v4 in[4], v4 was, v4 gain, v4 back, int e) {
  // Frames from lines: four by four turned over
  const v4 a = SHUF(in[0], in[1], 0, 4, 1, 5), b = SHUF(in[2], in[3], 0, 4, 1, 5);
  const v4 d = SHUF(in[0], in[1], 2, 6, 3, 7), g = SHUF(in[2], in[3], 2, 6, 3, 7);
  network_made r;
  r.y[0] = add4(mul4(was, back, e), mul4(SHUF(a, b, 0, 1, 4, 5), gain, e), e);
  r.y[1] = add4(mul4(back, r.y[0], e), mul4(SHUF(a, b, 2, 3, 6, 7), gain, e), e);
  r.y[2] = add4(mul4(back, r.y[1], e), mul4(SHUF(d, g, 0, 1, 4, 5), gain, e), e);
  r.y[3] = add4(mul4(back, r.y[2], e), mul4(SHUF(d, g, 2, 3, 6, 7), gain, e), e);
  const v4 h = SHUF(r.y[0], r.y[1], 0, 4, 1, 5), i = SHUF(r.y[2], r.y[3], 0, 4, 1, 5);
  const v4 j = SHUF(r.y[0], r.y[1], 2, 6, 3, 7), k = SHUF(r.y[2], r.y[3], 2, 6, 3, 7);
  r.u[0] = SHUF(h, i, 0, 1, 4, 5), r.u[1] = SHUF(h, i, 2, 3, 6, 7);
  r.u[2] = SHUF(j, k, 0, 1, 4, 5), r.u[3] = SHUF(j, k, 2, 3, 6, 7);
  return r;
}
RC_AI v4 network_out(const v4 u[4], v4 out, int e) {
  return sub4(add4(add4(u[0], u[2], e), out, e), add4(u[1], u[3], e), e);
}
RC_AI void network_back(const v4 u[4], v4 in, v4 back[4], int e) {
  const v4 all = add4(add4(add4(u[0], u[1], e), u[2], e), u[3], e);
  const v4 m = add4(mul4(all, all4(-0.5f), e), in, e);
  back[0] = add4(u[1], m, e), back[1] = add4(u[2], m, e), back[2] = add4(u[3], m, e), back[3] = add4(m, u[0], e);
}
RC_AI v4 network_one(v4 in, v4 was, v4 gain, v4 back, int e) {
  return add4(mul4(was, back, e), mul4(in, gain, e), e);
}
RC_AI v4 network_one_back(v4 y, float in, int e) {  // for the lines, the first one's from the second filter
  const v4 m = add4(all4(sum4(mul4(y, all4(-0.5f), e), e)), y, e);
  return add4(all4(in), SHUF(m, m, 1, 2, 3, 0), e);
}
PARTS_OF(roomverb_fdn) {
  network *s = ARG0(c, network);
  PARTS_ARE({s, sizeof *s}, {s->line[0].p, 4ull * s->line[0].size}, {s->line[1].p, 4ull * s->line[1].size},
            {s->line[2].p, 4ull * s->line[2].size}, {s->line[3].p, 4ull * s->line[3].size},
            {ARG3(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(roomverb_fdn)(rc_ctx *c) {
  EFFECT_OR_GAMES(roomverb_fdn, c);
  OV_ARGS_OF(roomverb_fdn, a, c);
  network *s = OV_PTR(a, network);
  const float *in = OV_PTR(a, const float);
  uint32_t n = OV_U32(a);
  float *out = OV_PTR(a, float);
  busy_enter();
  const v4 gain = network_of(s, 4);
  v4 back = network_of(s, 8), was = network_of(s, 0);
  back = (v4)((v4i)back ^ (v4i){INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN});
  do {
    uint32_t run = n;  // until a line's end
    float *line[4];
    for (int l = 0; l < 4; l++) {
      const uint32_t left = s->line[l].size - s->line[l].at;
      if (left < run) run = left;
      line[l] = s->line[l].p + s->line[l].at;
    }
    uint32_t i = 0;
    for (; i < (run & ~3u); i += 4) {
      const v4 tap[4] = {get4(line[0] + i), get4(line[1] + i), get4(line[2] + i), get4(line[3] + i)};
      network_made m = network_filter(tap, was, gain, back, 0);
      const v4 mixed = get4(out + i);
      v4 o = network_out(m.u, mixed, 0), to[4];
      if (odd4(o)) m = network_filter(tap, was, gain, back, EXACT), o = network_out(m.u, mixed, EXACT);
      put4(out + i, o);
      const v4 fed = get4(in + i);
      network_back(m.u, fed, to, 0);
      if (odd4i((v4i)(to[0] == to[0]) & (v4i)(to[1] == to[1]) & (v4i)(to[2] == to[2]) & (v4i)(to[3] == to[3])))
        network_back(m.u, fed, to, EXACT);
      for (int l = 0; l < 4; l++) put4(line[l] + i, to[l]);
      was = m.y[3];
    }
    for (; i < run; i++) {
      const v4 tap = {line[0][i], line[1][i], line[2][i], line[3][i]}, sign = {1, -1, 1, -1};
      v4 y = network_one(tap, was, gain, back, 0);
      if (odd4(y)) y = network_one(tap, was, gain, back, EXACT);
      out[i] = add(sum4(mul4(y, sign, EXACT), EXACT), out[i], EXACT);
      const v4 to = network_one_back(y, in[i], EXACT);
      for (int l = 0; l < 4; l++) line[l][i] = to[l];
      was = y;
    }
    for (int l = 0; l < 4; l++) {
      s->line[l].at += run;
      if (s->line[l].at == s->line[l].size) s->line[l].at = 0;
    }
    in += run, out += run, n -= run;
  } while (n);
  for (int l = 0; l < 4; l++) s->filter[l].was = was[l];
  busy_leave();
  ov_ret_void(c);
}

// The early reflections: a delay line read at up to 64 places for each ear, each with a gain of its own
typedef struct {
  uint32_t size, more;
  float *p;
  uint32_t at;
  float gain[2][64];
  uint16_t place[2][64];  // each goes round the line by itself
  uint16_t next[2];       // the place that comes to the line's end first
  uint16_t places[2];
} reflections;
_Static_assert(offsetof(reflections, gain) == 0x14 && offsetof(reflections, place) == 0x214 &&
               offsetof(reflections, next) == 0x314 && offsetof(reflections, places) == 0x318, "reflections");

RC_AI v4 reflections_tap(const reflections *s, int ear, uint32_t i, uint32_t frame, int e) {
  return mul4(all4(s->gain[ear][i]), get4(s->p + (uint16_t)(s->place[ear][i] + frame)), e);
}
static __attribute__((noinline, cold)) void reflections_exact(const reflections *s, uint32_t frame, v4 ear[2]) {
  const uint32_t both = (s->places[0] < s->places[1] ? s->places[0] : s->places[1]) & ~3u;
  for (int k = 0; k < 2; k++) {
    v4 all = all4(0);
    for (uint32_t i = 0; i < s->places[k]; i++) {
      const v4 tap = reflections_tap(s, k, i, frame, EXACT);
      // (which NaN of two is kept: the game adds the second ear's last places the other way round)
      all = k && i >= both ? add4(all, tap, EXACT) : add4(tap, all, EXACT);
    }
    ear[k] = all;
  }
}
PARTS_OF(roomverb_early_reflections) {
  reflections *s = ARG0(c, reflections);
  const size_t n = 4 * ARG_N(c, 8);
  PARTS_ARE({s, sizeof *s}, {s->p, 4ull * s->size}, {ARG2(c, float), n}, {ARG3(c, float), n});
}
void RC_FN(roomverb_early_reflections)(rc_ctx *c) {
  EFFECT_OR_GAMES(roomverb_early_reflections, c);
  OV_ARGS_OF(roomverb_early_reflections, a, c);
  reflections *s = OV_PTR(a, reflections);
  const float *in = OV_PTR(a, const float);
  float *left = OV_PTR(a, float), *right = OV_PTR(a, float);
  uint32_t n = OV_U32(a);
  busy_enter();
  const uint32_t places[2] = {s->places[0], s->places[1]};
  const uint32_t both = places[0] < places[1] ? places[0] : places[1];
  while (n) {
    uint32_t run = n;  // until the line's end, for what is written and for each ear's next place
    for (int k = 0; k < 2; k++) {
      const uint32_t left_ = s->size - s->place[k][s->next[k]];
      if (left_ < run) run = left_;
    }
    if (s->size - s->at < run) run = s->size - s->at;
    const uint32_t whole = run & ~3u;  // (fewer than four are neither played nor counted in the places)
    for (uint32_t f = 0; f < whole; f += 4) {
      put4(s->p + (uint32_t)(s->at + f), get4(in + f));
      v4 ear[2] = {all4(0), all4(0)};
      uint32_t i = 0;
      for (; i < both; i++) {
        ear[0] = reflections_tap(s, 0, i, f, 0) + ear[0];
        ear[1] = reflections_tap(s, 1, i, f, 0) + ear[1];
      }
      for (uint32_t j = i; j < places[0]; j++) ear[0] = reflections_tap(s, 0, j, f, 0) + ear[0];
      for (uint32_t j = i; j < places[1]; j++) ear[1] = reflections_tap(s, 1, j, f, 0) + ear[1];
      if (odd4i((v4i)(ear[0] == ear[0]) & (v4i)(ear[1] == ear[1]))) reflections_exact(s, f, ear);
      put4(left + f, ear[0]), put4(right + f, ear[1]);
    }
    if (whole) {
      s->at += whole;
      for (int k = 0; k < 2; k++)
        for (uint32_t i = 0; i < places[k]; i++) s->place[k][i] += whole;
      in += whole, left += whole, right += whole;
    }
    for (int k = 0; k < 2; k++)
      if (s->place[k][s->next[k]] == s->size) {
        s->place[k][s->next[k]] = 0;
        s->next[k] = (uint16_t)(s->next[k] + 1) % (uint16_t)places[k];
      }
    if (s->at == s->size) s->at = 0;
    n -= run;
  }
  busy_leave();
  ov_ret_void(c);
}

// The all-pass: a delay line of pairs, what came in and what went out
typedef struct {
  uint32_t size, more;
  float (*p)[2];
  uint32_t at;
  float gain;
} allpass;
_Static_assert(offsetof(allpass, at) == 0x10 && offsetof(allpass, gain) == 0x14, "allpass");
RC_AI float allpass_step(float x, const float was[2], float gain, int e) {
  return add(mul(sub(x, was[1], e), gain, e), was[0], e);
}
PARTS_OF(roomverb_allpass) {
  allpass *s = ARG0(c, allpass);
  PARTS_ARE({s, sizeof *s}, {s->p, 8ull * s->size}, {ARG1(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(roomverb_allpass)(rc_ctx *c) {
  EFFECT_OR_GAMES(roomverb_allpass, c);
  OV_ARGS_OF(roomverb_allpass, a, c);
  allpass *s = OV_PTR(a, allpass);
  float *p = OV_PTR(a, float);
  uint32_t n = OV_U32(a);
  busy_enter();
  const float gain = s->gain;
  uint32_t at = s->at;
  do {
    const uint32_t left = s->size - at, run = left < n ? left : n;
    float (*line)[2] = s->p + at;
    for (uint32_t i = 0; i < run; i++) {
      const float x = p[i];
      float y = allpass_step(x, line[i], gain, 0);
      if (odd(y)) y = allpass_step(x, line[i], gain, EXACT);
      line[i][0] = x, line[i][1] = y, p[i] = y;
    }
    at += run;
    if (at == s->size) at = 0;
    p += run, n -= run;
  } while (n);
  s->at = at;
  busy_leave();
  ov_ret_void(c);
}

// --- a filter, four samples at a time --------------------------------------------------------------------------------
typedef struct {
  v4 now[4];     // what the four results get of the four samples: of each its own, then of the samples 2, 1 and 0
  v4 before[4];  // of the two samples before, and the two results
  float x0, x1, x2, y1, y2;  // for one at a time
  uint32_t more[3];
  biquad_memory was;
} biquad;
_Static_assert(offsetof(biquad, before) == 0x40 && offsetof(biquad, x0) == 0x80 && offsetof(biquad, was) == 0xa0,
               "biquad");
RC_AI float biquad_one(const biquad *s, float x, float x1, float x2, float y1, float y2, int e) {
  const float y = add(mul(x1, s->x1, e), add(mul(x2, s->x2, e), mul(x, s->x0, e), e), e);
  return add(mul(y1, s->y1, e), add(mul(y2, s->y2, e), y, e), e);
}
static void biquad_ones(biquad *s, float *p, uint32_t n) {
  float x1 = s->was.x1, x2 = s->was.x2, y1 = s->was.y1, y2 = s->was.y2;
  for (uint32_t i = 0; i < n; i++) {
    const float x = p[i];
    float y = biquad_one(s, x, x1, x2, y1, y2, 0);
    if (odd(y)) y = biquad_one(s, x, x1, x2, y1, y2, EXACT);
    x2 = x1, x1 = x, y2 = y1, y1 = y;
    p[i] = y;
  }
  s->was = (biquad_memory){x1, x2, y1, y2};
}
RC_AI v4 biquad_four(const biquad *s, v4 x, v4 x1, v4 x2, v4 y1, v4 y2, int e) {
  const v4 a = add4(mul4(x2, s->before[1], e), mul4(x1, s->before[0], e), e);
  const v4 b = add4(mul4(y2, s->before[3], e), mul4(y1, s->before[2], e), e);
  const v4 d = add4(mul4(all4(x[0]), s->now[3], e), mul4(all4(x[1]), s->now[2], e), e);
  const v4 f = add4(mul4(s->now[1], all4(x[2]), e), b, e);
  return add4(add4(f, add4(a, mul4(s->now[0], x, e), e), e), d, e);
}
PARTS_OF(biquad_scalar) {
  PARTS_ARE({ARG0(c, biquad), sizeof(biquad)}, {ARG1(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(biquad_scalar)(rc_ctx *c) {
  EFFECT_OR_GAMES(biquad_scalar, c);
  OV_ARGS_OF(biquad_scalar, a, c);
  biquad *s = OV_PTR(a, biquad);
  float *p = OV_PTR(a, float);
  const uint32_t n = OV_U32(a);
  busy_enter();
  biquad_ones(s, p, n);
  busy_leave();
  ov_ret_void(c);
}
PARTS_OF(biquad_block) {
  PARTS_ARE({ARG0(c, biquad), sizeof(biquad)}, {ARG1(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(biquad_block)(rc_ctx *c) {
  EFFECT_OR_GAMES(biquad_block, c);
  OV_ARGS_OF(biquad_block, a, c);
  biquad *s = OV_PTR(a, biquad);
  float *p = OV_PTR(a, float);
  uint32_t n = OV_U32(a);
  busy_enter();
  const uint32_t off = (uint32_t)(uintptr_t)p & 15;
  if (off) {  // one at a time up to a multiple of 16 bytes: the two ways round otherwise, so where each starts counts
    const uint32_t head = (16 - off) >> 2 < n ? (16 - off) >> 2 : n;
    biquad_ones(s, p, head);
    p += head, n -= head;
  }
  const uint32_t whole = n & ~3u;
  if (whole) {
    v4 x1 = all4(s->was.x1), x2 = all4(s->was.x2), y1 = all4(s->was.y1), y2 = all4(s->was.y2);
    for (uint32_t i = 0; i < whole; i += 4) {
      const v4 x = get4(p + i);
      v4 y = biquad_four(s, x, x1, x2, y1, y2, 0);
      if (odd4(y)) y = biquad_four(s, x, x1, x2, y1, y2, EXACT);
      put4(p + i, y);
      x1 = SHUF(x, x, 3, 3, 3, 3), x2 = SHUF(x, x, 2, 2, 2, 2);
      y1 = SHUF(y, y, 3, 3, 3, 3), y2 = SHUF(y, y, 2, 2, 2, 2);
    }
    s->was = (biquad_memory){x1[0], x2[0], y1[0], y2[0]};
  }
  if (n & 3) biquad_ones(s, p + whole, n & 3);
  busy_leave();
  ov_ret_void(c);
}

// Four filters one after the other, a sample through all of them
typedef struct {
  float k[4][5];
  uint32_t more[4];
  struct {
    biquad_memory was;
    uint32_t more[2];
  } each[4];
} cascade;
_Static_assert(offsetof(cascade, each) == 0x60 && sizeof(cascade) == 0xc0, "cascade");
RC_AI float cascade_step(const cascade *s, const biquad_memory m[4], float x, float y[4], int e) {
  for (int i = 0; i < 4; i++) {
    const float *k = s->k[i], now = add(mul(k[0], x, e), mul(k[1], m[i].x1, e), e), before = mul(m[i].x2, k[2], e);
    x = i ? add(now, before, e) : add(before, now, e);  // (the first's the other way round, for which NaN is kept)
    y[i] = x = sub(sub(x, mul(k[3], m[i].y1, e), e), mul(m[i].y2, k[4], e), e);
  }
  return x;
}
PARTS_OF(biquad_cascade) {
  PARTS_ARE({ARG0(c, cascade), sizeof(cascade)}, {ARG2(c, float), 4 * ARG_N(c, 1)});
}
void RC_FN(biquad_cascade)(rc_ctx *c) {
  EFFECT_OR_GAMES(biquad_cascade, c);
  OV_ARGS_OF(biquad_cascade, a, c);
  cascade *s = OV_PTR(a, cascade);
  const float *in = OV_PTR(a, const float);
  float *out = OV_PTR(a, float);
  const uint64_t n = OV_U64(a);
  busy_enter();
  biquad_memory m[4] = {s->each[0].was, s->each[1].was, s->each[2].was, s->each[3].was};
  for (uint64_t i = 0; i < n; i++) {
    const float x = in[i];
    float y[4], last = cascade_step(s, m, x, y, 0);
    if (odd(last)) last = cascade_step(s, m, x, y, EXACT);
    for (int k = 0; k < 4; k++) m[k] = (biquad_memory){k ? y[k - 1] : x, m[k].x1, y[k], m[k].y1};
    out[i] = last;
  }
  for (int k = 0; k < 4; k++) s->each[k].was = m[k];
  busy_leave();
  OV_RET_PTR(c, s + 1);
}

// What doesn't move is taken out of the sound (a constant level): y = x - x1 + k * y1
typedef struct {
  float x1, y1, k;
} level_memory;
RC_AI float level_step(const level_memory *m, float x, float x1, float y1, int e) {
  return add(sub(x, x1, e), mul(y1, m->k, e), e);
}
static void level_out(level_memory *m, float *p, uint32_t n) {
  float x1 = m->x1, y1 = m->y1;
  for (uint32_t i = 0; i < n; i++) {
    const float x = p[i];
    float y = level_step(m, x, x1, y1, 0);
    if (odd(y)) y = level_step(m, x, x1, y1, EXACT);
    x1 = x, p[i] = y1 = y;
  }
  m->x1 = x1, m->y1 = y1;
}
PARTS_OF(dc_filter) {
  PARTS_ARE({ARG0(c, level_memory), sizeof(level_memory)}, {ARG1(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(dc_filter)(rc_ctx *c) {
  EFFECT_OR_GAMES(dc_filter, c);
  OV_ARGS_OF(dc_filter, a, c);
  level_memory *m = OV_PTR(a, level_memory);
  float *p = OV_PTR(a, float);
  const uint32_t n = OV_U32(a);
  busy_enter();
  level_out(m, p, n);
  busy_leave();
  ov_ret_void(c);
}
PARTS_OF(dc_filter_gain) {
  PARTS_ARE({ARG0(c, level_memory), sizeof(level_memory)}, {ARG1(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(dc_filter_gain)(rc_ctx *c) {  // the sound with a gain first
  EFFECT_OR_GAMES(dc_filter_gain, c);
  OV_ARGS_OF(dc_filter_gain, a, c);
  level_memory *m = OV_PTR(a, level_memory);
  float *p = OV_PTR(a, float);
  const uint32_t n = OV_U32(a);
  const float gain = OV_F32(a);
  busy_enter();
  float x1 = m->x1, y1 = m->y1;
  for (uint32_t i = 0; i < n; i++) {
    float x = p[i] * gain, y = level_step(m, x, x1, y1, 0);
    if (odd(y)) x = mul(p[i], gain, EXACT), y = level_step(m, x, x1, y1, EXACT);
    x1 = x, p[i] = y1 = y;
  }
  m->x1 = x1, m->y1 = y1;
  busy_leave();
  ov_ret_void(c);
}

// A delay: what comes in goes into the line, and what was there comes out
typedef struct {
  uint32_t size, more;
  float *p;
  uint32_t at;
} delay;
PARTS_OF(delay_swap) {
  delay *s = ARG0(c, delay);
  PARTS_ARE({s, sizeof *s}, {s->p, 4ull * s->size}, {ARG1(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(delay_swap)(rc_ctx *c) {
  EFFECT_OR_GAMES(delay_swap, c);
  OV_ARGS_OF(delay_swap, a, c);
  delay *s = OV_PTR(a, delay);
  uint32_t *p = OV_PTR(a, uint32_t);
  uint32_t n = OV_U32(a);
  busy_enter();
  while (n) {
    const uint32_t left = s->size - s->at, run = left < n ? left : n;
    uint32_t *line = (uint32_t *)s->p + s->at, i = 0;
    for (; i < (run & ~3u); i += 4) {
      const v4 in = get4((float *)p + i), out = get4((float *)line + i);
      put4((float *)line + i, in), put4((float *)p + i, out);
    }
    for (; i < run; i++) {
      const uint32_t out = line[i];
      line[i] = p[i], p[i] = out;
    }
    s->at += run;
    if (s->at == s->size) s->at = 0;
    p += run, n -= run;
  }
  busy_leave();
  ov_ret_void(c);
}

// The flanger: a delay whose length sways, read between two places of its line, and fed with what comes out
typedef struct {
  uint32_t back, sway, size, more[3];  // how far behind the line is read, less what it sways, all in samples
  uint32_t at;                         // +0x18
  float was[3], to[3];                 // +0x1c: the gains into the line, out of it, and of what goes in; and where to
} flanger;
_Static_assert(offsetof(flanger, at) == 0x18 && offsetof(flanger, to) == 0x28, "flanger");
RC_AI float flanger_step(const flanger *s, float *p, const float *line, float *to, float sway, float base,
                         uint32_t round, const float gain[3], int e) {
  const float place = add(mul(sway, (float)s->sway, e), base, e);
  const uint32_t i = (uint32_t)rc_cvtt_f32_i64(place), next = i + 1;
  const float part = sub(place, (float)i, e);
  const float late = add(mul(sub(1.0f, part, e), line[round ? i % round : i], e),
                         mul(part, line[round ? next % round : next], e), e);
  const float in = add(mul(late, gain[0], e), *p, e), out = add(mul(in, gain[2], e), mul(late, gain[1], e), e);
  if (e || !odd(out)) *to = in, *p = out;
  return out;
}
PARTS_OF(flanger_delay) {
  flanger *s = ARG0(c, flanger);
  PARTS_ARE({s, sizeof *s}, {(void *)(uintptr_t)c->r[8], 4ull * s->size}, {ARG1(c, float), 4 * ARG_N(c, 2)});
}
void RC_FN(flanger_delay)(rc_ctx *c) {
  EFFECT_OR_GAMES(flanger_delay, c);
  OV_ARGS_OF(flanger_delay, a, c);
  flanger *s = OV_PTR(a, flanger);
  float *p = OV_PTR(a, float);
  const uint32_t n = OV_U32(a);
  const float *sway = OV_PTR(a, const float);
  float *line = OV_PTR(a, float);
  busy_enter();
  if (n) {
    float gain[3] = {s->was[0], s->was[1], s->was[2]}, step[3];
    int e = 0;
    for (int k = 0; k < 3; k++) {
      step[k] = quo(sub(s->to[k], gain[k], EXACT), (float)n, EXACT);
      e |= odd(gain[k] + step[k]);  // (else each stays a number, or grows out of range)
    }
    const uint32_t size = s->size, ahead = size - s->back, edge = size - s->sway - 1, last = size - 1;
    uint32_t at = s->at, from = (ahead + at) % size;
    for (uint32_t i = 0; i < n;) {
      uint32_t run = edge - from < last - at ? edge - from : last - at;
      if (n - i < run) run = n - i;
      // Eight or more that need no way round, or one. The place is counted from the line's begin for the one, and from
      // the place written for the other: larger, so rounded otherwise.
      const int whole = from < edge && from >= s->sway && at != last && run > 7;
      run = whole ? run & ~7u : 1;
      for (uint32_t j = 0; j < run; j++, i++) {
        const float base = (float)(uint32_t)(whole ? from + j : at + ahead);
        for (int k = 0; k < 3; k++) gain[k] = add(gain[k], step[k], e);
        float *to = line + (uint32_t)(at + j);
        if (e || odd(flanger_step(s, p + i, line, to, sway[i], base, whole ? 0 : size, gain, 0)))
          flanger_step(s, p + i, line, to, sway[i], base, whole ? 0 : size, gain, EXACT);
      }
      if (whole) at += run, from += run;
      else from = (at + ahead + 1) % size, at = (at + 1) % size;
    }
    s->at = at;
  }
  for (int k = 0; k < 3; k++) s->was[k] = s->to[k];
  busy_leave();
  ov_ret_void(c);
}

// --- a voice mixed into two channels, its gain on the way from one to another ----------------------------------------
typedef struct {
  uint16_t n;
  float each;  // one over the samples the gain takes for its way
} ramp_frames;
typedef struct {
  float *p;
  uint32_t mask, state;
  uint16_t room, n;
  float to, from;
} ramp_voice;
_Static_assert(offsetof(ramp_voice, room) == 0x10 && offsetof(ramp_voice, to) == 0x14, "ramp_voice");
static void ramp_channel(const float *in, float *out, uint32_t n, float from, float step) {
  if (step < 0 || step > 0) {
    const v4 four = all4(4.0f * step);  // (4 and `step` are no NaN)
    v4 g = {from, add(step, from, EXACT), add(add(step, step, EXACT), from, EXACT),
            add(mul(3.0f, step, EXACT), from, EXACT)};
    v4 h = add4(g, four, EXACT);
    const v4 eight = add4(four, four, EXACT);
    // A gain that is a number here and at the next step stays one, or grows out of range: then no gain is a NaN
    const int e = odd4(g) || odd4(add4(eight, g, EXACT)) || odd4(add4(eight, h, EXACT));
    uint32_t i = 0;
    do {
      const v4 a = get4(in + i), b = get4(in + i + 4), to = get4(out + i), to2 = get4(out + i + 4);
      v4 x = add4(mul4(g, a, 0), to, 0), y = add4(mul4(h, b, 0), to2, 0);
      if (e || odd4i((v4i)(x == x) & (v4i)(y == y)))
        x = add4(mul4(g, a, EXACT), to, EXACT), y = add4(mul4(h, b, EXACT), to2, EXACT);
      put4(out + i, x), put4(out + i + 4, y);
      g = add4(eight, g, e), h = add4(eight, h, e);
    } while ((i += 8) < n);
  } else if (from < 0 || from > 0) {
    const v4 g = all4(from);
    uint32_t i = 0;
    do {
      const v4 a = get4(in + i), b = get4(in + i + 4), to = get4(out + i), to2 = get4(out + i + 4);
      v4 x = add4(mul4(a, g, 0), to, 0), y = add4(mul4(b, g, 0), to2, 0);
      if (odd4i((v4i)(x == x) & (v4i)(y == y)))
        x = add4(mul4(a, g, EXACT), to, EXACT), y = add4(mul4(b, g, EXACT), to2, EXACT);
      put4(out + i, x), put4(out + i + 4, y);
    } while ((i += 8) < n);
  }
}
PARTS_OF(mix_stereo_ramp) {
  const sound *out = ARG2(c, sound);
  const uint32_t n = *ARG0(c, uint16_t), done = n ? (n + 7) & ~7u : 8;
  PARTS_ARE({out->p, 4ull * done}, {out->p + out->room, 4ull * done});
}
void RC_FN(mix_stereo_ramp)(rc_ctx *c) {
  EFFECT_OR_GAMES(mix_stereo_ramp, c);
  OV_ARGS_OF(mix_stereo_ramp, a, c);
  const ramp_frames *f = OV_PTR(a, const ramp_frames);
  const ramp_voice *in = OV_PTR(a, const ramp_voice);
  const sound *out = OV_PTR(a, const sound);
  busy_enter();
  const float from = in->from, step = mul(sub(in->to, from, EXACT), f->each, EXACT);
  ramp_channel(in->p, out->p, f->n, from, step);
  ramp_channel(in->p + in->room, out->p + out->room, f->n, from, step);
  busy_leave();
  ov_ret_void(c);
}

// --- a curve on the level --------------------------------------------------------------------------------------------
typedef struct {
  uint32_t more[2];
  float floor, more2, rise, keeps, less;  // +0x08, +0x10, +0x14, +0x18
  float up, down, by_level;               // how fast the gain follows: +0x1c, +0x20, +0x24
  uint32_t more3;
  float least;                 // +0x2c
  float b0, b1, b2, a1, a2;    // the last filter: +0x30
  uint32_t more4[3];
  float gain;                              // +0x50
  float in, over, level, bias, follows;    // +0x54: what is kept: the sample, the level over the floor, its follower,
  uint32_t more5;                          //   (the place in the curve's step), the gain that follows
  float drive, below, x1, x2, y1, y2;      // +0x6c
  uint32_t more6[2];
  float wet, wet2, dry;                    // +0x8c
  float curve[256];                        // +0x98: read to the 257th, the next thing's first
} shaper;
_Static_assert(offsetof(shaper, floor) == 8 && offsetof(shaper, rise) == 0x10 && offsetof(shaper, up) == 0x1c &&
               offsetof(shaper, least) == 0x2c && offsetof(shaper, gain) == 0x50 && offsetof(shaper, bias) == 0x60 &&
               offsetof(shaper, drive) == 0x6c && offsetof(shaper, y2) == 0x80 && offsetof(shaper, wet) == 0x8c &&
               offsetof(shaper, curve) == 0x98 && sizeof(shaper) == 0x498, "shaper");
typedef struct {
  float in, over, level, follows, x1, x2, y1, y2;
} shaper_kept;
static void shaper_keep(shaper *s, const shaper_kept *k) {
  s->in = k->in, s->over = k->over, s->level = k->level, s->follows = k->follows;
  s->x1 = k->x1, s->x2 = k->x2, s->y1 = k->y1, s->y2 = k->y2;
}
RC_AI float shaper_step(shaper *s, shaper_kept *k, float x, int e) {
  const float v = mul(s->gain, x, e);
  const float over = rc_maxf(sub(rc_minf(fabsf(v), 1.0f), s->floor, e), 0.0f);
  const float level = sub(mul(add(mul(over, s->rise, e), mul(k->over, s->keeps, e), e), 0.5f, e),
                          mul(s->less, k->level, e), e);
  const float at = mul(level, 255.0f, e), part = sub(at, floorf(at), e);
  const uint64_t place = (uint64_t)rc_cvtt_f32_i64(at);
  if (__builtin_expect(place > 255, 0))  // out of the curve it reads what is beside it, and what is kept is before it
    shaper_keep(s, &(shaper_kept){v, over, level, k->follows, k->x1, k->x2, k->y1, k->y2});
  const float *curve = (const float *)((uintptr_t)s->curve + (place << 2));
  const float to = sub(add(mul(sub(s->bias, part, e), curve[0], e), mul(curve[1], part, e), e), k->follows, e);
  const float by = add(mul(level, s->by_level, e), to >= 0.0f ? s->up : s->down, e);
  const float follows = add(mul(by, to, e), k->follows, e);
  const float y = mul(mul(follows, v, e), s->drive, e);
  const float bent = add(mul(y >= s->least ? 0.0f : s->below, y, e), y, e);
  const float x0 = rc_maxf(rc_minf(bent, 1.0f), -1.0f);
  const float z = sub(sub(add(add(mul(s->b1, k->x1, e), mul(s->b0, x0, e), e), mul(s->b2, k->x2, e), e),
                          mul(s->a1, k->y1, e), e), mul(s->a2, k->y2, e), e);
  *k = (shaper_kept){v, over, level, follows, x0, k->x1, z, k->y1};
  return add(mul(v, s->dry, e), mul(mul(z, s->wet, e), s->wet2, e), e);
}
static __attribute__((noinline, cold)) float shaper_exact(shaper *s, shaper_kept *k, float x) {
  return shaper_step(s, k, x, EXACT);
}
PARTS_OF(level_shaper) {
  PARTS_ARE({ARG0(c, shaper), sizeof(shaper)}, {ARG2(c, float), 4 * ARG_N(c, 1)});
}
void RC_FN(level_shaper)(rc_ctx *c) {
  EFFECT_OR_GAMES(level_shaper, c);
  OV_ARGS_OF(level_shaper, a, c);
  shaper *s = OV_PTR(a, shaper);
  const float *in = OV_PTR(a, const float);
  float *out = OV_PTR(a, float);
  const uint64_t n = OV_U64(a);
  busy_enter();
  shaper_kept k = {s->in, s->over, s->level, s->follows, s->x1, s->x2, s->y1, s->y2};
  for (uint64_t i = 0; i < n; i++) {
    const shaper_kept was = k;
    float y = shaper_step(s, &k, in[i], 0);
    // (a NaN in what is kept is one in these: the sample's and the filter's in y, the level's in the gain that follows)
    if (odd(y) || odd(k.follows)) k = was, y = shaper_exact(s, &k, in[i]);
    out[i] = y;
  }
  shaper_keep(s, &k);
  busy_leave();
  OV_RET_PTR(c, s + 1);
}

// --- a delay network of sixteen lines, four at a time ----------------------------------------------------------------
typedef struct {
  uint8_t before[0x18];
  const struct {
    uint32_t more[4];
    float dry, wet;    // where the two gains go within a block's room
    uint32_t lines;
  } *asked;            // +0x18
  uint32_t more[4];
  float *delay, *delay_at, *delay_end;  // +0x30: a delay before the network, or none
  uint32_t more2;
  float in, in_before, delayed;         // +0x4c
  uint32_t more3[16];
  float *from[4][4];                    // +0x98: where each line is read
  float *line[4], *to[4], *end[4];      // +0x118: four lines in one, written four at a time
  uint32_t more4[2];
  v4 gain[4], back[4], was[4];          // +0x180: a one-pole filter for each line
  float x1, y1, a1;                     // +0x240: a filter before all
  float dry, wet;                       // +0x24c
} wide;
_Static_assert(offsetof(wide, asked) == 0x18 && offsetof(wide, delay) == 0x30 && offsetof(wide, in) == 0x4c &&
               offsetof(wide, from) == 0x98 && offsetof(wide, line) == 0x118 && offsetof(wide, end) == 0x158 &&
               offsetof(wide, gain) == 0x180 && offsetof(wide, was) == 0x200 && offsetof(wide, x1) == 0x240 &&
               offsetof(wide, dry) == 0x24c, "wide");
typedef struct {
  v4 y[4], to[4];
  float left, right, sum, first;
} wide_made;
typedef struct {  // what doesn't change within a block
  v4 gain[4], back[4];
  float a1;
} wide_set;
RC_AI wide_made wide_step(const wide_set *s, const v4 tap[4], const v4 was[4], float x1, float y1, float left,
                          float right, float dry, float wet, float each, int e) {
  const v4 l = {1, -1, 1, -1}, r = {1, 1, -1, -1};
  wide_made m;
  for (int k = 0; k < 4; k++) m.y[k] = add4(mul4(tap[k], s->gain[k], e), mul4(was[k], s->back[k], e), e);
  v4 to_left = mul4(m.y[0], l, e), to_right = mul4(m.y[0], r, e), all = m.y[0];
  for (int k = 1; k < 4; k++) {
    to_left = add4(mul4(m.y[k], l, e), to_left, e), to_right = add4(mul4(m.y[k], r, e), to_right, e);
    all = add4(all, m.y[k], e);
  }
  m.left = add(mul(sum4(to_left, e), wet, e), mul(left, dry, e), e);
  m.right = add(mul(wet, sum4(to_right, e), e), mul(dry, right, e), e);
  const v4 h = mul4(all4(sum4(all, e)), all4(each), e);
  const v4 a = add4(m.y[0], h, e), b = add4(h, m.y[1], e), d = add4(m.y[2], h, e), f = add4(m.y[3], h, e);
  m.to[0] = SHUF(a, b, 1, 2, 3, 4), m.to[1] = SHUF(b, d, 1, 2, 3, 4);  // each into the line before it
  m.to[2] = SHUF(d, f, 1, 2, 3, 4), m.to[3] = SHUF(f, a, 1, 2, 3, 4);
  m.sum = add(right, left, e);
  m.first = add(sub(mul(y1, s->a1, e), x1, e), m.sum, e);
  return m;
}
static __attribute__((noinline, cold)) wide_made wide_exact(const wide_set *s, const v4 tap[4], const v4 was[4],
                                                            float x1, float y1, float left, float right, float dry,
                                                            float wet, float each) {
  return wide_step(s, tap, was, x1, y1, left, right, dry, wet, each, EXACT);
}
// A place in a line goes on by fours, and at the line's end from its start again. In a run none of them gets there
// before the last step.
static inline float *wide_goes_on(float *at, uint32_t by, float *start, const float *end) {
  return by && at + by >= end ? start : at + by;
}
static inline uint32_t wide_run(uint32_t run, const float *at, const float *end) {
  const ptrdiff_t left = end - at;
  return left <= 4 ? 4 : left < (ptrdiff_t)run ? (uint32_t)(left + 3) & ~3u : run;
}
PARTS_OF(delay_network_wide) {
  wide *s = ARG0(c, wide);
  const size_t before = s->delay ? (size_t)(s->delay_end - s->delay) : 0;
  PARTS_ARE({s, sizeof *s}, sound_part(ARG1(c, sound), 2), {s->delay, 4 * before},
            {s->line[0], (size_t)((char *)s->end[0] - (char *)s->line[0])},
            {s->line[1], (size_t)((char *)s->end[1] - (char *)s->line[1])},
            {s->line[2], (size_t)((char *)s->end[2] - (char *)s->line[2])},
            {s->line[3], (size_t)((char *)s->end[3] - (char *)s->line[3])});
}
void RC_FN(delay_network_wide)(rc_ctx *c) {
  EFFECT_OR_GAMES(delay_network_wide, c);
  OV_ARGS_OF(delay_network_wide, a, c);
  wide *s = OV_PTR(a, wide);
  const sound *b = OV_PTR(a, const sound);
  busy_enter();
  const uint32_t n = b->n;
  if (n) {
    const size_t room = b->room;
    const float each = quo(-2.0f, (float)(int64_t)s->asked->lines, EXACT), rooms = (float)(int32_t)room;
    float dry = s->dry, wet = s->wet;
    const float dry_step = quo(sub(s->asked->dry, dry, EXACT), rooms, EXACT);
    const float wet_step = quo(sub(s->asked->wet, wet, EXACT), rooms, EXACT);
    float *p = b->p, *delay_at = s->delay_at, x1 = s->x1, y1 = s->y1, delayed = s->delayed;
    float *const delay = s->delay, *const delay_end = s->delay_end;
    const float in_now = s->in, in_before = s->in_before;
    wide_set set;
    memcpy(set.gain, s->gain, sizeof set.gain), memcpy(set.back, s->back, sizeof set.back), set.a1 = s->a1;
    float *from[4][4], *to_at[4], *line[4], *end[4];
    memcpy(from, s->from, sizeof from), memcpy(to_at, s->to, sizeof to_at);
    memcpy(line, s->line, sizeof line), memcpy(end, s->end, sizeof end);
    v4 was[4] = {s->was[0], s->was[1], s->was[2], s->was[3]};
    for (uint32_t i = 0, run = 0, r = 0; i < n; i++, p++, r += 4) {
      if (r == run) {  // to the next place where one of the lines starts again
        for (int k = 0; k < 4; k++) {
          for (int l = 0; l < 4; l++) from[k][l] = wide_goes_on(from[k][l], r, line[k] + l, end[k]);
          to_at[k] = wide_goes_on(to_at[k], r, line[k], end[k]);
        }
        run = 4 * (n - i), r = 0;
        for (int k = 0; k < 4; k++) {
          for (int l = 0; l < 4; l++) run = wide_run(run, from[k][l], end[k]);
          run = wide_run(run, to_at[k], end[k]);
        }
      }
      v4 tap[4];
      for (int k = 0; k < 4; k++) tap[k] = (v4){from[k][0][r], from[k][1][r], from[k][2][r], from[k][3][r]};
      const float right = p[room], left = *p;
      dry = add(dry, dry_step, EXACT), wet = add(wet, wet_step, EXACT);
      wide_made m = wide_step(&set, tap, was, x1, y1, left, right, dry, wet, each, 0);
      if (odd4i((v4i)(m.to[0] == m.to[0]) & (v4i)(m.to[1] == m.to[1]) & (v4i)(m.to[2] == m.to[2]) &
                (v4i)(m.to[3] == m.to[3])) || odd(m.left) || odd(m.right) || odd(m.first))
        m = wide_exact(&set, tap, was, x1, y1, left, right, dry, wet, each);
      *p = m.left;
      p[room] = m.right;
      for (int k = 0; k < 4; k++) was[k] = m.y[k];
      x1 = m.sum, y1 = m.first;
      float now = m.first;
      if (delay) {
        now = *delay_at, *delay_at = m.first;
        if (++delay_at == delay_end) delay_at = delay;
      }
      const v4 more = all4(add(mul(delayed, in_before, EXACT), mul(now, in_now, EXACT), EXACT));
      delayed = now;
      for (int k = 0; k < 4; k++) {
        v4 to = add4(m.to[k], more, 0);
        if (odd4(to)) to = add4(m.to[k], more, EXACT);
        put4(to_at[k] + r, to);
      }
      if (i + 1 < n) continue;
      for (int k = 0; k < 4; k++) {
        for (int l = 0; l < 4; l++) from[k][l] = wide_goes_on(from[k][l], r + 4, line[k] + l, end[k]);
        to_at[k] = wide_goes_on(to_at[k], r + 4, line[k], end[k]);
      }
    }
    memcpy(s->from, from, sizeof from), memcpy(s->to, to_at, sizeof to_at);
    s->delayed = delayed, s->x1 = x1, s->y1 = y1, s->delay_at = delay_at;
    for (int k = 0; k < 4; k++) s->was[k] = was[k];
  }
  busy_leave();
  ov_ret_void(c);
}

// --- the peak limiter ------------------------------------------------------------------------------------------------
// The sound comes out `ahead` samples late, so that the gain is on its way down before the peak that asks for it.
typedef struct {
  float gain, peak;
  uint32_t hold;  // the samples a peak still counts
} limiter_kept;
typedef struct {
  uint8_t before[0x18];
  const struct {
    uint32_t more[2];
    float threshold, ratio;
    uint32_t more2[4];
    uint8_t low_too;
  } *asked;          // +0x18
  uint32_t more[4];
  uint32_t mask, channels, more2, ahead;  // +0x30
  limiter_kept *kept;                     // +0x40: a channel's, or one for all
  float *line;                            // +0x48
  uint32_t at, more3[2];                  // +0x50
  float attack, release;                  // +0x5c
  uint8_t first;                          // +0x64
} limiter;
_Static_assert(offsetof(limiter, asked) == 0x18 && offsetof(limiter, mask) == 0x30 &&
               offsetof(limiter, ahead) == 0x3c && offsetof(limiter, kept) == 0x40 && offsetof(limiter, at) == 0x50 &&
               offsetof(limiter, attack) == 0x5c && offsetof(limiter, first) == 0x64, "limiter");

#define LIMITER_DB rc_f32(0x410af968)     // 20 / ln 10
#define LIMITER_SLOPE 0.05                // 1 / 20
#define LIMITER_POWER rc_f32(0x4bd49a78)  // 2^23 log2(10)
// How far a peak is above the threshold, in dB: never a NaN (one's bits are taken as a number's)
static inline float limiter_over(float peak, float threshold) {
  const uint32_t u = rc_u32f(peak);
  const float m = rc_f32((u & 0x7fffff) | 0x3f800000), t = (m - 1.0f) / (m + 1.0f);
  const float low = t * t * rc_f32(0x3eaaaaab) + 1.0f;
  const float e = ((float)(int32_t)(u >> 23 & 0xff) - 127.0f) * rc_f32(0x3f317218);
  return rc_maxf((e + (low + low) * t) * LIMITER_DB - threshold, 0.0f);
}
static float limiter_slope(float ratio) {
  return (float)((double)add(quo(1.0f, ratio, EXACT), -1.0f, EXACT) * LIMITER_SLOPE);
}
RC_AI float limiter_gain(float gain, float want, float attack, float release, int e) {
  return add(mul(sub(gain, want, e), 0.0f <= sub(want, gain, e) ? release : attack, e), want, e);
}
RC_AI float limiter_scale(float gain, float slope) {  // (no NaN comes of it)
  const float down = gain * slope;
  if (!(down >= -37.0f)) return 0.0f;
  const uint32_t i = (uint32_t)rc_cvtt_f32_i64(down * LIMITER_POWER + rc_f32(0x4e7e0000));
  const float f = rc_f32((i & 0x7fffff) | 0x3f800000);
  return rc_f32(i & 0xff800000) * ((f * rc_f32(0x3ea67f46) + rc_f32(0x3caa70de)) * f + rc_f32(0x3f272ddb));
}
RC_AI float limiter_next(float gain, float want, float attack, float release) {
  const float next = limiter_gain(gain, want, attack, release, 0);
  return odd(next) ? limiter_gain(gain, want, attack, release, EXACT) : next;
}
// The peaks of the first block of all, as far as the limiter looks ahead. The hold is counted from the block's end;
// `even` where a peak as high as the last one starts it again.
static void limiter_begins(const float *p, uint32_t n, limiter_kept *k, int even) {
  for (; n; n--, p++) {
    const float a = fabsf(*p);
    if (even ? a >= k->peak : a > k->peak) k->hold = n;
    k->peak = rc_maxf(k->peak, a);
  }
}
PARTS_OF(peak_limiter_follower) {
  limiter *s = ARG0(c, limiter);
  const sound *b = ARG1(c, sound);
  const int low = !s->asked->low_too && (b->mask & 8);  // it has a line of its own, after the others
  PARTS_ARE({s, sizeof *s}, {s->kept, sizeof *s->kept * s->channels}, {s->line, 4ull * s->ahead * (s->channels + low)},
            sound_part(b, low ? (uint32_t)__builtin_popcount(b->mask) : s->channels));
}
void RC_FN(peak_limiter_follower)(rc_ctx *c) {  // each channel by itself
  EFFECT_OR_GAMES(peak_limiter_follower, c);
  OV_ARGS_OF(peak_limiter_follower, a, c);
  limiter *s = OV_PTR(a, limiter);
  const sound *b = OV_PTR(a, const sound);
  busy_enter();
  const uint32_t ahead = s->ahead, at = s->at, channels = s->channels, n = b->n;
  uint32_t end = 0;  // where the line is afterwards: the last channel's place in it
  if (!s->asked->low_too && (b->mask & 8)) {  // the low-frequency channel, the last there is, comes late and no more
    float *p = b->p + (size_t)b->room * (__builtin_popcount(b->mask) - 1), *line = s->line + ahead * channels;
    end = at;
    for (uint32_t i = 0; i < n; i++) {
      const float x = p[i];
      p[i] = line[end], line[end] = x;
      if (++end == ahead) end = 0;
    }
  }
  if (channels) {
    const float slope = limiter_slope(s->asked->ratio), threshold = s->asked->threshold;
    const float attack = s->attack, release = s->release;
    for (uint32_t i = 0; i < channels; i++) {
      float *p = b->p + (size_t)b->room * i, *line = s->line + (uint32_t)(i * ahead);
      limiter_kept k = s->kept[i];
      if (s->first) {
        limiter_begins(p, ahead < n ? ahead : n, &k, 1);
        if (i == channels - 1) s->first = 0;
      }
      end = at;
      float want = limiter_over(k.peak, threshold);
      for (uint32_t j = 0; j < n; j++) {
        const float x = p[j], late = line[end], peak = fabsf(x);
        line[end] = x;
        if (++end == ahead) end = 0;
        if (k.hold && !(peak > k.peak)) k.hold--;
        else want = limiter_over(peak, threshold), k.peak = peak, k.hold = ahead;
        k.gain = limiter_next(k.gain, want, attack, release);
        const float scale = limiter_scale(k.gain, slope);
        p[j] = mul(scale, late, EXACT);
      }
      s->kept[i] = k;
    }
  }
  s->at = end;
  busy_leave();
  ov_ret_void(c);
}
PARTS_OF(peak_limiter_linked) {
  limiter *s = ARG0(c, limiter);
  const uint32_t channels = (uint32_t)__builtin_popcount(s->mask & 0x3ffff);
  PARTS_ARE({s, sizeof *s}, {s->kept, sizeof *s->kept}, {s->line, 4ull * s->ahead * channels},
            sound_part(ARG1(c, sound), channels));
}
void RC_FN(peak_limiter_linked)(rc_ctx *c) {  // one gain for all channels, by the loudest
  EFFECT_OR_GAMES(peak_limiter_linked, c);
  OV_ARGS_OF(peak_limiter_linked, a, c);
  limiter *s = OV_PTR(a, limiter);
  const sound *b = OV_PTR(a, const sound);
  busy_enter();
  const uint32_t channels = (uint32_t)__builtin_popcount(s->mask & 0x3ffff), ahead = s->ahead, n = b->n;
  const size_t room = b->room;
  float *const p = b->p;
  limiter_kept k = *s->kept;
  if (s->first) {
    for (uint32_t i = 0; i < channels; i++) limiter_begins(p + room * i, ahead < n ? ahead : n, &k, 0);
    s->first = 0;
  }
  uint32_t at = s->at;
  if (n) {
    const float slope = limiter_slope(s->asked->ratio), threshold = s->asked->threshold;
    const float attack = s->attack, release = s->release;
    float want = limiter_over(k.peak, threshold);
#define LIMITED(channels)                                                                  \
  for (uint32_t j = 0; j < n; j++) {                                                       \
    float late[18], *line = s->line + (size_t)at * (channels), peak = 0.0f;                \
    for (uint32_t i = 0; i < (channels); i++) {                                            \
      const float x = p[room * i + j];                                                     \
      late[i] = line[i], line[i] = x;                                                      \
      peak = rc_maxf(peak, fabsf(x));                                                      \
    }                                                                                      \
    if (++at == ahead) at = 0;                                                             \
    if (k.hold && !(peak > k.peak)) k.hold--;                                              \
    else want = limiter_over(peak, threshold), k.peak = peak, k.hold = ahead;              \
    k.gain = limiter_next(k.gain, want, attack, release);                                  \
    const float scale = limiter_scale(k.gain, slope);                                      \
    for (uint32_t i = 0; i < (channels); i++) p[room * i + j] = mul(late[i], scale, EXACT); \
  }
    if (channels == 2) LIMITED(2u) else LIMITED(channels)  // (a player's sound has two)
#undef LIMITED
  }
  *s->kept = k;
  s->at = at;
  busy_leave();
  ov_ret_void(c);
}

// --- the convolution reverb's sum of products, of complex numbers ----------------------------------------------------
RC_AI v4 spectrum_two(v4 x, v4 y, v4 sum, int way, int e) {
  const v4 sign = {-1, 1, -1, 1}, turned = SHUF(y, y, 1, 0, 3, 2), im = SHUF(x, x, 1, 1, 3, 3);
  const v4 re = mul4(SHUF(x, x, 0, 0, 2, 2), y, e);
  // Three ways to the same numbers in the game's code; they differ in which NaN of two is kept
  if (way == 0) {  // SSE3's addsubps (not the runtime's: it turns the sign of a NaN of the second)
    const v4 by = mul4(im, turned, e);
    return add4(SHUF(sub4(re, by, e), add4(re, by, e), 0, 5, 2, 7), sum, e);
  }
  if (way == 1) return add4(add4(mul4(turned, mul4(im, sign, e), e), re, e), sum, e);
  return add4(add4(mul4(mul4(im, sign, e), turned, e), re, e), sum, e);
}
PARTS_OF(fft_complex_mac) {
  PARTS_ARE({ARG1(c, float), 8 * ((ARG_N(c, 8) + 1) & ~(size_t)1)});
}
void RC_FN(fft_complex_mac)(rc_ctx *c) {
  EFFECT_OR_GAMES(fft_complex_mac, c);
  OV_ARGS_OF(fft_complex_mac, a, c);
  const uint8_t *sse3 = OV_PTR(a, const uint8_t);
  float *sum = OV_PTR(a, float);
  const float *x = OV_PTR(a, const float), *y = OV_PTR(a, const float);
  const uint32_t n = OV_U32(a), whole = n & ~7u;
  busy_enter();
  const v4 sign = {-1, 1, -1, 1};
  for (uint32_t i = 0; i < n; i += 2) {
    const v4 p = get4(x + 2 * (size_t)i), q = get4(y + 2 * (size_t)i), was = get4(sum + 2 * (size_t)i);
    v4 r = (SHUF(p, p, 0, 0, 2, 2) * q + SHUF(p, p, 1, 1, 3, 3) * sign * SHUF(q, q, 1, 0, 3, 2)) + was;
    if (odd4(r)) r = spectrum_two(p, q, was, i >= whole ? 2 : *sse3 ? 0 : 1, EXACT);
    put4(sum + 2 * (size_t)i, r);
  }
  busy_leave();
  ov_ret_void(c);
}
