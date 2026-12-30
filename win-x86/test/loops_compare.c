// Learn & Play's native loops (win-x86/shims/win32_loops.c) held to the game's own code, translated, in one process:
// each of the functions they are in called twice with the same memory, once as the game has it and once with the loop's
// native form, and all of the memory compared. engine_compare.h has how it is started.
//
// The crowd's sprites come in order but for a few, or in none; the strings' stretches at every distance from each other
// that the game tells apart; the sounds with steps of every size; the shop's packs with and without an answer they wait
// for, and with ones it hasn't got.
#include "engine_compare.h"
#include "rc_mid.h"
#include "win32_native.h"

extern w32_native w32_native_loops;
void w32_loops_init(void);

#define ROOM (1u << 20)
static uint32_t memory, at;
static uint8_t *was, *own;
static uint32_t block(uint32_t n) {
  const uint32_t g = at;
  at = (at + n + 15) & ~15u;
  if (at > memory + ROOM) fprintf(stderr, "too little memory\n"), exit(2);
  memset(RC32_H(g), 0, n);
  return g;
}
static double spent[2];
static uint64_t cases;
// The function at g by both, on the same memory. text: what is compared
static void both(uint32_t g, const uint32_t in[8], const uint32_t *a, int n, int pops, const char *text, uint64_t no) {
  const uint32_t all = (at - memory + 63) & ~63u;
  const rc_fn f = rc32_lookup(g);
  uint32_t r[2];
  memcpy(was, RC32_H(memory), all);
  for (int s = 0; s < 3; s++) {  // the game's own, native, and the game's own with the check of the native one
    memcpy(RC32_H(memory), was, all);
    w32_native_loops.mode = s == 0 ? W32_GAMES_OWN : s == 1 ? W32_NATIVE : W32_BOTH;
    const double t = now();
    r[s & 1] = run(f, in, a, n, pops, KEPT, text, no);
    if (s < 2) spent[s] += now() - t;
    if (!s) memcpy(own, RC32_H(memory), all);
    else if (memcmp(own, RC32_H(memory), all)) {
      differ(text, no);
      for (uint32_t k = 0; k < all && fails < 8; k += 4)
        if (memcmp(own + k, RC32_H(memory + k), 4)) {
          fprintf(stderr, "  at %x of %x: %08x, native %08x\n", k, all, *(uint32_t *)(own + k), rd(memory + k));
          break;
        }
    }
    checks++;
  }
  if ((uint8_t)r[0] != (uint8_t)r[1]) differ(text, no);
  if (w32_native_loops.bad) differ("the game's check finds something", no), w32_native_loops.bad = 0;
  cases++;
}
static void told(const char *what) {
  printf("%-22s %llu cases; the game's %.1f us, native %.1f us each\n", what, (unsigned long long)cases,
         spent[0] * 1e6 / (double)cases, spent[1] * 1e6 / (double)cases);
  cases = 0, spent[0] = spent[1] = 0;
}

