// The searches for the scene's things done natively (win-x86/shims/win32_things.c) held to the game's own code,
// translated, in one process, on the same made-up trees. engine_compare.h has how it is started; THINGS_NO_TIMES=1
// leaves out the times.
//
// A tree has none to some hundred nodes, balanced or not, at places all over a stretch of memory, with keys that are
// anything, next to each other, or at the edges. What is looked for is there, is next to what is there, or is anything.
// An entity has a class with a tree of properties and values of its own for some of them, and this test's functions in
// the place of the values' and the entity's methods, which write down each call and change something now and then. The
// answer, the registers, the calls and all of the memory have to be the same afterwards.
#include "engine_compare.h"
#include "win32_native.h"

extern w32_native w32_native_things;

#define ROOM (1u << 20)   // for the times
#define SMALL (1u << 16)  // for everything else: the things' own places, and from BLOCKS on the trees' nodes
#define BLOCKS 0x4000u
#define ENTITY 0x40u
#define CLASS 0x200u
#define VALUES 0x400u  // what the values are: a vtable, a word or two; 0x20 bytes each
#define NVALUES 64u
#define TO_SET 0xe00u
#define OUT 0xf00u
#define TEXTS 0x1000u  // the names' texts, as far as BLOCKS
#define WHATS 0x2000u  // what the properties are; 0x80 bytes each
#define NWHATS 64u
static uint32_t memory;
static uint8_t *before;

// --- made-up trees ---
#define MOST 600u
static uint32_t places[ROOM / 32], next_place;  // the blocks of 32 bytes, in no order
static uint32_t nplaces;
static void places_mixed(uint32_t room) {
  const uint32_t n = nplaces = (room - BLOCKS) / 32;
  for (uint32_t k = 0; k < n; k++) places[k] = memory + BLOCKS + 32 * k;
  for (uint32_t k = n - 1; k; k--) {
    const uint32_t j = below(k + 1), t = places[k];
    places[k] = places[j], places[j] = t;
  }
}
static uint32_t wide_at;  // not 0: blocks of 64 bytes from there on
static uint32_t block(void) {
  if (wide_at) return wide_at += 64, wide_at - 64;
  const uint32_t g = places[next_place++ % nplaces];
  for (uint32_t k = 0; k < 32; k += 4) wr(g + k, rnd());
  return g;
}
static int repeats;  // a key may come more than once
typedef struct { uint32_t head, n, key[MOST][2], node[MOST]; } tree;
static int by_key(const void *x, const void *y) {
  const uint32_t *a = x, *b = y;
  return a[1] != b[1] ? (a[1] < b[1] ? -1 : 1) : a[0] != b[0] ? (a[0] < b[0] ? -1 : 1) : 0;
}
static uint32_t a_number(int style) {
  static const uint32_t edge[] = {0, 1, 2, 0x7ffffffe, 0x7fffffff, 0x80000000, 0x80000001, 0xfffffffe, 0xffffffff};
  return style == 0 ? rnd() : style == 1 ? below(1000) : style == 2 ? edge[below(9)] : a_number((int)below(3));
}
// from .. to of the tree's nodes under `parent`: the subtree's top. A node: colour, parent, less, greater, key, value.
// `depth`: how many levels are left to the last, whose nodes are red (0) and all others black, as the game's own trees
// may be coloured; below 0: a lopsided tree, which has no such colours
static uint32_t subtree(tree *t, uint32_t from, uint32_t to, uint32_t parent, int depth) {
  if (from == to) return 0;
  const uint32_t m = depth < 0 ? from + below(to - from) : from + (to - from) / 2, g = t->node[m];
  wr(g, (rd(g) & ~0xffu) | (depth != 1 || parent == t->head));
  wr(g + 4, parent);
  wr(g + 8, subtree(t, from, m, g, depth < 0 ? depth : depth - 1));
  wr(g + 12, subtree(t, m + 1, to, g, depth < 0 ? depth : depth - 1));
  return g;
}
// A tree under `head`, its keys of `words` words (the first the low one)
static void a_tree(tree *t, uint32_t head, uint32_t n, int words, int style, int balanced) {
  t->head = head;
  for (uint32_t k = 0; k < n; k++) t->key[k][0] = a_number(style), t->key[k][1] = words == 2 ? a_number(style) : 0;
  if (words == 2 && below(2)) for (uint32_t k = 0; k < n; k++) t->key[k][1] = below(3);
  qsort(t->key, n, sizeof *t->key, by_key);
  uint32_t m = 0;
  for (uint32_t k = 0; k < n; k++)
    if (!m || repeats || by_key(t->key[m - 1], t->key[k])) memmove(t->key[m++], t->key[k], sizeof *t->key);
  t->n = n = m;
  int depth = 0;
  while (m) depth++, m /= 2;
  for (uint32_t k = 0; k < n; k++) {
    t->node[k] = block();
    for (int w = 0; w < words; w++) wr(t->node[k] + 0x10 + 4 * (uint32_t)w, t->key[k][w]);
  }
  wr(head, rd(head) & ~0xffu);
  wr(head + 4, subtree(t, 0, n, head, balanced || below(3) ? depth : -1));
  wr(head + 8, n ? t->node[0] : head);
  wr(head + 12, n ? t->node[n - 1] : head);
  wr(head + 16, n);
}
static uint32_t how_many(void) {
  return below(4) ? below(12) : below(3) ? below(80) : below(MOST);
}
static uint32_t to_look_for(const tree *t, int style, uint32_t *high) {
  const uint32_t k = t->n ? below(t->n) : 0;
  *high = t->n ? t->key[k][1] : a_number(style);
  if (!t->n || !below(4)) return a_number(style);
  if (!below(6)) *high += below(3) - 1;
  return t->key[k][0] + (below(3) ? 0 : below(3) - 1);
}

