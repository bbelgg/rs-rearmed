// The Mac game's walks through its scene, native (overrides/src/scene_glue.c), held to the game's own machine code on
// made-up scenes: busy_test.h says how, on x86-64 and on arm64.
//
// A scene is made twice from the same numbers, at the same place: once for the game's function, once for the native
// one. Its classes answer with functions of the game's (their class, a property's kind), as in the game, or with the
// test's. What steps, collides and changes a mesh is the test's own: it writes down who was called, in what order and
// with what, and changes the scene here and there, as an animation does. An answer is that account and every object's
// floats.
//
// x86-64's alone, as arm64's test has no code of the game's to go on in: a node that turns to the camera, a list with
// no room left, and the modifiers' work handed on.
#include "busy_test.h"

#define G(p) ((uint64_t)(uintptr_t)(p))
#define AT(T, p, name) (*(T *)((char *)(p) + RC_OFF(name)))
#define FLOATS(p, name) ((float *)((char *)(p) + RC_OFF(name)))

#define NATIVE(name) void RC_FN(name)(rc_ctx *c)
NATIVE(object_animate); NATIVE(object_property); NATIVE(object_place); NATIVE(object_update); NATIVE(node_update);
NATIVE(node_gathered); NATIVE(node_drawn); NATIVE(sphere_with); NATIVE(scene_gather); NATIVE(mesh_update);
NATIVE(mesh_sphere); NATIVE(mesh_modifiers_step); NATIVE(mesh_modifiers_end); NATIVE(mesh_modifiers_begin);

// Functions of the game's that say a class's record (which has its parent's), or a property's kind
#define EMPTY RC_A(0x100e3d1a0ull)  // slot 33 of many classes: it returns
enum { AV_OBJECT, LIGHT, NODE, SORTED, FACES, RENDER, MESH, SCREEN, CLASSES };
static const struct { uint64_t says, record; int parent; } classes[CLASSES] = {
    [AV_OBJECT] = {0x100e3d190, 0x10191b370, -1},   [LIGHT] = {0x100e6ec50, 0x10191b718, AV_OBJECT},
    [NODE] = {0x100e8a240, 0x10191bb10, AV_OBJECT}, [SORTED] = {0x100ecf440, 0x10191dcf0, NODE},
    [FACES] = {0x100e400f0, 0x10191b3b8, NODE},     [RENDER] = {0x100eaa8f0, 0x10191d410, AV_OBJECT},
    [MESH] = {0x100f24040, 0x10191e618, RENDER},    [SCREEN] = {0x100f29c40, 0x10191e660, MESH},
};
static const struct { uint64_t says; uint32_t kind; } kinds[] = {
    {0x100e3a7e0, 0}, {0x100e63aa0, 1}, {0x100e68770, 2}, {0x100e85060, 3},
    {0x100e68910, 4}, {0x100eb17a0, 5}, {0x100ed29f0, 6}, {0x101062bc0, 104}};
#define COUNT(a) (sizeof(a) / sizeof *(a))

// --- numbers --------------------------------------------------------------------------------------------------------
static uint64_t odd_one = 400;  // one float of so many is an odd one
static float some(void) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0x7f800001, 0xffa00003, 0, 0x80000000,
                                 1, 0x80012345, 0x7f7fffff, 0x7fd55555};
  if (!busy_rnd(odd_one) && !busy_timing) return rc_f32(odd[busy_rnd(COUNT(odd))]);
  const float x = (float)busy_rnd(1 << 24) / (1 << 23) - 1;
  return busy_rnd(4) ? x : x * 300;
}
static void many(float *p, int n) {
  for (int k = 0; k < n; k++) p[k] = some();
}

