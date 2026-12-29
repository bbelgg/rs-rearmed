// The sound engine's reverbs, native on Linux (docs/windows/DESIGN.md "Libraries"), with the filter and the mixer's
// ramp that go with them. The game's code for them is SSE already, which the translation keeps nearly as it is. What it
// loses is around the sums: every place in a delay line is read from the object, moved on and written back for each
// four samples, and the numbers pass through the stack. Here the places are kept in registers for as long as no line
// comes to its end.
//
// The sums are the game's, in its order, in floats, each product and each sum rounded: the results are the same to the
// last bit, but for which NaN a NaN is. The rounding and what becomes of denormals are the processor's setting, which
// is the guest's (rc_sse.h). LP_NATIVE_REVERB=0: the game's own. =check: both, compared.
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_reverb = {"LP_NATIVE_REVERB", "reverbs", -1};

typedef float v4 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
#ifdef __clang__
#define PICK(a, b, i, j, k, l) __builtin_shufflevector(a, b, i, j, k, l)
#else
#define PICK(a, b, i, j, k, l) __builtin_shuffle(a, b, (i4){i, j, k, l})
#endif
static inline float *f32(uint32_t g) { return (float *)RC32_H(g); }
static inline v4 load(const float *p) {
  v4 v;
  return memcpy(&v, p, 16), v;
}
static inline void store(float *p, v4 v) { memcpy(p, &v, 16); }
static inline v4 all(float f) { return (v4){f, f, f, f}; }
static inline uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }
static inline int apart(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) { return a + an <= b || b + bn <= a; }

// What a function writes: its check runs the native one, puts this back, runs the game's own and compares
typedef struct { uint32_t at, floats; } piece;
enum { PIECES = 20 };
typedef int native_fn(uint32_t self, const uint32_t *a);            // 0: nothing done, the game's own has to do it
typedef int writes_fn(uint32_t self, const uint32_t *a, piece *to);  // how many pieces
static int same_floats(const float *a, const float *b, uint32_t n) {
  int same = 1;
  for (uint32_t k = 0; k < n; k++) same &= !memcmp(a + k, b + k, 4) || (isnan(a[k]) && isnan(b[k]));
  return same;
}
static __attribute__((noinline)) void compared(rc_ctx *c, const char *what, rc_fn own, native_fn *native,
                                               writes_fn *writes, uint32_t self, const uint32_t *a) {
  piece p[PIECES];
  const int n = writes(self, a, p);
  size_t floats = 0, at = 0;
  for (int i = 0; i < n; i++) floats += p[i].floats;
  float *was = malloc(8 * floats + 8), *made = was + floats;
  if (!was) { own(c); return; }
  for (int i = 0; i < n; at += p[i++].floats) memcpy(was + at, f32(p[i].at), 4 * (size_t)p[i].floats);
  const int done = native(self, a);
  at = floats;
  for (int i = n; i--;) at -= p[i].floats, memcpy(made + at, f32(p[i].at), 4 * (size_t)p[i].floats);
  at = floats;
  for (int i = n; i--;) at -= p[i].floats, memcpy(f32(p[i].at), was + at, 4 * (size_t)p[i].floats);
  own(c);
  int same = 1;
  for (int i = 0; i < n; at += p[i++].floats) same &= same_floats(made + at, f32(p[i].at), p[i].floats);
  if (done) w32_native_checked(&w32_native_reverb, what, same);
  free(was);
}
// A method of so many arguments (this@ecx), which takes them back
static inline void method(rc_ctx *c, const char *what, rc_fn own, native_fn *native, writes_fn *writes, uint32_t args) {
  const int m = w32_native_mode(&w32_native_reverb, 1);
  const uint32_t self = (uint32_t)c->r[1];
  const uint32_t *a = (const uint32_t *)RC32_H((uint32_t)c->r[4] + 4);
  if (m == W32_BOTH) {
    uint32_t kept[4] = {0};
    memcpy(kept, a, 4 * args);
    compared(c, what, own, native, writes, self, kept);
    return;
  }
  w32_fence_write();
  if (m == W32_GAMES_OWN || !native(self, a)) {
    own(c);
    return;
  }
  w32_fence_read();
  w32_guest_ret(c, 0, 4 * args);
}