// --- a call both ways, then with the check on --------------------------------------------------------------------
enum { FIND, PLACE, KEPT_AT, IDS, NAMES, OF_TYPE, VALUE, CURRENT, GET, PUT, SET, SET_TWO, HAND_OUT, BOX, OBJECT, HELD,
       KINDS };
static const char *const what[KINDS] = {
    "a property looked for", "a number's place", "what is kept under a number", "the entry of an id",
    "the entry of a name", "a property of a type", "an entity's value", "a value to read",
    "a property read", "a property put", "a property set", "one set by two words", "an event handed out",
    "a box with a point", "an object's place", "an id's thing held"};
static uint64_t found[KINDS], calls[KINDS], made;

// The methods' calls written down
static struct { uint32_t which, self, a[4], seen; } logged[3][40];
static int nlogged[3], way;
static uint32_t answer, change;  // what a value's method answers, and what it changes
static uint32_t entity, class;

// A key's node, looked for by itself; 0: none
static uint32_t node_of(uint32_t head, uint32_t key) {
  uint32_t n = rd(head + 4);
  while (n && rd(n + 16) != key) n = rd(n + (rd(n + 16) < key ? 12 : 8));
  return n;
}
static int no_number(uint32_t bits) { return (bits & 0x7fffffff) > 0x7f800000; }
static int mine(uint32_t g) { return g - memory < ROOM; }
// Each way's memory; `grown`: a tree that may get a node, which comes from the game's heap, at another address each
// time: a word that says where it is counts as the same
static void both_ways(int kind, rc_fn f, const uint32_t in[8], const uint32_t *a, int n, int pops, unsigned registers,
                      uint32_t grown, uint32_t key, uint64_t no) {
  uint32_t r[2][8], node[2] = {0, 0}, in_node[2][6];
  static uint32_t after[2][SMALL / 4];
  memcpy(before, RC32_H(memory), SMALL);
  for (way = 0; way < 3; way++) {
    if (way) memcpy(RC32_H(memory), before, SMALL);
    nlogged[way] = 0;
    w32_native_things.mode = (int[]){W32_GAMES_OWN, W32_NATIVE, W32_BOTH}[way];
    run(f, in, a, n, pops, KEPT, what[kind], no);
    if (way == 2) break;
    for (int k = 0; k < 8; k++) r[way][k] = (uint32_t)C->r[k];
    memcpy(after[way], RC32_H(memory), SMALL);
    if (!grown || !(node[way] = node_of(grown, key)) || mine(node[way])) node[way] = 0;
    else memcpy(in_node[way], RC32_H(node[way]), sizeof in_node[way]);
  }
  checks++, calls[kind]++, found[kind] += r[0][EAX] != 0, made += node[0] != 0;
  int same = !node[0] == !node[1] && nlogged[0] == nlogged[1] && nlogged[0] == nlogged[2];
  for (int k = 0; k < 8; k++) same &= r[0][k] == r[1][k] || !(registers >> k & 1);
  for (uint32_t k = 0; k < SMALL / 4 && same; k++)
    same = after[0][k] == after[1][k] || (kind == BOX && no_number(after[0][k]) && no_number(after[1][k])) ||
           (node[0] && after[0][k] == node[0] && after[1][k] == node[1]);
  // (a node: its colour is a byte, and what is beside that is whatever was there)
  if (same && node[0])
    same = !memcmp(in_node[0] + 1, in_node[1] + 1, 20) && (uint8_t)in_node[0][0] == (uint8_t)in_node[1][0];
  if (same) same = !memcmp(logged[0], logged[1], sizeof *logged[0] * (size_t)nlogged[0]) &&
                   !memcmp(logged[0], logged[2], sizeof *logged[0] * (size_t)nlogged[0]);
  if (!same) differ(what[kind], no);
  if (node[0]) memcpy(RC32_H(memory), before, SMALL);
}
#define ALL_REGISTERS 0xffu
#define ANY_ECX_EDX (0xffu & ~(1u << ECX | 1u << EDX))

void RC_FN(entity_property_find)(rc_ctx *c);
void RC_FN(entity_property_of_type)(rc_ctx *c);
void RC_FN(entity_property_value)(rc_ctx *c);
void RC_FN(entity_property_current)(rc_ctx *c);
void RC_FN(entity_property_get)(rc_ctx *c);
void RC_FN(events_hand_out)(rc_ctx *c);
void RC_FN(box_with_point)(rc_ctx *c);
void RC_FN(numbered_place)(rc_ctx *c);
void RC_FN(numbered_kept)(rc_ctx *c);
void RC_FN(by_object_place)(rc_ctx *c);
void RC_FN(scene_things_find)(rc_ctx *c);
void RC_FN(scene_thing_held)(rc_ctx *c);
void RC_FN(named_find)(rc_ctx *c);
void RC_FN(entity_property_put)(rc_ctx *c);
void RC_FN(entity_property_set)(rc_ctx *c);
void RC_FN(entity_property_set_two)(rc_ctx *c);