// --- a scene --------------------------------------------------------------------------------------------------------
enum { OBJECTS = 40, PLACES = 64, PARTS = 5 };
typedef struct { uint64_t next, unused, value; } entry;
typedef struct { uint64_t vtable; char rest[0x58]; } part;  // a property, a controller, a modifier
typedef struct { uint32_t unused; uint16_t at, until; uint64_t process; } step;
static struct scene {
  _Alignas(16) char o[OBJECTS][0x200];
  uint64_t children[OBJECTS][PLACES], list[OBJECTS + 1], table[OBJECTS * (1 + 3 * PARTS) + 64][44];
  part property[OBJECTS][PARTS], controller[OBJECTS][2 * PARTS], modifier[OBJECTS][PARTS], follower[OBJECTS];
  entry entries[OBJECTS][PARTS];
  uint16_t steps[OBJECTS][PARTS][2][4];
  char gatherer[0x140], process[0x40], camera[0x200], view[0x40];
  step asked;
  uint64_t bucket[1];
  struct { char head[0x18]; uint32_t buckets, unused; uint64_t table; } tasks;
  struct { uint64_t next; uint32_t key, unused; uint64_t work; } waiting[6];
  struct { char head[0x18]; uint32_t in, out; uint64_t places; uint32_t room, used, how; uint16_t most; } work[6];
  uint64_t handed[6][8];
} s;
static int objects, tables, alone;  // alone: x86-64's alone
static int still;  // nothing changes on the way: RS_NATIVE_SCENE=check works out beforehand what will be listed
static struct { int class, parent, children; } of[OBJECTS];

static uint32_t told[1 << 14], tolds;
static uint64_t turn;  // what the test's own functions change goes by
static void tell(uint32_t x) {
  if (tolds < COUNT(told)) told[tolds++] = x;
}
static uint32_t which(uint64_t p) { return p - G(&s) < sizeof s ? (uint32_t)(p - G(&s)) : 0xffffffffu; }
static void called(uint32_t what, const void *self) { tell(what), tell(which(G(self))); }
static uint64_t turned(uint64_t n) {
  turn = turn * 6364136223846793005ull + 1442695040888963407ull;
  return (turn >> 33) % n;
}
static int is_node(int i) { return of[i].class == NODE || of[i].class == SORTED || of[i].class == FACES; }
static int is_mesh(int i) { return of[i].class == MESH || of[i].class == SCREEN; }
static void change(void) {
  static const uint16_t flags[] = {1, 0x200, 0x400};
  const int i = (int)turned((uint64_t)objects);
  const uint64_t what = turned(24), n = turned(1000);
  if (still) return;
  char *o = s.o[i];
  switch (what) {
    case 0: case 1: case 2: case 3: FLOATS(o, object_local)[n % 13] = (float)n / 100; break;
    case 4: AT(uint16_t, o, object_flags) ^= flags[turned(3)]; break;
    case 5: if (is_node(i)) s.children[i][turned(PLACES)] = 0; break;
    case 6: if (is_node(i) && AT(uint16_t, o, node_children_used)) AT(uint16_t, o, node_children_used)--; break;
    case 7: AT(uint64_t, o, object_controllers) = 0; break;
    case 8: if (is_mesh(i) && AT(uint8_t, o, mesh_modifiers_used)) AT(uint8_t, o, mesh_modifiers_used)--; break;
    case 9: if (is_mesh(i)) AT(uint8_t, o, mesh_modifiers_on) ^= (uint8_t)(1 << turned(8)); break;
    case 10: FLOATS(o, object_sphere)[3] = 0; break;
    case 11: s.entries[i][turned(PARTS)].next = 0; break;
    case 12: AT(uint64_t, &s.controller[i][turned(2 * PARTS)], controller_next) = 0; break;
    case 13: s.steps[i][n % PARTS][n / PARTS % 2][n / PARTS / 2 % 4] = 0x8020; break;
    default: break;
  }
}

