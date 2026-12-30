// The searches for the scene's things, native on Linux (docs/windows/DESIGN.md "Libraries"): the entities' properties
// above all. Every frame the game sets and asks for hundreds of properties by the hash of their name, and each time it
// goes down two or three sorted trees, whose nodes are small blocks all over the heap: first the one with what
// properties there are, then the entity's own with the values it has so far.
//
// Each search here ends at the game's node. What is different is how it gets there: it stops where the key is, it has
// no branch at each step that the processor can't foresee, and there is no guest stack between functions that are
// native.
//
// LP_NATIVE_THINGS=0: the game's own. =check: both, compared; of what calls a method, which can't be run twice, the
// game's own, with the searches in it compared.
//
// Memory order (arm64): the reads and writes are plain, and a function's fences are before its first write, after its
// last read and around every call of the game's code, as a relaxed translated function's are (xlat/relaxed.py).
#include <string.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_things = {"LP_NATIVE_THINGS", "searches for the scene's things", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }
static inline void enter(void) { w32_fence_write(); }
static inline void leave(void) { w32_fence_read(); }
static inline int mode(void) { return w32_native_mode(&w32_native_things, 1); }

// --- the sorted trees ----------------------------------------------------------------------------------------------
// The C++ library's map: a head {colour, +4 the root, first, last}, and nodes {colour, parent, +8 what is less, +0xc
// what is greater, +0x10 the key, the value}.
#define ROOT 4u
#define LESS 8u  // what is greater is the word after it
#define KEY 0x10u
// The node with that key; the head: there is none. A map holds a key once, so the search is over where the key is; the
// game's goes on to the end of the branch.
static inline uint32_t find(uint32_t head, uint32_t key) {
  for (uint32_t n = rd(head + ROOT); n;) {
    const uint32_t k = rd(n + KEY);
    if (k == key) return n;
    n = rd(n + LESS + 4 * (k < key));
  }
  return head;
}

// The first node whose key isn't less, or the head
static inline uint32_t not_less(uint32_t head, uint32_t key) {
  uint32_t at = head;
  for (uint32_t n = rd(head + ROOT); n;) {
    const uint32_t less = rd(n + KEY) < key;
    at = less ? at : n;
    n = rd(n + LESS + 4 * less);
  }
  return at;
}

// The same, and at each step one in another tree too, for the same key: what is looked for there next is then on its
// way from memory. That tree is only read, and nothing is answered from it.
static inline uint32_t find_ahead(uint32_t head, uint32_t key, uint32_t next) {
  uint32_t m = rd(next + ROOT);
  for (uint32_t n = rd(head + ROOT); n;) {
    const uint32_t k = rd(n + KEY);
    if (k == key) {
      if (m) __builtin_prefetch(RC32_H(m));
      return n;
    }
    n = rd(n + LESS + 4 * (k < key));
    if (!m) continue;
    const uint32_t l = rd(m + KEY);
    m = l == key ? m : rd(m + LESS + 4 * (l < key));
  }
  return head;
}

// The same with keys of two words, compared as one number: the high word is the second. This one goes to the end: many
// parts of the game share the function, and a map that holds a key twice has to answer with the first.
static inline uint64_t rd64(uint32_t g) { uint64_t v; memcpy(&v, RC32_H(g), 8); return v; }
static inline uint32_t find64(uint32_t head, uint64_t key) {
  uint32_t at = head;
  for (uint32_t n = rd(head + ROOT); n;) {
    const uint32_t less = rd64(n + KEY) < key;
    at = less ? at : n;
    n = rd(n + LESS + 4 * less);
  }
  return at != head && rd64(at + KEY) == key ? at : head;
}

// --- calls of the game's functions ---------------------------------------------------------------------------------
#define BACK 0xfffffff0u  // the return address of a call from native code (rc32_teb.c), where no code is
static inline void call(rc_ctx *c, uint32_t fn, uint32_t self, const uint32_t *a, int n) {
  const uint64_t esp = c->r[4];
  uint32_t sp = (uint32_t)esp;
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, BACK);
  c->r[4] = sp;
  c->r[1] = self;
  leave();
  RC32_ICALL(c, fn);
  enter();
  if (__builtin_expect(c->ret_to != BACK, 0)) rc_fail("a property: a method returned to another address", c->ret_to);
  c->r[4] = esp;
}
#define METHOD(object, name) rd(rd(object) + 4 * RC_SLOT(name))

