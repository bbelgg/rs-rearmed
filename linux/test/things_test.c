// The searches for the scene's things, native (overrides/src/things_glue.c), held to the game's own machine code:
// busy_test.h says how, on x86-64 and on arm64. An entity, its class, what properties there are, their values and who
// listens to an event are made up in one stretch of memory; their methods are the test's own and write down who was
// called, in what order and with what. The whole of the memory is to come out the same.
//
// x86-64's alone, as arm64's test has no code of the game's to go on in: a property that isn't there, a value that has
// yet to be made, one that another part of the game keeps, and a counted thing that is let go.
#include "busy_told.h"

#define NATIVE(name) void RC_FN(name)(rc_ctx *c)
NATIVE(entity_property_of_type); NATIVE(entity_property_current); NATIVE(entity_property_get);
NATIVE(entity_property_put); NATIVE(entity_property_set); NATIVE(entity_property_set_two);
NATIVE(numbered_kept); NATIVE(scene_thing_held); NATIVE(named_find); NATIVE(events_hand_out); NATIVE(box_with_point);

// --- sorted trees ---
// {colour, black but for the head, +8 the root's or the parent, +0x10 the first or what is less, +0x18 the last or what
// is greater, +0x20 the count or the key}. A tree as it comes, its nodes so far apart; one of a key that is there
// already is left out
static uint32_t apart = 0x40;
static uint64_t key_of(uint64_t n, int wide) { return wide ? r64(n + 0x20) : r32(n + 0x20); }
static uint32_t grow(uint64_t head, uint64_t nodes, uint32_t many, uint32_t spread, int wide) {
  uint32_t n = 0;
  w64(head + 8, 0), w64(head + 0x10, head), w64(head + 0x18, head);
  for (uint32_t k = 0; k < many; k++) {
    const uint64_t node = nodes + (uint64_t)apart * n;
    uint64_t key = below(spread);
    if (below(3)) {
      const uint64_t far = 0x80000000u + (below(3) << 29);
      key |= far << (wide ? 8 * below(4) : 0);
    }
    if (!wide) key = (uint32_t)key;
    uint64_t at = head, link = head + 8;
    while (r64(link)) {
      at = r64(link);
      if (key_of(at, wide) == key) break;
      link = at + (key_of(at, wide) < key ? 0x18 : 0x10);
    }
    if (r64(link)) continue;
    w64(node, 1), w64(link, node), w64(node + 8, at), w64(node + 0x10, 0), w64(node + 0x18, 0), w64(node + 0x20, rnd());
    if (wide) w64(node + 0x20, key); else w32(node + 0x20, (uint32_t)key);
    if (r64(head + 0x10) == head || key < key_of(r64(head + 0x10), wide)) w64(head + 0x10, node);
    if (r64(head + 0x18) == head || key > key_of(r64(head + 0x18), wide)) w64(head + 0x18, node);
    n++;
  }
  w64(head + 0x20, n);
  return n;
}
static uint64_t a_key(uint64_t nodes, uint32_t n, uint32_t spread, int wide) {  // one of them, or near one, or any
  const uint64_t key = n ? key_of(nodes + 0x40 * (uint64_t)below(n), wide) : below(spread);
  return below(4) ? key : below(2) ? key + 1 - below(3) : rnd();
}

// --- an entity's properties ---
enum { ENTITY = 0, CLASS = 0x400, OUT = 0x800, METHODS = 0xc00, OF_ENTITY = 0xe00, OWN = 0x1000, THERE = 0x3000,
       WHATS = 0x5000, VALUES = 0xb000, STARTS = 0xd000, SHARED = 0xf000, OF_SHARED = 0xf800, MANY = 0x60 };