// --- RoomVerb's feedback network ----------------------------------------------------------------------------------
// Four delay lines. What comes out of each goes through a low-pass of one pole; the four together go to the output with
// signs in turn; and the four mixed, with what comes in, go back into the lines, each into the one before it.
typedef struct { uint32_t length, samples, place; } line;
typedef struct {
  line lines[4];
  struct { float last, in, back; } low[4];
} network;
_Static_assert(sizeof(network) == 0x60, "as the game lays it out");
static int network_writes(uint32_t self, const uint32_t *a, piece *to) {
  const network *w = (const network *)RC32_H(self);
  to[0] = (piece){self, sizeof *w / 4}, to[1] = (piece){a[1], a[2]};
  for (int i = 0; i < 4; i++) to[2 + i] = (piece){w->lines[i].samples, w->lines[i].length};
  return 6;
}
typedef struct { v4 b, back, last; float *at[4]; } running;
static inline __attribute__((always_inline)) running network_starts(const network *w) {
  const v4 back = {w->low[0].back, w->low[1].back, w->low[2].back, w->low[3].back};
  return (running){{w->low[0].in, w->low[1].in, w->low[2].in, w->low[3].in}, -back,
                   {w->low[0].last, w->low[1].last, w->low[2].last, w->low[3].last}, {0}};
}
static inline void network_ends(network *w, const running *r) {
  for (int i = 0; i < 4; i++) w->low[i].last = r->last[i];
}
// As many samples as there are to the first end of a line; and the places after so many
static inline uint32_t network_to_the_end(const network *w, running *r, uint32_t n) {
  for (int i = 0; i < 4; i++) {
    r->at[i] = f32(w->lines[i].samples) + w->lines[i].place;
    n = least(n, w->lines[i].length - w->lines[i].place);
  }
  return n;
}
static inline void network_moves(network *w, uint32_t n) {
  for (int i = 0; i < 4; i++) {
    const uint32_t place = w->lines[i].place + n;
    w->lines[i].place = place == w->lines[i].length ? 0 : place;
  }
}
// Four samples: turned round, so that each line's is in a place of the vector, and back again
static inline __attribute__((always_inline)) void network_four(running *r, const float *in, float *out, size_t k) {
  float *l0 = r->at[0] + k, *l1 = r->at[1] + k, *l2 = r->at[2] + k, *l3 = r->at[3] + k;
  const v4 x0 = load(l0), x1 = load(l1), x2 = load(l2), x3 = load(l3), b = r->b, back = r->back;
  const v4 p = PICK(x0, x1, 0, 1, 4, 5), q = PICK(x0, x1, 2, 3, 6, 7);
  const v4 s = PICK(x2, x3, 0, 1, 4, 5), t = PICK(x2, x3, 2, 3, 6, 7);
  const v4 s0 = PICK(p, s, 0, 2, 4, 6) * b + back * r->last, s1 = s0 * back + PICK(p, s, 1, 3, 5, 7) * b;
  const v4 s2 = PICK(q, t, 0, 2, 4, 6) * b + s1 * back, s3 = PICK(q, t, 1, 3, 5, 7) * b + s2 * back;
  const v4 e = PICK(s0, s1, 0, 1, 4, 5), f = PICK(s0, s1, 2, 3, 6, 7);
  const v4 g = PICK(s2, s3, 0, 1, 4, 5), h = PICK(s2, s3, 2, 3, 6, 7);
  const v4 y0 = PICK(e, g, 0, 2, 4, 6), y1 = PICK(e, g, 1, 3, 5, 7);
  const v4 y2 = PICK(f, h, 0, 2, 4, 6), y3 = PICK(f, h, 1, 3, 5, 7);
  r->last = s3;
  store(out + k, y0 + y2 + load(out + k) - (y1 + y3));
  const v4 mixed = (y0 + y1 + y2 + y3) * all(-0.5f) + load(in + k);
  store(l0, mixed + y1);
  store(l1, mixed + y2);
  store(l2, mixed + y3);
  store(l3, mixed + y0);
}
static inline __attribute__((always_inline)) void network_one(running *r, const float *in, float *out, size_t k) {
  float *l0 = r->at[0] + k, *l1 = r->at[1] + k, *l2 = r->at[2] + k, *l3 = r->at[3] + k;
  const v4 s = r->last = (v4){*l0, *l1, *l2, *l3} * r->b + r->back * r->last;
  out[k] += (-s[1] + -s[3]) + (s[0] + s[2]);
  const v4 h = s * all(-0.5f), y = all((h[1] + h[3]) + (h[0] + h[2])) + s, to = PICK(y, y, 1, 2, 3, 0) + all(in[k]);
  *l0 = to[0], *l1 = to[1], *l2 = to[2], *l3 = to[3];
}
// (in, out, samples)
static int network_run(uint32_t self, const uint32_t *a) {
  network *w = (network *)RC32_H(self);
  const float *in = f32(a[0]);
  float *out = f32(a[1]);
  running r = network_starts(w);
  for (uint32_t left = a[2], n = 0;; left -= n) {
    n = network_to_the_end(w, &r, left);
    uint32_t k = 0;
    for (; k + 4 <= n; k += 4) network_four(&r, in, out, k);
    for (; k < n; k++) network_one(&r, in, out, k);
    in += n, out += n;
    network_moves(w, n);
    if (left == n) break;
  }
  network_ends(w, &r);
  return 1;
}
void RC_WFN(roomverb_fdn)(rc_ctx *c);
void RC_FN(roomverb_fdn)(rc_ctx *c) {
  method(c, "RoomVerb's network", RC_WFN(roomverb_fdn), network_run, network_writes, 3);
}

