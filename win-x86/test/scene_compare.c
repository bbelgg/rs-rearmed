// Learn & Play's scene, native (win-x86/shims/win32_scene.c), held to the game's own code, translated, in one process:
// every function of it called twice with the same memory, switched to the game's own and to the native one, and what
// each answers, writes and calls compared. engine_compare.h has how it is started; ROUNDS are made-up scenes, and a
// thousand sums of each kind for each (SCENE_SUMS=N: so many). SCENE_NO_TIMES=1 leaves out the times of a scene as big
// as a song's.
//
// The sums get numbers of every kind (a turn's, any bits at all, the edges: zeros, the smallest, the largest, infinite,
// none), and results that lie over their inputs. The walk gets made-up scenes: nodes, meshes, objects and classes of
// this test's own, with what animates them and their properties, and this test's functions in the place of the game's
// methods, which write down each call with what the object looked like, and change the scene while it is being walked:
// they move objects, take children and list entries away, and put others in. All of the scene's memory is compared
// after each walk. The rest of the scene's functions (win32_scene2.c) run on the same scenes, one after another.
#include "engine_compare.h"
#include "win32_scene.h"
#include "win32_trail.h"

// --- the sums ---------------------------------------------------------------------------------------------------
void RC_FN(matrix3_times)(rc_ctx *c);
void RC_FN(transform_times)(rc_ctx *c);
void RC_FN(sphere_moved)(rc_ctx *c);
void RC_FN(sphere_with)(rc_ctx *c);
enum { MATRIX, TRANSFORM, MOVED, WITH, SUMS };
static const char *const sum_name[SUMS] = {"a turn's product", "a transform's product", "a sphere moved",
                                           "two spheres in one"};
static uint64_t nans[SUMS];

static void sums(uint64_t round) {
  static uint32_t block;
  enum { ROOM = 256 };
  if (!block) block = w32_galloc(4 * ROOM);
  static uint8_t was[4 * ROOM], own[4 * ROOM];
  for (int kind = 0; kind < SUMS; kind++) {
    const int style = (int)below(7);
    fill(block, ROOM, style);
    // the inputs and the result: apart, or the one over the other
    uint32_t a = block + 64, b = block + 256, out = block + 512;
    switch (below(8)) {
      case 0: out = a; break;
      case 1: out = b; break;
      case 2: out = a + 4 * below(16); break;
      case 3: out = b - 4 * below(12); break;
      case 4: b = a; break;
    }
    if (kind == WITH) {  // spheres that hold each other, meet and are apart; the same middle
      const uint32_t how = below(6);
      if (how < 3) for (int k = 0; k < 3; k++) wr(b + 4 * (uint32_t)k, rd(a + 4 * (uint32_t)k));
      if (how == 1) *(float *)RC32_H(b) += 1e-7f;
      if (how == 2) wr(b + 12, rd(a + 12));
      if (below(2)) wr(a + 12, rd(a + 12) & 0x7fffffff), wr(b + 12, rd(b + 12) & 0x7fffffff);
    }
    memcpy(was, RC32_H(block), sizeof was);
    uint32_t in[8] = {0x11111111, 0x22222222, 0x33333333, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777}, r[2];
    rc_fn f = 0;
    uint32_t arg = 0, room = 0;
    int n = 1, pops = 1;
    unsigned keeps = KEPT;
    switch (kind) {
      case MATRIX: f = RC_FN(matrix3_times), in[EAX] = out, in[ECX] = a, arg = b, keeps |= 1u << ECX, room = 9; break;
      case TRANSFORM: f = RC_FN(transform_times), in[EDX] = out, in[ECX] = a, arg = b, room = 13; break;
      case MOVED: f = RC_FN(sphere_moved), in[EAX] = b, in[ECX] = a, arg = out, keeps |= 1u << ECX, room = 4; break;
      default: f = RC_FN(sphere_with), in[ESI] = a, in[EDI] = b, n = pops = 0, out = a, room = 4; break;
    }
    for (int s = 0; s < 2; s++) {
      memcpy(RC32_H(block), was, sizeof was);
      w32_native_scene.mode = s ? W32_NATIVE : W32_GAMES_OWN;
      r[s] = run(f, in, &arg, n, pops, keeps, sum_name[kind], round);
      if (!s) memcpy(own, RC32_H(block), sizeof own);
    }
    checks++;
    if ((kind == MATRIX || kind == TRANSFORM) && r[0] != r[1]) differ(sum_name[kind], round);
    if (!same_floats(own, RC32_H(block), ROOM)) {
      differ(sum_name[kind], round);
      const float *x = (const float *)own, *y = RC32_H(block);
      for (int k = 0; k < ROOM && fails < 6; k++)
        if (memcmp(x + k, y + k, 4))
          fprintf(stderr, "  float %d of %u: %a, native %a (out %u, a %u, b %u, style %d)\n", k, room, x[k], y[k],
                  (out - block) / 4, (a - block) / 4, (b - block) / 4, style);
    }
    for (uint32_t k = 0; k < room; k++) nans[kind] += isnan(*(float *)RC32_H(out + 4 * k)) != 0;
  }
}

// How long one takes, on numbers of a scene's kind
static const char *sum_time(int kind) {
  static char text[100];
  const uint32_t g = w32_galloc(1024), a = g, b = g + 256, out = g + 512;
  double d[2] = {1e9, 1e9};
  fill(g, 256, 0);
  for (int pass = 0; pass < 10; pass++) {
    const int s = pass & 1;
    w32_native_scene.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const double t = now();
    for (int k = 0; k < 20000; k++) {
      uint32_t in[8] = {kind == MATRIX ? out : b, a, out, 0, 0, 0, a, b};
      if (kind == WITH) wr(a + 12, 0x3f800000), wr(b + 12, 0x3f000000);
      run((rc_fn[]){RC_FN(matrix3_times), RC_FN(transform_times), RC_FN(sphere_moved), RC_FN(sphere_with)}[kind], in,
          kind == MOVED ? &out : &b, kind != WITH, kind != WITH, 0, "a timed sum", 0);
    }
    const double e = (now() - t) / 20000;
    if (e < d[s]) d[s] = e;
  }
  snprintf(text, sizeof text, "the game's %.0f ns, native %.0f ns with the test's call", d[0] * 1e9, d[1] * 1e9);
  return text;
}

// --- the walk ---------------------------------------------------------------------------------------------------
#define SCENE (8u << 20)
#define MOST 6000
static uint32_t scene, scene_at, objects[MOST];
static int nobjects;
static uint8_t *was, *own;

static struct { uint32_t what, self, arg, seen; } *calls, *own_calls;
static uint32_t ncalls, own_ncalls;
#define CALLS (1u << 20)
static uint32_t mutation;  // the callbacks' own dice, the same for both walks
static int still;          // they change nothing
static uint32_t dice(uint32_t n) {
  mutation = mutation * 1664525u + 1013904223u;
  return (uint32_t)((uint64_t)mutation * n >> 32);
}