// --- the crowd's sprites (0x138a930) ---
static int by_draw_order(const void *x, const void *y) {
  const uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
  const uint32_t la = rd(a + 0x1c) >> 28, lb = rd(b + 0x1c) >> 28;
  const uint32_t ma = rd(a + 0xc), mb = rd(b + 0xc), oa = ma ? rd(ma + 0x854) : 5, ob = mb ? rd(mb + 0x854) : 5;
  const uint32_t pa = rd(a + 0x1c) & 0x4000000 ? rd(rd(a + 0x10) + 0x24) : 0,
                 pb = rd(b + 0x1c) & 0x4000000 ? rd(rd(b + 0x10) + 0x24) : 0;
  const float fa = *(float *)RC32_H(a), fb = *(float *)RC32_H(b);
  return la != lb   ? (la > lb ? -1 : 1)
         : oa != ob ? (oa < ob ? -1 : 1)
         : ma != mb ? (ma > mb ? -1 : 1)
         : pa != pb ? (pa > pb ? -1 : 1)
         : fa > fb  ? -1
                    : fa < fb;
}
static void sprites(uint64_t no, int sorted) {
  at = memory;
  const uint32_t crowd = block(0x1e100), all = block(2049 * 32), materials = block(8 * 0x900),
                 pictures = block(16 * 0x40);
  const int kinds = 1 + (int)below(4);
  *(uint8_t *)RC32_H(crowd + 0xc) = below(20) != 0;
  for (uint32_t k = 0; k < 8; k++) wr(materials + k * 0x900 + 0x854, below(4) + 3);
  for (uint32_t k = 0; k < 16; k++) wr(pictures + k * 0x40 + 0x24, below(5));
  for (uint32_t k = 0; k < 2048; k++) {
    const uint32_t s = all + 32 * k;
    *(float *)RC32_H(s) = below(200) ? (float)below(5000) / 10 : NAN;
    wr(s + 4, rnd()), wr(s + 8, rnd()), wr(s + 0x14, 0x3f800000), wr(s + 0x18, 0x3f000000);
    wr(s + 0xc, below(6) ? materials + below((uint32_t)kinds) * 0x900 : 0);
    wr(s + 0x10, pictures + below(16) * 0x40);
    wr(s + 0x1c, (below((uint32_t)kinds) << 28) | (rnd() & 0x0fffffff));
  }
  if (sorted) {
    static uint32_t order[2048];
    static uint8_t copy[2048 * 32];
    for (uint32_t k = 0; k < 2048; k++) {
      if (isnan(*(float *)RC32_H(all + 32 * k))) wr(all + 32 * k, 0);
      order[k] = all + 32 * k;
    }
    qsort(order, 2048, 4, by_draw_order);
    for (uint32_t k = 0; k < 2048; k++) memcpy(copy + 32 * k, RC32_H(order[k]), 32);
    memcpy(RC32_H(all), copy, sizeof copy);
    for (uint32_t n = below(6); n--;) *(float *)RC32_H(all + 32 * below(2048)) = (float)below(5000) / 10;
  }
  wr(crowd + 0x1e0cc, all);
  both(0x138a930, (const uint32_t[8]){0}, &crowd, 1, 1, "the crowd's order", no);
}

// --- the strings' stretches (0xfe2520: the first of its lists has the one entry that lets it come to them) ---
static uint32_t tree(uint32_t header, uint32_t up, const uint32_t *nodes, int from, int to) {
  if (from >= to) return 0;
  const int m = from + (int)below((uint32_t)(to - from));
  wr(nodes[m] + 4, up);
  wr(nodes[m] + 8, tree(header, nodes[m], nodes, from, m));
  wr(nodes[m] + 0xc, tree(header, nodes[m], nodes, m + 1, to));
  return nodes[m];
}
static void strings(uint64_t no) {
  at = memory;
  const uint32_t self = block(0x20), info = block(0x100), list = block(0x100), entry = block(0x18), map = block(0x20);
  wr(self + 0xc, info), wr(info + 0x78, list), wr(list + 4, 1), wr(list + 0x64, entry), wr(list + 0x68, entry + 0x18);
  *(float *)RC32_H(entry + 4) = 100;
  uint32_t nodes[8];
  const int n = (int)below(8), many = 1 + (int)below(no % 20 ? 12 : 400), step = 1 + (int)below(4);
  for (int k = 0; k < n; k++) nodes[k] = block(0x20), *(uint8_t *)RC32_H(nodes[k] + 0x10) = (uint8_t)k;
  wr(map + 4, tree(map, map, nodes, 0, n)), wr(map + 8, n ? nodes[0] : map), wr(map + 0xc, n ? nodes[n - 1] : map);
  for (int k = 0; k < n; k++) {
    const int m = (int)below((uint32_t)many + 1);
    const uint32_t spans = block(12 * (uint32_t)m + 12);
    float t = (float)below(10) / 10;
    for (int i = 0; i < m; i++) {
      float *s = RC32_H(spans + 12 * (uint32_t)i);
      t += (float)below(12) / 10 / (float)step;
      s[0] = t, s[1] = t + (float)below(8) / 10 / (float)step + (below(5) ? 0 : 1e-6f);
      if (!below(300)) wr(spans + 12 * (uint32_t)i + 4 * below(2), odd_float(3));
      if (!below(40)) s[1] = s[0] - (float)below(20) / 20;  // over before it begins: never in a song
      *(uint8_t *)(s + 2) = below(3) != 0, ((uint8_t *)(s + 2))[1] = below(3) != 0;
      if (below(4)) t = s[1];
    }
    wr(nodes[k] + 0x14, spans), wr(nodes[k] + 0x18, spans + 12 * (uint32_t)m),
        wr(nodes[k] + 0x1c, spans + 12 * (uint32_t)m);
  }
  const float from = 1, to = 2;
  uint32_t a[3];
  memcpy(a, &from, 4), memcpy(a + 1, &to, 4), a[2] = map;
  both(0xfe2520, (const uint32_t[8]){self}, a, 3, 3, "the strings' stretches", no);
}

