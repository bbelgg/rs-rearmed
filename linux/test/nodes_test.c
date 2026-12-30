// The rest of the Mac game's scene, native (overrides/src/nodes_glue.c), held to the game's own machine code:
// busy_test.h says how, on x86-64 and on arm64, and busy_told.h what is compared. Nodes with what is below them, a
// mesh, a skin with its bones and an object's properties are made up in one stretch of memory. Their classes and kinds
// answer with functions of the game's, as in the game, or with the test's; the rest of their methods are the test's
// own, which write down who was called and with what, and change the nodes here and there.
//
// x86-64's alone, as arm64's test has no code of the game's to go on in: an object without a state above it that gets
// none of its own, and a state copied onto itself. (Not here: a mesh mixed from more than 128 shapes, for which the
// game's own has no room either.)
#include "busy_told.h"

#define NATIVE(name) void RC_FN(name)(rc_ctx *c)
NATIVE(node_draw_sorted); NATIVE(object_find); NATIVE(node_find); NATIVE(mesh_draw_now); NATIVE(object_named_as);
NATIVE(state_copy); NATIVE(state_end); NATIVE(object_state); NATIVE(skin_bones_set); NATIVE(shapes_mix);
NATIVE(scene_entry_new);

// Functions of the game's that say a class's record, which has its parent's, or a property's kind (scene_test.c)
enum { AV_OBJECT, LIGHT, NODE, SORTED, FACES, RENDER, MESH, SCREEN, CLASSES };
static const struct { uint64_t says, record; int parent; } classes[CLASSES] = {
    [AV_OBJECT] = {0x100e3d190, 0x10191b370, -1},   [LIGHT] = {0x100e6ec50, 0x10191b718, AV_OBJECT},
    [NODE] = {0x100e8a240, 0x10191bb10, AV_OBJECT}, [SORTED] = {0x100ecf440, 0x10191dcf0, NODE},
    [FACES] = {0x100e400f0, 0x10191b3b8, NODE},     [RENDER] = {0x100eaa8f0, 0x10191d410, AV_OBJECT},
    [MESH] = {0x100f24040, 0x10191e618, RENDER},    [SCREEN] = {0x100f29c40, 0x10191e660, MESH},
};
static const uint64_t kinds[7] = {0x100e3a7e0, 0x100e63aa0, 0x100e68770, 0x100e85060,  // 0 to 6
                                  0x100e68910, 0x100eb17a0, 0x100ed29f0};
#define SLOT(table, name) (table + 8 * RC_SLOT(name))
#define SLOTS 0x30

// --- the memory -----------------------------------------------------------------------------------------------------
enum { OBJECTS = 0, OBJECT = 0x200, MOST = 32, TABLES = 0x4000, TABLE = 8 * SLOTS, CHILDREN = 0x7000, PLACES = 24,
       LIST = 0x9000, MADE = 0x9800, MADE_END = 0x10000, OTHER = 0x10000 };
#define OBJ(k) (M + OBJECTS + OBJECT * (uint64_t)(k))
#define TAB(k) (M + TABLES + TABLE * (uint64_t)(k))
static uint64_t made;  // how much of MADE is given out
static uint64_t turn, turn_first;  // what the test's own methods change goes by
static uint32_t turned(uint32_t n) {
  turn = turn * 6364136223846793005ull + 1442695040888963407ull;
  return (uint32_t)(turn >> 33) % n;
}
static uint64_t give(uint64_t size) {
  const uint64_t at = M + MADE + made;
  made += (size + 15) & ~15ull;
  if (made > MADE_END - MADE) fprintf(stderr, "the test's memory is too small\n"), exit(2);
  return at;
}
static void begin(void) {
  turn = turn_first, made = 0;
  w32(RC_GA(refobjects), 1000);
}
static void end(void) { tell(made), tell(r32(RC_GA(refobjects))); }
static void stray(uint64_t self) { tell(0xbad), tell(self); }
static void start(void) {
  memset(memory_, 0, ROOM);
  memset(memory_ + MADE, 0xa5, MADE_END - MADE);  // (what is given out is as it was left)
  for (uint32_t k = 0; k < MOST * SLOTS; k++) w64(M + TABLES + 8 * k, G(stray));
  for (uint32_t k = 0; k < MOST; k++) w64(OBJ(k), TAB(k));
  turn_first = busy_rnd(0);
  at_first = begin, at_last = end, answers_wide = -1;  // (few of these answer anything)
}