static uint32_t answers;  // (with something above an answer's 32 bits)
static uint64_t answer(void) { return 0x1234567800000000ull | answers; }
static uint64_t is_set(uint64_t value, uint32_t name, uint64_t x) {
  return tell(1), tell(value), tell(name), tell(x), answer();
}
static uint64_t is_set_two(uint64_t value, uint32_t name, uint64_t x, uint64_t y) {
  return tell(2), tell(value), tell(name), tell(x), tell(y), answer();
}
static uint64_t is_got(uint64_t value, uint32_t name, uint64_t to) {
  tell(3), tell(value), tell(name), tell(to), tell(r32(to)), w32(to, (uint32_t)(value - M) * 77);
  return answer();
}
static uint64_t is_changed(uint64_t entity, uint32_t name, uint64_t value) {
  return tell(4), tell(entity), tell(name), tell(value), 0x55;
}
static uint64_t is_another(uint64_t start) {  // a value like the one a property starts with
  return tell(5), tell(start), start + 0x1000;
}
static void is_kept(uint64_t thing) { tell(10), tell(thing); }
static uint64_t other(void) { return tell(0xbad), M + ROOM - 0x100; }  // (zeros: an id, for the line in the log)
static void methods(uint64_t at) {
  for (uint32_t k = 0; k < 0x20; k++) w64(at + 8 * k, G(other));
}
// its keys and values in order (a node made on the way is the game's memory)
static uint32_t tree_told(uint64_t head) {
  uint32_t n = 0;
  uint64_t stack[256], at = r64(head + 8);
  for (int d = 0; at || d;) {
    for (; at; at = r64(at + 0x10)) stack[d++] = at;
    at = stack[--d], tell(r32(at + 0x20)), tell(r64(at + 0x28)), n++;
    at = r64(at + 0x18);
  }
  return n;
}
static uint64_t made_head;
static void property(int no) {
  const uint64_t entity = M + ENTITY, class = M + CLASS, to = M + OUT;
  static const uint32_t states[] = {0, 1, 2, 3, 4, 0x80, 0x103}, codes[] = {0, 0, 0, 14, 14, 5, 1, 0xffffffffu};
  const uint32_t spread = below(2) ? 1000 : 60;
  memset(memory_, 0, ROOM);
  methods(M + METHODS), methods(M + OF_ENTITY);
  w64(M + METHODS + 8 * 3, G(is_set)), w64(M + METHODS + 8 * 5, G(is_set_two)), w64(M + METHODS + 8 * 8, G(is_got));
  w64(M + METHODS + 8 * 14, G(is_another)), w64(M + OF_ENTITY + 8 * 10, G(is_changed));
  const uint32_t n = grow(class + 0x60, M + THERE, below(16) ? 1 + below(MANY) : 0, spread, 0);
  w64(entity, M + OF_ENTITY), w64(entity + 0xb0, class), w32(entity + 0x140, states[below(COUNT(states))]);
  // what is kept elsewhere: the class has a name's number (one name, the empty one), the entity a counted thing for it
  w64(class + 0x158, M + SHARED), w64(M + SHARED + 8, class + 0x150), w64(M + SHARED + 0x20 + 0x10, M + SHARED + 0x20);
  w64(M + SHARED + 0x20 + 0x18, M + SHARED + 0x20 + 0x10), w64(M + SHARED + 0x40, M + SHARED + 0x80);
  w32(M + SHARED + 0x80 + 0x30, 7), w64(entity + 0x78, M + SHARED + 0x100), w64(M + SHARED + 0x108, entity + 0x70);
  w32(M + SHARED + 0x120, 7), w64(M + SHARED + 0x128, M + SHARED + 0x140), w64(M + SHARED + 0x140, M + OF_SHARED);
  w64(M + SHARED + 0x148, M + METHODS), w64(M + OF_SHARED + 8, G(is_kept)), w64(M + OF_SHARED + 0x10, G(is_kept));
  const uint32_t wild = below(3);  // (flags of any sort, or none that leave it to the game's own)
  for (uint32_t k = 0; k < n; k++) {
    const uint64_t what = M + WHATS + 0x90 * k;
    w64(M + THERE + 0x40 * k + 0x28, what), w32(what + 0x70, below(3)),
        w32(what + 0x78, r32(M + THERE + 0x40 * k + 0x20));
    w32(what + 0x7c, BOTH_OF(rnd() & (wild ? 0x1fe : 0x1c6), |, !below(8))), w64(what + 0x88, M + STARTS + 0x10 * k);
    w64(what + 0x40, what + 0x30), w64(what + 0x48, what + 0x40);
  }
  for (uint32_t k = 0; k < 0x400; k++) w64(M + VALUES + 0x10 * k, M + METHODS), w64(M + VALUES + 0x10 * k + 8, rnd());
  // the values it has: some of the properties'
  const uint32_t own = grow(entity + 0x10, M + OWN, below(8) ? below(MANY) : 0, spread, 0);
  for (uint32_t k = 0; k < own; k++) w64(M + OWN + 0x40 * k + 0x28, M + VALUES + 0x10 * k);
  const uint32_t name = below(2) && own ? (uint32_t)a_key(M + OWN, own, spread, 0)
                                        : (uint32_t)a_key(M + THERE, n, spread, 0);
  uint64_t what = 0, value = 0;
  for (uint32_t k = 0; k < n; k++) if (r32(M + THERE + 0x40 * k + 0x20) == name) what = M + WHATS + 0x90 * k;
  for (uint32_t k = 0; k < own; k++) if (r32(M + OWN + 0x40 * k + 0x20) == name) value = r64(M + OWN + 0x40 * k + 0x28);
  const uint32_t flags = what ? r32(what + 0x7c) : 0, live = r32(entity + 0x140) & 3;
  const int shared = !value && flags & (live ? 8 : 0x10);
  const uint32_t type = what && below(8) ? r32(what + 0x70) : below(3);
  const uint64_t high = (uint64_t)rnd() << 32;  // (what is above a name's 32 bits doesn't count)
  answers = codes[below(COUNT(codes))];
  made_head = entity + 0x10;
  if (!below(50)) w64(entity + 0xb0, 0), what = 0;
  w64(to, 0x1111222233334444ull), w64(to + 8, 0x5555666677778888ull);
  answers_wide = no % 6 == 1;
  switch (no % 6) {
  case 0: BOTH("a property of a type", entity_property_of_type, !what, 1, entity, high | name, high | type, to); return;
  case 1:
    if (what) BOTH("the value to read", entity_property_current, shared, 1, entity, what);
    return;
  case 2: BOTH("a property read", entity_property_get, shared, 1, entity, high | name, to); return;
  }
  // (a property set: where its value has to be made, the game's memory has the new entry)
  const int goes = what && r32(what + 0x70) == type && !(flags & 1) && (live || flags & 0x20), makes = goes && !value;
  const int alone = !what || makes;
  switch (no % 6) {
  case 3: BOTH("a property put", entity_property_put, alone, !makes, entity, high | name, 0x77, high | type); break;
  case 4: BOTH("a property set", entity_property_set, alone, !makes, entity, high | name, to, high | type); break;
  case 5:
    BOTH("a property set, of two", entity_property_set_two, alone, !makes, entity, high | name, to, 9, high | type);
    break;
  }
  if (!makes || !X86) return;
  tolds = 0;
  const uint32_t there = tree_told(made_head);
  BUSY_CHECK(there == own + !shared || shared, "a value made, case %d: %u entries, not %u", no, there, own + 1);
}

