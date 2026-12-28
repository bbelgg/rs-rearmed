// The particles, from an emitter to the corners of its pictures, and the sprites, native
// (overrides/src/particles_glue.c), held to the game's own machine code: busy_test.h says how, on x86-64 and on arm64.
// Every case is made up of numbers in one stretch of memory: the whole of it is to come out the same, to the last bit
// but for which NaN a NaN is. What is made up on the way (a method, a function that an emitter has been given) is the
// test's own and writes down who was called, in what order and with what.
//
// x86-64's alone, as arm64's test has no code of the game's to go on in: particles that something pulls at or that go
// along a path, animations that end, tracks, and pictures that are turned (the C library's sines there may differ in
// the last bit from arm64's).
#include <math.h>

#include "busy_at.h"
#include "busy_test.h"

#define NATIVE(name) void RC_FN(name)(rc_ctx *c)
NATIVE(sprite_corners); NATIVE(sprites_job); NATIVE(sprites_step); NATIVE(sprites_moved_step); NATIVE(particles_step);
NATIVE(emitter_step); NATIVE(emitters_step); NATIVE(particles_drawn); NATIVE(effect_tracks); NATIVE(steps_taken);
#define COUNT(a) (sizeof(a) / sizeof *(a))
#define X86 (busy_file == NULL || !busy_reading)

enum { ROOM = 0x50000, SMALL = 0x10000 };
static uint8_t memory_[ROOM] __attribute__((aligned(256))), before[ROOM], after[ROOM];
#define M G(memory_)
static uint32_t below(uint32_t n) { return (uint32_t)busy_rnd(n); }
static uint32_t rnd(void) { return (uint32_t)(busy_rnd(0) >> 13); }
static float part(void) { return (float)below(1 << 24) / (1 << 24); }
static float some(float most) { return most * (2 * part() - 1); }
// (3: none that signals. For arm64 clang makes one instruction of two comparisons, and such a NaN goes another way
// there. No sum gives one)
static uint32_t odd_float(int kind) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0x7f800001, 0xffa00003, 0, 0x80000000,
                                 1, 0x80012345, 0x7f7fffff, 0x7fd55555, 0x4f000000, 0xcf000001, 0x5f000000};
  const uint32_t v = kind == 1 ? 0x7fc00000 : odd[below(COUNT(odd))];
  return kind == 3 && (v & 0x7fffffff) > 0x7f800000 ? v | 0x400000 : v;
}
static void fill(uint64_t at, uint32_t words, int odd) {
  for (uint32_t k = 0; k < words; k++) w32(at + 4 * k, odd && !below(6) ? odd_float(odd) : rc_u32f(some(4)));
}
static uint32_t pick(const uint32_t *flags, int n) {  // each of them or not
  uint32_t v = 0;
  for (int k = 0; k < n; k++) v |= below(2) ? flags[k] : 0;
  return v;
}
#define PICK(...) pick((const uint32_t[]){__VA_ARGS__}, (int)COUNT(((const uint32_t[]){__VA_ARGS__})))

static uint64_t told[1 << 10], kept[1 << 10];
static uint32_t tolds, kepts;
static uint64_t told_in_all;
static void tell(uint64_t x) {
  if (tolds < COUNT(told)) told[tolds++] = x;
  told_in_all++;
}

// A case: the game's own, then the native one from the same memory. `answers` are the blocks of it with no address in
// them, for arm64; without any the case is x86-64's alone
static uint64_t out[4], out_native[4];
static int answer_counts;
static void both(const char *what, int no, uint64_t address, rc_fn native, const uint64_t *ints, int ni,
                 const uint64_t *fl, int nf, size_t room, const block *answers, int n) {
  const uint64_t chance = RC_GA(particle_chance);
  const uint32_t chance_was = r32(chance), seed = rnd();
  if (!X86 && !answers) return;
  uint32_t chance_is = 0;
  memcpy(before, memory_, room);
  tolds = 0, srand(seed);
  if (busy_game(address, ints, ni, fl, nf, out)) {
    memcpy(after, memory_, room), memcpy(memory_, before, room);
    memcpy(kept, told, sizeof kept), kepts = tolds, chance_is = r32(chance);
  }
  w32(chance, chance_was), tolds = 0, srand(seed);
  busy_native(native, ints, ni, fl, nf, out_native);
  if (X86) {
    size_t at = 0;
    const float *x = (const float *)after, *y = (const float *)memory_;
    while (at < room / 4 && same_bits_or_nan(x + at, y + at, 1)) at++;
    BUSY_CHECK(at == room / 4, "%s, case %d: at 0x%zx %08x (%g), not %08x (%g); before %08x", what, no, 4 * at,
               at < room / 4 ? rc_u32f(y[at]) : 0, at < room / 4 ? y[at] : 0, at < room / 4 ? rc_u32f(x[at]) : 0,
               at < room / 4 ? x[at] : 0, at < room / 4 ? ((const uint32_t *)before)[at] : 0);
    BUSY_CHECK(tolds == kepts && !memcmp(told, kept, 8 * tolds), "%s, case %d: another was called", what, no);
    BUSY_CHECK(r32(chance) == chance_is, "%s, case %d: the numbers of chance", what, no);
  }
  for (int k = 0; k < n; k++) {
    static float y[ROOM / 4];
    memcpy(y, after + (answers[k].at - M), 4 * answers[k].words);
    busy_answer(y, 4 * answers[k].words);
    size_t at = 0;
    while (at < answers[k].words && same_bits_or_nan(y + at, (float *)P(answers[k].at) + at, 1)) at++;
    BUSY_CHECK(at == answers[k].words, "%s, case %d: answer %d, at 0x%zx %08x, not %08x", what, no, k, 4 * at,
               at < answers[k].words ? r32(answers[k].at + 4 * at) : 0, at < answers[k].words ? rc_u32f(y[at]) : 0);
  }
  if (n && answer_counts) {
    uint64_t y = out[0] & 0xffffffff;
    busy_answer(&y, 8);
    BUSY_CHECK((uint32_t)y == (uint32_t)out_native[0], "%s, case %d: %u, not %u", what, no, (uint32_t)out_native[0],
               (uint32_t)y);
  }
}
#define BOTH(what, name, ints, fl, room, answers, n) \
  both(what, no, RC_ADDR(name), RC_FN(name), ints, (int)COUNT(ints), fl, (int)COUNT(fl), room, answers, n)