// --- RoomVerb's early reflections ---------------------------------------------------------------------------------
// One delay line and up to 64 places in it for each of two channels, each with its loudness: a channel's sound is the
// sum over its places. The game goes over all the places for every four samples. Here each place gives 32 samples at a
// time, so that its number and its loudness are looked up once for them; each sample's sum is made in the same order.
typedef struct {
  uint32_t length, samples, place;
  float loud[2][64];
  uint16_t from[2][64], first[2], count[2];  // first: the place that comes to the line's end next
} reflections;
_Static_assert(offsetof(reflections, from) == 0x20c && sizeof(reflections) == 0x314, "as the game lays it out");
static int reflections_writes(uint32_t self, const uint32_t *a, piece *to) {
  const reflections *w = (const reflections *)RC32_H(self);
  to[0] = (piece){self, sizeof *w / 4}, to[1] = (piece){a[1], a[3]}, to[2] = (piece){a[2], a[3]};
  to[3] = (piece){w->samples, w->length};
  return 4;
}
// The line once what comes in is there. A place just ahead of that is read before it: there it is what was older
typedef struct { const float *now, *older; uint32_t from, to; } heard;
static inline const float *heard_at(const heard *h, uint32_t place) {
  return place > h->from && place < h->to ? h->older + (place - h->from) : h->now + place;
}
static void reflected(const heard *h, const float *loud, const uint16_t *from, uint32_t count, float *out, uint32_t n) {
  uint32_t i = 0;
  memset(out, 0, 4 * (size_t)n);
  for (; i + 4 <= count; i += 4) {
    const float *x0 = heard_at(h, from[i]), *x1 = heard_at(h, from[i + 1]);
    const float *x2 = heard_at(h, from[i + 2]), *x3 = heard_at(h, from[i + 3]);
    const v4 g0 = all(loud[i]), g1 = all(loud[i + 1]), g2 = all(loud[i + 2]), g3 = all(loud[i + 3]);
    for (uint32_t k = 0; k < n; k += 4)
      store(out + k, load(out + k) + load(x0 + k) * g0 + load(x1 + k) * g1 + load(x2 + k) * g2 + load(x3 + k) * g3);
  }
  for (; i < count; i++) {
    const float *x = heard_at(h, from[i]);
    const v4 g = all(loud[i]);
    for (uint32_t k = 0; k < n; k += 4) store(out + k, load(out + k) + load(x + k) * g);
  }
}
// The next end of the line: where one of the two that are first, or what comes in, gets to it
static uint32_t to_the_end(const reflections *w) {
  uint32_t n = w->length - w->place;
  for (int c = 0; c < 2; c++) n = least(n, w->length - w->from[c][w->first[c]]);
  return n;
}
// (in, out left, out right, samples)
static int reflections_run(uint32_t self, const uint32_t *a) {
  enum { AT_ONCE = 256 };
  reflections *w = (reflections *)RC32_H(self);
  const uint32_t bytes = 4 * a[3], line = w->samples, end = line + 4 * w->length;
  // What isn't laid out as the game does it is the game's own: places that are no whole four, buffers in each other
  if (!w->count[0] || !w->count[1] || w->count[0] > 64 || w->count[1] > 64 || w->first[0] >= w->count[0] ||
      w->first[1] >= w->count[1] || w->length > 0xfffc || (w->length | w->place) & 3 || w->place > w->length)
    return 0;
  for (int c = 0; c < 2; c++)  // each comes to the end after the one before it
    for (uint32_t i = 0, k = w->first[c], before = w->length; i < w->count[c]; i++) {
      if (w->from[c][k] & 3 || w->from[c][k] > before) return 0;
      before = w->from[c][k], k = k + 1 == w->count[c] ? 0 : k + 1;
    }
  if (a[3] >> 24 || !apart(a[1], bytes, a[2], bytes) || !(a[0] == a[1] || apart(a[0], bytes, a[1], bytes)) ||
      !(a[0] == a[2] || apart(a[0], bytes, a[2], bytes)))
    return 0;
  for (int i = 0; i < 3; i++)
    if (!apart(a[i], bytes, line, end - line) || !apart(a[i], bytes, self, sizeof *w)) return 0;
  const float *in = f32(a[0]);
  float *out[2] = {f32(a[1]), f32(a[2])}, *samples = f32(line);
  float older[2 * AT_ONCE];
  for (uint32_t left = a[3], n = 0; left; left -= n) {
    n = least(to_the_end(w), left);
    for (uint32_t rest = n & ~3u, m = 0; rest; rest -= m) {
      m = least(rest, AT_ONCE);
      const heard h = {samples, older, w->place, w->place + m};
      memcpy(older, samples + w->place, 4 * (size_t)least(2 * m, w->length - w->place));
      memcpy(samples + w->place, in, 4 * (size_t)m);
      in += m, w->place += m;
      for (int c = 0; c < 2; c++) {
        reflected(&h, w->loud[c], w->from[c], w->count[c], out[c], m);
        out[c] += m;
        for (uint32_t i = 0; i < w->count[c]; i++) w->from[c][i] = (uint16_t)(w->from[c][i] + m);
      }
    }
    for (int c = 0; c < 2; c++)
      if (w->from[c][w->first[c]] == w->length) {
        w->from[c][w->first[c]] = 0;
        w->first[c] = (uint16_t)((w->first[c] + 1) % w->count[c]);
      }
    if (w->place == w->length) w->place = 0;
  }
  return 1;
}
void RC_WFN(roomverb_early_reflections)(rc_ctx *c);
void RC_FN(roomverb_early_reflections)(rc_ctx *c) {
  method(c, "RoomVerb's reflections", RC_WFN(roomverb_early_reflections), reflections_run, reflections_writes, 4);
}