// What a call leaves in the registers is the game's too, where another function could tell: these take their arguments
// in registers of their own choosing, as only code compiled together does.
static inline void answer(rc_ctx *c, uint32_t eax, uint32_t ecx, uint32_t edx, uint32_t pops) {
  c->r[1] = ecx, c->r[2] = edx;
  leave();
  w32_guest_ret(c, eax, pops);
}
static void same(rc_ctx *c, const char *what, uint32_t eax, uint32_t ecx, uint32_t edx) {
  w32_native_checked(&w32_native_things, what,
                     (uint32_t)c->r[0] == eax && (uint32_t)c->r[1] == ecx && (uint32_t)c->r[2] == edx);
}

// The native way first, as these are short and called very often; the game's own and the comparison are apart
#define APART static __attribute__((noinline, cold)) void
#define NATIVE_ELSE(apart, c) \
  if (__builtin_expect(mode() != W32_NATIVE, 0)) return apart(c)

// --- the entities' properties --------------------------------------------------------------------------------------
// An entity has a class, which has what properties there are, by the hash of their name; and the values of its own.
// What a property is says which type it has, and whether each entity has a value of its own.
#define NO_SUCH 3u
#define NO_CLASS 6u
#define OTHER_TYPE 1u
#define FIXED 10u
#define NOT_NOW 11u
#define UNCHANGED 14u
#define WHAT_FIXED 0x01u   // entity_property_flags: it can't be set
#define WHAT_ALWAYS 0x20u  // it can be set in an entity that has none of the bits of LIVE
#define WHAT_SHARED_LIVE 0x08u  // the value is one that another part of the game keeps: in an entity with those bits,
#define WHAT_SHARED 0x10u       // and in one without
#define LIVE 3u                 // entity_state

void RC_WFN(entity_property_find)(rc_ctx *c);
APART find_apart(rc_ctx *c) {
  if (mode() == W32_GAMES_OWN) return RC_WFN(entity_property_find)(c);
  const uint32_t head = (uint32_t)c->r[1] + RC_OFF(entity_properties_map), at = find(head, (uint32_t)c->r[6]);
  const uint32_t found = at != head ? rd(at + KEY + 4) : 0;
  RC_WFN(entity_property_find)(c);
  same(c, "a property looked for", found, head, at);
}
void RC_FN(entity_property_find)(rc_ctx *c) {
  NATIVE_ELSE(find_apart, c);
  const uint32_t head = (uint32_t)c->r[1] + RC_OFF(entity_properties_map), at = find(head, (uint32_t)c->r[6]);
  answer(c, at != head ? rd(at + KEY + 4) : 0, head, at, 0);
}

static inline uint32_t values_of(uint32_t entity) { return entity + RC_OFF(entity_values_map); }
// The property of that name in the entity's class, if it has that type: 0, or what is wrong. NOT_THERE: the game's own
// is to have the call, as it writes a message. value_next: the entity's own value is looked for after it.
#define NOT_THERE 0xffffffffu
static inline uint32_t of_type(uint32_t entity, uint32_t name, uint32_t type, uint32_t *what, int value_next) {
  const uint32_t class = rd(entity + RC_OFF(entity_class));
  if (!class) return NO_CLASS;
  const uint32_t head = class + RC_OFF(entity_properties_map);
  const uint32_t at = value_next ? find_ahead(head, name, values_of(entity)) : find(head, name);
  if (at == head || !(*what = rd(at + KEY + 4))) return NOT_THERE;
  return rd(*what + RC_OFF(entity_property_type)) != type ? OTHER_TYPE : 0;
}
void RC_WFN(entity_property_of_type)(rc_ctx *c);
void RC_FN(entity_property_of_type)(rc_ctx *c) {
  const uint32_t sp = (uint32_t)c->r[4], entity = (uint32_t)c->r[1], out = rd(sp + 12);
  const int m = mode();
  uint32_t what = 0, r = m == W32_GAMES_OWN ? NOT_THERE : of_type(entity, rd(sp + 4), rd(sp + 8), &what, 0);
  if (m != W32_NATIVE || r == NOT_THERE) {
    RC_WFN(entity_property_of_type)(c);
    if (m == W32_BOTH && r != NOT_THERE)
      w32_native_checked(&w32_native_things, "a property of a type",
                         (uint32_t)c->r[0] == r && (r == NO_CLASS || rd(out) == what));
    return;
  }
  if (r != NO_CLASS) {
    enter();
    w32_wr32(out, what);
  }
  leave();
  w32_guest_ret(c, r, 12);
}