#define TIME(t) (const uint64_t[]){rc_u32f(t)}

// --- a sprite's corners ---
static void a_turn(float *t) {
  const float half = some(3.14159f), s = sinf(half), axis = some(1), other = sqrtf(1 - axis * axis);
  t[0] = cosf(half), t[1] = s * axis, t[2] = s * other, t[3] = below(2) ? 0 : s * part();
  for (int k = 0; k < 4; k++) t[k] = roundf(t[k] * 4096) / 4096;  // (arm64's sines may be others in the last bit)
}
static void cell_parts(uint64_t cells) {
  for (int k = -128; k < 128; k++) {  // a cell's part: somewhat less than all of it
    const float w = (float)(k % 16) / 16.0f, h = (float)(k / 16) / 8.0f;
    float v[4];
    v[0] = w + 0.03f * part(), v[1] = w + 0.0625f - 0.03f * part(), v[2] = h + 0.06f * part();
    v[3] = h + 0.125f - 0.06f * part();
    memcpy(P(cells + 16 * (uint64_t)(int64_t)k), v, 16);
  }
}
static void a_sprite(uint64_t s) {
  fill(s, 12, 0);
  for (uint64_t k = 0; k < 12; k += 4) wf(s + k, some(1000));
  wf(s + 0x24, part()),
      w32(s + 0x28, BOTH_OF(BOTH_OF(rnd() & 0xffffff, |, (below(8) ? 1u : 0u) << 24), |, below(128) << 25));
  if (below(4)) w32(s + 0x28, r32(s + 0x28) & ~0x8080u);
}
static void sprite(int no) {
  const uint64_t s = M + 0x40, cells = M + 0x1800, others = M + 0x2800;
  const int odd = !busy_timing && !below(4) ? 2 : 0;
  uint64_t at[5];
  float turn[4];
  fill(M, 0x400 / 4, 0), cell_parts(cells), cell_parts(others);
  for (uint32_t k = 0; k < 5; k++) at[k] = M + 0x100 + 0x40 * k;
  a_sprite(s), a_turn(turn);
  if (odd) {
    const uint32_t which = below(8);
    if (which & 1) for (int k = 0; k < 2; k++) w32((s + (uint32_t[]){0, 4, 8, 0x24}[below(4)]), odd_float(odd));
    if (which & 2) fill(cells - 0x800, 0x400, odd), fill(others - 0x800, 0x400, odd);
    if (which & 4) w32(G(turn + below(4)), odd_float(odd));
  }
  const uint32_t size = below(4) ? 1 + below(512) : rnd();
  uint64_t fl[2];
  memcpy(fl, turn, 16);
  const uint64_t a[9] = {s, at[0], at[1], at[2], at[3], at[4], size, cells, others};
  BOTH("a sprite's corners", sprite_corners, a, fl, SMALL, (&(block){M + 0x100, 0x50}), 1);
}
static void job(int no) {
  enum { MANY = 20 };
  const uint64_t j = M, blocks = M + 0x40, sprites = M + 0x400, turn = M + 0x200, size = M + 0x240;
  const uint32_t n = below(8) ? below(MANY + 1) : 0, first = 5 + below(4);  // (blocks of others' may be between)
  static const uint8_t each[5] = {48, 32, 32, 16, 16};
  uint64_t to = M + 0x4000;
  fill(M, 0x8000 / 4, 0), cell_parts(M + 0x1800), cell_parts(M + 0x2800);
  w64(j, blocks), w32(j + 8, rnd()), w32(j + 0xc, first | rnd() << 16), w32(j + 0x10, n);
  const uint64_t in[5] = {sprites, turn, size, M + 0x1800, M + 0x2800};
  for (uint32_t k = 0; k < 5; k++) {
    const uint32_t from = 4 * below(0x40);
    w64(blocks + 0x18 * k, in[k] - from), w32(blocks + 0x18 * k + 8, from);
    w64(blocks + 0x18 * (first + k), to - from), w32(blocks + 0x18 * (first + k) + 8, from), to += each[k] * MANY;
  }
  for (uint32_t k = 0; k < MANY; k++) a_sprite(sprites + 0x30 * k);
  float t[4];
  a_turn(t), memcpy(P(turn), t, 16);
  if (!busy_timing && !below(6))
    w32(turn + 4 * below(4), odd_float(2)), w32(sprites + 0x30 * below(MANY) + 4, odd_float(2));
  w32(size, below(4) ? 1 + below(512) : rnd());
  const uint64_t a[2] = {rnd(), j};
  // (one with nothing to do is the game's own)
  BOTH("a job of sprites", sprites_job, a, TIME(0), SMALL, n ? (&(block){M + 0x4000, 36 * MANY}) : NULL, n != 0);
}

