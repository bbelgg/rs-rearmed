// The particles, native on Linux (docs/windows/DESIGN.md "Libraries"): the sums from an emitter to the corners of each
// small picture in the vertex buffer. Most are on the x87, where the translation's cost is in the stack it keeps and in
// each number stored and loaded again. And two small functions of the engine.
//
// The sums are the game's, in its order: in double precision, with a number rounded to a float where the game stores
// one. So the results are the same to the last bit, but for which NaN a NaN is. LP_NATIVE_GLUE=0: the game's own.
// =check: both, compared.
//
// Memory order (arm64): the reads and writes are plain, with a fence before the first write, after the last read, and
// around every call of the game's code, as in win32_scene.c.
#include <stdlib.h>
#include <string.h>

#include "rc32_x87.h"
#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_glue = {"LP_NATIVE_GLUE", "particles and glue", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline float rf(uint32_t g) {
  float f;
  return memcpy(&f, RC32_H(g), 4), f;
}
static inline uint32_t bits_of(float f) {
  uint32_t u;
  return memcpy(&u, &f, 4), u;
}
static inline void wr(uint32_t g, uint32_t v) { w32_wr32(g, v); }
static inline void wf(uint32_t g, float f) { memcpy(RC32_H(g), &f, 4); }
static inline void enter(void) { w32_fence_write(); }
static inline void leave(void) { w32_fence_read(); }
static inline int mode(void) { return w32_native_mode(&w32_native_glue, 1); }
// Two blocks, of n and m bytes, with a byte in common
static inline int meet(uint32_t a, uint32_t n, uint32_t b, uint32_t m) { return a - b < m || b - a < n; }
// Not the same floats: of two that are no number, whatever bits
static int differ(const void *x, const void *y, uint32_t n) {
  const float *a = x, *b = y;
  for (uint32_t k = 0; k < n; k++)
    if (memcmp(a + k, b + k, 4) && !(a[k] != a[k] && b[k] != b[k])) return 1;
  return 0;
}

// For the check: some blocks of the game's memory, of so many floats, kept, put back and held against each other
typedef struct {
  uint32_t at, floats;
} block;
static void keep(float *to, const block *b, int n) {
  for (int k = 0; k < n; to += b[k++].floats) memcpy(to, RC32_H(b[k].at), 4 * b[k].floats);
}
static void put_back(const float *from, const block *b, int n) {
  for (int k = 0; k < n; from += b[k++].floats) memcpy(RC32_H(b[k].at), from, 4 * b[k].floats);
}
static int as_kept(const float *kept, const block *b, int n) {
  for (int k = 0; k < n; kept += b[k++].floats)
    if (differ(kept, RC32_H(b[k].at), b[k].floats)) return 0;
  return 1;
}

// --- a picture's four corners -------------------------------------------------------------------------------------
// A sprite: {where it is, ..., +0x18 how strong, +0x1c its cell in the sheet, +0x1d another, +0x1f what it is}. A sheet
// has 16 cells across and 8 down, and each cell has the part of it that isn't empty in a table: from and to across,
// from and to down. The corners go around that part's edges, turned as asked.
#define SPRITE 0x20u
#define SPRITE_SHOWN 0x1000000u
#define SPRITE_BETWEEN 0x4000000u   // it goes from its cell over to the other: the part of both together
#define SPRITE_MIRRORED 0x8000000u
#define ACROSS 0.0625
#define DOWN 0.125
typedef struct {
  uint32_t corners, strengths, ones;  // twelve floats, four, four
  uint32_t first, second;             // where in the sheet each corner is, in each of the two cells: eight floats each
} sprite_out;