// The test's own methods
static void stray(void *self) { called(0xbad, self); }
static void its_update(void *o, void *process) { called(1, o), tell(which(G(process))), change(); }
static void its_place(void *o) { called(2, o), change(); }
static void its_sphere(void *o) { called(3, o), change(); }
static void its_gathered(void *o, void *view) { called(4, o), tell(which(G(view))), change(); }
static void its_drawn(void *o) { called(5, o), change(); }
static void its_turned(void *o) { called(6, o), change(); }
static void its_follow(void *k) { called(7, k), change(); }
static void its_animate(void *p, float time) { called(8, p), tell(rc_u32f(time)), change(); }
static void its_step(void *k, float time) { called(9, k), tell(rc_u32f(time)), change(); }
static uint64_t its_submit(void *m, void *mesh, step *a, void *tasks) {
  called(10, m), tell(which(G(mesh))), tell(a->at), tell(a->until), tell(which(a->process)), tell(which(G(tasks)));
  change();
  if (!alone) return 0xabcd00;  // (its answer is a byte)
  if (!turned(6)) a->until = 0x1234;
  return 0xabcd00 | turned(2) * 0x81;
}
static void its_complete(void *m, void *mesh, const step *a) {
  called(11, m), tell(which(G(mesh))), tell(a->at), tell(a->until), change();
  if (!still && !turned(5) && AT(uint8_t, mesh, mesh_modifiers_used)) AT(uint8_t, mesh, mesh_modifiers_used)--;
}
static uint64_t its_kind(const part *p) { return 0x500000000ull | (uint8_t)p->rest[0x40]; }
static uint64_t its_class(const char *o) { return RC_A(classes[of[(o - s.o[0]) / 0x200].class].record); }

static uint64_t *methods(void *self) {
  uint64_t *t = s.table[tables++];
  for (int k = 0; k < 44; k++) t[k] = G(stray);
  *(uint64_t *)self = G(t);
  return t;
}
static uint64_t either(uint64_t mostly, void *own) { return busy_rnd(6) ? mostly : G(own); }

