// A JSON object's members put in place natively (win-x86/shims/win32_json.c: json_members_turn) held to the game's own
// code, translated, in one process: the same deque of pairs given to both, and all of the memory compared, the keys'
// and values' counts with it. engine_compare.h has how it is started.
//
// The deques are of every size, their blocks anywhere, their first pair at every place, with pairs that have no key or
// no value, and the same key or value twice. The turn is mostly by one pair, as the game asks for it, and else by any
// number, none and all among them.
#include "engine_compare.h"

void RC_WFN(json_members_turn)(rc_ctx *c);
#define TURN 0x1405b80u
#define KEY_REFS 0x1cu
static uint64_t ups, downs;
static uint64_t m_up(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, ups++;
  wr(self + 4, rd(self + 4) + 1);
  return 0;
}
static uint64_t m_down(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, downs++;
  wr(self + 4, rd(self + 4) - 1);
  if (!rd(self + 4)) differ("a value nobody holds", self);
  return 0;
}

#define THINGS 0x40u
static uint32_t memory, at, vtable;
static uint32_t block(uint32_t n) {
  const uint32_t g = at;
  at = (at + n + 15) & ~15u;
  memset(RC32_H(g), 0, n);
  return g;
}
static double spent[2];
static uint64_t turned[2];
static void one(uint64_t no, uint32_t most, int by_one) {
  static uint8_t *was, *own;
  const uint32_t room = 64u << 20;
  if (!was) was = malloc(room), own = malloc(room);
  at = memory;
  const uint32_t n = below(most + 1), blocks = n / 2 + 1 + below(4), first = below(2 * blocks);
  const uint32_t deque = block(0x14), map = block(4 * blocks), things = block(THINGS * (2 * n + 2));
  // the blocks in an order of their own
  const uint32_t pairs = block(16 * blocks);
  for (uint32_t b = 0; b < blocks; b++) wr(map + 4 * b, pairs + 16 * b);
  for (uint32_t b = blocks; b > 1; b--) {
    const uint32_t j = below(b), x = rd(map + 4 * b - 4);
    wr(map + 4 * b - 4, rd(map + 4 * j)), wr(map + 4 * j, x);
  }
  wr(deque + 4, map), wr(deque + 8, blocks), wr(deque + 0xc, first), wr(deque + 0x10, n);
  for (uint32_t k = 0; k < n; k++) {
    uint32_t b = (first + k) >> 1;
    if (blocks <= b) b -= blocks;
    const uint32_t p = rd(map + 4 * b) + 8 * ((first + k) & 1);
    const uint32_t key = below(12) ? things + THINGS * below(n + 1) : 0;
    const uint32_t value = below(12) ? things + THINGS * (n + 1 + below(n + 1)) : 0;
    if (key) wr(key + KEY_REFS, rd(key + KEY_REFS) + 1);
    if (value) wr(value, vtable), wr(value + 4, rd(value + 4) + 1);
    wr(p, key), wr(p + 4, value);
  }
  *(uint8_t *)RC32_H(RC_ADDR(json_keys_shared)) = (uint8_t)below(2);
  const uint32_t middle = by_one && n > 1 ? (below(2) ? 1 : n - 1) : below(n + 1), all = at - memory;
  const uint32_t a[6] = {deque, first, deque, first + middle, deque, first + n};
  memcpy(was, RC32_H(memory), all);
  const rc_fn f[2] = {RC_WFN(json_members_turn), rc32_lookup(TURN)};
  for (int s = 0; s < 2; s++) {
    memcpy(RC32_H(memory), was, all);
    const double t = now();
    run(f[s], (uint32_t[8]){0}, a, 6, 0, KEPT, "the registers", no);
    spent[s] += now() - t;
    if (!s) memcpy(own, RC32_H(memory), all);
    else if (memcmp(own, RC32_H(memory), all)) differ("the members", no);
  }
  turned[n > 1 && (middle == 1 || middle == n - 1)]++, checks++;
}

void compare_all(int rounds) {
  memory = rc32_alloc((64u << 20) + 4096), vtable = w32_galloc(8);
  if (!memory) fprintf(stderr, "no memory\n"), exit(2);
  const uint32_t lock = w32_galloc(0x40);  // the keys' (json_key_lock), which the game makes with its first key
  memset(RC32_H(lock), 0, 0x40), wr(RC_ADDR(json_key_lock), lock);
  wr(vtable, w32_hostfn_new("up", W32_THISCALL, 0, m_up, 0));
  wr(vtable + 4, w32_hostfn_new("down", W32_THISCALL, 0, m_down, 0));
  for (int k = 0; k < 10 * rounds; k++) one((uint64_t)k, k & 1 ? 40 : 400, below(4) != 0);
  printf("%llu turns by one pair, %llu by any number; counts up %llu, down %llu\n", (unsigned long long)turned[1],
         (unsigned long long)turned[0], (unsigned long long)ups, (unsigned long long)downs);
  spent[0] = spent[1] = 0;
  for (int k = 0; k < 40; k++) one((uint64_t)k, 6000, 1);
  printf("objects of up to 6000 members: the game's own %.1f us, native %.2f us a turn\n", spent[0] * 1e6 / 40,
         spent[1] * 1e6 / 40);
}
