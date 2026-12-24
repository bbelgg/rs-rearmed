// The two walks through the scene that every frame takes, native (docs/windows/DESIGN.md "Libraries"). The scene is
// some thousands of small objects, each a node with children or a mesh. The update runs what animates each object and
// its properties, and works out where it stands in the world from where it stands in its parent, and the sphere that
// holds it and all below it. Then, for each picture, the game gathers the meshes that can be seen in it. In a song that
// was an eighth of the game's thread, and most of it was not work but waiting: each object, each of its properties and
// each list's entry is its own small block somewhere in the heap, and the processor finds out where the next one is
// only by reading the one before.
//
// Three things are different here, and nothing else is:
//   * The sums are done two at a time, in the same order and in double precision, as the translated x87 code does them,
//     so the results are the same to the last bit.
//   * What a walk will touch is fetched ahead of it. It goes the same way every frame but for a few objects, so the way
//     it went last time (the trail, win32_trail.h) says what comes next. A wrong guess costs a fetch, nothing more: the
//     walk itself reads the game's own pointers, as before.
//   * What kind of object a class makes is worked out once for each class, not three times for each object.
//
// The order of the visits is the game's, and so is everything else: an animation's step, a property's, a collision
// object's, and any class that has a method of its own are the game's functions, called as the engine calls them.
//
// LP_NATIVE_SCENE=0: the game's own, all of it. =check: both; the sums compared call by call, and the visits' order.
// LP_TRAIL=N: how many places ahead is fetched, for a trial; 0: nothing is.
//
// Memory order (arm64): the reads and writes here are plain, and a function's fences are at its edges and around every
// call of the game's code, as a relaxed translated function's are (xlat/relaxed.py): enter() before its first write,
// leave() after its last read. To another thread each stretch is one step, in its place among the others.
#include <stdlib.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"
#include "win32_scene.h"
#include "win32_trail.h"

w32_native w32_native_scene = {"LP_NATIVE_SCENE", "scene", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }
static inline uint16_t rd16(uint32_t g) { uint16_t v; memcpy(&v, RC32_H(g), 2); return v; }
static inline float *f32(uint32_t g) { return (float *)RC32_H(g); }

static inline void enter(void) { w32_fence_write(); }
static inline void leave(void) { w32_fence_read(); }
static inline int mode(void) { return w32_native_mode(&w32_native_scene, 1); }

// --- what comes next (win32_trail.h) -------------------------------------------------------------------------------
__thread w32_trail *w32_trail_mine;
uint32_t w32_trail_ahead = 16;
void w32_trail_start(void) {
  const char *e = getenv("LP_TRAIL");
  if (e && *e) w32_trail_ahead = (uint32_t)atoi(e) % (W32_TRAIL_SIZE / 4);
  if (mode() == W32_GAMES_OWN || !w32_trail_ahead || w32_trail_mine) return;
  w32_trail_mine = calloc(1, sizeof *w32_trail_mine);  // (none: nothing is fetched ahead)
}
static inline void visit(uint32_t o, uint32_t kind) { w32_trail_note(o | kind); }
static inline void touch(uint32_t g) { w32_trail_note(g & ~63u); }