// The turn that four numbers stand for, the first of them its real part
static inline void turn_of(float *m, float w, float x, float y, float z) {
  const float x2 = (float)(x * 2.0), y2 = (float)(y * 2.0), z2 = (float)(z * 2.0);
  const float wx = (float)((double)w * x2), wy = (float)((double)w * y2), wz = (float)((double)w * z2);
  const float xx = (float)((double)x * x2), xy = (float)((double)x * y2), xz = (float)((double)x * z2);
  const float yy = (float)((double)y * y2), yz = (float)((double)y * z2), zz = (float)((double)z * z2);
  m[0] = (float)(1 - ((double)zz + yy)), m[1] = (float)((double)xy - wz), m[2] = (float)((double)xz + wy);
  m[3] = (float)((double)xy + wz), m[4] = (float)(1 - ((double)zz + xx)), m[5] = (float)((double)yz - wx);
  m[6] = (float)((double)xz - wy), m[7] = (float)((double)yz + wx), m[8] = (float)(1 - ((double)xx + yy));
}
// (the numbers one by one, here and below: a load of four that were stored one at a time waits for them)
static inline void corner(uint32_t g, float x, float y) { wf(g, x), wf(g + 4, y); }
static inline void around(uint32_t g, float left, float right, float top, float bottom) {
  corner(g, left, top), corner(g + 8, right, top), corner(g + 16, right, bottom), corner(g + 24, left, bottom);
}
// What is written is written in the game's order, as one may lie over another, or over the sprite
static inline void sprite_corners(const sprite_out *o, uint32_t sprite, int32_t size, uint32_t cells, uint32_t others,
                                  const float m[9]) {
  const float x = rf(sprite), y = rf(sprite + 4), z = rf(sprite + 8);
  uint32_t kind = rd(sprite + 0x1c);
  const int cell = (int8_t)kind, across = cell % 16, down = cell / 16;
  const uint32_t its = cells + 16 * (uint32_t)cell;
  float part[4] = {rf(its), rf(its + 4), rf(its + 8), rf(its + 12)};
  if (kind & SPRITE_BETWEEN) {
    // each part measured from its own cell's edges; the wider of both, laid in each cell
    const int other = (int8_t)(kind >> 8), across2 = other % 16, down2 = other / 16;
    const uint32_t its2 = others + 16 * (uint32_t)other;
    const float with[4] = {rf(its2), rf(its2 + 4), rf(its2 + 8), rf(its2 + 12)};
    const float l = (float)(across * ACROSS), r = (float)((across + 1) * ACROSS);
    const float t = (float)(down * DOWN), b = (float)((down + 1) * DOWN);
    const float l2 = (float)(across2 * ACROSS), r2 = (float)((across2 + 1) * ACROSS);
    const float t2 = (float)(down2 * DOWN), b2 = (float)((down2 + 1) * DOWN);
    const float a0 = (float)((double)part[0] - l), a1 = (float)((double)part[1] - r);
    const float a2 = (float)((double)part[2] - t), a3 = (float)((double)part[3] - b);
    const float b0 = (float)((double)with[0] - l2), b1 = (float)((double)with[1] - r2);
    const float b2_ = (float)((double)with[2] - t2), b3 = (float)((double)with[3] - b2);
    // (one that is no number stands: the other cell's, not this one's)
    const float left = b0 > a0 ? a0 : b0, right = b1 < a1 ? a1 : b1;
    const float top = b2_ > a2 ? a2 : b2_, bottom = b3 < a3 ? a3 : b3;
    part[0] = (float)((double)l + left), part[1] = (float)((double)r + right);
    part[2] = (float)((double)t + top), part[3] = (float)((double)b + bottom);
    around(o->second, (float)((double)left + l2), (float)((double)right + r2), (float)((double)top + t2),
           (float)((double)bottom + b2));
    around(o->first, part[0], part[1], part[2], part[3]);
  } else {
    for (uint32_t k = 0; k < 32; k += 8) {
      const float across_at = part[k == 8 || k == 16], down_at = part[k < 16 ? 2 : 3];
      corner(o->first + k, across_at, down_at), corner(o->second + k, across_at, down_at);
    }
  }

  kind = rd(sprite + 0x1c);
  const float side = kind & SPRITE_MIRRORED ? -1 : 1, wide = (float)size;
  const float high = (float)-(int32_t)((uint32_t)size >> 1);
  const float middle = (float)(ACROSS * (across + 0.5)), floor = (float)(DOWN * (down + 1));
  const float left = (float)(((double)part[0] - middle) * side * wide);
  const float right = (float)(((double)part[1] - middle) * side * wide);
  const float top = (float)(((double)part[2] - floor) * high), bottom = (float)(((double)part[3] - floor) * high);
  float p[12];
  const float at[3] = {x, y, z};
  for (int k = 0; k < 3; k++) {
    // (nothing deep: a product with 0, which is no number for a turn that has none)
    const double flat = m[3 * k] * 0.0, l = (double)m[3 * k + 1] * left + flat, r = (double)m[3 * k + 1] * right + flat;
    const double t = (double)m[3 * k + 2] * top, b = (double)m[3 * k + 2] * bottom;
    p[k] = (float)(l + t), p[3 + k] = (float)(r + t), p[6 + k] = (float)(r + b), p[9 + k] = (float)(l + b);
  }
  for (uint32_t k = 0; k < 12; k++) wf(o->corners + 4 * k, (float)((double)p[k] + at[k % 3]));
  for (uint32_t k = 0; k < 4; k++) wf(o->strengths + 4 * k, rf(sprite + 0x18));
  corner(o->ones, 1, 1), corner(o->ones + 8, 0, 0);
}
static inline void sprite_hidden(const sprite_out *o) {  // (the ones stay as they were)
  memset(RC32_H(o->corners), 0, 48);
  memset(RC32_H(o->first), 0, 32), memset(RC32_H(o->second), 0, 32);
  memset(RC32_H(o->strengths), 0, 16);
}
// (sprite@edx, where in the sheet@ecx and @edi, corners, strengths, ones, size, the cells' parts, the others', the
// turn), the caller cleans up; it answers with the ones, or 0
void RC_WFN(sprite_corners)(rc_ctx *c);
void RC_FN(sprite_corners)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], sprite = (uint32_t)c->r[2];
  const sprite_out o = {rd(sp + 4), rd(sp + 8), rd(sp + 12), (uint32_t)c->r[7], (uint32_t)c->r[1]};
  if (!m || meet(o.first, 32, sp, 0x2c) || meet(o.second, 32, sp, 0x2c) || meet(o.corners, 48, sp, 0x2c) ||
      meet(o.strengths, 16, sp, 0x2c)) {  // (what is asked, written over)
    RC_WFN(sprite_corners)(c);
    return;
  }
  const int shown = !!(rd(sprite + 0x1c) & SPRITE_SHOWN);
  float turn[9];
  if (shown) turn_of(turn, rf(sp + 0x1c), rf(sp + 0x20), rf(sp + 0x24), rf(sp + 0x28));
  const block wrote[5] = {{o.corners, 12}, {o.strengths, 4}, {o.ones, 4}, {o.first, 8}, {o.second, 8}};
  float before[36], native[36];
  if (m == W32_BOTH) keep(before, wrote, 5);
  enter();
  if (shown) sprite_corners(&o, sprite, (int32_t)rd(sp + 0x10), rd(sp + 0x14), rd(sp + 0x18), turn);
  else sprite_hidden(&o);
  if (m == W32_BOTH) {
    keep(native, wrote, 5), put_back(before, wrote, 5);
    RC_WFN(sprite_corners)(c);
    w32_native_checked(&w32_native_glue, "a sprite's corners", as_kept(native, wrote, 5));
    return;
  }
  leave();
  w32_guest_ret(c, shown ? o.ones : 0, 0);
}