// --- the sprites' steps ---
static void many_sprites(int no, int plain) {
  enum { ANIMATIONS = 6, ALL = 0x800 };
  const uint64_t sprites = M + 0x10000, records = M + 0x28000, owners = M + 0x1000;
  const uint32_t n = below(8) ? below(60) : 0;
  memset(memory_, 0, ROOM);
  for (uint32_t k = 0; k < ANIMATIONS; k++) {
    const uint64_t a = M + 0x100 * k;
    w64(a + 8, plain || below(30) ? 1 + below(3) : 0), w32(a + 0x10, below(8) ? 1 + below(16) : below(3));
    // (3 would have another looked for by its name)
    wf(a + 0x14, 0.005f + 0.05f * part()), w32(a + 0x58, plain ? 1 : below(3));
  }
  for (uint32_t k = 0; k < n; k++) {
    const uint64_t s = sprites + 0x30 * below(ALL), r = records + 0x50 * below(ALL), owner = owners + 0x80 * k;
    wf(s + 0x20, 0.05f * part()), wf(s + 0x24, part()), w64(s + 0x18, owner);
    w64(s + 0x10, below(8) ? M + 0x100 * below(ANIMATIONS) : 0);
    w32(s + 0x28, BOTH_OF(BOTH_OF(below(16), |, below(16) << 8), |, rnd() << 16));
    if (below(4)) w32(s + 0x28, (r32(s + 0x28) & 0xff00ffff) | (below(2) ? 0x110000 : 0xff0000));  // one on, one back
    if (!below(8)) w32(s + 0x28, rnd());
    w64(owner, s), w64(owner + 0x28, r64(s + 0x10)), w64(owner + 0x30, below(2) ? M + 0x100 * below(ANIMATIONS) : 0);
    if (plain) w32(s + 0x28, r32(s + 0x28) | 0x5000000), wf(s + 0x24, 0.5f + 0.4f * part());
    w64(r, s), w8(r + 0x24, below(16) ? 1u << below(8) : 0);
    w64(r + 0x30, below(12) ? M + 0x100 * below(ANIMATIONS) : 0);
    if (!plain && !below(6)) w32(s + 0x20 + 4 * below(2), odd_float(1));
    if (!plain && !below(200)) w64(r + 0x38, M + 0x800 + 0x100 * below(3));  // one that is to come
  }
  for (uint32_t k = 0; k < 3; k++) w32(M + 0x800 + 0x100 * k + 0x58, ((uint32_t[]){0, 1, 3}[k]));
  float t = below(6) ? 1 / 60.0f : 0.2f * part();
  if (!below(3)) {  // times that add up to just as long as a picture stays, and to just all the way over
    t = (float)below(4) / 64;
    for (uint32_t k = 0; k < ANIMATIONS; k++) wf(M + 0x100 * k + 0x14, (float)(1 + below(4)) / 64);
    for (uint32_t k = 0; k < ALL; k++)
      wf(sprites + 0x30 * k + 0x20, (float)below(8) / 64),
          wf(sprites + 0x30 * k + 0x24, 1 - (float)below(plain ? 5 : 9) / 64);
  }
  static block answers[ALL];
  for (uint32_t k = 0; k < ALL; k++) answers[k] = (block){sprites + 0x30 * k + 0x20, 3};
  const uint64_t a[1] = {sprites}, b[1] = {records};
  BOTH("the sprites' steps", sprites_step, a, TIME(t), ROOM, plain ? answers : NULL, plain ? ALL : 0);
  // (one that has gone all the way over is the game's own)
  for (uint32_t k = 0; plain && k < ALL; k++)
    if (r64(records + 0x50 * k)) w32(r64(records + 0x50 * k) + 0x28, r32(r64(records + 0x50 * k) + 0x28) | 0x5000000);
  BOTH("the steps of sprites that go over", sprites_moved_step, b, TIME(t), ROOM, plain ? answers : NULL,
       plain ? ALL : 0);
}