// --- the sums -----------------------------------------------------------------------------------------------------
// A turn is nine floats, a place three, a size one: thirteen floats in a row, which the engine calls a transform. The
// product of two floats is exact in a double, so of the game's own order only the sums' matters: the first two
// products, whichever comes first, then the third.
typedef double v2 __attribute__((vector_size(16)));
#if defined(__SSE2__)
#include <emmintrin.h>
static inline v2 two(const float *p) { return (v2)_mm_cvtps_pd(_mm_castsi128_ps(_mm_loadl_epi64((const __m128i *)p))); }
static inline v2 one(const float *p) { return (v2)_mm_cvtps_pd(_mm_load_ss(p)); }
static inline v2 lows(v2 a) { return (v2)_mm_unpacklo_pd((__m128d)a, (__m128d)a); }
static inline v2 highs(v2 a) { return (v2)_mm_unpackhi_pd((__m128d)a, (__m128d)a); }
static inline void put2(float *p, v2 a) { _mm_storel_epi64((__m128i *)p, _mm_castps_si128(_mm_cvtpd_ps((__m128d)a))); }
static inline void put1(float *p, v2 a) { _mm_store_ss(p, _mm_cvtpd_ps((__m128d)a)); }
#elif defined(__aarch64__)
#include <arm_neon.h>
static inline v2 two(const float *p) { return (v2)vcvt_f64_f32(vld1_f32(p)); }
static inline v2 one(const float *p) { return (v2)vcvt_f64_f32(vld1_lane_f32(p, vdup_n_f32(0), 0)); }
static inline v2 lows(v2 a) { return (v2)vdupq_laneq_f64((float64x2_t)a, 0); }
static inline v2 highs(v2 a) { return (v2)vdupq_laneq_f64((float64x2_t)a, 1); }
static inline void put2(float *p, v2 a) { vst1_f32(p, vcvt_f32_f64((float64x2_t)a)); }
static inline void put1(float *p, v2 a) { vst1_lane_f32(p, vcvt_f32_f64((float64x2_t)a), 0); }
#endif

// out = a, then b: out's row k is b's row k times a. out is neither of them
static inline void turn_times(float *out, const float *a, const float *b) {
  const v2 a0 = two(a), a0z = one(a + 2), a1 = two(a + 3), a1z = one(a + 5), a2 = two(a + 6), a2z = one(a + 8);
  for (int k = 0; k < 9; k += 3) {
    const v2 l = two(b + k), x = lows(l), y = highs(l), z = lows(one(b + k + 2));
    put2(out + k, x * a0 + y * a1 + z * a2);
    put1(out + k + 2, x * a0z + y * a1z + z * a2z);
  }
}
#define TURN 9
#define PLACE 9
#define SIZE 12
static inline void transform_times(float *out, const float *a, const float *b) {
  const float size = b[SIZE], out_size = (float)((double)a[SIZE] * b[SIZE]);
  const double x = a[PLACE], y = a[PLACE + 1], z = a[PLACE + 2];
  float p[3];
  for (int k = 0; k < 3; k++) p[k] = (float)(b[3 * k] * x + b[3 * k + 1] * y + b[3 * k + 2] * z);
  turn_times(out, a, b);
  for (int k = 0; k < 3; k++) {
    float q = (float)((double)p[k] * size);
    out[PLACE + k] = (float)((double)b[PLACE + k] + q);
  }
  out[SIZE] = out_size;
}
// A sphere (its middle, its radius) moved by a transform; out may be the sphere
static inline void sphere_moved(float *out, const float *s, const float *t) {
  const double x = s[0], y = s[1], z = s[2];
  const float size = t[SIZE];
  float p[3];
  for (int k = 0; k < 3; k++) {
    float q = (float)(t[3 * k] * x + t[3 * k + 1] * y + t[3 * k + 2] * z);
    q = (float)((double)q * size);
    p[k] = (float)((double)q + t[PLACE + k]);
  }
  const float r = (float)((double)s[3] * size);
  memcpy(out, p, sizeof p);
  out[3] = r;
}
// s: the smallest sphere that holds both; `little`: what is no distance
static inline void sphere_with(float *s, const float *o, float little) {
  const float dx = (float)((double)s[0] - o[0]), dy = (float)((double)s[1] - o[1]), dz = (float)((double)s[2] - o[2]);
  const float apart2 = (float)((double)dy * dy + (double)dx * dx + (double)dz * dz);
  const float wider = (float)((double)o[3] - s[3]), wider2 = (float)((double)wider * wider);
  if (wider >= 0) {
    if (apart2 <= wider2) {  // s is inside o
      memmove(s, o, 16);
      return;
    }
  } else if (!(apart2 > wider2)) {
    return;  // o is inside s (or there is no telling: s stays)
  }
  const float apart = (float)__builtin_sqrt((double)apart2);
  if (apart > little) {
    const float k = (float)(((double)apart - wider) / ((double)apart + apart));
    const float qx = (float)((double)dx * k), qy = (float)((double)dy * k), qz = (float)((double)k * dz);
    const float x = (float)((double)o[0] + qx), y = (float)((double)qy + o[1]), z = (float)((double)o[2] + qz);
    s[0] = x, s[1] = y, s[2] = z;
  }
  s[3] = (float)(((double)apart + o[3] + s[3]) * 0.5);
}