// A job: a list of sprites, and the vertex buffer's streams they are written to. {the blocks, ..., +8 the first block
// to write, +0xc how many}; a block is {where, from which byte on, ...}, 16 bytes. Those read: the sprites, the turn
// that all have, the size, the cells' parts, the others'; those written: corners, one cell, the other, strengths, ones
static inline uint32_t stream(uint32_t blocks, uint32_t k) { return rd(blocks + 16 * k) + rd(blocks + 16 * k + 4); }
static void sprites_job(uint32_t job, uint32_t n) {
  const uint32_t blocks = rd(job), out = rd(job + 8) & 0xffff;
  const uint32_t turned = stream(blocks, 1), size = stream(blocks, 2), cells = stream(blocks, 3);
  const uint32_t others = stream(blocks, 4);
  uint32_t sprite = stream(blocks, 0);
  sprite_out o = {stream(blocks, out), stream(blocks, out + 3), stream(blocks, out + 4), stream(blocks, out + 1),
                  stream(blocks, out + 2)};
  uint64_t was[2] = {0};
  float turn[9];
  for (int any = 0; n; n--, sprite += SPRITE) {
    if (rd(sprite + 0x1c) & SPRITE_SHOWN) {
      uint64_t is[2];
      memcpy(is, RC32_H(turned), sizeof is);
      const int another = is[0] != was[0] || is[1] != was[1];
      if (!any || another) {  // (one turn for all of them, unless a sprite was written over it)
        turn_of(turn, rf(turned), rf(turned + 4), rf(turned + 8), rf(turned + 12));
        any = 1, was[0] = is[0], was[1] = is[1];
      }
      sprite_corners(&o, sprite, (int32_t)rd(size), cells, others, turn);
    } else {
      sprite_hidden(&o);
    }
    o.corners += 48, o.strengths += 16, o.ones += 16, o.first += 32, o.second += 32;
  }
}
// (job), ret 4
void RC_WFN(sprites_job)(rc_ctx *c);
void RC_FN(sprites_job)(rc_ctx *c) {
  const int m = mode();
  const uint32_t job = rd((uint32_t)c->r[4] + 4), n = m ? rd(job + 12) : 0;
  if (!n) {
    RC_WFN(sprites_job)(c);
    return;
  }
  if (m == W32_BOTH) {
    const uint32_t blocks = rd(job), out = rd(job + 8) & 0xffff;
    const block wrote[5] = {{stream(blocks, out), 12 * n}, {stream(blocks, out + 1), 8 * n},
                            {stream(blocks, out + 2), 8 * n}, {stream(blocks, out + 3), 4 * n},
                            {stream(blocks, out + 4), 4 * n}};
    float *kept = malloc(2 * 36 * 4 * (size_t)n), *native = kept ? kept + 36 * (size_t)n : 0;
    if (kept) {
      keep(kept, wrote, 5);
      enter();
      sprites_job(job, n);
      leave();
      keep(native, wrote, 5), put_back(kept, wrote, 5);
    }
    RC_WFN(sprites_job)(c);
    if (kept) w32_native_checked(&w32_native_glue, "a job of sprites", as_kept(native, wrote, 5));
    free(kept);
    return;
  }
  enter();
  sprites_job(job, n);
  leave();
  w32_guest_ret(c, 0, 4);
}

