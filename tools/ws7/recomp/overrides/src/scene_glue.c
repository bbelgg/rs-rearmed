// Override module `scene`: the Mac game's walks through its scene, native, on arm64 Linux (busy.h; docs/linux/ARM64.md
// "Libraries"). Learn & Play's are win-x86/shims/win32_scene.c, which says what the scene is. In a song on an x86-64
// PC they were an eighth of the game's thread, and their translation has a fence at every read and write.
//
// The Mac's compiler inlined other parts than Windows': the products of transforms are in object_place and
// mesh_sphere, the planes in scene_gather. Its sums are in single precision, each rounded. They are done here as
// plain sums first. When one comes out as no number, it is done again in the order of the game's instructions
// (`exactly`), as which of two NaNs is passed on goes by that order.
//
// The order of the visits is the game's, and so is each method of a class: an animation's step, a property's, a
// modifier's, a collision object's are called as the engine calls them. Three things are not called:
//   * a method that is one of the functions here: it is gone on with natively
//   * a method that does nothing (shape_of: NOTHING), which many classes have
//   * a method that only says its class or a number (PLACE, NUMBER): the answer is read from its code, once
//
// RS_NATIVE_SCENE=0: the game's own, all of it. =check: the game's own goes, and is held to the native sums, the
// native look-up of a property, and what the native gathering would have listed.
//
// Memory order: busy.h's, a stretch between two calls of the game's code is one step to another thread. What is written
// in one is where objects stand, their spheres, and the list of what to draw. The original writes each of those in
// several pieces, with nothing that says it is whole, so no thread can go by them alone. The ones that work beside this
// one, on a mesh's modifiers, get their work and give it back in those very calls (mesh_modifiers_begin, _end), under
// a lock and a semaphore (0x100f8cdc0). The list's count is written after its entry, as in the game.
#include "busy.h"
#include "rc_rt.h"
#include "rc_sse.h"

static busy_part part = {"RS_NATIVE_SCENE", "the walks through the scene", -1};

#define P(a) ((void *)(uintptr_t)(a))
#define G(p) ((uint64_t)(uintptr_t)(p))
static inline uint64_t r64(uint64_t a) { return *(const uint64_t *)P(a); }
static inline uint32_t r32(uint64_t a) { return *(const uint32_t *)P(a); }
static inline uint32_t r16(uint64_t a) { return *(const uint16_t *)P(a); }
static inline uint32_t r8(uint64_t a) { return *(const uint8_t *)P(a); }
static inline float *f32(uint64_t a) { return (float *)P(a); }

// --- the sums -------------------------------------------------------------------------------------------------------
#define SUM static inline __attribute__((always_inline))
SUM float add(float a, float b, int exactly) { return exactly ? rc_xnanf(a + b, a, b) : a + b; }
SUM float sub(float a, float b, int exactly) { return exactly ? rc_xnanf(a - b, a, b) : a - b; }
SUM float mul(float a, float b, int exactly) { return exactly ? rc_xnanf(a * b, a, b) : a * b; }
SUM float div_(float a, float b, int exactly) { return exactly ? rc_xnanf(a / b, a, b) : a / b; }
SUM int nan_in(const float *v, int n) {
  int no = 0;
  for (int k = 0; k < n; k++) no |= v[k] != v[k];
  return no;
}

