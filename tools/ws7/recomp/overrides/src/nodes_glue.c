// Override module `nodes`: the rest of the Mac game's scene that a song's frames spend their time in, native, on Linux
// (scene_glue.c has the update and the gathering, and busy.h the switch, RS_NATIVE_SCENE). The counterpart of Learn &
// Play's win-x86/shims/win32_scene2.c: what a node hands on to what is below it, an object's properties, what is looked
// for by its name or its class, a skin's bones and a mesh mixed from several shapes of it.
//
// Most of them are short, and most of their time goes to waiting for memory: they go through a list of pointers and
// look at one or two fields of each thing in it. So what a loop comes to next is fetched ahead of it, from the list,
// which the loop is reading anyway, and a node goes to a node below it without leaving the C code. A fetch can't fault,
// whatever the pointer is. What is read is read when the game reads it: a list may be changed by the methods called on
// the way.
//
// What the Mac's compiler put in line has no counterpart here: a bone's matrix is in skin_bones_set, and so is the
// count of a mesh's triangles.
//
// =check: what only answers a question or only works something out goes both ways and is compared; what calls methods
// that change things is the game's own then.
//
// Memory order: busy_enter and busy_leave stand around each function and around every call; the counts of who has an
// object are the game's locked additions, as an object may be held by another thread.
#include "busy_at.h"
#include "busy_scene.h"
#include "rc_ov.h"

static busy_part part = {"RS_NATIVE_SCENE", "the scene's nodes, properties and skins", -1};
// (one that can't be done twice: with =check the game's own does it)
#define WALK(name)                                                                             \
  static uint64_t name##_both(rc_ctx *c, const uint64_t a[6]) { return name##_own(c, a); }     \
  BUSY_PLAIN(name, part)

static inline void fetch(uint64_t a) { __builtin_prefetch(P(a)); }
static inline float *f32(uint64_t a) { return P(a); }
static inline int32_t counted(uint64_t o, int32_t by) {
  return __atomic_add_fetch((int32_t *)P(o + RC_OFF(object_users)), by, __ATOMIC_SEQ_CST);
}
static inline void let_go(rc_ctx *c, uint64_t o, uint64_t from) {
  if (!counted(o, -1)) call_plain(c, METHOD(o, object_free), from, o, 0, 0, 0);
}

// --- nodes and what is below them -----------------------------------------------------------------------------------
#define HIDDEN 1u  // object_flags
static inline int hidden(uint64_t o) { return r16(o + RC_OFF(object_flags)) & HIDDEN; }
// The child at place i of n, with the one two after it fetched (its class and flags, and a node's list of children)
static inline uint64_t child_at(uint64_t o, uint32_t i, uint32_t n) {
  const uint64_t children = r64(o + RC_OFF(node_children));
  if (i + 2 < n) {
    const uint64_t later = r64(children + 8 * (uint64_t)i + 16);
    fetch(later), fetch(later + RC_OFF(node_children));
  }
  return r64(children + 8 * (uint64_t)i);
}

// What is seen is drawn, or goes into the list of what is drawn after the rest, as it is seen through. (node, list)
static void draw_sorted(rc_ctx *c, uint64_t o, uint64_t list) {
  if (hidden(o)) return;
  for (uint32_t i = 0; i < r16(o + RC_OFF(node_children_used)); i++) {
    const uint64_t child = child_at(o, i, r16(o + RC_OFF(node_children_used)));
    if (!child || hidden(child)) continue;
    const uint64_t fn = METHOD(child, object_draw_sorted);
    if (fn == RC_GA(node_draw_sorted)) draw_sorted(c, child, list);
    else call_plain(c, fn, FROM(node_draw_sorted), child, list, 0, 0);
  }
}
BUSY_PLAIN_OWN(node_draw_sorted)
static int node_draw_sorted_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)r;
  return draw_sorted(c, a[0], a[1]), 1;
}
WALK(node_draw_sorted)