// --- the particles' step ---
enum { KIND = 0x300, EMITTERS = 0x500, KINDS = 3, MOST = 40 };
#define PATH (M + 0x3800)
static void a_path(void) {
  w32(PATH, 8), wf(PATH + 4, 1 + part()), w64(PATH + 8, PATH + 0x40), w64(PATH + 16, PATH + 0x140);
  for (uint32_t k = 0; k < 3; k++) wf(PATH + 0x18 + 4 * k, some(3));
}
static void a_kind(uint64_t k, int odd, int plain) {
  fill(k, KIND / 4, 0);
  wf(k + 0x50, part()), wf(k + 0x54, part()), wf(k + 0x78, part());
  if (rf(k + 0x54) < rf(k + 0x50) && below(8)) wf(k + 0x54, 1 - 0.5f * part() * (1 - rf(k + 0x50)));
  if (!below(4)) wf(k + 0x50 + 4 * below(2), (float)below(2));
  if (!below(4)) wf(k + 0x78, (float)below(2));
  w32(k + 0x68, PICK(1, 2, 2, 4, 4, 0x20000, 0x40000, 0x100000, 0x10000000, 0x20000000, 0x40000000, 0x80000000));
  if (!plain) w32(k + 0x68, r32(k + 0x68) | PICK(0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000));
  wf(k + 0xcc, 60 * part()), wf(k + 0xe4, (float)below(60));
  w32(k + 0x104, below(3) ? below(20) : 0), wf(k + 0x108, 30 * part()), wf(k + 0x110, 0.5f + part());
  w32(k + 0x114, 0);                                      // (nothing that pulls at all of them)
  w32(k + 0x198, below(8)), w64(k + 0x1a8, PATH);         // along a path, for some
  w32(k + 0x130, below(4) ? below(30) : rnd() >> below(32)), w32(k + 0x1cc, below(3) - 1);
  wf(k + 0x224, 0.05f * part()), wf(k + 0x228, rf(k + 0x224) + 0.05f * part());
  if (odd) for (int j = 0; j < 8; j++) w32(k + 0x10 + 4 * below(0x12), odd_float(odd));
}
static void an_emitter(uint64_t e, uint64_t kind, int odd, int plain) {
  fill(e, EMITTERS / 4, 0);
  w32(e + 0x100, BOTH_OF(PICK(2, 2, 2, 8, 0x400, 0x80000, 0x100000), |, plain ? 0 : PICK(0x200, 0x200)));
  w64(e + 0x170, kind), w64(e + 0x178, below(8)),
      wf(e + 0x280, below(8) ? 0.03f * part() : BOTH_OF((float)below(2), *, some(1)));
  wf(e + 0x400, 0.5f + part()), wf(e + 0x404, odd || below(2) ? 0 : 0.01f + 0.01f * part());
  // (0x404: how much time goes at once; with one of these it would never come to the end of an endless time)
  w32(e + 0x40c, below(4));  // what pulls at the particles: up to eight, by number
  for (uint32_t k = 0; k < 8; k++) {
    w32(e + 0x410 + 4 * k, below(8)), wf(e + 0x194 + 0x20 * k, below(3) ? (float)below(3) : 1 + part());
  }
}
static void particles(int no, int plain) {
  const uint64_t list = M, kinds = M + 0x100, emitters = M + 0x1000, all = M + 0x4000, line_at = RC_GA(particle_line);
  const uint32_t line = 1u << below(8), each = ((line - 1 + 0xa8) & (0u - line)) + 0x18, line_was = r32(line_at);
  const uint32_t n = busy_timing ? MOST : below(8) ? below(MOST + 1) : below(2);
  const int odd = plain || busy_timing || below(3) ? 0 : 2;
  w32(line_at, line);
  fill(M, SMALL / 4, 0), a_path();
  for (uint32_t k = 0; k < KINDS; k++)
    a_kind(kinds + KIND * k, odd, plain), an_emitter(emitters + EMITTERS * k, kinds + KIND * k, odd, plain);
  uint32_t alive = 0, kind = 0;
  for (uint32_t k = 0; k < MOST; k++) {
    const uint64_t p = all + (uint64_t)each * k + 0x18;
    kind = below(3) ? kind : below(KINDS);  // (some in a row have the same)
    for (uint32_t j = 0x10; j < 0x20; j += 4) wf(p + j, part());
    wf(p + 0x24, 0.1f + 2 * part()), wf(p + 0x58, below(5) ? rf(p + 0x24) * 1.02f * part() : 0);
    w32(p + 0x20, below(8) ? below(30) : rnd());
    w64(p + 0x90, below(6) ? emitters + EMITTERS * (below(6) ? kind : below(KINDS)) : 0),
        w64(p + 0x98, kinds + KIND * kind);
    if (odd && !below(3)) w32((p + (uint32_t[]){0x10, 0x14, 0x18, 0x1c, 0x24, 0x58, 0x60}[below(7)]), odd_float(odd));
    alive += r64(p + 0x90) != 0;
  }
  if (odd && !below(4)) w32(emitters + EMITTERS * below(KINDS) + 0x280, odd_float(1));
  w32(list + 8, below(4) ? alive : below(MOST)), w64(list + 0x20, all);
  const uint32_t first = below(4) ? 0 : below(4);
  static block answers[MOST];
  for (uint32_t k = 0; k < MOST; k++) answers[k] = (block){all + (uint64_t)each * k + 0x18, 0x90 / 4};
  const uint64_t a[3] = {list, first, n > MOST - first ? MOST - first : n};
  const int here = plain && n;  // (a step of none is the game's own)
  BOTH("the particles' step", particles_step, a, TIME(0), SMALL, here ? answers : NULL, here ? MOST : 0);
  w32(line_at, line_was);
}