// The entity's own value of a property. The game's makes it when there is none yet
void RC_WFN(entity_property_value)(rc_ctx *c);
APART value_apart(rc_ctx *c) {
  if (mode() != W32_BOTH) return RC_WFN(entity_property_value)(c);
  const uint32_t what = (uint32_t)c->r[2], head = values_of(rd((uint32_t)c->r[4] + 4));
  const uint32_t at = find(head, rd(what + RC_OFF(entity_property_name))), value = at == head ? 0 : rd(at + KEY + 4);
  RC_WFN(entity_property_value)(c);
  if (at != head) same(c, "an entity's value", value, at, what);
}
void RC_FN(entity_property_value)(rc_ctx *c) {
  NATIVE_ELSE(value_apart, c);
  const uint32_t what = (uint32_t)c->r[2], head = values_of(rd((uint32_t)c->r[4] + 4));
  const uint32_t at = find(head, rd(what + RC_OFF(entity_property_name)));
  if (__builtin_expect(at == head, 0)) return value_apart(c);
  answer(c, rd(at + KEY + 4), at, what, 4);
}
static inline uint32_t value_of(rc_ctx *c, uint32_t entity, uint32_t what) {
  const uint32_t head = values_of(entity), at = find(head, rd(what + RC_OFF(entity_property_name)));
  if (__builtin_expect(at != head, 1)) return rd(at + KEY + 4);
  c->r[2] = what;
  call(c, RC_ADDR(entity_property_value), 0, &entity, 1);
  return (uint32_t)c->r[0];
}

// The value to read: the entity's own, the one kept somewhere else (left to the game), or what the property starts with
void RC_WFN(entity_property_current)(rc_ctx *c);
void RC_FN(entity_property_current)(rc_ctx *c) {
  const uint32_t what = (uint32_t)c->r[0], entity = rd((uint32_t)c->r[4] + 4), head = values_of(entity);
  const int m = mode();
  if (m == W32_GAMES_OWN) {
    RC_WFN(entity_property_current)(c);
    return;
  }
  const uint32_t at = find(head, rd(what + RC_OFF(entity_property_name)));
  uint32_t value, ecx = head;
  if (at != head) {
    value = rd(at + KEY + 4);
  } else {
    const uint32_t flags = rd(what + RC_OFF(entity_property_flags)), live = rd8(entity + RC_OFF(entity_state)) & LIVE;
    if (flags & (live ? WHAT_SHARED_LIVE : WHAT_SHARED)) {
      RC_WFN(entity_property_current)(c);
      return;
    }
    value = rd(what + RC_OFF(entity_property_start));
    if (!live) ecx = flags & ~0xffu;
  }
  if (m == W32_NATIVE) {
    answer(c, value, ecx, at, 4);
    return;
  }
  RC_WFN(entity_property_current)(c);
  same(c, "a value to read", value, ecx, at);
}

// A property read: a method of the value gets the name and where to put it
void RC_WFN(entity_property_get)(rc_ctx *c);
void RC_FN(entity_property_get)(rc_ctx *c) {
  const uint32_t name = (uint32_t)c->r[0], entity = (uint32_t)c->r[7], out = rd((uint32_t)c->r[4] + 4);
  if (mode() != W32_NATIVE) {
    RC_WFN(entity_property_get)(c);
    return;
  }
  enter();
  w32_wr32(out, 0);
  const uint32_t head = values_of(entity), at = find(head, name);
  uint32_t value;
  if (at != head) {
    value = rd(at + KEY + 4);
  } else {
    const uint32_t class = rd(entity + RC_OFF(entity_class));
    const uint32_t all = class + RC_OFF(entity_properties_map), there = class ? find(all, name) : 0;
    const uint32_t what = class && there != all ? rd(there + KEY + 4) : 0;
    if (!what) {
      leave();
      w32_guest_ret(c, class ? NO_SUCH : NO_CLASS, 4);
      return;
    }
    c->r[0] = what;
    call(c, RC_ADDR(entity_property_current), 0, &entity, 1);
    value = (uint32_t)c->r[0];
  }
  call(c, METHOD(value, entity_value_get), value, (uint32_t[]){name, out}, 2);
  leave();
  w32_guest_ret(c, (uint32_t)c->r[0], 4);
}