// The game's functions in whose place the test has its own
GIVEN(efd_alloc, size, flags, d, e) {
  (void)flags, (void)d, (void)e;
  return tell(1), tell((uint32_t)size), give((uint32_t)size);
}
static uint64_t a_property(uint32_t k);
GIVEN(state_defaults, state, b, d, e) {
  (void)b, (void)d, (void)e;
  tell(2), tell(state);
  w64(state, RC_GA(state_vtable)), w32(state + RC_OFF(object_users), 0);
  for (uint32_t k = 0; k < 15; k++) {
    const uint64_t p = a_property(k);
    w64(state + RC_OFF(state_properties) + 8 * k, p), w32(p + RC_OFF(object_users), r32(p + RC_OFF(object_users)) + 1);
  }
  return 0;
}
GIVEN(mesh_modifiers_step, mesh, step, d, e) {
  (void)d, (void)e;
  // (the native one asks for it only where there is something to do)
  if (r8(mesh + RC_OFF(mesh_modifiers_used))) tell(3), tell(mesh), tell(r16(step + 4)), tell(r16(step + 6));
  return 0;
}
GIVEN(mesh_hand_over, renderer, mesh, d, e) {
  (void)d, (void)e;
  tell(4), tell(renderer), tell(mesh), tell(r64(renderer + RC_OFF(renderer_properties)));
  return tell(r64(renderer + RC_OFF(renderer_effects))), 0;
}
GIVEN(mesh_stream_of, streams, name, number, e) {  // (whether it has the stream of that name is in the streams)
  (void)e;
  const uint64_t which = name - RC_GA(name_index) ? 2 : 1;
  tell(5), tell(streams), tell(name - rc_slide), tell((uint32_t)number);
  return 0x700000000ull | (r32(streams + 0x20) & which ? which : 0xffffffffu);
}
GIVEN(mesh_primitives_in, mesh, n, d, e) {
  (void)d, (void)e;
  return tell(6), tell(mesh), tell((uint32_t)n), 0x800000000ull | ((uint32_t)n * 5 + 1);
}