// Whether the object's class is `class` or made from it. The method that says its class nearly always only answers:
// what it answers is read from its code (busy_scene.h), and kept with whether the class is the one asked for
static int is_a(rc_ctx *c, uint64_t o, uint64_t class, uint64_t from) {
  // the method's place in the code, 30 bits; the class's in the image, 32; and whether it is, in the lowest bit
  static uint64_t kept[64];
  const uint64_t fn = METHOD(o, object_class), at = fn - RC_A(RC_TARGET_TEXT_LO), of_image = class - RC_A(IMAGE_LO);
  const int known = at < RC_TARGET_TEXT_HI - RC_TARGET_TEXT_LO && of_image <= 0xffffffffu;
  const uint64_t want = at << 34 | of_image << 1;
  uint64_t *keep = &kept[(fn >> 4 ^ class >> 3) & 63], k = __atomic_load_n(keep, __ATOMIC_RELAXED);
  if (__builtin_expect(known && (k & ~1ull) == want, 1)) return k & 1;
  const uint64_t shape = shape_of(fn);
  uint64_t is = SHAPE(shape) == PLACE    ? RC_A(IMAGE_LO) + ANSWER(shape)
                : SHAPE(shape) == NUMBER ? ANSWER(shape)
                                         : call_plain(c, fn, from, o, 0, 0, 0);
  while (is && is != class) is = r64(is + RC_OFF(class_parent));
  if (known && (SHAPE(shape) == PLACE || SHAPE(shape) == NUMBER))
    __atomic_store_n(keep, want | (is != 0), __ATOMIC_RELAXED);
  return is != 0;
}

// Every object of a class, from this one down, into a list: {its methods, first, last, how many}, of entries {next, the
// one before, value}, which the list makes. (object, class, list)
enum { LIST_FIRST = 8, LIST_LAST = 0x10, LIST_COUNT = 0x18 };
static void put_into(rc_ctx *c, uint64_t list, uint64_t o) {
  const uint64_t entry = call_plain(c, METHOD(list, list_item_new), FROM(object_find), list, 0, 0, 0);
  w64(entry + RC_OFF(list_item_value), o), w64(entry, 0);
  const uint64_t last = r64(list + LIST_LAST);
  w64(entry + 8, last);
  w64(last ? last : list + LIST_FIRST, entry);
  w64(list + LIST_LAST, entry);
  w32(list + LIST_COUNT, r32(list + LIST_COUNT) + 1);
}
static inline void find_one(rc_ctx *c, uint64_t o, uint64_t class, uint64_t list) {
  if (class && is_a(c, o, class, FROM(object_find))) put_into(c, list, o);
}
static void find_below(rc_ctx *c, uint64_t o, uint64_t class, uint64_t list) {
  find_one(c, o, class, list);
  for (uint32_t i = 0; i < r16(o + RC_OFF(node_children_used)); i++) {
    const uint64_t child = child_at(o, i, r16(o + RC_OFF(node_children_used)));
    if (!child) continue;
    const uint64_t fn = METHOD(child, object_find);
    if (fn == RC_GA(node_find)) find_below(c, child, class, list);
    else if (fn == RC_GA(object_find)) find_one(c, child, class, list);
    else call_plain(c, fn, FROM(node_find), child, class, list, 0);
  }
}
BUSY_PLAIN_OWN(object_find)
static int object_find_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)r;
  return find_one(c, a[0], a[1], a[2]), 1;
}
WALK(object_find)
BUSY_PLAIN_OWN(node_find)
static int node_find_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)r;
  return find_below(c, a[0], a[1], a[2]), 1;
}
WALK(node_find)

// A mesh drawn: what changes it has to be done with it, then it goes to the renderer with its properties and effects,
// and what changes with time has its turn. (mesh, renderer)
BUSY_PLAIN_OWN(mesh_draw_now)
static int mesh_draw_now_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t mesh = a[0], renderer = a[1];
  const struct { uint32_t unused; uint16_t at, until; } step = {0, 0x8000, 0x8040};  // any it began at; the drawing's
  (void)r;
  if (r8(mesh + RC_OFF(mesh_modifiers_used)))
    call_plain(c, RC_GA(mesh_modifiers_step), FROM(mesh_draw_now), mesh, G(&step), 0, 0);
  w64(renderer + RC_OFF(renderer_properties), r64(mesh + RC_OFF(drawn_properties)));
  w64(renderer + RC_OFF(renderer_effects), r64(mesh + RC_OFF(object_effects)));
  for (uint64_t k = r64(mesh + RC_OFF(object_controllers)); k; k = r64(k + RC_OFF(controller_next)))
    call_plain(c, METHOD(k, controller_ready), FROM(mesh_draw_now), k, 0, 0, 0);
  call_plain(c, RC_GA(mesh_hand_over), FROM(mesh_draw_now), renderer, mesh, 0, 0);
  return 1;
}
WALK(mesh_draw_now)