// A transform is thirteen floats: a turn of nine, a place, a size. w = l, then p
enum { PLACED = 9, SIZE = 12, TRANSFORM = 13 };
static __attribute__((noinline)) void transform_exactly(float *w, const float *l, const float *p) {
  // The turn's products by the instructions' first operands: the parent's for the 4th, 7th and 8th, else l's
  for (int k = 0; k < 9; k++) {
    const int row = k / 3 * 3, of_p = k == 3 || k == 6 || k == 7;
    float m[3];
    for (int i = 0; i < 3; i++) {
      const float a = l[3 * i + k % 3], b = p[row + i];
      m[i] = of_p ? mul(b, a, 1) : mul(a, b, 1);
    }
    const float two = add(m[1], m[0], 1);
    w[k] = k == 8 ? add(two, m[2], 1) : add(m[2], two, 1);
  }
  for (int k = 0; k < 3; k++) {
    const float *b = p + 3 * k, *a = l + PLACED;
    const float two = add(mul(b[1], a[1], 1), mul(b[0], a[0], 1), 1);
    const float q = add(k == 2 ? mul(a[2], b[2], 1) : mul(b[2], a[2], 1), two, 1);
    w[PLACED + k] = add(p[PLACED + k], mul(q, p[SIZE], 1), 1);
  }
  w[SIZE] = mul(l[SIZE], p[SIZE], 1);
}
static inline void transform_times(float *out, const float *l, const float *p) {
  rc_vf4 l0, l1, l2;
  float w[TRANSFORM];
  memcpy(&l0, l, 16), memcpy(&l1, l + 3, 16), memcpy(&l2, l + 6, 16);
  for (int k = 0; k < 9; k += 3) {  // (the fourth lane is written over)
    const rc_vf4 r = l0 * p[k] + l1 * p[k + 1] + l2 * p[k + 2];
    memcpy(w + k, &r, 16);
  }
  const float x = l[PLACED], y = l[PLACED + 1], z = l[PLACED + 2];
  for (int k = 0; k < 3; k++)
    w[PLACED + k] = p[PLACED + k] + (p[3 * k] * x + p[3 * k + 1] * y + p[3 * k + 2] * z) * p[SIZE];
  w[SIZE] = l[SIZE] * p[SIZE];
  if (__builtin_expect(nan_in(w, TRANSFORM), 0)) transform_exactly(w, l, p);
  memcpy(out, w, sizeof w);
}

// A sphere is a middle and a radius. The mesh's own, moved by its transform
SUM void sphere_moved_(float *out, const float *s, const float *t, int exactly) {
  for (int k = 0; k < 3; k++) {
    float m[3];
    for (int i = 0; i < 3; i++) m[i] = k == 2 ? mul(s[i], t[6 + i], exactly) : mul(t[3 * k + i], s[i], exactly);
    const float q = add(m[2], add(m[1], m[0], exactly), exactly);
    out[k] = add(mul(q, t[SIZE], exactly), t[PLACED + k], exactly);
  }
  out[3] = mul(t[SIZE], s[3], exactly);
}
static inline void sphere_moved(float *out, const float *s, const float *t) {
  float r[4];
  sphere_moved_(r, s, t, 0);
  if (__builtin_expect(nan_in(r, 4), 0)) sphere_moved_(r, s, t, 1);
  memcpy(out, r, sizeof r);
}
// s: the smallest sphere that holds both; `little`: what is no distance
SUM void sphere_with_(float *s, const float *o, float little, int exactly) {
  const float dx = sub(s[0], o[0], exactly), dy = sub(s[1], o[1], exactly), dz = sub(s[2], o[2], exactly);
  const float apart2 = add(mul(dz, dz, exactly), add(mul(dy, dy, exactly), mul(dx, dx, exactly), exactly), exactly);
  const float wider = sub(o[3], s[3], exactly), wider2 = mul(wider, wider, exactly), was = s[3];
  if (wider >= 0) {
    if (wider2 >= apart2) {  // s is inside o
      memcpy(s, o, 16);
      return;
    }
  } else if (!(apart2 > wider2)) {
    return;  // o is inside s (or there is no telling: s stays)
  }
  const float apart = apart2 != apart2 ? apart2 : __builtin_sqrtf(apart2);
  if (apart > little) {
    const float k = div_(sub(apart, wider, exactly), add(apart, apart, exactly), exactly);
    s[0] = add(mul(dx, k, exactly), o[0], exactly);
    s[1] = add(mul(dy, k, exactly), o[1], exactly);
    s[2] = add(mul(dz, k, exactly), o[2], exactly);
  }
  s[3] = mul(add(add(apart, o[3], exactly), was, exactly), 0.5f, exactly);
}
static inline void sphere_with(float *s, const float *o, float little) {
  float r[4], from[4];
  memcpy(r, s, 16), memcpy(from, o, 16);
  sphere_with_(r, from, little, 0);
  if (__builtin_expect(nan_in(r, 4), 0)) memcpy(r, s, 16), sphere_with_(r, from, little, 1);
  memcpy(s, r, 16);
}