static void make_object(int i) {
  char *o = s.o[i];
  uint64_t *t = methods(o);
  const int node = is_node(i), mesh = is_mesh(i);
  t[RC_SLOT(object_class)] = either(RC_A(classes[of[i].class].says), its_class);
  t[RC_SLOT(object_update)] =
      either(node ? RC_GA(node_update) : mesh ? RC_GA(mesh_update) : RC_GA(object_update), its_update);
  t[RC_SLOT(object_place)] = either(RC_GA(object_place), its_place);
  t[RC_SLOT(object_sphere)] = mesh ? either(RC_GA(mesh_sphere), its_sphere) : busy_rnd(2) ? EMPTY : G(its_sphere);
  t[RC_SLOT(object_gathered)] =
      node ? either(RC_GA(node_gathered), its_gathered) : busy_rnd(6) ? G(its_gathered) : EMPTY;
  t[RC_SLOT(object_drawn)] = node ? either(RC_GA(node_drawn), its_drawn) : busy_rnd(6) ? G(its_drawn) : EMPTY;
  if (of[i].class == FACES) t[21] = G(its_turned);
  uint64_t flags = busy_rnd(0) & 0xf8fe;  // (each number in a statement of its own: gcc and clang take them in turn)
  if (!busy_rnd(9)) flags |= 1;
  if (!busy_rnd(9)) flags |= 0x200;
  if (!busy_rnd(12)) flags |= 0x400;
  AT(uint16_t, o, object_flags) = (uint16_t)flags;
  AT(uint8_t, o, object_sphere_tested) = busy_rnd(4) ? 0x40 : 0;
  many(FLOATS(o, object_sphere), 4), many(FLOATS(o, object_local), 13), many(FLOATS(o, object_world), 13);
  if (!busy_rnd(5)) FLOATS(o, object_sphere)[3] = 0;
  if (!busy_rnd(4)) {
    AT(uint64_t, o, object_collision) = G(&s.follower[i]);
    methods(&s.follower[i])[RC_SLOT(collision_follow)] = either(G(its_follow), (void *)EMPTY);
  }
  uint64_t *last = &AT(uint64_t, o, object_controllers);
  int used = 0;
  for (uint64_t n = busy_rnd(3); n; n--) {
    part *k = &s.controller[i][used++];
    methods(k)[RC_SLOT(controller_step)] = G(its_step);
    *last = G(k), last = &AT(uint64_t, k, controller_next);
  }
  last = &AT(uint64_t, o, object_properties);
  for (uint64_t n = busy_rnd(PARTS + 1), j = 0; j < n; j++) {
    entry *e = &s.entries[i][j];
    *last = G(e), last = &e->next;
    if (!busy_rnd(6)) continue;  // an entry of no property
    part *p = &s.property[i][j];
    const uint64_t k = busy_rnd(COUNT(kinds));
    uint64_t *pt = methods(p);
    p->rest[0x40] = (char)kinds[k].kind;
    pt[RC_SLOT(property_kind)] = either(RC_A(kinds[k].says), its_kind);
    pt[RC_SLOT(property_animate)] = either(G(its_animate), (void *)EMPTY);
    if (busy_rnd(2)) AT(uint64_t, p, object_controllers) = G(p);
    e->value = G(p);
  }
  if (node) AT(uint64_t, o, node_children) = G(s.children[i]);
  if (!mesh) return;
  static const uint16_t at[] = {0x8010, 0x8020, 0x8030, 0x8000, 0x1234};
  many(FLOATS(o, mesh_model_sphere), 4);
  AT(uint8_t, o, mesh_sphere_fixed) = busy_rnd(5) ? 0 : 2;
  AT(uint8_t, o, mesh_modifiers_on) = (uint8_t)(busy_rnd(0) | busy_rnd(0));
  AT(uint8_t, o, mesh_modifiers_used) = (uint8_t)(busy_rnd(3) ? busy_rnd(PARTS + 1) : 0);
  for (int j = 0; j < PARTS; j++) {
    part *m = &s.modifier[i][j];
    uint64_t *mt = methods(m);
    mt[RC_SLOT(modifier_submit)] = G(its_submit), mt[RC_SLOT(modifier_complete)] = G(its_complete);
    (&AT(uint64_t, o, mesh_modifiers))[j] = G(m);
    char *lists[2] = {&AT(char, m, modifier_submits), &AT(char, m, modifier_completes)};
    for (int k = 0; k < 2; k++) {
      for (int n = 0; n < 4; n++) s.steps[i][j][k][n] = at[busy_rnd(COUNT(at))];
      *(uint64_t *)lists[k] = G(s.steps[i][j][k]);
      *(uint32_t *)(lists[k] + 12) = (uint32_t)busy_rnd(5);
    }
  }
}
static void make(void) {
  static const int common[] = {NODE, NODE, SORTED, MESH, MESH, MESH, LIGHT, RENDER, SCREEN};
  memset(&s, 0, sizeof s);
  tables = 0, objects = 1 + (int)busy_rnd(OBJECTS);
  memset(of, 0, sizeof of);
  for (int i = 0; i < objects; i++) {
    of[i].class = !i ? NODE : alone && !busy_rnd(8) ? FACES : common[busy_rnd(COUNT(common))];
    make_object(i);
    if (!i) continue;
    int in = (int)busy_rnd((uint64_t)i);
    while (!is_node(in)) in--;
    if (!busy_rnd(5) && of[in].children < PLACES - OBJECTS) of[in].children++;  // a place with no child
    if (busy_rnd(8)) AT(uint64_t, s.o[i], object_parent) = G(s.o[in]);
    s.children[in][of[in].children++] = G(s.o[i]);
  }
  for (int i = 0; i < objects; i++)
    if (is_node(i)) AT(uint16_t, s.o[i], node_children_used) = (uint16_t)of[i].children;
  many((float *)s.camera, sizeof s.camera / 4);
  AT(uint64_t, s.process, update_tasks) = G(&s.tasks);
  AT(float, s.process, update_time) = some();
  AT(uint8_t, s.process, update_animate) = busy_rnd(5) ? 1 : 0;
  AT(uint8_t, s.process, update_modifiers) = busy_rnd(5) ? 1 : 0;
  many(FLOATS(s.gatherer, gatherer_planes), 9);
  if (busy_rnd(3)) FLOATS(s.gatherer, gatherer_planes)[3] -= 400;
  if (busy_rnd(3)) FLOATS(s.gatherer, gatherer_planes)[8] -= 400;
  AT(uint64_t, s.gatherer, gatherer_view) = G(s.view);
  *(uint64_t *)(s.gatherer + 0x40) = G(s.camera);
  uint64_t *list = &AT(uint64_t, s.gatherer, gatherer_list);
  if (alone) list[0] = 0, list[1] = 0;  // (no room yet: the game makes it, a few more places each time)
  else list[0] = G(s.list), list[1] = (uint64_t)COUNT(s.list) << 32;
  *(uint32_t *)&list[2] = 1 + (uint32_t)busy_rnd(6);
  static const uint16_t at[] = {0x8000, 0x8010, 0x8020, 0x8030, 0x1234};
  s.asked.at = at[busy_rnd(COUNT(at))];
  s.asked.until = at[busy_rnd(COUNT(at))];
  // What the modifiers' work is handed on to: a table of steps, each with a list that has one more afterwards
  static const uint32_t keys[6] = {0x80108000, 0x80208000, 0x80101234, 0x80201234, 0x80108010, 0x80301234};
  s.tasks.buckets = 1, s.tasks.table = G(s.bucket);
  for (int k = 0; k < 6; k++) {
    s.waiting[k].next = s.bucket[0], s.bucket[0] = G(&s.waiting[k]);
    s.waiting[k].key = keys[k], s.waiting[k].work = G(&s.work[k]);
    s.work[k].out = 1, s.work[k].most = 1, s.work[k].places = G(s.handed[k]), s.work[k].room = 8;
  }
}