// --- RoomVerb's all-pass ------------------------------------------------------------------------------------------
// A line of pairs, {what came in, what went out}, so many samples long. No sample needs the one before it, so four go
// at a time, which the game does one by one.
typedef struct { uint32_t length, pairs, place; float loud; } allpass;
static int allpass_writes(uint32_t self, const uint32_t *a, piece *to) {
  const allpass *w = (const allpass *)RC32_H(self);
  to[0] = (piece){self, sizeof *w / 4}, to[1] = (piece){a[0], a[1]}, to[2] = (piece){w->pairs, 2 * w->length};
  return 3;
}
// (samples in place, how many)
static int allpass_run(uint32_t self, const uint32_t *a) {
  allpass *w = (allpass *)RC32_H(self);
  if (w->place > w->length || (a[1] | w->length) >> 24 || !apart(a[0], 4 * a[1], w->pairs, 8 * w->length)) return 0;
  float *x = f32(a[0]);
  const v4 g = all(w->loud);
  uint32_t left = a[1];
  do {
    const uint32_t n = least(left, w->length - w->place);
    float *p = f32(w->pairs) + 2 * w->place;
    uint32_t k = 0;
    for (; k + 4 <= n; k += 4) {
      const v4 l = load(p + 2 * k), h = load(p + 2 * k + 4), in = load(x + k);
      const v4 out = (in - PICK(l, h, 1, 3, 5, 7)) * g + PICK(l, h, 0, 2, 4, 6);
      store(p + 2 * k, PICK(in, out, 0, 4, 1, 5)), store(p + 2 * k + 4, PICK(in, out, 2, 6, 3, 7));
      store(x + k, out);
    }
    for (; k < n; k++) {
      const float in = x[k], out = (in - p[2 * k + 1]) * w->loud + p[2 * k];
      p[2 * k] = in, x[k] = p[2 * k + 1] = out;
    }
    x += n, left -= n, w->place += n;
    if (w->place == w->length) w->place = 0;
  } while (left);
  return 1;
}
void RC_WFN(roomverb_allpass)(rc_ctx *c);
void RC_FN(roomverb_allpass)(rc_ctx *c) {
  method(c, "RoomVerb's all-pass", RC_WFN(roomverb_allpass), allpass_run, allpass_writes, 2);
}

// --- a delay ------------------------------------------------------------------------------------------------------
// What comes in changes places with what is in the line
static int delay_writes(uint32_t self, const uint32_t *a, piece *to) {
  const line *w = (const line *)RC32_H(self);
  to[0] = (piece){self, sizeof *w / 4}, to[1] = (piece){a[0], a[1]}, to[2] = (piece){w->samples, w->length};
  return 3;
}
// (samples in place, how many)
static int delay_run(uint32_t self, const uint32_t *a) {
  line *w = (line *)RC32_H(self);
  if (w->place > w->length || (a[1] | w->length) >> 24 || !apart(a[0], 4 * a[1], w->samples, 4 * w->length)) return 0;
  float *x = f32(a[0]);
  for (uint32_t left = a[1], n = 0; left; left -= n) {
    n = least(left, w->length - w->place);
    float *p = f32(w->samples) + w->place;
    uint32_t k = 0;
    for (; k + 8 <= n; k += 8) {
      const v4 a0 = load(p + k), a1 = load(p + k + 4), b0 = load(x + k), b1 = load(x + k + 4);
      store(p + k, b0), store(p + k + 4, b1), store(x + k, a0), store(x + k + 4, a1);
    }
    for (; k < n; k++) {
      uint32_t in, out;  // (as they are, whatever they are)
      memcpy(&in, x + k, 4), memcpy(&out, p + k, 4), memcpy(x + k, &out, 4), memcpy(p + k, &in, 4);
    }
    x += n, w->place += n;
    if (w->place == w->length) w->place = 0;
  }
  return 1;
}
void RC_WFN(delay_swap)(rc_ctx *c);
void RC_FN(delay_swap)(rc_ctx *c) { method(c, "a delay", RC_WFN(delay_swap), delay_run, delay_writes, 2); }