// --- the particles' steps -----------------------------------------------------------------------------------------
// An emitter, its kind, and the particles it has given off, each with its kind's numbers. The offsets:
enum {
  // a particle
  P_SIZE = 8,           // three: at the start, at a time between, at the end
  P_TURNING = 0x14,     // how fast it turns
  P_FIRST = 0x18,       // the picture it begins with
  P_LIFE = 0x1c,        // how long it lives
  P_COLOUR = 0x40,      // four
  P_AGE = 0x50,
  P_NOW = 0x54,         // the size
  P_ANGLE = 0x58,
  P_PICTURE = 0x5c,
  P_EMITTER = 0x7c,     // whose it is; 0: nobody's
  P_KIND = 0x80,
  // a kind
  K_COLOUR = 0x10,      // four of four: at the start, at two times between, at the end
  K_COLOUR_AT = 0x50,   // the two times, as parts of the life
  K_FLAGS = 0x68,
  K_SIZE_AT = 0x78,     // the time between
  K_RATE = 0x108,       // pictures a second
  K_PICTURES = 0x124,
  K_WAITS = 0x194,
  // an emitter
  E_FLAGS = 0x100,
  E_KIND = 0x164,
  E_COUNT = 0x168,
  E_STEP = 0x26c,       // how much time this frame is for it
};
#define ANY_ORDER 0x400u  // floats: an emitter

// A number of 0 to 99, from the generator that all of them share: 16 bits times a number, and what was carried
static inline int32_t chance(void) {
  const uint32_t at = RC_ADDR(particle_chance), was = rd(at);
  const uint32_t is = (was & 0xffff) * 30903u + (uint32_t)(int32_t)(int16_t)(was >> 16);
  w32_wr32(at, is);
  return (int32_t)is % 100;
}
#define HUNDREDTH 0.009999999776482582  // (0.01f)
// Toward 0, and the least for what doesn't fit: as cvttsd2si makes it, and as fistp does with 64 bits
static inline int32_t whole(double v) { return v > -2147483649.0 && v < 2147483648.0 ? (int32_t)v : INT32_MIN; }
static inline int64_t whole64(double v) { return v >= -0x1p63 && v < 0x1p63 ? (int64_t)v : INT64_MIN; }

// One of the game's functions for a particle or an emitter: its words on the guest's stack, taken back here
#define BACK 0xfffffff0u  // the return address of a call from native code (rc32_teb.c), where no code is
static inline void ask(rc_ctx *c, uint32_t fn, const uint32_t *a, int n) {
  const uint64_t esp = c->r[4];
  uint32_t sp = (uint32_t)esp;
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, BACK);
  c->r[4] = sp;
  leave();
  RC32_ICALL(c, fn);
  enter();
  if (__builtin_expect(c->ret_to != BACK, 0))
    rc_fail("the particles: a function returned to another address", c->ret_to);
  c->r[4] = esp;
}
static inline float under_one(double x) { return x == 0 ? 0 : (float)(1 / x); }
static inline float between(float a, float b, float t) { return (float)(((double)b - a) * t + a); }