// Two blocks of n bytes with a byte in common
static inline int meet(uint32_t a, uint32_t b, uint32_t n) { return a - b + n - 1 < 2 * n - 1; }
// Not the same floats: of two that are no number, whatever bits
static int differ(const float *a, const float *b, int n) {
  for (int k = 0; k < n; k++)
    if (memcmp(a + k, b + k, 4) && !(a[k] != a[k] && b[k] != b[k])) return 1;
  return 0;
}
static void compared(const char *what, const float *native, uint32_t own, int n) {
  w32_native_checked(&w32_native_scene, what, !differ(native, f32(own), n));
}

// --- the game's functions for them --------------------------------------------------------------------------------
void RC_WFN(matrix3_times)(rc_ctx *c);
void RC_FN(matrix3_times)(rc_ctx *c) {
  const uint32_t out = (uint32_t)c->r[0], a = (uint32_t)c->r[1], b = rd((uint32_t)c->r[4] + 4);
  const int m = mode();
  if (m != W32_NATIVE || meet(out, a, 36) || meet(out, b, 36)) {
    float r[9];
    if (m == W32_BOTH) turn_times(r, f32(a), f32(b));
    const int all = m == W32_BOTH && !meet(out, a, 36) && !meet(out, b, 36);
    RC_WFN(matrix3_times)(c);
    if (all) compared("a turn's product", r, out, 9);
    return;
  }
  enter();
  turn_times(f32(out), f32(a), f32(b));
  leave();
  w32_guest_ret(c, out, 4);
}

void RC_WFN(transform_times)(rc_ctx *c);
void RC_FN(transform_times)(rc_ctx *c) {
  const uint32_t a = (uint32_t)c->r[1], out = (uint32_t)c->r[2], b = rd((uint32_t)c->r[4] + 4);
  const int m = mode();
  if (m != W32_NATIVE || meet(out, a, 52) || meet(out, b, 52)) {
    float r[13];
    if (m == W32_BOTH) transform_times(r, f32(a), f32(b));
    const int all = m == W32_BOTH && !meet(out, a, 52) && !meet(out, b, 52);
    RC_WFN(transform_times)(c);
    if (all) compared("a transform's product", r, out, 13);
    return;
  }
  enter();
  transform_times(f32(out), f32(a), f32(b));
  leave();
  w32_guest_ret(c, out, 4);
}

void RC_WFN(sphere_moved)(rc_ctx *c);
void RC_FN(sphere_moved)(rc_ctx *c) {
  const uint32_t t = (uint32_t)c->r[0], s = (uint32_t)c->r[1], out = rd((uint32_t)c->r[4] + 4);
  const int m = mode();
  if (m != W32_NATIVE || meet(out, t, 52) || (out != s && meet(out, s, 16))) {
    float r[4];
    if (m == W32_BOTH) sphere_moved(r, f32(s), f32(t));
    const int all = m == W32_BOTH && !meet(out, t, 52) && (out == s || !meet(out, s, 16));
    RC_WFN(sphere_moved)(c);
    if (all) compared("a sphere moved", r, out, 4);
    return;
  }
  enter();
  sphere_moved(f32(out), f32(s), f32(t));
  leave();
  w32_guest_ret(c, t, 4);
}

void RC_WFN(sphere_with)(rc_ctx *c);
void RC_FN(sphere_with)(rc_ctx *c) {
  const uint32_t s = (uint32_t)c->r[6], o = (uint32_t)c->r[7];
  const float little = *f32(RC_ADDR(near_zero));
  const int m = mode();
  if (m != W32_NATIVE || meet(s, o, 16)) {
    float r[4];
    memcpy(r, f32(s), 16);
    if (m == W32_BOTH) sphere_with(r, f32(o), little);
    const int all = m == W32_BOTH && !meet(s, o, 16);
    RC_WFN(sphere_with)(c);
    if (all) compared("two spheres in one", r, s, 4);
    return;
  }
  enter();
  sphere_with(f32(s), f32(o), little);
  leave();
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}