// --- MatrixReverb's network ---------------------------------------------------------------------------------------
// Sixteen delay lines in four groups; a group's lines lie in each other, a sample of each in turn, and are written
// together, but read at sixteen places. Each sample goes through a low-pass for each line, the sums of the sixteen with
// three patterns of signs make the two channels and what is fed back, and each line gets the next one's. The game looks
// at every one of the twenty places and the delay's for its end at every sample; here they are looked at once for as
// many samples as there are to the first end.
typedef struct {
  uint32_t vtable, base, settings, unused[3], early, early_place, early_end, rest;
  float in, in_last, last;                    // +0x28: the low-pass of what comes in, and what came last
  uint32_t more[16], from[16], start[4], to[4], end[4], pad[3];
  v4 b[4], a[4], low[4];                      // +0xf0: each line's low-pass
  float dc_in, dc_out, dc_keep, dry, wet;     // +0x1b0
} matrix;
_Static_assert(offsetof(matrix, in) == 0x28 && offsetof(matrix, from) == 0x74 && offsetof(matrix, start) == 0xb4 &&
               offsetof(matrix, b) == 0xf0 && offsetof(matrix, dc_in) == 0x1b0, "as the game lays it out");
typedef struct { uint32_t samples, channels, unused; uint16_t room, count; } sound_buffer;
static int matrix_writes(uint32_t self, const uint32_t *a, piece *to) {
  const matrix *w = (const matrix *)RC32_H(self);
  const sound_buffer *s = (const sound_buffer *)RC32_H(a[0]);
  to[0] = (piece){self, 0x1c4 / 4};
  to[1] = (piece){s->samples, s->count}, to[2] = (piece){s->samples + 4 * s->room, s->count};
  for (int g = 0; g < 4; g++) to[3 + g] = (piece){w->start[g], (w->end[g] - w->start[g]) / 4};
  if (!w->early) return 7;
  to[7] = (piece){w->early, (w->early_end - w->early) / 4};
  return 8;
}
static inline v4 signs(v4 v, i4 minus) { return (v4)((i4)v ^ minus); }
static inline float across(v4 v) { return (v[3] + v[1]) + (v[2] + v[0]); }
#define MINUS INT32_MIN
// (buffer)
static int matrix_run(uint32_t self, const uint32_t *a) {
  matrix *w = (matrix *)RC32_H(self);
  const sound_buffer *buffer = (const sound_buffer *)RC32_H(a[0]);
  const float *settings = f32(w->settings);
  const uint32_t room = buffer->room;
  uint32_t left = buffer->count, lines, held = w->early_place;
  memcpy(&lines, settings + 5, 4);
  for (int g = 0; g < 4; g++) {
    if (w->to[g] < w->start[g] || w->to[g] >= w->end[g] || (w->end[g] - w->start[g]) & 15 || (w->to[g] & 15)) return 0;
    for (int i = 4 * g; i < 4 * g + 4; i++) if (w->from[i] < w->start[g] || w->from[i] >= w->end[g]) return 0;
  }
  if (w->early && (held < w->early || held >= w->early_end || (w->early_end - held) & 3)) return 0;
  const float back = (float)(-2.0 / (double)lines);
  const float dry_step = (settings[3] - w->dry) / (float)room, wet_step = (settings[4] - w->wet) / (float)room;
  float *x = f32(buffer->samples), *y = x + room;
  const v4 b0 = w->b[0], b1 = w->b[1], b2 = w->b[2], b3 = w->b[3];
  const v4 a0 = w->a[0], a1 = w->a[1], a2 = w->a[2], a3 = w->a[3];
  v4 s0 = w->low[0], s1 = w->low[1], s2 = w->low[2], s3 = w->low[3];
  float dry = w->dry, wet = w->wet, last = w->last, dc_in = w->dc_in, dc_out = w->dc_out;
  const float in = w->in, in_last = w->in_last, dc_keep = w->dc_keep;
  while (left) {
    uint32_t n = left;
    const float *f[16];
    float *t[4], *early = w->early ? f32(held) : 0;
    for (int i = 0; i < 16; i++) n = least(n, (w->end[i / 4] - w->from[i] + 15) / 16), f[i] = f32(w->from[i]);
    for (int g = 0; g < 4; g++) n = least(n, (w->end[g] - w->to[g] + 15) / 16), t[g] = f32(w->to[g]);
    if (early) n = least(n, (w->early_end - held) / 4);
#define FOUR(g) (v4){f[4 * g][4 * k], f[4 * g + 1][4 * k], f[4 * g + 2][4 * k], f[4 * g + 3][4 * k]}
    for (size_t k = 0; k < n; k++) {
      s0 = s0 * a0 + FOUR(0) * b0;
      s1 = s1 * a1 + FOUR(1) * b1;
      s2 = s2 * a2 + FOUR(2) * b2;
      s3 = s3 * a3 + FOUR(3) * b3;
      const i4 m = {0, MINUS, 0, MINUS}, p = {0, 0, MINUS, MINUS};
      const float l = across(signs(s3, m) + (signs(s2, m) + (signs(s1, m) + signs(s0, m))));
      const float r = across(signs(s3, p) + (signs(s2, p) + (signs(s1, p) + signs(s0, p))));
      const v4 fed = all(across(s3 + (s2 + (s1 + s0))) * back);
      const float xk = x[k], yk = y[k], both = xk + yk;
      dry += dry_step, wet += wet_step;
      x[k] = xk * dry + l * wet;
      y[k] = yk * dry + r * wet;
      dc_out = dc_keep * dc_out + both - dc_in;
      dc_in = both;
      float now = dc_out;
      if (early) now = early[k], early[k] = dc_out;
      const v4 z = all(in * now + in_last * last);
      last = now;
      const v4 v0 = fed + s0, v1 = s1 + fed, v2 = s2 + fed, v3 = s3 + fed;
      store(t[0] + 4 * k, z + PICK(v0, v1, 1, 2, 3, 4));
      store(t[1] + 4 * k, z + PICK(v1, v2, 1, 2, 3, 4));
      store(t[2] + 4 * k, z + PICK(v2, v3, 1, 2, 3, 4));
      store(t[3] + 4 * k, z + PICK(v3, v0, 1, 2, 3, 4));
    }
    x += n, y += n, left -= n;
    for (int i = 0; i < 16; i++)
      if ((w->from[i] += 16 * n) >= w->end[i / 4]) w->from[i] = w->start[i / 4] + 4 * (i % 4);
    for (int g = 0; g < 4; g++) if ((w->to[g] += 16 * n) >= w->end[g]) w->to[g] = w->start[g];
    if (early && (held += 4 * n) == w->early_end) held = w->early;
  }
  w->low[0] = s0, w->low[1] = s1, w->low[2] = s2, w->low[3] = s3;
  w->last = last, w->dc_in = dc_in, w->dc_out = dc_out, w->early_place = held;
  return 1;
}
void RC_WFN(delay_network_wide)(rc_ctx *c);
void RC_FN(delay_network_wide)(rc_ctx *c) {
  method(c, "MatrixReverb's network", RC_WFN(delay_network_wide), matrix_run, matrix_writes, 1);
}

