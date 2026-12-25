// The rest of the engine's scene that a song's frames spend their time in, native (docs/windows/DESIGN.md "Libraries";
// win32_scene.c has the update and the gathering, and the switch, LP_NATIVE_SCENE).
//
// Most of these functions are short, and most of their time goes to waiting for memory: they go through a list of
// pointers and look at one or two fields of each thing in it. So here, too, what a loop comes to next is fetched ahead
// of it (from the list itself, which the loop is reading anyway), and a node goes to a node below it without leaving
// the C code. A fetch can't fault, whatever the pointer is. What is read is read when the game reads it: a list may be
// changed by the methods called on the way, so its place and its length are read again for each entry, as in the game.
//
// LP_NATIVE_SCENE=check: what only answers a question or only works something out runs both ways and is compared. What
// calls methods that change things can't be run twice: there the game's own runs. scene_compare.c has both.
//
// Memory order: as in win32_scene.c, a fence at the function's edges and around every call of the game's code.
#include "win32_scene_walk.h"

static inline void fetch(uint32_t g) { __builtin_prefetch(RC32_H(g)); }
static inline void done(rc_ctx *c, uint32_t eax, uint32_t pops) {
  leave();
  w32_guest_ret(c, eax, pops);
}

// --- nodes and what is below them ---------------------------------------------------------------------------------
// The child at place i, with the two after it fetched (their class and flags, and a node's list of children)
static inline uint32_t child_at(uint32_t o, uint32_t i) {
  const uint32_t children = rd(o + RC_OFF(node_children));
  if (i + 2 < rd16(o + RC_OFF(node_children_used))) {
    const uint32_t later = rd(children + 4 * i + 8);
    fetch(later), fetch(later + RC_OFF(node_children));
  }
  return rd(children + 4 * i);
}
static inline int hidden(uint32_t o) { return rd8(o + RC_OFF(object_flags)) & HIDDEN; }

static void node_gathered(rc_ctx *c, uint32_t o, uint32_t view) {
  for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
    const uint32_t child = child_at(o, i);
    if (!child || hidden(o)) continue;
    const uint32_t fn = METHOD(rd(child), object_gathered);
    if (fn == RC_ADDR(node_gathered)) node_gathered(c, child, view);
    else method(c, fn, child, &view, 1);
  }
}
static void node_draw(rc_ctx *c, uint32_t o) {
  if (hidden(o)) return;
  for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
    const uint32_t child = child_at(o, i);
    if (!child || hidden(o)) continue;
    const uint32_t fn = METHOD(rd(child), object_draw);
    if (fn == RC_ADDR(node_draw)) node_draw(c, child);
    else method(c, fn, child, 0, 0);
  }
}
static void node_draw_sorted(rc_ctx *c, uint32_t o, uint32_t list) {
  if (hidden(o)) return;
  for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
    const uint32_t child = child_at(o, i);
    if (!child || hidden(child)) continue;
    const uint32_t fn = METHOD(rd(child), object_draw_sorted);
    if (fn == RC_ADDR(node_draw_sorted)) node_draw_sorted(c, child, list);
    else method(c, fn, child, &list, 1);
  }
}

void RC_WFN(node_gathered)(rc_ctx *c);
void RC_FN(node_gathered)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(node_gathered)(c);
    return;
  }
  enter();
  node_gathered(c, (uint32_t)c->r[1], rd((uint32_t)c->r[4] + 4));
  done(c, (uint32_t)c->r[0], 4);
}
void RC_WFN(node_draw)(rc_ctx *c);
void RC_FN(node_draw)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(node_draw)(c);
    return;
  }
  enter();
  node_draw(c, (uint32_t)c->r[1]);
  done(c, (uint32_t)c->r[0], 0);
}
void RC_WFN(node_draw_sorted)(rc_ctx *c);
void RC_FN(node_draw_sorted)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(node_draw_sorted)(c);
    return;
  }
  enter();
  node_draw_sorted(c, (uint32_t)c->r[1], rd((uint32_t)c->r[4] + 4));
  done(c, (uint32_t)c->r[0], 4);
}