static void finds(uint64_t round) {
  static tree t;
  const int style = (int)below(4);
  next_place = below(nplaces);
  const uint32_t head = block();
  a_tree(&t, head, how_many(), 1, style, 0);
  for (int k = 0; k < 4; k++) {
    uint32_t in[8], high;
    for (int r = 0; r < 8; r++) in[r] = rnd();
    in[ECX] = head - RC_OFF(entity_properties_map), in[ESI] = to_look_for(&t, style, &high);
    both_ways(FIND, RC_FN(entity_property_find), in, 0, 0, 0, ALL_REGISTERS, 0, 0, round);
    in[ECX] = head - RC_OFF(numbered_kept_map);
    both_ways(KEPT_AT, RC_FN(numbered_kept), in, &in[ESI], 1, 1, ALL_REGISTERS, 0, 0, round);
  }
  a_tree(&t, head, how_many(), 1, style, 1);
  for (int k = 0; k < 4; k++) {
    uint32_t in[8], high;
    for (int r = 0; r < 8; r++) in[r] = rnd();
    in[EDX] = head, in[ESI] = memory + OUT;
    wr(memory + OUT, to_look_for(&t, style, &high));
    const uint32_t key = rd(memory + OUT);
    both_ways(PLACE, RC_FN(numbered_place), in, 0, 0, 0, node_of(head, key) ? ALL_REGISTERS : KEPT, head, key, round);
  }
  // by the address of an object, which the game counts itself into and out of
  a_tree(&t, head, how_many(), 1, 0, 0);
  for (int k = 0; k < 4; k++) {
    uint32_t in[8];
    for (int r = 0; r < 8; r++) in[r] = rnd();
    in[EAX] = head;
    const uint32_t object = below(8) ? memory + OUT + 0x20 + 4 * below(8) : 0, place = memory + OUT;
    for (uint32_t j = 0; j < 0x60; j += 4) wr(memory + OUT + j, 5);
    if (t.n && below(4)) {  // one of the keys is its address, or one just beside it
      uint32_t n = t.node[below(t.n)];
      const uint32_t near = object + below(3) - 1, less = rd(n + 8), more = rd(n + 12);
      if (!less && !more) wr(n + 16, near);
    }
    wr(place, object);
    both_ways(OBJECT, RC_FN(by_object_place), in, &place, 1, 1, KEPT | 1u << EAX, 0, 0, round);
  }
  // the ids: some of them more than once, as the function may be a map's that holds a key more than once
  repeats = !below(3);
  a_tree(&t, head, how_many(), 2, style, 0);
  repeats = 0;
  for (int k = 0; k < 4; k++) {
    uint32_t in[8], high;
    for (int r = 0; r < 8; r++) in[r] = rnd();
    in[EDX] = memory + OUT, in[ESI] = head;
    wr(memory + OUT, to_look_for(&t, style, &high)), wr(memory + OUT + 4, high);
    both_ways(IDS, RC_FN(scene_things_find), in, 0, 0, 0, ALL_REGISTERS, 0, 0, round);
    // the same one's thing, held: none, or one that so many have (one that nobody has any more is let go of by the
    // game's own, whose method that is)
    const uint32_t low = rd(memory + OUT);
    for (uint32_t j = 0; j < t.n; j++) wr(t.node[j] + 0x18, below(6) ? memory + VALUES + 0x20 * below(NVALUES) : 0);
    for (uint32_t j = 0; j < NVALUES; j++)
      wr(memory + VALUES + 0x20 * j, below(4) ? 1 + below(5) : 0xfffffff0u + below(15));
    in[EAX] = head - 0x20;
    both_ways(HELD, RC_FN(scene_thing_held), in, (uint32_t[]){memory + OUT + 8, low, high}, 3, 3,
              KEPT | 1u << EAX | 1u << EDX, 0, 0, round);
  }
}

// --- names: strings {the text or where it is, +0x10 where it ends, +0x14 the word before's address when it is in
// there}
static uint32_t text_at;  // the long ones' texts, one after another
static void a_string(uint32_t g, int style) {
  static const char *const begins[] = {"", "Highway", "highway_", "a_long_name_that_many_begin_with_"};
  uint8_t t[80];
  uint32_t n = 0;
  if (style < 3) for (const char *p = begins[below(4)]; *p; p++) t[n++] = (uint8_t)*p;
  for (uint32_t k = below(style ? 12 : 4); k; k--)
    t[n++] = (uint8_t)(style == 1 ? 'a' + below(2) : style == 2 ? below(3) * 0x7f + 1 : rnd());
  const int inside = n < 16 && below(4);
  const uint32_t from = inside ? g : text_at;
  if (!inside) wr(g, from), text_at += n + 1 + below(4);
  memcpy(RC32_H(from), t, n), *(uint8_t *)RC32_H(from + n) = 0;
  wr(g + 0x10, from + n), wr(g + 0x14, inside ? g + 0x10 : g + 0x30 + below(64));
}
static int before_it(const void *x, const void *y) {  // the strings of two nodes, in their order
  const uint32_t a = *(const uint32_t *)x + 16, b = *(const uint32_t *)y + 16;
  const uint32_t p = rd(a + 0x14) == a + 0x10 ? a : rd(a), q = rd(b + 0x14) == b + 0x10 ? b : rd(b);
  const uint32_t n = rd(a + 0x10) - p, m = rd(b + 0x10) - q;
  const int o = memcmp(RC32_H(p), RC32_H(q), n < m ? n : m);
  return o ? o : n < m ? -1 : n > m;
}
static void names(uint64_t round) {
  static tree t;
  const int style = (int)below(4);
  next_place = 2 * below(nplaces / 2);
  text_at = memory + TEXTS;
  const uint32_t head = memory + ENTITY, name = memory + OUT;
  t.head = head, t.n = below(4) ? below(12) : below(100);
  // (nodes of 0x40 bytes, one after another)
  const uint32_t first = memory + BLOCKS + 0x40 * below(64);
  for (uint32_t k = 0; k < t.n; k++) t.node[k] = first + 0x40 * k, a_string(t.node[k] + 16, style);
  qsort(t.node, t.n, sizeof *t.node, before_it);
  int depth = 0;
  for (uint32_t m = t.n; m; m /= 2) depth++;
  wr(head + 4, subtree(&t, 0, t.n, head, below(3) ? depth : -1));
  for (int k = 0; k < 6; k++) {
    a_string(name, style);
    uint32_t in[8];
    for (int r = 0; r < 8; r++) in[r] = rnd();
    const uint32_t g = t.n && below(3) ? t.node[below(t.n)] + 16 : name;  // (one of those there, or another)
    both_ways(NAMES, RC_FN(named_find), in, (uint32_t[]){head, g}, 2, 2, ANY_ECX_EDX, 0, 0, round);
  }
}