// --- the game's methods ---------------------------------------------------------------------------------------------
// What a function of the game's comes to, by its instructions. Most methods asked for in a walk only answer: a class,
// the kind of a property. They are the same for as long as the game runs, so each is read once.
// CALL: to be called. NOTHING: it returns at once. NUMBER, PLACE: it answers a number, an address in the image
enum { CALL, NOTHING, NUMBER, PLACE };
#define ANSWER(shape) ((uint32_t)(shape))
#define SHAPE(shape) ((int)((shape) >> 32 & 3))
#define IMAGE_LO 0x100000000ull
static __attribute__((noinline)) uint64_t shape_read(uint64_t fn, uint64_t at, uint64_t *keep) {
  const uint8_t *code = P(fn);
  static const uint8_t frame[4] = {0x55, 0x48, 0x89, 0xe5};  // push rbp; mov rbp, rsp
  uint64_t shape = CALL;
  int32_t n;
  if (at + 16 <= RC_TARGET_TEXT_HI - RC_TARGET_TEXT_LO && !memcmp(code, frame, 4)) {
    code += 4;
    if (code[0] == 0x5d && code[1] == 0xc3) {  // pop rbp; ret
      shape = (uint64_t)NOTHING << 32;
    } else if (code[0] == 0x31 && code[1] == 0xc0 && code[2] == 0x5d && code[3] == 0xc3) {  // xor eax, eax
      shape = (uint64_t)NUMBER << 32;
    } else if (code[0] == 0xb8 && code[5] == 0x5d && code[6] == 0xc3) {  // mov eax, n
      memcpy(&n, code + 1, 4);
      shape = (uint64_t)NUMBER << 32 | (uint32_t)n;
    } else if (code[0] == 0x48 && code[1] == 0x8d && code[2] == 0x05 && code[7] == 0x5d && code[8] == 0xc3) {
      memcpy(&n, code + 3, 4);  // lea rax, [rip + n]
      const uint64_t to = fn + 11 + (uint64_t)(int64_t)n - RC_A(IMAGE_LO);
      if (to <= 0xffffffffu) shape = (uint64_t)PLACE << 32 | to;
    }
  }
  __atomic_store_n(keep, at << 34 | shape, __ATOMIC_RELAXED);
  return shape;
}
static inline uint64_t shape_of(uint64_t fn) {
  // where in the code, 30 bits; the shape, 2; its answer, 32. (0: the first of the code, CALL)
  static uint64_t kept[256];
  const uint64_t at = fn - RC_A(RC_TARGET_TEXT_LO);
  if (__builtin_expect(at >= RC_TARGET_TEXT_HI - RC_TARGET_TEXT_LO, 0)) return CALL;
  uint64_t *keep = &kept[fn >> 4 & 255], k = __atomic_load_n(keep, __ATOMIC_RELAXED);
  return __builtin_expect(k >> 34 == at, 1) ? k & 0x3ffffffffull : shape_read(fn, at, keep);
}

// On the game's stack: a frame that keeps it a multiple of 16 at a call, as the game's own functions do. ENTER once
// the arguments are read, LEAVE before the return. READ in the place of ENTER where the function writes nothing of the
// game's before its first call: the fence at the entry puts what was written before in front of what is written here,
// and what was read before has its own behind it.
#define READ(c) ((c)->r[4] -= 8)
#define ENTER(c) do { READ(c); busy_enter(); } while (0)
#define LEAVE(c) do { busy_leave(); (c)->r[4] += 8; } while (0)
#define METHOD(o, name) r64(r64(o) + 8 * RC_SLOT(name))
// (the place a call says it is from: inside the function it stands in)
#define FROM(name) (RC_ADDR(name) + 4)
static inline void call(rc_ctx *c, uint64_t fn, uint64_t from) {
  busy_leave();
  busy_call(c, fn, from);
  busy_enter();
}
static inline void method(rc_ctx *c, uint64_t fn, uint64_t o, uint64_t a, uint64_t from) {
  if (SHAPE(shape_of(fn))) return;
  c->r[7] = o, c->r[6] = a;
  call(c, fn, from);
}
static inline void method_at(rc_ctx *c, uint64_t fn, uint64_t o, uint32_t time, uint64_t from) {
  if (SHAPE(shape_of(fn))) return;
  c->r[7] = o, c->x[0] = (rc_v128){time, 0};
  call(c, fn, from);
}