// --- a mesh's modifiers -------------------------------------------------------------------------------------------
// The modifiers that have begun and that `which` is about (the steps it names: where they began, where they have to be
// done) are ended, before the mesh is drawn.
#define ANY_STEP 0x8000u
static inline int has_step(uint32_t steps, uint32_t n, uint32_t step) {
  if (step == ANY_STEP) return n != 0;
  for (uint32_t k = 0; k < n; k++)
    if (rd16(steps + 2 * k) == step) return 1;
  return 0;
}
static void modifiers_ready(rc_ctx *c, uint32_t mesh, uint32_t which) {
  const uint32_t a[2] = {mesh, which};
  for (uint32_t k = 1; k < rd8(mesh + RC_OFF(mesh_modifiers_used)); k++)
    fetch(rd(mesh + RC_OFF(mesh_modifiers) + 4 * k));
  for (uint32_t k = 0; k < rd8(mesh + RC_OFF(mesh_modifiers_used)); k++) {
    const uint32_t m = rd(mesh + RC_OFF(mesh_modifiers) + 4 * k);
    // (the game's shift takes the number's low five bits)
    if (!(rd8(mesh + RC_OFF(mesh_modifiers_running)) & 1u << (k & 31))) continue;
    if (has_step(rd(m + RC_OFF(modifier_begin_steps)), rd(m + RC_OFF(modifier_begin_count)), rd16(which + 4)) &&
        has_step(rd(m + RC_OFF(modifier_end_steps)), rd(m + RC_OFF(modifier_end_count)), rd16(which + 6)))
      method(c, METHOD(rd(m), modifier_end), m, a, 2);
  }
}
void RC_WFN(mesh_modifiers_ready)(rc_ctx *c);
void RC_FN(mesh_modifiers_ready)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(mesh_modifiers_ready)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4];
  enter();
  modifiers_ready(c, rd(sp + 4), rd(sp + 8));
  done(c, (uint32_t)c->r[0], 8);
}

// A mesh drawn: what changes it has to be done with it, then it goes to the renderer with its properties and effects
#define UNTIL_DRAWN 0x80408000u  // any step it began at, and the one it has to be done by
void RC_WFN(mesh_draw_now)(rc_ctx *c);
void RC_FN(mesh_draw_now)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(mesh_draw_now)(c);
    return;
  }
  const uint32_t mesh = (uint32_t)c->r[1], sp = (uint32_t)c->r[4], renderer = rd(sp + 4), which = sp - 12;
  const uint64_t esp = c->r[4];
  enter();
  w32_wr32(which + 4, UNTIL_DRAWN);
  c->r[4] = which;  // (the calls' arguments go below it)
  modifiers_ready(c, mesh, which);
  w32_wr32(renderer + RC_OFF(renderer_properties), rd(mesh + RC_OFF(drawn_properties)));
  w32_wr32(renderer + RC_OFF(renderer_effects), rd(mesh + RC_OFF(object_effects)));
  for (uint32_t k = rd(mesh + RC_OFF(object_controllers)); k; k = rd(k + RC_OFF(controller_next)))
    method(c, METHOD(rd(k), controller_ready), k, 0, 0);
  c->r[0] = mesh;
  method(c, RC_ADDR(mesh_hand_over), mesh, &renderer, 1);
  c->r[4] = esp;
  done(c, (uint32_t)c->r[0], 4);
}

// --- what is asked of an object -----------------------------------------------------------------------------------
// The game asks an object for its class, and a property for its kind, by a method that answers with a number of its
// own. The answer is the vtable's, so it is read out of the method once and kept. (Two threads that keep different ones
// in the same place take turns, and each reads its entry whole.) A method that is no such number is called each time.
static int answers(uint32_t fn, uint32_t *what) {
  const uint8_t *code = RC32_H(fn);
  if (code[0] == 0x33 && code[1] == 0xc0 && code[2] == 0xc3) return *what = 0, 1;  // xor eax, eax; ret
  if (code[0] != 0xb8 || code[5] != 0xc3) return 0;                                 // mov eax, number; ret
  memcpy(what, code + 1, 4);
  return 1;
}
static uint32_t kind_of(rc_ctx *c, uint32_t property) {
  static uint64_t known[64];  // {vtable, kind}
  const uint32_t vtable = rd(property);
  uint64_t *at = &known[vtable >> 2 & 63], k = __atomic_load_n(at, __ATOMIC_RELAXED);
  if (__builtin_expect((uint32_t)(k >> 32) == vtable, 1)) return (uint32_t)k;
  uint32_t kind;
  if (!answers(METHOD(vtable, property_kind), &kind)) {
    method(c, METHOD(vtable, property_kind), property, 0, 0);
    return (uint32_t)c->r[0];
  }
  __atomic_store_n(at, (uint64_t)vtable << 32 | kind, __ATOMIC_RELAXED);
  return kind;
}
// Whether the object's class is `class` or made from it
static int is_a(rc_ctx *c, uint32_t o, uint32_t class) {
  static uint64_t known[64];  // {vtable, class with the answer in its lowest bit}
  const uint32_t vtable = rd(o);
  uint64_t *at = &known[(vtable >> 2 ^ class >> 3) & 63], k = __atomic_load_n(at, __ATOMIC_RELAXED);
  const uint64_t want = (uint64_t)vtable << 32 | class;
  if (__builtin_expect((k & ~1ull) == want && !(class & 1), 1)) return k & 1;
  uint32_t of;
  const int fixed = answers(METHOD(vtable, object_class), &of);
  if (!fixed) method(c, METHOD(vtable, object_class), o, 0, 0), of = (uint32_t)c->r[0];
  while (of && of != class) of = rd(of + RC_OFF(class_parent));
  if (fixed && !(class & 1)) __atomic_store_n(at, want | (of != 0), __ATOMIC_RELAXED);
  return of != 0;
}