// --- an emitter's step ---
static float answer;
static uint64_t arg(const void *p) { return G(p) - M; }
static int32_t its_new(void *e, float time) {
  return tell(1), tell(arg(e)), tell(rc_u32f(time)), (int32_t)(answer * 40);
}
static float its_seen(void *e) { return tell(2), tell(arg(e)), answer * 30; }
static void its_ended(void *e) { tell(3), tell(arg(e)); }
static void whole_emitter(uint64_t e, uint64_t kind, uint64_t parent, int odd, int plain) {
  a_kind(kind, 0, plain), an_emitter(e, kind, 0, plain);
  w64(e + 0x108, parent), w32(parent + 0x120, below(4) ? below(20) : rnd() >> below(32));
  for (uint32_t k = 0; k < 8; k++) if (below(2)) wf(e + 0x18c + 0x20 * k, below(2) ? 0.0f : -0.0f);
  wf(e + 0x110, 5 * part()), wf(e + 0x114, part()), wf(e + 0x370, part()), wf(e + 0x3ac, 3 * part());
  wf(e + 0x390, below(3) ? 0 : 5 * part()), wf(e + 0x3c4, 0.2f * part()), wf(e + 0x48c, part());
  wf(e + 0x2f0, part()), wf(e + 0x2f4, part()), wf(e + 0x36c, 30 * part()), wf(e + 0x374, part()),
      wf(e + 0x378, part());
  static void *const by[3] = {its_new, its_seen, its_ended};
  static const uint16_t by_at[3] = {0x2a0, 0x2e0, 0x398};
  for (uint32_t k = 0; k < 3; k++) w64(e + by_at[k], below(4) ? 0 : G(by[k]));
  if (below(2)) w32(e + 0x100, r32(e + 0x100) & ~8u), w32(kind + 0x104, 1 + below(20));
  if (odd) {
    static const uint16_t of_emitter[] = {0x400, 0x3a8, 0x390, 0x110, 0x114, 0x370, 0x3ac, 0x3c4, 0x48c, 0x18c, 0x20c,
                                          0x36c, 0x374, 0x378, 0x37c},
                          of_kind[] = {0xcc, 0xe4, 0x110, 0x224, 0x228};
    for (int k = 0; k < 2; k++) w32(e + of_emitter[below(COUNT(of_emitter))], odd_float(odd));
    if (below(2)) w32(kind + of_kind[below(5)], odd_float(odd));
    if (below(2)) fill(e + 0x328, 16, odd);
  }
  if (!below(8)) memset(P(e + 0x328), 0, 12);                 // no inverse
  if (!below(8)) wf(e + 0x114, 1), wf(kind + 0xcc, 0);        // just one
}
static void emitter(int no, int plain) {
  const uint64_t kind = M + 0x100, e = M + 0x1000, down = RC_GA(particles_weight), fade = RC_GA(emitters_fade);
  fill(M, 0x4000 / 4, 0), a_path();
  whole_emitter(e, kind, M + 0x500, busy_timing || below(3) ? 0 : plain ? 3 : 2, plain);
  answer = part();
  for (uint32_t k = 0; k < 3; k++) wf(down + 4 * k, some(10));
  float t = below(12) ? 0.04f * part() : some(1);
  if (!busy_timing && !below(8)) {  // a lot is due just now, or was due a while ago
    t = part(), wf(e + 0x3c4, below(2) ? part() : 2 * t);
    wf(kind + 0x110, 1), wf(e + 0x400, 1), wf(kind + 0x224, t), wf(kind + 0x228, t);
    wf(e + 0x110, 0), wf(e + 0x390, t);  // and it comes to its end just now
    if (!below(4)) wf(kind + 0x224, 0.3f * t), wf(kind + 0x228, 0.3f * t);  // more than once in this time
    if (!below(8)) w32(e + 0x3c4, below(2) ? 0x7fc00000 : rc_u32f(t));
  }
  const uint32_t fades = r32(fade);
  if (below(2)) w32(fade, !fades);
  const block answers[] = {{e + 0x100, 1}, {e + 0x110, 2}, {e + 0x158, 4}, {e + 0x280, 1}, {e + 0x36c, 5},
                           {e + 0x3c4, 2}, {e + 0x40c, 9}, {e + 0x430, 17}};
  const uint64_t a[1] = {e};
  BOTH("an emitter's step", emitter_step, a, TIME(t), SMALL, plain ? answers : NULL, plain ? (int)COUNT(answers) : 0);
  w32(fade, fades);
}