// A property set. Three of the game's functions do it: the value's method gets the name and what there is to set, one
// word or two; two of them tell the entity afterwards, if the value is another one now.
static inline uint32_t may_be_set(uint32_t entity, uint32_t what) {
  const uint32_t flags = rd(what + RC_OFF(entity_property_flags));
  if (flags & WHAT_FIXED) return FIXED;
  return !(rd8(entity + RC_OFF(entity_state)) & LIVE) && !(flags & WHAT_ALWAYS) ? NOT_NOW : 0;
}
// 0: the game's own is to have the call, and nothing is changed
static int set(rc_ctx *c, uint32_t entity, uint32_t type, const uint32_t *a, int n, uint32_t slot, int tell,
               uint32_t pops) {
  uint32_t what, r = of_type(entity, a[0], type, &what, 1);
  if (r == NOT_THERE) return 0;
  if (!r) r = may_be_set(entity, what);
  if (r) {
    leave();
    w32_guest_ret(c, r, pops);
    return 1;
  }
  enter();
  const uint32_t value = value_of(c, entity, what);
  call(c, rd(rd(value) + 4 * slot), value, a, n);
  r = (uint32_t)c->r[0];
  if (tell) {
    if (!r) call(c, METHOD(entity, entity_property_changed), entity, (uint32_t[]){a[0], value}, 2);
    if (r == UNCHANGED) r = 0;
  }
  leave();
  w32_guest_ret(c, r, pops);
  return 1;
}
void RC_WFN(entity_property_put)(rc_ctx *c);
void RC_FN(entity_property_put)(rc_ctx *c) {
  if (mode() == W32_NATIVE) {
    const uint32_t a[] = {(uint32_t)c->r[7], rd((uint32_t)c->r[4] + 4)};
    if (set(c, (uint32_t)c->r[6], (uint32_t)c->r[1], a, 2, RC_SLOT(entity_value_set), 0, 4)) return;
  }
  RC_WFN(entity_property_put)(c);
}
void RC_WFN(entity_property_set)(rc_ctx *c);
void RC_FN(entity_property_set)(rc_ctx *c) {
  if (mode() == W32_NATIVE) {
    const uint32_t sp = (uint32_t)c->r[4], a[] = {rd(sp + 4), rd(sp + 8)};
    if (set(c, (uint32_t)c->r[7], (uint32_t)c->r[1], a, 2, RC_SLOT(entity_value_set), 1, 8)) return;
  }
  RC_WFN(entity_property_set)(c);
}
void RC_WFN(entity_property_set_two)(rc_ctx *c);
void RC_FN(entity_property_set_two)(rc_ctx *c) {
  if (mode() == W32_NATIVE) {
    const uint32_t sp = (uint32_t)c->r[4], a[] = {rd(sp + 4), rd(sp + 8), rd(sp + 12)};
    if (set(c, (uint32_t)c->r[7], (uint32_t)c->r[1], a, 3, RC_SLOT(entity_value_set_two), 1, 12)) return;
  }
  RC_WFN(entity_property_set_two)(c);
}

// --- other searches in sorted trees --------------------------------------------------------------------------------
// The value's place of a number in a map. The game's makes it when there is none
void RC_WFN(numbered_place)(rc_ctx *c);
APART place_apart(rc_ctx *c) {
  if (mode() != W32_BOTH) return RC_WFN(numbered_place)(c);
  const uint32_t head = (uint32_t)c->r[2], at = find(head, rd((uint32_t)c->r[6]));
  RC_WFN(numbered_place)(c);
  if (at != head) same(c, "a number's place", at + KEY + 4, at, head);
}
void RC_FN(numbered_place)(rc_ctx *c) {
  NATIVE_ELSE(place_apart, c);
  const uint32_t head = (uint32_t)c->r[2], at = find(head, rd((uint32_t)c->r[6]));
  if (__builtin_expect(at == head, 0)) return place_apart(c);
  answer(c, at + KEY + 4, at, head, 0);
}