// --- what is asked of an object -------------------------------------------------------------------------------------
// What hangs on an object by a name: the pointers are in the order of their names' addresses. The numbers are the
// game's, 16 bits with a sign, and so is the order of the looks: of two with one name it is the same that is found.
// (object, the name's place)
BUSY_PLAIN_OWN(object_named_as)
static int object_named_as_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t name = r64(a[1]);
  (void)c;
  if (!name) return 1;
  const uint64_t list = r64(a[0] + RC_OFF(object_extras));
  int lo = 0, hi = (int16_t)(r16(a[0] + RC_OFF(object_extras_used)) - 1);
  while (lo <= hi) {
    const int k = (int16_t)((lo + hi) >> 1);
    const uint64_t it = r64(list + 8 * (uint64_t)(int64_t)k), was = r64(it + RC_OFF(extra_name));
    if (name == was) return *r = it, 1;
    if ((int64_t)(name - was) > 0) lo = (int16_t)(k + 1);
    else hi = (int16_t)(k - 1);
  }
  return 1;
}
BUSY_PLAIN_LOOK(object_named_as, part, BUSY_SAME)

// --- an object's properties -----------------------------------------------------------------------------------------
// Fifteen, one of each kind, are held together in a state. An object without any of its own has its node's state; one
// with some gets a state of its own, a copy of the node's with those in their places. Every property is counted.
#define KINDS 15
static inline uint64_t held(uint64_t state, uint32_t kind) {
  return state + RC_OFF(state_properties) + 8 * (uint64_t)kind;
}
static uint32_t kind_of(rc_ctx *c, uint64_t property) {
  const uint64_t fn = METHOD(property, property_kind), shape = shape_of(fn);
  if (__builtin_expect(SHAPE(shape) == NUMBER, 1)) return ANSWER(shape);
  return (uint32_t)call_plain(c, fn, FROM(object_state), property, 0, 0, 0);
}
static void state_copied(uint64_t state, uint64_t from) {
  w32(state + RC_OFF(object_users), 0);
  __atomic_add_fetch((int32_t *)P(RC_GA(refobjects)), 1, __ATOMIC_SEQ_CST);
  w64(state, RC_GA(state_vtable));
  for (uint32_t k = 0; k < KINDS; k++) {
    const uint64_t p = r64(held(from, k));
    w64(held(state, k), p);
    if (p) counted(p, 1);
  }
}
static int holds(uint64_t state, const uint64_t want[KINDS]) { return !memcmp(P(held(state, 0)), want, 8 * KINDS); }

// (state, the one it is made from)
BUSY_PLAIN_OWN(state_copy)
static int state_copy_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)c, (void)r;
  if (a[0] == a[1]) return 0;
  return state_copied(a[0], a[1]), 1;
}
static uint64_t state_copy_both(rc_ctx *c, const uint64_t a[6]) {
  uint64_t want[KINDS];
  memcpy(want, P(held(a[1], 0)), sizeof want);
  const uint64_t own = state_copy_own(c, a);
  if (a[0] != a[1]) busy_checked(&part, "a state copied", holds(a[0], want));
  return own;
}
BUSY_PLAIN(state_copy, part)

BUSY_PLAIN_OWN(state_end)
static int state_end_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t state = a[0];
  (void)r;
  w64(state, RC_GA(state_vtable));
  for (uint32_t k = 0; k < KINDS; k++) {
    const uint64_t p = r64(held(state, k));
    if (!p) continue;
    let_go(c, p, FROM(state_end));
    w64(held(state, k), 0);
  }
  for (uint32_t k = KINDS; k--;) {  // (what a property's end has put there on the way)
    const uint64_t p = r64(held(state, k));
    if (p) let_go(c, p, FROM(state_end));
  }
  w64(state, RC_GA(refobject_vtable));
  __atomic_add_fetch((int32_t *)P(RC_GA(refobjects)), -1, __ATOMIC_SEQ_CST);
  return 1;
}
WALK(state_end)