// The particles of a list from one on: how old each is, its colour, size, turn and picture at that age, and where it
// has got to
static inline uint32_t particle_size(void) {
  const uint32_t line = rd(RC_ADDR(particle_line));
  return ((line + 0x87) & ~(line - 1)) + 0x10;
}
static void particles_step(rc_ctx *c, uint32_t list, uint32_t first, int32_t n) {
  const uint32_t each = particle_size();
  const int32_t alive = (int32_t)rd(list + 8);
  uint32_t p = rd(list + 0x14) + each * first + 0x10, kind = 0;
  float to_colour[3] = {0, 0, 0}, to_size[2] = {0, 0};  // one over how long each part of the life is
  int32_t seen = 0;
  for (int32_t i = 0; i < n && seen < alive; i++, p += each) {
    const uint32_t emitter = rd(p + P_EMITTER);
    if (!emitter) continue;
    seen++;
    if (!rd(emitter + E_COUNT)) continue;
    const float step = rf(emitter + E_STEP);
    if (step <= 0) continue;
    const float age = (float)((double)rf(p + P_AGE) / rf(p + P_LIFE));
    if (rd(p + P_KIND) != kind) {
      kind = rd(p + P_KIND);
      const double t0 = rf(kind + K_COLOUR_AT), t1 = rf(kind + K_COLOUR_AT + 4), size_at = rf(kind + K_SIZE_AT);
      to_colour[0] = under_one(t0), to_colour[1] = under_one(t1 - t0), to_colour[2] = under_one(1 - t1);
      to_size[0] = under_one(size_at), to_size[1] = under_one(1 - size_at);
    }
    const uint32_t flags = rd(emitter + E_FLAGS);
    if (!(flags & 0x80000) || (int32_t)rd(rd(emitter + E_KIND) + K_WAITS) > 0) {
      const float t0 = rf(kind + K_COLOUR_AT), t1 = rf(kind + K_COLOUR_AT + 4);
      uint32_t from = kind + K_COLOUR, size = p + P_SIZE;
      float t;
      if (t0 >= age) t = (float)((double)age * to_colour[0]);
      else if (t1 >= age) t = (float)(((double)age - t0) * to_colour[1]), from += 0x10;
      else t = (float)(((double)age - t1) * to_colour[2]), from += 0x20;
      for (uint32_t k = 0; k < 16; k += 4) wf(p + P_COLOUR + k, between(rf(from + k), rf(from + k + 0x10), t));
      const float size_at = rf(kind + K_SIZE_AT);
      if (size_at > age) t = (float)((double)age * to_size[0]);
      else t = (float)(((double)age - size_at) * to_size[1]), size += 4;
      wf(p + P_NOW, between(rf(size), rf(size + 4), t));
      // (as old as it is now, and then the step)
      if (flags & 0x100000) wf(p + P_ANGLE, (float)((double)rf(p + P_TURNING) * rf(p + P_AGE) + rf(p + P_ANGLE)));
      wf(p + P_ANGLE, (float)((double)rf(p + P_TURNING) * step + rf(p + P_ANGLE)));

      uint32_t pictures = rd(kind + K_PICTURES);
      const uint32_t how = rd(kind + K_FLAGS);
      if ((int32_t)pictures > 1) {
        if (how & 2) {  // one after another; from any of them
          if (rf(p + P_AGE) == 0 && how & 4) {
            const int32_t r = chance();
            pictures = rd(kind + K_PICTURES);
            wr(p + P_FIRST, (uint32_t)whole(r * HUNDREDTH * (int32_t)pictures));
          }
          const uint32_t at = (uint32_t)whole64((double)rf(kind + K_RATE) * rf(p + P_AGE)) + rd(p + P_FIRST);
          // (0x40000: the last one stays)
          wr(p + P_PICTURE, rd(kind + K_FLAGS) & 0x40000 && at >= pictures ? pictures - 1 : at % pictures);
        } else if (how & 1) {
          const uint32_t at = rd(p + P_FIRST);
          wr(p + P_PICTURE, at);
          if ((int32_t)at >= (int32_t)pictures) wr(p + P_PICTURE, 0);
        }
      }

      const uint32_t of = rd(p + P_EMITTER), moves = rd(of + E_FLAGS);
      if (moves & 0x200) {
        if (moves & 0x100000) {
          const uint32_t old = rd(p + P_AGE);
          if (rd(kind + K_FLAGS) & 0x100) ask(c, RC_ADDR(particle_shaped), (uint32_t[]){p, of, old}, 3);
          else ask(c, RC_ADDR(particle_moved), (uint32_t[]){p, old}, 2);
        }
        if (rd(kind + K_FLAGS) & 0x100)
          ask(c, RC_ADDR(particle_shaped), (uint32_t[]){p, rd(p + P_EMITTER), bits_of(step)}, 3);
        else ask(c, RC_ADDR(particle_moved), (uint32_t[]){p, bits_of(step)}, 2);
      }
    }
    const uint32_t how = rd(kind + K_FLAGS);
    if (!(how & 0x20000000)) wf(p + P_AGE, (float)((double)step + rf(p + P_AGE)));
    if (how & 0x10000000 && rf(p + P_LIFE) <= rf(p + P_AGE))  // it stays at the end
      wf(p + P_AGE, (float)(rf(p + P_LIFE) - 9.999999747378752e-06));
    if (how & 0x100000 && rf(p + P_LIFE) <= rf(p + P_AGE)) wf(p + P_AGE, 0);  // it begins again
  }
}
// (list, the first, how many), the caller cleans up
void RC_WFN(particles_step)(rc_ctx *c);
void RC_FN(particles_step)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], list = rd(sp + 4), first = rd(sp + 8);
  const int32_t n = (int32_t)rd(sp + 12);
  if (!m || n <= 0 || !rd(RC_ADDR(whole_by_sse))) {
    RC_WFN(particles_step)(c);
    return;
  }
  if (m == W32_BOTH) {
    // twice from the same memory: the particles it goes over, and the generator. (What it asks the game for changes
    // nothing else.)
    const uint32_t each = particle_size(), all = rd(list + 0x14) + each * first + 0x10;
    int32_t slots = 0;
    for (int32_t seen = 0; slots < n && seen < (int32_t)rd(list + 8); slots++)
      seen += rd(all + each * (uint32_t)slots + P_EMITTER) != 0;
    const block wrote[2] = {{RC_ADDR(particle_chance), 1}, {all, each / 4 * (uint32_t)slots}};
    float *kept = malloc(2 * 4 * ((size_t)wrote[1].floats + 1)), *native = kept ? kept + wrote[1].floats + 1 : 0;
    if (kept) {
      keep(kept, wrote, 2);
      enter();
      particles_step(c, list, first, n);
      leave();
      keep(native, wrote, 2), put_back(kept, wrote, 2);
    }
    RC_WFN(particles_step)(c);
    if (kept) w32_native_checked(&w32_native_glue, "the particles' step", as_kept(native, wrote, 2));
    free(kept);
    return;
  }
  enter();
  particles_step(c, list, first, n);
  leave();
  w32_guest_ret(c, 0, 0);
}

