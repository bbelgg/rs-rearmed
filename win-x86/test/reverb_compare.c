// The sound engine's reverbs done natively (win-x86/shims/win32_reverb.c) held to the game's own code, translated, in
// one process, on the same made-up sound. engine_compare.h has how it is started.
//
// Each of the functions gets an object as the game lays it out, with delay lines of any length and places anywhere in
// them, near their ends as well, and a sound: noise, silence, numbers next to nothing, sums that cancel, or any numbers
// at all (NaN, infinities, denormals). Now and then it comes in where it goes out. All of the memory has to be the same
// afterwards, to the last bit but for which NaN a NaN is.
#include "engine_compare.h"
#include "rc_int.h"  // rc_ldmxcsr
#include "win32_native.h"

extern w32_native w32_native_reverb;

#define ROOM (1536u << 10)
#define MOST 1024u  // samples at a time
static uint32_t memory, used;
static uint8_t *before, *after[2];
static float *at(uint32_t g) { return (float *)RC32_H(g); }
static uint32_t room(uint32_t bytes) {  // a stretch of the memory, with a little between it and the next
  const uint32_t g = memory + used;
  used += (bytes + 47) & ~15u;
  if (used > ROOM) fprintf(stderr, "too little room\n"), exit(2);
  return g;
}
enum { ZEROS = 7 };  // (numbers of which most are -0, for the sign of a sum that comes to nothing)
static int odd;      // this round's numbers: engine_compare.h's of that style, ZEROS, or 0
static int plain;    // a round as the game has them: whole lines, 256 samples, a sound that is heard. These are timed
static float number(float most) {
  union { uint32_t u; float f; } v = {.f = most * (float)(int32_t)rnd() / 2147483648.0f};
  if (odd) v.u = odd == ZEROS ? (below(256) ? 0 : 0x3f800000) | (below(10) > 0) << 31 : odd_float(odd);
  return v.f;
}
static float factor(float most) { return odd == ZEROS ? most / 2 : number(most); }  // (which leaves a sign as it is)
static void sound(uint32_t g, uint32_t n) {
  const float loud = (float[]){1, 0.1f, 1e-3f, 0, 1e-37f}[below(20) || plain ? below(3) : below(5)];
  for (uint32_t k = 0; k < n; k++) at(g)[k] = number(loud);
}
static uint32_t floats(uint32_t n) {
  const uint32_t g = room(4 * n);
  return sound(g, n), g;
}
static void start(void) {
  used = 0, memset(RC32_H(memory), 0, ROOM);
  plain = !below(3), odd = plain || !below(4) ? 0 : 2 + (int)below(6);
  // What becomes of denormals is the thread's setting: the sound engine's makes nothing of those that come out
  // (0x1a458b0). Here also what a thread starts with, and nothing of those that go in too
  rc_ldmxcsr(C, plain || below(2) ? 0x9f80 : below(2) ? 0x1f80 : 0x9fc0);
}

// The call both ways from the same memory, then with the check on
typedef struct { const char *what; uint32_t fn; double took[2]; uint64_t units, native, all; } kind;
static void both_ways(kind *k, uint32_t self, const uint32_t *a, int args, uint64_t units, uint64_t no) {
  const uint32_t in[8] = {[ECX] = self};
  memcpy(before, RC32_H(memory), used);
  const rc_fn f = rc32_lookup(k->fn);
  const int calls = plain ? 8 : 1;  // (one after another: each goes on from the one before)
  for (int s = 0; s < 2; s++) {
    double best = 1e9;
    for (int again = 0; again < (plain ? 3 : 1); again++) {
      memcpy(RC32_H(memory), before, used);
      w32_native_reverb.mode = s ? W32_NATIVE : W32_GAMES_OWN;
      const double t = now();
      for (int call = 0; call < calls; call++) run(f, in, a, args, args, KEPT, k->what, no);
      best = fmin(best, now() - t);
    }
    if (plain) k->took[s] += best;
    memcpy(after[s], RC32_H(memory), used);
  }
  if (plain) k->units += units * (uint64_t)calls;
  if (!same_floats(after[0], after[1], (int)used / 4)) differ(k->what, no);
  memcpy(RC32_H(memory), before, used);
  w32_native_reverb.mode = W32_BOTH;
  for (int call = 0; call < calls; call++, k->all++) {
    const uint64_t compared = w32_native_reverb.calls;
    run(f, in, a, args, args, KEPT, k->what, no);
    k->native += w32_native_reverb.calls != compared;  // (else the native one has handed it to the game's own)
  }
  if (w32_native_reverb.bad) differ("the game's check finds something", no), w32_native_reverb.bad = 0;
  if (!same_floats(RC32_H(memory), after[0], (int)used / 4)) differ("the game's with the check on", no);
  checks++;
}
static uint32_t samples(void) { return plain || below(3) ? 256 : below((uint32_t[]){12, 300, MOST + 1}[below(3)]); }
// Now and then where the other is, or a little further: what goes into what is still to be read
static uint32_t near(uint32_t other, uint32_t n) {
  return plain || below(3) ? floats(n) : other + 16 * below(6);
}