// The first entry whose key isn't less than an object's address, or the head. (The game takes the object at each step
// and lets it go again, which changes nothing: whoever asks has it.) (head@eax, where the object is), ret 4
void RC_WFN(by_object_place)(rc_ctx *c);
APART object_apart(rc_ctx *c) {
  if (mode() == W32_GAMES_OWN) return RC_WFN(by_object_place)(c);
  const uint32_t head = (uint32_t)c->r[0], key = rd(rd((uint32_t)c->r[4] + 4)), at = not_less(head, key);
  RC_WFN(by_object_place)(c);
  w32_native_checked(&w32_native_things, "an object's place", (uint32_t)c->r[0] == at);
}
void RC_FN(by_object_place)(rc_ctx *c) {
  NATIVE_ELSE(object_apart, c);
  const uint32_t at = not_less((uint32_t)c->r[0], rd(rd((uint32_t)c->r[4] + 4)));
  leave();
  w32_guest_ret(c, at, 4);
}

// What an object keeps under a number, or 0
void RC_WFN(numbered_kept)(rc_ctx *c);
APART kept_apart(rc_ctx *c) {
  if (mode() == W32_GAMES_OWN) return RC_WFN(numbered_kept)(c);
  const uint32_t head = (uint32_t)c->r[1] + RC_OFF(numbered_kept_map), at = find(head, rd((uint32_t)c->r[4] + 4));
  const uint32_t kept = at != head ? rd(at + KEY + 4) : 0;
  RC_WFN(numbered_kept)(c);
  same(c, "what is kept under a number", kept, head, at);
}
void RC_FN(numbered_kept)(rc_ctx *c) {
  NATIVE_ELSE(kept_apart, c);
  const uint32_t head = (uint32_t)c->r[1] + RC_OFF(numbered_kept_map), at = find(head, rd((uint32_t)c->r[4] + 4));
  answer(c, at != head ? rd(at + KEY + 4) : 0, head, at, 4);
}

// The entry of an id of two words, or the head: the drawn things of the entities, and many others
void RC_WFN(scene_things_find)(rc_ctx *c);
APART id_apart(rc_ctx *c) {
  if (mode() == W32_GAMES_OWN) return RC_WFN(scene_things_find)(c);
  const uint32_t head = (uint32_t)c->r[6], id = (uint32_t)c->r[2], at = find64(head, rd64(id));
  const uint32_t edx = rd(head + ROOT) ? rd(id + 4) : id;
  RC_WFN(scene_things_find)(c);
  same(c, "the entry of an id", at, 0, edx);
}
void RC_FN(scene_things_find)(rc_ctx *c) {
  NATIVE_ELSE(id_apart, c);
  const uint32_t head = (uint32_t)c->r[6], id = (uint32_t)c->r[2], edx = rd(head + ROOT) ? rd(id + 4) : id;
  answer(c, find64(head, rd64(id)), 0, edx, 0);
}

// The drawn thing of an entity's id, with one more that has it, or 0. (who has them@eax, where to put it, the id), ret
// 0xc; where it was put. The game counts it once more and back on the way; where that would be its end, a count that
// has come round, the game's own does it.
enum { THINGS = 0x20 };
static inline uint32_t thing_of(uint32_t head, uint64_t id) {
  const uint32_t at = find64(head, id);
  return at != head ? rd(at + KEY + 8) : 0;
}
void RC_WFN(scene_thing_held)(rc_ctx *c);
APART held_apart(rc_ctx *c) {
  if (mode() == W32_GAMES_OWN) return RC_WFN(scene_thing_held)(c);
  const uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 4);
  const uint32_t thing = thing_of((uint32_t)c->r[0] + THINGS, rd64(sp + 8)), had = thing ? rd(thing) : 0;
  RC_WFN(scene_thing_held)(c);
  if (thing && had == 0xffffffffu) return;  // (it has gone)
  w32_native_checked(&w32_native_things, "an id's thing held", (uint32_t)c->r[0] == out && rd(out) == thing);
}
void RC_FN(scene_thing_held)(rc_ctx *c) {
  NATIVE_ELSE(held_apart, c);
  const uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 4), head = (uint32_t)c->r[0] + THINGS;
  const uint32_t thing = thing_of(head, rd64(sp + 8)), had = thing ? rd(thing) : 0;
  if (__builtin_expect(thing && had == 0xffffffffu, 0)) return RC_WFN(scene_thing_held)(c);
  const uint32_t edx = rd(head + ROOT) ? rd(sp + 12) : sp + 8;
  enter();
  if (thing) w32_wr32(thing, had + 1);
  w32_wr32(out, thing);
  answer(c, out, 0, edx, 12);
}