// --- what is below a node -------------------------------------------------------------------------------------------
static int is_a_node[MOST];
static uint32_t objects;
static void change(void) {
  const uint32_t what = turned(16), k = turned(objects), n = turned(PLACES);
  if (what == 0) w16(OBJ(k) + RC_OFF(object_flags), r16(OBJ(k) + RC_OFF(object_flags)) ^ 1);
  if (what > 3 || !is_a_node[k]) return;
  const uint64_t used = OBJ(k) + RC_OFF(node_children_used);
  if (what == 1) w64(r64(OBJ(k) + RC_OFF(node_children)) + 8 * n, 0);
  if (what == 2 && r16(used)) w16(used, r16(used) - 1);
  // (one that was above its length: it is looked at, if the walk isn't past it)
  if (what == 3 && r16(used) < PLACES) w16(used, r16(used) + 1);
}
static void its_drawn(uint64_t o, uint64_t list) { tell(10), tell(o), tell(list), change(); }
static void its_find(uint64_t o, uint64_t class, uint64_t list) {
  tell(11), tell(o), tell(class - rc_slide), tell(list), change();
}
static uint64_t its_class(uint64_t o) {  // (one that changes nothing)
  return tell(12), tell(o), RC_A(classes[r32(o + 0x1f0)].record);
}
static uint64_t no_class(uint64_t o) { return tell(13), tell(o), 0; }
static uint64_t its_entry(uint64_t list) { return tell(14), tell(list), change(), give(0x20); }
static void nodes_make(void) {
  start();
  objects = 1 + below(MOST - 1);
  for (uint32_t k = 0; k < objects; k++) {
    const uint64_t o = OBJ(k), t = TAB(k);
    const int node = is_a_node[k] = !k || below(3) == 0;
    const uint32_t class = node ? NODE + below(3) : below(2) ? LIGHT : RENDER + below(3);
    w16(o + RC_OFF(object_flags), BOTH_OF(rnd() & ~1u, |, !below(k ? 6 : 20))), w32(o + 0x1f0, class);
    w64(o + RC_OFF(node_children), M + CHILDREN + 8 * PLACES * (uint64_t)k);
    w64(SLOT(t, object_class), below(8) ? RC_A(classes[class].says) : below(6) ? G(its_class) : G(no_class));
    w64(SLOT(t, object_draw_sorted), node && below(12) ? RC_GA(node_draw_sorted) : G(its_drawn));
    w64(SLOT(t, object_find), !below(12) ? G(its_find) : node ? RC_GA(node_find) : RC_GA(object_find));
    if (!k) continue;
    uint32_t in = 0;  // (the last of a few, or the first)
    for (int tries = 0; tries < 3; tries++) {
      const uint32_t at = below(k);
      if (is_a_node[at] && r16(OBJ(at) + RC_OFF(node_children_used)) < PLACES - 2) in = at;
    }
    const uint64_t used = OBJ(in) + RC_OFF(node_children_used);
    if (r16(used) >= PLACES - 1) continue;
    if (!below(10)) w16(used, r16(used) + 1);  // (a place without one)
    w64(r64(OBJ(in) + RC_OFF(node_children)) + 8 * r16(used), o), w16(used, r16(used) + 1);
  }
}
static void drawn_sorted(int no) {
  nodes_make();
  BOTH("a node drawn sorted", node_draw_sorted, 0, 1, OBJ(0), 0x7777000000001234ull);
}
static void found(int no) {
  nodes_make();
  const uint64_t list = M + LIST, methods = M + LIST + 0x100;
  for (uint32_t k = 0; k < 8; k++) w64(methods + 8 * k, G(stray));
  w64(list, methods), w64(SLOT(methods, list_item_new), G(its_entry));
  if (below(2)) {  // it has some
    const uint64_t one = M + LIST + 0x80;
    w64(list + 8, one), w64(list + 0x10, one), w32(list + 0x18, below(4) ? 1 : 0xffffffffu);
  }
  // (0x200 from a class is none, but what the native keeps of the two is kept in one place)
  const uint64_t asked = !below(12)   ? 0
                         : !below(20) ? M + LIST
                                      : BOTH_OF(RC_A(classes[below(CLASSES)].record), +, below(8) ? 0 : 0x200);
  if (no & 1) BOTH("the nodes of a class", node_find, 0, 1, OBJ(0), asked, list);
  else BOTH("an object of a class", object_find, 0, 1, OBJ(below(objects)), asked, list);
}

// --- a mesh ---------------------------------------------------------------------------------------------------------
static void its_ready(uint64_t k) {
  tell(15), tell(k);
  if (!turned(6)) w64(k + RC_OFF(controller_next), 0);
  if (!turned(6)) w64(OBJ(0) + RC_OFF(object_effects), 0x99);  // (read before it)
}
static void drawn_now(int no) {
  start();
  const uint64_t mesh = OBJ(0), renderer = OBJ(1);
  w8(mesh + RC_OFF(mesh_modifiers_used), below(2) ? 0 : 1 + below(255));
  w64(mesh + RC_OFF(drawn_properties), busy_rnd(0)), w64(mesh + RC_OFF(object_effects), busy_rnd(0));
  uint64_t link = mesh + RC_OFF(object_controllers);
  for (uint32_t k = below(6); k; k--) {
    w64(link, OBJ(2 + k)), w64(SLOT(TAB(2 + k), controller_ready), G(its_ready)),
        link = OBJ(2 + k) + RC_OFF(controller_next);
  }
  BOTH("a mesh drawn", mesh_draw_now, 0, 1, mesh, renderer);
}