// How many particles an emitter gives off now: what its kind gives a second, and now and then a lot at once. And what a
// particle's step needs of it: how much time, what pulls it down, which of the eight forces are there, and the inverse
// of where it stands
enum {
  E_PARENT = 0x104,     // {..., +0x120 how many particles there are}
  E_AGE = 0x108,
  E_PART = 0x10c,       // of a particle, left over from the last time
  E_WEIGHT = 0x150,     // three
  E_NEW = 0x15c,        // how many to begin
  E_FORCE = 0x178,      // how strong; one each 0x20
  E_NEW_BY = 0x27c,     // three functions of the game's: how many there are to begin,
  E_SEEN_BY = 0x29c,    // what fades it,
  E_ENDED_BY = 0x328,   // and what is told when it has come to its end
  E_STANDS = 0x2c4,     // four rows of four
  E_SEEN = 0x308,
  E_LEFT = 0x30c,       // how much of it isn't faded
  E_ENDS = 0x324,
  E_SCALE = 0x330,
  E_MORE = 0x334,       // times as many
  E_SINCE = 0x34c,      // the last lot
  E_EVERY = 0x350,
  E_PACE = 0x374,
  E_FORCES = 0x380,     // how many, and which
  E_INVERSE = 0x3a4,
  E_KEPT = 0x3e4,
  E_SURPLUS = 0x3f4,
  EMITTER = 0x3f8,
  K_RATE_NEW = 0xcc,    // particles a second
  K_MOST = 0xe4,
  K_LOT = 0x104,
  K_PACE = 0x110,
  K_EVERY = 0x1e8,      // from, to
};
#define ENDED 0x400u    // among an emitter's flags
#define STILL 8u        // it gives off nothing more
static void emitter_inverse(uint32_t e) {
  float m[16];
  for (uint32_t k = 0; k < 16; k++) m[k] = rf(e + E_STANDS + 4 * k);
  const double m0 = m[0], m1 = m[1], m2 = m[2], m4 = m[4], m5 = m[5], m6 = m[6], m8 = m[8], m9 = m[9], m10 = m[10];
  const float a = (float)(m10 * m5 - m9 * m6), b = (float)-(m10 * m1 - m9 * m2), g = (float)(m6 * m1 - m2 * m5);
  const float d = (float)-(m4 * m10 - m6 * m8), f = (float)(m10 * m0 - m2 * m8), h = (float)-(m6 * m0 - m4 * m2);
  const float i = (float)(m4 * m9 - m5 * m8), j = (float)-(m9 * m0 - m1 * m8), l = (float)(m5 * m0 - m4 * m1);
  const float all = (float)(m0 * a + m4 * b + g * m8);
  float o[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  if (!(all == 0)) {
    const double by = (float)(1.0 / all), x = -m[12], y = -m[13], z = -m[14];
    o[0] = (float)(a * by), o[1] = (float)(b * by), o[2] = (float)(g * by);
    o[4] = (float)(d * by), o[5] = (float)(f * by), o[6] = (float)(h * by);
    o[8] = (float)(i * by), o[9] = (float)(j * by), o[10] = (float)(l * by);
    for (int k = 0; k < 3; k++) o[12 + k] = (float)(o[k] * x + o[4 + k] * y + o[8 + k] * z);
  }
  for (uint32_t k = 0; k < 16; k++) wf(e + E_INVERSE + 4 * k, o[k]);
}
// What a function of the game's answers with on the x87's stack
static inline double answered(rc_ctx *c) {
  const double v = ST(0);
  return rc87_pop(c), v;
}
static uint32_t emitter_new(uint32_t e, float time) {
  uint32_t kind = rd(e + E_KIND);
  const float surplus = (float)((double)rf(e + E_SURPLUS) * rf(kind + K_RATE_NEW));
  const float due = (float)(((double)surplus + rf(kind + K_RATE_NEW)) * time * rf(e + E_LEFT) * rf(e + E_MORE));
  uint32_t n = (uint32_t)whole(due);
  const float part = (float)(due - (double)(int32_t)n + rf(e + E_PART));
  wf(e + E_PART, part);
  if (part >= 1) n++, wf(e + E_PART, 0);
  if ((int32_t)rd(kind + K_LOT) > 0) {
    const int32_t r = chance();
    kind = rd(e + E_KIND);
    const double from = rf(kind + K_EVERY);
    const float every = (float)((rf(kind + K_EVERY + 4) - from) * (r * HUNDREDTH) + from), since = rf(e + E_SINCE);
    wf(e + E_EVERY, every);
    // (as many as have come due if there is a lot more than once in this time)
    const int often = every < time && every > 0;
    if (often || (since > every && every > 0)) {
      const double lot = often ? (double)since / every * (int32_t)rd(kind + K_LOT) : (float)(int32_t)rd(kind + K_LOT);
      const double room = (double)rf(kind + K_MOST) - (int32_t)rd(rd(e + E_PARENT) + 0x120);
      n += (uint32_t)whole((often ? room > lot : lot < room) ? lot : room);
      wf(e + E_SINCE, 0);
    }
  }
  wf(e + E_SINCE, (float)((double)time + rf(e + E_SINCE)));
  return rd(kind + K_FLAGS) & 0x40000000 && (int32_t)n > 1 ? 1 : n;
}
static void emitter_step(rc_ctx *c, uint32_t e, float time) {
  wf(e + E_STEP, 0);
  if (!(rd(e + E_FLAGS) & 2)) return;
  const uint32_t kind = rd(e + E_KIND), down = RC_ADDR(particles_weight);
  time = (float)((double)rf(kind + K_PACE) * rf(e + E_PACE) * time);
  wf(e + E_STEP, time);
  for (uint32_t k = 0; k < 12; k += 4) wf(e + E_WEIGHT + k, rf(down + k));
  for (uint32_t k = 0; k < 12; k += 4) wf(e + E_WEIGHT + k, (float)((double)rf(e + E_WEIGHT + k) * rf(e + E_SCALE)));
  if (!(rd(kind + K_FLAGS) & 0x80000000)) {
    const uint32_t by = rd(e + E_SEEN_BY);
    if (by) ask(c, by, &e, 1), wf(e + E_SEEN, (float)answered(c));
    if (rd(RC_ADDR(emitters_fade))) ask(c, RC_ADDR(emitter_faded), &e, 1);
  }
  uint32_t ended = rd(e + E_FLAGS) & ENDED ? rd(e + E_ENDED_BY) : 0;
  if (ended) ask(c, ended, &e, 1);
  const uint32_t flags = rd(e + E_FLAGS);
  if (flags & 1) {
    wr(e + E_NEW, 0), wf(e + E_STEP, 0);
    return;
  }
  if (rd(rd(e + E_KIND) + K_FLAGS) & 0x200 && !(flags & STILL))
    ask(c, RC_ADDR(emitter_shaped), (uint32_t[]){e, bits_of(time)}, 2);
  const float age = (float)((double)time + rf(e + E_AGE));
  wf(e + E_AGE, age);
  if (rf(e + E_ENDS) > 0 && rf(e + E_ENDS) <= age) {
    ended = rd(e + E_ENDED_BY);
    wr(e + E_FLAGS, rd(e + E_FLAGS) | ENDED);
    if (ended) ask(c, ended, &e, 1);
  }
  uint32_t n = 0;
  if (!(rd(e + E_FLAGS) & STILL)) {
    const uint32_t by = rd(e + E_NEW_BY);
    if (by) ask(c, by, (uint32_t[]){e, bits_of(time)}, 2), n = (uint32_t)c->r[0];
    else n = emitter_new(e, time);
    const int32_t most = whole((double)rf(rd(e + E_KIND) + K_MOST) * rf(e + E_LEFT));
    const uint32_t there = rd(rd(e + E_PARENT) + 0x120);
    if ((int32_t)(there + n) > most) n = (uint32_t)most - there;
  }
  uint32_t forces = 0;
  for (uint32_t k = 0; k < 8; k++)
    if (!(rf(e + E_FORCE + 0x20 * k) == 0)) wr(e + E_FORCES + 4 + 4 * forces++, k);
  wr(e + E_FORCES, forces);
  if (rd(rd(e + E_KIND) + K_FLAGS) & 0x20000) emitter_inverse(e);
  wr(e + E_KEPT, 0xffffffff);
  wr(e + E_NEW, (int32_t)n < 0 ? 0 : n);
}
// (emitter, how much time has gone by), the caller cleans up
void RC_WFN(emitter_step)(rc_ctx *c);
void RC_FN(emitter_step)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], e = rd(sp + 4);
  // (what another function of the game's does can't be done twice: the check leaves such an emitter to the game)
  if (!m || !rd(RC_ADDR(whole_by_sse)) ||
      (m == W32_BOTH && (rd(e + E_NEW_BY) || rd(e + E_SEEN_BY) || rd(e + E_ENDED_BY)))) {
    RC_WFN(emitter_step)(c);
    return;
  }
  const float time = rf(sp + 8);
  const block wrote[2] = {{RC_ADDR(particle_chance), 1}, {e, EMITTER / 4}};
  float before[1 + EMITTER / 4], native[1 + EMITTER / 4];
  if (m == W32_BOTH) keep(before, wrote, 2);
  enter();
  emitter_step(c, e, time);
  leave();
  if (m == W32_BOTH) {
    keep(native, wrote, 2), put_back(before, wrote, 2);
    RC_WFN(emitter_step)(c);
    w32_native_checked(&w32_native_glue, "an emitter's step", as_kept(native, wrote, 2));
    return;
  }
  w32_guest_ret(c, 0, 0);
}