// --- the other trees ---
static double keeps(uint64_t kept_, uint32_t number) { return tell(6), tell(kept_), tell(number), number * 0.37 + 1; }
static void numbered(int no) {
  const uint32_t spread = below(2) ? 1000 : 60;
  memset(memory_, 0, ROOM);
  methods(M + METHODS), w64(M + METHODS + 0x10, G(keeps));
  const uint32_t n = grow(M + 0xa8, M + OWN, below(8) ? below(MANY) : 0, spread, 0);
  for (uint32_t k = 0; k < n; k++)
    w64(M + OWN + 0x40 * k + 0x28, below(9) ? M + VALUES + 0x10 * k : 0), w64(M + VALUES + 0x10 * k, M + METHODS);
  const uint32_t number = (uint32_t)a_key(M + OWN, n, spread, 0);
  memcpy(before, memory_, ROOM), tolds = 0, out[2] = 0;
  const uint64_t a[2] = {M, (uint64_t)rnd() << 32 | number};
  busy_game(RC_ADDR(numbered_kept), a, 2, NULL, 0, out), kepts = tolds, memcpy(kept, told, 8 * tolds);
  uint64_t is[2] = {out[2], kepts};
  busy_answer(is, 16), tolds = 0;
  busy_native(RC_FN(numbered_kept), a, 2, NULL, 0, out_native);
  BUSY_CHECK(out_native[2] == is[0] && tolds == is[1], "what is kept under a number, case %d", no);
  if (X86) BUSY_CHECK(!memcmp(told, kept, 8 * tolds) && !memcmp(before, memory_, ROOM), "who keeps it, case %d", no);
}
static void thing(int no) {
  const uint32_t spread = below(2) ? 1000 : 60;
  memset(memory_, 0, ROOM);
  const uint32_t n = grow(M + 0x40, M + OWN, below(8) ? below(MANY) : 0, spread, 1);
  for (uint32_t k = 0; k < n; k++)
    w64(M + OWN + 0x40 * k + 0x28, below(9) ? M + VALUES + 0x30 * k : 0),
        w32(M + VALUES + 0x30 * k, below(9) ? 1 + below(9) : 0x7fffffffu);
  w64(M + OUT, a_key(M + OWN, n, spread, 1)), w64(M + OUT + 8, rnd());
  answers_wide = 1;
  // (one whose count comes to nothing is let go: only that the game's own is asked is seen here, as there is nothing in
  // it)
  BOTH("the thing of an id", scene_thing_held, 0, 1, M + (below(4) ? OUT + 8 : OUT), M, M + OUT);
}
static uint32_t a_name(uint64_t string, uint64_t room) {  // {text or where it is, where it ends, how it is kept}
  static const char *const begins[] =
      {"", "Position", "Rot", "Colour", "ColourOfTheString", "\xc3\xa4", "a", "UV_Offset_Second_Set_"};
  char text_[80];
  const char *begin = begins[below(COUNT(begins))];
  uint32_t n = (uint32_t)strlen(begin);
  memcpy(text_, begin, n);
  for (uint32_t k = below(3) ? below(4) : below(20); k; k--) text_[n++] = (char)(below(9) ? "ab\xff"[below(3)] : 0);
  const int is_short = n < 16 && below(4);
  const uint64_t at = is_short ? string : room;
  memcpy(P(at), text_, n);
  if (!is_short) w64(string, room);
  w64(string + 0x10, at + n), w64(string + 0x18, is_short ? string + 0x10 : room + 64);
  return n;
}
static int names_order(uint64_t a, uint64_t b) {
  const uint64_t x = r64(a + 0x18) == a + 0x10 ? a : r64(a), y = r64(b + 0x18) == b + 0x10 ? b : r64(b);
  const size_t n = r64(a + 0x10) - x, m = r64(b + 0x10) - y;
  const int o = memcmp(P(x), P(y), n < m ? n : m);
  return o ? o : (n > m) - (n < m);
}
static void named(int no) {
  const uint64_t map = M, texts = M + 0x8000;
  memset(memory_, 0, ROOM);
  uint32_t n = 0;
  for (uint32_t k = below(8) ? below(MANY) : 0; k; k--) {
    const uint64_t node = M + OWN + 0x80 * n;
    uint64_t at = map, link = map + 8;
    memset(P(node), 0, 0x80), a_name(node + 0x20, texts + 0x60 * n + below(8));
    for (int o; r64(link); link = at + (o < 0 ? 0x10 : 0x18))
      if (!(o = names_order(node + 0x20, (at = r64(link)) + 0x20))) break;
    if (r64(link)) continue;
    w64(link, node), w64(node + 8, at), n++;
  }
  const uint64_t name = M + 0x100;
  if (n && below(4)) {  // one of them, kept in one way or the other
    const uint64_t of = M + OWN + 0x80 * below(n) + 0x20, from = r64(of + 0x18) == of + 0x10 ? of : r64(of);
    const uint64_t l = r64(of + 0x10) - from, at = l < 16 && below(2) ? name : M + 0x200;
    memcpy(P(at), P(from), l);
    if (at != name) w64(name, at);
    w64(name + 0x10, at + l), w64(name + 0x18, at == name ? name + 0x10 : at + 64);
  } else {
    a_name(name, M + 0x200);
  }
  answers_wide = 1;
  BOTH("the entry of a name", named_find, 0, 1, map, name);
}

