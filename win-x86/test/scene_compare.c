// Learn & Play's scene, native (win-x86/shims/win32_scene.c), held to the game's own code, translated, in one process:
// every function of it called twice with the same memory, switched to the game's own and to the native one, and what
// each answers, writes and calls compared. engine_compare.h has how it is started; ROUNDS are made-up scenes, and a
// thousand sums of each kind for each. SCENE_NO_TIMES=1 leaves out the times of a scene as big as a song's.
//
// The sums get numbers of every kind (a turn's, any bits at all, the edges: zeros, the smallest, the largest, infinite,
// none), and results that lie over their inputs. The walk gets made-up scenes: nodes, meshes, objects and classes of
// this test's own, with what animates them and their properties, and this test's functions in the place of the game's
// methods, which write down each call with what the object looked like, and change the scene while it is being walked:
// they move objects, take children and list entries away, and put others in. All of the scene's memory is compared
// after each walk.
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
static uint64_t m_begin(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(7, self, 0);
  return 0;
}  // (nothing begun: no job to hand out)
static uint64_t m_end(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(8, self, 0);
  return dice(2);
}
static uint64_t m_gathered(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(10, self, a[0]);
  if (!still && !dice(20))
    *(uint16_t *)RC32_H(objects[dice((uint32_t)nobjects)] + RC_OFF(object_flags)) ^= (uint16_t[]){1, 0x400}[dice(2)];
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

enum { NODE, NODE2, FACING, ANSWERING, MESH, SCREEN, PLAIN, OWN, PROPERTY, CONTROLLER, COLLISION, MODIFIER, CLASSES };
static uint32_t vtable[CLASSES];
static void vtables(void) {
  uint32_t none = w32_hostfn_new("none", W32_THISCALL, 0, m_none, 0);
  for (int k = 0; k < CLASSES; k++) {
    vtable[k] = w32_galloc(4 * 64);
    for (uint32_t s = 0; s < 64; s++) wr(vtable[k] + 4 * s, none);
  }
#define PUT(k, slot, v) wr(vtable[k] + 4 * (slot), (v))
#define CELL(name, words) w32_hostfn_new(#name, W32_THISCALL, words, name, 0)
  const uint32_t own_place = CELL(m_place, 0), own_sphere = CELL(m_sphere, 0);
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
    PUT(k, RC_SLOT(object_gathered), CELL(m_gathered, 1));
    PUT(k, 0x50 / 4, CELL(m_turned, 0));  // (a facing node turned to the camera)
  }
  PUT(PROPERTY, RC_SLOT(property_animate), CELL(m_property, 1));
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
  uint32_t first = 0;
  for (uint32_t k = below(node ? 2 : 9); k--;) {  // its properties
    const uint32_t at = block(12);
    uint32_t p = 0;
    if (below(12)) {
      const uint32_t s = below(40);
      if (s < 16 && shared[s]) p = shared[s];
      else {
        p = block(0x60);
        wr(p, vtable[PROPERTY]), wr(p + 0x3c, o);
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
        for (uint32_t s = 0; s < 4; s++)
          *(uint16_t *)RC32_H(steps + 2 * s) = (uint16_t[]){0x8010, 0x8020, 0x8030, 0x1234}[below(4)];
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

void compare_all(int rounds) {
  w32_trail_start();
  for (int k = 0; k < rounds; k++)
    for (int j = 0; j < 1000; j++) sums((uint64_t)k * 1000 + (uint64_t)j);
  for (int k = 0; k < SUMS; k++)
    printf("%-22s %d; of the results' floats %llu no number; %s\n", sum_name[k], rounds * 1000,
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
  }
  still = 0;
  printf("walks                  %d scenes, %llu objects, %llu meshes gathered\n", rounds, (unsigned long long)visited,
         (unsigned long long)gathered);
  if (!getenv("SCENE_NO_TIMES")) timed(0), timed(1);
}