static uint32_t answer_of(uint32_t *a, uint32_t rax) {
  uint32_t n = 0;
  a[n++] = rax, a[n++] = tolds;
  memcpy(a + n, told, 4 * (size_t)tolds), n += tolds;
  for (int i = 0; i < objects; i++) {
    a[n++] = AT(uint16_t, s.o[i], object_flags);
    memcpy(a + n, FLOATS(s.o[i], object_sphere), 16), n += 4;
    memcpy(a + n, FLOATS(s.o[i], object_world), 52), n += 13;
  }
  const uint64_t *list = &AT(uint64_t, s.gatherer, gatherer_list);
  const uint32_t used = (uint32_t)list[1];
  a[n++] = used, a[n++] = (uint32_t)(list[1] >> 32);
  for (uint32_t i = 0; i < used && i < OBJECTS; i++) a[n++] = which(((uint64_t *)(uintptr_t)list[0])[i]);
  for (int k = 0; k < 6; k++) a[n++] = s.work[k].used;
  return n;
}
static uint64_t arg_of(int kind) {
  int i = (int)busy_rnd((uint64_t)objects);
  if (kind == NODE) while (!is_node(i)) i--;
  if (kind == MESH) for (int k = 0; k < objects && !is_mesh(i); k++) i = (i + 1) % objects;
  return kind == MESH && !is_mesh(i) ? 0 : G(s.o[i]);
}
static uint64_t called_in_all, listed_in_all;
static void scenes(const char *what, uint64_t f, rc_fn fn, int kind, int which_args, int cases) {
  static uint32_t a[1 << 16], b[1 << 16];
  for (int k = 0; k < cases; k++) {
    uint64_t out[4] = {0}, seed = busy_seed;
    uint32_t n = 0, m = 0;
    int skip = 0;
    for (int native = 0; native < 2; native++) {
      busy_seed = seed;
      make();
      const uint64_t o = arg_of(kind), want = busy_rnd(8) ? kinds[busy_rnd(COUNT(kinds))].kind : 77;
      const uint32_t time = rc_u32f(some());
      skip = !o;
      turn = seed, tolds = 0;
      uint64_t ints[2] = {o, 0}, fl[1] = {time};
      switch (which_args) {
        case 'p': ints[1] = G(s.process); break;
        case 'v': ints[1] = G(s.view); break;
        case 's': ints[1] = G(&s.asked); break;
        case 't': ints[1] = 0x100 | (time & 1); break;  // (a bool is a byte)
        case 'k': ints[1] = want; break;
        case 'g': ints[0] = G(s.gatherer), ints[1] = busy_rnd(50) ? o : 0; break;
      }
      if (skip) continue;
      if (native) busy_native(fn, ints, 2, fl, 1, out);
      else busy_game(f, ints, 2, fl, 1, out);
      const uint32_t rax = which_args == 'k' ? which(out[0]) : 0;
      if (native) m = answer_of(b, rax);
      else n = answer_of(a, rax);
      if (!native && !alone) {
        busy_answer(&n, 4);
        busy_answer(a, 4 * (size_t)n);
      }
    }
    if (skip) continue;
    called_in_all += tolds, listed_in_all += (uint32_t)(&AT(uint64_t, s.gatherer, gatherer_list))[1];
    uint32_t at = 0;
    while (at < n && at < m && a[at] == b[at]) at++;
    BUSY_CHECK(n == m && at == n, "%s, case %d: word %u of %u (%u)", what, k, at, n, m);
  }
}

