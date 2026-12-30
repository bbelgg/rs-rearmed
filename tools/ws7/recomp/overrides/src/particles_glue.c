// Override module `particles`: the sums from an emitter to the corners of each small picture in the vertex buffer,
// native, on Linux (busy.h has the switch, RS_NATIVE_GLUE, as Learn & Play's is LP_NATIVE_GLUE). Learn & Play's are
// win-x86/shims/win32_glue.c. The Mac game's are the same steps with other sums: Learn & Play's are in double precision
// on the x87, these in single precision, in the order the Mac's compiler gave them.
//
// Each does the Mac game's sums in its order and gives its bits, but for which NaN a NaN is. The same reads and writes,
// and the same calls in their order. What is seldom (an animation ends, another takes its place) is found out before
// anything is written, and is the game's own then, all of it.
//
// check does a step twice from the same memory and compares; what calls methods that can't be called twice is the
// game's own then, and particles_test.c holds it.
//
// Memory order: the particles and what draws them are one thread's at a time, handed on by the tasks' own calls.
#include <math.h>

#include "busy_at.h"
#include "rc_ov.h"

static busy_part part = {"RS_NATIVE_GLUE", "particles and glue", -1};
static inline int mode(void) { return busy_mode(&part); }

// Toward 0, and the least for what doesn't fit, as the processor's own (cvttss2si) makes it
static inline int32_t whole(float v) { return v >= -0x1p31f && v < 0x1p31f ? (int32_t)v : INT32_MIN; }
static inline int64_t whole64(float v) { return v >= -0x1p63f && v < 0x1p63f ? (int64_t)v : INT64_MIN; }
// (the lesser and the greater, the second where one is no number: minss, maxss)
static inline float least(float a, float b) { return a < b ? a : b; }
static inline float most(float a, float b) { return a > b ? a : b; }

// --- a picture's four corners ---------------------------------------------------------------------------------------
// A sprite: {where it is, ..., its strength, its cell in the sheet, another's, what it is}. A sheet has 16 cells across
// and 8 down, and each cell has the part of it that isn't empty in a table: from and to across, from and to down. The
// corners go around that part's edges, turned as asked.
enum {
  SPRITE = 0x30,
  S_ANIMATION = 0x10,
  S_TIME = 0x20,      // since the last picture
  S_OVER = 0x24,      // how far it has gone over to the other; how strong the other is
  S_KIND = 0x28,      // the picture, the other's; four bits each: which way, signed; and:
  SPRITES = 0x800,
};
#define SPRITE_SHOWN 0x1000000u
#define SPRITE_BACK 0x2000000u     // it goes back from the other to the first
#define SPRITE_BETWEEN 0x4000000u  // it goes from its cell over to the other: the part of both together
#define SPRITE_MIRRORED 0x8000000u
#define ACROSS 0.0625f
#define DOWN 0.125f
typedef struct {
  uint64_t corners, strengths, ones;  // twelve floats, four, four
  uint64_t first, second;             // where in the sheet each corner is, in each of the two cells: eight floats each
} sprite_out;

// The turn that four numbers stand for, the first of them its real part
static inline void turn_of(float *m, float w, float x, float y, float z) {
  const float x2 = x + x, y2 = y + y, z2 = z + z;
  const float wx = w * x2, wy = w * y2, wz = w * z2, xx = x2 * x, xy = x * y2, xz = x * z2, yy = y2 * y, yz = y * z2;
  const float zz = z2 * z;
  m[0] = 1 - (yy + zz), m[1] = xy - wz, m[2] = xz + wy;
  m[3] = xy + wz, m[4] = 1 - (zz + xx), m[5] = yz - wx;
  m[6] = xz - wy, m[7] = yz + wx, m[8] = 1 - (yy + xx);
}
static inline void corner(uint64_t at, float x, float y) { wf(at, x), wf(at + 4, y); }
static inline void around(uint64_t at, float left, float right, float top, float bottom) {
  corner(at, left, top), corner(at + 8, right, top), corner(at + 16, right, bottom), corner(at + 24, left, bottom);
}
static inline void corners_of(const sprite_out *o, uint64_t sprite, int32_t size, uint64_t cells, uint64_t others,
                              const float m[9]) {
  const float at[3] = {rf(sprite), rf(sprite + 4), rf(sprite + 8)};
  uint32_t kind = r32(sprite + S_KIND);
  const int cell = (int8_t)kind, across = cell % 16, down = cell / 16;
  const uint64_t its = cells + 16 * (uint64_t)(int64_t)cell;
  float left = rf(its), right = rf(its + 4), top = rf(its + 8), bottom = rf(its + 12);
  const float floor = (float)(down + 1) * DOWN;
  if (kind & SPRITE_BETWEEN) {
    // each part measured from its own cell's edges; the wider of both, laid in each cell
    const int other = (int8_t)(kind >> 8), across2 = other % 16, down2 = other / 16;
    const uint64_t its2 = others + 16 * (uint64_t)(int64_t)other;
    const float l = (float)across * ACROSS, r = (float)(across + 1) * ACROSS, t = (float)down * DOWN;
    const float l2 = (float)across2 * ACROSS, r2 = (float)(across2 + 1) * ACROSS, t2 = (float)down2 * DOWN;
    const float b2 = (float)(down2 + 1) * DOWN;
    const float from = least(left - l, rf(its2) - l2), up = least(top - t, rf(its2 + 8) - t2);
    const float to = most(right - r, rf(its2 + 4) - r2), low = most(bottom - floor, rf(its2 + 12) - b2);
    left = l + from, right = r + to, top = t + up, bottom = floor + low;
    around(o->second, from + l2, to + r2, up + t2, low + b2);
  } else {
    around(o->second, left, right, top, bottom);
  }
  around(o->first, left, right, top, bottom);

  kind = r32(sprite + S_KIND);
  const float side = kind & SPRITE_MIRRORED ? -1.0f : 1.0f, wide = (float)size;
  const float high = (float)-(int32_t)((uint32_t)size >> 1), middle = ((float)across + 0.5f) * ACROSS;
  const float from = (left - middle) * side * wide, to = (right - middle) * side * wide;
  const float up = (top - floor) * high, low = (bottom - floor) * high;
  float p[12];
  for (int k = 0; k < 3; k++) {
    // (nothing deep: a product with 0, which is no number for a turn that has none)
    const float flat = m[3 * k] * 0.0f, l = m[3 * k + 1] * from + flat, r = m[3 * k + 1] * to + flat;
    const float t = m[3 * k + 2] * up, b = m[3 * k + 2] * low;
    p[k] = l + t + at[k], p[3 + k] = r + t + at[k], p[6 + k] = r + b + at[k], p[9 + k] = l + b + at[k];
  }
  memcpy(P(o->corners), p, sizeof p);
  const uint32_t strength = r32(sprite + S_OVER);
  for (uint64_t k = 0; k < 16; k += 4) w32(o->strengths + k, strength);
  corner(o->ones, 1, 1), corner(o->ones + 8, 0, 0);
}
static inline void sprite_hidden(const sprite_out *o) {  // (the ones stay as they were)
  memset(P(o->corners), 0, 48);
  memset(P(o->first), 0, 32), memset(P(o->second), 0, 32);
  memset(P(o->strengths), 0, 16);
}
// (sprite, corners, where in the sheet in the first cell, in the second, strengths, ones; size, the cells' parts, the
// others', on the stack; the turn: two floats each in xmm0 and xmm1)
void RC_FN(sprite_corners)(rc_ctx *c) {
  const int m = mode();
  if (m == BUSY_OWN) {
    BUSY_GAMES(sprite_corners, c);
    return;
  }
  const uint64_t sprite = c->r[7], sp = c->r[4];
  const sprite_out o = {c->r[6], c->r[8], c->r[9], c->r[2], c->r[1]};
  const int shown = !!(r32(sprite + S_KIND) & SPRITE_SHOWN);
  float q[4], turn[9];
  memcpy(q, &c->x[0], 8), memcpy(q + 2, &c->x[1], 8);
  if (shown) turn_of(turn, q[0], q[1], q[2], q[3]);
  const block wrote[5] = {{o.corners, 12}, {o.strengths, 4}, {o.ones, 4}, {o.first, 8}, {o.second, 8}};
  uint32_t before[36], native[36];
  busy_enter();
  if (m == BUSY_BOTH) blocks_keep(before, wrote, 5);
  if (shown) corners_of(&o, sprite, (int32_t)r32(sp + 8), r64(sp + 16), r64(sp + 24), turn);
  else sprite_hidden(&o);
  if (m == BUSY_BOTH) blocks_keep(native, wrote, 5), blocks_put_back(before, wrote, 5);
  busy_leave();
  if (m == BUSY_BOTH) {
    BUSY_GAMES(sprite_corners, c);
    busy_checked(&part, "a sprite's corners", blocks_same(native, wrote, 5));
    return;
  }
  ov_ret_void(c);
}