// --- the filter of two poles and two zeros ------------------------------------------------------------------------
// Four samples at a time, with the numbers worked out for that (+0), or one by one with the filter's own (+0x80).
// What it remembers: the last sample in, the one before it, and the same of what went out
typedef struct {
  v4 last[2], one, zero, in[2], out[2];  // what each does to the four: of the two samples before, and of these
  float b[3], a[2], unused[3], in1, in2, out1, out2;
} biquad;
_Static_assert(offsetof(biquad, b) == 0x80 && offsetof(biquad, in1) == 0xa0, "as the game lays it out");
static int biquad_writes(uint32_t self, const uint32_t *a, piece *to) {
  to[0] = (piece){self, sizeof(biquad) / 4}, to[1] = (piece){a[0], a[1]};
  return 2;
}
static void biquad_one_by_one(biquad *w, float *x, uint32_t n) {
  const float b0 = w->b[0], b1 = w->b[1], b2 = w->b[2], a1 = w->a[0], a2 = w->a[1];
  float in1 = w->in1, in2 = w->in2, out1 = w->out1, out2 = w->out2;
  for (uint32_t k = 0; k < n; k++) {
    const float in = x[k], out = in * b0 + b2 * in2 + b1 * in1 + a2 * out2 + a1 * out1;
    in2 = in1, in1 = in, out2 = out1, x[k] = out1 = out;
  }
  w->in1 = in1, w->in2 = in2, w->out1 = out1, w->out2 = out2;
}
// (samples in place, how many, nothing it looks at)
static int biquad_scalar_run(uint32_t self, const uint32_t *a) {
  if (a[1] >> 24 || !apart(a[0], 4 * a[1], self, sizeof(biquad))) return 0;
  biquad_one_by_one((biquad *)RC32_H(self), f32(a[0]), a[1]);
  return 1;
}
static int biquad_run(uint32_t self, const uint32_t *a) {
  if (a[1] >> 24 || a[0] & 3 || !apart(a[0], 4 * a[1], self, sizeof(biquad))) return 0;
  biquad *w = (biquad *)RC32_H(self);
  float *x = f32(a[0]);
  const uint32_t head = least(a[0] & 15 ? (16 - (a[0] & 15)) / 4 : 0, a[1]), n = a[1] - head;
  biquad_one_by_one(w, x, head);
  x += head;
  const v4 l0 = w->last[0], l1 = w->last[1], one = w->one, zero = w->zero;
  const v4 i0 = w->in[0], i1 = w->in[1], o0 = w->out[0], o1 = w->out[1];
  v4 in1 = all(w->in1), in2 = all(w->in2), out1 = all(w->out1), out2 = all(w->out2);
  uint32_t k = 0;
  for (; k + 4 <= n; k += 4) {
    const v4 in = load(x + k), third = PICK(in, in, 2, 2, 2, 2);
    const v4 sum = o1 * out2 + o0 * out1 + l1 * third + (l0 * in + (i1 * in2 + i0 * in1)) +
                   (PICK(in, in, 0, 0, 0, 0) * zero + PICK(in, in, 1, 1, 1, 1) * one);
    store(x + k, sum);
    in1 = PICK(in, in, 3, 3, 3, 3), in2 = third;
    out1 = PICK(sum, sum, 3, 3, 3, 3), out2 = PICK(sum, sum, 2, 2, 2, 2);
  }
  w->in1 = in1[0], w->in2 = in2[0], w->out1 = out1[0], w->out2 = out2[0];
  biquad_one_by_one(w, x + k, n - k);
  return 1;
}
void RC_WFN(biquad_scalar)(rc_ctx *c);
void RC_WFN(biquad_block)(rc_ctx *c);
void RC_FN(biquad_scalar)(rc_ctx *c) {
  method(c, "a filter one by one", RC_WFN(biquad_scalar), biquad_scalar_run, biquad_writes, 3);
}
void RC_FN(biquad_block)(rc_ctx *c) { method(c, "a filter", RC_WFN(biquad_block), biquad_run, biquad_writes, 3); }