// --- the walk -----------------------------------------------------------------------------------------------------
// A method of the object's own class, called as the engine calls it: the object in ecx, the arguments on the guest's
// stack, a branch of its own here for the predictor (RC32_ICALL)
#define BACK 0xfffffff0u  // the return address of a call from native code (rc32_teb.c), where no code is
static inline void method(rc_ctx *c, uint32_t fn, uint32_t self, const uint32_t *a, int n) {
  const uint64_t esp = c->r[4];
  uint32_t sp = (uint32_t)esp;
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, BACK);
  c->r[4] = sp;
  c->r[1] = self;
  leave();
  RC32_ICALL(c, fn);
  enter();
  if (__builtin_expect(c->ret_to != BACK, 0)) rc_fail("the scene: a method returned to another address", c->ret_to);
  c->r[4] = esp;
}
#define METHOD(vtable, name) rd((vtable) + 4 * RC_SLOT(name))

// What animates the object's properties (materials, textures and the like), then what animates the object
static void animate(rc_ctx *c, uint32_t o, uint32_t time, int properties, uint32_t kind) {
  visit(o, kind);
  if (properties)
    for (uint32_t at = rd(o + RC_OFF(object_properties)); at;) {
      const uint32_t p = rd(at + RC_OFF(list_item_value));
      touch(at);
      at = rd(at);
      if (!p) continue;
      touch(p + RC_OFF(object_controllers));
      if (rd(p + RC_OFF(object_controllers))) method(c, METHOD(rd(p), property_animate), p, &time, 1);
    }
  for (uint32_t k = rd(o + RC_OFF(object_controllers)); k; k = rd(k + RC_OFF(controller_next)))
    method(c, METHOD(rd(k), controller_step), k, &time, 1);
}

// Where the object stands in the world; what collides follows it
static void place(rc_ctx *c, uint32_t o) {
  const uint32_t parent = rd(o + RC_OFF(object_parent));
  const uint32_t world = o + RC_OFF(object_world), local = o + RC_OFF(object_local);
  if (parent) {
    const uint32_t above = parent + RC_OFF(object_world);
    if (__builtin_expect(meet(world, above, 52), 0)) {  // (its own parent, or half of it)
      method(c, RC_ADDR(object_place), o, 0, 0);
      return;
    }
    transform_times(f32(world), f32(local), f32(above));
  } else {
    memmove(f32(world), f32(local), 52);
  }
  const uint32_t k = rd(o + RC_OFF(object_collision));
  if (k) method(c, METHOD(rd(k), collision_follow), k, 0, 0);
}