// --- an event ---
enum { ASKED = 0x3000, OF_IDS = 0x9000, RINGS = 0xb000, HANDLERS = 0xf000, EVENT = 0x700, ID = 0x780 };
static uint64_t kind_is;
static uint64_t kind_of(uint64_t event) { return tell(7), tell(event), 0x9900000000ull | kind_is; }
static uint64_t named_so(uint64_t string, uint64_t event) {  // (its name for the log, a string of none)
  return tell(11), tell(event), w8(string, 0), w64(string + 0x10, string), w64(string + 0x18, string + 0x10), string;
}
static void catches_up(uint64_t events) { tell(8), tell(events), tell(r32(events + 0x198)), w8(events + 0x19e, 0); }
static void handles(uint64_t handler, uint64_t who, uint64_t event, const uint64_t *id) {
  tell(9), tell(handler), tell(who), tell(event), tell(*id), tell(r32(M + 0x198));
  *(uint64_t *)(uintptr_t)id = 5;  // (its own copy of the id)
  // some change what is handed out next: the ring goes on elsewhere, or the id is another one
  const uint64_t does = r64(handler + 8);
  if (does == 1) w64(M + ID, r64(M + ID) + 1);
  const uint64_t entry = r64(handler + 0x10), after_it = does == 2 ? r64(entry) : 0;
  // the one after it is taken out (not the ring's head)
  if (does == 2 && after_it >= M + RINGS)
    w64(entry, r64(after_it));
}
static void event(int no) {
  const uint64_t events = M, ids[2] = {events + 0x1a0, events + 0x1d0}, kinds = events + 0x200;
  memset(memory_, 0, ROOM);
  methods(M + METHODS), methods(M + OF_ENTITY);
  w64(events, M + OF_ENTITY), w64(M + OF_ENTITY + 8 * 34, G(catches_up));
  w64(M + METHODS + 8 * 7, G(kind_of)), w64(M + METHODS + 8 * 12, G(named_so)), w64(M + METHODS + 8 * 2, G(handles));
  w32(events + 0x198, below(3) ? 0 : below(5)), w8(events + 0x19e, below(4) == 0);
  const uint8_t which = (uint8_t)below(2), spread = below(2) ? 40 : 7;
  grow(ids[!which], M + OWN + 0x1000, below(5), spread, 1);
  // (an entry's value is a tree's head, of who asked)
  apart = 0x80;
  const uint32_t n = grow(ids[which], M + OF_IDS, below(8) ? 1 + below(20) : 0, spread, 1);
  apart = 0x40;
  uint64_t free_ = M + ASKED;
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t many = below(8) ? 1 + below(12) : 0;
    grow(M + OF_IDS + 0x80 * k + 0x28, free_, many, 1000, 1), free_ += 0x40 * many;
  }
  uint32_t handlers = 0;
  const uint32_t k_n = grow(kinds, M + 0x2800, below(8) ? 1 + below(8) : 0, 12, 0);
  uint64_t entry = M + RINGS;
  for (uint32_t k = 0; k < k_n; k++) {
    const uint64_t ring = M + 0x2800 + 0x40 * k + 0x28;
    uint64_t last = ring;
    w64(ring, ring), w64(ring + 8, ring);
    for (uint32_t h = below(6) ? 1 + below(5) : 0; h; h--, entry += 0x20, handlers++) {
      const uint64_t handler = M + HANDLERS + 0x20 * handlers;
      w64(handler, M + METHODS), w64(handler + 8, below(6) ? 0 : 1 + below(2)), w64(handler + 0x10, entry);
      w64(last, entry), w64(entry + 8, last), w64(entry, ring), w64(ring + 8, entry), w64(entry + 0x10, handler),
          last = entry;
    }
  }
  w64(M + EVENT, M + METHODS), w32(M + EVENT + 0xc, rnd() & ~0x200u);
  kind_is = k_n && below(8) ? r32(M + 0x2800 + 0x40 * below(k_n) + 0x20) : rnd();
  w64(M + ID, n && below(8) ? r64(M + OF_IDS + 0x80 * below(n) + 0x20) : rnd());
  const int none = !below(40), written = !none && !below(20);
  if (written) w32(M + EVENT + 0xc, r32(M + EVENT + 0xc) | 0x200);
  // (nothing is said of what is in rax: the function answers nothing)
  const uint64_t more = BOTH_OF((uint64_t)rnd() << 8, |, which ? 1 + below(255) : 0);  // (a byte)
  if (!X86 && (none || written)) return;
  const uint64_t a[4] = {events, none ? 0 : M + EVENT, M + ID, more};
  memcpy(before, memory_, ROOM), tolds = 0;
  if (busy_game(RC_ADDR(events_hand_out), a, 4, NULL, 0, out)) {
    memcpy(after, memory_, ROOM), memcpy(memory_, before, ROOM), memcpy(kept, told, 8 * tolds), kepts = tolds;
  }
  tolds = 0;
  busy_native(RC_FN(events_hand_out), a, 4, NULL, 0, out_native);
  if (X86) BUSY_CHECK(!memcmp(after, memory_, ROOM), "an event, case %d: the memory", no);
  if (none || written) {
    missed("an event left to the game's own", no);
    return;
  }
  busy_answer(&kepts, 4), busy_answer(kept, 8 * (kepts < COUNT(kept) ? kepts : COUNT(kept)));
  missed("an event", no);
}