// The object's property of a kind, or 0
static uint32_t property_of(rc_ctx *c, uint32_t o, uint32_t kind) {
  for (uint32_t at = rd(o + RC_OFF(object_properties)); at;) {
    const uint32_t p = rd(at + RC_OFF(list_item_value));
    at = rd(at);
    fetch(at);
    if (p && kind_of(c, p) == kind) return p;
  }
  return 0;
}
void RC_WFN(object_property)(rc_ctx *c);
void RC_FN(object_property)(rc_ctx *c) {
  const uint32_t o = (uint32_t)c->r[0], kind = rd((uint32_t)c->r[4] + 4);
  const int m = mode();
  uint32_t p = 0;
  if (m != W32_GAMES_OWN) {
    enter();
    p = property_of(c, o, kind);
    leave();
  }
  if (m == W32_NATIVE) {
    w32_guest_ret(c, p, 4);
    return;
  }
  c->r[0] = o;
  RC_WFN(object_property)(c);
  if (m == W32_BOTH) w32_native_checked(&w32_native_scene, "a property looked for", (uint32_t)c->r[0] == p);
}

// What hangs on an object by a name: the pointers are in the order of their names' addresses. The numbers are the
// game's, 16 bits with a sign, and so is the order of the looks: of two with one name it is the same that is found.
static uint32_t named_as(uint32_t o, uint32_t name) {
  if (!name) return 0;
  const uint32_t list = rd(o + RC_OFF(object_extras));
  int lo = 0, hi = (int16_t)(rd16(o + RC_OFF(object_extras_used)) - 1);
  while (lo <= hi) {
    const int k = (int16_t)((lo + hi) >> 1);
    const uint32_t it = rd(list + 4 * (uint32_t)k), d = name - rd(it + RC_OFF(extra_name));
    if (!d) return rd(list + 4 * (uint32_t)k);
    if ((int32_t)d > 0) lo = (int16_t)(k + 1);
    else hi = (int16_t)(k - 1);
  }
  return 0;
}
void RC_WFN(object_named_as)(rc_ctx *c);
void RC_FN(object_named_as)(rc_ctx *c) {
  const uint32_t o = (uint32_t)c->r[0], name = (uint32_t)c->r[1];
  const int m = mode();
  uint32_t it = 0;
  if (m != W32_GAMES_OWN) {
    enter();
    it = named_as(o, rd(name));
    leave();
  }
  if (m == W32_NATIVE) {
    w32_guest_ret(c, it, 0);
    return;
  }
  RC_WFN(object_named_as)(c);
  if (m == W32_BOTH) w32_native_checked(&w32_native_scene, "what has a name", (uint32_t)c->r[0] == it);
}

// Every object of a class, from this one down, into a list
static void put_into(rc_ctx *c, uint32_t list, uint32_t o) {
  const uint64_t esp = c->r[4], esi = c->r[6];
  const uint32_t what = (uint32_t)esp - 4;
  w32_wr32(what, o);
  c->r[4] = what, c->r[6] = list;
  method(c, RC_ADDR(list_put), list, &what, 1);
  c->r[4] = esp, c->r[6] = esi;
}
static void node_find(rc_ctx *c, uint32_t o, uint32_t class, uint32_t list) {
  if (class && is_a(c, o, class)) put_into(c, list, o);
  for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
    const uint32_t child = child_at(o, i);
    if (!child) continue;
    const uint32_t fn = METHOD(rd(child), object_find);
    if (fn == RC_ADDR(node_find)) node_find(c, child, class, list);
    else if (fn != RC_ADDR(object_find)) method(c, fn, child, (uint32_t[]){class, list}, 2);
    else if (class && is_a(c, child, class)) put_into(c, list, child);
  }
}
void RC_WFN(node_find)(rc_ctx *c);
void RC_FN(node_find)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(node_find)(c);
    return;
  }
  const uint32_t o = (uint32_t)c->r[1], sp = (uint32_t)c->r[4];
  enter();
  node_find(c, o, rd(sp + 4), rd(sp + 8));
  done(c, (uint32_t)c->r[0], 8);
}
void RC_WFN(object_find)(rc_ctx *c);
void RC_FN(object_find)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(object_find)(c);
    return;
  }
  const uint32_t o = (uint32_t)c->r[1], sp = (uint32_t)c->r[4], class = rd(sp + 4), list = rd(sp + 8);
  enter();
  if (class && is_a(c, o, class)) put_into(c, list, o);
  done(c, (uint32_t)c->r[0], 8);
}