static void node_update(rc_ctx *c, uint32_t o, uint32_t process);
static inline void place_by_class(rc_ctx *c, uint32_t o) {
  const uint32_t fn = METHOD(rd(o), object_place);
  if (fn == RC_ADDR(object_place)) place(c, o);
  else method(c, fn, o, 0, 0);
}
static inline void sphere_by_class(rc_ctx *c, uint32_t o) {
  const uint32_t fn = METHOD(rd(o), object_sphere);
  if (fn == RC_ADDR(mesh_sphere)) {
    if (!rd8(o + RC_OFF(mesh_sphere_fixed)))
      sphere_moved(f32(o + RC_OFF(object_sphere)), f32(o + RC_OFF(mesh_model_sphere)), f32(o + RC_OFF(object_world)));
  } else {
    method(c, fn, o, 0, 0);
  }
}
static void object_update(rc_ctx *c, uint32_t o, uint32_t process) {
  if (rd8(process + RC_OFF(update_animate))) animate(c, o, rd(process + RC_OFF(update_time)), 1, W32_TRAIL_OBJECT);
  place_by_class(c, o);
  sphere_by_class(c, o);
}
static void mesh_update(rc_ctx *c, uint32_t o, uint32_t process) {
  const uint64_t edi = c->r[7];
  if (rd8(o + RC_OFF(mesh_modifiers_used))) {
    c->r[7] = o;
    method(c, RC_ADDR(mesh_modifiers_end), o, 0, 0);
  }
  if (rd8(process + RC_OFF(update_animate))) animate(c, o, rd(process + RC_OFF(update_time)), 1, W32_TRAIL_MESH);
  if (rd8(o + RC_OFF(mesh_modifiers_used))) {
    c->r[7] = o;
    c->r[0] = process;
    method(c, RC_ADDR(mesh_modifiers_begin), o, 0, 0);
  }
  c->r[7] = edi;
  place_by_class(c, o);
  sphere_by_class(c, o);
}
static inline void update_by_class(rc_ctx *c, uint32_t o, uint32_t process) {
  const uint32_t fn = METHOD(rd(o), object_update);
  if (fn == RC_ADDR(node_update)) node_update(c, o, process);
  else if (fn == RC_ADDR(mesh_update)) mesh_update(c, o, process);
  else if (fn == RC_ADDR(object_update)) object_update(c, o, process);
  else method(c, fn, o, &process, 1);
}
#define NODE_AT_REST 0x200u  // object_flags: neither the node nor anything below it is updated
static void node_update(rc_ctx *c, uint32_t o, uint32_t process) {
  if (rd16(o + RC_OFF(object_flags)) & NODE_AT_REST) return;
  if (rd8(process + RC_OFF(update_animate))) animate(c, o, rd(process + RC_OFF(update_time)), 1, W32_TRAIL_OBJECT);
  place_by_class(c, o);
  const uint32_t sphere = o + RC_OFF(object_sphere);
  const float little = *f32(RC_ADDR(near_zero));
  f32(sphere)[3] = 0;
  if (rd16(o + RC_OFF(node_children_used))) touch(rd(o + RC_OFF(node_children)));
  for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
    const uint32_t child = rd(rd(o + RC_OFF(node_children)) + 4 * i);
    if (!child) continue;
    update_by_class(c, child, process);
    float *s = f32(sphere), *k = f32(child + RC_OFF(object_sphere));
    if (k[3] == 0) continue;
    if (s[3] == 0) memmove(s, k, 16);
    else sphere_with(s, k, little);
  }
}

// =check: the order of the visits. A walk can't be run twice, as what animates the scene would step twice. So the way
// the native one would go is worked out first, from the scene as it stands, and then the game's own goes: each object
// it comes to has to be the next. What a method of a class's own comes to isn't known beforehand (UNKNOWN: any number
// of objects). An animation may change the scene on the way: then the two differ, and nothing is wrong.
#define UNKNOWN 0xffffffffu
typedef struct { uint32_t n, at, room, *o; int bad; } way;
static __thread way *going;  // the game's own walk that is being compared, on this thread
static void way_put(way *w, uint32_t o) {
  if (o == UNKNOWN && w->n && w->o[w->n - 1] == UNKNOWN) return;
  if (w->n == w->room) {
    uint32_t *more = realloc(w->o, 4 * (size_t)(w->room = w->room ? 2 * w->room : 1024));
    if (!more) rc_fail("the scene's check: no memory", w->room);
    w->o = more;
  }
  w->o[w->n++] = o;
}
static void way_come(way *w, uint32_t o) {
  const uint32_t next = w->at < w->n ? w->o[w->at] : 0;
  if (next == o) w->at++;
  else if (next != UNKNOWN) w->bad = 1;
  else if (w->at + 1 < w->n && w->o[w->at + 1] == o) w->at += 2;
}
static void way_done(way *w, const char *what) {
  while (w->at < w->n && w->o[w->at] == UNKNOWN) w->at++;
  w32_native_checked(&w32_native_scene, what, !w->bad && w->at == w->n);
  free(w->o);
}
static void way_of_update(way *w, uint32_t o) {
  if (rd16(o + RC_OFF(object_flags)) & NODE_AT_REST) return;
  way_put(w, o);
  for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
    const uint32_t child = rd(rd(o + RC_OFF(node_children)) + 4 * i), fn = child ? METHOD(rd(child), object_update) : 0;
    if (fn == RC_ADDR(node_update)) way_of_update(w, child);
    else if (child) way_put(w, fn == RC_ADDR(mesh_update) || fn == RC_ADDR(object_update) ? child : UNKNOWN);
  }
}