// (where to put it, object, the state above it or 0, whether it gets one of its own)
BUSY_PLAIN_OWN(object_state)
static int object_state_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t out = a[0], o = a[1], above = a[2];
  const int of_its_own = (uint8_t)a[3] != 0;
  *r = out;
  if (!r32(o + RC_OFF(object_properties_count))) {
    w64(out, above);
    if (above) counted(above, 1);
    return 1;
  }
  if (!of_its_own && !above) return 0;
  w64(out, 0);
  uint64_t state = above;
  if (of_its_own) {
    state = call_plain(c, RC_GA(efd_alloc), FROM(object_state), RC_OFF(state_properties) + 8 * KINDS, 0, 0, 0);
    if (above) state_copied(state, above);
    else call_plain(c, RC_GA(state_defaults), FROM(object_state), state, 0, 0, 0);
  }
  w64(out, state);
  counted(state, 1);
  for (uint64_t at = r64(o + RC_OFF(object_properties)); at;) {
    const uint64_t p = r64(at + RC_OFF(list_item_value));
    at = r64(at);
    fetch(at);
    if (!p) continue;
    const uint64_t place = held(state, kind_of(c, p)), was = r64(place);
    if (was == p) continue;
    if (was) let_go(c, was, FROM(object_state));
    w64(place, p);
    counted(p, 1);
  }
  return 1;
}
static uint64_t object_state_both(rc_ctx *c, const uint64_t a[6]) {
  const uint64_t o = a[1], above = a[2];
  uint64_t want[KINDS];
  if (above) {
    memcpy(want, P(held(above, 0)), sizeof want);
    uint64_t at = r32(o + RC_OFF(object_properties_count)) ? r64(o + RC_OFF(object_properties)) : 0;
    for (; at; at = r64(at)) {
      const uint64_t p = r64(at + RC_OFF(list_item_value));
      const uint32_t kind = p ? kind_of(c, p) : KINDS;
      if (kind < KINDS) want[kind] = p;
    }
  }
  const uint64_t own = object_state_own(c, a);
  if (above) busy_checked(&part, "an object's properties", holds(r64(a[0]), want));
  return own;
}
BUSY_PLAIN(object_state, part)

