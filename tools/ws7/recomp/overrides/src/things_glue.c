// Override module `things`: the searches for the scene's things, native, on Linux (busy.h has the switch,
// RS_NATIVE_THINGS, as Learn & Play's is LP_NATIVE_THINGS): the entities' properties above all. Every frame the game
// sets and asks for hundreds of properties by the hash of their name, and each time it goes down two or three sorted
// trees, whose nodes are small blocks all over the heap: first the one with what properties there are, then the
// entity's own with the values it has so far. Learn & Play's are win-x86/shims/win32_things.c. (The two smallest of its
// searches, numbered_find and numbered_or_made here, are among the loops, loops_glue.c.)
//
// Each search here ends at the game's node. What is different is how it gets there: it stops where the key is, and it
// has no branch at each step that the processor can't foresee.
//
// check asks both and compares; what calls a method, which can't be called twice, is the game's own then, with the
// searches in it compared.
//
// Memory order: nothing here is told to another thread by plain memory; busy_enter and busy_leave stand around each
// function and around every call.
#include "busy_at.h"
#include "rc_ov.h"

static busy_part part = {"RS_NATIVE_THINGS", "searches for the scene's things", -1};

// --- the sorted trees -----------------------------------------------------------------------------------------------
// The C++ library's map: a head {colour, +8 the root, first, last}, and nodes {colour, parent, what is less, what is
// greater, the key, the value}
enum { ROOT = 8, FIRST = 0x10, LESS = 0x10, MORE = 0x18, KEY = 0x20, VALUE = 0x28 };
// The node with that key; the head: there is none. A map holds a key once, so the search is over where the key is; the
// game's goes on to the end of the branch.
static inline uint64_t find(uint64_t head, uint32_t key) {
  for (uint64_t n = r64(head + ROOT); n;) {
    const uint32_t k = r32(n + KEY);
    if (k == key) return n;
    n = r64(n + LESS + 8 * (uint64_t)(k < key));
  }
  return head;
}
// The same, and at each step one in another tree too, for the same key: what is looked for there next is then on its
// way from memory. That tree is only read, and nothing is answered from it.
static inline uint64_t find_ahead(uint64_t head, uint32_t key, uint64_t next) {
  uint64_t m = r64(next + ROOT);
  for (uint64_t n = r64(head + ROOT); n;) {
    const uint32_t k = r32(n + KEY);
    if (k == key) {
      if (m) __builtin_prefetch(P(m));
      return n;
    }
    n = r64(n + LESS + 8 * (uint64_t)(k < key));
    if (!m) continue;
    const uint32_t l = r32(m + KEY);
    m = l == key ? m : r64(m + LESS + 8 * (uint64_t)(l < key));
  }
  return head;
}
// The same with keys of 64 bits. This one goes to the end, as a map that holds a key twice answers with the first.
static inline uint64_t find64(uint64_t head, uint64_t key) {
  uint64_t at = head;
  for (uint64_t n = r64(head + ROOT); n;) {
    const uint64_t less = r64(n + KEY) < key;
    at = less ? at : n;
    n = r64(n + LESS + 8 * less);
  }
  return at != head && r64(at + KEY) == key ? at : head;
}
// What comes after a node; after the last of all the head
static inline uint64_t next_node(uint64_t n) {
  uint64_t m = r64(n + MORE);
  if (m) {
    for (; m; m = r64(m + LESS)) n = m;
    return n;
  }
  for (m = r64(n + 8); n == r64(m + MORE); m = r64(m + 8)) n = m;
  return r64(n + MORE) != m ? m : n;
}

// --- the entities' properties ---------------------------------------------------------------------------------------
// An entity has a class, which has what properties there are, by the hash of their name; and the values of its own.
// What a property is says which type it has, and whether each entity has a value of its own.
enum { NO_SUCH = 3, NO_CLASS = 6, OTHER_TYPE = 1, FIXED = 10, NOT_NOW = 11, UNCHANGED = 14 };
#define WHAT_FIXED 0x01u   // entity_property_flags: it can't be set
#define WHAT_ALWAYS 0x20u  // it can be set in an entity that has none of the bits of LIVE
#define WHAT_SHARED_LIVE 0x08u  // the value is one that another part of the game keeps: in an entity with those bits,
#define WHAT_SHARED 0x10u       // and in one without
#define LIVE 3u                 // entity_state
static inline uint64_t values_of(uint64_t entity) { return entity + RC_OFF(entity_values_map); }

