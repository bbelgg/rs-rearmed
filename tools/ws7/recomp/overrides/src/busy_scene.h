// What the walks through the scene share (the modules scene and nodes, which include this once they have P()): what a
// method of the game's comes to, and the sums with transforms and spheres.
#ifndef RS_BUSY_SCENE_H
#define RS_BUSY_SCENE_H

#include "rc_sse.h"

// --- the game's methods ---------------------------------------------------------------------------------------------
// What a function of the game's comes to, by its instructions. Most methods asked for in a walk only answer: a class,
// the kind of a property. They are the same for as long as the game runs, so each is read once.
// CALL: to be called. NOTHING: it returns at once. NUMBER, PLACE: it answers a number, an address in the image
enum { CALL, NOTHING, NUMBER, PLACE };
#define ANSWER(shape) ((uint32_t)(shape))
#define SHAPE(shape) ((int)((shape) >> 32 & 3))
#define IMAGE_LO 0x100000000ull
static __attribute__((noinline)) uint64_t shape_read(uint64_t fn, uint64_t at, uint64_t *keep) {
  const uint8_t *code = P(fn);
  static const uint8_t frame[4] = {0x55, 0x48, 0x89, 0xe5};  // push rbp; mov rbp, rsp
  uint64_t shape = CALL;
  int32_t n;
  if (at + 16 <= RC_TARGET_TEXT_HI - RC_TARGET_TEXT_LO && !memcmp(code, frame, 4)) {
    code += 4;
    if (code[0] == 0x5d && code[1] == 0xc3) {  // pop rbp; ret
      shape = (uint64_t)NOTHING << 32;
    } else if (code[0] == 0x31 && code[1] == 0xc0 && code[2] == 0x5d && code[3] == 0xc3) {  // xor eax, eax
      shape = (uint64_t)NUMBER << 32;
    } else if (code[0] == 0xb8 && code[5] == 0x5d && code[6] == 0xc3) {  // mov eax, n
      memcpy(&n, code + 1, 4);
      shape = (uint64_t)NUMBER << 32 | (uint32_t)n;
    } else if (code[0] == 0x48 && code[1] == 0x8d && code[2] == 0x05 && code[7] == 0x5d && code[8] == 0xc3) {
      memcpy(&n, code + 3, 4);  // lea rax, [rip + n]
      const uint64_t to = fn + 11 + (uint64_t)(int64_t)n - RC_A(IMAGE_LO);
      if (to <= 0xffffffffu) shape = (uint64_t)PLACE << 32 | to;
    }
  }
  __atomic_store_n(keep, at << 34 | shape, __ATOMIC_RELAXED);
  return shape;
}
static inline uint64_t shape_of(uint64_t fn) {
  // where in the code, 30 bits; the shape, 2; its answer, 32. (0: the first of the code, CALL)
  static uint64_t kept[256];
  const uint64_t at = fn - RC_A(RC_TARGET_TEXT_LO);
  if (__builtin_expect(at >= RC_TARGET_TEXT_HI - RC_TARGET_TEXT_LO, 0)) return CALL;
  uint64_t *keep = &kept[fn >> 4 & 255], k = __atomic_load_n(keep, __ATOMIC_RELAXED);
  return __builtin_expect(k >> 34 == at, 1) ? k & 0x3ffffffffull : shape_read(fn, at, keep);
}

// --- the sums -------------------------------------------------------------------------------------------------------
// Plain ones, and with `exactly` in the order of the game's instructions, as which of two NaNs is passed on goes by
// that
#define SUM static inline __attribute__((always_inline))
SUM float add(float a, float b, int exactly) { return exactly ? rc_xnanf(a + b, a, b) : a + b; }
SUM float sub(float a, float b, int exactly) { return exactly ? rc_xnanf(a - b, a, b) : a - b; }
SUM float mul(float a, float b, int exactly) { return exactly ? rc_xnanf(a * b, a, b) : a * b; }
SUM float div_(float a, float b, int exactly) { return exactly ? rc_xnanf(a / b, a, b) : a / b; }
SUM int nan_in(const float *v, int n) {
  int no = 0;
  for (int k = 0; k < n; k++) no |= v[k] != v[k];
  return no;
}

// A transform is thirteen floats: a turn of nine, a place, a size.
enum { PLACED = 9, SIZE = 12, TRANSFORM = 13 };

// A sphere is a middle and a radius. The mesh's own, moved by its transform
SUM void sphere_moved_(float *out, const float *s, const float *t, int exactly) {
  for (int k = 0; k < 3; k++) {
    float m[3];
    for (int i = 0; i < 3; i++) m[i] = k == 2 ? mul(s[i], t[6 + i], exactly) : mul(t[3 * k + i], s[i], exactly);
    const float q = add(m[2], add(m[1], m[0], exactly), exactly);
    out[k] = add(mul(q, t[SIZE], exactly), t[PLACED + k], exactly);
  }
  out[3] = mul(t[SIZE], s[3], exactly);
}
static inline void sphere_moved(float *out, const float *s, const float *t) {
  float r[4];
  sphere_moved_(r, s, t, 0);
  const float any = r[0] + r[1] + r[2] + r[3];
  if (__builtin_expect(any != any, 0)) sphere_moved_(r, s, t, 1);
  for (int k = 0; k < 4; k++) out[k] = r[k];
}
// s: the smallest sphere that holds both; `little`: what is no distance
SUM void sphere_with_(float *s, const float *o, float little, int exactly) {
  const float dx = sub(s[0], o[0], exactly), dy = sub(s[1], o[1], exactly), dz = sub(s[2], o[2], exactly);
  const float apart2 = add(mul(dz, dz, exactly), add(mul(dy, dy, exactly), mul(dx, dx, exactly), exactly), exactly);
  const float wider = sub(o[3], s[3], exactly), wider2 = mul(wider, wider, exactly), was = s[3];
  if (wider >= 0) {
    if (wider2 >= apart2) {  // s is inside o
      memcpy(s, o, 16);
      return;
    }
  } else if (!(apart2 > wider2)) {
    return;  // o is inside s (or there is no telling: s stays)
  }
  const float apart = apart2 != apart2 ? apart2 : __builtin_sqrtf(apart2);
  if (apart > little) {
    const float k = div_(sub(apart, wider, exactly), add(apart, apart, exactly), exactly);
    s[0] = add(mul(dx, k, exactly), o[0], exactly);
    s[1] = add(mul(dy, k, exactly), o[1], exactly);
    s[2] = add(mul(dz, k, exactly), o[2], exactly);
  }
  s[3] = mul(add(add(apart, o[3], exactly), was, exactly), 0.5f, exactly);
}
static inline void sphere_with(float *s, const float *o, float little) {
  float r[4], from[4];
  memcpy(r, s, 16), memcpy(from, o, 16);
  sphere_with_(r, from, little, 0);
  if (__builtin_expect(nan_in(r, 4), 0)) memcpy(r, s, 16), sphere_with_(r, from, little, 1);
  memcpy(s, r, 16);
}

#endif