// --- the update -----------------------------------------------------------------------------------------------------
// What animates the object's properties (materials, textures and the like), then what animates the object
static void animate(rc_ctx *c, uint64_t o, int properties, uint32_t time) {
  if (properties)
    for (uint64_t at = r64(o + RC_OFF(object_properties)); at;) {
      const uint64_t p = r64(at + RC_OFF(list_item_value));
      at = r64(at);
      if (p && r64(p + RC_OFF(object_controllers)))
        method_at(c, METHOD(p, property_animate), p, time, FROM(object_animate));
    }
  for (uint64_t k = r64(o + RC_OFF(object_controllers)); k; k = r64(k + RC_OFF(controller_next)))
    method_at(c, METHOD(k, controller_step), k, time, FROM(object_animate));
}
static inline void animate_in(rc_ctx *c, uint64_t o, uint64_t process) {
  if (r8(process + RC_OFF(update_animate))) animate(c, o, 1, r32(process + RC_OFF(update_time)));
}

// Where the object stands in the world; what collides follows it
static inline void placed(float *world, uint64_t o) {
  const uint64_t parent = r64(o + RC_OFF(object_parent));
  const float *local = f32(o + RC_OFF(object_local));
  if (parent) transform_times(world, local, f32(parent + RC_OFF(object_world)));
  else memcpy(world, local, 4 * TRANSFORM);
}
static void place(rc_ctx *c, uint64_t o) {
  placed(f32(o + RC_OFF(object_world)), o);
  const uint64_t k = r64(o + RC_OFF(object_collision));
  if (k) method(c, METHOD(k, collision_follow), k, 0, FROM(object_place));
}
static inline void place_by_class(rc_ctx *c, uint64_t o, uint64_t from) {
  const uint64_t fn = METHOD(o, object_place);
  if (__builtin_expect(fn == RC_GA(object_place), 1)) place(c, o);
  else method(c, fn, o, 0, from);
}
static inline void sphere_place(uint64_t o) {
  if (!r8(o + RC_OFF(mesh_sphere_fixed)))
    sphere_moved(f32(o + RC_OFF(object_sphere)), f32(o + RC_OFF(mesh_model_sphere)), f32(o + RC_OFF(object_world)));
}
static inline void sphere_by_class(rc_ctx *c, uint64_t o, uint64_t from) {
  const uint64_t fn = METHOD(o, object_sphere);
  if (fn == RC_GA(mesh_sphere)) sphere_place(o);
  else method(c, fn, o, 0, from);
}