static kind networks = {"RoomVerb's network", 0x1a3d420, {0}, 0, 0, 0};
static void network_made(uint32_t self) {
  for (uint32_t i = 0; i < 4; i++) {
    const uint32_t length = plain || below(4) ? 300 + below(3000) : 1 + below(64);
    wr(self + 12 * i, length), wr(self + 12 * i + 4, floats(length)), wr(self + 12 * i + 8, below(length + 1));
    const float pole = 0.9f * (float)below(1000) / 1000;
    *at(self + 0x30 + 12 * i) = number(0.5f);
    *at(self + 0x34 + 12 * i) = odd ? factor(1) : 0.9f * (1 - pole);
    *at(self + 0x38 + 12 * i) = odd ? -factor(1) : -pole;
  }
}
static void a_network(uint64_t no) {
  start();
  const uint32_t self = room(0x60), n = samples(), in = floats(n + 40), out = below(8) ? near(in, n + 1) : in;
  network_made(self);
  both_ways(&networks, self, (uint32_t[]){in, out, n}, 3, n, no);
}

static kind reflections = {"RoomVerb's reflections", 0x1a3ccd0, {0}, 0, 0, 0};
static void reflections_made(uint32_t self) {
  const uint32_t whole = plain || below(16) ? 4 : 1;  // (all in fours, as the game has them)
  const uint32_t length = whole * (plain || below(4) ? 300 + below(3000) : 2 + below(100));
  const uint32_t line = floats(length + 2 * MOST);
  wr(self, length), wr(self + 4, line), wr(self + 8, whole * below(length / whole));
  for (uint32_t c = 0; c < 2; c++) {
    uint16_t *from = (uint16_t *)RC32_H(self + 0x20c + 0x80 * c), *first = (uint16_t *)RC32_H(self + 0x30c + 2 * c);
    const uint32_t count = plain ? 32 + below(33) : 1 + below(below(4) ? 64 : 6);
    uint32_t sorted[64], k = below(count);
    for (uint32_t i = 0; i < count; i++) {  // the nearest to the end first, some of them the same
      uint32_t place = whole * below(length / whole), j = i;
      if (!below(8)) place = rd(self + 8) + whole * below(20), place = place < length ? place : 0;
      for (; j && sorted[j - 1] < place; j--) sorted[j] = sorted[j - 1];
      sorted[j] = place;
    }
    first[0] = (uint16_t)k, first[2] = (uint16_t)count;
    for (uint32_t i = 0; i < count; i++, k = (k + 1) % count) from[k] = (uint16_t)sorted[i];
    if (!plain && !below(30)) from[below(count)] = (uint16_t)(whole * below(length / whole));  // (out of order)
    for (uint32_t i = 0; i < count; i++) at(self + 12 + 0x100 * c)[i] = number(0.3f);
  }
}
static void a_reflection(uint64_t no) {
  start();
  const uint32_t self = room(0x314), n = samples(), in = floats(n + 80);
  const uint32_t left = below(10) ? near(in, n + 80) : in, right = below(10) ? near(in, n + 80) : in;
  reflections_made(self);
  both_ways(&reflections, self, (uint32_t[]){in, left, right, n}, 4, n, no);
}