// --- the sums alone -------------------------------------------------------------------------------------------------
static void sums(int cases) {
  for (int k = 0; k < cases; k++) {
    uint64_t out[4];
    float y[13], z[13];
    char *o = s.o[0], *parent = s.o[1];
    memset(&s, 0, sizeof s);
    odd_one = k & 1 ? 12 : 200;
    many(FLOATS(o, object_local), 13), many(FLOATS(parent, object_world), 13);
    AT(uint64_t, o, object_parent) = busy_rnd(9) ? G(parent) : 0;
    busy_game(RC_ADDR(object_place), (uint64_t[]){G(o)}, 1, 0, 0, out);
    memcpy(y, FLOATS(o, object_world), sizeof y), memset(FLOATS(o, object_world), 0, sizeof y);
    busy_answer(y, sizeof y);
    busy_native(RC_FN(object_place), (uint64_t[]){G(o)}, 1, 0, 0, out);
    BUSY_CHECK(!memcmp(y, FLOATS(o, object_world), sizeof y), "a place, case %d", k);

    many(FLOATS(o, object_world), 13), many(FLOATS(o, mesh_model_sphere), 4);
    AT(uint8_t, o, mesh_sphere_fixed) = !busy_rnd(9);
    busy_game(RC_ADDR(mesh_sphere), (uint64_t[]){G(o)}, 1, 0, 0, out);
    memcpy(y, FLOATS(o, object_sphere), 16), memset(FLOATS(o, object_sphere), 0, 16);
    busy_answer(y, 16);
    busy_native(RC_FN(mesh_sphere), (uint64_t[]){G(o)}, 1, 0, 0, out);
    BUSY_CHECK(!memcmp(y, FLOATS(o, object_sphere), 16), "a mesh's sphere, case %d", k);

    float a[5], b[5], c[5];
    many(a, 5), many(b, 5);
    if (busy_rnd(2)) a[4] = __builtin_fabsf(a[4]), b[4] = __builtin_fabsf(b[4]);
    switch (busy_rnd(6)) {
      case 0: for (int i = 1; i < 4; i++) b[i] = a[i] + b[i] * a[4] * 0.6f; break;  // one near the other
      case 1: for (int i = 1; i < 4; i++) a[i] = b[i] * 1e-7f, b[i] = b[i] * -1e-7f; b[4] = a[4]; break;  // no distance
      case 2: memcpy(b, a, sizeof b); break;
      default: break;
    }
    for (int i = 0; i < 5; i++)  // (which no number a sum of the test's own gives is the processor's)
      if (b[i] != b[i]) b[i] = rc_f32(0x7fc00055u + (uint32_t)i);
    memcpy(c, a, sizeof a), memcpy(z, b, sizeof b);
    busy_game(RC_ADDR(sphere_with), (uint64_t[]){G(a), G(b)}, 2, 0, 0, out);
    busy_answer(a, sizeof a);
    busy_native(RC_FN(sphere_with), (uint64_t[]){G(c), G(b)}, 2, 0, 0, out);
    BUSY_CHECK(!memcmp(a, c, sizeof a) && !memcmp(b, z, sizeof b), "two spheres in one, case %d", k);
    if (!busy_rnd(50)) {  // the same one twice
      memcpy(a, z, sizeof a), memcpy(c, z, sizeof c);
      busy_game(RC_ADDR(sphere_with), (uint64_t[]){G(a), G(a)}, 2, 0, 0, out);
      busy_answer(a, sizeof a);
      busy_native(RC_FN(sphere_with), (uint64_t[]){G(c), G(c)}, 2, 0, 0, out);
      BUSY_CHECK(!memcmp(a, c, sizeof a), "a sphere with itself, case %d", k);
    }
  }
  odd_one = 400;
}