static int less(const void *a, const void *b) {
  const int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
  return (x > y) - (x < y);
}
static void named_as(int no) {
  start();
  const uint64_t o = OBJ(0), list = M + CHILDREN, place = OBJ(1);
  const uint32_t n = below(8) ? below(40) : 0, near = below(3), shift = 2 * below(2);
  int64_t names[40];
  // (as the game's own order is: a difference of two names is looked at with its sign)
  for (uint32_t k = 0; k < 40; k++)
    names[k] = near ? (int64_t)(0x7f0000001000ull + 0x10 * (uint64_t)below(near == 1 ? 60 : 9))
                    : (int64_t)(busy_rnd(0) >> shift);
  qsort(names, n, sizeof *names, less);
  const uint32_t over = n > 2 && !below(20) ? below(n) : n;
  if (over < n) names[over] = names[below(n)];  // (not in order any more)
  for (uint32_t k = 0; k < n; k++)
    w64(list + 8 * k, M + LIST + 0x40 * k), w64(M + LIST + 0x40 * k + RC_OFF(extra_name), (uint64_t)names[k]);
  w64(o + RC_OFF(object_extras), list);
  w16(o + RC_OFF(object_extras_used), n || below(3) ? n : 0x8001 + below(0x7fff));  // (or less than none)
  w64(place, !below(12)      ? 0
             : n && below(4) ? (uint64_t)names[below(n)]
                             : BOTH_OF((uint64_t)names[below(40)], +, 0x10 * (uint64_t)below(3)));
  answers_wide = 1;
  BOTH("what an object has by a name", object_named_as, 0, 1, o, place);
}

// --- an object's properties -----------------------------------------------------------------------------------------
enum { KINDS = 15, PROPERTY = 0x80 };
static uint64_t a_property(uint32_t k) { return M + OTHER + PROPERTY * (uint64_t)k; }
static int checking;  // (RS_NATIVE_SCENE=check asks for a kind once more)
static uint64_t its_kind(uint64_t p) {
  if (!checking) tell(20), tell(p);
  return 0x600000000ull | r32(p + 0x70);
}
static void its_end(uint64_t p) {
  tell(21), tell(p), tell(r32(p + RC_OFF(object_users)));
  // the end of one puts another in the state that is ended: the game looks at the places twice
  const uint64_t other = r64(p + 0x60);
  if (other) w64(r64(p + 0x68), other), w64(p + 0x60, 0);
}
static void properties_make(void) {  // the first fifteen are one of each kind; 64 more follow, of any
  for (uint32_t k = 0; k < 79; k++) {
    const uint64_t p = a_property(k), t = M + OTHER + 0x4000 + 0xc0 * (uint64_t)(k % 40);
    const uint32_t kind = k < KINDS ? k : k % 40 % KINDS;
    w64(p, t), w32(p + RC_OFF(object_users), below(4) ? 1 + below(5) : 1), w32(p + 0x70, kind);
  }
  for (uint32_t k = 0; k < 40; k++) {
    const uint64_t t = M + OTHER + 0x4000 + 0xc0 * (uint64_t)k;
    for (uint32_t i = 0; i < 0x18; i++) w64(t + 8 * i, G(stray));
    w64(SLOT(t, object_free), G(its_end));
    w64(SLOT(t, property_kind), k % KINDS < 7 && below(4) ? RC_A(kinds[k % KINDS]) : G(its_kind));
  }
}
static void state_make(uint64_t state, int whole_) {
  w64(state, RC_GA(state_vtable)), w32(state + RC_OFF(object_users), 1 + below(3));
  for (uint32_t k = 0; k < KINDS; k++)
    w64(state + RC_OFF(state_properties) + 8 * k, whole_ || below(4) ? a_property(below(2) ? k : 40 + k) : 0);
}
static void copied(int no) {
  start(), properties_make();
  const uint64_t state = OBJ(0), from = below(40) ? OBJ(1) : state;
  state_make(from, 0);
  if (from != state) for (uint32_t k = 0; k < 0x88; k += 4) w32(state + k, rnd());
  BOTH("a state copied", state_copy, from == state, 1, state, from);
}
static void ended(int no) {
  start(), properties_make();
  const uint64_t state = OBJ(0);
  state_make(state, 0);
  for (uint32_t k = 0; k < 6; k++) {
    const uint64_t p = a_property(below(79)), to = a_property(below(79));
    if (to == p || below(2)) continue;
    w64(p + 0x60, to), w64(p + 0x68, state + RC_OFF(state_properties) + 8 * (uint64_t)below(KINDS));
  }
  BOTH("a state's end", state_end, 0, 1, state);
}
static void of_an_object(int no) {
  start(), properties_make();
  const uint64_t to = M + LIST, o = OBJ(0), above = below(5) ? OBJ(1) : 0, wide = (uint64_t)rnd() << 32;
  const uint32_t own = below(3) ? 1 + below(255) : 0;
  if (above) state_make(above, below(2));
  const uint32_t n = below(4) ? below(12) : 0;
  const int nowhere = !above && !own;  // nothing to put them in: only without any that is one
  w32(o + RC_OFF(object_properties_count), n ? n : !below(6));
  uint64_t link = o + RC_OFF(object_properties);
  for (uint32_t k = 0; k < n; k++) {
    const uint64_t at = M + LIST + 0x40 + 0x20 * k;
    const uint64_t p = a_property(below(3) ? KINDS + below(64) : below(KINDS));
    w64(link, at), w64(at + RC_OFF(list_item_value), nowhere || !below(10) ? 0 : p), link = at;
  }
  w64(to, 0x1234);
  answers_wide = 1;
  BOTH("an object's state", object_state, nowhere && r32(o + RC_OFF(object_properties_count)), 1, to, o, above,
       wide | own);
}