static uint32_t sum_of(uint32_t g, uint32_t n) {
  uint32_t h = 2166136261u;
  for (uint32_t k = 0; k < n; k += 4) {
    uint32_t v = rd(g + k);
    if ((v & 0x7fffffff) > 0x7f800000) v = 0x7fc00000;  // (no number: whatever bits)
    h = (h ^ v) * 16777619u;
  }
  return h;
}
#define OBJECT 0x150u  // what a made-up object takes: a mesh's fields and some
static void called(uint32_t what, uint32_t self, uint32_t arg) {
  if (ncalls < CALLS) {
    calls[ncalls].what = what, calls[ncalls].self = self - scene, calls[ncalls].arg = arg;
    // what the object it is about looks like at this moment, and the node above it
    const uint32_t o = rd(self + 0x3c), up = o ? rd(o + RC_OFF(object_parent)) : 0;
    calls[ncalls].seen = (o ? sum_of(o, OBJECT) : 0) ^ (up ? sum_of(up, OBJECT) * 31 : 0);
  }
  ncalls++;
}
// Something in the scene changes while it is walked
static void change(void) {
  if (still || dice(6)) return;
  const uint32_t o = objects[dice((uint32_t)nobjects)], used = o + RC_OFF(node_children_used);
  uint16_t n;
  memcpy(&n, RC32_H(used), 2);
  switch (dice(6)) {
    case 0: *(float *)RC32_H(o + RC_OFF(object_local) + 4 * dice(13)) = (float)dice(1000) / 100; break;
    case 1: if (n) wr(rd(o + RC_OFF(node_children)) + 4 * dice(n), 0); break;                          // a child goes
    case 2:
      if (n) n--, memcpy(RC32_H(used), &n, 2);
      break;  // the last place goes
    case 3:
      if (rd(o + RC_OFF(object_properties))) wr(o + RC_OFF(object_properties), rd(rd(o + RC_OFF(object_properties))));
      break;
    case 4: *(uint16_t *)RC32_H(o + RC_OFF(object_flags)) ^= 0x200; break;
    case 5: wr(o + RC_OFF(object_controllers), 0); break;
  }
}
// The test's own methods. Each object, property and the like has what it is about at +0x3c (a scene's object has
// nothing there)
static uint64_t m_property(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c;
  called(1, self, a[0]);
  change();
  return 0;
}
static uint64_t m_controller(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(2, self, a[0]);
  change();
  if (!still && !dice(12)) wr(self + RC_OFF(controller_next), 0);  // (it ends the row it is in)
  return 0;
}
static uint64_t m_collision(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a;
  called(3, self, 0);
  return 0;
}
static uint64_t m_update(rc_ctx *c, uint32_t self, const uint32_t *a) {  // a class with an update of its own
  (void)c, called(4, self, a[0] - scene);
  *(float *)RC32_H(self + RC_OFF(object_sphere) + 12) = (float)dice(5);
  change();
  return 0;
}
static uint64_t m_place(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(5, self, 0);
  wr(self + RC_OFF(object_world), dice(1u << 30));
  return 0;
}
static uint64_t m_sphere(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(6, self, 0);
  return 0;
}
static int begins;  // the modifiers are begun by themselves: the steps are looked at, and what is begun is handed out
static uint64_t m_begin(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(7, self, begins ? a[0] + 31 * rd(a[1] + 4) + 961 * rd(a[1] + 8) + 29791 * a[2] : 0);
  if (!begins) return 0;  // (nothing begun: no job to hand out)
  if (!still && !dice(3)) {  // when it has to be done; which modifiers there are; or how many
    const uint32_t how = dice(3);
    if (!how) *(uint16_t *)RC32_H(a[1] + 6) = (uint16_t[]){0x8000, 0x8020, 0x8030}[dice(3)];
    else if (how == 1) *(uint8_t *)RC32_H(a[0] + 0x145) ^= (uint8_t)dice(8);
    else *(uint8_t *)RC32_H(a[0] + RC_OFF(mesh_modifiers_used)) = 0;
  }
  return 0xabcdef00u | (dice(3) ? 0 : 1 + dice(255));  // (a byte)
}
static uint64_t m_ready(rc_ctx *c, uint32_t self, const uint32_t *a) {  // what animates a mesh, before it is drawn
  (void)c, (void)a, called(23, self, 0);
  if (!still && !dice(12)) wr(self + RC_OFF(controller_next), 0);
  if (!still && !dice(4)) wr(rd(self + 0x3c) + RC_OFF(drawn_properties), dice(1000));  // (too late: they are handed on)
  return 0;
}
static uint64_t m_to_draw(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(24, self,
      a[0] - scene + 31 * rd(self + RC_OFF(renderer_properties)) + 961 * rd(self + RC_OFF(renderer_effects)));
  return 0;
}
static uint64_t m_new(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (it lets the node go, as the game's does)
  (void)c, called(25, self, a[0] - scene + 31 * a[1] + 961 * a[2]);
  wr(a[0] + 4, rd(a[0] + 4) - 1);
  return 0xabcdef01u;
}
static int by_itself;  // the modifiers are ended by themselves, not in an update (2, 3: the steps are on the stack)
static uint64_t m_end(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(8, self, by_itself == 1 ? a[0] + 31 * a[1] : by_itself ? a[0] + 31 * rd(a[1] + 4) : 0);
  if (by_itself & 1 && !still && !dice(3)) {  // the mesh's modifiers, or the steps asked for, are others from now on
    uint8_t *used = RC32_H(a[0] + RC_OFF(mesh_modifiers_used));
    const uint32_t how = dice(3);
    if (!how) *(uint8_t *)RC32_H(a[0] + RC_OFF(mesh_modifiers_running)) ^= (uint8_t)dice(8);
    else if (how == 1 && *used) --*used;
    else *(uint16_t *)RC32_H(a[1] + 4 + 2 * dice(2)) = (uint16_t[]){0x8000, 0x8010, 0x8020}[dice(3)];
  }
  if (by_itself == 2 && !still && !dice(2))  // the mesh is drawn with other properties, or effects
    wr(a[0] + (dice(2) ? RC_OFF(drawn_properties) : RC_OFF(object_effects)), dice(1000));
  return dice(2);
}
static uint64_t m_gathered(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(10, self, a[0]);
  if (!still && !dice(20))
    *(uint16_t *)RC32_H(objects[dice((uint32_t)nobjects)] + RC_OFF(object_flags)) ^= (uint16_t[]){1, 0x400}[dice(2)];
  return 0;
}
// What is below a node is hidden, shown, taken out or put back while the node goes through it
static void change_below(void) {
  if (still || dice(5)) return;
  const uint32_t o = objects[dice((uint32_t)nobjects)], used = o + RC_OFF(node_children_used);
  uint16_t n;
  memcpy(&n, RC32_H(used), 2);
  switch (dice(4)) {
    case 0: *(uint8_t *)RC32_H(o + RC_OFF(object_flags)) ^= 1; break;
    case 1: if (n) wr(rd(o + RC_OFF(node_children)) + 4 * dice(n), 0); break;
    case 2: if (n) n--, memcpy(RC32_H(used), &n, 2); break;
    case 3: if (n > 1) wr(rd(o + RC_OFF(node_children)), rd(rd(o + RC_OFF(node_children)) + 4 * dice(n))); break;
  }
}
static uint64_t m_told(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(12, self, a[0]), change_below();
  return 0;
}
static uint64_t m_drawn(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(13, self, 0), change_below();
  return 0;
}
static uint64_t m_sorted(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(14, self, a[0]), change_below();
  return 0;
}
static uint64_t m_turned(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(11, self, 0);
  return 0;
}
static uint64_t m_class(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, (void)self;
  return RC_ADDR(class_node);
}  // (an answer the native code can't see beforehand)
static uint64_t m_none(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(9, self, 0);
  differ("a method nothing calls", self - scene);
  return 0;
}

// A property of one of the game's kinds, or of one whose method is this test's: no number the native code can read
static uint64_t m_kind(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(15, self, 0);
  return 5;
}
static uint32_t ending, put_back;  // a state that is ending, and what a property's end may put into it once more
static uint64_t m_freed(rc_ctx *c, uint32_t self, const uint32_t *a) {  // the last user of it has gone
  (void)c, (void)a, called(16, self, rd(self + 4));
  if (!still && !dice(8)) wr(self + 4, dice(3));
  if (!still && ending && !dice(4)) wr(ending + RC_OFF(state_properties) + 4 * dice(15), put_back);
  return 0;
}
static uint32_t visitor_ends;  // the visit that ends it, 0: none
static uint64_t m_visit(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(17, self, a[0] + 31 * a[1] + 961 * (a[2] - scene));
  if (!still && !dice(6)) {  // an entry goes off, a place is taken out of use, the lists end earlier, or start later
    const uint32_t o = rd(self + 8), n = (rd(o + RC_OFF(scene_entries_end)) - rd(o + RC_OFF(scene_entries))) / 4;
    switch (dice(4)) {
      case 0: *(uint8_t *)RC32_H(a[2] - RC_OFF(scene_entry_key) + RC_OFF(scene_entry_on)) ^= 1; break;
      case 1: if (n) wr(rd(o + RC_OFF(scene_entries_used)) + 4 * dice(n), 0); break;
      case 2: if (n) wr(rd(o + RC_OFF(scene_entries_used)) + 4 * dice(n), 1); break;
      case 3: wr(o + RC_OFF(scene_entries_more), rd(o + RC_OFF(scene_entries_more_end))); break;
    }
  }
  return (ncalls == visitor_ends) | 0xabcdef00u;
}
static uint32_t given, first_given;  // what the test's list hands out next
static int same_given;               // the same each time, for the times
static uint64_t m_entry(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(18, self, given - scene);
  return same_given ? given : (given += 16);
}
static uint64_t m_search(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(19, self, a[0] + 31 * (a[1] - scene)), change_below();
  return 0;
}

// The stream of a skin's matrices, which is about no object
static uint32_t matrices;
static void called_plain(uint32_t what, uint32_t self, uint32_t arg) {
  if (ncalls < CALLS) calls[ncalls].what = what, calls[ncalls].self = self - scene, calls[ncalls].arg = arg,
      calls[ncalls].seen = 0;
  ncalls++;
}
static uint64_t m_can_lock(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called_plain(20, self, a[0]);
  return 0xabcdef00u | 1;
}
static uint64_t m_lock(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called_plain(21, self, a[0]);
  return matrices;
}
static uint64_t m_unlock(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called_plain(22, self, a[0]);
  return 0;
}

enum { NODE, NODE2, FACING, ANSWERING, MESH, SCREEN, PLAIN, OWN, PROPERTY, CONTROLLER, COLLISION, MODIFIER, VISITOR,
    LIST, STREAM, RENDERER, THE_SCENE, CLASSES };
#define PROPERTIES 7  // kinds of property: six of the game's own answers, and one of the test's
static uint32_t vtable[CLASSES], property_vtable[PROPERTIES];
static void vtables(void) {
  uint32_t none = w32_hostfn_new("none", W32_THISCALL, 0, m_none, 0);
  for (int k = 0; k < CLASSES; k++) {
    vtable[k] = w32_galloc(4 * 128);
    for (uint32_t s = 0; s < 128; s++) wr(vtable[k] + 4 * s, none);
  }
#define PUT(k, slot, v) wr(vtable[k] + 4 * (slot), (v))
#define CELL(name, words) w32_hostfn_new(#name, W32_THISCALL, words, name, 0)
  const uint32_t own_place = CELL(m_place, 0), own_sphere = CELL(m_sphere, 0), gathered = CELL(m_gathered, 1),
                 told = CELL(m_told, 1), drawn = CELL(m_drawn, 0), sorted = CELL(m_sorted, 1),
                 search = CELL(m_search, 2), freed = CELL(m_freed, 0);
  for (int k = NODE; k <= OWN; k++) {
    PUT(k, RC_SLOT(object_update),
        k <= ANSWERING ? RC_ADDR(node_update)
        : k <= SCREEN  ? RC_ADDR(mesh_update)
        : k == PLAIN   ? RC_ADDR(object_update)
                       : CELL(m_update, 1));
    PUT(k, RC_SLOT(object_place), k == NODE2 ? own_place : RC_ADDR(object_place));
    PUT(k, RC_SLOT(object_sphere), k == MESH || k == SCREEN ? RC_ADDR(mesh_sphere) : own_sphere);
    // the classes' answers of the game's own vtables (NiNode, NiBillboardNode, NiMesh, NiMeshScreenElements,
    // NiAVObject)
    static const uint32_t class_of[] = {0x1560a00, 0x1560a00, 0x1578910, 0, 0x1643de0, 0x16483e0, 0x1562090, 0x1562090};
    PUT(k, RC_SLOT(object_class), k == ANSWERING ? CELL(m_class, 0) : class_of[k]);
    PUT(k, RC_SLOT(object_free), freed);
    PUT(k, RC_SLOT(object_gathered), k > ANSWERING ? gathered : k == NODE2 ? told : RC_ADDR(node_gathered));
    PUT(k, RC_SLOT(object_draw), k > ANSWERING || k == NODE2 ? drawn : RC_ADDR(node_draw));
    PUT(k, RC_SLOT(object_draw_sorted), k > ANSWERING || k == NODE2 ? sorted : RC_ADDR(node_draw_sorted));
    PUT(k, RC_SLOT(object_find),
        k == NODE2 || k == OWN ? search : k > ANSWERING ? RC_ADDR(object_find) : RC_ADDR(node_find));
    PUT(k, 0x50 / 4, CELL(m_turned, 0));  // (a facing node turned to the camera)
  }
  PUT(PROPERTY, RC_SLOT(property_animate), CELL(m_property, 1));
  PUT(PROPERTY, RC_SLOT(object_free), CELL(m_freed, 0));
  for (int k = 0; k < PROPERTIES; k++) {
    static const uint32_t kind_of[] = {0x13f2340, 0x16d93d0, 0x1a2c450, 0x10bf890, 0x10941b0, 0x1a65ee0};
    property_vtable[k] = w32_galloc(4 * 64);
    memcpy(RC32_H(property_vtable[k]), RC32_H(vtable[PROPERTY]), 4 * 64);
    wr(property_vtable[k] + 4 * RC_SLOT(property_kind), k < 6 ? kind_of[k] : CELL(m_kind, 0));
  }
  PUT(VISITOR, 0, CELL(m_visit, 3));
  PUT(CONTROLLER, RC_SLOT(controller_ready), CELL(m_ready, 0));
  PUT(RENDERER, 0x1b8 / 4, CELL(m_to_draw, 1));
  PUT(THE_SCENE, RC_SLOT(scene_node_new), CELL(m_new, 3));
  PUT(LIST, 1, CELL(m_entry, 0));
  PUT(STREAM, RC_SLOT(stream_can_lock), CELL(m_can_lock, 1));
  PUT(STREAM, RC_SLOT(stream_lock), CELL(m_lock, 1));
  PUT(STREAM, RC_SLOT(stream_unlock), CELL(m_unlock, 1));
  PUT(CONTROLLER, RC_SLOT(controller_step), CELL(m_controller, 1));
  PUT(COLLISION, RC_SLOT(collision_follow), CELL(m_collision, 0));
  PUT(MODIFIER, 0x60 / 4, CELL(m_begin, 3));
  PUT(MODIFIER, 0x64 / 4, CELL(m_end, 2));
}
static int all_over;  // blocks anywhere in the scene's memory, as after hours of a heap's use; else one after another
#define PLACES 512
static uint32_t place_at[PLACES];
static uint32_t block(uint32_t n) {  // in the scene, at sixteen, with a gap after the one before
  uint32_t g;
  if (all_over) {
    const uint32_t size = SCENE / PLACES;
    uint32_t p = below(PLACES), k = 0;
    while (place_at[p] + n > size && k++ < PLACES) p = (p + 1) % PLACES;
    g = scene + p * size + place_at[p];
    place_at[p] = (place_at[p] + n + 15 + 16 * below(4)) & ~15u;
    if (k > PLACES) fprintf(stderr, "the made-up scene is too big\n"), exit(2);
    scene_at = scene + SCENE;
  } else {
    g = scene_at + 16 * below(5);
    scene_at = (g + n + 15) & ~15u;
    if (scene_at > scene + SCENE) fprintf(stderr, "the made-up scene is too big\n"), exit(2);
  }
  memset(RC32_H(g), 0, n);
  return g;
}
static uint32_t controllers(uint32_t about, uint32_t most) {
  uint32_t first = 0;
  for (uint32_t k = below(most + 1); k--;) {
    const uint32_t g = block(0x40);
    wr(g, vtable[CONTROLLER]), wr(g + RC_OFF(controller_next), first), wr(g + 0x3c, about), first = g;
  }
  return first;
}
static uint32_t shared[16];  // properties more than one object has
static int style_of_scene;
static uint32_t object(uint32_t parent, int depth, int kids) {
  if (nobjects == MOST) return 0;
  const int kind = depth <= 0 ? MESH + (int)below(4) : below(6) ? NODE : NODE + (int)below(4), node = kind <= ANSWERING;
  const uint32_t o = block(OBJECT);
  objects[nobjects++] = o;
  wr(o, vtable[kind]);
  wr(o + RC_OFF(object_parent), parent);
  *(uint16_t *)RC32_H(o + RC_OFF(object_flags)) =
      (uint16_t)(rnd() & (below(40) ? 0xfdff : 0xffff) & (below(5) ? 0xfbfe : 0xffff));
  *(uint8_t *)RC32_H(o + RC_OFF(object_sphere_tested)) = !below(3);
  fill(o + RC_OFF(object_local), 13, style_of_scene);
  fill(o + RC_OFF(object_world), 13, 0);
  fill(o + RC_OFF(object_sphere), 4, 1);
  if (below(3)) wr(o + RC_OFF(object_controllers), 0);
  else wr(o + RC_OFF(object_controllers), controllers(o, 3));
  uint32_t first = 0, properties = below(node ? 2 : 9);
  wr(o + RC_OFF(object_properties_count), properties);
  for (uint32_t k = properties; k--;) {
    const uint32_t at = block(12);
    uint32_t p = 0;
    if (below(12)) {
      const uint32_t s = below(40);
      if (s < 16 && shared[s]) p = shared[s];
      else {
        p = block(0x60);
        wr(p, property_vtable[below(PROPERTIES)]), wr(p + 4, 1 + below(3)), wr(p + 0x3c, o);
        if (!below(6)) wr(p + RC_OFF(object_controllers), controllers(o, 2));
        if (s < 16) shared[s] = p;
      }
    }
    wr(at, first), wr(at + RC_OFF(list_item_value), p), first = at;
  }
  wr(o + RC_OFF(object_properties), first);
  if (!below(4)) {
    const uint32_t k = block(0x40);
    wr(k, vtable[COLLISION]), wr(k + 0x3c, o), wr(o + RC_OFF(object_collision), k);
  }
  if (node) {
    const uint32_t n = below((uint32_t)kids + 1), at = block(4 * (n + 1));
    wr(o + RC_OFF(node_children), at);
    *(uint16_t *)RC32_H(o + RC_OFF(node_children_used)) = (uint16_t)n;
    for (uint32_t k = 0; k < n; k++) wr(at + 4 * k, below(10) ? object(o, depth - 1 - (int)below(2), kids) : 0);
  } else if (kind == MESH || kind == SCREEN) {
    fill(o + RC_OFF(mesh_model_sphere), 4, style_of_scene);
    *(uint8_t *)RC32_H(o + RC_OFF(mesh_sphere_fixed)) = !below(5);
    if (!below(3)) {  // modifiers, each with its two lists of steps
      const uint32_t n = 1 + below(3);
      *(uint8_t *)RC32_H(o + 0x145) = (uint8_t)rnd();
      *(uint8_t *)RC32_H(o + RC_OFF(mesh_modifiers_used)) = (uint8_t)n;
      for (uint32_t k = 0; k < n; k++) {
        const uint32_t m = block(0x40), steps = block(16);
        wr(m, vtable[MODIFIER]), wr(m + 0x3c, o);
        for (uint32_t s = 0; s < 8; s++)
          *(uint16_t *)RC32_H(steps + 2 * s) = (uint16_t[]){0x8010, 0x8020, 0x8030, 0x8040, 0x1234}[below(5)];
        wr(m + 0x10, steps), wr(m + 0x18, below(3)), wr(m + 0x1c, steps + 8), wr(m + 0x24, below(3));
        wr(o + 0x11c + 4 * k, m);
      }
    }
  }
  return o;
}

void RC_FN(node_update)(rc_ctx *c);
static uint64_t visited;
static int walk_both(uint32_t root, uint64_t no) {
  const uint32_t used = (scene_at - scene + 63) & ~63u, process = block(0x20);
  static const float times[] = {0, 1.5f, 77.25f, 1e-3f};
  *(float *)RC32_H(process + RC_OFF(update_time)) = times[below(4)];
  *(uint8_t *)RC32_H(process + RC_OFF(update_animate)) = below(10) != 0;
  *(uint8_t *)RC32_H(process + 0x11) = below(10) != 0;
  const uint32_t all = used + 256, seed = rnd();
  memcpy(was, RC32_H(scene), all);
  for (int s = 0; s < 2; s++) {
    memcpy(RC32_H(scene), was, all);
    mutation = seed, ncalls = 0;
    w32_native_scene.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const uint32_t in[8] = {0, root, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
    run(RC_FN(node_update), in, &process, 1, 1, KEPT, "a walk", no);
      if (!s) {
      memcpy(own, RC32_H(scene), all);
      void *x = own_calls;
      own_calls = calls, calls = x, own_ncalls = ncalls;
    }
  }
  checks++, visited += (uint64_t)nobjects;
  int bad = 0;
  if (ncalls != own_ncalls || ncalls > CALLS || memcmp(calls, own_calls, ncalls * sizeof *calls)) {
    differ("a walk's calls", no), bad = 1;
    for (uint32_t k = 0; k < ncalls && k < own_ncalls && fails < 10; k++)
      if (memcmp(calls + k, own_calls + k, sizeof *calls)) {
        fprintf(stderr, "  call %u of %u: %u of %x (%x), native %u of %x (%x)%s\n", k, own_ncalls, own_calls[k].what,
                own_calls[k].self, own_calls[k].arg, calls[k].what, calls[k].self, calls[k].arg,
                own_calls[k].seen != calls[k].seen ? ", and it saw another scene" : "");
        break;
      }
  }
  if (!same_floats(own, RC32_H(scene), (int)(all / 4))) {
    differ("a walk's scene", no), bad = 1;
    for (uint32_t k = 0; k < all && fails < 10; k += 4)
      if (memcmp(own + k, RC32_H(scene + k), 4)) {
        int o = 0;
        while (o < nobjects && k - (objects[o] - scene) >= OBJECT) o++;
        fprintf(stderr, "  at %x (object %d of %d, +0x%x): %08x, native %08x\n", k, o, nobjects,
                o < nobjects ? k - (objects[o] - scene) : 0, *(uint32_t *)(own + k), rd(scene + k));
        break;
      }
  }
  return !bad;
}
// The meshes of a scene gathered by both into a list, which now and then has too little room
void RC_FN(scene_gather)(rc_ctx *c);
static uint64_t gathered;
static void gather_both(uint32_t root, uint64_t no) {
  const uint32_t g = block(0xc0), camera = block(0xc0), room = below(4) ? MOST : below(20),
                 items = block(4 * (room + 1));
  fill(camera + 0x80, 13, 0), wr(g + 0x24, camera), wr(g + RC_OFF(gatherer_view), 0x12345678);
  fill(g + 0x64, 8, below(3) ? 1 : 0);  // two planes
  const uint32_t list = g + RC_OFF(gatherer_list), all = ((scene_at - scene + 63) & ~63u) + 256, seed = rnd();
  wr(list + 8, room), wr(list + 12, 1 + below(50));
  memcpy(was, RC32_H(scene), all);
  static uint32_t got[2][MOST + 1000];
  uint32_t n[2];
  for (int s = 0; s < 2; s++) {
    memcpy(RC32_H(scene), was, all);
    wr(list, room ? items : 0);
    if (room < MOST) {  // (the game frees a full list's block: it has to be one of its own)
      const uint32_t mine[2] = {4 * room, 0};
      C->r[EAX] = mine[0];
      wr(list, room ? rc32_call(C, RC_ADDR(efd_malloc), mine + 1, 1, 0, 0, 0) : 0);
    }
    mutation = seed, ncalls = 0;
    w32_native_scene.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const uint32_t in[8] = {0, g, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
    run(RC_FN(scene_gather), in, &root, 1, 1, KEPT, "a gathering", no);
    n[s] = rd(list + 4);
    if (n[s] <= MOST + 1000) memcpy(got[s], RC32_H(rd(list)), 4 * n[s]);
    if (rd(list + 8) < n[s]) differ("a list longer than its room", no);
    wr(list, 0);
    if (!s) {
      memcpy(own, RC32_H(scene), all);
      void *x = own_calls;
      own_calls = calls, calls = x, own_ncalls = ncalls;
    }
  }
  checks++, gathered += n[0];
  if (n[0] != n[1] || memcmp(got[0], got[1], 4 * n[0])) differ("what was gathered", no);
  if (ncalls != own_ncalls || memcmp(calls, own_calls, ncalls * sizeof *calls)) differ("a gathering's calls", no);
  memset(own + (items - scene), 0, 4 * (room + 1)), memset(RC32_H(items), 0, 4 * (room + 1));
  if (!same_floats(own, RC32_H(scene), (int)(all / 4))) differ("a gathering's scene", no);
}
// The game's check (LP_NATIVE_SCENE=check) on a scene that doesn't change: it has nothing to say, and leaves what the
// game's own does
static void check_mode(uint32_t root, uint64_t no) {
  const uint32_t process = block(0x20), g = block(0xc0), camera = block(0xc0),
                 all = ((scene_at - scene + 63) & ~63u) + 256 + 4 * MOST;
  *(uint8_t *)RC32_H(process + RC_OFF(update_animate)) = 1;
  fill(camera + 0x80, 13, 0), wr(g + 0x24, camera);
  wr(g + RC_OFF(gatherer_list), scene_at + 256), wr(g + RC_OFF(gatherer_list) + 8, MOST);
  const uint32_t in[8] = {0, root, 0, 0, 0, 0, 0, 0}, in2[8] = {0, g, 0, 0, 0, 0, 0, 0};
  memcpy(was, RC32_H(scene), all);
  for (int s = 0; s < 2; s++) {
    memcpy(RC32_H(scene), was, all);
    mutation = 1, ncalls = 0;
    w32_native_scene.mode = s ? W32_BOTH : W32_GAMES_OWN;
    run(RC_FN(node_update), in, &process, 1, 1, KEPT, "a checked walk", no);
    run(RC_FN(scene_gather), in2, &root, 1, 1, KEPT, "a checked gathering", no);
    if (!s) memcpy(own, RC32_H(scene), all);
  }
  checks++;
  if (w32_native_scene.bad) differ("the game's check finds something", no), w32_native_scene.bad = 0;
  if (!same_floats(own, RC32_H(scene), (int)(all / 4))) differ("a checked walk's scene", no);
}
// --- the rest of the scene's functions (win32_scene2.c) ----------------------------------------------------------
enum { GATHERED, DRAW, SORTED, READY, OF_KIND, NAMED, FOUND, VISITED, COPIED, ENDED, STATE, PLANES, BONE, SKIN, SHAPES,
    NOW, TOLD, KEPT_OF, ENDS, BEGINS, OTHERS };
static const char *const other_name[OTHERS] = {"nodes told of a picture", "nodes drawn", "nodes drawn or kept",
                                               "a mesh's modifiers ended", "a property looked for", "what has a name",
                                               "a class looked for", "entries visited", "a state copied",
                                               "a state ended", "an object's state", "a camera's planes",
                                               "a bone's matrix", "a skin's bones", "shapes mixed",
                                               "a mesh drawn now", "an entry told", "a node kept",
                                               "modifiers by their steps", "modifiers begun"};
static uint32_t grown;  // a list that may have gone into a block of the game's own, 0: none
static uint32_t state_out;  // where the function has put a state, 0: it makes none
static uint64_t other_checks[OTHERS], other_calls[OTHERS];
// What the game's own allocator has given it, in the scene in its place: the address isn't the same twice
static void settle(void) {
  if (state_out) {  // a state of its own: into the scene, to be compared, and ended
    const uint32_t p = rd(state_out);
    if (p && p - scene >= SCENE) {
      memcpy(RC32_H(state_out + 16), RC32_H(p), 0x44), wr(state_out, 1);
      w32_native_scene.mode = W32_GAMES_OWN;
      rc32_call(C, RC_ADDR(state_end), &p, 1, 0, 0, 0);
    }
  }
  if (grown && rd(grown) - scene >= SCENE) {  // what is in it, and how long it is, for where it is
    const uint32_t at = rd(grown), used = rd(grown + 4) - at;
    if (used <= 0x40) memcpy(RC32_H(grown + 0x10), RC32_H(at), used);
    wr(grown + 8, rd(grown + 8) - at), wr(grown + 4, used), wr(grown, 1);
  }
}
typedef struct { rc_fn f; uint32_t in[8], a[4]; int n, pops; } one_call;
// One of them both ways on the scene as it stands: what it calls, answers (the bits of eax in `eax`) and leaves
static void other_both(int which, rc_fn f, const uint32_t in[8], const uint32_t *a, int n, int pops, uint32_t eax,
                       uint64_t no) {
  const uint32_t all = ((scene_at - scene + 63) & ~63u) + 256, seed = rnd();
  uint32_t r[2], held[2];  // held: how many of the engine's counted objects there are more, by its own count
  memcpy(was, RC32_H(scene), all);
  for (int s = 0; s < 2; s++) {
    if (s) memcpy(RC32_H(scene), was, all);
    mutation = seed, ncalls = 0, given = first_given, held[s] = rd(RC_ADDR(refobjects));
    w32_native_scene.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    r[s] = run(f, in, a, n, pops, KEPT, other_name[which], no) & eax;
    settle();
    held[s] = rd(RC_ADDR(refobjects)) - held[s];
    if (s) break;
    memcpy(own, RC32_H(scene), all);
    void *x = own_calls;
    own_calls = calls, calls = x, own_ncalls = ncalls;
  }
  checks++, other_checks[which]++, other_calls[which] += ncalls;
  if (r[0] != r[1]) {
    differ(other_name[which], no);
    if (fails < 10) fprintf(stderr, "  the answer is %x, native %x\n", r[0], r[1]);
  }
  if (held[0] != held[1]) {
    differ(other_name[which], no);
    if (fails < 10) fprintf(stderr, "  %d counted objects more, native %d\n", (int)held[0], (int)held[1]);
  }
  if (ncalls != own_ncalls || memcmp(calls, own_calls, ncalls * sizeof *calls)) {
    differ(other_name[which], no);
    if (fails < 10) fprintf(stderr, "  %u calls, native %u, or others\n", own_ncalls, ncalls);
  }
  if (!same_floats(own, RC32_H(scene), (int)(all / 4))) {
    differ(other_name[which], no);
    for (uint32_t k = 0; k < all && fails < 10; k += 4)
      if (memcmp(own + k, RC32_H(scene + k), 4)) {
        fprintf(stderr, "  at %x: %08x, native %08x\n", k, *(uint32_t *)(own + k), rd(scene + k));
        break;
      }
  }
  // the game's check on it: it has nothing to say, and leaves what the game's own does
  memcpy(RC32_H(scene), was, all);
  mutation = seed, ncalls = 0, given = first_given;
  w32_native_scene.mode = W32_BOTH;
  run(f, in, a, n, pops, KEPT, other_name[which], no);
  settle();
  if (w32_native_scene.bad) differ("the game's check finds something", no), w32_native_scene.bad = 0;
  if (!same_floats(own, RC32_H(scene), (int)(all / 4))) differ("the game's own with the check on", no);
}
void RC_FN(node_gathered)(rc_ctx *c);
void RC_FN(node_draw)(rc_ctx *c);
void RC_FN(node_draw_sorted)(rc_ctx *c);
void RC_FN(mesh_modifiers_ready)(rc_ctx *c);
void RC_FN(mesh_draw_now)(rc_ctx *c);
static void nodes_both(uint32_t root, uint64_t no) {
  const uint32_t list = 0x12345678, in[8] = {0, root, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  if (below(8)) *(uint8_t *)RC32_H(root + RC_OFF(object_flags)) &= 0xfe;
  other_both(GATHERED, RC_FN(node_gathered), in, &list, 1, 1, 0, no);
  other_both(DRAW, RC_FN(node_draw), in, 0, 0, 0, 0, no);
  other_both(SORTED, RC_FN(node_draw_sorted), in, &list, 1, 1, 0, no);
}
static void modifiers_both(uint64_t no) {
  const uint32_t which = block(16), in[8] = {0, 0, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  by_itself = 1;
  for (int k = 0, done = 0; k < 100 && done < 8; k++) {
    const uint32_t o = objects[below((uint32_t)nobjects)];
    if (rd(o) != vtable[MESH] && rd(o) != vtable[SCREEN]) continue;
    if (!*(uint8_t *)RC32_H(o + RC_OFF(mesh_modifiers_used))) continue;
    if (below(20)) *(uint8_t *)RC32_H(o + RC_OFF(mesh_modifiers_running)) |= (uint8_t)rnd();
    for (int s = 0; s < 2; s++)
      *(uint16_t *)RC32_H(which + 4 + 2 * (uint32_t)s) = (uint16_t[]){0x8000, 0x8000, 0x8010, 0x8020, 0x8030,
          0x1234}[below(6)];
    other_both(READY, RC_FN(mesh_modifiers_ready), in, (uint32_t[]){o, which}, 2, 2, 0, no);
    const uint32_t renderer = block(0x40);
    wr(renderer, vtable[RENDERER]), wr(o + RC_OFF(drawn_properties), rnd()), wr(o + RC_OFF(object_effects), rnd());
    by_itself = 2;  // (the steps asked for are on the stack)
    other_both(NOW, RC_FN(mesh_draw_now), (uint32_t[8]){0, o, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777},
               &renderer, 1, 1, 0, no);
    by_itself = 1, done++;
  }
  by_itself = 0;
}
// The update's two: what was begun in the last frame is ended, and the next begun, which whoever does the work is told
// of: a table of what waits for each pair of steps, each with a list that gets longer when it is handed on
void RC_FN(mesh_modifiers_end)(rc_ctx *c);
void RC_FN(mesh_modifiers_begin)(rc_ctx *c);
static uint32_t work_of(uint32_t rings) {
  const uint32_t tasks = block(0x20), all = block(4 * rings);
  wr(tasks + 0xc, rings), wr(tasks + 0x10, all);
  for (uint32_t k = below(12); k; k--) {
    const uint32_t entry = block(12), it = block(0x24), list = block(4 * 64);
    const uint32_t until = (uint32_t[]){0x8000, 0x8010, 0x8020, 0x8030}[below(4)];
    const uint32_t key = (below(2) ? 0x80100000u : 0x80200000u) + until;
    wr(entry, rd(all + 4 * (key % rings))), wr(entry + 4, key), wr(entry + 8, it), wr(all + 4 * (key % rings), entry);
    wr(it + 0x10, list), wr(it + 0x14, 64);
  }
  return tasks;
}
static void updates_both(uint64_t no) {
  const uint32_t process = block(0x20);
  for (int k = 0, done = 0; k < 100 && done < 8; k++) {
    const uint32_t o = objects[below((uint32_t)nobjects)];
    if (rd(o) != vtable[MESH] && rd(o) != vtable[SCREEN]) continue;
    if (!*(uint8_t *)RC32_H(o + RC_OFF(mesh_modifiers_used))) continue;
    const uint32_t in[8] = {process, 0, 0, 0x44444444, 0, 0x55555555, 0x66666666, o};
    if (below(8)) *(uint8_t *)RC32_H(o + 0x145) |= (uint8_t)rnd();
    by_itself = 3;
    other_both(ENDS, RC_FN(mesh_modifiers_end), in, 0, 0, 0, 0, no);
    by_itself = 0, begins = 1;
    *(uint8_t *)RC32_H(process + 0x11) = (uint8_t)(below(12) ? 1 + below(255) : 0);
    wr(process + 8, work_of(1 + below(7)));
    other_both(BEGINS, RC_FN(mesh_modifiers_begin), in, 0, 0, 0, 0, no);
    begins = 0, done++;
  }
}
void RC_FN(object_property)(rc_ctx *c);
void RC_FN(object_named_as)(rc_ctx *c);
void RC_FN(node_find)(rc_ctx *c);
void RC_FN(object_find)(rc_ctx *c);
void RC_FN(scene_entries_visit)(rc_ctx *c);
void RC_FN(state_copy)(rc_ctx *c);
void RC_FN(state_end)(rc_ctx *c);
void RC_FN(object_state)(rc_ctx *c);
#define ALL 0xffffffffu
static uint32_t extras(uint32_t o, uint32_t n, int far) {  // what hangs on it, in the order of the names; one of them
  const uint32_t list = block(4 * (n + 1));
  uint32_t name = far ? 0x10000000u : 1 + below(5), one = 0;
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t it = block(0x20);
    name += far ? 0x20000000u / n * 8 : below(8) ? 1 + below(9) : 0;  // (now and then two of a name; signs differ)
    wr(it + RC_OFF(extra_name), name), wr(list + 4 * k, it);
    if (!one || !below(n)) one = name;
  }
  wr(o + RC_OFF(object_extras), list), *(uint16_t *)RC32_H(o + RC_OFF(object_extras_used)) = (uint16_t)n;
  return one;
}
static uint32_t entries(uint32_t n, uint32_t more) {  // what holds a scene's entries
  const uint32_t o = block(0x130), used = block(4 * (n + 1));
  uint32_t list[2] = {block(4 * (n + 1)), block(4 * (more + 1))};
  for (uint32_t k = 0; k < n + more; k++) {
    const uint32_t entry = block(0x40), of = block(0x60);
    wr(entry + RC_OFF(scene_entry_of), of),
        *(uint8_t *)RC32_H(entry + RC_OFF(scene_entry_on)) = (uint8_t)(rnd() | !!below(3));
    wr(of + RC_OFF(scene_entry_number), rnd()), wr(of + RC_OFF(scene_entry_number) + 4, rnd());
    if (k < n) wr(list[0] + 4 * k, entry), wr(used + 4 * k, below(5) ? 1 + below(3) : 0);
    else wr(list[1] + 4 * (k - n), entry);
  }
  wr(o + RC_OFF(scene_entries_used), used);
  wr(o + RC_OFF(scene_entries), list[0]), wr(o + RC_OFF(scene_entries_end), list[0] + 4 * n);
  wr(o + RC_OFF(scene_entries_more), list[1]), wr(o + RC_OFF(scene_entries_more_end), list[1] + 4 * more);
  return o;
}
static uint32_t a_state(int full) {
  const uint32_t state = block(0x44);
  wr(state, RC_ADDR(state_vtable)), wr(state + 4, 1 + below(3));
  for (uint32_t k = 0; k < 15; k++) {
    const uint32_t p = block(0x60);
    if (!full && !below(6)) continue;
    wr(p, property_vtable[below(PROPERTIES)]), wr(p + 4, 1 + below(3)), wr(p + 0x3c, objects[0]);
    wr(state + RC_OFF(state_properties) + 4 * k, p);
  }
  return state;
}
static void questions_both(uint32_t root, uint64_t no) {
  const uint32_t name = block(16);
  for (int k = 0; k < 8; k++) {
    const uint32_t o = objects[below((uint32_t)nobjects)], kind = (uint32_t[]){0, 3, 8, 9, 11, 12, 5, 7}[below(8)];
    const uint32_t in[8] = {o, 0, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
    other_both(OF_KIND, RC_FN(object_property), in, &kind, 1, 1, ALL, no);
    const uint32_t one = extras(o, below(3) ? below(12) : 0, !below(4)), in2[8] = {o, name, 0, 0x44444444, 0,
        0x55555555, 0x66666666, 0x77777777};
    wr(name, below(3) ? one : below(6) ? one + 1 - 2 * below(2) : rnd());
    other_both(NAMED, RC_FN(object_named_as), in2, 0, 0, 0, ALL, no);
  }
  const uint32_t list = block(0x40), room = block(16 * (uint32_t)(2 * nobjects + 4));
  wr(list, vtable[LIST]);
  for (int k = 0; k < 3; k++) {
    const uint32_t class = (uint32_t[]){0, RC_ADDR(class_node), RC_ADDR(class_drawn), RC_ADDR(class_on_screen),
        RC_ADDR(class_faces_you), name}[below(6)];
    const uint32_t o = k ? objects[below((uint32_t)nobjects)] : root, in[8] = {0, o, 0, 0x44444444, 0, 0x55555555,
        0x66666666, 0x77777777};
    if (rd(o) == vtable[NODE2] || rd(o) == vtable[OWN]) continue;
    given = room;
    const int node = rd(o) != vtable[MESH] && rd(o) != vtable[SCREEN] && rd(o) != vtable[PLAIN];
    first_given = given;
    other_both(FOUND, node ? RC_FN(node_find) : RC_FN(object_find), in, (uint32_t[]){class, list}, 2, 2, 0, no);
    first_given = 0;
    memset(RC32_H(list + 4), 0, 16);
  }
}
static void entries_both(uint64_t no) {
  const uint32_t o = entries(below(3) ? below(20) : 0, below(3) ? below(12) : 0), visitor = block(0x40);
  wr(visitor, vtable[VISITOR]), wr(visitor + 8, o), visitor_ends = below(3) ? 0 : 1 + below(12);
  const uint32_t in[8] = {0, 0, 0, 0x44444444, 0, 0x55555555, 0x66666666, visitor};
  other_both(VISITED, RC_FN(scene_entries_visit), in, &o, 1, 1, 0xff, no);
}
static void states_both(uint64_t no) {
  const uint32_t from = a_state(0), to = block(0x60), out = block(0x80), last = a_state(0);
  fill(to, 17, 2);
  const uint32_t in[8] = {0, 0, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  const uint32_t in_copy[8] = {0, 0, 0, 0x44444444, 0, 0x55555555, 0x66666666, below(30) ? to : from};
  other_both(COPIED, RC_FN(state_copy), in_copy, &from, 1, 1, ALL, no);
  ending = last, put_back = rd(from + RC_OFF(state_properties) + 4 * below(15));
  other_both(ENDED, RC_FN(state_end), in, &last, 1, 1, 0, no);
  ending = 0;
  const uint32_t above = a_state(0);
  for (int k = 0; k < 4; k++) {
    const uint32_t o = objects[below((uint32_t)nobjects)];
    const int some = rd(o + RC_OFF(object_properties_count)) != 0, own_state = below(4) != 0;
    const uint32_t a[4] = {o, out, some && !own_state ? above : below(8) ? above : 0,
        (rnd() & 0xffffff00u) | (uint32_t)own_state};
    const uint32_t first = rd(o + RC_OFF(object_properties)), p = first ? rd(first + RC_OFF(list_item_value)) : 0;
    for (int j = 0; p && j < PROPERTIES; j++)  // (the state above has the object's own property already)
      if (rd(p) == property_vtable[j] && below(2))
        wr(above + RC_OFF(state_properties) + 4 * (uint32_t[]){0, 3, 8, 9, 11, 12, 5}[j], p);
    memset(RC32_H(out), 0, 0x80), state_out = out;
    other_both(STATE, RC_FN(object_state), in, a, 4, 4, ALL, no);
    state_out = 0;
  }
}
void RC_FN(frustum_planes)(rc_ctx *c);
void RC_FN(bone_matrix)(rc_ctx *c);
void RC_FN(skin_bones_set)(rc_ctx *c);
static void a_camera(uint32_t t, uint32_t f, int style) {
  fill(t, 13, style), fill(f, 6, style ? style : 1);
  *(uint8_t *)RC32_H(f + 24) = (uint8_t)(below(3) ? 0 : 1 + below(255));
  if (below(4)) return;
  for (uint32_t k = 0; k < 6; k++) wr(f + 4 * k, 0);  // two products that cancel, and a third that shows the order
  for (uint32_t k = 0; k < 3; k++) wr(t + 12 + 4 * k, rd(t + 4 * k) ^ 0x80000000u), wr(t + 24 + 4 * k,
      0x20000000u + 8 * below(99));
  wr(t + 40, rd(t + 36));
}
static void numbers_both(uint64_t no) {
  const uint32_t room = block(4 * 96), t = room + 64, f = room + 128;
  for (int k = 0; k < 8; k++) {
    const int style = (int)below(7);
    fill(room, 96, style), a_camera(t, f, style);
    const uint32_t out = room + (below(6) ? 192 : 4 * below(64));  // (over what it is made from, now and then)
    other_both(PLANES, RC_FN(frustum_planes), (uint32_t[8]){t, 0, 0, 0x44444444, 0, 0x55555555, out, f}, 0, 0, 0, 0,
        no);
    fill(room, 96, style);
    other_both(BONE, RC_FN(bone_matrix), (uint32_t[8]){0, out, f, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777},
               &t, 1, 0, 0, no);
  }
}
// What a mesh is drawn from: two parts, each with a count of its own; how many primitives that makes is the first one's
static void in_parts(uint32_t mesh) {
  const uint32_t lists = block(4), list = block(12), data = block(0x30), what = block(8), parts = block(4),
                 ranges = block(16);
  wr(mesh + 0x100, lists), wr(mesh + 0x108, 1), wr(mesh + 0x148, below(6)), wr(lists, list);
  wr(list, data), wr(list + 4, parts), wr(list + 8, what), wr(data + 0x18, ranges), wr(data + 0x2c, 1);
  wr(what, rd(0x1f04e38)), wr(parts, 1);  // (the first part is the second range)
  wr(ranges + 4, 1 + below(500)), wr(ranges + 12, 600 + below(500));
}
static one_call a_skin(uint32_t n, int style) {
  const uint32_t skin = block(0x320), mesh = block(0x150), stream = block(0x50), of = block(16),
      bones = block(4 * (n + 1));
  wr(skin + RC_OFF(skin_bones), bones), wr(skin + RC_OFF(skin_bones_used), n);
  if (below(2)) wr(skin + RC_OFF(skin_bone_sizes), block(4 * (n + 1)));
  *(uint8_t *)RC32_H(skin + RC_OFF(skin_moved)) = (uint8_t)(below(8) ? 1 + below(255) : 0);
  wr(mesh, vtable[MESH]), fill(mesh + RC_OFF(mesh_model_sphere), 4, style);
  wr(mesh + RC_OFF(mesh_bones), of), wr(of, stream);
  wr(stream, vtable[STREAM]), *(uint8_t *)RC32_H(stream + RC_OFF(stream_locked)) = (uint8_t)below(2);
  if (below(3)) in_parts(mesh);
  matrices = block(48 * (n + 1));
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t bone = block(0xf0);
    wr(bones + 4 * k, bone), fill(bone + RC_OFF(object_world), 13, style), fill(bone + RC_OFF(bone_sizes), 3, style);
    if (!below(4)) wr(bone + RC_OFF(object_world) + 48, below(2) ? 0 : 0x3f800000);
  }
  return (one_call){RC_FN(skin_bones_set), {0, 0, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777},
                    {skin, mesh, (rnd() & 0xffffff00u) | (below(4) ? 1 + below(255) : 0)}, 3, 3};
}
static void skins_both(uint64_t no) {
  for (int j = 0; j < 3; j++) {
    const one_call k = a_skin(below(4) ? 1 + below(30) : below(2), (int)below(7));
    other_both(SKIN, k.f, k.in, k.a, k.n, k.pops, 0, no);
  }
}
void RC_FN(shapes_mix)(rc_ctx *c);
static one_call shapes(uint32_t n, uint32_t points, int style, int over) {
  const uint32_t work = block(0x10), streams = block(16 * (n + 3)), number = block(8), weights = block(4 * (n + 1));
  const uint32_t written = below(2) ? n + 2 : 0;  // (the stream that is written: a last one, or the weights' own entry)
  uint32_t last = 0;
  fill(weights, (int)n, style);
  *(uint16_t *)RC32_H(number + 2) = (uint16_t)n;
  for (uint32_t k = 0; k < n + 3; k++) {
    const uint32_t s = streams + 16 * k, step = 12 + 4 * below(4), off = 4 * below(8);
    uint32_t at = k == 0 ? weights : k == 1 ? number : block(step * (points + 1));
    if (k > 1) fill(at, (int)(step * points / 4), style);
    if (k == n + 2 && over && last) at = last + 4 * below(8);  // (over the last of the shapes)
    if (k > 1) last = at;
    wr(s, off), wr(s + 4, at - off), wr(s + 12, step);
  }
  wr(work + RC_OFF(work_streams), streams), wr(work + RC_OFF(work_count), points);
  *(uint16_t *)RC32_H(work + RC_OFF(work_written)) = (uint16_t)(points * 28 < 4 * n ? written : n + 2);
  return (one_call){RC_FN(shapes_mix), {0, work, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777}, {0}, 0, 0};
}
static void shapes_both(uint64_t no) {
  for (int j = 0; j < 3; j++) {
    const uint32_t n = below(8) ? below(12) : below(4) ? 0 : 125 + below(4);  // (128: all the game has room for)
    const one_call k = shapes(n, below(3) ? below(40) : below(3), (int)below(7), !below(4));
    other_both(SHAPES, k.f, k.in, k.a, k.n, k.pops, 0, no);
  }
}
void RC_FN(scene_entry_new)(rc_ctx *c);
void RC_FN(scene_node_new)(rc_ctx *c);
// A tree of n numbers; the values are records. Their high halves are the same for four of them, or their low halves for
// all (`alike`): both count, and without a sign
static int alike;
static void number_of(uint32_t k, uint32_t base, uint32_t number[2]) {
  number[0] = alike ? 7 : k * 0x40000001u + 1, number[1] = base + (alike ? 2 * k : k / 4);
}
static uint32_t branch(uint32_t from, uint32_t n, uint32_t base) {
  if (!n) return 0;
  const uint32_t at = block(0x20), half = n / 2, k = from + half, record = block(0x40);
  uint32_t number[2];
  number_of(k, base, number);
  wr(at + RC_OFF(tree_number), number[0]), wr(at + RC_OFF(tree_number) + 4, number[1]);
  wr(at + RC_OFF(tree_value), below(20) ? record : 0);
  wr(at + RC_OFF(tree_less), branch(from, half, base)), wr(at + RC_OFF(tree_more), branch(k + 1, n - half - 1, base));
  return at;
}
static void number_in(uint32_t n, uint32_t base, uint32_t number[2]) {  // one of them, or one that isn't there
  number_of(below(n + 1), base, number);
  if (!below(6)) number[0] += 1 - 2 * below(2);
  if (!below(alike ? 3 : 12)) number[1]++;
}
static void news_both(uint64_t no) {
  const uint32_t s = block(0x140), visitor = block(0x40), things = block(0x40), first = block(0x10),
                 room = 1 + below(4);
  const uint32_t in_told[8] = {0, visitor, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  const uint32_t in_kept[8] = {0, s, 0, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  const uint32_t n = below(24), base = (uint32_t[]){0, 0x7ffffffe, 0xffffffb0u}[below(3)];
  alike = !below(3);
  wr(s, vtable[THE_SCENE]), wr(visitor + RC_OFF(entry_visitor_scene), s);
  wr(s + RC_OFF(scene_numbers_known) + RC_OFF(tree_root), branch(0, n, base));
  wr(s + RC_OFF(scene_records) + RC_OFF(tree_root), branch(0, n, base));
  const uint32_t list = block(4 * room + 4), used = below(room);
  for (int k = 0; k < 6; k++) {
    uint32_t number[2];
    const uint32_t o = objects[below((uint32_t)nobjects)];
    wr(o + 4, 1 + below(3));
    number_in(n, base, number);
    wr(first, below(8) ? o : 0), wr(things, first), wr(things + 4, first + below(6));
    other_both(TOLD, RC_FN(scene_entry_new), in_told, (uint32_t[]){number[0], number[1], things}, 3, 3, 0xff, no);
    // (every float the same, or one of them not; and now and then a list that has no room yet)
    wr(s + RC_OFF(scene_changed_list), list), wr(s + RC_OFF(scene_changed_list) + 4, below(9) ? list + 4 * used : 0);
    wr(s + RC_OFF(scene_changed_list) + 8, list + 4 * room);
    if (!below(4)) memset(RC32_H(s + RC_OFF(scene_changed_list)), 0, 12), grown = s + RC_OFF(scene_changed_list);
    for (uint32_t at = rd(s + RC_OFF(scene_records) + RC_OFF(tree_root)); at;) {
      const uint64_t want = (uint64_t)number[1] << 32 | number[0],
          is = (uint64_t)rd(at + RC_OFF(tree_number) + 4) << 32 | rd(at + RC_OFF(tree_number));
      const uint32_t record = rd(at + RC_OFF(tree_value));
      if (is == want && record) {
        fill(o + RC_OFF(object_sphere), 4, (int)below(7));
        const uint32_t sphere = o + RC_OFF(object_sphere), odd = below(6);
        for (uint32_t j = 0; j < 4; j++) wr(record + (uint32_t[]){0, 4, 8, 0x10}[j],
            rd(sphere + 4 * j) ^ (j == odd ? 1u << below(32) : 0));
        const uint32_t before = objects[below((uint32_t)nobjects)];
        wr(record + RC_OFF(record_node), below(3) ? before : below(2) ? o : 0);
      }
      at = is == want ? 0 : rd(at + (is < want ? RC_OFF(tree_more) : RC_OFF(tree_less)));
    }
    wr(o + 4, 1 + below(3));
    other_both(KEPT_OF, RC_FN(scene_node_new), in_kept, (uint32_t[]){o, number[0], number[1]}, 3, 3, 0, no);
    grown = 0;
  }
}
// How long one of them takes, with other things in the caches: `each` calls, one after another
static uint8_t *elsewhere;
static void other_time(const char *name, const one_call *k, int each, int cold) {
  double best[2] = {1e9, 1e9};
  for (int pass = 0; pass < 40; pass++) {
    const int s = pass & 1;
    w32_native_scene.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    if (cold) for (size_t i = 0; i < 32u << 20; i += 64) elsewhere[i]++;
    const double t = now();
    for (int j = 0; j < each; j++) {
      ncalls = 0;
      if (k[j].f == RC_FN(skin_bones_set)) *(uint8_t *)RC32_H(k[j].a[0] + RC_OFF(skin_moved)) = 1;
      run(k[j].f, k[j].in, k[j].a, k[j].n, k[j].pops, 0, "a timed call", 0);
    }
    const double d = (now() - t) / each;
    if (d < best[s]) best[s] = d;
  }
  printf("  %-24s %s: the game's %.0f ns, native %.0f ns\n", name, cold ? "cold" : "warm", best[0] * 1e9,
      best[1] * 1e9);
}
static uint32_t new_scene(int depth, int kids, int style, int least, int most) {
  uint32_t root;
  style_of_scene = style;
  do {
    memset(shared, 0, sizeof shared), memset(place_at, 0, sizeof place_at);
    scene_at = scene, nobjects = 0;
    root = object(0, depth, kids);
  } while (nobjects < least || nobjects > most);
  return root;
}

// How long a walk takes of a scene as big as a song's, its blocks all over the heap: the game's own, and the native one
// with nothing fetched ahead and with the trail
static void timed(int anywhere) {
  all_over = anywhere, still = 1;
  const uint32_t root = new_scene(7, 6, 0, 1500, 4000);
  for (int k = 0; k < nobjects; k++) *(uint16_t *)RC32_H(objects[k] + RC_OFF(object_flags)) &= 0xfdff;
  const uint32_t process = block(0x20);
  *(uint8_t *)RC32_H(process + RC_OFF(update_animate)) = 1;
  const uint32_t in[8] = {0, root, 0, 0, 0, 0, 0, 0};
  const size_t elsewhere = 32u << 20;
  uint8_t *far = calloc(1, elsewhere);
  static const struct {
    int mode, ahead;
    const char *name;
  } way[] = {{W32_GAMES_OWN, 0, "the game's own"},
             {W32_NATIVE, 0, "native, nothing ahead"},
             {W32_NATIVE, 8, "native, 8 ahead"},
             {W32_NATIVE, 16, "16"},
             {W32_NATIVE, 24, "24"},
             {W32_NATIVE, 32, "32"},
             {W32_NATIVE, 48, "48"},
             {W32_NATIVE, 64, "64"}};
  const uint32_t ahead = w32_trail_ahead;
  printf("a scene of %d objects, %s; ns an object:", nobjects, anywhere ? "all over the heap" : "in a row");
  for (size_t w = 0; w < sizeof way / sizeof *way; w++) {
    w32_native_scene.mode = way[w].mode, w32_trail_ahead = (uint32_t)way[w].ahead;
    double best = 1e9;
    for (int k = 0; k < 40; k++) {
      for (size_t i = 0; i < elsewhere; i += 64)
        far[i]++;  // (the caches have something else in them, as after the rest of a frame)
      const double t = now();
      ncalls = 0;
      run(RC_FN(node_update), in, &process, 1, 1, KEPT, "a timed walk", 0);
      const double d = now() - t;
      if (k > 2 && d < best) best = d;
    }
    printf(" %s %.0f%s", way[w].name, best * 1e9 / nobjects, w + 1 < sizeof way / sizeof *way ? "," : "\n");
  }
  w32_trail_ahead = ahead, still = 0, all_over = 0;
  free(far);
}

static void others_timed(void) {
  static one_call k[4 * MOST];
  elsewhere = calloc(1, 32u << 20), still = 1, all_over = 1;
  const uint32_t root = new_scene(7, 6, 0, 1500, 4000), which = block(16);
  for (int j = 0; j < nobjects; j++) *(uint16_t *)RC32_H(objects[j] + RC_OFF(object_flags)) &= 0xfdfe;
  printf("a scene of %d objects, all over the heap; a call:\n", nobjects);
  k[0] = (one_call){RC_FN(node_gathered), {0, root}, {0}, 1, 1};
  k[1] = (one_call){RC_FN(node_draw), {0, root}, {0}, 0, 0};
  k[2] = (one_call){RC_FN(node_draw_sorted), {0, root}, {0}, 1, 1};
  for (int cold = 0; cold < 2; cold++)
    for (int j = 0; j < 3; j++) other_time(other_name[j], k + j, 1, cold);
  int n = 0;
  *(uint16_t *)RC32_H(which + 4) = 0x8000, *(uint16_t *)RC32_H(which + 6) = 0x8030;
  for (int j = 0; j < nobjects; j++)
    if ((rd(objects[j]) == vtable[MESH] || rd(objects[j]) == vtable[SCREEN]) &&
        *(uint8_t *)RC32_H(objects[j] + RC_OFF(mesh_modifiers_used)))
      k[n++] = (one_call){RC_FN(mesh_modifiers_ready), {0}, {objects[j], which}, 2, 2};
  for (int cold = 0; cold < 2; cold++) other_time(other_name[READY], k, n, cold);
  n = 0;
  const uint32_t process = block(0x20);
  *(uint8_t *)RC32_H(process + 0x11) = 1, wr(process + 8, work_of(7));
  for (int j = 0; j < nobjects; j++)
    if ((rd(objects[j]) == vtable[MESH] || rd(objects[j]) == vtable[SCREEN]) &&
        *(uint8_t *)RC32_H(objects[j] + RC_OFF(mesh_modifiers_used)))
      k[n] = (one_call){RC_FN(mesh_modifiers_end), {[EDI] = objects[j]}, {0}, 0, 0},
      k[MOST + n++] = (one_call){RC_FN(mesh_modifiers_begin), {[EAX] = process, [EDI] = objects[j]}, {0}, 0, 0};
  for (int cold = 0; cold < 2; cold++) other_time(other_name[ENDS], k, n, cold);
  for (int cold = 0; cold < 2; cold++) other_time(other_name[BEGINS], k + MOST, n, cold);
  n = 0;
  for (int j = 0; j < nobjects; j++) k[n++] = (one_call){RC_FN(object_property), {objects[j]}, {7}, 1, 1};
  for (int cold = 0; cold < 2; cold++) other_time(other_name[OF_KIND], k, n, cold);
  for (int j = 0; j < nobjects; j++) {
    const uint32_t name = block(16);
    wr(name, extras(objects[j], 1 + below(12), 0));
    k[j] = (one_call){RC_FN(object_named_as), {objects[j], name}, {0}, 0, 0};
  }
  for (int cold = 0; cold < 2; cold++) other_time(other_name[NAMED], k, n, cold);
  const uint32_t list = block(0x40);
  wr(list, vtable[LIST]);
  k[0] = (one_call){RC_FN(node_find), {0, root}, {RC_ADDR(class_faces_you), list}, 2, 2};
  given = block(16), same_given = 1;
  for (int cold = 0; cold < 2; cold++) other_time(other_name[FOUND], k, 1, cold);
  const uint32_t visitor = block(0x40);
  wr(visitor, vtable[VISITOR]), visitor_ends = 0;
  k[0] = (one_call){RC_FN(scene_entries_visit), {0, 0, 0, 0, 0, 0, 0, visitor}, {entries(400, 100)}, 1, 1};
  for (int cold = 0; cold < 2; cold++) other_time(other_name[VISITED], k, 1, cold);
  for (n = 0; n < 200; n++)
    k[n] = (one_call){RC_FN(state_copy), {0, 0, 0, 0, 0, 0, 0, block(0x50)}, {a_state(1)}, 1, 1};
  for (int cold = 0; cold < 2; cold++) other_time(other_name[COPIED], k, n, cold);
  for (int j = 0; j < 200; j++) {  // copied and ended again, one after the other
    const uint32_t to = block(0x50);
    k[2 * j] = (one_call){RC_FN(state_copy), {0, 0, 0, 0, 0, 0, 0, to}, {a_state(1)}, 1, 1};
    k[2 * j + 1] = (one_call){RC_FN(state_end), {0}, {to}, 1, 1};
  }
  for (int cold = 0; cold < 2; cold++) other_time("a state copied, ended", k, 400, cold);
  for (n = 0; n < 200; n++) {
    const uint32_t o = objects[below((uint32_t)nobjects)];
    k[n] = (one_call){RC_FN(object_state), {0}, {o, block(16), a_state(1), 1}, 4, 4};
  }
  for (int cold = 0; cold < 2; cold++) other_time(other_name[STATE], k, n, cold);
  // (numbers that are known, and nodes that stand where they stood, as in most frames)
  const uint32_t s = block(0x140), told = block(0x40);
  alike = 0;
  wr(s, vtable[THE_SCENE]), wr(told + RC_OFF(entry_visitor_scene), s);
  wr(s + RC_OFF(scene_numbers_known) + RC_OFF(tree_root), branch(0, 200, 0));
  for (n = 0; n < 200; n++) {
    uint32_t number[2];
    number_of(below(200), 0, number);
    k[n] = (one_call){RC_FN(scene_entry_new), {0, told}, {number[0], number[1], told}, 3, 3};
  }
  for (int cold = 0; cold < 2; cold++) other_time(other_name[TOLD], k, n, cold);
  wr(s + RC_OFF(scene_records) + RC_OFF(tree_root), branch(0, 200, 0));
  for (n = 0; n < 200; n++) {
    const uint32_t o = objects[below((uint32_t)nobjects)];
    uint32_t number[2], at = rd(s + RC_OFF(scene_records) + RC_OFF(tree_root));
    number_of((uint32_t)n, 0, number);
    const uint64_t want = (uint64_t)number[1] << 32 | number[0];
    for (uint64_t is; (is = (uint64_t)rd(at + RC_OFF(tree_number) + 4) << 32 | rd(at + RC_OFF(tree_number))) != want;)
      at = rd(at + (is < want ? RC_OFF(tree_more) : RC_OFF(tree_less)));
    const uint32_t record = rd(at + RC_OFF(tree_value)), sphere = o + RC_OFF(object_sphere);
    if (record) memcpy(RC32_H(record), RC32_H(sphere), 12), wr(record + 0x10, rd(sphere + 12));
    wr(o + 4, 1u << 30);  // (each call lets go of it once)
    k[n] = (one_call){RC_FN(scene_node_new), {0, s}, {o, number[0], number[1]}, 3, 3};
  }
  for (int cold = 0; cold < 2; cold++) other_time(other_name[KEPT_OF], k, n, cold);
  const uint32_t renderer = block(0x40);
  wr(renderer, vtable[RENDERER]);
  n = 0;
  for (int j = 0; j < nobjects; j++)
    if (rd(objects[j]) == vtable[MESH] || rd(objects[j]) == vtable[SCREEN])
      k[n++] = (one_call){RC_FN(mesh_draw_now), {0, objects[j]}, {renderer}, 1, 1};
  for (int cold = 0; cold < 2; cold++) other_time(other_name[NOW], k, n, cold);
  const uint32_t room = block(4 * 96);
  a_camera(room, room + 64, 0), *(uint8_t *)RC32_H(room + 88) = 0;
  for (n = 0; n < 200; n++) {
    k[n] = (one_call){RC_FN(frustum_planes), {room, 0, 0, 0, 0, 0, room + 128, room + 64}, {0}, 0, 0};
    k[200 + n] = (one_call){RC_FN(bone_matrix), {0, room + 128, room + 64}, {room}, 1, 0};
  }
  other_time(other_name[PLANES], k, 200, 0), other_time(other_name[BONE], k + 200, 200, 0);
  k[0] = a_skin(40, 0), k[0].a[2] = 1;
  for (int cold = 0; cold < 2; cold++) other_time(other_name[SKIN], k, 1, cold);
  k[0] = shapes(6, 200, 0, 0);
  for (int cold = 0; cold < 2; cold++) other_time(other_name[SHAPES], k, 1, cold);
  still = 0, all_over = 0;
}

void compare_all(int rounds) {
  w32_trail_start();
  const int each = getenv("SCENE_SUMS") ? atoi(getenv("SCENE_SUMS")) : 1000;
  for (int k = 0; k < rounds; k++)
    for (int j = 0; j < each; j++) sums((uint64_t)k * 1000 + (uint64_t)j);
  for (int k = 0; k < SUMS; k++)
    printf("%-22s %d; of the results' floats %llu no number; %s\n", sum_name[k], rounds * each,
           (unsigned long long)nans[k], sum_time(k));
  scene = rc32_alloc(SCENE + 4096), was = malloc(SCENE + 4096), own = malloc(SCENE + 4096);
  calls = calloc(CALLS, sizeof *calls), own_calls = calloc(CALLS, sizeof *calls);
  if (!scene || !was || !own || !calls || !own_calls) fprintf(stderr, "no memory\n"), exit(2);
  vtables();
  for (int k = 0; k < rounds && fails < 40; k++) {
    const uint32_t root = new_scene(1 + (int)below(5), 1 + (int)below(7), (int)below(7), 2, MOST);
    still = !below(4);
    const int again = 1 + (int)below(3);  // the same scene walked again, as it is each frame: the trail is known then
    for (int j = 0; j < again; j++) walk_both(root, (uint64_t)k), gather_both(root, (uint64_t)k);
    if (still) check_mode(root, (uint64_t)k);
    nodes_both(root, (uint64_t)k), modifiers_both((uint64_t)k), updates_both((uint64_t)k);
    questions_both(root, (uint64_t)k), entries_both((uint64_t)k), states_both((uint64_t)k);
    numbers_both((uint64_t)k), skins_both((uint64_t)k), shapes_both((uint64_t)k), news_both((uint64_t)k);
  }
  still = 0;
  printf("walks                  %d scenes, %llu objects, %llu meshes gathered\n", rounds, (unsigned long long)visited,
         (unsigned long long)gathered);
  for (int k = 0; k < OTHERS; k++)
    printf("%-26s %llu checks, %llu calls made\n", other_name[k], (unsigned long long)other_checks[k],
           (unsigned long long)other_calls[k]);
  if (!getenv("SCENE_NO_TIMES")) timed(0), timed(1), others_timed();
}