// --- an entity, its class and its values ---
static uint32_t vtables[5];  // a value's, the entity's, an event's and its handlers', the events', a part's
static uint32_t ring, asked_by, busy;  // of the event handed out: its handlers, who asked, the count that is up
static void log_call(uint32_t which, uint32_t self, const uint32_t *a, int n) {
  if (nlogged[way] == 40) return;
  const int k = nlogged[way]++;
  memset(&logged[way][k], 0, sizeof logged[way][k]);
  logged[way][k].which = which, logged[way][k].self = self;
  memcpy(logged[way][k].a, a, 4 * (size_t)n);
  uint32_t h = 2166136261u;  // (the entity and the values as they are now)
  for (uint32_t g = ENTITY; g < OUT; g += 4) h = (h ^ (g - ENTITY - 0x8 < 0x14 ? 0 : rd(memory + g))) * 16777619u;
  logged[way][k].seen = h;
}
static uint64_t m_set(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(1, self, a, 2);
  wr(self + 4, rd(a[1]));
  if (change == 1) wr(entity, vtables[0]);  // (the entity is another kind of thing now: its method is that one's)
  if (change == 2) wr(entity + RC_OFF(entity_class), 0);
  return answer;
}
static uint64_t m_set_two(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(2, self, a, 3);
  wr(self + 4, a[1]), wr(self + 8, a[2]);
  if (change == 1) wr(entity, vtables[0]);
  return answer;
}
static uint64_t m_changed(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(3, self, a, 2);
  return rnd() | 1;  // (nobody looks at it)
}
static uint64_t m_changed_other(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(4, self, a, 2);
  return 5;
}
static uint64_t m_get(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(6, self, a, 2);
  wr(a[1], rd(self + 4));
  return answer;
}
static uint64_t m_copy(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (the start value makes one for an entity)
  (void)c, (void)a, log_call(5, self, a, 0);
  return memory + VALUES + 0x20 * (self / 32 % NVALUES);
}
static uint64_t m_kind(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(7, self, a, 0);
  // (a handler and a kind that hand out events of their own leave the count as it was: here they don't, to see that it
  // is read again)
  if (change == 3) wr(busy, rd(busy) + 5), wr(asked_by + 8, asked_by);  // (and the first who asked is known already)
  return answer;
}
static uint64_t m_handle(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(8, self, a, 4);
  if (change == 1) wr(memory + OUT, rd(memory + OUT) + 1);  // (the id changes under way)
  if (change == 2) wr(rd(ring), ring);                      // (no handlers after the first any more)
  if (change == 3) wr(busy, rd(busy) + 1), wr(rd(ring) + 8, memory + VALUES + 0x20 * (rd(busy) % NVALUES));
  const uint32_t first = rd(asked_by + 8);
  if (change == 4 && first != asked_by) {  // (the first who asked is somebody else now, and the next is another too)
    wr(first + 0x10, rd(first + 0x10) + 1);
    wr(first + 0xc, 0);
  }
  return rnd();
}
static uint64_t m_catch_up(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, log_call(9, self, a, 0);
  if (change == 2) wr(self + RC_OFF(events_busy), 3);
  return 77;
}
static uint64_t m_part(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (somebody more, or less, holds the part)
  (void)c, log_call(10, self, a, 0);
  return rnd();
}
static uint64_t m_none(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, (void)self;
  differ("a method nothing calls", self - memory);
  return 0;
}
static void methods(void) {
  const uint32_t none = w32_hostfn_new("none", W32_THISCALL, 0, m_none, 0);
#define CELL(name, words) w32_hostfn_new(#name, W32_THISCALL, words, name, 0)
  for (int k = 0; k < 5; k++) {
    vtables[k] = w32_galloc(4 * 64);
    for (uint32_t s = 0; s < 64; s++) wr(vtables[k] + 4 * s, none);
  }
  wr(vtables[0] + 4 * RC_SLOT(entity_value_set), CELL(m_set, 2));
  wr(vtables[0] + 4 * RC_SLOT(entity_value_set_two), CELL(m_set_two, 3));
  wr(vtables[0] + 4 * RC_SLOT(entity_value_get), CELL(m_get, 2));
  wr(vtables[0] + 0x34, CELL(m_copy, 0));
  wr(vtables[2] + 4 * RC_SLOT(event_kind), CELL(m_kind, 0));
  wr(vtables[2] + 4 * RC_SLOT(event_handle), CELL(m_handle, 4));
  wr(vtables[3] + 4 * RC_SLOT(events_catch_up), CELL(m_catch_up, 0));
  wr(vtables[0] + 4 * RC_SLOT(entity_property_changed), CELL(m_changed_other, 2));
  wr(vtables[1] + 4 * RC_SLOT(entity_property_changed), CELL(m_changed, 2));
  wr(vtables[4] + 4, CELL(m_part, 0)), wr(vtables[4] + 8, CELL(m_part, 0));
}