// --- a box and a point ---
static void box(int no) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x7f7fffff};
  memset(memory_, 0, 0x100);
  for (uint32_t k = 0; k < 6; k++)
    wf(M + 0x34 + 4 * k, below(3) ? (float)(int)(below(21) - 10u) : k < 3 ? 1e10f : -1e10f);
  for (uint32_t k = 0; k < 3; k++) wf(M + 0x80 + 4 * k, (float)(int)(below(21) - 10u) / 2);
  if (!below(8))
    for (uint32_t k = 0; k < 3; k++)
      wf(M + 0x34 + 4 * k, 3), wf(M + 0x40 + 4 * k, below(8) ? 3 : 4), wf(M + 0x80 + 4 * k, 3);
  if (!busy_timing && !below(4))
    for (int k = 0; k < 2; k++)
      w32(M + (below(2) ? 0x34 + 4 * below(6) : 0x80 + 4 * below(3)), odd[below(COUNT(odd))]);
  const uint64_t point = below(8) ? M + 0x80 : M + 0x34 + 4 * below(4);  // (or a part of the box)
  const uint64_t a[2] = {M, point};
  float is[6];
  memcpy(before, memory_, 0x100);
  if (busy_game(RC_ADDR(box_with_point), a, 2, NULL, 0, out))
    memcpy(is, P(M + 0x34), 24), memcpy(memory_, before, 0x100);
  busy_answer(is, 24);
  busy_native(RC_FN(box_with_point), a, 2, NULL, 0, out_native);
  BUSY_CHECK(same_bits_or_nan(is, P(M + 0x34), 6), "a box with a point, case %d", no);
}

static void run(void) {
  quiet(1);
  for (int no = 0; no < 60000; no++) property(no);
  for (int no = 0; no < 20000; no++) numbered(no), thing(no), named(no), event(no), box(no);
  quiet(0);
}
int main(int argc, char **argv, char **envp) { return busy_main("things_test", run, argc, argv, envp); }