// --- a scene's entries, each shown to a visitor ---------------------------------------------------------------------
// The first list has places that aren't in use, the second hasn't. An entry that is on is shown: the number of what it
// is an entry of, and its key. A visitor that answers yes ends it.
static int entry_visited(rc_ctx *c, uint32_t visitor, uint32_t entry) {
  if (!(rd8(entry + RC_OFF(scene_entry_on)) & 1)) return 0;
  const uint32_t number = rd(entry + RC_OFF(scene_entry_of)) + RC_OFF(scene_entry_number);
  method(c, rd(rd(visitor)), visitor, (uint32_t[]){rd(number), rd(number + 4), entry + RC_OFF(scene_entry_key)}, 3);
  return (uint8_t)c->r[0] != 0;
}
static inline void entry_ahead(uint32_t at, uint32_t end) {
  if (end - at <= 6 * 4) return;
  const uint32_t later = rd(at + 6 * 4);
  fetch(later), fetch(later + RC_OFF(scene_entry_on));
}
static int entries_visited(rc_ctx *c, uint32_t visitor, uint32_t o) {
  for (uint32_t at = rd(o + RC_OFF(scene_entries)); at != rd(o + RC_OFF(scene_entries_end)); at += 4) {
    const int32_t k = (int32_t)(at - rd(o + RC_OFF(scene_entries))) >> 2;
    entry_ahead(at, rd(o + RC_OFF(scene_entries_end)));
    if (rd(rd(o + RC_OFF(scene_entries_used)) + 4 * (uint32_t)k) && entry_visited(c, visitor, rd(at))) return 1;
  }
  for (uint32_t at = rd(o + RC_OFF(scene_entries_more)); at != rd(o + RC_OFF(scene_entries_more_end)); at += 4) {
    entry_ahead(at, rd(o + RC_OFF(scene_entries_more_end)));
    if (entry_visited(c, visitor, rd(at))) return 1;
  }
  return 0;
}
void RC_WFN(scene_entries_visit)(rc_ctx *c);
void RC_FN(scene_entries_visit)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(scene_entries_visit)(c);
    return;
  }
  enter();
  const uint32_t ended = (uint32_t)entries_visited(c, (uint32_t)c->r[7], rd((uint32_t)c->r[4] + 4));
  done(c, ((uint32_t)c->r[0] & ~0xffu) | ended, 4);
}

// --- an object's properties -----------------------------------------------------------------------------------------
// Fifteen, one of each kind, are held together in a state. An object without any of its own has its node's state; one
// with some gets a state of its own, a copy of the node's with those in their places. Every property is counted, by the
// same locked additions as in the game: an object of the engine may be held by another thread.
#define KINDS 15
static inline int32_t counted(uint32_t o, int32_t by) {
  return __atomic_add_fetch((int32_t *)RC32_H(o + RC_OFF(object_users)), by, __ATOMIC_SEQ_CST);
}
static inline void let_go(rc_ctx *c, uint32_t o) {
  if (!counted(o, -1)) method(c, METHOD(rd(o), object_free), o, 0, 0);
}
static void state_copied(uint32_t state, uint32_t from) {
  w32_wr32(state, RC_ADDR(refobject_vtable));
  w32_wr32(state + RC_OFF(object_users), 0);
  __atomic_add_fetch((int32_t *)RC32_H(RC_ADDR(refobjects)), 1, __ATOMIC_SEQ_CST);
  w32_wr32(state, RC_ADDR(state_vtable));
  memset(RC32_H(state + RC_OFF(state_properties)), 0, 4 * KINDS);
  for (uint32_t k = 0; k < KINDS; k++) {
    const uint32_t p = rd(from + RC_OFF(state_properties) + 4 * k);
    if (!p) continue;
    w32_wr32(state + RC_OFF(state_properties) + 4 * k, p);
    counted(p, 1);
  }
}
static int holds(uint32_t state, const uint32_t want[KINDS]) {
  return !memcmp(RC32_H(state + RC_OFF(state_properties)), want, 4 * KINDS);
}