// --- a box with a point: numbers of every kind; the point in the box, or a part of it ---
static void boxes(uint64_t round) {
  const uint32_t box = memory + ENTITY + RC_OFF(box_least);
  const int style = (int)below(7);
  fill(memory + ENTITY, 64, style);
  for (int k = 0; k < 6; k++) {
    uint32_t in[8], point = memory + TO_SET;
    fill(point, 3, below(4) ? style : (int)below(7));
    if (below(3) == 0) memcpy(RC32_H(point), RC32_H(box + 12 * below(2)), 12);
    if (below(3) == 0) memcpy(RC32_H(box + 12), RC32_H(box), 12);
    if (!below(5))  // (no point at all: a box that is inside out stays so)
      for (uint32_t i = 0; i < 3; i++) wr(point + 4 * i, 0x7fc00000);
    if (!below(8)) point = box - 8 + 4 * below(9);
    for (int r = 0; r < 8; r++) in[r] = rnd();
    in[ECX] = memory + ENTITY;
    both_ways(BOX, RC_FN(box_with_point), in, &point, 1, 1, ALL_REGISTERS & ~(1u << EAX), 0, 0, round);
  }
}

// --- events: who asked by the id, each with a tree of its own, and the handlers by the kind ---
static void events(uint64_t round) {
  static tree ids[2], kinds, asked;
  next_place = below(nplaces);
  for (uint32_t g = 0; g < 0x1000; g += 4) wr(memory + g, rnd());
  const uint32_t self = memory + ENTITY, event = memory + TO_SET, id = memory + OUT;
  const int style = (int)below(4);
  wr(self, vtables[3]), wr(event, vtables[2]);
  wr(self + RC_OFF(events_busy), below(3)), *(uint8_t *)RC32_H(self + RC_OFF(events_late)) = (uint8_t)below(2);
  wide_at = memory + WHATS;  // (an id's entry has the head of another tree in it)
  a_tree(&ids[0], self + RC_OFF(events_by_id), below(20), 2, style, 0);
  a_tree(&ids[1], self + RC_OFF(events_by_other_id), below(20), 2, style, 0);
  wide_at = 0;
  for (int k = 0; k < 2; k++)
    for (uint32_t i = 0; i < ids[k].n; i++) a_tree(&asked, ids[k].node[i] + 0x18, below(6), 1, style, 0);
  a_tree(&kinds, self + RC_OFF(events_by_kind), below(12), 1, style, 0);
  for (uint32_t i = 0; i < NVALUES; i++) wr(memory + VALUES + 0x20 * i, vtables[2]);
  for (uint32_t i = 0; i < kinds.n; i++) {
    const uint32_t head = kinds.node[i] + 0x14;
    uint32_t last = head;
    for (uint32_t n = below(6); n; n--) {
      const uint32_t b = block();
      wr(last, b), wr(b + 4, last), wr(b + 8, memory + VALUES + 0x20 * below(NVALUES));
      last = b;
    }
    wr(last, head), wr(head + 4, last);
  }
  for (int k = 0; k < 4; k++) {
    uint32_t in[8], high;
    const uint32_t other = below(2);
    for (int r = 0; r < 8; r++) in[r] = rnd();
    in[ECX] = self;
    wr(id, to_look_for(&ids[other], style, &high)), wr(id + 4, high);
    answer = to_look_for(&kinds, style, &high), change = below(3) ? 0 : 1 + below(4);
    const uint32_t node = node_of(self + RC_OFF(events_by_kind), answer);
    ring = node ? node + 0x14 : id, busy = self + RC_OFF(events_busy), asked_by = memory + TEXTS;
    wr(asked_by + 8, asked_by);
    for (uint32_t i = 0; i < ids[other].n; i++)
      if (rd(ids[other].node[i] + 16) == rd(id) && rd(ids[other].node[i] + 20) == rd(id + 4))
        asked_by = ids[other].node[i] + 0x18;
    both_ways(HAND_OUT, RC_FN(events_hand_out), in,
              (uint32_t[]){below(12) ? event : 0, id, (rnd() & ~0xffu) | other * 5}, 3, 3, ANY_ECX_EDX, 0, 0, round);
    memcpy(RC32_H(memory), before, SMALL);
  }
}