// --- numbers --------------------------------------------------------------------------------------------------------
static uint32_t odd_one = 300;
static float some(void) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0x7f800001, 0, 0x80000000, 1,
                                 0x80012345, 0x7f7fffff};
  if (!busy_timing && !below(odd_one)) return rc_f32(odd[below(COUNT(odd))]);
  const float x = (float)busy_rnd(1 << 24) / (1 << 23) - 1;
  return below(4) ? x : x * 300;
}
static void many(uint64_t at, int n) {
  for (int k = 0; k < n; k++) wf(at + 4 * (uint64_t)k, some());
}

// --- a skin ---------------------------------------------------------------------------------------------------------
static uint64_t can_lock(uint64_t s, uint32_t how) { return tell(30), tell(s), tell(how), 0xabcd01; }
static uint64_t lock(uint64_t s, uint32_t how) { return tell(31), tell(s), tell(how), M + CHILDREN; }
static void unlock(uint64_t s, uint32_t how) { tell(32), tell(s), tell(how), w8(s + RC_OFF(stream_locked), 0); }
static void bones(int no) {
  start();
  // (a skin is longer than an object's room here: it has the last two's)
  const uint64_t skin = M + OTHER, mesh = OBJ(0), stream = OBJ(1), ref = OBJ(2), list = M + LIST;
  const uint32_t n = below(12) ? 1 + below(28) : 0;
  odd_one = below(2) ? 100000 : 200;
  w32(skin + RC_OFF(skin_bones_used), n), w8(skin + RC_OFF(skin_moved), below(12) ? 1 + below(255) : 0);
  w64(skin + RC_OFF(skin_bones), list), w64(skin + RC_OFF(skin_bone_sizes), below(2) ? M + LIST + 0x200 : 0);
  for (uint32_t k = 0; k < n; k++) {
    const uint64_t bone = OBJ(3 + k);
    w64(list + 8 * k, bone), many(bone + RC_OFF(object_world), 13), many(bone + RC_OFF(bone_sizes), 3);
    if (!below(9)) wf(bone + RC_OFF(object_world) + 48, 0);  // (a sphere of no size)
    if (k && !below(9)) memcpy(P(bone + RC_OFF(object_world)), P(OBJ(2 + k) + RC_OFF(object_world)), 52);
  }
  w64(mesh + RC_OFF(mesh_bones), ref), w64(ref + RC_OFF(draw_stream_buffer), stream);
  many(mesh + RC_OFF(mesh_model_sphere), 4), many(mesh + RC_OFF(object_sphere), 4);
  w64(SLOT(TAB(1), stream_can_lock), G(can_lock)), w64(SLOT(TAB(1), stream_lock), G(lock));
  w64(SLOT(TAB(1), stream_unlock), G(unlock)), w8(stream + RC_OFF(stream_locked), below(3) ? 1 + below(255) : 0);
  const uint32_t streams = below(6);
  w64(mesh + RC_OFF(draw_mesh_streams), M + LIST + 0x300), w32(mesh + RC_OFF(draw_mesh_stream_count), streams);
  for (uint32_t k = 0; k < streams; k++) {
    const uint64_t s = M + LIST + 0x400 + 0x80 * k, buffer = s + 0x40, part = s + 0x30;
    w64(M + LIST + 0x300 + 8 * k, s), w32(s + 0x20, below(5) == 0 ? 1 : below(3) == 0 ? 2 : 0);
    w64(s + RC_OFF(draw_stream_buffer), buffer - RC_OFF(draw_buffer_ranges)), w64(buffer, M + LIST + 0x700 + 0x20 * k);
    w64(s + RC_OFF(draw_stream_parts), part), w16(part, below(3));
    for (uint32_t i = 0; i < 3; i++) w32(M + LIST + 0x700 + 0x20 * k + 8 * i + 4, below(3) ? rnd() : 0);
  }
  const uint64_t more = BOTH_OF((uint64_t)rnd() << 8, |, below(3) ? 1 + below(255) : 0);  // (a byte)
  BOTH("a skin's bones", skin_bones_set, 0, 1, skin, mesh, more);
}

