// The particles' sums done natively (win-x86/shims/win32_glue.c) held to the game's own code, translated, in one
// process, on the same made-up particles. engine_compare.h has how it is started.
//
// Every call is made three times from the same memory: the game's own, the native one, and with the check on. All of
// the memory has to be the same afterwards, to the last bit but for which NaN a NaN is, and so do the answer and what a
// callee keeps. The numbers are a particle's, or any at all (NaN, infinities, denormals, sums that cancel), and what is
// written may lie over what is read.
#include "engine_compare.h"
#include "rc32_x87.h"
#include "win32_native.h"

extern w32_native w32_native_glue;

#define ROOM 0x8000u
#define MANY 0x2e000u  // for 0x800 sprites and what moves them, where a test has some: held to the same
static uint32_t memory, many, with_many;
static uint8_t *before, *after[2];
static float *at(uint32_t g) { return (float *)RC32_H(g); }
static float part(void) { return (float)rnd() / 4294967296.0f; }
static float some(float most) { return most * (2 * part() - 1); }

#define CHANCE 0x1dc4020u  // the particles' generator: each call begins with the same, and has to leave the same
#define LINE 0x1dc406cu    // what their memory is aligned to
#define FADE 0x1dc401cu    // whether emitters fade with the distance
#define BY_SSE 0x1f0f9c0u  // whether a number is made whole by SSE2; if not, the native one leaves the call to the game

// Functions of the game's that an emitter or a step may have: they answer with a number, or a float on the x87, change
// what they are given, and what they were given is noted
#define MADE_UP 0xfffffe00u
static uint32_t told, answer;
static uint32_t walks, walk_to;  // the pools of a walk over tracks, and where one that is told of something puts it
static int made_up(rc_ctx *c, uint32_t g) {
  if (g - MADE_UP > 3) return 0;
  const uint32_t sp = (uint32_t)c->r[ESP], e = g == MADE_UP + 3 ? (uint32_t)c->r[ECX] : rd(sp + 4);
  c->ret_to = rd(sp), c->r[ESP] = sp + 4;
  told = told * 31 + g, told = told * 31 + e;
  if (g == MADE_UP + 1) told = told * 31 + rd(sp + 8);
  if (g == MADE_UP + 1 && walks && !(told >> 7 & 3))
    for (uint32_t k = 0; k < 12; k++) wr(walks + 0x10 * k + 0x12c, told >> 9 & 1 ? walk_to : 0);
  if (g == MADE_UP + 2) wr(e + 0x100, rd(e + 0x100) ^ (answer >> 8 & 9)), wr(e + 0x324, answer);
  if (g == MADE_UP + 3 && rd(e + 8)) wr(memory + 0x10, rd(e + 8));  // (the group is shorter now, or longer)
  if (g == MADE_UP) rc87_push(c, (int32_t)answer * 0x1.23456789p-28);
  c->r[EAX] = g == MADE_UP + 3 ? rd(e + 4) : answer & 63, c->r[ECX] = answer, c->r[EDX] = ~answer;
  return 1;
}