// --- a constant level taken out of the sound ----------------------------------------------------------------------
// What doesn't move isn't heard: y = x - the last x + k * the last y. this: {the last x, the last y, k}
static int level_writes(uint32_t self, const uint32_t *a, piece *to) {
  to[0] = (piece){self, 3}, to[1] = (piece){a[0], a[1]};
  return 2;
}
static int level_fits(uint32_t self, const uint32_t *a) { return !(a[1] >> 24) && apart(a[0], 4 * a[1], self, 12); }
static int level_run(uint32_t self, const uint32_t *a) {
  if (!level_fits(self, a)) return 0;
  float *w = f32(self), *x = f32(a[0]), in = w[0], out = w[1];
  const float by = w[2];
  for (uint32_t k = 0; k < a[1]; k++) {
    const float s = x[k];
    x[k] = out = out * by + (s - in), in = s;
  }
  w[0] = in, w[1] = out;
  return 1;
}
static int level_gain_run(uint32_t self, const uint32_t *a) {  // the sound times a gain (the third) first
  if (!level_fits(self, a)) return 0;
  float *w = f32(self), *x = f32(a[0]), in = w[0], out = w[1], gain;
  const float by = w[2];
  memcpy(&gain, a + 2, 4);
  for (uint32_t k = 0; k < a[1]; k++) {
    const float s = x[k] * gain;
    x[k] = out = out * by + (s - in), in = s;
  }
  w[0] = in, w[1] = out;
  return 1;
}
void RC_WFN(dc_filter)(rc_ctx *c);
void RC_WFN(dc_filter_gain)(rc_ctx *c);
void RC_FN(dc_filter)(rc_ctx *c) {
  method(c, "a constant level taken out", RC_WFN(dc_filter), level_run, level_writes, 2);
}
void RC_FN(dc_filter_gain)(rc_ctx *c) {
  method(c, "a constant level taken out, with a gain", RC_WFN(dc_filter_gain), level_gain_run, level_writes, 3);
}