// The entry of a name, or the head. A string {its text when it is short, else where that is; +0x10 where the text ends;
// +0x14 the address of the word before when the text is in the string}. Names are compared byte by byte, a name before
// what it begins.
typedef struct { const uint8_t *text; uint32_t n; } text;
static inline text text_of(uint32_t string) {
  const uint32_t from = rd(string + 0x14) == string + 0x10 ? string : rd(string);
  return (text){(const uint8_t *)RC32_H(from), rd(string + 0x10) - from};
}
static inline int order(text a, text b) {
  const uint8_t *p = a.text, *q = b.text;
  uint32_t n = a.n < b.n ? a.n : b.n;
  for (; n >= 8; n -= 8, p += 8, q += 8) {
    uint64_t x, y;
    memcpy(&x, p, 8), memcpy(&y, q, 8);
    if (x != y) return __builtin_bswap64(x) < __builtin_bswap64(y) ? -1 : 1;
  }
  for (; n; n--, p++, q++)
    if (*p != *q) return *p < *q ? -1 : 1;
  return a.n < b.n ? -1 : a.n > b.n;
}
static inline uint32_t find_name(uint32_t head, uint32_t name) {
  uint32_t at = head;
  int is = 0;
  uint32_t n = rd(head + ROOT);
  if (!n) return head;
  const text key = text_of(name);
  while (n) {
    const int o = order(text_of(n + KEY), key);
    if (o >= 0) at = n, is = !o;
    n = rd(n + LESS + 4 * (o < 0));
  }
  return is ? at : head;
}
void RC_WFN(named_find)(rc_ctx *c);
void RC_FN(named_find)(rc_ctx *c) {
  const uint32_t sp = (uint32_t)c->r[4], head = rd(sp + 4);
  const int m = mode();
  const uint32_t at = m == W32_GAMES_OWN ? 0 : find_name(head, rd(sp + 8));
  if (m == W32_NATIVE) {
    leave();
    w32_guest_ret(c, at, 8);
    return;
  }
  RC_WFN(named_find)(c);
  if (at) w32_native_checked(&w32_native_things, "the entry of a name", (uint32_t)c->r[0] == at);
}