// --- the emitters of an effect ---
// What it calls is the game's (0x100a497e0 begins one), so none begins here with a path.
static void emitters(int no) {
  const uint64_t pool = M + 0x8000, links = M + 0x8200, all = M + 0x1000;
  const uint32_t n = below(5);
  memset(memory_, 0, SMALL), a_path();
  w64(M, pool);
  for (uint32_t k = 0; k < n; k++) {
    const uint64_t e = all + EMITTERS * k, kind = M + 0x9000 + KIND * k;
    whole_emitter(e, kind, M + 0x500, below(3) ? 0 : 2, 0);
    w32(e + 0x100, r32(e + 0x100) | PICK(0x40, 0x10000, 4, 1));
    if (r32(e + 0x100) & 0x40) wf(e + 0x368, 1000);  // (it still waits)
    w64(k ? links + 0x200 * (k - 1) : pool + 0x128, links + 0x200 * k),
        w64(links + 0x200 * k + 0x138, below(12) ? e : 0);
  }
  answer = part();
  const uint64_t a[1] = {M};
  BOTH("the emitters' steps", emitters_step, a, TIME(below(4) ? 0.02f * part() : 0.01f), SMALL, NULL, 0);
}

// --- an effect's tracks ---
// Effects in effects, each with emitters; some of these have a track, and so have some effects. A track is played by
// the game's functions, and what is due on the way is told.
static uint64_t walk_pool, walk_to;  // a walk over emitters, and where one that is told of something puts it
static void its_due(void *track, void *due) {
  tell(4), tell(arg(track)), tell(arg(due));
  if (walk_pool) w64(walk_pool + 0x138, walk_to);
}
static void tracks(int no) {
  enum { EFFECTS = 12, LINKS = 32, TRACKS = 24, WHATS = 4 };
  memset(memory_, 0, SMALL);
  const uint64_t effects = M + 0x400, classes = M + 0x4000, pools = M + 0x3000, links = M + 0x9000,
      emitters = M + 0xc000;
  const uint64_t all = M + 0x6000, whats = M + 0x3c00, frames = M + 0x3e00, dues = M + 0x2400;
  const uint64_t kinds = M + 0x2000;
  for (uint32_t k = 0; k < 4; k++) w32(classes + 0x40 * k + 0x1418, k);
  for (uint32_t k = 0; k < 8; k++) w64(dues + 8 * k, dues + 0x80 + 16 * k), w32(dues + 0x80 + 16 * k, 3 * k);
  for (uint32_t k = 0; k < WHATS; k++) {
    const uint64_t what = whats + 0x60 * k;
    w32(what + 0x28, 4), w64(what + 0x30, frames), w32(what + 0x48, below(8)), w64(what + 0x50, dues);
    w64(frames + 8 * k, frames + 0x40 + 0x10 * k), w32(frames + 0x40 + 0x10 * k, 10 * k);
  }
  static uint64_t track[TRACKS];
  for (uint32_t k = 0; k < TRACKS; k++) {  // (a track has only a few words that are read: they lie into each other)
    const uint64_t t = track[k] = all + 0x20 * k, p = M + 0x7000 + 0xa0 * k, owner = emitters + 0x10 * below(LINKS);
    const uint32_t due = below(4);
    w64(t + 0x358, owner), w64(t + 0x368, p);
    w32(p, below(4)), w64(p + 8, whats + 0x60 * below(WHATS)), wf(p + 0x10, 1), wf(p + 0x14, below(4) ? 1 : -1);
    wf(p + 0x18, 0), wf(p + 0x1c, 30), w32(p + 0x20, 0), w32(p + 0x24, 1), wf(p + 0x2c, 9 * part());
    wf(p + 0x34, 100 * part()), wf(p + 0x38, 1), w64(p + 0x68, G(its_due)), w32(p + 0x88, due),
        w64(p + 0x90, dues + 8 * due);
  }
  for (uint32_t k = 0; k < LINKS; k++) {
    const uint64_t e = emitters + 0x10 * k;
    w64(links + 0x10 * k, k + 1 < LINKS && below(5) ? links + 0x10 * (k + 1) : 0),
        w64(links + 0x10 * k + 0x138, below(16) ? e : 0);
    // (or the walk may never end)
    w64(e + 0x170, kinds), w64(e + 0x3a0, kinds), w64(e + 0x3d8, k + 1 == LINKS || below(3) ? 0 : track[below(TRACKS)]);
  }
  w64(kinds + 0x238, M + 0x2200);
  uint32_t next = 1;
  for (uint32_t k = 0; k < EFFECTS; k++) {
    const uint64_t e = effects + 0x100 * k;
    const uint32_t room = EFFECTS - next, most = room < 3 ? room : 3, parts = below(most + 1);
    w64(pools + 0x10 * k + 0x128, below(8) ? links + 0x10 * below(LINKS) : 0);
    w64(e + 0x148, classes + 0x40 * parts), w64(e + 0x150, pools + 0x10 * below(k + 1));
    w64(e + 0x158, below(3) ? 0 : track[below(TRACKS)]);
    for (uint32_t j = 0; j < parts; j++) w64(e + 0x170 + 8 * j, effects + 0x100 * next++);
  }
  walk_to = links + 0x10 * (LINKS - 1), walk_pool = below(2) ? pools : 0;
  const uint64_t a[1] = {effects};
  BOTH("an effect's tracks", effect_tracks, a, TIME(below(8) ? 1 / 60.0f : some(0.2f)), SMALL, NULL, 0);
}