// A job: a list of sprites, and the vertex buffer's streams they are written to. {the blocks, ..., the first block to
// write, how many sprites}; a block is {where, from which byte on, ...}. Those read: the sprites, the turn that all
// have, the size, the cells' parts, the others'; those written: corners, one cell, the other, strengths, ones
enum { JOB_FIRST = 0xc, JOB_COUNT = 0x10, BLOCK = 0x18 };
static inline uint64_t stream(uint64_t blocks, uint32_t k) {
  return r64(blocks + BLOCK * k) + r32(blocks + BLOCK * k + 8);
}
static void sprites_of(uint64_t job, uint32_t n) {
  const uint64_t blocks = r64(job), turned = stream(blocks, 1), size = stream(blocks, 2), cells = stream(blocks, 3);
  const uint64_t others = stream(blocks, 4);
  const uint32_t out = r16(job + JOB_FIRST);
  uint64_t sprite = stream(blocks, 0);
  sprite_out o = {stream(blocks, out), stream(blocks, out + 3), stream(blocks, out + 4), stream(blocks, out + 1),
                  stream(blocks, out + 2)};
  float q[4], turn[9];
  memcpy(q, P(turned), sizeof q), turn_of(turn, q[0], q[1], q[2], q[3]);  // (one turn for all of them)
  for (; n; n--, sprite += SPRITE) {
    if (r32(sprite + S_KIND) & SPRITE_SHOWN) corners_of(&o, sprite, (int32_t)r32(size), cells, others, turn);
    else sprite_hidden(&o);
    o.corners += 48, o.strengths += 16, o.ones += 16, o.first += 32, o.second += 32;
  }
}
// (this, job)
void RC_FN(sprites_job)(rc_ctx *c) {
  const int m = mode();
  const uint64_t job = c->r[6];
  const uint32_t n = r32(job + JOB_COUNT);
  if (m == BUSY_OWN || !n) {
    BUSY_GAMES(sprites_job, c);
    return;
  }
  if (m == BUSY_NATIVE) {
    busy_enter();
    sprites_of(job, n);
    busy_leave();
    ov_ret_void(c);
    return;
  }
  const uint64_t blocks = r64(job);
  const uint32_t out = r16(job + JOB_FIRST);
  const block wrote[5] = {{stream(blocks, out), 12 * (size_t)n}, {stream(blocks, out + 1), 8 * (size_t)n},
                          {stream(blocks, out + 2), 8 * (size_t)n}, {stream(blocks, out + 3), 4 * (size_t)n},
                          {stream(blocks, out + 4), 4 * (size_t)n}};
  uint32_t *kept = malloc(2 * 36 * 4 * (size_t)n), *native = kept ? kept + 36 * (size_t)n : NULL;
  if (kept) {
    busy_enter();
    blocks_keep(kept, wrote, 5);
    sprites_of(job, n);
    blocks_keep(native, wrote, 5), blocks_put_back(kept, wrote, 5);
    busy_leave();
  }
  BUSY_GAMES(sprites_job, c);
  if (kept) busy_checked(&part, "a job of sprites", blocks_same(native, wrote, 5));
  free(kept);
}

