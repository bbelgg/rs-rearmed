// What the scene's native parts share (win32_scene.c, win32_scene2.c): the guest's memory, a method called as the
// engine calls it, the sums of transforms and spheres.
#ifndef WIN32_SCENE_WALK_H
#define WIN32_SCENE_WALK_H
#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"
#include "win32_scene.h"

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }
static inline uint16_t rd16(uint32_t g) { uint16_t v; memcpy(&v, RC32_H(g), 2); return v; }
static inline float *f32(uint32_t g) { return (float *)RC32_H(g); }

static inline void enter(void) { w32_fence_write(); }
static inline void leave(void) { w32_fence_read(); }
static inline int mode(void) { return w32_native_mode(&w32_native_scene, 1); }

// A method of the object's own class, called as the engine calls it: the object in ecx, the arguments on the guest's
// stack, a branch of its own here for the predictor (RC32_ICALL)
#define BACK 0xfffffff0u  // the return address of a call from native code (rc32_teb.c), where no code is
static inline void method(rc_ctx *c, uint32_t fn, uint32_t self, const uint32_t *a, int n) {
  const uint64_t esp = c->r[4];
  uint32_t sp = (uint32_t)esp;
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, BACK);
  c->r[4] = sp;
  c->r[1] = self;
  leave();
  RC32_ICALL(c, fn);
  enter();
  if (__builtin_expect(c->ret_to != BACK, 0)) rc_fail("the scene: a method returned to another address", c->ret_to);
  c->r[4] = esp;
}
#define METHOD(vtable, name) rd((vtable) + 4 * RC_SLOT(name))

// Whether a modifier's list has a step of the frame (16 bits each), or any at all
#define ANY_STEP 0x8000u
static inline int has_step(uint32_t steps, uint32_t n, uint32_t step) {
  if (step == ANY_STEP) return n != 0;
  for (uint32_t k = 0; k < n; k++)
    if (rd16(steps + 2 * k) == step) return 1;
  return 0;
}

// Bits of object_flags
#define HIDDEN 0x1u
#define LEFT_OUT 0x400u

// Two floats as two doubles, and back
typedef double v2 __attribute__((vector_size(16)));
#if defined(__SSE2__)
#include <emmintrin.h>
static inline v2 two(const float *p) { return (v2)_mm_cvtps_pd(_mm_castsi128_ps(_mm_loadl_epi64((const __m128i *)p))); }
static inline v2 one(const float *p) { return (v2)_mm_cvtps_pd(_mm_load_ss(p)); }
static inline v2 lows(v2 a) { return (v2)_mm_unpacklo_pd((__m128d)a, (__m128d)a); }
static inline v2 highs(v2 a) { return (v2)_mm_unpackhi_pd((__m128d)a, (__m128d)a); }
static inline void put2(float *p, v2 a) { _mm_storel_epi64((__m128i *)p, _mm_castps_si128(_mm_cvtpd_ps((__m128d)a))); }
static inline void put1(float *p, v2 a) { _mm_store_ss(p, _mm_cvtpd_ps((__m128d)a)); }
#elif defined(__aarch64__)
#include <arm_neon.h>
static inline v2 two(const float *p) { return (v2)vcvt_f64_f32(vld1_f32(p)); }
static inline v2 one(const float *p) { return (v2)vcvt_f64_f32(vld1_lane_f32(p, vdup_n_f32(0), 0)); }
static inline v2 lows(v2 a) { return (v2)vdupq_laneq_f64((float64x2_t)a, 0); }
static inline v2 highs(v2 a) { return (v2)vdupq_laneq_f64((float64x2_t)a, 1); }
static inline void put2(float *p, v2 a) { vst1_f32(p, vcvt_f32_f64((float64x2_t)a)); }
static inline void put1(float *p, v2 a) { vst1_lane_f32(p, vcvt_f32_f64((float64x2_t)a), 0); }
#endif

// The places in a transform: nine floats of a turn, then where it stands, then its size
#define PLACE 9
#define SIZE 12
// A sphere (its middle, its radius) moved by a transform; out may be the sphere
static inline void sphere_moved(float *out, const float *s, const float *t) {
  const double x = s[0], y = s[1], z = s[2];
  const float size = t[SIZE];
  float p[3];
  for (int k = 0; k < 3; k++) {
    float q = (float)(t[3 * k] * x + t[3 * k + 1] * y + t[3 * k + 2] * z);
    q = (float)((double)q * size);
    p[k] = (float)((double)q + t[PLACE + k]);
  }
  const float r = (float)((double)s[3] * size);
  memcpy(out, p, sizeof p);
  out[3] = r;
}
// s: the smallest sphere that holds both; `little`: what is no distance
static inline void sphere_with(float *s, const float *o, float little) {
  const float dx = (float)((double)s[0] - o[0]), dy = (float)((double)s[1] - o[1]), dz = (float)((double)s[2] - o[2]);
  const float apart2 = (float)((double)dy * dy + (double)dx * dx + (double)dz * dz);
  const float wider = (float)((double)o[3] - s[3]), wider2 = (float)((double)wider * wider);
  if (wider >= 0) {
    if (apart2 <= wider2) {  // s is inside o
      memmove(s, o, 16);
      return;
    }
  } else if (!(apart2 > wider2)) {
    return;  // o is inside s (or there is no telling: s stays)
  }
  const float apart = (float)__builtin_sqrt((double)apart2);
  if (apart > little) {
    const float k = (float)(((double)apart - wider) / ((double)apart + apart));
    const float qx = (float)((double)dx * k), qy = (float)((double)dy * k), qz = (float)((double)k * dz);
    const float x = (float)((double)o[0] + qx), y = (float)((double)qy + o[1]), z = (float)((double)o[2] + qz);
    s[0] = x, s[1] = y, s[2] = z;
  }
  s[3] = (float)(((double)apart + o[3] + s[3]) * 0.5);
}

// Two blocks of n bytes with a byte in common
static inline int meet(uint32_t a, uint32_t b, uint32_t n) { return a - b + n - 1 < 2 * n - 1; }
// Not the same floats: of two that are no number, whatever bits
static inline int differ(const float *a, const float *b, int n) {
  for (int k = 0; k < n; k++)
    if (memcmp(a + k, b + k, 4) && !(a[k] != a[k] && b[k] != b[k])) return 1;
  return 0;
}

#endif
