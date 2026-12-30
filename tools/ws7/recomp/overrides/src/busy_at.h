// What most of the busiest functions' modules share beyond busy.h: the game's memory by its addresses, a frame on its
// stack, a call of its code, and what a check holds against each other.
#ifndef RS_BUSY_AT_H
#define RS_BUSY_AT_H

#include "busy.h"

#define P(a) ((void *)(uintptr_t)(a))
#define G(p) ((uint64_t)(uintptr_t)(p))
static inline uint64_t r64(uint64_t a) { return *(const uint64_t *)P(a); }
static inline uint32_t r32(uint64_t a) { return *(const uint32_t *)P(a); }
static inline uint32_t r16(uint64_t a) { return *(const uint16_t *)P(a); }
static inline uint8_t r8(uint64_t a) { return *(const uint8_t *)P(a); }
static inline float rf(uint64_t a) { return *(const float *)P(a); }
static inline void w64(uint64_t a, uint64_t v) { *(uint64_t *)P(a) = v; }
static inline void w32(uint64_t a, uint32_t v) { *(uint32_t *)P(a) = v; }
static inline void w16(uint64_t a, uint32_t v) { *(uint16_t *)P(a) = (uint16_t)v; }
static inline void w8(uint64_t a, uint32_t v) { *(uint8_t *)P(a) = (uint8_t)v; }
static inline void wf(uint64_t a, float v) { *(float *)P(a) = v; }

// On the game's stack: a frame that keeps it a multiple of 16 at a call. ENTER once the arguments are read, LEAVE
// before the return.
#define ENTER(c) do { (c)->r[4] -= 8; busy_enter(); } while (0)
#define LEAVE(c) do { busy_leave(); (c)->r[4] += 8; } while (0)
#define METHOD(o, name) r64(r64(o) + 8 * RC_SLOT(name))
#define FROM(name) (RC_ADDR(name) + 4)  // (the place a call says it is from: inside the function it stands in)
static inline uint64_t call(rc_ctx *c, uint64_t fn, uint64_t from, uint64_t a, uint64_t b) {
  c->r[7] = a, c->r[6] = b;
  busy_leave();
  busy_call(c, fn, from);
  busy_enter();
  return c->r[0];
}
// (with a float among its arguments, in xmm0)
static inline uint64_t call_f(rc_ctx *c, uint64_t fn, uint64_t from, uint64_t a, uint64_t b, float x) {
  c->x[0] = (rc_v128){rc_u32f(x), 0};
  return call(c, fn, from, a, b);
}

// The same from a BUSY_PLAIN function, with whole numbers alone: on x86-64 as the compiler calls a C function (c is
// NULL)
static inline uint64_t call_plain(rc_ctx *c, uint64_t fn, uint64_t from, uint64_t a, uint64_t b, uint64_t d,
                                  uint64_t e) {
#if defined(__aarch64__)
  const uint64_t sp = c->r[4];
  c->r[4] = (sp - 8) & ~15ull, c->r[2] = d, c->r[1] = e;
  const uint64_t r = call(c, fn, from, a, b);
  c->r[4] = sp;
#else
  (void)c, (void)from;
  busy_leave();
  const uint64_t r = ((uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)fn)(a, b, d, e);
  busy_enter();
#endif
  return r;
}

// A box (three least and three greatest coordinates) grown to hold a point; one that has no size in any direction gets
// one. A coordinate that is no number changes nothing, and each is read again where the game reads it again, as the
// point may be a part of the box.
static inline void box_grows(float *least, const float *p) {
  float *greatest = least + 3;
  for (int k = 0; k < 3; k++)
    if (least[k] > p[k]) least[k] = p[k];
  for (int k = 0; k < 3; k++)
    if (p[k] > greatest[k]) greatest[k] = p[k];
  for (int k = 0; k < 3; k++)
    if (!(greatest[k] - least[k] == 0)) return;
  for (int k = 0; k < 3; k++) greatest[k] = greatest[k] + 1;
}

// Floats of the same bits, or no number each: which one it is, is the processor's
static inline int same_bits_or_nan(const float *x, const float *y, size_t n) {
  int same = 1;
  for (size_t k = 0; k < n; k++) same &= !memcmp(x + k, y + k, 4) || (x[k] != x[k] && y[k] != y[k]);
  return same;
}
// For a check: some blocks of the game's memory, of so many words, kept, put back and held against each other
typedef struct { uint64_t at; size_t words; } block;
static inline __attribute__((unused)) void blocks_keep(uint32_t *to, const block *b, int n) {
  for (int k = 0; k < n; to += b[k++].words) memcpy(to, P(b[k].at), 4 * b[k].words);
}
static inline __attribute__((unused)) void blocks_put_back(const uint32_t *from, const block *b, int n) {
  for (int k = 0; k < n; from += b[k++].words) memcpy(P(b[k].at), from, 4 * b[k].words);
}
static inline __attribute__((unused)) int blocks_same(const uint32_t *kept, const block *b, int n) {
  for (int k = 0; k < n; kept += b[k++].words)
    if (!same_bits_or_nan((const float *)kept, P(b[k].at), b[k].words)) return 0;
  return 1;
}

#endif