// --- a mesh of several shapes ---------------------------------------------------------------------------------------
static void mixed(int no) {
  start();
  const uint32_t shapes = !below(100) ? 128 : below(10) ? below(6) : below(40), step = 12 + 4 * below(3);
  uint32_t count = below(3) ? below(20) : below(120);
  const uint32_t points = (ROOM - 0x9000) / ((shapes + 1) * step);  // (what there is room for)
  if (count > points) count = points;
  const uint64_t work = M, streams = M + 0x100, weights = M + 0x2000, number = M + 0x2800, at = M + 0x9000;
  const uint32_t written = shapes + 2, off = 4 * below(4);
  odd_one = below(2) ? 100000 : 300;
  many(weights + off, (int)shapes), w16(number + off + 2, shapes), w16(number + off, rnd());
  w64(work + RC_OFF(work_streams), streams), w16(work + RC_OFF(work_written), written),
      w32(work + RC_OFF(work_count), count);
  for (uint32_t k = 0; k < shapes + 3; k++) {
    const uint64_t s = streams + RC_OFF(work_stream_size) * (uint64_t)k;
    const uint64_t base = k == 0 ? weights : k == 1 ? number : at + (uint64_t)step * count * (k - 2);
    w64(s, k < 2 ? base : base - off), w32(s + 8, off), w32(s + 0x10, k < 2 ? 0 : step);
  }
  many(at, (int)(shapes * count * step / 4));
  // (one that is written over the first of its shapes)
  if (shapes && !below(8)) w64(streams + RC_OFF(work_stream_size) * (uint64_t)written, at - off);
  BOTH("a mesh of shapes", shapes_mix, 0, 1, 0x1234, work);
}