void RC_WFN(state_copy)(rc_ctx *c);
void RC_FN(state_copy)(rc_ctx *c) {
  const uint32_t state = (uint32_t)c->r[7], from = rd((uint32_t)c->r[4] + 4);
  if (mode() != W32_NATIVE) {
    uint32_t want[KINDS];
    memcpy(want, RC32_H(from + RC_OFF(state_properties)), sizeof want);
    RC_WFN(state_copy)(c);
    if (mode() == W32_BOTH && !meet(state, from, RC_OFF(state_properties) + 4 * KINDS))
      w32_native_checked(&w32_native_scene, "a state copied", holds(state, want));
    return;
  }
  enter();
  state_copied(state, from);
  done(c, state, 4);
}

void RC_WFN(state_end)(rc_ctx *c);
void RC_FN(state_end)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(state_end)(c);
    return;
  }
  const uint32_t state = rd((uint32_t)c->r[4] + 4), first = state + RC_OFF(state_properties);
  enter();
  w32_wr32(state, RC_ADDR(state_vtable));
  for (uint32_t k = 0; k < KINDS; k++) {
    const uint32_t p = rd(first + 4 * k);
    if (!p) continue;
    let_go(c, p);
    w32_wr32(first + 4 * k, 0);
  }
  for (uint32_t k = KINDS; k--;) {  // (what a property's end has put there on the way)
    const uint32_t p = rd(first + 4 * k);
    if (p) let_go(c, p);
  }
  w32_wr32(state, RC_ADDR(refobject_vtable));
  __atomic_add_fetch((int32_t *)RC32_H(RC_ADDR(refobjects)), -1, __ATOMIC_SEQ_CST);
  done(c, (uint32_t)c->r[0], 4);
}

static uint32_t state_of(rc_ctx *c, uint32_t o, uint32_t above, int of_its_own) {
  uint32_t state = above;
  if (of_its_own) {
    method(c, RC_ADDR(efd_alloc), 0, (uint32_t[]){RC_OFF(state_properties) + 4 * KINDS, 0}, 2);
    state = (uint32_t)c->r[0];
    if (state && above) state_copied(state, above);
    else if (state) method(c, RC_ADDR(state_defaults), 0, 0, 0), state = (uint32_t)c->r[0];
  }
  if (state) counted(state, 1);
  for (uint32_t at = rd(o + RC_OFF(object_properties)); at;) {
    const uint32_t p = rd(at + RC_OFF(list_item_value));
    at = rd(at);
    if (!p) continue;
    const uint32_t place = state + RC_OFF(state_properties) + 4 * kind_of(c, p), was = rd(place);
    if (was == p) continue;
    if (was) let_go(c, was);
    w32_wr32(place, p);
    counted(p, 1);
  }
  return state;
}
void RC_WFN(object_state)(rc_ctx *c);
void RC_FN(object_state)(rc_ctx *c) {
  const uint32_t sp = (uint32_t)c->r[4], o = rd(sp + 4), out = rd(sp + 8), above = rd(sp + 12);
  const int m = mode(), of_its_own = rd8(sp + 16) != 0;
  uint32_t want[KINDS];
  const int compare = m == W32_BOTH && above;
  if (compare) {
    enter();
    memcpy(want, RC32_H(above + RC_OFF(state_properties)), sizeof want);
    uint32_t at = rd(o + RC_OFF(object_properties_count)) ? rd(o + RC_OFF(object_properties)) : 0;
    for (; at; at = rd(at)) {
      const uint32_t p = rd(at + RC_OFF(list_item_value)), kind = p ? kind_of(c, p) : KINDS;
      if (kind < KINDS) want[kind] = p;
    }
    leave();
  }
  if (m != W32_NATIVE) {
    RC_WFN(object_state)(c);
    if (compare) w32_native_checked(&w32_native_scene, "an object's properties", holds(rd(out), want));
    return;
  }
  enter();
  if (!rd(o + RC_OFF(object_properties_count))) {
    w32_wr32(out, above);
    if (above) counted(above, 1);
  } else {
    const uint32_t state = state_of(c, o, above, of_its_own);
    w32_fence_write();  // (what holds them, before where it is)
    w32_wr32(out, state);
    if (state) counted(state, 1), let_go(c, state);
  }
  done(c, out, 16);
}