// --- an emitter's particles as pictures ---
// (the game's table of square roots, which its start makes: mantissas, of 1 to 2 and of 2 to 4)
static void roots(void) {
  static uint32_t table[256];
  for (uint32_t k = 0; k < 256; k++)
    table[k] = rc_u32f(sqrtf((1 + (float)(k & 127) / 128) * (k < 128 ? 1 : 2))) & 0x7fffff;
  w64(RC_GA(root_table), G(table));
}
static void its_other(void *drawer, const float *v) { tell(5), tell(arg(drawer)), tell(rc_u32f(v[0])); }
static uint64_t its_axes(void *drawer) { return tell(6), tell(arg(drawer)), 0; }
static void drawing(int no, int plain) {
  enum { MANY = 24, EACH = 0xc0 };
  const uint64_t kind = M + 0x100, e = M + 0x400, look = M + 0x900, pool = M + 0xb00, d = M + 0xc80, class = M + 0xd00;
  const uint64_t places = M + 0xd80, nodes = M + 0xe40, sheet = M + 0x1000, list = M + 0x2000, at_place = M + 0x3300;
  const uint64_t to[3] = {M + 0x4000, M + 0x5000, M + 0x6000};
  const int odd = plain || busy_timing || below(4) ? 0 : 2;
  const uint32_t n = busy_timing ? MANY : below(6) ? below(MANY + 1) : 0;
  fill(M, 0x8000 / 4, 0);
  a_kind(kind, 0, 1), an_emitter(e, kind, 0, 1);
  w32(kind + 0x68, BOTH_OF(PICK(0x4000000, 2, 4, 0x100, 0x80000000u), |, below(12) || plain ? 0 : 0x80000));
  w32(kind + 0x234, plain || below(16) ? rnd() & ~0x20u : 0), w64(kind + 0x140, sheet);
  for (uint32_t k = 0; k < 2; k++) wf(kind + 0x88 + 4 * k, 2 * part());
  for (uint32_t k = 0; k < 4; k++) wf(kind + 0xa8 + 4 * k, part()), wf(look + 0x1c8 + 4 * k, 2 * part());
  wf(kind + 0x98, plain ? 0 : some(360)), w64(e + 0x380, look), w64(e + 0x108, pool);
  // the drawer, and a tree of places: 2 below 1 and 3, the middle one first
  w64(d, class), w64(d + 8, places), w32(d + 0x30, below(8) ? 0 : 0xfffe);
  for (uint32_t k = 0; k < 3; k++) wf(d + 0x34 + 4 * k, 1e9f), wf(d + 0x40 + 4 * k, -1e9f);
  if (!below(4)) for (uint32_t k = 0; k < 6; k++) wf(d + 0x34 + 4 * k, some(100));
  w64(class + 0x28, RC_GA(drawer_grows)), w64(class + 0x40, RC_GA(drawer_turns));
  if (!plain && !below(12)) w64(class + 0x40, G(its_axes));  // another class
  if (!plain && !below(12)) w64(class + 0x28, G(its_other));
  const uint64_t end = places + 0x78;  // {less: the root, at +0x80 of the places}
  w64(places + 8, at_place + 0x300), w64(places + 0x80, below(8) ? nodes : 0);
  for (uint32_t k = 0; k < 3; k++) {
    const uint64_t node = nodes + 0x40 * k;
    w64(node + 8, k ? nodes : end), w64(node + 0x10, k ? 0 : nodes + 0x40), w64(node + 0x18, k ? 0 : nodes + 0x80);
    w32(node + 0x20, k ? k * 0x100 - 0x80 : 0x100), w64(node + 0x28, at_place + 0x100 * k);
  }
  w64(look + 0x1a0, look), w32(look + 0x4c, ((uint32_t[]){0x80, 0x100, 0x180, 5, 0x120, 0x200}[below(6)]));
  for (uint32_t k = 0; k < 8 * 0x128; k += 4) wf(sheet + k, part());
  if (!below(12)) w64(kind + 0x140, 0);
  // the particles, somewhere in their memory
  uint64_t link = pool + 0x128;
  for (uint32_t k = 0; k < n; k++) {
    const uint64_t p = list + EACH * ((k * 7) % MANY);
    w64(link, p), link = p;
    for (uint32_t j = 0; j < 3; j++) wf(p + 0x28 + 4 * j, some(1000)), wf(p + 0x38 + 4 * j, some(10));
    for (uint32_t j = 0; j < 4; j++) wf(p + 0x48 + 4 * j, part());
    wf(p + 0x5c, 3 * part()), wf(p + 0x60, plain ? 0 : some(7)), w32(p + 0x64, r64(kind + 0x140) ? below(8) : 0);
    wf(p + 0x68, plain || below(3) ? 0 : some(1));
    if (!below(8)) memset(P(p + 0x38), 0, 12);
    if (!below(12)) memcpy(P(p + 0x28), P(d + 0x34), 12);
  }
  w64(link, 0);
  if (!plain && !below(4)) for (uint32_t k = 0; k < n; k++) w32(list + EACH * ((k * 7) % MANY) + 0x68, 0);
  // the three axes
  for (uint32_t k = 0; k < 9; k++) wf(d + 0x4c + 4 * k, k % 4 ? (below(3) ? 0 : some(0.1f)) : 1);
  if (odd && n) {
    static const uint16_t of_kind[] = {0x88, 0x8c, 0xa8, 0xb4, 0x98};
    static const uint16_t of_particle[] = {0x28, 0x30, 0x3c, 0x40, 0x48, 0x5c, 0x60, 0x68};
    for (int k = 0; k < 3; k++)
      w32(BOTH_OF(list + EACH * below(MANY), +, of_particle[below(8)]), odd_float(odd));
    if (below(2)) w32(d + 0x4c + 4 * below(9), odd_float(odd));
    if (!below(3)) w32(kind + of_kind[below(5)], odd_float(odd));
    if (!below(3)) w32(look + 0x1c8 + 4 * below(5), odd_float(odd));
  }
  const block answers[] =
      {{to[0], 12 * MANY}, {to[1], 8 * MANY}, {to[2], 16 * MANY}, {d + 0x30, 0x40 / 4}, {e + 0x3ac, 1}};
  const uint64_t a[5] = {d, e, to[0], to[1], to[2]};
  BOTH("an emitter's pictures", particles_drawn, a, TIME(0), SMALL, plain ? answers : NULL,
       plain ? (int)COUNT(answers) : 0);
}