// --- the mixer: a channel into another, its loudness on the way to another ----------------------------------------
// (from, to, how loud, how much louder with each sample); how many samples is at `this`, and goes in eights
static int ramp_writes(uint32_t self, const uint32_t *a, piece *to) {
  const uint32_t n = *(const uint16_t *)RC32_H(self);
  to[0] = (piece){a[1], n ? (n + 7u) & ~7u : 8};
  return 1;
}
static int ramp_run(uint32_t self, const uint32_t *a) {
  const uint32_t n = *(const uint16_t *)RC32_H(self), all_of_them = n ? (n + 7) & ~7u : 8;
  float loud, more;
  memcpy(&loud, a + 2, 4), memcpy(&more, a + 3, 4);
  if (a[0] != a[1] && !apart(a[0], 4 * all_of_them, a[1], 4 * all_of_them)) return 0;
  const float *from = f32(a[0]);
  float *to = f32(a[1]);
  if (more == 0) {
    if (loud == 0) return 1;
    const v4 g = all(loud);
    for (uint32_t k = 0; k < all_of_them; k += 8) {
      const v4 x0 = load(from + k) * g + load(to + k), x1 = load(from + k + 4) * g + load(to + k + 4);
      store(to + k, x0), store(to + k + 4, x1);
    }
    return 1;
  }
  const v4 step = all(more * 4), eight = step + step;
  v4 g0 = {loud, loud + more, more * 2 + loud, more * 3 + loud}, g1 = g0 + step;
  for (uint32_t k = 0; k < all_of_them; k += 8, g0 += eight, g1 += eight) {
    const v4 x0 = load(from + k) * g0 + load(to + k), x1 = load(from + k + 4) * g1 + load(to + k + 4);
    store(to + k, x0), store(to + k + 4, x1);
  }
  return 1;
}
void RC_WFN(mix_ramp)(rc_ctx *c);
void RC_FN(mix_ramp)(rc_ctx *c) { method(c, "a channel mixed in", RC_WFN(mix_ramp), ramp_run, ramp_writes, 4); }

// --- the convolution reverb: a spectrum times another, onto a third -----------------------------------------------
// (sum, one, other, how many complex numbers), in twos. The game's has two ways. With SSE3, and for whole eights
// alone, it takes one product from the other. For the rest, and for a processor without SSE3 (`this` says), it changes
// the sign first, with a product of its own, and there a number next to nothing comes to nothing: the sound engine's
// thread has it so (FTZ), and a large number of the other spectrum no longer makes something of it.
static int spectrum_writes(uint32_t self, const uint32_t *a, piece *to) {
  (void)self;
  to[0] = (piece){a[0], 2 * ((a[3] + 1) & ~1u)};
  return 1;
}
#ifdef __x86_64__  // (the game's processor has it: rs_lp.py's processor_check)
#include <pmmintrin.h>
#define WITH_SSE3 __attribute__((target("sse3")))
static inline WITH_SSE3 v4 added(v4 a, v4 b) { return (v4)_mm_addsub_ps((__m128)a, (__m128)b); }
#else
#define WITH_SSE3
static inline v4 added(v4 a, v4 b) { return a + signs(b, (i4){MINUS, 0, MINUS, 0}); }
#endif
static WITH_SSE3 int spectrum_run(uint32_t self, const uint32_t *a) {
  const uint32_t n = 2 * ((a[3] + 1) & ~1u), bytes = 4 * n;
  if (a[3] >> 24 || !apart(a[0], bytes, a[1], bytes) || !apart(a[0], bytes, a[2], bytes)) return 0;
  float *restrict sum = f32(a[0]);
  const float *one = f32(a[1]), *other = f32(a[2]);
  const uint32_t eights = *(const uint8_t *)RC32_H(self) ? 2 * (a[3] & ~7u) : 0;
#define TWO(at)                                                                                        \
  do {                                                                                                 \
    const v4 x = load(one + (at)), y = load(other + (at));                                             \
    const v4 crossed = PICK(x, x, 1, 1, 3, 3) * PICK(y, y, 1, 0, 3, 2);                                \
    store(sum + (at), added(PICK(x, x, 0, 0, 2, 2) * y, crossed) + load(sum + (at)));                  \
  } while (0)
  size_t k = 0;
  for (; k < eights; k += 16) {
    TWO(k);
    TWO(k + 4);
    TWO(k + 8);
    TWO(k + 12);
  }
  for (; k < n; k += 4) {
    const v4 x = load(one + k), y = load(other + k);
    const v4 turned = PICK(x, x, 1, 1, 3, 3) * (v4){-1, 1, -1, 1};
    store(sum + k, turned * PICK(y, y, 1, 0, 3, 2) + PICK(x, x, 0, 0, 2, 2) * y + load(sum + k));
  }
#undef TWO
  return 1;
}
void RC_WFN(fft_complex_mac)(rc_ctx *c);
void RC_FN(fft_complex_mac)(rc_ctx *c) {
  method(c, "a spectrum's product", RC_WFN(fft_complex_mac), spectrum_run, spectrum_writes, 4);
}