// --- a camera's six planes, and a skin's bones ----------------------------------------------------------------------
// A sum or a product of two floats, taken in double precision and rounded, is what one float operation gives, so these
// go four at a time. A sum of three products is taken in double precision, in the game's order.
typedef float v4 __attribute__((vector_size(16)));
static inline v4 all(float x) { return (v4){x, x, x, x}; }
static inline void plane_put(float *out, v4 n, v4 through) {
  const float d = (float)((double)n[0] * through[0] + (double)n[1] * through[1] + (double)n[2] * through[2]);
  n[3] = d;
  memcpy(out, &n, sizeof n);
}
static void planes_of(float *out, const float *f, const float *t) {
  const v4 ahead = {t[0], t[3], t[6]}, up = {t[1], t[4], t[7]}, right = {t[2], t[5], t[8]},
           place = {t[PLACE], t[PLACE + 1], t[PLACE + 2]};
  const float near = f[4], far = f[5];
  plane_put(out, ahead, place + ahead * all(near));
  plane_put(out + 4, -ahead, place + ahead * all(far));
  if (*(const uint8_t *)(f + 6)) {  // a picture without depth: the sides are parallel
    plane_put(out + 8, right, place + right * all(f[0]));
    plane_put(out + 12, -right, place + right * all(f[1]));
    plane_put(out + 16, -up, place + up * all(f[2]));
    plane_put(out + 20, up, place + up * all(f[3]));
    return;
  }
  for (int k = 0; k < 4; k++) {  // left, right, top, bottom
    const float slope = f[k], one = 1.0f / __builtin_sqrtf(slope * slope + 1.0f);
    const int below = k == 0 || k == 3;  // (the sides whose plane looks the way its axis does)
    const v4 along = (k < 2 ? right : up) * all(below ? one : -one), into = ahead * all((below ? -slope : slope) * one);
    plane_put(out + 8 + 4 * k, along + into, place);
  }
}
void RC_WFN(frustum_planes)(rc_ctx *c);
void RC_FN(frustum_planes)(rc_ctx *c) {
  const uint32_t t = (uint32_t)c->r[0], out = (uint32_t)c->r[6], f = (uint32_t)c->r[7];
  const int m = mode(), apart = !meet(out, f, 0x60);
  if (m != W32_NATIVE || !apart) {
    float r[24];
    if (m == W32_BOTH) planes_of(r, f32(f), f32(t));
    RC_WFN(frustum_planes)(c);
    if (m == W32_BOTH && apart) w32_native_checked(&w32_native_scene, "a camera's planes", !differ(r, f32(out), 24));
    return;
  }
  enter();
  planes_of(f32(out), f32(f), f32(t));
  done(c, (uint32_t)c->r[0], 0);
}

static inline void bone_put(float *out, const float *sizes, const float *t) {
  for (int k = 0; k < 3; k++) {
    v4 row = (v4){t[k], t[k + 3], t[k + 6]} * all(t[SIZE] * sizes[k]);
    row[3] = t[PLACE + k];
    memcpy(out + 4 * k, &row, sizeof row);
  }
}
void RC_WFN(bone_matrix)(rc_ctx *c);
void RC_FN(bone_matrix)(rc_ctx *c) {
  const uint32_t out = (uint32_t)c->r[1], sizes = (uint32_t)c->r[2], t = rd((uint32_t)c->r[4] + 4);
  const int m = mode(), apart = !meet(out, t, 52) && !meet(out, sizes, 48);
  if (m != W32_NATIVE || !apart) {
    float r[12];
    if (m == W32_BOTH) bone_put(r, f32(sizes), f32(t));
    RC_WFN(bone_matrix)(c);
    if (m == W32_BOTH && apart) w32_native_checked(&w32_native_scene, "a bone's matrix", !differ(r, f32(out), 12));
    return;
  }
  enter();
  bone_put(f32(out), f32(sizes), f32(t));
  done(c, (uint32_t)c->r[0], 0);
}