// --- a skin's bones -------------------------------------------------------------------------------------------------
// A bone's matrix: three rows of four, its turn with its size along each axis in it, and its place
static inline void bone_put(float *out, const float *sizes, const float *t) {
  for (int k = 0; k < 3; k++) {
    rc_vf4 row = (rc_vf4){t[k], t[k + 3], t[k + 6], 0} * (t[SIZE] * sizes[k]);
    row[3] = t[PLACED + k];
    memcpy(out + 4 * k, &row, sizeof row);
  }
}
static inline void sphere_grown(float whole[4], const float *model, const float *t, int first) {
  float one[4];
  sphere_moved(first ? whole : one, model, t);
  if (!first && !(one[3] == 0)) sphere_with(whole, one, *f32(RC_GA(near_zero)));
}
// How many triangles a mesh has: from its stream of indices, if it has one with any in it, else from its points
static uint32_t primitives(rc_ctx *c, uint64_t mesh) {
  const uint64_t names[2] = {RC_GA(name_index), RC_GA(name_position)};
  for (int which = 0; which < 2; which++)
    for (uint32_t k = 0; k < r32(mesh + RC_OFF(draw_mesh_stream_count)); k++) {
      const uint64_t place = r64(mesh + RC_OFF(draw_mesh_streams)) + 8 * (uint64_t)k;
      if ((uint32_t)call_plain(c, RC_GA(mesh_stream_of), FROM(skin_bones_set), r64(place), names[which], 0, 0) == -1u)
        continue;
      const uint64_t ref = r64(r64(mesh + RC_OFF(draw_mesh_streams)) + 8 * (uint64_t)k);
      if (!ref) break;
      const uint64_t parts = r64(r64(ref + RC_OFF(draw_stream_buffer)) + RC_OFF(draw_buffer_ranges));
      const uint32_t n = r32(parts + 8 * (uint64_t)r16(r64(ref + RC_OFF(draw_stream_parts))) + 4);
      if (n) return (uint32_t)call_plain(c, RC_GA(mesh_primitives_in), FROM(skin_bones_set), mesh, n, 0, 0);
      break;
    }
  return 0;
}
// Where a skin's bones stand, into the stream its mesh is drawn with, and the sphere around the mesh in all of them.
// (skin, mesh, whether the sphere too)
BUSY_PLAIN_OWN(skin_bones_set)
static int skin_bones_set_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t skin = a[0], mesh = a[1], how = 2;
  const uint32_t n = r32(skin + RC_OFF(skin_bones_used));
  const int sphere = (uint8_t)a[2] != 0;
  (void)r;
  if (!n || !r8(skin + RC_OFF(skin_moved))) return 1;
  const uint64_t stream = r64(r64(mesh + RC_OFF(mesh_bones)) + RC_OFF(draw_stream_buffer));
  uint64_t out = 0;
  if ((uint8_t)call_plain(c, METHOD(stream, stream_can_lock), FROM(skin_bones_set), stream, how, 0, 0))
    out = call_plain(c, METHOD(stream, stream_lock), FROM(skin_bones_set), stream, how, 0, 0);
  float model[4], whole[4] = {0};
  memcpy(model, P(mesh + RC_OFF(mesh_model_sphere)), sizeof model);
  for (uint32_t k = 0; k < n; k++, out += 48) {
    const uint64_t bones = r64(skin + RC_OFF(skin_bones)), bone = r64(bones + 8 * (uint64_t)k);
    const float *t = f32(bone + RC_OFF(object_world));
    if (k + 3 < n) {
      const uint64_t later = r64(bones + 8 * (uint64_t)k + 24);
      fetch(later + RC_OFF(object_world)), fetch(later + RC_OFF(object_world) + 48);
      fetch(later + RC_OFF(bone_sizes) + 8);
    }
    bone_put(f32(out), f32(bone + RC_OFF(bone_sizes)), t);
    const uint64_t sizes = r64(skin + RC_OFF(skin_bone_sizes));
    if (sizes) wf(sizes + 4 * (uint64_t)k, t[SIZE]);
    if (sphere) sphere_grown(whole, model, t, !k);
  }
  if (r8(stream + RC_OFF(stream_locked)))
    call_plain(c, METHOD(stream, stream_unlock), FROM(skin_bones_set), stream, how, 0, 0);
  if (sphere) memcpy(P(mesh + RC_OFF(object_sphere)), whole, sizeof whole);
  w8(skin + RC_OFF(skin_moved), 0);
  w32(mesh + RC_OFF(mesh_primitives_known), -1u);
  w32(mesh + RC_OFF(mesh_primitives_known), primitives(c, mesh));
  return 1;
}
static uint64_t skin_bones_set_both(rc_ctx *c, const uint64_t a[6]) {
  const uint64_t skin = a[0], mesh = a[1];
  const uint32_t n = r32(skin + RC_OFF(skin_bones_used));
  const int sphere = n && r8(skin + RC_OFF(skin_moved)) && (uint8_t)a[2];
  float whole[4] = {0};
  for (uint32_t k = 0; sphere && k < n; k++)
    sphere_grown(whole, f32(mesh + RC_OFF(mesh_model_sphere)),
                 f32(r64(r64(skin + RC_OFF(skin_bones)) + 8 * (uint64_t)k) + RC_OFF(object_world)), !k);
  const uint64_t own = skin_bones_set_own(c, a);
  if (sphere)
    busy_checked(&part, "a skin's sphere", same_bits_or_nan(whole, f32(mesh + RC_OFF(object_sphere)), 4));
  return own;
}
BUSY_PLAIN(skin_bones_set, part)