// --- a sound's peaks (0x1096280, with nothing new in its rings) ---
static void sound(uint64_t no) {
  at = memory;
  const uint32_t s = block(0x80), n = no % 3 ? below(40) : below(5000), style = below(6);
  wr(s + 0x50, n);
  for (uint32_t c = 0; c < 2; c++) {
    const uint32_t samples = block(4 * n + 16);
    wr(s + 0x40 + 4 * c, samples);
    fill(samples, (int)n, (int)style);
    if (below(2))
      for (uint32_t k = 1; k < n; k += 1 + below(3)) wr(samples + 4 * k, rd(samples + 4 * k - 4));  // flat places
  }
  both(0x1096280, (const uint32_t[8]){0}, &s, 1, 1, "a sound's peaks", no);
}

// --- the shop's answers (0x145b180) ---
static uint64_t m_let_go(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, (void)self, (void)a; return 0; }
static uint32_t steam_vtable(void) {
  static uint32_t vtable;
  if (vtable) return vtable;
  vtable = w32_galloc(0x100);
  for (uint32_t k = 0; k < 0x100; k += 4) wr(vtable + k, w32_hostfn_new("let go", W32_THISCALL, 1, m_let_go, 0));
  wr(vtable + 0x70, 0x1448360), wr(vtable + 0x68, 0x1448330);
  return vtable;
}
// n packs, m of them asked for. offline: as it is with no connection, where every request has the number -1
static void shop(uint64_t no, uint32_t n, uint32_t m, int offline, int odd) {
  at = memory;
  const uint32_t s = block(0x80), steam = block(0x100), asked = block(0x40);
  const uint32_t packs = block(0x3c * n + 4), requests = block(4 * m + 4);
  const int answered = odd && !below(3);
  wr(s + 0x10, !odd || below(10)), wr(s + 0x18, packs), wr(s + 0x1c, packs + 0x3c * n);
  wr(s + 0x28 + 0x10, s + 0x28), wr(s + 0x28 + 0x14, s + 0x28 + 0x10);  // an empty string
  wr(steam, steam_vtable()), wr(steam + 0xa8, !odd || below(20) ? asked : 0);
  *(uint8_t *)RC32_H(steam + 0xc8) = !odd || below(20);
  wr(asked + 0x18, requests), wr(asked + 0x1c, requests + 4 * m);
  for (uint32_t k = 0; k < m; k++) {
    if (odd && !below(12)) continue;
    const uint32_t r = block(0x50);
    wr(requests + 4 * k, r), wr(r, offline ? 0xffffffff : 1 + below(80));
    *(uint8_t *)RC32_H(r + 4) = answered && !below(8);
    wr(r + 8 + 0x10, r + 8 + 3), wr(r + 8 + 0x14, r + 8 + 0x10), wr(r + 8, 0x00636261);  // its answer: "abc"
  }
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t p = packs + 0x3c * k;
    wr(p + 0x20, !odd || below(5) ? offline ? 0xffffffff : 1 + below(90) : 0);
    wr(p + 0x24 + 0x10, p + 0x24), wr(p + 0x24 + 0x14, p + 0x24 + 0x10);
  }
  wr(RC_ADDR(steam_connection), steam);
  both(0x145b180, (const uint32_t[8]){[EDI] = s}, 0, 0, 0, "the shop's answers", no);
}

void compare_all(int rounds) {
  w32_loops_init();
  memory = rc32_alloc(ROOM + 4096), was = malloc(ROOM + 4096), own = malloc(ROOM + 4096);
  if (!memory || !was || !own) fprintf(stderr, "no memory\n"), exit(2);
  for (int k = 0; k < rounds; k++) sprites((uint64_t)k, 1);
  told("the crowd's order");
  for (int k = 0; k < rounds / 3; k++) sprites((uint64_t)k, 0);
  told("... of a new crowd");
  for (int k = 0; k < 10 * rounds; k++) strings((uint64_t)k);
  told("the strings' stretches");
  for (int k = 0; k < 10 * rounds; k++) sound((uint64_t)k);
  told("a sound's peaks");
  for (int k = 0; k < 10 * rounds; k++) {
    const uint32_t n = below(60), m = below(60);
    shop((uint64_t)k, n, m, (int)below(2), 1);
  }
  told("the shop's answers");
  for (uint32_t n = 200; n <= 1600; n *= 2) {
    char what[40];
    for (int k = 0; k < 10; k++) shop(n, n, n, 1, 0);
    snprintf(what, sizeof what, "... %u packs, offline", n);
    told(what);
  }
}