// Where a skin's bones stand, into the stream its mesh is drawn with, and the sphere around the mesh in all of them
static void skin_bones_set(rc_ctx *c, uint32_t skin, uint32_t mesh, int sphere) {
  const uint32_t n = rd(skin + RC_OFF(skin_bones_used)), how = 2;
  if (!n || !rd8(skin + RC_OFF(skin_moved))) return;
  const uint32_t stream = rd(rd(mesh + RC_OFF(mesh_bones)));
  uint32_t out = 0;
  method(c, METHOD(rd(stream), stream_can_lock), stream, &how, 1);
  if ((uint8_t)c->r[0]) {
    method(c, METHOD(rd(stream), stream_lock), stream, &how, 1);
    out = (uint32_t)c->r[0];
  }
  const float little = *f32(RC_ADDR(near_zero));
  float model[4], whole[4] = {0}, one[4];
  memcpy(model, f32(mesh + RC_OFF(mesh_model_sphere)), sizeof model);
  for (uint32_t k = 0; k < n; k++, out += 48) {
    const uint32_t bones = rd(skin + RC_OFF(skin_bones)), bone = rd(bones + 4 * k), t = bone + RC_OFF(object_world);
    if (k + 3 < n) {
      const uint32_t later = rd(bones + 4 * k + 12);
      fetch(later + RC_OFF(object_world)), fetch(later + RC_OFF(object_world) + 48);
      fetch(later + RC_OFF(bone_sizes) + 8);
    }
    bone_put(f32(out), f32(bone + RC_OFF(bone_sizes)), f32(t));
    const uint32_t sizes = rd(skin + RC_OFF(skin_bone_sizes));
    if (sizes) *f32(sizes + 4 * k) = f32(t)[SIZE];
    if (!sphere) continue;
    sphere_moved(k ? one : whole, model, f32(t));
    if (k && one[3] != 0) sphere_with(whole, one, little);
  }
  if (rd8(stream + RC_OFF(stream_locked))) method(c, METHOD(rd(stream), stream_unlock), stream, &how, 1);
  if (sphere) memcpy(f32(mesh + RC_OFF(object_sphere)), whole, sizeof whole);
  *(uint8_t *)RC32_H(skin + RC_OFF(skin_moved)) = 0;
  w32_wr32(mesh + RC_OFF(mesh_primitives_known), 0xffffffffu);
  const uint64_t edi = c->r[7];
  c->r[0] = mesh, c->r[7] = 0;
  method(c, RC_ADDR(mesh_primitive_count), mesh, 0, 0);
  c->r[7] = edi;
  w32_wr32(mesh + RC_OFF(mesh_primitives_known), (uint32_t)c->r[0]);
}
void RC_WFN(skin_bones_set)(rc_ctx *c);
void RC_FN(skin_bones_set)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(skin_bones_set)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4];
  enter();
  skin_bones_set(c, rd(sp + 4), rd(sp + 8), rd8(sp + 12));
  done(c, (uint32_t)c->r[0], 12);
}

// A mesh's points mixed from several shapes of it: each point is the sum of its places in them, each times the shape's
// weight. A sum is rounded to a float after each shape, as the game does it. Its work comes in streams: the first has
// the weights, the second how many shapes there are, and the shapes follow. (The game does eight points a turn and four
// shapes a turn, to the same end.)
#define SHAPES 128      // the game's room for them
#define POINTS 0xfff8u  // its count of points is 16 bits, eight ahead: with more it goes round for ever
static inline uint32_t stream_at(uint32_t streams, uint32_t k) {
  const uint32_t s = streams + RC_OFF(work_stream_size) * k;
  return rd(s) + rd(s + 4);
}
static int shapes_mixed(uint32_t work) {
  const uint32_t streams = rd(work + RC_OFF(work_streams)), written = rd16(work + RC_OFF(work_written)),
                 count = rd(work + RC_OFF(work_count)), shapes = rd16(stream_at(streams, 1) + 2);
  if (shapes > SHAPES || count > POINTS) return 0;
  uint32_t from[SHAPES], step[SHAPES], out = stream_at(streams, written);
  const uint32_t weights = stream_at(streams, 0), out_step = rd(streams + RC_OFF(work_stream_size) * written + 12);
  for (uint32_t k = 0; k < shapes; k++) {
    from[k] = stream_at(streams, k + 2);
    step[k] = rd(streams + RC_OFF(work_stream_size) * (k + 2) + 12);
  }
  for (uint32_t i = 0; i < count; i++, out += out_step) {
    v2 xy = {0, 0}, z = {0, 0};
    for (uint32_t k = 0; k < shapes; k++) {
      const v2 w = lows(one(f32(weights + 4 * k)));
      const float *p = f32(from[k]);
      float sum[4];
      put2(sum, two(p) * w + xy), put2(sum + 2, one(p + 2) * w + z);
      xy = two(sum), z = two(sum + 2);
      from[k] += step[k];
    }
    put2(f32(out), xy), put1(f32(out + 8), z);
  }
  return 1;
}
void RC_WFN(shapes_mix)(rc_ctx *c);
void RC_FN(shapes_mix)(rc_ctx *c) {
  if (mode() == W32_NATIVE) {
    enter();
    const int mixed = shapes_mixed((uint32_t)c->r[1]);
    leave();
    if (mixed) {
      w32_guest_ret(c, (uint32_t)c->r[0], 0);
      return;
    }
  }
  RC_WFN(shapes_mix)(c);
}