void RC_WFN(object_animate)(rc_ctx *c);
void RC_FN(object_animate)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    if (going) way_come(going, (uint32_t)c->r[7]);
    RC_WFN(object_animate)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4];
  enter();
  animate(c, (uint32_t)c->r[7], rd(sp + 4), rd8(sp + 8), W32_TRAIL_MESH);
  leave();
  w32_guest_ret(c, (uint32_t)c->r[0], 8);
}

void RC_WFN(object_place)(rc_ctx *c);
void RC_FN(object_place)(rc_ctx *c) {
  const uint32_t o = (uint32_t)c->r[1], parent = rd(o + RC_OFF(object_parent));
  if (mode() != W32_NATIVE || (parent && meet(o, parent, 0xb4))) {
    RC_WFN(object_place)(c);
    return;
  }
  enter();
  place(c, o);
  leave();
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}

void RC_WFN(node_update)(rc_ctx *c);
void RC_FN(node_update)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    way w = {0};
    const int compare = mode() == W32_BOTH && !going && rd8(rd((uint32_t)c->r[4] + 4) + RC_OFF(update_animate));
    if (compare) way_of_update(&w, (uint32_t)c->r[1]), going = &w;
    RC_WFN(node_update)(c);
    if (compare) going = 0, way_done(&w, "the order of an update");
    return;
  }
  enter();
  node_update(c, (uint32_t)c->r[1], rd((uint32_t)c->r[4] + 4));
  leave();
  w32_guest_ret(c, (uint32_t)c->r[0], 4);
}

// --- what is there to draw ----------------------------------------------------------------------------------------
// For each picture of the scene (the venue, the highway, the shadows) the game goes from its roots to every mesh that
// isn't hidden and has it in a list. It asks each object for its class three times over and goes through the class's
// parents each time; that answer is the vtable's, so it is asked for once here.
enum { DRAWN = 1, ON_SCREEN = 2, NODE = 4, FACES_YOU = 8, ASKED = 16 };
static uint32_t what_is(uint32_t vtable) {
  static uint64_t known[64];  // {vtable, what}
  uint64_t *at = &known[vtable >> 3 & 63], k = __atomic_load_n(at, __ATOMIC_RELAXED);
  if (__builtin_expect((uint32_t)(k >> 32) == vtable, 1)) return (uint32_t)k;
  const uint8_t *code = RC32_H(METHOD(vtable, object_class));
  uint32_t what = 0, class;
  if (code[0] == 0xb8 && code[5] == 0xc3) {  // mov eax, class; ret. Anything else is left to the game
    what = ASKED;
    memcpy(&class, code + 1, 4);
    for (; class; class = rd(class + RC_OFF(class_parent)))
      what |= class == RC_ADDR(class_drawn)       ? DRAWN
              : class == RC_ADDR(class_on_screen) ? ON_SCREEN
              : class == RC_ADDR(class_node)      ? NODE
              : class == RC_ADDR(class_faces_you) ? FACES_YOU
                                                  : 0;
  }
  __atomic_store_n(at, (uint64_t)vtable << 32 | what, __ATOMIC_RELAXED);
  return what;
}
#define HIDDEN 0x1u     // object_flags
#define LEFT_OUT 0x400u