// A line's place is now and then its end, as it may be before the first sample
static uint32_t lined(uint32_t self, uint32_t each) {
  const uint32_t length = plain || below(4) ? 300 + below(3000) : 1 + below(64);
  wr(self, length), wr(self + 4, floats(each * length)), wr(self + 8, below(16) ? below(length) : length);
  return length;
}
static uint32_t to_line(uint32_t self, uint32_t n) {  // what goes into a line, now and then lying in the line itself
  const uint32_t own = floats(n + 40);
  return plain || below(20) ? own : near(rd(self + 4) + 4 * rd(self + 8), n);
}
static kind allpasses = {"RoomVerb's all-pass", 0x1a3e3e0, {0}, 0, 0, 0}, delays = {"a delay", 0x1a3c820, {0}, 0, 0, 0};
static void an_allpass(uint64_t no) {
  start();
  const uint32_t self = room(16), n = samples();
  lined(self, 2), *at(self + 12) = number(0.9f);
  both_ways(&allpasses, self, (uint32_t[]){to_line(self, n), n}, 2, n, no);
}
static void a_delay(uint64_t no) {
  start();
  const uint32_t self = room(12), n = samples();
  lined(self, 1);
  both_ways(&delays, self, (uint32_t[]){to_line(self, n), n}, 2, n, no);
}

static kind matrices = {"MatrixReverb's network", 0x1a17d30, {0}, 0, 0, 0};
static void a_matrix(uint64_t no) {
  start();
  const uint32_t self = room(0x1c4), settings = room(0x18), buffer = room(16), n = samples(), apart = n + below(3);
  wr(self + 8, settings), *at(settings + 12) = factor(1), *at(settings + 16) = factor(1);
  wr(settings + 20, below(20) ? 16 : below(4) ? below(20) : 0xfffffff0u);
  wr(buffer, floats(2 * apart + 1)), wr(buffer + 4, 3);
  *(uint16_t *)RC32_H(buffer + 12) = (uint16_t)apart, *(uint16_t *)RC32_H(buffer + 14) = (uint16_t)n;
  for (uint32_t k = 0x28; k < 0x34; k += 4) *at(self + k) = k < 0x30 ? factor(0.7f) : number(0.7f);
  if (below(3)) {
    const uint32_t length = plain || below(4) ? 300 + below(3000) : 1 + below(64), early = floats(length);
    wr(self + 0x18, early), wr(self + 0x1c, early + 4 * below(length)), wr(self + 0x20, early + 4 * length);
  }
  for (uint32_t g = 0; g < 4; g++) {
    const uint32_t length = plain || below(4) ? 300 + below(700) : 1 + below(64), first = floats(4 * length);
    wr(self + 0xb4 + 4 * g, first), wr(self + 0xc4 + 4 * g, first + 16 * below(length));
    wr(self + 0xd4 + 4 * g, first + 16 * length);
    for (uint32_t i = 0; i < 4; i++) wr(self + 0x74 + 16 * g + 4 * i, first + 16 * below(length) + 4 * i);
  }
  for (uint32_t k = 0; k < 16; k++) {
    const float pole = 0.5f * (float)below(1000) / 1000;
    *at(self + 0xf0 + 4 * k) = odd ? factor(1) : 0.9f * (1 - pole), *at(self + 0x130 + 4 * k) = odd ? factor(1) : pole;
    *at(self + 0x170 + 4 * k) = number(0.5f);
  }
  *at(self + 0x1b0) = number(1), *at(self + 0x1b4) = number(1), *at(self + 0x1b8) = odd ? factor(1) : 0.99f;
  *at(self + 0x1bc) = factor(1), *at(self + 0x1c0) = factor(1);
  both_ways(&matrices, self, &buffer, 1, n, no);
}