static void entities(uint64_t round) {
  static tree of_class, own;
  const int style = (int)below(4);
  next_place = below(nplaces);
  for (uint32_t g = 0; g < BLOCKS; g += 4) wr(memory + g, rnd());
  entity = memory + ENTITY, class = memory + CLASS;
  wr(entity, vtables[1]);
  wr(entity + RC_OFF(entity_class), below(30) ? class : 0);
  wr(entity + 0x60, 0);  // (nobody reads its messages)
  const uint32_t values = memory + VALUES, whats = memory + WHATS;
  for (uint32_t k = 0; k < NVALUES; k++) wr(values + 0x20 * k, vtables[0]);
  // The values that are kept somewhere else, in a part of the entity: none, or one for all of the properties, as they
  // all have the empty name here. The class says by that name which part it is, and the value is 8 bytes into the part.
  const uint32_t parts = class + 0xb4, known = memory + TEXTS, which = known + 0x40, own_part = known + 0x80;
  const uint32_t of_entity = entity + 0x38;
  const int elsewhere = (int)below(2);
  wr(parts + 4, elsewhere ? known : 0), wr(parts + 8, elsewhere ? known : parts);
  wr(parts + 12, elsewhere ? known : parts);
  wr(known + 4, parts), wr(known + 8, 0), wr(known + 12, 0), wr(known + 16, 0);
  wr(known + 16 + 0x10, known + 16), wr(known + 16 + 0x14, known + 16 + 0x10), wr(known + 0x28, which);
  wr(which + 0x20, a_number(style));
  wr(of_entity + 4, own_part), wr(of_entity + 8, own_part), wr(of_entity + 12, own_part);
  wr(own_part + 4, of_entity), wr(own_part + 8, 0), wr(own_part + 12, 0), wr(own_part + 16, rd(which + 0x20));
  const uint32_t part = values + 0x20 * below(NVALUES - 1) + 0x18;
  wr(own_part + 20, part), wr(part, vtables[4]);
  a_tree(&of_class, class + RC_OFF(entity_properties_map), below(3) ? below(12) : below(NWHATS), 1, style, 1);
  a_tree(&own, entity + RC_OFF(entity_values_map), below(3) ? below(12) : below(NWHATS), 1, style, 1);
  for (uint32_t k = 0; k < of_class.n; k++) {
    const uint32_t w = whats + 0x80 * k;
    wr(of_class.node[k] + 20, below(40) ? w : 0);
    wr(w + 0x20 + 0x10, w + 0x20), wr(w + 0x20 + 0x14, w + 0x30);  // (its name's text: an empty one, in its place)
    wr(w + RC_OFF(entity_property_name), below(12) ? of_class.key[k][0] : a_number(style));
    wr(w + RC_OFF(entity_property_type), below(3));
    if (below(4)) wr(w + RC_OFF(entity_property_flags), rd(w + RC_OFF(entity_property_flags)) & ~1u);
    if (below(2)) wr(w + RC_OFF(entity_property_flags), rd(w + RC_OFF(entity_property_flags)) & ~0x18u);
    wr(w + RC_OFF(entity_property_start), values + 0x20 * below(NVALUES));
    // most have a value of the entity's own: a node of its tree with that name
    if (own.n && below(3)) wr(w + RC_OFF(entity_property_name), own.key[below(own.n)][0]);
  }
  for (uint32_t k = 0; k < own.n; k++) wr(own.node[k] + 20, values + 0x20 * below(NVALUES));
  for (int k = 0; k < 6; k++) {
    if (below(3)) wr(entity + RC_OFF(entity_state), below(2) ? rnd() | 1 : rnd() & ~3u);
    const uint32_t at = of_class.n ? below(of_class.n) : 0, w = whats + 0x80 * at;
    uint32_t in[8], high, name = to_look_for(&of_class, style, &high);
    const uint32_t type = of_class.n && below(8) ? rd(w + RC_OFF(entity_property_type)) : below(3);
    if (of_class.n && below(8)) name = of_class.key[at][0];
    for (int r = 0; r < 8; r++) in[r] = rnd();
    answer = below(2) ? 0 : below(2) ? 14 : below(8) ? below(20) : ~0u, change = below(3) ? 0 : 1 + below(2);
    const uint32_t its = entity + RC_OFF(entity_values_map);
    const uint32_t mine_is = of_class.n ? rd(w + RC_OFF(entity_property_name)) : 0;
    const uint32_t is = node_of(class + RC_OFF(entity_properties_map), name), its_what = is ? rd(is + 20) : 0;
    const uint32_t key = its_what ? rd(its_what + RC_OFF(entity_property_name)) : 0;  // (a value made is under this)
    const int kind = of_class.n ? OF_TYPE + (int)below(KINDS - OF_TYPE) : OF_TYPE;
    // (a value that is kept somewhere else and isn't there is no value: the game never gets, or sets, one; and it is
    // the class that knows where)
    if ((kind >= GET && !elsewhere) || !rd(entity + RC_OFF(entity_class)))
      for (uint32_t i = 0; i < of_class.n; i++) {
        const uint32_t flags = whats + 0x80 * i + RC_OFF(entity_property_flags);
        wr(flags, rd(flags) & ~0x18u);
      }
    else if (kind > OF_TYPE)  // (the others get their flags back)
      wr(w + RC_OFF(entity_property_flags), rd(w + RC_OFF(entity_property_flags)) ^ (rnd() & 0x18));
    switch (kind) {
      case OF_TYPE:
        in[ECX] = entity;
        both_ways(kind, RC_FN(entity_property_of_type), in, (uint32_t[]){name, type, memory + OUT}, 3, 3,
                  ANY_ECX_EDX, 0, 0, round);
        break;
      case VALUE:
        in[EDX] = w;
        both_ways(kind, RC_FN(entity_property_value), in, &entity, 1, 1,
                  node_of(its, mine_is) ? ALL_REGISTERS : ANY_ECX_EDX, its, mine_is, round);
        break;
      case CURRENT:
        in[EAX] = w;
        both_ways(kind, RC_FN(entity_property_current), in, &entity, 1, 1, ALL_REGISTERS, 0, 0, round);
        break;
      case GET:
        in[EDI] = entity, in[EAX] = below(3) || !own.n ? name : own.key[below(own.n)][0];
        both_ways(kind, RC_FN(entity_property_get), in, (uint32_t[]){memory + OUT}, 1, 1, ANY_ECX_EDX, 0, 0, round);
        break;
      case PUT:
        in[ESI] = entity, in[EDI] = name, in[ECX] = type;
        both_ways(kind, RC_FN(entity_property_put), in, (uint32_t[]){memory + TO_SET}, 1, 1, ANY_ECX_EDX, its,
                  key, round);
        break;
      case SET:
        in[EDI] = entity, in[ECX] = type;
        both_ways(kind, RC_FN(entity_property_set), in, (uint32_t[]){name, memory + TO_SET}, 2, 2, ANY_ECX_EDX,
                  its, key, round);
        break;
      default:
        in[EDI] = entity, in[ECX] = type;
        both_ways(kind, RC_FN(entity_property_set_two), in, (uint32_t[]){name, rnd(), rnd()}, 3, 3, ANY_ECX_EDX,
                  its, key, round);
    }
    memcpy(RC32_H(memory), before, SMALL);
  }
}