// --- a mesh mixed from several shapes of it -------------------------------------------------------------------------
// Each point is the sum of its places in them, each times the shape's weight, and a sum is rounded after each shape.
// The work comes in streams, each {base, offset, how far from one entry to the next}: the first has the weights, the
// second how many shapes there are, and the shapes follow. (The game does eight points a turn, to the same end.)
#define SHAPES 128u     // the game's room for them
#define POINTS 0xfff8u  // its count of points is 16 bits, eight ahead: with more it goes round for ever
static inline uint64_t stream_at(uint64_t streams, uint32_t k) {
  const uint64_t s = streams + RC_OFF(work_stream_size) * (uint64_t)k;
  return r64(s) + r32(s + 8);
}
static inline uint64_t stream_step(uint64_t streams, uint32_t k) {
  return r32(streams + RC_OFF(work_stream_size) * (uint64_t)k + 0x10);
}
static inline void three_put(float *to, rc_vf4 v) { memcpy(to, &v, 8), to[2] = v[2]; }
// (what does the work, the work)
BUSY_PLAIN_OWN(shapes_mix)
static int shapes_mix_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t streams = r64(a[1] + RC_OFF(work_streams));
  const uint32_t written = r16(a[1] + RC_OFF(work_written)), count = r32(a[1] + RC_OFF(work_count));
  const uint32_t shapes = r16(stream_at(streams, 1) + 2);
  (void)c, (void)r;
  if (shapes > SHAPES || count > POINTS) return 0;
  uint64_t from[SHAPES], step[SHAPES], out = stream_at(streams, written);
  const uint64_t out_step = stream_step(streams, written);
  const float *weights = f32(stream_at(streams, 0));
  for (uint32_t k = 0; k < shapes; k++) from[k] = stream_at(streams, k + 2), step[k] = stream_step(streams, k + 2);
  for (uint32_t i = 0; i < count; i++, out += out_step) {
    rc_vf4 sum = {0, 0, 0, 0};
    for (uint32_t k = 0; k < shapes; k++) {
      const float *p = f32(from[k]);
      sum += (rc_vf4){p[0], p[1], p[2], 0} * weights[k];
      from[k] += step[k];
    }
    three_put(f32(out), sum);
  }
  return 1;
}
// What was written, kept and put back (some mix into one of the shapes, which is to be as it was the second time)
static void mixed_copy(uint64_t work, float *kept, int back) {
  const uint64_t streams = r64(work + RC_OFF(work_streams));
  const uint32_t written = r16(work + RC_OFF(work_written));
  uint64_t at = stream_at(streams, written);
  for (uint32_t i = 0, n = r32(work + RC_OFF(work_count)); i < n; i++, kept += 3, at += stream_step(streams, written))
    if (back) memcpy(P(at), kept, 12);
    else memcpy(kept, P(at), 12);
}
static uint64_t shapes_mix_both(rc_ctx *c, const uint64_t a[6]) {
  const size_t n = 3 * (size_t)r32(a[1] + RC_OFF(work_count));
  float *kept = n / 3 <= POINTS ? malloc(8 * n + 1) : NULL;
  uint64_t r;
  if (kept) mixed_copy(a[1], kept, 0);
  const int done = kept && shapes_mix_native(c, a, &r);
  if (done) mixed_copy(a[1], kept + n, 0), mixed_copy(a[1], kept, 1);
  const uint64_t own = shapes_mix_own(c, a);
  if (done) {
    mixed_copy(a[1], kept, 0);
    busy_checked(&part, "a mesh mixed from its shapes", same_bits_or_nan(kept, kept + n, n));
  }
  free(kept);
  return own;
}
BUSY_PLAIN(shapes_mix, part)

// --- which of a scene's entries are new -----------------------------------------------------------------------------
// The visitor that most walks through a scene's entries are for (draw_any_shown): an entry whose number the scene
// doesn't know is told to it, with the first of its things if that is a node. (visitor, the number's place, the things)
enum { TREE_ROOT = 8, TREE_LESS = 0x10, TREE_KEY = 0x20 };
BUSY_PLAIN_OWN(scene_entry_new)
static int scene_entry_new_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t scene = r64(a[0] + RC_OFF(entry_visitor_scene)), number = r64(a[1]);
  uint64_t found = 0;
  for (uint64_t n = r64(scene + RC_OFF(scene_numbers_known) + TREE_ROOT); n;) {
    const uint64_t less = r64(n + TREE_KEY) < number;
    found = less ? found : n;
    n = r64(n + TREE_LESS + 8 * less);
  }
  *r = 0;
  if (found && r64(found + TREE_KEY) == number) return 1;
  const uint64_t first = r64(a[2]);
  uint64_t told[2] = {r64(a[2] + 8) != first ? r64(first) : 0, 0};  // (what is told: the node, counted, and the number)
  const uint64_t node = told[0];
  if (!node || !is_a(c, node, RC_GA(class_node), FROM(scene_entry_new))) return 1;
  counted(node, 1);
  const uint64_t fn = METHOD(scene, scene_node_new);
  counted(node, 1);
  told[1] = r64(a[1]);
  call_plain(c, fn, FROM(scene_entry_new), scene, G(told), G(told + 1), 0);
  if (told[0]) let_go(c, told[0], FROM(scene_entry_new));
  let_go(c, node, FROM(scene_entry_new));
  return 1;
}
WALK(scene_entry_new)