// --- the sprites' steps ---------------------------------------------------------------------------------------------
// 0x800 sprites, of which few are shown, and as many records of what moves one. A sprite goes through the pictures of
// one animation, or of two at once while it goes over from the first to the second: there and back again, one picture
// each time so much time has gone by.
enum {
  A_READY = 8,         // (a pointer)
  A_PICTURES = 0x10,
  A_EACH = 0x14,       // how long a picture stays
  A_STATE = 0x58,      // 3: another is to take its place
  M_SHOWN = 0x24,      // a record, its first word the sprite
  M_ANIMATION = 0x30,  // the one the sprite goes over to
  M_NEXT = 0x38,       // one that is to come
  MOVED = 0x50,
};
static inline void pictures_step(uint64_t sprite, uint64_t animation, float time, int other) {
  uint32_t kind = r32(sprite + S_KIND);
  int32_t way = (int32_t)(kind << (other ? 8 : 12)) >> 28, at = (int8_t)(kind >> (other ? 8 : 0));
  const float each = rf(animation + A_EACH);
  float t = rf(sprite + S_TIME) + time;
  while (t > each) {
    const int32_t n = (int32_t)r32(animation + A_PICTURES);
    t = t - each;
    at += (int16_t)way;
    if (at < 0 || at >= n) {
      if (at > n) at = (int16_t)n;
      way = -way, at += (int16_t)(2 * way);
    }
  }
  if (other) kind = (kind & 0xff0f00ffu) | ((uint32_t)way & 0xf) << 20 | ((uint32_t)at & 0xff) << 8;
  else kind = (kind & 0xfff0ff00u) | ((uint32_t)way & 0xf) << 16 | ((uint32_t)at & 0xff);
  w32(sprite + S_KIND, kind);
  wf(sprite + S_TIME, t);
}
// How many of the sprites there are, by number; -1: one of them is for the game's own
static int sprites_there(uint64_t sprites, float time, uint16_t *there) {
  int n = 0;
  for (uint32_t k = 0; k < SPRITES; k++) {
    const uint64_t s = sprites + SPRITE * k;
    const uint32_t kind = r32(s + S_KIND);
    if (!(kind & SPRITE_SHOWN)) continue;
    const uint64_t animation = r64(s + S_ANIMATION);
    if (animation && (!r64(animation + A_READY) || r32(animation + A_STATE) == 3)) return -1;
    if (kind & SPRITE_BETWEEN && kind & SPRITE_BACK && rf(s + S_OVER) - time <= 0) return -1;
    there[n++] = (uint16_t)k;
  }
  return n;
}
static void sprites_go_on(uint64_t sprites, float time, const uint16_t *there, int n) {
  for (; n; n--) {
    const uint64_t s = sprites + SPRITE * (uint64_t)*there++, animation = r64(s + S_ANIMATION);
    if (animation) pictures_step(s, animation, time, 0);
    const uint32_t kind = r32(s + S_KIND);
    if (!(kind & SPRITE_BETWEEN)) continue;
    if (kind & SPRITE_BACK) {
      wf(s + S_OVER, rf(s + S_OVER) - time);
    } else {
      const float over = rf(s + S_OVER) + (time + time);
      wf(s + S_OVER, over >= 1 ? 1 : over);
      if (over >= 1) w32(s + S_KIND, kind & ~SPRITE_BETWEEN);
    }
  }
}
static int moved_there(uint64_t records, uint16_t *there) {
  int n = 0;
  for (uint32_t k = 0; k < SPRITES; k++) {
    const uint64_t r = records + MOVED * k;
    if (!r8(r + M_SHOWN)) continue;
    const uint64_t animation = r64(r + M_ANIMATION);
    if (r64(r + M_NEXT)) return -1;
    if (!animation) continue;
    if (!r64(animation + A_READY) || !r32(animation + A_STATE) || !(r32(r64(r) + S_KIND) & SPRITE_BETWEEN)) return -1;
    there[n++] = (uint16_t)k;
  }
  return n;
}
static void moved_go_on(uint64_t records, float time, const uint16_t *there, int n) {
  for (; n; n--) {
    const uint64_t r = records + MOVED * (uint64_t)*there++;
    pictures_step(r64(r), r64(r + M_ANIMATION), time, 1);
  }
}
// (all of them; how much time has gone by): 1, or 0 where it is for the game's own. The check's: what is to come, in
// kept
typedef struct { uint32_t *kept; block *wrote; int n; } steps_kept;
static int all_step(rc_ctx *c, int m, int moved, steps_kept *check) {
  const uint64_t all = c->r[7];
  const float time = rc_f32((uint32_t)c->x[0][0]);
  uint16_t there[SPRITES];
  if (m == BUSY_OWN) return 0;
  busy_enter();
  const int n = moved ? moved_there(all, there) : sprites_there(all, time, there);
  int done = n >= 0;
  if (done && m == BUSY_BOTH) {
    const size_t words = SPRITE / 4 * (size_t)n;
    check->n = n, check->kept = malloc(8 * words + 1), check->wrote = malloc(sizeof(block) * (size_t)n + 1);
    if ((done = check->kept && check->wrote)) {
      for (int k = 0; k < n; k++)
        check->wrote[k] =
            (block){moved ? r64(all + MOVED * (uint64_t)there[k]) : all + SPRITE * (uint64_t)there[k], SPRITE / 4};
      blocks_keep(check->kept, check->wrote, n);
      if (moved) moved_go_on(all, time, there, n);
      else sprites_go_on(all, time, there, n);
      blocks_keep(check->kept + words, check->wrote, n), blocks_put_back(check->kept, check->wrote, n);
    }
  } else if (done) {
    if (moved) moved_go_on(all, time, there, n);
    else sprites_go_on(all, time, there, n);
  }
  busy_leave();
  return done;
}
#define ALL_STEP(name, moved)                                                                               \
  void RC_FN(name)(rc_ctx *c) {                                                                             \
    const int m = mode();                                                                                   \
    steps_kept check = {NULL, NULL, 0};                                                                     \
    const int done = all_step(c, m, moved, &check);                                                         \
    if (done && m == BUSY_NATIVE) {                                                                         \
      ov_ret_void(c);                                                                                       \
      return;                                                                                               \
    }                                                                                                       \
    BUSY_GAMES(name, c);                                                                                    \
    if (done)                                                                                               \
      busy_checked(&part, "the sprites' steps",                                                             \
                   blocks_same(check.kept + SPRITE / 4 * (size_t)check.n, check.wrote, check.n));           \
    free(check.kept), free(check.wrote);                                                                    \
  }
ALL_STEP(sprites_step, 0)
ALL_STEP(sprites_moved_step, 1)