// --- how long one takes: some hundred entities of a few classes, in an order the processor can't learn, in a stretch
// of memory bigger than its near caches; the values are the game's own numbers (0x14e4650 sets one)
#define TIMED 512u
#define ORDER 16384u
static double a_time(rc_fn f, uint32_t (*in)[8], uint32_t (*a)[3], int n, int native) {
  double best = 1e9;
  w32_native_things.mode = native ? W32_NATIVE : W32_GAMES_OWN;
  for (int pass = 0; pass < 6; pass++) {
    const double from = now();
    for (uint32_t k = 0; k < ORDER; k++) run(f, in[k], a[k], n, n, 0, "a timed call", 0);
    const double e = (now() - from) / ORDER;
    if (e < best) best = e;
  }
  return best;
}
static void times(void) {
  static tree of_class[8], own[TIMED], ids, named;
  static uint32_t in[KINDS][ORDER][8], a[KINDS][ORDER][3], entities[TIMED];
  const uint32_t things = rc32_alloc(TIMED * 0x100 + 0x10000), whats = rc32_alloc(8 * 64 * 0x80), vt = w32_galloc(128);
  for (uint32_t s = 0; s < 32; s++) wr(vt + 4 * s, 0x14e4650);
  wr(vt + 4 * RC_SLOT(entity_value_set_two), 0x137ff90);  // (it does nothing)
  next_place = 0;
  uint32_t classes[8];
  for (uint32_t k = 0; k < 8; k++) {
    classes[k] = things + TIMED * 0x100 + 0x200 * k;
    a_tree(&of_class[k], classes[k] + RC_OFF(entity_properties_map), 40, 1, 0, 1);
    for (uint32_t i = 0; i < of_class[k].n; i++) {
      const uint32_t w = whats + 0x80 * (64 * k + i);
      wr(of_class[k].node[i] + 20, w), wr(w + RC_OFF(entity_property_name), of_class[k].key[i][0]);
      wr(w + RC_OFF(entity_property_type), 1), wr(w + RC_OFF(entity_property_flags), 0);
    }
  }
  for (uint32_t k = 0; k < TIMED; k++) {
    const uint32_t e = entities[k] = things + 0x100 * k, head = e + RC_OFF(entity_values_map);
    wr(e + RC_OFF(entity_class), classes[k % 8]), wr(e + RC_OFF(entity_state), 1);
    static uint32_t some[MOST][2];
    memcpy(some, of_class[k % 8].key, sizeof some);
    own[k].head = head, own[k].n = 12;
    int depth = 4;
    for (uint32_t i = 0; i < 12; i++) {  // (every third property has a value)
      own[k].node[i] = block(), own[k].key[i][0] = some[3 * i][0];
      const uint32_t value = block();
      wr(value, vt), wr(value + 4, 0x3f800000);
      wr(own[k].node[i] + 16, some[3 * i][0]), wr(own[k].node[i] + 20, value);
    }
    wr(head + 4, subtree(&own[k], 0, 12, head, depth));
  }
  const uint32_t heads = things + TIMED * 0x100 + 0x2000, number = things + TIMED * 0x100 + 0x3000;
  a_tree(&ids, heads, 400, 2, 0, 1);
  for (uint32_t j = 0, one = 0; j < ids.n; j++) wr(ids.node[j] + 0x18, one = block()), wr(one, 1);
  text_at = things + TIMED * 0x100 + 0x8000;
  named.head = heads + 0x40, named.n = 40;
  const uint32_t strings = rc32_alloc(0x40 * 40);
  for (uint32_t k = 0; k < 40; k++) named.node[k] = strings + 0x40 * k, a_string(named.node[k] + 16, 1);
  qsort(named.node, 40, sizeof *named.node, before_it);
  wr(named.head + 4, subtree(&named, 0, 40, named.head, 6));
  for (uint32_t k = 0; k < ORDER; k++) {
    const uint32_t e = below(TIMED), entity_at = entities[e], i = below(12), key = own[e].key[i][0];
    const uint32_t w = whats + 0x80 * (64 * (e % 8) + 3 * i);
    in[FIND][k][ECX] = classes[e % 8], in[FIND][k][ESI] = key;
    in[KEPT_AT][k][ECX] = entity_at + RC_OFF(entity_values_map) - RC_OFF(numbered_kept_map), a[KEPT_AT][k][0] = key;
    in[IDS][k][ESI] = heads, in[IDS][k][EDX] = ids.node[below(ids.n)] + 16;
    in[HELD][k][EAX] = heads - 0x20, a[HELD][k][0] = things + TIMED * 0x100 + 0x7000;
    memcpy(&a[HELD][k][1], RC32_H(ids.node[below(ids.n)] + 16), 8);
    a[NAMES][k][0] = named.head, a[NAMES][k][1] = named.node[below(40)] + 16;
    in[PLACE][k][EDX] = entity_at + RC_OFF(entity_values_map), in[PLACE][k][ESI] = own[e].node[i] + 16;
    in[OF_TYPE][k][ECX] = entity_at;
    a[OF_TYPE][k][0] = key, a[OF_TYPE][k][1] = 1, a[OF_TYPE][k][2] = number + 4100;
    in[GET][k][EDI] = entity_at, in[GET][k][EAX] = key, a[GET][k][0] = number + 4104;
    in[VALUE][k][EDX] = w, a[VALUE][k][0] = entity_at;
    in[CURRENT][k][EAX] = w, a[CURRENT][k][0] = entity_at;
    in[PUT][k][ESI] = entity_at, in[PUT][k][EDI] = key, in[PUT][k][ECX] = 1, a[PUT][k][0] = number + 4096;
    in[SET_TWO][k][EDI] = entity_at, in[SET_TWO][k][ECX] = 1, a[SET_TWO][k][0] = key;
    in[SET][k][EDI] = entity_at, in[SET][k][ECX] = 1, a[SET][k][0] = key, a[SET][k][1] = number + 4096;
  }
  wr(number + 4096, 0x3f800000);
  fill(number + 8192, 32, 1), fill(number, 1000, 1);
  for (uint32_t k = 0; k < ORDER; k++) in[BOX][k][ECX] = number + 8192, a[BOX][k][0] = number + 12 * below(300);
  // Events of one kind (the game's own 0x110aa90 says which) for one of 200 ids, each asked for by one to three; four
  // handlers, which do nothing (0x196e0a0)
  static tree by_id, kinds, asked;
  const uint32_t self = w32_galloc(0x100), event = w32_galloc(8), event_vt = w32_galloc(128);
  memset(RC32_H(self), 0, 0x100);
  wr(event, event_vt), wr(event_vt + 4 * RC_SLOT(event_kind), 0x110aa90);
  wr(event_vt + 4 * RC_SLOT(event_handle), 0x196e0a0);
  wide_at = rc32_alloc(200 * 64 + 64);
  a_tree(&by_id, self + RC_OFF(events_by_id), 200, 2, 0, 1);
  wide_at = 0;
  for (uint32_t k = 0; k < by_id.n; k++) a_tree(&asked, by_id.node[k] + 0x18, 1 + below(3), 1, 0, 1);
  a_tree(&kinds, self + RC_OFF(events_by_kind), 30, 1, 1, 1);  // (numbers below 1000: the greatest is made this kind)
  wr(kinds.node[kinds.n - 1] + 16, 0x2004);
  uint32_t last = kinds.node[kinds.n - 1] + 0x14;
  for (int k = 0; k < 4; k++) {
    const uint32_t place = block(), handler = block();
    wr(handler, event_vt), wr(place + 8, handler), wr(last, place), wr(place + 4, last);
    last = place;
  }
  wr(last, kinds.node[kinds.n - 1] + 0x14), wr(kinds.node[kinds.n - 1] + 0x18, last);
  for (uint32_t k = 0; k < ORDER; k++) in[OBJECT][k][EAX] = by_id.head, a[OBJECT][k][0] = event;
  for (uint32_t k = 0; k < ORDER; k++)
    in[HAND_OUT][k][ECX] = self, a[HAND_OUT][k][0] = event, a[HAND_OUT][k][1] = by_id.node[below(by_id.n)] + 16;
  static const struct { int kind, n; rc_fn f; } each[] = {
      {FIND, 0, RC_FN(entity_property_find)},   {KEPT_AT, 1, RC_FN(numbered_kept)}, {OBJECT, 1, RC_FN(by_object_place)},
      {IDS, 0, RC_FN(scene_things_find)},       {HELD, 3, RC_FN(scene_thing_held)}, {NAMES, 2, RC_FN(named_find)},
      {VALUE, 1, RC_FN(entity_property_value)}, {CURRENT, 1, RC_FN(entity_property_current)},
      {PLACE, 0, RC_FN(numbered_place)},        {OF_TYPE, 3, RC_FN(entity_property_of_type)},
      {GET, 1, RC_FN(entity_property_get)},     {BOX, 1, RC_FN(box_with_point)},
      {PUT, 1, RC_FN(entity_property_put)},     {SET, 2, RC_FN(entity_property_set)},
      {SET_TWO, 3, RC_FN(entity_property_set_two)}, {HAND_OUT, 3, RC_FN(events_hand_out)}};
  for (uint32_t k = 0; k < sizeof each / sizeof *each; k++) {
    double t[2] = {1e9, 1e9};
    for (int turn = 0; turn < 6; turn++) {
      const double e = a_time(each[k].f, in[each[k].kind], a[each[k].kind], each[k].n, turn & 1);
      if (e < t[turn & 1]) t[turn & 1] = e;
    }
    printf("%s: the game's own %.1f ns, native %.1f, with the test's call\n", what[each[k].kind], t[0] * 1e9,
           t[1] * 1e9);
  }
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM + 4096), before = malloc(ROOM);
  if (!memory || !before) fprintf(stderr, "no memory\n"), exit(2);
  methods();
  places_mixed(SMALL);
  for (int r = 0; r < rounds; r++) finds((uint64_t)r), names((uint64_t)r), entities((uint64_t)r), events((uint64_t)r),
                                   boxes((uint64_t)r);
  printf("values made on the way: %llu\n", (unsigned long long)made);
  for (int k = 0; k < KINDS; k++)
    printf("%s: %llu calls, %llu with an answer\n", what[k], (unsigned long long)calls[k],
           (unsigned long long)found[k]);
  if (w32_native_things.bad) differ("the check's own count", w32_native_things.bad);
  if (getenv("THINGS_NO_TIMES")) return;
  places_mixed(ROOM);
  times();
}