static kind filters = {"a filter", 0x1a0d120, {0}, 0, 0, 0}, singles = {"filter one by one", 0x1a0c7b0, {0}, 0, 0, 0};
static void filtered(kind *which, uint64_t no) {
  start();
  const uint32_t self = room(0xb0), n = samples(), in = floats(n + 4) + (plain ? 0 : 4 * below(4));
  for (uint32_t k = 0; k < 0xb0 / 4; k++) *at(self + 4 * k) = number(0.24f);
  both_ways(which, self, (uint32_t[]){in, n, 0}, 3, n, no);
}
static void a_filter(uint64_t no) { filtered(&filters, no); }
static void a_single(uint64_t no) { filtered(&singles, no); }

static kind levels = {"a constant level taken out", 0x1a0e860, {0}, 0, 0, 0};
static kind levels_gain = {"and with a gain", 0x1a0e940, {0}, 0, 0, 0};
static void levelled(kind *which, int gain, uint64_t no) {
  start();
  const uint32_t self = room(12), n = samples();
  const uint32_t from = floats(n + 40);  // (behind its own numbers; now and then over them)
  uint32_t a[3] = {plain || below(40) ? from : near(self, n + 4), n};
  *at(self) = number(1), *at(self + 4) = number(1), *at(self + 8) = odd ? factor(1) : 0.9f + 0.0999f * number(1);
  *at(memory + ROOM - 4) = factor(2), a[2] = rd(memory + ROOM - 4), wr(memory + ROOM - 4, 0);
  both_ways(which, self, a, 2 + gain, n, no);
}
static void a_level(uint64_t no) { levelled(&levels, 0, no); }
static void a_level_gain(uint64_t no) { levelled(&levels_gain, 1, no); }

static kind ramps = {"a channel mixed in", 0x1a8fa60, {0}, 0, 0, 0};
static kind products = {"a spectrum's product", 0x1a03d60, {0}, 0, 0, 0};
static void a_ramp(uint64_t no) {
  start();
  const uint32_t self = room(16), n = samples(), from = floats(n + 40), to = below(20) ? near(from, n + 8) : from;
  const float step = number(1.0f / 256), loud = number(1);
  uint32_t a[4] = {from, to};
  memcpy(a + 2, &loud, 4), memcpy(a + 3, &step, 4);
  if (!plain && !below(3)) a[3] = below(2) << 31;
  if (!plain && !below(9)) a[2] = below(2) << 31;
  *(uint16_t *)RC32_H(self) = (uint16_t)n;
  both_ways(&ramps, self, a, 4, n, no);
}
static void a_product(uint64_t no) {
  start();
  const uint32_t self = room(16), n = samples(), one = floats(2 * n + 40), other = below(20) ? floats(2 * n + 4) : one;
  *(uint8_t *)RC32_H(self) = (uint8_t)(below(3) > 0);  // (whether the processor has SSE3)
  both_ways(&products, self, (uint32_t[]){near(one, 2 * n + 4), one, other, n}, 4, n, no);
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM), before = malloc(ROOM), after[0] = malloc(ROOM), after[1] = malloc(ROOM);
  if (!memory || !before || !after[0] || !after[1]) fprintf(stderr, "no memory\n"), exit(2);
  static struct { kind *k; void (*one)(uint64_t); } const every[] = {
      {&networks, a_network}, {&reflections, a_reflection}, {&allpasses, an_allpass}, {&delays, a_delay},
      {&matrices, a_matrix}, {&filters, a_filter}, {&singles, a_single}, {&levels, a_level},
      {&levels_gain, a_level_gain}, {&ramps, a_ramp}, {&products, a_product}};
  const char *only = getenv("COMPARE_ONLY");  // a part of a name
  for (size_t e = 0; e < sizeof every / sizeof *every; e++) {
    kind *k = every[e].k;
    if (only && !strstr(k->what, only)) continue;
    for (int r = 0; r < rounds; r++) every[e].one((uint64_t)r);
    printf("%s, a sample: the game's own %.2f ns, native %.2f (%llu of %llu calls)\n", k->what,
           k->took[0] * 1e9 / (double)k->units, k->took[1] * 1e9 / (double)k->units, (unsigned long long)k->native,
           (unsigned long long)k->all);
  }
}