// The emitters of an effect (list: {the pool, ...}; the pool's +0x124 the first, +0x12c the one the walk has come to;
// a link's +0 the next, +0x130 its emitter): those that begin are begun, and each that is there takes its step
enum { POOL_FIRST = 0x124, POOL_AT = 0x12c, LINK_EMITTER = 0x130, E_WAITS = 0x304 };
void RC_WFN(emitters_step)(rc_ctx *c);
void RC_FN(emitters_step)(rc_ctx *c) {
  const uint32_t sp = (uint32_t)c->r[4], list = rd(sp + 4);
  if (mode() != W32_NATIVE || !rd(RC_ADDR(whole_by_sse))) {  // (checked one by one)
    RC_WFN(emitters_step)(c);
    return;
  }
  const float time = rf(sp + 8);
  enter();
  uint32_t pool = rd(list);
  wr(pool + POOL_AT, rd(pool + POOL_FIRST));
  for (;;) {
    pool = rd(list);
    const uint32_t link = rd(pool + POOL_AT), e = link ? rd(link + LINK_EMITTER) : 0;
    if (!e) break;
    wr(pool + POOL_AT, rd(link));
    uint32_t flags = rd(e + E_FLAGS);
    if (!(flags & 2) || flags & 0x10000) continue;
    if (flags & 0x40000) wr(e + E_FLAGS, flags & ~0x40000u), ask(c, RC_ADDR(emitter_begun), &e, 1);
    flags = rd(e + E_FLAGS);
    if (flags & 0x40 && !(flags & 1)) {
      const float waits = (float)((double)rf(e + E_WAITS) - time);
      wf(e + E_WAITS, waits);
      if (waits > 0) continue;
      wr(e + E_FLAGS, flags & ~0x40u), ask(c, RC_ADDR(emitter_begun), &e, 1);
    }
    emitter_step(c, e, time);
  }
  leave();
  w32_guest_ret(c, 0, 0);
}