// --- an event handed out -------------------------------------------------------------------------------------------
// Who listens is kept twice over: by the id an event is for (in either of two trees), whose entry has a tree of who
// asked, and by the kind of the event, whose entry has a ring of handlers. Every handler gets the event once for each
// of those who asked. While that goes on a count is up, and nobody is taken out. The next handler is fetched while the
// one before it works.
#define ASKED 0x18u  // an id's entry: the head of the tree of who asked, and in it, +8, the first of them
#define RING 0x14u   // a kind's entry: the ring's head {next, last}; a handler's place in it: {next, last, handler}
static inline uint32_t next_node(uint32_t n) {
  uint32_t m = rd(n + LESS + 4);
  if (m) {
    for (; m; m = rd(m + LESS)) n = m;
    return n;
  }
  for (m = rd(n + 4); n == rd(m + LESS + 4); m = rd(m + 4)) n = m;
  return rd(n + LESS + 4) != m ? m : n;
}
static inline void fetch(uint32_t g) { __builtin_prefetch(RC32_H(g)); }
static uint32_t hand_out(rc_ctx *c, uint32_t events, uint32_t event, uint32_t id, int other) {
  const uint32_t busy = events + RC_OFF(events_busy), kinds = events + RC_OFF(events_by_kind);
  if (!rd(busy) && rd8(events + RC_OFF(events_late))) call(c, METHOD(events, events_catch_up), events, 0, 0);
  const uint32_t up = rd(busy) + 1;
  w32_wr32(busy, up);
  if (!event) {
    w32_wr32(busy, up - 1);
    return (uint32_t)c->r[0];
  }
  const uint32_t ids = events + (other ? RC_OFF(events_by_other_id) : RC_OFF(events_by_id)), at = find64(ids, rd64(id));
  if (at == ids) {
    w32_wr32(busy, up - 1);
    return events;
  }
  const uint32_t asked = at + ASKED, first = rd(asked + LESS);
  fetch(first), fetch(rd(kinds + ROOT));
  call(c, METHOD(event, event_kind), event, 0, 0);
  const uint32_t kind = (uint32_t)c->r[0];
  uint32_t k = kinds;
  for (uint32_t n = rd(kinds + ROOT); n;) {
    const uint32_t less = rd(n + KEY) < kind;
    k = less ? k : n;
    n = rd(n + LESS + 4 * less);
  }
  if (k == kinds || rd(k + KEY) != kind) {
    w32_wr32(busy, rd(busy) - 1);
    return kind;
  }
  const uint32_t ring = k + RING;
  for (uint32_t h = rd(ring); h != ring; h = rd(h)) {
    const uint32_t after = rd(h);
    if (after != ring) fetch(rd(after + 8));
    for (uint32_t n = first; n != asked; n = next_node(n)) {
      const uint32_t handler = rd(h + 8), a[] = {rd(n + KEY), event, rd(id), rd(id + 4)};
      call(c, METHOD(handler, event_handle), handler, a, 4);
    }
  }
  w32_wr32(busy, rd(busy) - 1);
  return events;
}
void RC_WFN(events_hand_out)(rc_ctx *c);
void RC_FN(events_hand_out)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {  // (it can't be run twice: with =check the searches of the game's own are compared)
    RC_WFN(events_hand_out)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4];
  enter();
  const uint32_t r = hand_out(c, (uint32_t)c->r[1], rd(sp + 4), rd(sp + 8), rd8(sp + 12) != 0);
  leave();
  w32_guest_ret(c, r, 12);
}

// --- a box and a point ----------------------------------------------------------------------------------------------
// The box (three least and three greatest coordinates) grown to hold a point, for each of thousands of particles. One
// that has no size in any direction gets one. A coordinate that is no number changes nothing, and each is read again
// where the game reads it again, as the point may be a part of the box.
static inline void grow(float *least, float *greatest, const float *p) {
  for (int k = 0; k < 3; k++)
    if (least[k] > p[k]) least[k] = p[k];
  for (int k = 0; k < 3; k++)
    if (greatest[k] < p[k]) greatest[k] = p[k];
  for (int k = 0; k < 3; k++)
    if (!((float)((double)greatest[k] - least[k]) == 0)) return;
  for (int k = 0; k < 3; k++) greatest[k] = (float)(greatest[k] + 1.0);
}
void RC_WFN(box_with_point)(rc_ctx *c);
void RC_FN(box_with_point)(rc_ctx *c) {
  const uint32_t box = (uint32_t)c->r[1] + RC_OFF(box_least), point = rd((uint32_t)c->r[4] + 4);
  const int m = mode();
  if (m == W32_NATIVE) {
    enter();
    grow(RC32_H(box), RC32_H(box + 12), RC32_H(point));
    answer(c, (uint32_t)c->r[0], (uint32_t)c->r[1], point, 4);
    return;
  }
  float b[6], p[3];
  memcpy(b, RC32_H(box), 24), memcpy(p, RC32_H(point), 12);
  RC_WFN(box_with_point)(c);
  if (m == W32_GAMES_OWN || point - box + 11 < 35) return;  // (a point of the box itself)
  grow(b, b + 3, p);
  int same = 1;
  for (int k = 0; k < 6; k++) {
    const float g = ((const float *)RC32_H(box))[k];
    same &= !memcmp(&g, &b[k], 4) || (g != g && b[k] != b[k]);
  }
  w32_native_checked(&w32_native_things, "a box with a point", same);
}