// The property of that name in the entity's class, if it has that type: 0, or what is wrong. NOT_THERE: the game's own
// is to have the call, as it writes a message. value_next: the entity's own value is looked for after it.
#define NOT_THERE 0xffffffffu
static inline uint32_t of_type(uint64_t entity, uint32_t name, uint32_t type, uint64_t *what, int value_next) {
  const uint64_t class = r64(entity + RC_OFF(entity_class));
  if (!class) return NOT_THERE;
  const uint64_t head = class + RC_OFF(entity_properties_map);
  const uint64_t at = value_next ? find_ahead(head, name, values_of(entity)) : find(head, name);
  if (at == head || !(*what = r64(at + VALUE))) return NOT_THERE;
  return r32(*what + RC_OFF(entity_property_type)) != type ? OTHER_TYPE : 0;
}
// (entity, name, type, where to put it)
BUSY_PLAIN_OWN(entity_property_of_type)
static int entity_property_of_type_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  uint64_t what;
  (void)c;
  *r = of_type(a[0], (uint32_t)a[1], (uint32_t)a[2], &what, 0);
  if (*r == NOT_THERE) return 0;
  w64(a[3], what);
  return 1;
}
static uint64_t entity_property_of_type_both(rc_ctx *c, const uint64_t a[6]) {
  uint64_t what = 0;
  const uint32_t r = of_type(a[0], (uint32_t)a[1], (uint32_t)a[2], &what, 0);
  const uint64_t own = entity_property_of_type_own(c, a);
  if (r != NOT_THERE) busy_checked(&part, "a property of a type", (uint32_t)own == r && r64(a[3]) == what);
  return own;
}
BUSY_PLAIN(entity_property_of_type, part)

// The value to read: the entity's own, the one kept somewhere else (left to the game), or what the property starts
// with. (entity, what)
BUSY_PLAIN_OWN(entity_property_current)
static int entity_property_current_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t entity = a[0], what = a[1], head = values_of(entity);
  const uint64_t at = find(head, r32(what + RC_OFF(entity_property_name)));
  (void)c;
  if (at != head) return *r = r64(at + VALUE), 1;
  if (r32(what + RC_OFF(entity_property_flags)) &
      (r8(entity + RC_OFF(entity_state)) & LIVE ? WHAT_SHARED_LIVE : WHAT_SHARED))
    return 0;
  return *r = r64(what + RC_OFF(entity_property_start)), 1;
}
BUSY_PLAIN_LOOK(entity_property_current, part, BUSY_SAME)

// A property read: a method of the value gets the name and where to put it. (entity, name, out)
BUSY_PLAIN_OWN(entity_property_get)
static int entity_property_get_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t entity = a[0], name = (uint32_t)a[1], out = a[2], head = values_of(entity);
  w32(out, 0);
  const uint64_t at = find(head, (uint32_t)name);
  uint64_t value;
  if (at != head) {
    value = r64(at + VALUE);
  } else {
    const uint64_t class = r64(entity + RC_OFF(entity_class)), all = class + RC_OFF(entity_properties_map);
    if (!class) return *r = NO_CLASS, 1;
    const uint64_t there = find(all, (uint32_t)name), what = there != all ? r64(there + VALUE) : 0;
    if (!what) return *r = NO_SUCH, 1;
    if (!entity_property_current_native(c, (uint64_t[6]){entity, what}, &value))
      value = call_plain(c, RC_GA(entity_property_current), FROM(entity_property_get), entity, what, 0, 0);
  }
  *r = call_plain(c, METHOD(value, entity_value_get), FROM(entity_property_get), value, name, out, 0);
  return 1;
}
static uint64_t entity_property_get_both(rc_ctx *c, const uint64_t a[6]) { return entity_property_get_own(c, a); }
BUSY_PLAIN(entity_property_get, part)