void RC_WFN(scene_gather)(rc_ctx *c);
static void gather_own(rc_ctx *c, uint32_t list, uint32_t o) {
  const uint64_t esp = c->r[4];
  const uint32_t sp = (uint32_t)esp;
  w32_wr32(sp - 4, o);
  w32_wr32(sp - 8, BACK);
  c->r[4] = sp - 8;
  c->r[1] = list;
  leave();
  RC_WFN(scene_gather)(c);  // (and its children by the native one again)
  enter();
  c->r[4] = esp;
}
static int outside(rc_ctx *c, uint32_t g, uint32_t o) {  // the object's sphere is out of the picture
  const uint64_t edi = c->r[7];
  c->r[0] = o, c->r[7] = g;
  method(c, RC_ADDR(sphere_outside), o, 0, 0);
  c->r[7] = edi;
  return (uint8_t)c->r[0];
}
// The game's own is to have this one: a class not known, a node that turns to the camera, a list with no room left
static inline int left_to_game(uint32_t g, uint32_t o) {
  const uint32_t what = what_is(rd(o)), list = g + RC_OFF(gatherer_list);
  return !(what & ASKED) || what & FACES_YOU || (what & DRAWN && rd(list + 4) == rd(list + 8));
}
static void gather(rc_ctx *c, uint32_t g, uint32_t o) {
  const uint32_t vtable = rd(o), what = what_is(vtable);
  if (left_to_game(g, o)) {
    gather_own(c, g, o);
    return;
  }
  if (what & DRAWN) {
    if (rd16(o + RC_OFF(object_flags)) & HIDDEN) return;
    if (!(what & ON_SCREEN) && rd8(o + RC_OFF(object_sphere_tested)) && outside(c, g, o)) return;
    const uint32_t list = g + RC_OFF(gatherer_list), n = rd(list + 4);
    w32_wr32(rd(list) + 4 * n, o);
    w32_wr32(list + 4, n + 1);
    const uint32_t view = rd(g + RC_OFF(gatherer_view));
    method(c, METHOD(vtable, object_gathered), o, &view, 1);
    return;
  }
  if (!(what & NODE) || f32(o + RC_OFF(object_sphere))[3] == 0) return;
  if (rd16(o + RC_OFF(node_children_used))) touch(rd(o + RC_OFF(node_children)));
  for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
    const uint32_t child = rd(rd(o + RC_OFF(node_children)) + 4 * i);
    if (!child) continue;
    touch(child + RC_OFF(object_flags));
    if (rd16(child + RC_OFF(object_flags)) & (HIDDEN | LEFT_OUT)) continue;
    touch(child + RC_OFF(node_children_used));
    gather(c, g, child);
  }
}
static void way_of_gather(rc_ctx *c, way *w, uint32_t g, uint32_t o) {
  const uint32_t what = what_is(rd(o));
  if (!(what & ASKED) || what & FACES_YOU) {
    way_put(w, UNKNOWN);
  } else if (what & DRAWN) {
    if (rd16(o + RC_OFF(object_flags)) & HIDDEN) return;
    if (what & ON_SCREEN || !rd8(o + RC_OFF(object_sphere_tested)) || !outside(c, g, o)) way_put(w, o);
  } else if (what & NODE && f32(o + RC_OFF(object_sphere))[3] != 0) {
    for (uint32_t i = 0; i < rd16(o + RC_OFF(node_children_used)); i++) {
      const uint32_t child = rd(rd(o + RC_OFF(node_children)) + 4 * i);
      if (child && !(rd16(child + RC_OFF(object_flags)) & (HIDDEN | LEFT_OUT))) way_of_gather(c, w, g, child);
    }
  }
}
void RC_FN(scene_gather)(rc_ctx *c) {
  const uint32_t g = (uint32_t)c->r[1], o = rd((uint32_t)c->r[4] + 4), list = g + RC_OFF(gatherer_list);
  if (mode() == W32_NATIVE && o && !left_to_game(g, o)) {
    enter();
    gather(c, g, o);
    leave();
    w32_guest_ret(c, (uint32_t)c->r[0], 4);
    return;
  }
  static __thread int inside;
  way w = {0};
  const uint32_t n = rd(list + 4);
  const int compare = mode() == W32_BOTH && !inside && o;
  if (compare) {
    rc_ctx was = *c;
    way_of_gather(c, &w, g, o);
    *c = was, inside = 1;
  }
  RC_WFN(scene_gather)(c);
  if (compare) {
    inside = 0;
    for (uint32_t k = n; k < rd(list + 4); k++) way_come(&w, rd(rd(list) + 4 * k));
    way_done(&w, "what is there to draw");
  }
}