// --- a scene's entries ----------------------------------------------------------------------------------------------
static void its_end_too(uint64_t o) { tell(41), tell(o); }
static uint64_t is_told(uint64_t scene, uint64_t node, uint64_t number) {
  tell(40), tell(scene), tell(r64(node)), tell(r64(number)), tell(r32(r64(node) + RC_OFF(object_users)));
  const uint32_t does = turned(4);
  // it is let go
  if (does == 0)
    w32(r64(node) + RC_OFF(object_users), r32(r64(node) + RC_OFF(object_users)) - 1), w64(node, 0);
  if (does == 1) w64(node, OBJ(5));  // another in its place
  return 0x4321;
}
static void entry_new(int no) {
  start();
  const uint64_t visitor = OBJ(0), scene = OBJ(1), number = OBJ(2), things = OBJ(2) + 0x40, node = OBJ(3);
  const uint32_t class = below(3) ? NODE + below(3) : below(CLASSES), n = below(8) ? below(30) : 0, spread = 40;
  w64(visitor + RC_OFF(entry_visitor_scene), scene), w64(SLOT(TAB(1), scene_node_new), G(is_told));
  uint32_t have = 0;
  for (uint32_t k = 0; k < n; k++) {  // {colour, parent, +0x10 less, +0x18 greater, +0x20 the number}
    const uint64_t key = BOTH_OF(below(spread), |, (uint64_t)below(3) << 62), one = M + OTHER + 0x40 * (uint64_t)have;
    uint64_t link = scene + RC_OFF(scene_numbers_known) + 8;
    while (r64(link) && r64(r64(link) + 0x20) != key) link = r64(link) + (r64(r64(link) + 0x20) < key ? 0x18 : 0x10);
    if (!r64(link)) w64(link, one), w64(one + 0x20, key), have++;
  }
  w64(number, below(3) ? BOTH_OF(below(spread), |, (uint64_t)below(3) << 62) : busy_rnd(0));
  w64(things, things + 0x20), w64(things + 8, below(6) ? things + 0x28 : things + 0x20);
  w64(things + 0x20, below(6) ? node : 0), w32(node + 0x1f0, class);
  for (uint32_t k = 3; k < 6; k += 2) {
    w32(OBJ(k) + RC_OFF(object_users), below(3) ? 1 + below(3) : 0), w64(SLOT(TAB(k), object_free), G(its_end_too));
    w64(SLOT(TAB(k), object_class), below(6) ? RC_A(classes[class].says) : below(3) ? G(its_class) : G(no_class));
  }
  answers_wide = 0;
  BOTH("an entry of the scene", scene_entry_new, 0, 1, visitor, number, things);
}

static void run(void) {
  static const busy_given of[] = {IN_PLACE(efd_alloc), IN_PLACE(state_defaults), IN_PLACE(mesh_modifiers_step),
                                  IN_PLACE(mesh_hand_over), IN_PLACE(mesh_stream_of), IN_PLACE(mesh_primitives_in)};
  given(of, COUNT(of));
  checking = getenv("RS_NATIVE_SCENE") && !strcmp(getenv("RS_NATIVE_SCENE"), "check");
  // The classes' parents are written by the game's initializers, and the least distance: arm64's test runs none
  for (int i = 0; i < CLASSES; i++) {
    const uint64_t parent = RC_A(classes[i].record + (uint64_t)RC_OFF(class_parent));
    const uint64_t is = classes[i].parent < 0 ? 0 : RC_A(classes[classes[i].parent].record);
#if defined(__x86_64__)
    uint64_t c = r64(parent);
    while (c && c != is) c = r64(c + RC_OFF(class_parent));
    BUSY_CHECK(c == is, "class %d has another parent", i);
#else
    w64(parent, is);
#endif
  }
  for (int no = 0; no < 20000; no++) {
    drawn_sorted(no), found(no), drawn_now(no), named_as(no), copied(no), ended(no), of_an_object(no), entry_new(no);
    if (no % 2 == 0) bones(no), mixed(no);
  }
}
int main(int argc, char **argv, char **envp) { return busy_main("nodes_test", run, argc, argv, envp); }