// A property set. Three of the game's functions do it: the value's method gets the name and what there is to set, one
// thing or two; two of them tell the entity afterwards, if the value is another one now. 0: the game's own is to have
// the call, and nothing is changed
static inline int set(rc_ctx *c, uint64_t from, uint64_t entity, uint32_t name, uint64_t x, uint64_t y, uint32_t type,
                      uint32_t slot, int tell, uint64_t *r) {
  uint64_t what;
  const uint32_t wrong = of_type(entity, name, type, &what, 1);
  if (wrong == NOT_THERE) return 0;
  if (wrong) return *r = wrong, 1;
  const uint32_t flags = r32(what + RC_OFF(entity_property_flags));
  if (flags & WHAT_FIXED) return *r = FIXED, 1;
  if (!(r32(entity + RC_OFF(entity_state)) & LIVE) && !(flags & WHAT_ALWAYS)) return *r = NOT_NOW, 1;
  const uint64_t head = values_of(entity), at = find(head, r32(what + RC_OFF(entity_property_name)));
  // (its own value; the game makes it where there is none yet)
  const uint64_t value = at != head ? r64(at + VALUE) :
      call_plain(c, RC_GA(numbered_or_made), from, entity, what, 0, 0);
  *r = call_plain(c, r64(r64(value) + 8 * slot), from, value, name, x, y);
  if (!tell) return 1;
  if (!(uint32_t)*r) call_plain(c, METHOD(entity, entity_property_changed), from, entity, name, value, 0);
  if ((uint32_t)*r == UNCHANGED) *r = 0;
  return 1;
}
// (entity, name, value, type)
BUSY_PLAIN_OWN(entity_property_put)
static int entity_property_put_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  return set(c, FROM(entity_property_put), a[0], (uint32_t)a[1], a[2], 0, (uint32_t)a[3], RC_SLOT(entity_value_set), 0,
             r);
}
static uint64_t entity_property_put_both(rc_ctx *c, const uint64_t a[6]) { return entity_property_put_own(c, a); }
BUSY_PLAIN(entity_property_put, part)
BUSY_PLAIN_OWN(entity_property_set)
static int entity_property_set_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  return set(c, FROM(entity_property_set), a[0], (uint32_t)a[1], a[2], 0, (uint32_t)a[3], RC_SLOT(entity_value_set), 1,
             r);
}
static uint64_t entity_property_set_both(rc_ctx *c, const uint64_t a[6]) { return entity_property_set_own(c, a); }
BUSY_PLAIN(entity_property_set, part)
// (entity, name, one, two, type)
BUSY_PLAIN_OWN(entity_property_set_two)
static int entity_property_set_two_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  return set(c, FROM(entity_property_set_two), a[0], (uint32_t)a[1], a[2], a[3], (uint32_t)a[4],
             RC_SLOT(entity_value_set_two), 1, r);
}
static uint64_t entity_property_set_two_both(rc_ctx *c, const uint64_t a[6]) {
  return entity_property_set_two_own(c, a);
}
BUSY_PLAIN(entity_property_set_two, part)

// --- other searches in sorted trees ---------------------------------------------------------------------------------
// What an object keeps under a number: its answer, a double; 0 where there is none. (object, number)
enum { KEPT_ANSWERS = 0x10 };  // its method
void RC_FN(numbered_kept)(rc_ctx *c) {
  if (busy_mode(&part) != BUSY_NATIVE) {
    BUSY_GAMES(numbered_kept, c);
    return;
  }
  const uint64_t head = c->r[7] + RC_OFF(numbered_kept_map);
  ENTER(c);
  const uint64_t at = find(head, (uint32_t)c->r[6]), kept = at != head ? r64(at + VALUE) : 0;
  c->x[0] = (rc_v128){0, 0};
  if (kept) call(c, r64(r64(kept) + KEPT_ANSWERS), FROM(numbered_kept), kept, c->r[6]);
  LEAVE(c);
  ov_ret_void(c);
}

// The drawn thing of an entity's id, with one more that has it. (where to put it, who has them, id)
enum { THINGS = 0x40 };
BUSY_PLAIN_OWN(scene_thing_held)
static inline uint64_t thing_of(uint64_t holder, uint64_t id) {
  const uint64_t head = holder + THINGS;
  if (!r64(head + ROOT)) return 0;  // (the id isn't read then)
  const uint64_t at = find64(head, r64(id));
  return at != head ? r64(at + VALUE) : 0;
}
static int scene_thing_held_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t thing = thing_of(a[1], a[2]);
  (void)c;
  if (thing && r32(thing) == 0xffffffffu) return 0;  // (the game's lets it go then)
  if (thing) w32(thing, r32(thing) + 1);
  w64(a[0], thing);
  return *r = a[0], 1;
}
static uint64_t scene_thing_held_both(rc_ctx *c, const uint64_t a[6]) {
  const uint64_t thing = thing_of(a[1], a[2]), own = scene_thing_held_own(c, a);
  busy_checked(&part, "the thing of an id", own == a[0] && r64(a[0]) == thing);
  return own;
}
BUSY_PLAIN(scene_thing_held, part)