// --- which of a scene's entries are new ------------------------------------------------------------------------------
// The visitor that scene_entries_visit has most: an entry whose number the scene doesn't know is told to it, with the
// first of its things if that is a node. The node of a tree with a number, or 0; both halves of a number count.
static uint32_t in_tree(uint32_t tree, uint32_t low, uint32_t high) {
  const uint64_t number = (uint64_t)high << 32 | low;
  uint64_t there = 0;
  uint32_t found = 0;
  for (uint32_t at = rd(tree + RC_OFF(tree_root)); at;) {
    const uint64_t n = (uint64_t)rd(at + RC_OFF(tree_number) + 4) << 32 | rd(at + RC_OFF(tree_number));
    const uint32_t less = rd(at + RC_OFF(tree_less)), more = rd(at + RC_OFF(tree_more));
    if (n < number) at = more;
    else found = at, there = n, at = less;
  }
  return found && there == number ? found : 0;
}
void RC_WFN(scene_entry_new)(rc_ctx *c);
void RC_FN(scene_entry_new)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(scene_entry_new)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4], low = rd(sp + 4), high = rd(sp + 8), things = rd(sp + 12);
  const uint32_t scene = rd((uint32_t)c->r[1] + RC_OFF(entry_visitor_scene));
  enter();
  if (!in_tree(scene + RC_OFF(scene_numbers_known), low, high)) {
    const uint32_t first = rd(things), node = (rd(things + 4) - first) & ~3u ? rd(first) : 0;
    if (node && is_a(c, node, RC_ADDR(class_node))) {
      counted(node, 1), counted(node, 1);  // (one of them is let go by whom it is told to)
      method(c, METHOD(rd(scene), scene_node_new), scene, (uint32_t[]){node, low, high}, 3);
      let_go(c, node);
    }
  }
  done(c, (uint32_t)c->r[0] & ~0xffu, 12);
}

// What the scene keeps of a node is brought up to date, if its sphere is another than before, and noted as changed
static int same_sphere(uint32_t record, uint32_t node) {
  const float *was = f32(record), *is = f32(node + RC_OFF(object_sphere));
  return was[0] == is[0] && was[1] == is[1] && was[2] == is[2] && *f32(record + RC_OFF(record_radius)) == is[3];
}
static void node_noted(rc_ctx *c, uint32_t scene, uint32_t record, uint32_t node) {
  float sphere[4];
  memcpy(sphere, f32(node + RC_OFF(object_sphere)), sizeof sphere);
  *f32(record + RC_OFF(record_radius)) = sphere[3];
  memcpy(f32(record), sphere, 12);
  const uint32_t before = rd(record + RC_OFF(record_node));
  if (before != node) {
    if (before) let_go(c, before);
    w32_wr32(record + RC_OFF(record_node), node);
    counted(node, 1);
  }
  w32_fence_write();  // (the record, before the list has it; and that, before the scene says so)
  const uint32_t list = scene + RC_OFF(scene_changed_list), end = rd(list + 4);
  if (end == rd(list + 8)) {
    const uint64_t esp = c->r[4], edi = c->r[7];
    const uint32_t what = (uint32_t)esp - 4;
    w32_wr32(what, record);
    c->r[4] = what, c->r[0] = end, c->r[7] = list;
    method(c, RC_ADDR(scene_list_grow), 0, &what, 1);
    c->r[4] = esp, c->r[7] = edi;
  } else {
    if (end) w32_wr32(end, record);
    w32_wr32(list + 4, rd(list + 4) + 4);
  }
  w32_fence_write();
  *(uint8_t *)RC32_H(scene + RC_OFF(scene_has_changed)) = 1;
}
void RC_WFN(scene_node_new)(rc_ctx *c);
void RC_FN(scene_node_new)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(scene_node_new)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4], scene = (uint32_t)c->r[1], node = rd(sp + 4);
  enter();
  const uint32_t known = in_tree(scene + RC_OFF(scene_records), rd(sp + 8), rd(sp + 12)),
                 record = known ? rd(known + RC_OFF(tree_value)) : 0;
  if (record && !same_sphere(record, node)) node_noted(c, scene, record, node);
  if (node) let_go(c, node);
  done(c, (uint32_t)c->r[0], 12);
}