// --- the particles' steps -------------------------------------------------------------------------------------------
// An emitter, its kind, and the particles it has given off, each with its kind's numbers. The offsets:
enum {
  // a particle
  P_SIZE = 0x10,        // three: at the start, at a time between, at the end
  P_TURNING = 0x1c,     // how fast it turns
  P_FIRST = 0x20,       // the picture it begins with
  P_LIFE = 0x24,        // how long it lives
  P_AT = 0x28,          // where it is
  P_GOES = 0x38,        // where to
  P_COLOUR = 0x48,      // four
  P_AGE = 0x58,
  P_NOW = 0x5c,         // the size
  P_ANGLE = 0x60,
  P_PICTURE = 0x64,
  P_TREMBLES = 0x68,    // how far from its place it is drawn; 0: where it is
  P_EMITTER = 0x90,     // whose it is; 0: nobody's
  P_KIND = 0x98,
  // a kind
  K_COLOUR = 0x10,      // four of four: at the start, at two times between, at the end
  K_COLOUR_AT = 0x50,   // the two times, as parts of the life
  K_FLAGS = 0x68,
  K_SIZE_AT = 0x78,     // the time between
  K_WIDE = 0x88,        // and high
  K_TURNED = 0x98,      // in degrees
  K_TINT = 0xa8,        // four
  K_RATE_NEW = 0xcc,    // particles a second
  K_MOST = 0xe4,
  K_LOT = 0x104,
  K_RATE = 0x108,       // pictures a second
  K_PACE = 0x110,
  K_PICTURES = 0x130,
  K_SHEET = 0x140,      // for each picture PICTURE bytes: +0x108 left, top, right, bottom
  K_WAITS = 0x1cc,
  K_EVERY = 0x224,      // from, to
  K_AXES = 0x234,       // KEEPS_AXES: each particle keeps the axes that it had first
  PICTURE = 0x128,
  PICTURE_PART = 0x108,
  // a list of particles
  L_ALIVE = 8,
  L_PARTICLES = 0x20,
  // an emitter
  E_FLAGS = 0x100,
  E_PARENT = 0x108,     // {..., POOL_COUNT how many particles there are}
  E_AGE = 0x110,
  E_PART = 0x114,       // of a particle, left over from the last time
  E_WEIGHT = 0x158,     // three
  E_NEW = 0x164,        // how many to begin
  E_KIND = 0x170,
  E_COUNT = 0x178,
  E_FORCE = 0x18c,      // how strong; one each 0x20
  E_STEP = 0x280,       // how much time this frame is for it
  E_NEW_BY = 0x2a0,     // three functions of the game's: how many there are to begin,
  E_SEEN_BY = 0x2e0,    // what fades it,
  E_ENDED_BY = 0x398,   // and what is told when it has come to its end
  E_STANDS = 0x328,     // four rows of four
  E_WAITS = 0x368,
  E_SEEN = 0x36c,       // how far away it is seen from
  E_LEFT = 0x370,       // how much of it isn't faded
  E_FADED = 0x374,      // how much is; where that goes to; how fast
  E_FADES_TO = 0x378,
  E_FADES_BY = 0x37c,
  E_LOOK = 0x380,       // what it is drawn by
  E_ENDS = 0x390,
  E_SCALE = 0x3a8,
  E_MORE = 0x3ac,       // times as many
  E_SINCE = 0x3c4,      // the last lot
  E_EVERY = 0x3c8,
  E_TRACK = 0x3d8,
  E_PACE = 0x400,
  E_FORCES = 0x40c,     // how many, and which
  E_INVERSE = 0x430,
  E_KEPT = 0x470,
  E_SURPLUS = 0x48c,
  EMITTER = 0x490,
  // its particles' pool, and a list of emitters: the first, the one the walk has come to
  POOL_COUNT = 0x120,
  POOL_FIRST = 0x128,
  POOL_AT = 0x138,
  LINK_EMITTER = 0x138,
};
#define ENDED 0x400u    // among an emitter's flags
#define STILL 8u        // it gives off nothing more
#define KEEPS_AXES 0x20u
#define ALONG 0x4000000u  // (among a kind's flags: how its squares lie)

// A number of 0 to 99, from the generator that all of them share: 16 bits times a number, and what was carried
static inline int32_t chance(void) {
  const uint64_t at = RC_GA(particle_chance);
  const uint32_t was = r32(at), is = (was & 0xffff) * 30903u + (uint32_t)(int32_t)(int16_t)(was >> 16);
  w32(at, is);
  return (int32_t)is % 100;
}
#define HUNDREDTH 0.01f
static inline float under_one(float x) { return x == 0 ? 0 : 1 / x; }

// The particles of a list from one on: how old each is, its colour, size, turn and picture at that age, and where it
// has got to
static inline uint64_t particle_size(void) {
  const int32_t line = (int32_t)r32(RC_GA(particle_line));
  return (uint64_t)(((int64_t)(line - 1) + 0xa8) & -(int64_t)line) + 0x18;
}
static void particles_go_on(rc_ctx *c, uint64_t list, int32_t first, int32_t n) {
  const uint64_t each = particle_size();
  const int32_t alive = (int32_t)r32(list + L_ALIVE);
  uint64_t p = r64(list + L_PARTICLES) + each * (uint64_t)(int64_t)first + 0x18, kind = 0;
  float to_colour[3] = {0, 0, 0}, to_size[2] = {0, 0};  // one over how long each part of the life is
  int32_t seen = 0;
  for (int32_t i = 0; i < n && seen < alive; i++, p += each) {
    const uint64_t emitter = r64(p + P_EMITTER);
    if (!emitter) continue;
    seen++;
    if (!r64(emitter + E_COUNT)) continue;
    const float step = rf(emitter + E_STEP);
    if (step <= 0) continue;
    if (r64(p + P_KIND) != kind) {
      kind = r64(p + P_KIND);
      const float t0 = rf(kind + K_COLOUR_AT), t1 = rf(kind + K_COLOUR_AT + 4), size_at = rf(kind + K_SIZE_AT);
      to_colour[0] = under_one(t0), to_colour[1] = under_one(t1 - t0), to_colour[2] = under_one(1 - t1);
      to_size[0] = under_one(size_at), to_size[1] = under_one(1 - size_at);
    }
    const uint32_t flags = r32(emitter + E_FLAGS);
    if (!(flags & 0x80000) || (int32_t)r32(r64(emitter + E_KIND) + K_WAITS) > 0) {
      const float old = rf(p + P_AGE), age = old / rf(p + P_LIFE);
      const float t0 = rf(kind + K_COLOUR_AT), t1 = rf(kind + K_COLOUR_AT + 4), size_at = rf(kind + K_SIZE_AT);
      uint64_t from = kind + K_COLOUR, size = p + P_SIZE;
      float t, a[4], b[4];
      if (t0 >= age) t = age * to_colour[0];
      else if (t1 >= age) t = (age - t0) * to_colour[1], from += 0x10;
      else t = (age - t1) * to_colour[2], from += 0x20;
      memcpy(a, P(from), 16), memcpy(b, P(from + 0x10), 16);
      for (int k = 0; k < 4; k++) a[k] = t * (b[k] - a[k]) + a[k];
      memcpy(P(p + P_COLOUR), a, 16);
      if (size_at > age) t = age * to_size[0];
      else t = (age - size_at) * to_size[1], size += 4;
      wf(p + P_NOW, (rf(size + 4) - rf(size)) * t + rf(size));
      // (as old as it is now, and then the step)
      const float turning = rf(p + P_TURNING);
      float angle = rf(p + P_ANGLE);
      if (flags & 0x100000) angle = turning * old + angle;
      wf(p + P_ANGLE, turning * step + angle);

      const uint32_t pictures = r32(kind + K_PICTURES), how = r32(kind + K_FLAGS);
      if ((int32_t)pictures > 1) {
        if (how & 2) {  // one after another; from any of them
          uint32_t begins = r32(p + P_FIRST);
          if (how & 4 && old == 0) {
            begins = (uint32_t)whole((float)(int32_t)pictures * ((float)chance() * HUNDREDTH));
            w32(p + P_FIRST, begins);
          }
          const uint32_t at = (uint32_t)whole64(rf(kind + K_RATE) * old) + begins;
          // (0x40000: the last one stays)
          w32(p + P_PICTURE, how & 0x40000 && at >= pictures ? pictures - 1 : at % pictures);
        } else if (how & 1) {
          const uint32_t at = r32(p + P_FIRST);
          w32(p + P_PICTURE, (int32_t)at >= (int32_t)pictures ? 0 : at);
        }
      }
      if (flags & 0x200) {
        const uint64_t shaped = RC_GA(particle_shaped), moved = RC_GA(particle_moved);
        if (flags & 0x100000)
          call_f(c, how & 0x100 ? shaped : moved, FROM(particles_step), p, emitter, old);
        if (r32(kind + K_FLAGS) & 0x100) call_f(c, shaped, FROM(particles_step), p, r64(p + P_EMITTER), step);
        else call_f(c, moved, FROM(particles_step), p, emitter, step);
      }
    }
    const uint32_t how = r32(kind + K_FLAGS);
    if (!(how & 0x20000000)) wf(p + P_AGE, step + rf(p + P_AGE));
    if (how & 0x10000000 && rf(p + P_AGE) >= rf(p + P_LIFE))  // it stays at the end
      wf(p + P_AGE, rf(p + P_LIFE) + -1e-5f);
    if (how & 0x100000 && rf(p + P_AGE) >= rf(p + P_LIFE)) wf(p + P_AGE, 0);  // it begins again
  }
}
// (list, the first, how many)
void RC_FN(particles_step)(rc_ctx *c) {
  const int m = mode();
  const uint64_t list = c->r[7];
  const int32_t first = (int32_t)c->r[6], n = (int32_t)c->r[2];
  if (m == BUSY_OWN || n <= 0) {
    BUSY_GAMES(particles_step, c);
    return;
  }
  if (m == BUSY_NATIVE) {
    ENTER(c);
    particles_go_on(c, list, first, n);
    LEAVE(c);
    ov_ret_void(c);
    return;
  }
  // twice from the same memory: the particles it goes over, and the generator. (What it asks the game for changes
  // nothing else.)
  const uint64_t each = particle_size(), all = r64(list + L_PARTICLES) + each * (uint64_t)(int64_t)first + 0x18;
  int32_t slots = 0;
  for (int32_t seen = 0; slots < n && seen < (int32_t)r32(list + L_ALIVE); slots++)
    seen += r64(all + each * (uint64_t)slots + P_EMITTER) != 0;
  const size_t words = each / 4 * (size_t)slots;
  const block wrote[2] = {{RC_GA(particle_chance), 1}, {all, slots ? words - 6 : 0}};  // (0x18 before each)
  uint32_t *kept = malloc(8 * (words + 1)), *native = kept ? kept + words + 1 : NULL;
  const rc_ctx was = *c;
  if (kept) {
    ENTER(c);
    blocks_keep(kept, wrote, 2);
    particles_go_on(c, list, first, n);
    blocks_keep(native, wrote, 2), blocks_put_back(kept, wrote, 2);
    LEAVE(c);
    *c = was;
  }
  BUSY_GAMES(particles_step, c);
  if (kept) busy_checked(&part, "the particles' step", blocks_same(native, wrote, 2));
  free(kept);
}