// --- two small ones -----------------------------------------------------------------------------------------------
// -1, 0 or 1, as the first byte that differs is less or more. (No memcmp: where there are few bytes, or they differ at
// once, its call takes longer than the game's own loop)
static inline uint32_t compared(const uint8_t *a, const uint8_t *b, uint32_t n) {
  for (; n >= 8; n -= 8, a += 8, b += 8) {
    uint64_t x, y;
    memcpy(&x, a, 8), memcpy(&y, b, 8);
    if (x != y) return __builtin_bswap64(x) < __builtin_bswap64(y) ? 0xffffffffu : 1;
  }
  if (n >= 4) {
    uint32_t x, y;
    memcpy(&x, a, 4), memcpy(&y, b, 4);
    if (x != y) return __builtin_bswap32(x) < __builtin_bswap32(y) ? 0xffffffffu : 1;
    n -= 4, a += 4, b += 4;
  }
  for (; n; n--, a++, b++)
    if (*a != *b) return *a < *b ? 0xffffffffu : 1;
  return 0;
}
// (bytes@edx, others@ecx, how many), the caller cleans up
void RC_WFN(bytes_compared)(rc_ctx *c);
void RC_FN(bytes_compared)(rc_ctx *c) {
  const int m = mode();
  const uint32_t n = rd((uint32_t)c->r[4] + 4);
  if (!m) {
    RC_WFN(bytes_compared)(c);
    return;
  }
  const uint32_t answer = compared(RC32_H((uint32_t)c->r[2]), RC32_H((uint32_t)c->r[1]), n);
  if (m == W32_BOTH) {
    RC_WFN(bytes_compared)(c);
    w32_native_checked(&w32_native_glue, "bytes compared", (uint32_t)c->r[0] == answer);
    return;
  }
  leave();
  w32_guest_ret(c, answer, 0);
}

// A group of steps (this@ecx; +0xc the first, +0x10 the end), each taken in turn: 1 if one of them goes on, 2 when all
// have ended. Each is a small block somewhere in the heap, as is what its class makes of it: they are fetched ahead.
// The check leaves the group to the game, as no step can be taken twice
void RC_WFN(steps_taken)(rc_ctx *c);
void RC_FN(steps_taken)(rc_ctx *c) {
  const uint32_t group = (uint32_t)c->r[1];
  if (mode() != W32_NATIVE) {
    RC_WFN(steps_taken)(c);
    return;
  }
  enter();
  uint32_t answer = 2;
  for (uint32_t at = rd(group + 0xc); at != rd(group + 0x10); at += 4) {
    const uint32_t step = rd(at);
    if (rd(group + 0x10) - at > 8) __builtin_prefetch(RC32_H(rd(at + 8)));
    c->r[1] = step;
    ask(c, rd(rd(step) + 4), 0, 0);
    if ((uint32_t)c->r[0] == 1) answer = 1;
  }
  leave();
  w32_guest_ret(c, answer, 0);
}