// What changes a mesh's streams (skinning and the like) works in steps, and has a list of those it begins something at
// and one of those it has to be done at
#define ANY_STEP 0x8000u
#define STEP_UPDATE 0x8010u  // (two steps of the update)
#define STEP_AFTER 0x8020u
typedef struct {
  uint32_t unused;
  uint16_t at, until;
  uint64_t process;
} step;
static inline int has_step(uint64_t list, uint32_t want) {
  const uint32_t n = r32(list + 12);
  const uint64_t steps = r64(list);
  for (uint32_t i = 0; i < n; i++)
    if (r16(steps + 2 * (uint64_t)i) == want) return 1;
  return 0;
}
static inline int in_use(uint64_t mesh, uint32_t i) { return r8(mesh + RC_OFF(mesh_modifiers_on)) >> (i & 31) & 1; }
static inline uint64_t modifier(uint64_t mesh, uint32_t i) {
  return r64(mesh + RC_OFF(mesh_modifiers) + 8 * (uint64_t)i);
}
static inline void complete(rc_ctx *c, uint64_t m, uint64_t mesh, uint64_t s, uint64_t from) {
  c->r[2] = s;
  method(c, METHOD(m, modifier_complete), m, mesh, from);
}
static void modifiers_step(rc_ctx *c, uint64_t mesh, uint64_t s) {
  uint32_t n = r8(mesh + RC_OFF(mesh_modifiers_used));
  for (uint32_t i = 0; i < n; i++) {
    if (!in_use(mesh, i)) continue;
    const uint64_t m = modifier(mesh, i), a = m + RC_OFF(modifier_submits), b = m + RC_OFF(modifier_completes);
    const uint32_t at = r16(s + 4);
    if (at == ANY_STEP ? !r32(a + 12) : !has_step(a, at)) continue;
    const uint32_t until = r16(s + 6);
    if (until == ANY_STEP ? !r32(b + 12) : !has_step(b, until)) continue;
    complete(c, m, mesh, s, FROM(mesh_modifiers_step));
    n = r8(mesh + RC_OFF(mesh_modifiers_used));
  }
}
static void modifiers_end(rc_ctx *c, uint64_t mesh) {
  step s = {0, ANY_STEP, 0, 0};
  for (uint32_t i = 0; i < r8(mesh + RC_OFF(mesh_modifiers_used)); i++) {
    if (!in_use(mesh, i)) continue;
    const uint64_t m = modifier(mesh, i), list = m + RC_OFF(modifier_completes);
    if (has_step(list, STEP_UPDATE)) s.until = STEP_UPDATE, complete(c, m, mesh, G(&s), FROM(mesh_modifiers_end));
    if (has_step(list, STEP_AFTER)) s.until = STEP_AFTER, complete(c, m, mesh, G(&s), FROM(mesh_modifiers_end));
  }
}
static inline int submit(rc_ctx *c, uint64_t m, uint64_t mesh, step *s, uint32_t at, uint64_t tasks) {
  s->at = (uint16_t)at;
  c->r[7] = m, c->r[6] = mesh, c->r[2] = G(s), c->r[1] = tasks;
  call(c, METHOD(m, modifier_submit), FROM(mesh_modifiers_begin));
  return (uint8_t)c->r[0] != 0;
}
static void tasks_go(rc_ctx *c, uint64_t tasks, uint32_t at, const step *s) {
  c->r[7] = tasks, c->r[6] = at << 16 | s->until, c->r[2] = s->until == ANY_STEP ? 0xffff0000u : 0xffffffffu;
  call(c, RC_GA(mesh_tasks_go), FROM(mesh_modifiers_begin));
}
static void modifiers_begin(rc_ctx *c, uint64_t mesh, uint64_t process) {
  const uint64_t tasks = r64(process + RC_OFF(update_tasks));
  step s = {0, 0, ANY_STEP, process};
  if (!r8(process + RC_OFF(update_modifiers))) return;
  int update = 0, after = 0;
  for (uint32_t i = 0, n = r8(mesh + RC_OFF(mesh_modifiers_used)); i < n; i++) {
    if (!in_use(mesh, i)) continue;
    const uint64_t m = modifier(mesh, i), list = m + RC_OFF(modifier_submits);
    if (has_step(list, STEP_UPDATE)) update |= submit(c, m, mesh, &s, STEP_UPDATE, tasks);
    if (has_step(list, STEP_AFTER)) after |= submit(c, m, mesh, &s, STEP_AFTER, tasks);
  }
  if (update) tasks_go(c, tasks, STEP_UPDATE, &s);
  if (after) tasks_go(c, tasks, STEP_AFTER, &s);
}

static void object_update(rc_ctx *c, uint64_t o, uint64_t process) {
  animate_in(c, o, process);
  place_by_class(c, o, FROM(object_update));
  sphere_by_class(c, o, FROM(object_update));
}
static void mesh_update(rc_ctx *c, uint64_t o, uint64_t process) {
  modifiers_end(c, o);
  animate_in(c, o, process);
  modifiers_begin(c, o, process);
  place_by_class(c, o, FROM(mesh_update));
  sphere_by_class(c, o, FROM(mesh_update));
}
static inline uint64_t child_of(uint64_t node, uint32_t i) {
  return r64(r64(node + RC_OFF(node_children)) + 8 * (uint64_t)i);
}
#define NODE_AT_REST 0x200u  // object_flags: neither the node nor anything below it is updated
static void node_update(rc_ctx *c, uint64_t o, uint64_t process) {
  if (r16(o + RC_OFF(object_flags)) & NODE_AT_REST) return;
  animate_in(c, o, process);
  place_by_class(c, o, FROM(node_update));
  float *s = f32(o + RC_OFF(object_sphere));
  s[3] = 0;
  for (uint32_t i = 0; i < r16(o + RC_OFF(node_children_used)); i++) {
    const uint64_t child = child_of(o, i);
    if (!child) continue;
    const uint64_t fn = METHOD(child, object_update);
    if (fn == RC_GA(node_update)) node_update(c, child, process);
    else if (fn == RC_GA(mesh_update)) mesh_update(c, child, process);
    else if (fn == RC_GA(object_update)) object_update(c, child, process);
    else method(c, fn, child, process, FROM(node_update));
    const float *k = f32(child + RC_OFF(object_sphere));
    if (k[3] == 0) continue;
    if (s[3] == 0) memmove(s, k, 16);
    else sphere_with(s, k, *f32(RC_GA(near_zero)));
  }
}