// How many particles an emitter gives off now: what its kind gives a second, and now and then a lot at once. And what a
// particle's step needs of it: how much time, what pulls it down, which of the eight forces are there, and the inverse
// of where it stands
static void inverse_of(uint64_t e) {
  float m[16];
  memcpy(m, P(e + E_STANDS), sizeof m);
  const float a = m[5] * m[10] - m[9] * m[6], b = m[10] * m[1] - m[9] * m[2], g = m[6] * m[1] - m[5] * m[2];
  const float all = g * m[8] + (a * m[0] - m[4] * b);
  float o[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  if (!(all == 0)) {
    const float by = 1 / all, x = m[12], y = m[13], z = m[14];
    const float d = (m[10] * m[4] - m[6] * m[8]) * by, f = (m[6] * m[0] - m[2] * m[4]) * by;
    const float h = (m[9] * m[4] - m[5] * m[8]) * by, i = (m[9] * m[0] - m[1] * m[8]) * by;
    o[0] = a * by, o[1] = -b * by, o[2] = g * by;
    o[4] = -d, o[5] = (m[0] * m[10] - m[2] * m[8]) * by, o[6] = -f;
    o[8] = h, o[9] = -i, o[10] = by * (m[5] * m[0] - m[1] * m[4]);
    o[12] = (d * y - o[0] * x) - h * z;
    o[13] = i * z + (-x * o[1] - o[5] * y);
    o[14] = (f * y - o[2] * x) - o[10] * z;
  }
  memcpy(P(e + E_INVERSE), o, sizeof o);
}
// How much of it is left at the distance it is seen from: it goes there step by step
static void fades(uint64_t e) {
  const float seen = rf(e + E_SEEN), none = rf(RC_GA(emitter_fades_from)), all = rf(RC_GA(emitter_fades_to));
  float to;
  if (none >= seen) {
    to = none;
  } else if (seen >= all) {
    to = all;
  } else {
    const float at = (all - none) * (rf(RC_GA(emitter_fades_with)) * seen * seen) + none;
    to = at > all ? all : none > at ? none : at;
  }
  to = to - none;
  float is = rf(e + E_FADED), goes = rf(e + E_FADES_TO);
  if (goes > 1e-4f + to || -1e-4f + to > goes) {
    wf(e + E_FADES_BY, (to - is) * rf(RC_GA(emitter_fades_by)));
    wf(e + E_FADES_TO, to), goes = to;
  }
  if (goes > is) {
    is = is + rf(e + E_FADES_BY), wf(e + E_FADED, is);
    if (is > goes) wf(e + E_FADED, goes), is = goes;
  } else if (is > goes) {
    is = is + rf(e + E_FADES_BY) * 4.0f, wf(e + E_FADED, is);
    if (goes > is) wf(e + E_FADED, goes), is = goes;
  }
  wf(e + E_LEFT, 1 - is);
}
static uint32_t emitter_new(uint64_t e, uint64_t kind, float time) {
  const float rate = rf(kind + K_RATE_NEW);
  const float due = (rf(e + E_SURPLUS) * rate + rate) * time * rf(e + E_LEFT) * rf(e + E_MORE);
  uint32_t n = (uint32_t)whole(due);
  const float over = (due - (float)(int32_t)n) + rf(e + E_PART);
  wf(e + E_PART, over);
  if (over >= 1) n++, wf(e + E_PART, 0);
  float since = rf(e + E_SINCE);
  const int32_t lot = (int32_t)r32(kind + K_LOT);
  if (lot > 0) {
    const float from = rf(kind + K_EVERY),
        every = (rf(kind + K_EVERY + 4) - from) * ((float)chance() * HUNDREDTH) + from;
    wf(e + E_EVERY, every);
    // (as many as have come due if there is a lot more than once in this time)
    const int often = time > every && every > 0;
    if (often || (every > 0 && since > every)) {
      const float room = rf(kind + K_MOST) - (float)(int32_t)r32(r64(e + E_PARENT) + POOL_COUNT);
      n += (uint32_t)whole(least(often ? since / every * (float)lot : (float)lot, room));
      since = 0;
    }
  }
  wf(e + E_SINCE, time + since);
  return r32(kind + K_FLAGS) & 0x40000000 && (int32_t)n > 1 ? 1 : n;
}
static void emitter_goes_on(rc_ctx *c, uint64_t e, float time) {
  wf(e + E_STEP, 0);
  if (!(r32(e + E_FLAGS) & 2)) return;
  uint64_t kind = r64(e + E_KIND);
  const uint64_t down = RC_GA(particles_weight);
  time = rf(e + E_PACE) * rf(kind + K_PACE) * time;
  wf(e + E_STEP, time);
  const float scale = rf(e + E_SCALE);
  const float weight[3] = {rf(down) * scale, rf(down + 4) * scale, scale * rf(down + 8)};
  memcpy(P(e + E_WEIGHT), weight, sizeof weight);
  if (!(r32(kind + K_FLAGS) & 0x80000000u)) {
    const uint64_t by = r64(e + E_SEEN_BY);
    if (by) call(c, by, FROM(emitter_step), e, 0), w32(e + E_SEEN, (uint32_t)c->x[0][0]);
    if (r32(RC_GA(emitters_fade))) fades(e);
  }
  uint64_t ended = r32(e + E_FLAGS) & ENDED ? r64(e + E_ENDED_BY) : 0;
  if (ended) call(c, ended, FROM(emitter_step), e, 0);
  const uint32_t flags = r32(e + E_FLAGS);
  if (flags & 1) {
    wf(e + E_STEP, 0), w32(e + E_NEW, 0);
    return;
  }
  if (!(flags & STILL) && r32(r64(e + E_KIND) + K_FLAGS) & 0x200)
    call_f(c, RC_GA(emitter_shaped), FROM(emitter_step), e, 0, time);
  const float age = rf(e + E_AGE) + time, ends = rf(e + E_ENDS);
  wf(e + E_AGE, age);
  if (ends > 0 && age >= ends) {
    w32(e + E_FLAGS, r32(e + E_FLAGS) | ENDED);
    if ((ended = r64(e + E_ENDED_BY))) call(c, ended, FROM(emitter_step), e, 0);
  }
  uint32_t n = 0;
  if (!(r32(e + E_FLAGS) & STILL)) {
    const uint64_t by = r64(e + E_NEW_BY);
    if (by) {
      n = (uint32_t)call_f(c, by, FROM(emitter_step), e, 0, time);
      kind = r64(e + E_KIND);
    } else {
      kind = r64(e + E_KIND), n = emitter_new(e, kind, time);
    }
    const uint32_t there = r32(r64(e + E_PARENT) + POOL_COUNT);
    const int32_t top = whole(rf(e + E_LEFT) * rf(kind + K_MOST));
    if ((int32_t)(there + n) > top) n = (uint32_t)top - there;
  }
  uint32_t forces = 0;
  for (uint32_t k = 0; k < 8; k++)
    if (!(rf(e + E_FORCE + 0x20 * k) == 0)) w32(e + E_FORCES + 4 + 4 * forces++, k);
  w32(e + E_FORCES, forces);
  if (r32(r64(e + E_KIND) + K_FLAGS) & 0x20000) inverse_of(e);
  w32(e + E_KEPT, 0xffffffffu);
  w32(e + E_NEW, (int32_t)n < 0 ? 0 : n);
}
// (emitter; how much time has gone by)
void RC_FN(emitter_step)(rc_ctx *c) {
  const int m = mode();
  const uint64_t e = c->r[7];
  // (what another function of the game's does can't be done twice: the check leaves such an emitter to the game)
  if (m == BUSY_OWN || (m == BUSY_BOTH && (r64(e + E_NEW_BY) || r64(e + E_SEEN_BY) || r64(e + E_ENDED_BY)))) {
    BUSY_GAMES(emitter_step, c);
    return;
  }
  const float time = rc_f32((uint32_t)c->x[0][0]);
  if (m == BUSY_NATIVE) {
    ENTER(c);
    emitter_goes_on(c, e, time);
    LEAVE(c);
    ov_ret_void(c);
    return;
  }
  const block wrote[2] = {{RC_GA(particle_chance), 1}, {e, EMITTER / 4}};
  uint32_t before[1 + EMITTER / 4], native[1 + EMITTER / 4];
  const rc_ctx was = *c;
  ENTER(c);
  blocks_keep(before, wrote, 2);
  emitter_goes_on(c, e, time);
  blocks_keep(native, wrote, 2), blocks_put_back(before, wrote, 2);
  LEAVE(c);
  *c = was;
  BUSY_GAMES(emitter_step, c);
  busy_checked(&part, "an emitter's step", blocks_same(native, wrote, 2));
}

// The emitters of an effect (list: {the pool, ...}): those that begin are begun, and each that is there takes its step.
// (checked one by one)
void RC_FN(emitters_step)(rc_ctx *c) {
  const uint64_t list = c->r[7];
  if (mode() != BUSY_NATIVE) {
    BUSY_GAMES(emitters_step, c);
    return;
  }
  const float time = rc_f32((uint32_t)c->x[0][0]);
  ENTER(c);
  uint64_t pool = r64(list);
  w64(pool + POOL_AT, r64(pool + POOL_FIRST));
  for (;;) {
    pool = r64(list);
    const uint64_t link = r64(pool + POOL_AT), e = link ? r64(link + LINK_EMITTER) : 0;
    if (!e) break;
    w64(pool + POOL_AT, r64(link));
    uint32_t flags = r32(e + E_FLAGS);
    if ((flags & 0x10002) != 2) continue;
    if (flags & 0x40000) {
      w32(e + E_FLAGS, flags & ~0x40000u);
      call(c, RC_GA(emitter_begun), FROM(emitters_step), e, 0);
      flags = r32(e + E_FLAGS);
    }
    if ((flags & 0x41) == 0x40) {
      const float waits = rf(e + E_WAITS) - time;
      wf(e + E_WAITS, waits);
      if (waits > 0) continue;
      w32(e + E_FLAGS, flags & ~0x40u);
      call(c, RC_GA(emitter_begun), FROM(emitters_step), e, 0);
    }
    emitter_goes_on(c, e, time);
  }
  LEAVE(c);
  ov_ret_void(c);
}

// The tracks of an effect: what moves each of its emitters, then those of the effects in it, each with its own, and its
// own last. The game goes to each one's memory as it comes to it: here they are fetched ahead. The check leaves this to
// the game, as no track can be played twice
enum {
  F_CLASS = 0x148,  // {..., CLASS_PARTS how many effects are in it}
  F_POOL = 0x150,
  F_TRACK = 0x158,
  F_PARTS = 0x170,
  CLASS_PARTS = 0x1418,
};
static void tracks_of(rc_ctx *c, uint64_t effect, float time) {
  uint64_t pool = r64(effect + F_POOL), link = r64(pool + POOL_FIRST), e;
  w64(pool + POOL_AT, link);
  while (link && (e = r64(link + LINK_EMITTER))) {
    link = r64(link);
    if (link) __builtin_prefetch(P(link)), __builtin_prefetch(P(link + LINK_EMITTER));
    const uint64_t track = r64(e + E_TRACK);
    w64(pool + POOL_AT, link);
    if (!track) continue;
    call_f(c, RC_GA(emitter_track), FROM(effect_tracks), track, 0, time);
    pool = r64(effect + F_POOL), link = r64(pool + POOL_AT);
  }
  const int32_t parts = (int32_t)r32(r64(effect + F_CLASS) + CLASS_PARTS);
  for (int32_t k = 1; k < parts && k < 16; k++)
    __builtin_prefetch(P(r64(effect + F_PARTS + 8 * (uint64_t)k) + F_CLASS));
  for (int32_t k = 0; k < (int32_t)r32(r64(effect + F_CLASS) + CLASS_PARTS); k++)
    tracks_of(c, r64(effect + F_PARTS + 8 * (uint64_t)k), time);
  const uint64_t own = r64(effect + F_TRACK);
  if (own) call_f(c, RC_GA(effect_track), FROM(effect_tracks), own, 0, time);
}
// (effect; how much time has gone by)
void RC_FN(effect_tracks)(rc_ctx *c) {
  const uint64_t effect = c->r[7];
  if (mode() != BUSY_NATIVE) {
    BUSY_GAMES(effect_tracks, c);
    return;
  }
  const float time = rc_f32((uint32_t)c->x[0][0]);
  ENTER(c);
  tracks_of(c, effect, time);
  LEAVE(c);
  ov_ret_void(c);
}

// --- an emitter's particles as pictures -----------------------------------------------------------------------------
// Each particle is a flat square that lies across an axis, turned around it and as wide and high as its kind has it.
// Its four corners go to the vertex buffer's streams: where, where in the sheet, and the colour. A drawer has the axis
// and two more at right angles, how many squares and corners there are, and the box around all the particles.
enum {
  // what an emitter is drawn by
  LOOK_PLACE = 0x1a0,   // {..., PLACE_NUMBER the number of the place it is at}
  LOOK_TINT = 0x1c8,    // four
  LOOK_MORE = 0x1d8,    // the emitter's E_MORE
  PLACE_NUMBER = 0x4c,
  // a drawer
  D_PLACES = 8,         // {..., +8 what is nowhere, ..., a tree of places by number}
  D_SQUARES = 0x30,     // of 16 bits, as the next
  D_CORNERS = 0x32,
  D_BOX = 0x34,         // the least three, the most three
  D_WIDE = 0x4c,        // three axes of three: along its width, along its height, and the one it is turned around
  D_HIGH = 0x58,
  D_AXIS = 0x64,
  DRAWER = 0x70,
  D_GROWS = 0x28,       // two of its class's functions: a point into the box,
  D_TURNS = 0x40,       // and the three axes
};
#define SQUARE_PART 0.707f
#define DEGREE 0x1.1df46ap-6f  // (particles_drawn's own: pi / 180)

// The turn around an axis by an angle
static inline void turn_around(float *m, float angle, float x, float y, float z) {
  static float (*volatile const sine)(float) = sinf, (*volatile const cosine)(float) = cosf;
  const float s = sine(angle), c = cosine(angle), t = 1 - c;
  const float xy = x * y * t, xz = x * z * t, yz = y * z * t, sx = x * s, sy = y * s, sz = z * s;
  m[0] = x * x * t + c, m[1] = sz + xy, m[2] = xz - sy;
  m[3] = xy - sz, m[4] = y * y * t + c, m[5] = sx + yz;
  m[6] = sy + xz, m[7] = yz - sx, m[8] = z * z * t + c;
}
// One long: the root out of the game's table, from the number's exponent and its first seven bits
static inline void one_long(float *v) {
  const uint32_t bits = rc_u32f(v[2] * v[2] + (v[1] * v[1] + v[0] * v[0]));
  float by = 0;
  if (bits) {
    const uint32_t e = (bits >> 7 & 0x1ff0000) + 0xff810000u, m = (e << 7 & 0x800000) | (bits & 0x7f0000);
    const uint32_t root = ((e << 6 & 0xff800000u) + 0x3f800000u) |
        r32(r64(RC_GA(root_table)) + 4 * (uint64_t)(m >> 16));
    by = 1 / rc_f32(root);
  }
  for (int k = 0; k < 3; k++) v[k] = v[k] * by;
}
static inline void turned(float *to, const float *m, const float *v) {  // (the zero: -0 and 0 make 0)
  for (int k = 0; k < 9; k += 3) *to++ = m[k + 2] * v[2] + (m[k + 1] * v[1] + (m[k] * v[0] + 0.0f));
}
static inline void three(float *to, uint64_t at) { memcpy(to, P(at), 12); }
static inline void put_three(uint64_t at, const float *v) { memcpy(P(at), v, 12); }

// The place with a number: a tree of {..., less, more, its number, the place}
enum { T_ROOT = 0x80, T_LESS = 0x10, T_MORE = 0x18, T_NUMBER = 0x20, T_PLACE = 0x28 };
static inline uint64_t place_of(uint64_t places, uint32_t no) {
  uint64_t best = 0;
  for (uint64_t n = r64(places + T_ROOT); n;)
    if (r32(n + T_NUMBER) < no) n = r64(n + T_MORE);
    else best = n, n = r64(n + T_LESS);
  return best && r32(best + T_NUMBER) <= no ? r64(best + T_PLACE) : r64(places + 8);
}
static void squares_of(rc_ctx *c, uint64_t e, uint64_t d, uint64_t places, uint64_t in_sheet, uint64_t colours) {
  const uint64_t kind = r64(e + E_KIND), look = r64(e + E_LOOK), pool = r64(e + E_PARENT), sheet = r64(kind + K_SHEET);
  const float wide = rf(kind + K_WIDE), high = rf(kind + K_WIDE + 4), turn = rf(kind + K_TURNED) * DEGREE;
  const int along = !!(r32(kind + K_FLAGS) & ALONG);
  float tint[4], sheet_part[4] = {0, 0, 0, 0};
  for (uint64_t k = 0; k < 4; k++) tint[k] = rf(kind + K_TINT + 4 * k) * rf(look + LOOK_TINT + 4 * k);
  wf(e + E_MORE, rf(look + LOOK_MORE));
  w16(d + D_CORNERS, 0);
  uint64_t p = r64(pool + POOL_FIRST);
  uint32_t corners = 0, squares = r16(d + D_SQUARES);
  for (uint64_t next; p; p = next) {
    next = r64(p);
    if (next) __builtin_prefetch(P(next + 0x20)), __builtin_prefetch(P(next + 0x60));
    const uint64_t picture = sheet + PICTURE * (uint64_t)(int64_t)(int32_t)r32(p + P_PICTURE);
    if (picture) memcpy(sheet_part, P(picture + PICTURE_PART), 16);
    float colour[4], at[3], m[9], w[3], h[3], axis[3];
    for (uint64_t k = 0; k < 4; k++) colour[k] = rf(p + P_COLOUR + 4 * k) * tint[k];
    three(at, p + P_AT);
    if (along) {  // the axis from the place it is at, the height across that and the way the particle goes
      const uint64_t place = place_of(r64(d + D_PLACES), r32(r64(look + LOOK_PLACE) + PLACE_NUMBER)) + 0xb0;
      const float a[3] = {rf(place), rf(place + 12), rf(place + 24)};
      float goes[3];
      three(goes, p + P_GOES), one_long(goes);
      const float across[3] = {goes[1] * a[2] - goes[2] * a[1], goes[2] * a[0] - a[2] * goes[0],
                               goes[0] * a[1] - goes[1] * a[0]};
      put_three(d + D_WIDE, goes), put_three(d + D_HIGH, across), put_three(d + D_AXIS, a);
    }
    three(axis, d + D_AXIS), three(w, d + D_WIDE), three(h, d + D_HIGH);
    turn_around(m, rf(p + P_ANGLE) + turn, axis[0], axis[1], axis[2]);
    float across[3], up[3];
    turned(across, m, h), turned(up, m, w);
    const float half = rf(p + P_NOW) * 0.5f, by_width = wide * half, by_height = half * high;
    for (int k = 0; k < 3; k++) across[k] = across[k] * by_width, up[k] = up[k] * by_height;
    const float trembles = rf(p + P_TREMBLES);
    if (!(trembles == 0)) {  // to one of the four sides
      busy_leave();
      const int32_t side = ((int32_t (*)(void))P(r64(RC_GA(import_rand))))() % 4;
      busy_enter();
      const float *to = side <= 1 ? across : up;
      float off[3] = {to[0], to[1], to[2]};
      if (side != 0 && side != 2) off[0] = -off[0], off[1] = -off[1], off[2] = -off[2];
      one_long(off);
      for (int k = 0; k < 3; k++) at[k] = off[k] * trembles + at[k];
    }
    float corner_at[4][3];
    for (int k = 0; k < 3; k++) {
      const float u = across[k], v = up[k];
      corner_at[0][k] = (v - u) * SQUARE_PART + at[k], corner_at[1][k] = (-v - u) * SQUARE_PART + at[k];
      corner_at[2][k] = (v + u) * SQUARE_PART + at[k], corner_at[3][k] = (u - v) * SQUARE_PART + at[k];
    }
    for (uint32_t k = 0; k < 4; k++, corners = (uint16_t)(corners + 1)) {
      put_three(places + 12 * (uint64_t)corners, corner_at[k]);
      corner(in_sheet + 8 * (uint64_t)corners, sheet_part[k & 2], sheet_part[k & 1 ? 3 : 1]);
      memcpy(P(colours + 16 * (uint64_t)corners), colour, 16);
    }
    w16(d + D_CORNERS, corners), w16(d + D_SQUARES, ++squares);
    box_grows(P(d + D_BOX), at);  // (drawer_grows)
  }
  w64(pool + POOL_AT, 0);
}
// (drawer, emitter, places, places in the sheet, colours)
void RC_FN(particles_drawn)(rc_ctx *c) {
  const int m = mode();
  const uint64_t d = c->r[7], e = c->r[6], places = c->r[2], in_sheet = c->r[1], colours = c->r[8];
  const uint64_t class = r64(d), pool = r64(e + E_PARENT);
  int fits = m != BUSY_OWN && !(r32(r64(e + E_KIND) + K_AXES) & KEEPS_AXES) &&
             r64(class + D_GROWS) == RC_GA(drawer_grows) && r64(class + D_TURNS) == RC_GA(drawer_turns);
  size_t n = 0;
  if (fits && m == BUSY_BOTH)  // (what trembles asks for a number of chance, which can't be done twice)
    for (uint64_t p = r64(pool + POOL_FIRST); p; p = r64(p), n++) fits &= rf(p + P_TREMBLES) == 0;
  if (!fits || n > 0x4000) {
    BUSY_GAMES(particles_drawn, c);
    return;
  }
  if (m == BUSY_NATIVE) {
    busy_enter();
    squares_of(c, e, d, places, in_sheet, colours);
    busy_leave();
    ov_ret_void(c);
    return;
  }
  const block wrote[6] = {{places, 12 * n}, {in_sheet, 8 * n}, {colours, 16 * n}, {d, DRAWER / 4}, {pool + POOL_AT, 2},
                          {e + E_MORE, 1}};
  const size_t all = 36 * n + DRAWER / 4 + 3;
  uint32_t *kept = malloc(2 * 4 * all), *native = kept ? kept + all : NULL;
  if (kept) {
    busy_enter();
    blocks_keep(kept, wrote, 6);
    squares_of(c, e, d, places, in_sheet, colours);
    blocks_keep(native, wrote, 6), blocks_put_back(kept, wrote, 6);
    busy_leave();
  }
  BUSY_GAMES(particles_drawn, c);
  if (kept) busy_checked(&part, "an emitter's pictures", blocks_same(native, wrote, 6));
  free(kept);
}

// --- a group of steps -----------------------------------------------------------------------------------------------
// Each taken in turn: 1 if one of them goes on, 2 when all have ended. Each is a small block somewhere in the heap, as
// is what its class makes of it: they are fetched ahead. The check leaves the group to the game, as no step can be
// taken twice
enum { GROUP_FIRST = 0x18, GROUP_END = 0x20, STEP_TAKE = 0x10 };
void RC_FN(steps_taken)(rc_ctx *c) {
  const uint64_t group = c->r[7];
  if (mode() != BUSY_NATIVE) {
    BUSY_GAMES(steps_taken, c);
    return;
  }
  ENTER(c);
  uint32_t answer = 2;
  for (uint64_t at = r64(group + GROUP_FIRST), end; at != (end = r64(group + GROUP_END)); at += 8) {
    const uint64_t step = r64(at);
    if (end - at > 16) __builtin_prefetch(P(r64(at + 16)));
    if ((uint32_t)call(c, r64(r64(step) + STEP_TAKE), FROM(steps_taken), step, 0) == 1) answer = 1;
  }
  LEAVE(c);
  ov_ret_u32(c, answer);
}