// The entry of a name, or the head. A string {its text when it is short, else where that is; +0x10 where the text ends;
// +0x18 the address of the word before when the text is in the string}. Names are compared byte by byte, a name before
// what it begins.
typedef struct { const uint8_t *text; int64_t n; } text;
static inline text text_of(uint64_t string) {
  const uint64_t from = r64(string + 0x18) == string + 0x10 ? string : r64(string);
  return (text){P(from), (int64_t)(r64(string + 0x10) - from)};
}
static inline int order(text a, text b) {
  const uint8_t *p = a.text, *q = b.text;
  int64_t n = a.n < b.n ? a.n : b.n;
  for (; n >= 8; n -= 8, p += 8, q += 8) {
    uint64_t x, y;
    memcpy(&x, p, 8), memcpy(&y, q, 8);
    if (x != y) return __builtin_bswap64(x) < __builtin_bswap64(y) ? -1 : 1;
  }
  for (; n; n--, p++, q++)
    if (*p != *q) return *p < *q ? -1 : 1;
  return a.n < b.n ? -1 : a.n > b.n;
}
// (map, name)
BUSY_PLAIN_OWN(named_find)
static int named_find_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t head = a[0];
  uint64_t n = r64(head + ROOT), at = head;
  (void)c;
  if (!n) return *r = head, 1;
  const text key = text_of(a[1]);
  int is = 0;
  while (n) {
    const int o = order(text_of(n + KEY), key);
    if (o >= 0) at = n, is = !o;
    n = r64(n + LESS + 8 * (uint64_t)(o < 0));
  }
  return *r = is ? at : head, 1;
}
BUSY_PLAIN_LOOK(named_find, part, BUSY_SAME)

// --- an event handed out --------------------------------------------------------------------------------------------
// Who listens is kept twice over: by the id an event is for (in either of two trees), whose entry has a tree of who
// asked, and by the kind of the event, whose entry has a ring of handlers. Every handler gets the event once for each
// of those who asked. While that goes on a count is up, and nobody is taken out. The next handler is fetched while the
// one before it works. (events, event, id, which of the two trees)
enum { EVENT_FLAGS = 0xc, WRITTEN = 0x200 };  // (an event that the log may have a line for: the game's own)
BUSY_PLAIN_OWN(events_hand_out)
static int events_hand_out_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t events = a[0], event = a[1], id = a[2], busy = events + RC_OFF(events_busy);
  if (!event || r32(event + EVENT_FLAGS) & WRITTEN) return 0;
  *r = 0;
  if (!r32(busy) && r8(events + RC_OFF(events_late)))
    call_plain(c, METHOD(events, events_catch_up), FROM(events_hand_out), events, 0, 0, 0);
  w32(busy, r32(busy) + 1);
  const uint64_t ids = events + ((uint8_t)a[3] ? RC_OFF(events_by_other_id) : RC_OFF(events_by_id));
  const uint64_t kinds = events + RC_OFF(events_by_kind), at = r64(ids + ROOT) ? find64(ids, r64(id)) : ids;
  if (at != ids) {
    const uint64_t asked = at + VALUE, first = r64(asked + FIRST);
    __builtin_prefetch(P(first)), __builtin_prefetch(P(r64(kinds + ROOT)));
    const uint32_t kind = (uint32_t)call_plain(c, METHOD(event, event_kind), FROM(events_hand_out), event, 0, 0, 0);
    const uint64_t k = find(kinds, kind), ring = k + VALUE;
    for (uint64_t h = k != kinds ? r64(ring) : ring; h != ring; h = r64(h)) {
      const uint64_t after = r64(h);
      if (after != ring) __builtin_prefetch(P(r64(after + 0x10)));
      for (uint64_t n = first; n != asked; n = next_node(n)) {
        const uint64_t handler = r64(h + 0x10), its_id = r64(id);
        call_plain(c, METHOD(handler, event_handle), FROM(events_hand_out), handler, r64(n + KEY), event, G(&its_id));
      }
    }
  }
  w32(busy, r32(busy) - 1);
  return 1;
}
static uint64_t events_hand_out_both(rc_ctx *c, const uint64_t a[6]) { return events_hand_out_own(c, a); }
BUSY_PLAIN(events_hand_out, part)

// --- a box and a point ----------------------------------------------------------------------------------------------
// For each of thousands of particles, where the picture's maker is of another class than particles_glue.c's.
// (who has the box, a point)
BUSY_PLAIN_OWN(box_with_point)
static int box_with_point_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)c;
  box_grows(P(a[0] + RC_OFF(box_least)), P(a[1]));
  return *r = 0, 1;
}
static uint64_t box_with_point_both(rc_ctx *c, const uint64_t a[6]) {
  const uint64_t box = a[0] + RC_OFF(box_least);
  const int apart = a[1] + 12 <= box || a[1] >= box + 24;  // (not a point of the box itself)
  float b[6], p[3];
  memcpy(b, P(box), sizeof b), memcpy(p, P(a[1]), sizeof p);
  const uint64_t own = box_with_point_own(c, a);
  box_grows(b, p);
  if (apart) busy_checked(&part, "a box with a point", same_bits_or_nan(b, P(box), 6));
  return own;
}
BUSY_PLAIN(box_with_point, part)