// --- what is there to draw ------------------------------------------------------------------------------------------
#define HIDDEN 0x1u  // object_flags
#define LEFT_OUT 0x400u
enum { DRAWN = 1, ON_SCREEN = 2, NODE = 4, FACES_YOU = 8, KNOWN = 16 };
static uint32_t what_is_class(uint64_t class) {
  uint32_t what = 0;
  for (; class; class = r64(class + RC_OFF(class_parent)))
    what |= class == RC_GA(class_drawn)       ? DRAWN
            : class == RC_GA(class_on_screen) ? ON_SCREEN
            : class == RC_GA(class_node)      ? NODE
            : class == RC_GA(class_faces_you) ? FACES_YOU
                                              : 0;
  return what;
}
// What the object is: the game asks for its class up to four times, and goes through the class's parents each time. The
// records of the classes are written before the game's main begins, so that is done once for each here
static uint32_t what_is(rc_ctx *c, uint64_t o) {
  static uint64_t kept[64];  // {the method that answers, what}
  const uint64_t fn = METHOD(o, object_class), shape = shape_of(fn);
  if (__builtin_expect(SHAPE(shape) != PLACE, 0)) {
    method(c, fn, o, 0, FROM(scene_gather));
    return what_is_class(SHAPE(shape) == CALL ? c->r[0] : ANSWER(shape));
  }
  uint64_t *keep = &kept[fn >> 4 & 63], k = __atomic_load_n(keep, __ATOMIC_RELAXED);
  if (__builtin_expect(k >> 8 != fn, 0)) {
    k = fn << 8 | KNOWN | what_is_class(RC_A(IMAGE_LO) + ANSWER(shape));
    __atomic_store_n(keep, k, __ATOMIC_RELAXED);
  }
  return (uint32_t)k & 0xff;
}
// The object's sphere is out of the picture: beyond one of two planes. (What is no number is not.)
static int outside(uint64_t g, uint64_t o) {
  const float *s = f32(o + RC_OFF(object_sphere)), *p = f32(g + RC_OFF(gatherer_planes));
  for (int k = 0; k < 2; k++, p += 5)
    if (-s[3] >= p[0] * s[0] + p[1] * s[1] + p[2] * s[2] - p[3]) return 1;
  return 0;
}

// =check: what would be listed, in its order, worked out before the game's own goes. A walk can't be run twice, as each
// object listed is told so; one that changes the scene then makes the two differ, and nothing is wrong. `unknown`: a
// node that turns to the camera was on the way, or there was no memory for it
typedef struct { uint32_t n, room; int unknown; uint64_t *o; } way;
static void way_put(way *w, uint64_t o) {
  if (w->n == w->room) {
    uint64_t *more = realloc(w->o, 8 * (size_t)(w->room = w->room ? 2 * w->room : 1024));
    if (!more) {
      w->room = w->n, w->unknown = 1;
      return;
    }
    w->o = more;
  }
  w->o[w->n++] = o;
}
// The game's own does it, for one object, and comes back here for each of its children
static void gather_own(rc_ctx *c, uint64_t g, uint64_t o) {
  const uint64_t back = RC_A(FROM(scene_gather));
  c->r[4] -= 8;
  memcpy(P(c->r[4]), &back, 8);
  c->r[7] = g, c->r[6] = o;
  busy_leave();
  BUSY_GAMES(scene_gather, c);
  busy_enter();
}
static void gather(rc_ctx *c, uint64_t g, uint64_t o, way *w) {
  const uint32_t what = what_is(c, o);
  if (what & DRAWN && !(r16(o + RC_OFF(object_flags)) & HIDDEN)) {
    if (!(what & ON_SCREEN) && r8(o + RC_OFF(object_sphere_tested)) && outside(g, o)) return;
    if (w) {
      way_put(w, o);
      return;
    }
    const uint64_t list = g + RC_OFF(gatherer_list);
    const uint32_t n = r32(list + 8);
    if (n == r32(list + 12)) {  // no room left
      gather_own(c, g, o);
      return;
    }
    *(uint64_t *)P(r64(list) + 8 * (uint64_t)n) = o;
    __atomic_store_n((uint32_t *)P(list + 8), n + 1, __ATOMIC_RELEASE);
    const uint64_t fn = METHOD(o, object_gathered);
    method(c, fn, o, r64(g + RC_OFF(gatherer_view)), FROM(scene_gather));
    return;
  }
  if (!(what & NODE)) return;
  if (what & FACES_YOU) {
    if (w) w->unknown = 1;
    else gather_own(c, g, o);
    return;
  }
  if (f32(o + RC_OFF(object_sphere))[3] == 0) return;
  uint32_t n = r16(o + RC_OFF(node_children_used));
  for (uint32_t i = 0; i < n; i++) {
    const uint64_t child = child_of(o, i);
    if (!child || r16(child + RC_OFF(object_flags)) & (HIDDEN | LEFT_OUT)) continue;
    gather(c, g, child, w);
    n = r16(o + RC_OFF(node_children_used));
  }
}