// --- a group of steps ---
static uint64_t its_step(void *self) {
  const uint64_t s = G(self);
  tell(7), tell(arg(self));
  if (r64(s + 0x10)) w64(M + 0x20, r64(s + 0x10));  // (there are more of them now)
  return 0xabcd00000000 | r32(s + 8);
}
static void group(int no) {
  enum { STEPS = 24 };
  const uint64_t list = M + 0x100, steps = M + 0x400, class = M + 0x40;
  const uint32_t n = below(6) ? below(STEPS + 1) : 0;
  memset(memory_, 0, 0x2000);
  w64(M + 0x18, list), w64(M + 0x20, list + 8 * n), w64(class + 0x10, G(its_step));
  for (uint32_t k = 0; k < STEPS; k++) {
    const uint64_t s = steps + 0x40 * below(64);
    w64(list + 8 * k, s), w64(s, class), w32(s + 8, below(5) ? 2 : below(4));
    if (!below(40)) w64(s + 0x10, list + 8 * STEPS);
  }
  const uint64_t a[1] = {M};
  answer_counts = 1;
  BOTH("a group of steps", steps_taken, a, TIME(0), 0x2000, (&(block){M, 0}), 1);
  answer_counts = 0;
}

static void run(void) {
  roots();
  for (int no = 0; no < 6000; no++) {
    sprite(no), job(no), particles(no, 1), emitter(no, 1), drawing(no, 1), group(no);
    if (no % 12 == 0) many_sprites(no, 1);
  }
#if defined(__x86_64__)
  for (int no = 0; no < 20000; no++) {
    particles(no, 0), emitter(no, 0), emitters(no), tracks(no), drawing(no, 0);
    if (no % 12 == 0) many_sprites(no, 0);
  }
#endif
  BUSY_CHECK(told_in_all > 10000, "next to nothing was called");
}

int main(int argc, char **argv, char **envp) {
  return busy_main("the particles", run, argc, argv, envp);
}