// The C runtime's rand from the same number on
static void seed(uint32_t from) {
  static rc_fn srand_;
  if (!srand_) srand_ = rc32_lookup(rc32_image_export(rc32_image_base("msvcr100.dll"), "srand"));
  run(srand_, (uint32_t[8]){0}, &from, 1, 0, 0, "srand", 0);
}
// The call three times. `answers`: eax is one (else it is left over from something)
static void three_ways(const char *what, uint32_t fn, const uint32_t in[8], const uint32_t *a, int n, int pops,
                       int answers, uint64_t no) {
  uint32_t got[3], left[3], was_told[3];
  const uint32_t chance = rnd(), all = with_many;
  memcpy(before, RC32_H(memory), ROOM), memcpy(before + ROOM, RC32_H(many), all);
  for (int s = 0; s < 3; s++) {
    memcpy(RC32_H(memory), before, ROOM), memcpy(RC32_H(many), before + ROOM, all);
    w32_native_glue.mode = s == 2 ? W32_BOTH : s ? W32_NATIVE : W32_GAMES_OWN;
    wr(CHANCE, chance), told = 0, seed(chance);
    got[s] = run(rc32_lookup(fn), in, a, n, pops, KEPT, what, no);
    left[s] = rd(CHANCE), was_told[s] = told;
    if (s < 2) memcpy(after[s], RC32_H(memory), ROOM), memcpy(after[s] + ROOM, RC32_H(many), all);
  }
  if (answers && (got[0] != got[1] || got[0] != got[2])) differ(what, no);
  if (left[0] != left[1] || left[0] != left[2]) differ("the generator of chance", no);
  if (was_told[0] != was_told[1] || was_told[0] != was_told[2]) differ("what the game's functions were given", no);
  if (!same_floats(after[0], after[1], (int)((ROOM + all) / 4))) differ(what, no);
  if (w32_native_glue.bad) differ("the game's check finds something", no), w32_native_glue.bad = 0;
  if (!same_floats(RC32_H(memory), after[0], ROOM / 4) || !same_floats(RC32_H(many), after[0] + ROOM, (int)all / 4))
    differ("the game's with the check on", no);
  checks++;
}
// How long a call takes each way, on the memory as it is, over and over: the quickest of some rounds, by this thread's
// own time; an empty call taken off
static double spent(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static void nothing(rc_ctx *c) { w32_guest_ret(c, 0, 0); }
static void timed(const char *what, uint32_t fn, const uint32_t in[8], const uint32_t *a, int n, int pops) {
  enum { TIMES = 5000, ROUNDS = 20 };
  double took[3] = {1, 1, 1};
  memcpy(before, RC32_H(memory), ROOM);
  for (int r = 0; r < 3 * ROUNDS; r++) {
    const int s = r % 3;
    memcpy(RC32_H(memory), before, ROOM);
    w32_native_glue.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const rc_fn f = s == 2 ? nothing : rc32_lookup(fn);
    const double t = spent();
    for (int k = 0; k < TIMES; k++) run(f, in, a, n, s == 2 ? 0 : pops, 0, what, 0);
    const double now_ = spent() - t;
    if (now_ < took[s]) took[s] = now_;
  }
  for (int s = 0; s < 3; s++) took[s] *= 1e9 / TIMES;
  printf("%s: the game's own %.1f ns a call, native %.1f\n", what, took[0] - took[2], took[1] - took[2]);
}

// --- a sprite's corners ---
#define SPRITE_CORNERS 0x1387950u
static void a_sprite(uint64_t no, int time) {
  const uint32_t sprite = memory + 0x40, cells = memory + 0x1000, others = memory + 0x2800;  // (each -128 to 127)
  uint32_t out[5];
  const int odd = time || below(4) ? 0 : 3 + (int)below(4);
  for (uint32_t k = 0; k < 5; k++) out[k] = memory + 0x100 + 0x40 * k;
  if (!time && !below(8)) out[below(5)] = memory + 4 * below(0x100);  // over the sprite, or another's
  fill(memory, ROOM / 4, 0);
  for (uint32_t t = 0; t < 2; t++)
    for (int k = -128; k < 128; k++) {
      const float w = k % 16 / 16.0f, h = k / 16 / 8.0f;  // a cell's part: somewhat less than all of it
      const float v[4] = {w + 0.03f * part(), w + 0.0625f - 0.03f * part(), h + 0.06f * part(),
                          h + 0.125f - 0.06f * part()};
      memcpy(RC32_H((t ? others : cells) + 0x800 + 16 * (uint32_t)k), v, 16);
    }
  *at(sprite) = some(1000), *at(sprite + 4) = some(1000), *at(sprite + 8) = some(1000), *at(sprite + 0x18) = part();
  wr(sprite + 0x1c, (rnd() & 0xffffff) | (time ? 0x5000000 : (below(8) ? 1 : 0) << 24 | below(128) << 25));
  if (!time && below(4)) wr(sprite + 0x1c, rd(sprite + 0x1c) & ~0x8080u);
  uint32_t a[10] = {out[0], out[1], out[2], time ? 64 : below(4) ? 1 + below(512) : rnd(), cells + 0x800,
                    others + 0x800};
  const float half = some(3.14159f), s = sinf(half), axis = some(1), other = sqrtf(1 - axis * axis);
  const float turn[4] = {cosf(half), s * axis, s * other, below(2) ? 0 : s * part()};
  memcpy(a + 6, turn, sizeof turn);
  if (odd) {
    const uint32_t which = below(8);
    if (which & 1) fill(sprite, 7, odd);
    if (which & 2) fill(cells, 0x1800 / 4, odd), fill(others, 0x1000 / 4, odd);
    if (which & 4) for (int k = 6; k < 10; k++) a[k] = odd_float(odd);
  }
  const uint32_t in[8] = {[ECX] = out[4], [EDX] = sprite, [EDI] = out[3], [ESI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time) timed("a sprite's corners", SPRITE_CORNERS, in, a, 10, 0);
  else three_ways("a sprite's corners", SPRITE_CORNERS, in, a, 10, 0, 1, no);
}

// --- a job of sprites ---
#define SPRITES_JOB 0x1387ff0u
static void a_job(uint64_t no, int time) {
  enum { SPRITES = 20 };
  const uint32_t job = memory, blocks = memory + 0x40, n = time ? SPRITES : below(8) ? below(SPRITES + 1) : 0;
  const uint32_t out = 5 + (time ? 0 : below(4));  // (blocks of others' may be between)
  uint32_t to = memory + 0x3000;
  const int odd = time || below(4) ? 0 : 3 + (int)below(4);
  fill(memory, ROOM / 4, odd ? odd : 0);
  wr(job, blocks), wr(job + 8, out | rnd() << 16), wr(job + 12, n);
  static const uint16_t in_at[5] = {0x800, 0x200, 0x240, 0x1800, 0x2000}, in_skip[5] = {0, 0, 0, 0x800, 0x800};
  static const uint16_t each[5] = {48, 32, 32, 16, 16};
  for (uint32_t k = 0; k < 5; k++) {
    const uint32_t part_of = below(0x100);
    wr(blocks + 16 * k, memory + in_at[k] + in_skip[k] - part_of), wr(blocks + 16 * k + 4, part_of);
    if (!time && !below(8)) to -= 4 * below(0x100);  // over the one before
    wr(blocks + 16 * (out + k), to - part_of), wr(blocks + 16 * (out + k) + 4, part_of);
    to += each[k] * SPRITES;
  }
  if (!time && !below(12)) {  // over the turn or the size; or over just a part of the turn
    const uint32_t k = out + 1 + below(2);
    wr(blocks + 16 * k, memory + (below(2) ? 0x100 + 4 * below(0x40) : 0x204 + 4 * below(3)) - rd(blocks + 16 * k + 4));
  }
  for (uint32_t k = 0; k < SPRITES; k++) wr(memory + 0x800 + 32 * k + 0x1c, time ? 0x1000000 : rnd());
  wr(memory + 0x240, time ? 64 : below(4) ? 1 + below(512) : rnd());
  const uint32_t in[8] = {[ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time) timed("a job of 20 sprites", SPRITES_JOB, in, &job, 1, 1);
  else three_ways("a job of sprites", SPRITES_JOB, in, &job, 1, 1, 0, no);
}

// --- the sprites' steps ---
#define SPRITES_STEP 0x013836c0u
#define SPRITES_MOVED_STEP 0x01383dc0u
static void many_sprites(uint64_t no, int time) {
  enum { ANIMATIONS = 6, ALL = 0x800, OWNERS = 0x1000 };
  const uint32_t sprites = many, records = many + 0x10000, n = time ? 40 : below(8) ? below(60) : 0;
  const int odd = time || below(4) ? 0 : 3 + (int)below(4);
  memset(RC32_H(memory), 0, ROOM), memset(RC32_H(many), 0, MANY);
  for (uint32_t k = 0; k < ANIMATIONS; k++) {
    const uint32_t a = memory + 0x100 * k;
    wr(a + 8, time || below(30) ? 1 + below(3) : 0), wr(a + 0xc, below(8) ? 1 + below(16) : below(3));
    *at(a + 0x10) = 0.005f + 0.05f * part(), wr(a + 0x44, below(3) + (below(40) ? 0 : 1)), wr(a + 0x50, 1000);
    if (time || rd(a + 0x44) == 3) wr(a + 0x44, 1);  // (3: another animation is looked for, by name)
    if (time) wr(a + 0xc, 16);
  }
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t which = below(ALL), s = sprites + 0x20 * which, r = records + 0x3c * below(ALL);
    const uint32_t owner = memory + OWNERS + 0x40 * k;
    *at(s + 0x14) = 0.05f * part(), *at(s + 0x18) = part(), wr(s + 0x10, owner);
    wr(s + 0xc, below(8) ? memory + 0x100 * below(ANIMATIONS) : 0);
    wr(s + 0x1c, below(16) | below(16) << 8 | rnd() << 16);
    if (below(4)) wr(s + 0x1c, (rd(s + 0x1c) & 0xff00ffff) | (below(2) ? 0x110000 : 0xff0000));  // one on, or one back
    if (time) wr(s + 0x1c, 0x5110303);
    if (!time && !below(8)) wr(s + 0x1c, rnd());
    for (uint32_t j = 0; j < 0x40; j += 4) wr(owner + j, j == 4 ? 0 : rnd());  // (it has no name to look for)
    wr(owner, s), wr(owner + 0x20, rd(s + 0xc)), wr(owner + 0x24, below(2) ? memory + 0x100 * below(ANIMATIONS) : 0);
    wr(r, s), wr(r + 0x1c, below(16) ? 1u << below(8) : 0), wr(r + 0x20, rnd());
    wr(r + 0x24, below(12) ? memory + 0x100 * below(ANIMATIONS) : 0);
    if (!below(60) && !time) wr(r + 0x28, memory + 0x100 * ANIMATIONS + (below(2) ? 0 : 0x100));
    if (odd && !below(6)) wr(s + 0x14 + 4 * below(2), odd_float(odd));
  }
  wr(memory + 0x100 * ANIMATIONS + 0x144, 3);  // (one that has just gone, and one that hasn't come)
  if (odd && !below(4)) wr(memory + 0x100 * below(ANIMATIONS) + 0x10, 0x7fc00000);
  // (a time without an end goes on without an end in the game's too)
  for (uint32_t k = 0; k < ALL; k++)
    if (!(fabsf(*at(sprites + 0x20 * k + 0x14)) < 100)) *at(sprites + 0x20 * k + 0x14) = below(2) ? NAN : -INFINITY;
  float t = below(6) ? 1 / 60.0f : 0.2f * part();
  if (!time && !below(3)) {  // times that add up to just as long as a picture stays, and to just all the way over
    t = (float)below(4) / 64;
    for (uint32_t k = 0; k < ANIMATIONS; k++) *at(memory + 0x100 * k + 0x10) = (float)(1 + below(4)) / 64;
    for (uint32_t k = 0; k < ALL; k++)
      *at(sprites + 0x20 * k + 0x14) = (float)below(8) / 64, *at(sprites + 0x20 * k + 0x18) = 1 - (float)below(9) / 64;
  }
  uint32_t a[2] = {sprites};
  memcpy(a + 1, &t, 4);
  const uint32_t in[8] = {[ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time) timed("40 sprites' steps", SPRITES_STEP, in, a, 2, 0);
  else with_many = MANY, three_ways("the sprites' steps", SPRITES_STEP, in, a, 2, 0, 0, no);
  a[0] = records;
  if (time) timed("40 steps of sprites that go over", SPRITES_MOVED_STEP, in, a, 2, 0);
  else three_ways("the steps of sprites that go over", SPRITES_MOVED_STEP, in, a, 2, 0, 0, no);
  with_many = 0;
}

// --- the particles' step ---
#define PARTICLES_STEP 0x17f8f30u
enum { KIND = 0x200, EMITTER = 0x400, KINDS = 3, MOST = 40 };
static uint32_t pick(const uint32_t *flags, int n) {  // each of them or not
  uint32_t v = 0;
  for (int k = 0; k < n; k++) v |= below(2) ? flags[k] : 0;
  return v;
}
#define PATH (memory + 0x1800)
static void a_kind(uint32_t k, int odd) {
  fill(k, KIND / 4, 0);
  *at(k + 0x50) = part(), *at(k + 0x54) = part(), *at(k + 0x78) = part();
  if (*at(k + 0x54) < *at(k + 0x50) && below(8)) *at(k + 0x54) = 1 - 0.5f * part() * (1 - *at(k + 0x50));
  if (!below(4)) *at(k + 0x50 + 4 * below(2)) = (float)below(2);
  if (!below(4)) *at(k + 0x78) = (float)below(2);
  wr(k + 0x68, pick((uint32_t[]){1, 2, 2, 4, 4, 0x100, 0x200, 0x20000, 0x40000, 0x100000, 0x10000000, 0x20000000,
                                 0x40000000, 0x80000000}, 14));
  *at(k + 0xcc) = 60 * part(), wr(k + 0xe4, 0), *at(k + 0xe4) = (float)below(60);
  wr(k + 0x104, below(3) ? below(20) : 0), *at(k + 0x108) = 30 * part(), *at(k + 0x110) = 0.5f + part();
  wr(k + 0x114, 0);                                 // (nothing that pulls at all of them)
  wr(k + 0x170, below(4)), wr(k + 0x17c, PATH);     // along a path, for some
  wr(k + 0x124, below(4) ? below(30) : rnd() >> below(32)), wr(k + 0x194, below(3) - 1);
  *at(k + 0x1e8) = 0.05f * part(), *at(k + 0x1ec) = *at(k + 0x1e8) + 0.05f * part();
  if (odd) for (int j = 0; j < 8; j++) wr(k + 0x10 + 4 * below(0x12), odd_float(odd));
}
static void an_emitter(uint32_t e, uint32_t kind, int odd) {
  fill(e, EMITTER / 4, 0);
  wr(e + 0x100, pick((uint32_t[]){2, 2, 2, 8, 0x200, 0x200, 0x400, 0x80000, 0x100000}, 9)), wr(e + 0x164, kind);
  wr(e + 0x168, below(8)), *at(e + 0x26c) = below(8) ? 0.03f * part() : (float)below(2) * some(1);
  *at(e + 0x374) = 0.5f + part(), *at(e + 0x378) = odd || below(2) ? 0 : 0.01f + 0.01f * part();
  // (0x378: how much time goes at once; with one of these it would never come to the end of an endless time)
  wr(e + 0x380, below(4));  // what pulls at the particles: up to eight, by number
  for (uint32_t k = 0; k < 8; k++) {
    wr(e + 0x384 + 4 * k, below(8));
    *at(e + 0x180 + 0x20 * k) = below(3) ? (float)below(3) : 1 + part();
  }
}
static void particles(uint64_t no, int time) {
  const uint32_t list = memory, kinds = memory + 0x100, emitters = memory + 0x800, all = memory + 0x2000;
  const uint32_t line = time ? 1 : 1u << below(8), each = ((line + 0x87) & ~(line - 1)) + 0x10;
  const uint32_t n = time ? MOST : below(8) ? below(MOST + 1) : below(2);
  const int odd = time || below(3) ? 0 : 3 + (int)below(4);
  wr(LINE, line);
  fill(memory, ROOM / 4, 0);
  for (uint32_t k = 0; k < KINDS; k++)
    a_kind(kinds + KIND * k, odd), an_emitter(emitters + EMITTER * k, kinds + KIND * k, odd);
  wr(PATH, 8), *at(PATH + 4) = 1 + part(), wr(PATH + 8, PATH + 0x20), wr(PATH + 12, PATH + 0x100);
  uint32_t alive = 0, kind = 0;
  for (uint32_t k = 0; k < MOST; k++) {
    const uint32_t p = all + each * k + 0x10;
    kind = below(3) ? kind : below(KINDS);  // (some in a row have the same)
    for (uint32_t j = 8; j < 0x20; j += 4) *at(p + j) = part();
    *at(p + 0x1c) = 0.1f + 2 * part(), *at(p + 0x50) = below(5) ? *at(p + 0x1c) * 1.02f * part() : 0;
    wr(p + 0x18, below(8) ? below(30) : rnd());
    wr(p + 0x7c, time || below(6) ? emitters + EMITTER * (below(6) ? kind : below(KINDS)) : 0);
    wr(p + 0x80, kinds + KIND * kind);
    if (odd && !below(3)) wr(p + (uint32_t[]){8, 12, 16, 0x14, 0x1c, 0x50, 0x58}[below(7)], odd_float(odd));
    alive += rd(p + 0x7c) != 0;
  }
  if (odd && !below(4)) wr(emitters + EMITTER * below(KINDS) + 0x26c, odd_float(1));
  for (uint32_t k = 0; time && k < KINDS; k++) {
    wr(emitters + EMITTER * k + 0x100, 0), wr(emitters + EMITTER * k + 0x168, 1);
    *at(emitters + EMITTER * k + 0x26c) = 1e-6f;
  }
  wr(list + 8, time || below(4) ? alive : below(MOST)), wr(list + 0x14, all);
  const uint32_t first = time ? 0 : below(4) ? 0 : below(4), a[3] = {list, first, n > MOST - first ? MOST - first : n};
  const uint32_t in[8] = {[ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  const uint32_t by_sse = rd(BY_SSE);
  if (!time && !below(40)) wr(BY_SSE, 0);
  if (time) timed("the step of 40 particles", PARTICLES_STEP, in, a, 3, 0);
  else three_ways("the particles' step", PARTICLES_STEP, in, a, 3, 0, 0, no);
  wr(LINE, 1), wr(BY_SSE, by_sse);
}

// --- an emitter's step ---
#define EMITTER_STEP 0x17f8240u
static void whole_emitter(uint32_t e, uint32_t kind, uint32_t parent, int odd) {
  a_kind(kind, 0), an_emitter(e, kind, 0);
  wr(PATH, 8), *at(PATH + 4) = 1 + part(), wr(PATH + 8, PATH + 0x20), wr(PATH + 12, PATH + 0x100);
  wr(e + 0x104, parent), wr(parent + 0x120, below(4) ? below(20) : rnd() >> below(32));
  for (uint32_t k = 0; k < 8; k++) if (below(2)) *at(e + 0x178 + 0x20 * k) = below(2) ? 0.0f : -0.0f;
  *at(e + 0x108) = 5 * part(), *at(e + 0x10c) = part(), *at(e + 0x30c) = part(), *at(e + 0x334) = 3 * part();
  *at(e + 0x324) = below(3) ? 0 : 5 * part(), *at(e + 0x34c) = 0.2f * part(), *at(e + 0x3f4) = part();
  *at(e + 0x2a4) = part(), *at(e + 0x2a8) = part();
  for (uint32_t k = 0; k < 3; k++) wr(e + (uint32_t[]){0x29c, 0x27c, 0x328}[k], below(4) ? 0 : MADE_UP + k);
  if (below(2)) wr(e + 0x100, rd(e + 0x100) & ~8u), wr(kind + 0x104, 1 + below(20));
  if (odd) {
    static const uint16_t of_emitter[] = {0x374, 0x330, 0x324, 0x108, 0x10c, 0x30c, 0x334, 0x34c, 0x3f4, 0x178, 0x1f8},
                          of_kind[] = {0xcc, 0xe4, 0x110, 0x1e8, 0x1ec};
    for (int k = 0; k < 2; k++) wr(e + of_emitter[below(11)], odd_float(odd));
    if (below(2)) wr(kind + of_kind[below(5)], odd_float(odd));
    if (below(2)) fill(e + 0x2c4, 16, odd);
  }
  if (!below(8)) fill(e + 0x2c4 + 0x10 * below(3), 3, 7), memset(RC32_H(e + 0x2c4), 0, 12);  // no inverse
  if (!below(8)) *at(e + 0x10c) = 1, *at(kind + 0xcc) = 0;  // just one
}
static void emitter(uint64_t no, int time) {
  const uint32_t kind = memory + 0x100, e = memory + 0x800;
  fill(memory, 0x2000 / 4, 0);
  whole_emitter(e, kind, memory + 0x400, time || below(3) ? 0 : 3 + (int)below(4));
  answer = rnd();
  for (uint32_t k = 0; k < 3; k++) *at(0x1dc4000 + 4 * k) = some(10);
  float t = below(12) ? 0.04f * part() : some(1);
  if (!time && !below(8)) {  // a lot is due just now, or was due a while ago
    t = part(), *at(e + 0x34c) = below(2) ? part() : 2 * t;
    *at(kind + 0x110) = 1, *at(e + 0x374) = 1, *at(kind + 0x1e8) = t, *at(kind + 0x1ec) = t;
    *at(e + 0x108) = 0, *at(e + 0x324) = t;  // and it comes to its end just now
    if (!below(4)) *at(kind + 0x1e8) = *at(kind + 0x1ec) = 0.3f * t;  // more than once in this time
    if (!below(8)) wr(e + 0x34c, 0x7fc00000);
  }
  if (time) {
    wr(e + 0x100, 2), wr(kind + 0x68, 0x20000 | 0x80000000u), t = 1 / 60.0f;
    for (uint32_t k = 0; k < 3; k++) wr(e + (uint32_t[]){0x29c, 0x27c, 0x328}[k], 0);
  }
  uint32_t a[2] = {e};
  memcpy(a + 1, &t, 4);
  const uint32_t in[8] = {[ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  const uint32_t fade = rd(FADE), by_sse = rd(BY_SSE);
  if (!time && !below(4)) wr(FADE, !fade);
  if (!time && !below(40)) wr(BY_SSE, 0);
  if (time) timed("an emitter's step", EMITTER_STEP, in, a, 2, 0);
  else three_ways("an emitter's step", EMITTER_STEP, in, a, 2, 0, 0, no);
  wr(FADE, fade), wr(BY_SSE, by_sse);
}

// --- the emitters of an effect ---
#define EMITTERS_STEP 0x17f93d0u
static void emitters(uint64_t no, int time) {
  const uint32_t pool = memory + 0x2000, links = memory + 0x2200, all = memory + 0x3000, of = memory + 0x2900;
  const uint32_t n = time ? 4 : below(5);
  memset(RC32_H(memory), 0, ROOM);
  wr(memory, pool), wr(of + 0x90, of + 0x100);
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t e = all + EMITTER * k, kind = memory + 0x100 + KIND * k;
    whole_emitter(e, kind, memory + 0xc00, time || below(3) ? 0 : 4);
    wr(e + 0x100, rd(e + 0x100) | pick((uint32_t[]){0x40, 0x40000, 0x10000, 4, 1}, 5)), wr(e + 0x2c0, of);
    *at(e + 0x304) = below(4) ? 0.04f * part() : 0.01f, wr(kind + 0x104, 0), *at(kind + 0xc4) = 0;
    wr(k ? links + 0x140 * (k - 1) : pool + 0x124, links + 0x140 * k);
    wr(links + 0x140 * k + 0x130, time || below(12) ? e : 0);
    if (time) {
      wr(e + 0x100, 2), wr(kind + 0x68, 0x20000 | 0x80000000u);
      for (uint32_t j = 0; j < 3; j++) wr(e + (uint32_t[]){0x29c, 0x27c, 0x328}[j], 0);
    }
  }
  answer = rnd();
  const float t = below(4) ? 0.02f * part() : 0.01f;
  uint32_t a[2] = {memory};
  memcpy(a + 1, &t, 4);
  const uint32_t in[8] = {[ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time) timed("the walk over 4 emitters, with their steps", EMITTERS_STEP, in, a, 2, 0);
  else three_ways("the emitters' steps", EMITTERS_STEP, in, a, 2, 0, 0, no);
}

// --- an effect's tracks ---
#define EFFECT_TRACKS 0x017ede40u
// Effects in effects, each with emitters; some of these have a track, and so have some effects. A track is played by
// the game's functions: from one to the next of four frames, and what is due on the way is told. (Many of the records
// have only a few words that are read: they lie into each other.)
static void a_track(uint32_t t, uint32_t a, uint32_t of) {
  const uint32_t what = memory + 0x3400 + 0x40 * below(4), due = below(8);
  wr(t + 0x314, of), wr(t + 0x31c, a);
  wr(a, below(4)), wr(a + 4, what), *at(a + 8) = 1, *at(a + 0xc) = below(4) ? 1 : -1;
  *at(a + 0x10) = 0, *at(a + 0x14) = 30, wr(a + 0x18, 0), wr(a + 0x1c, 1), *at(a + 0x24) = 9 * part();
  *at(a + 0x2c) = 100 * part(), *at(a + 0x30) = 1, wr(a + 0x50, MADE_UP + 1), wr(a + 0x60, due);
  wr(a + 0x64, memory + 0x4700 + 4 * due);
}
static void tracks(uint64_t no, int time) {
  enum { EFFECTS = 12, LINKS = 32, TRACKS = 24 };
  memset(RC32_H(memory), 0, ROOM);
  const uint32_t effects = memory + 0x400, classes = memory + 0x7000 - 0xa0c, pools = memory + 0x7100 - 0x124;
  const uint32_t links = memory + 0x1800, emitters = memory + 0x1b00 - 0x358, with = memory + 0x2000;
  const uint32_t all = memory + 0x2400 - 0x310, played = memory + 0x2800, frames = memory + 0x3800;
  for (uint32_t k = 0; k < 4; k++) {
    const uint32_t what = memory + 0x3400 + 0x40 * k;
    wr(classes + 0xa0c + 4 * k, k), wr(what + 0x28, 4), wr(what + 0x2c, memory + 0x3600);
    wr(what + 0x38, below(12)), wr(what + 0x3c, memory + 0x4700);
    wr(memory + 0x3600 + 4 * k, frames + 0x300 * k), wr(frames + 0x300 * k, 10 * k);
    *at(frames + 0x300 * k + 4 + 0x1fc) = 0.1f * part();
  }
  for (uint32_t k = 0; k < 12; k++)
    wr(memory + 0x4700 + 4 * k, memory + 0x4800 + 8 * k), wr(memory + 0x4800 + 8 * k, 3 * k);
  for (uint32_t k = 0x4400; k < 0x4600; k += 4) wr(memory + k, rnd());
  for (uint32_t k = 0; k < TRACKS; k++) {
    wr(with + 8 * k + 0x164, frames + 0x300 * below(4) + 4), wr(with + 8 * k + 0x32c, memory + 0x4400);
    a_track(all + 0x10 * k, played + 0x80 * k, with + 8 * k);
  }
  for (uint32_t k = 0; k < LINKS; k++) {
    wr(links + 8 * k, k + 1 < LINKS && (time ? k % 4 != 3 : below(5) != 0) ? links + 8 * (k + 1) : 0);
    wr(links + 8 * k + 0x130, time || below(16) ? emitters + 4 * k : 0);
    wr(emitters + 4 * k + 0x358, !time && !below(3) ? all + 0x10 * below(TRACKS) : 0);
  }
  uint32_t next = 1;
  for (uint32_t k = 0; k < EFFECTS; k++) {
    const uint32_t e = effects + 0x180 * k, room = EFFECTS - next, most = room < 3 ? room : 3;
    const uint32_t parts = time ? most : below(most + 1);
    wr(pools + 0x10 * k + 0x124, time || below(8) ? links + 8 * (time ? 4 * (k % 8) : below(LINKS)) : 0);
    wr(e + 0x144, classes + 4 * parts), wr(e + 0x148, pools + 0x10 * (time ? k : below(k + 1)));
    walk_to = links + 8 * (LINKS - 1);
    wr(e + 0x14c, !time && !below(3) ? all + 0x10 * below(TRACKS) : 0);
    for (uint32_t j = 0; j < parts; j++) wr(e + 0x158 + 4 * j, effects + 0x180 * next++);
  }
  const float t = below(8) ? 1 / 60.0f : some(0.2f);
  uint32_t a[2] = {effects};
  memcpy(a + 1, &t, 4);
  const uint32_t in[8] = {[ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time) timed("the walk over 12 effects with 4 emitters each", EFFECT_TRACKS, in, a, 2, 0);
  else walks = below(2) ? pools : 0, three_ways("an effect's tracks", EFFECT_TRACKS, in, a, 2, 0, 0, no);
  walks = 0;
}

// --- an emitter's particles as pictures ---
#define PARTICLES_DRAWN 0x14764e0u
#define ROOTS 0x1ee1934u  // its table of square roots, which its start makes: mantissas, of 1 to 2 and of 2 to 4
static void roots(void) {
  const uint32_t table = rc32_alloc(0x400);
  if (!table) fprintf(stderr, "no memory\n"), exit(2);
  for (uint32_t k = 0; k < 256; k++) {
    const float root = sqrtf((1 + (float)(k & 127) / 128) * (k < 128 ? 1 : 2));
    memcpy(RC32_H(table + 4 * k), &root, 4), wr(table + 4 * k, rd(table + 4 * k) & 0x7fffff);
  }
  wr(ROOTS, table);
}
static void a_drawing(uint64_t no, int time) {
  enum { MOST = 24 };
  const uint32_t kind = memory + 0x100, e = memory + 0x400, look = memory + 0x900, pool = memory + 0xa80;
  const uint32_t d = memory + 0xc00, class = memory + 0xc80, places = memory + 0xd00, nodes = memory + 0xd80;
  const uint32_t sheet = memory + 0x1000, list = memory + 0x2000, at_place = memory + 0x3000;
  const uint32_t to[3] = {memory + 0x4000, memory + 0x5000, memory + 0x6000};
  const int odd = time || below(4) ? 0 : 3 + (int)below(4);
  const uint32_t n = time ? MOST : below(6) ? below(MOST + 1) : 0;
  fill(memory, ROOM / 4, 0);
  a_kind(kind, 0), an_emitter(e, kind, 0);
  static const uint32_t flags[] = {0x4000000, 2, 4, 0x100, 0x80000000u};
  wr(kind + 0x68, time == 1 ? 0 : time ? 0x4000000 : pick(flags, 5) | (below(12) ? 0 : 0x80000));
  wr(kind + 0x1f8, time || below(16) ? rnd() & ~0x20u : 0x20), wr(kind + 0x12c, sheet), wr(kind + 0x164, look);
  for (uint32_t k = 0; k < 2; k++) *at(kind + 0x88 + 4 * k) = 2 * part();
  for (uint32_t k = 0; k < 4; k++) *at(kind + 0xa8 + 4 * k) = part(), *at(look + 0x12c + 4 * k) = 2 * part();
  *at(kind + 0x98) = some(360), wr(e + 0x31c, look), wr(e + 0x104, pool);
  // the drawer, and a tree of places: 2 below 1 and 3, the middle one first
  wr(d, class), wr(d + 4, places), wr(d + 0x1c, below(8) ? 0 : 0xfffe);
  for (uint32_t k = 0; k < 3; k++) *at(d + 0x20 + 4 * k) = 1e9f, *at(d + 0x2c + 4 * k) = -1e9f;
  if (!below(4)) for (uint32_t k = 0; k < 6; k++) *at(d + 0x20 + 4 * k) = some(100);
  wr(class + 0x10, 0x1478ed0), wr(class + 0x1c, 0x1478fd0);
  if (!time && !below(12)) wr(class + 0x1c, 0x1479020);  // (another class: it asks for no more than one word)
  if (rd(class + 0x1c) != 0x1478fd0) wr(kind + 0x68, rd(kind + 0x68) & ~0x4080000u);
  const uint32_t end = nodes, first = nodes + 0x20;
  wr(places + 4, at_place + 0x300), wr(places + 0x38, end), wr(end + 4, below(8) ? first : end), wr(end + 0x14, 0x101);
  for (uint32_t k = 0; k < 3; k++) {
    const uint32_t node = first + 0x20 * k;
    wr(node, k ? end : first + 0x20), wr(node + 8, k ? end : first + 0x40);
    wr(node + 0xc, k ? k * 0x100 - 0x80 : 0x100), wr(node + 0x10, at_place + 0x100 * k), wr(node + 0x14, 0x001);
  }
  wr(look + 0x118, look), wr(look + 0x28, (uint32_t[]){0x80, 0x100, 0x180, 5, 0x120, 0x200}[below(6)]);
  for (uint32_t k = 0; k < 8 * 0x120; k += 4) *at(sheet + k) = part();
  if (!below(12)) wr(kind + 0x12c, 0);
  // the particles, somewhere in their memory
  uint32_t link = pool + 0x124;
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t p = list + 0xa0 * ((k * 7) % MOST);
    wr(link, p), link = p;
    for (uint32_t j = 0; j < 3; j++) *at(p + 0x20 + 4 * j) = some(1000), *at(p + 0x30 + 4 * j) = some(10);
    for (uint32_t j = 0; j < 4; j++) *at(p + 0x40 + 4 * j) = part();
    *at(p + 0x54) = 3 * part(), *at(p + 0x58) = some(7), wr(p + 0x5c, rd(kind + 0x12c) ? below(8) : 0);
    *at(p + 0x60) = time || below(3) ? 0 : some(1), wr(p + 0x84, memory + 0x7000);
    if (!below(8) && !time) memset(RC32_H(p + 0x30), 0, 12);
    if (!below(12) && !time) memcpy(RC32_H(p + 0x20), RC32_H(d + 0x20), 12);
  }
  wr(link, 0);
  if (!time && !below(4)) for (uint32_t k = 0; k < n; k++) wr(list + 0xa0 * ((k * 7) % MOST) + 0x60, 0);
  // the three axes
  for (uint32_t k = 0; k < 9; k++) *at(d + 0x38 + 4 * k) = k % 4 ? (below(3) ? 0 : some(0.1f)) : 1;
  if (odd && n) {
    static const uint16_t of_kind[] = {0x88, 0x8c, 0xa8, 0xb4, 0x98}, of_particle[] = {0x20, 0x28, 0x34, 0x38, 0x40, 0x54, 0x60};
    for (int k = 0; k < 3; k++) wr(list + 0xa0 * below(MOST) + of_particle[below(7)], odd_float(odd));
    if (below(2)) wr(d + 0x38 + 4 * below(9), odd_float(odd));
    if (!below(3)) wr(kind + of_kind[below(4)], odd_float(odd));
    if (!below(3)) wr(look + 0x12c + 4 * below(5), odd_float(odd));
  }
  const uint32_t a[3] = {d, to[0], to[1]};
  const uint32_t in[8] = {[ECX] = to[2], [EDX] = e, [ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time) timed(time == 1 ? "24 pictures" : "24 pictures along an axis", PARTICLES_DRAWN, in, a, 3, 3);
  else three_ways("an emitter's pictures", PARTICLES_DRAWN, in, a, 3, 3, 0, no);
}

// --- the two small ones ---
#define BYTES_COMPARED 0xf87870u
#define STEPS_TAKEN 0x13298e0u
static void some_bytes(uint64_t no, int time) {
  const uint32_t a = memory + 0x100 + below(8), b = memory + 0x400 + below(8);
  static const uint32_t length[] = {0, 16, 4, 40, 16};  // (the last: they differ at once)
  const uint32_t n = time ? length[time] : below(4) ? below(40) : 0x200;
  uint8_t *x = RC32_H(a), *y = RC32_H(b);
  for (uint32_t k = 0; k < 0x200; k++) x[k] = y[k] = (uint8_t)rnd();
  for (uint32_t k = below(4); k && !time; k--) x[below(n + 4)] ^= (uint8_t)(1u << below(8));
  const uint32_t in[8] = {[ECX] = b, [EDX] = a, [ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time == 4) y[0] ^= 1;
  static const char *const what[] = {0, "16 bytes compared", "4 bytes compared", "40 bytes compared",
                                     "16 bytes that differ at once"};
  if (time) timed(what[time], BYTES_COMPARED, in, &n, 1, 0);
  else three_ways("bytes compared", BYTES_COMPARED, in, &n, 1, 0, 1, no);
}
static void a_group(uint64_t no, int time) {
  enum { STEPS = 24 };
  const uint32_t list = memory + 0x100, steps = memory + 0x200, classes = memory + 0x40;
  const uint32_t n = time ? STEPS : below(6) ? below(STEPS + 1) : 0;
  memset(RC32_H(memory), 0, ROOM);
  wr(memory + 0xc, list), wr(memory + 0x10, list + 4 * n), wr(classes + 4, time ? 0x1560a00 : MADE_UP + 3);
  for (uint32_t k = 0; k < STEPS; k++) {
    const uint32_t step = steps + 0x40 * (time ? (k * 7) % STEPS : below(64));
    wr(list + 4 * k, step), wr(step, classes), wr(step + 4, below(5) ? 2 : below(4));
    if (!time && !below(40)) wr(step + 8, list + 4 * STEPS);  // (there are more of them now)
  }
  const uint32_t in[8] = {[ECX] = memory, [ESI] = rnd(), [EDI] = rnd(), [EBX] = rnd(), [EBP] = rnd()};
  if (time) timed("a group of 24 steps", STEPS_TAKEN, in, 0, 0, 0);
  else three_ways("a group of steps", STEPS_TAKEN, in, 0, 0, 0, 1, no);
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM), many = rc32_alloc(MANY);
  before = malloc(ROOM + MANY), after[0] = malloc(ROOM + MANY), after[1] = malloc(ROOM + MANY);
  if (!memory || !many || !before || !after[0] || !after[1]) fprintf(stderr, "no memory\n"), exit(2);
  rc32_hostfn_hook_add(made_up);
  roots();
  for (int r = 0; r < rounds; r++) {
    const uint64_t no = (uint64_t)r;
    a_sprite(no, 0), a_job(no, 0), particles(no, 0), emitter(no, 0), emitters(no, 0), a_drawing(no, 0);
    tracks(no, 0), some_bytes(no, 0), a_group(no, 0);
    if (r % 4 == 0) many_sprites(no, 0);
  }
  a_sprite(0, 1), a_job(0, 1), particles(0, 1), emitter(0, 1), emitters(0, 1);
  for (int k = 1; k < 5; k++) some_bytes(0, k);
  a_group(0, 1), a_drawing(0, 1), a_drawing(0, 2), tracks(0, 1), many_sprites(0, 1);
}