// What a node is told, its children are
static void node_gathered(rc_ctx *c, uint64_t o, uint64_t view) {
  uint32_t n = r16(o + RC_OFF(node_children_used));
  for (uint32_t i = 0; i < n; i++) {
    const uint64_t child = child_of(o, i);
    if (!child || r16(o + RC_OFF(object_flags)) & HIDDEN) continue;
    const uint64_t fn = METHOD(child, object_gathered);
    if (fn == RC_GA(node_gathered)) node_gathered(c, child, view);
    else method(c, fn, child, view, FROM(node_gathered));
    n = r16(o + RC_OFF(node_children_used));
  }
}
static void node_drawn(rc_ctx *c, uint64_t o) {
  if (r16(o + RC_OFF(object_flags)) & HIDDEN) return;
  uint32_t n = r16(o + RC_OFF(node_children_used));
  for (uint32_t i = 0; i < n; i++) {
    const uint64_t child = child_of(o, i);
    if (!child || r16(o + RC_OFF(object_flags)) & HIDDEN) continue;
    const uint64_t fn = METHOD(child, object_drawn);
    if (fn == RC_GA(node_drawn)) node_drawn(c, child);
    else method(c, fn, child, 0, FROM(node_drawn));
    n = r16(o + RC_OFF(node_children_used));
  }
}

// The first of the object's properties that is of that kind
static uint64_t property(rc_ctx *c, uint64_t o, uint32_t kind) {
  for (uint64_t at = r64(o + RC_OFF(object_properties)); at;) {
    const uint64_t p = r64(at + RC_OFF(list_item_value));
    at = r64(at);
    if (!p) continue;
    const uint64_t fn = METHOD(p, property_kind), shape = shape_of(fn);
    if (__builtin_expect(SHAPE(shape) != NUMBER, 0)) {
      c->r[7] = p;
      call(c, fn, FROM(object_property));
      if ((uint32_t)c->r[0] == kind) return p;
    } else if (ANSWER(shape) == kind) {
      return p;
    }
  }
  return 0;
}

// --- the game's functions for them ----------------------------------------------------------------------------------
static inline int native(void) { return __builtin_expect(busy_mode(&part) == BUSY_NATIVE, 1); }
#define compare() (busy_mode(&part) == BUSY_BOTH)

void RC_FN(object_animate)(rc_ctx *c) {
  if (!native()) {
    BUSY_GAMES(object_animate, c);
    return;
  }
  OV_ARGS_OF(object_animate, a, c);
  const uint64_t o = OV_U64(a);
  const int properties = OV_U32(a) & 0xff;
  const uint32_t time = (uint32_t)c->x[0][0];
  READ(c);
  animate(c, o, properties, time);
  LEAVE(c);
  ov_ret_void(c);
}