#define SCENES(name, kind, args, cases) scenes(#name, RC_ADDR(name), RC_FN(name), kind, args, cases)
static void walks(int cases) {
  SCENES(object_animate, AV_OBJECT, 't', cases);
  SCENES(object_property, AV_OBJECT, 'k', cases);
  SCENES(object_update, AV_OBJECT, 'p', cases);
  SCENES(node_update, NODE, 'p', cases * 2);
  SCENES(node_gathered, NODE, 'v', cases);
  SCENES(node_drawn, NODE, 0, cases);
  SCENES(scene_gather, NODE, 'g', cases * 2);
  SCENES(scene_gather, AV_OBJECT, 'g', cases);
  SCENES(mesh_update, MESH, 'p', cases);
  SCENES(mesh_modifiers_step, MESH, 's', cases);
  SCENES(mesh_modifiers_end, MESH, 0, cases);
  SCENES(mesh_modifiers_begin, MESH, 'p', cases);
}
static void run(void) {
  // The classes' parents are written by the game's initializers: arm64's test runs none
  for (int i = 0; i < CLASSES; i++) {
    uint64_t *parent = (uint64_t *)RC_A(classes[i].record + (uint64_t)RC_OFF(class_parent));
#if defined(__x86_64__)
    if (classes[i].parent < 0) continue;
    const uint64_t want = RC_A(classes[classes[i].parent].record);
    uint64_t c = *parent;
    while (c && c != want) c = *(uint64_t *)(uintptr_t)(c + (uint64_t)RC_OFF(class_parent));
    BUSY_CHECK(c, "class %d has another parent", i);
#else
    *parent = classes[i].parent < 0 ? 0 : RC_A(classes[classes[i].parent].record);
#endif
  }
  const char *mode = getenv("RS_NATIVE_SCENE");
  still = mode && !strcmp(mode, "check") && !busy_file;
  sums(20000);
  walks(600);
#if defined(__x86_64__)
  alone = 1;
  walks(600);
#endif
  printf("(%llu words told by the scenes' own methods, %llu objects listed)\n", (unsigned long long)called_in_all,
         (unsigned long long)listed_in_all);
  BUSY_CHECK(called_in_all > 10000 && listed_in_all > 1000, "the scenes were next to nothing");
}

int main(int argc, char **argv, char **envp) {
  return busy_main("the walks through the scene", run, argc, argv, envp);
}