void RC_FN(object_property)(rc_ctx *c) {
  OV_ARGS_OF(object_property, a, c);
  const uint64_t o = OV_U64(a);
  const uint32_t kind = OV_U32(a);
  uint64_t p = 0;
  if (!native()) {
    if (compare()) {
      rc_ctx was = *c;
      ENTER(c);
      p = property(c, o, kind);
      LEAVE(c);
      *c = was;
    }
    BUSY_GAMES(object_property, c);
    if (compare()) busy_checked(&part, "a property", c->r[0] == p);
    return;
  }
  READ(c);
  p = property(c, o, kind);
  LEAVE(c);
  ov_ret_u64(c, p);
}

void RC_FN(object_place)(rc_ctx *c) {
  const uint64_t o = c->r[7];
  if (!native()) {
    float w[TRANSFORM];
    if (compare()) placed(w, o);
    BUSY_GAMES(object_place, c);
    if (compare()) busy_checked(&part, "an object's place", !memcmp(w, f32(o + RC_OFF(object_world)), sizeof w));
    return;
  }
  ENTER(c);
  place(c, o);
  LEAVE(c);
  ov_ret_void(c);
}

void RC_FN(sphere_with)(rc_ctx *c) {
  float *s = f32(c->r[7] + 4);  // (after a word of the engine's own)
  const float *o = f32(c->r[6] + 4);
  if (!native()) {
    float r[4];
    memcpy(r, s, 16);
    if (compare()) sphere_with(r, o, *f32(RC_GA(near_zero)));
    BUSY_GAMES(sphere_with, c);
    if (compare()) busy_checked(&part, "two spheres in one", !memcmp(r, s, 16));
    return;
  }
  busy_enter();
  sphere_with(s, o, *f32(RC_GA(near_zero)));
  busy_leave();
  ov_ret_void(c);
}

void RC_FN(mesh_sphere)(rc_ctx *c) {
  const uint64_t o = c->r[7];
  if (!native()) {
    float r[4];
    const int moved = compare() && !r8(o + RC_OFF(mesh_sphere_fixed));
    if (moved) sphere_moved(r, f32(o + RC_OFF(mesh_model_sphere)), f32(o + RC_OFF(object_world)));
    BUSY_GAMES(mesh_sphere, c);
    if (moved) busy_checked(&part, "a mesh's sphere", !memcmp(r, f32(o + RC_OFF(object_sphere)), 16));
    return;
  }
  busy_enter();
  sphere_place(o);
  busy_leave();
  ov_ret_void(c);
}

void RC_FN(scene_gather)(rc_ctx *c) {
  static _Thread_local int inside;
  const uint64_t g = c->r[7], o = c->r[6], list = g + RC_OFF(gatherer_list);
  if (native()) {
    ENTER(c);
    if (o) gather(c, g, o, NULL);
    LEAVE(c);
    ov_ret_void(c);
    return;
  }
  way w = {0};
  const uint32_t n = r32(list + 8);
  const int all = compare() && !inside && o;
  if (all) {
    rc_ctx was = *c;
    ENTER(c);
    gather(c, g, o, &w);
    LEAVE(c);
    *c = was, inside = 1;
  }
  BUSY_GAMES(scene_gather, c);
  if (all) {
    inside = 0;
    if (!w.unknown)
      busy_checked(&part, "what is there to draw",
                   r32(list + 8) - n == w.n && (!w.n || !memcmp(P(r64(list) + 8 * (uint64_t)n), w.o, 8 * (size_t)w.n)));
    free(w.o);
  }
}

// The rest is walks alone: the game's own, or the native one
#define WALK(name, enter, does)              \
  void RC_FN(name)(rc_ctx *c) {              \
    if (!native()) {                         \
      BUSY_GAMES(name, c);                   \
      return;                                \
    }                                        \
    const uint64_t o = c->r[7], a = c->r[6]; \
    (void)a;                                 \
    enter(c);                                \
    does;                                    \
    LEAVE(c);                                \
    ov_ret_void(c);                          \
  }
WALK(object_update, ENTER, object_update(c, o, a))
WALK(node_update, ENTER, node_update(c, o, a))
WALK(node_gathered, READ, node_gathered(c, o, a))
WALK(node_drawn, READ, node_drawn(c, o))
WALK(mesh_update, ENTER, mesh_update(c, o, a))
WALK(mesh_modifiers_step, READ, modifiers_step(c, o, a))
WALK(mesh_modifiers_end, READ, modifiers_end(c, o))
WALK(mesh_modifiers_begin, READ, modifiers_begin(c, o, a))
