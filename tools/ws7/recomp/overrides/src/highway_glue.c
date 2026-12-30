// Override module `highway`: what the Mac game's thread does around the note highway, native, on Linux (busy.h has the
// switch, RS_NATIVE_HIGHWAY). Learn & Play's are win-x86/shims/win32_highway.c. The Mac's compiler put three of its
// functions into their callers, so those are here as they stand there: the two counted references with the look-up of
// what a key has (highway_mesh_ref), and the step of a walk over a map of names (named_let_go).
//
// Each does the Mac game's sums, in single precision and in its order, and gives its bits. A sum that is no number is
// made as the game's processor makes it (rc_sse.h). The same reads and writes, and the same calls in their order.
//
// check compares what only answers, puts in order or can be put back: the picture's planes, a sphere out of the
// picture, the meshes from far to near, a beam of light. What calls methods or changes counts can't be done twice: that
// is the game's own then, and highway_test.c holds it.
//
// Memory order: the scene, its lists and the beams are the game's thread's own. The counts of references are atomic
// steps, as in the game, and the map of names is read and changed under its lock.
#include <math.h>

#include "busy_at.h"
#include "rc_ov.h"
#include "rc_sse.h"

static busy_part part = {"RS_NATIVE_HIGHWAY", "the note highway", -1};

// One operation of the game's: its result, a NaN as its processor makes it
static inline float add(float a, float b) { return rc_xnanf(a + b, a, b); }
static inline float sub(float a, float b) { return rc_xnanf(a - b, a, b); }
static inline float mul(float a, float b) { return rc_xnanf(a * b, a, b); }
static inline float quo(float a, float b) { return rc_xnanf(a / b, a, b); }
static inline float root(float a) { return rc_xnanf(__builtin_sqrtf(a), a, a); }
static inline float from_0_to_1(float v) {
  v = v > 0 ? v : 0;
  return v < 1 ? v : 1;
}

// An object that others hold counts them behind its vtable. Whoever takes the last one away has the object end itself.
static inline void hold(uint64_t o) {
  if (o) __atomic_add_fetch((uint32_t *)P(o + 8), 1, __ATOMIC_SEQ_CST);
}
static inline void let_go(rc_ctx *c, uint64_t o, uint64_t from) {
  if (o && !__atomic_sub_fetch((uint32_t *)P(o + 8), 1, __ATOMIC_SEQ_CST)) call(c, r64(r64(o) + 0x10), from, o, 0);
}

// --- the picture's planes -------------------------------------------------------------------------------------------
// Six planes bound what a camera sees: {a direction, how far along it}, by where the camera stands (a transform: a turn
// of nine floats, a place) and how it looks {left, right, top, bottom, near, far, a byte: without perspective}.
typedef struct { float n[3], d; } plane;
static inline plane through(const float *n, const float *q) {
  return (plane){{n[0], n[1], n[2]}, add(mul(n[2], q[2]), add(mul(n[1], q[1]), mul(n[0], q[0])))};
}
static inline float turned(float f) { return rc_f32(rc_u32f(f) ^ 0x80000000u); }
// (the game's sums, a sum's two terms and a product's two factors in its order, in case one is no number)
static plane side(const float *axis, const float *ahead, const float *place, float slope, int first, int inward) {
  const float k = quo(1, root(add(mul(slope, slope), 1))), s = mul(slope, k);
  float n[3];
  for (int i = 0; i < 3; i++) {
    const float a = i == 2 || first ? mul(k, axis[i]) : mul(axis[i], k);
    if (first) {  // (two of the three as a sum with the other sign)
      n[i] = i == 2 ? sub(a, mul(s, ahead[i])) : add(a, mul(turned(s), ahead[i]));
    } else {
      const float b = i == 2 ? mul(s, ahead[i]) : mul(ahead[i], s);
      n[i] = inward ? sub(a, b) : sub(b, a);
    }
  }
  return through(n, place);
}
static void planes_of(const float *t, const float *view, int straight, plane out[6]) {
  const float ahead[3] = {t[0], t[3], t[6]}, up[3] = {t[1], t[4], t[7]}, right[3] = {t[2], t[5], t[8]};
  const float *place = t + 9;
  float n[3], q[3];
  for (int i = 0; i < 3; i++) q[i] = add(i == 2 ? mul(ahead[i], view[4]) : mul(view[4], ahead[i]), place[i]);
  out[0] = through(ahead, q);
  for (int i = 0; i < 3; i++) n[i] = turned(ahead[i]);
  for (int i = 0; i < 3; i++) q[i] = add(i == 1 ? mul(ahead[i], view[5]) : mul(view[5], ahead[i]), place[i]);
  out[1] = through(n, q);
  if (!straight) {
    out[2] = side(right, ahead, place, view[0], 1, 0);
    out[3] = side(right, ahead, place, view[1], 0, 0);
    out[4] = side(up, ahead, place, view[2], 0, 0);
    out[5] = side(up, ahead, place, view[3], 0, 1);
    return;
  }
  for (int i = 0; i < 3; i++) q[i] = add(i == 2 ? mul(view[0], right[i]) : mul(right[i], view[0]), place[i]);
  out[2] = through(right, q);
  for (int i = 0; i < 3; i++) n[i] = turned(right[i]);
  for (int i = 0; i < 3; i++) q[i] = add(i == 1 ? mul(right[i], view[1]) : mul(view[1], right[i]), place[i]);
  out[3] = through(n, q);
  for (int i = 0; i < 3; i++) n[i] = turned(up[i]);
  for (int i = 0; i < 3; i++) q[i] = add(mul(view[2], up[i]), place[i]);
  out[4] = through(n, q);
  for (int i = 0; i < 3; i++) q[i] = add(i == 2 ? mul(view[3], up[i]) : mul(up[i], view[3]), place[i]);
  out[5] = through(up, q);
}
#define VIEW_STRAIGHT 0x18  // the byte
#define PLANE_AT(planes, k) ((planes) + 8 + 0x14 * (uint64_t)(k))
// (the planes, how it looks, the transform, whose floats begin 4 bytes on)
void RC_FN(frustum_planes)(rc_ctx *c) {
  const int m = busy_mode(&part);
  const uint64_t to = c->r[7], view = c->r[6];
  plane p[6];
  if (m == BUSY_OWN) {
    BUSY_GAMES(frustum_planes, c);
    return;
  }
  busy_enter();
  planes_of(P(c->r[2] + 4), P(view), r8(view + VIEW_STRAIGHT), p);
  if (m == BUSY_BOTH) {
    busy_leave();
    BUSY_GAMES(frustum_planes, c);
    int same = 1;
    for (int k = 0; k < 6; k++) same &= same_bits_or_nan((const float *)&p[k], P(PLANE_AT(to, k)), 4);
    busy_checked(&part, "the picture's planes", same);
    return;
  }
  for (int k = 0; k < 6; k++) memcpy(P(PLANE_AT(to, k)), &p[k], 16);
  busy_leave();
  ov_ret_void(c);
}

// --- what the highway shows -----------------------------------------------------------------------------------------
// (highway): what of its scene is in the picture: the camera's planes, then every object at the top that isn't hidden,
// with all below it (scene_gather, scene_glue.c)
#define HIDDEN 1u  // object_flags
void RC_FN(highway_gather)(rc_ctx *c) {
  if (busy_mode(&part) != BUSY_NATIVE) {
    BUSY_GAMES(highway_gather, c);
    return;
  }
  const uint64_t g = c->r[7];
  ENTER(c);
  const uint64_t camera = r64(g + RC_OFF(gatherer_camera)), view = camera + RC_OFF(camera_frustum);
  plane p[6];
  planes_of(P(camera + RC_OFF(object_world)), P(view), r8(view + VIEW_STRAIGHT), p);
  for (int k = 0; k < 6; k++) memcpy(P(PLANE_AT(g + RC_OFF(gatherer_picture_planes), k)), &p[k], 16);
  uint64_t v = r64(g + RC_OFF(gatherer_view));
  call(c, METHOD(v, view_begin), FROM(highway_gather), v, 0);
  for (uint64_t at = r64(g + RC_OFF(gatherer_roots)); at;) {
    const uint64_t o = r64(at + RC_OFF(list_item_value));
    at = r64(at);
    if (!(r8(o + RC_OFF(object_flags)) & HIDDEN)) call(c, RC_GA(scene_gather), FROM(highway_gather), g, o);
  }
  v = r64(g + RC_OFF(gatherer_view));
  call(c, METHOD(v, view_end), FROM(highway_gather), v, 0);
  LEAVE(c);
  ov_ret_void(c);
}

// (highway, object): whether the object's sphere is behind one of the picture's planes. The game works the planes out
// again for each object, though they come of nothing but where the camera stands and how it looks. So they are kept
// here, with those numbers, for as long as the numbers stay the same bits.
static inline int out_of(const plane p[6], const float *s) {
  for (int k = 0; k < 6; k++)
    if (-s[3] >= (p[k].n[2] * s[2] + (p[k].n[1] * s[1] + p[k].n[0] * s[0])) - p[k].d) return 1;
  return 0;
}
void RC_FN(highway_sphere_out)(rc_ctx *c) {
  static _Thread_local struct {
    int known;
    uint32_t from[12 + 7];
    plane p[6];
  } last;
  const int m = busy_mode(&part);
  if (m == BUSY_OWN) {
    BUSY_GAMES(highway_sphere_out, c);
    return;
  }
  busy_enter();
  const uint64_t camera = r64(c->r[7] + RC_OFF(gatherer_camera)), view = camera + RC_OFF(camera_frustum);
  uint32_t from[12 + 7];
  memcpy(from, P(camera + RC_OFF(object_world)), 48);
  memcpy(from + 12, P(view), 24);
  from[18] = r8(view + VIEW_STRAIGHT);
  if (!last.known || memcmp(from, last.from, sizeof from)) {
    planes_of((const float *)from, (const float *)(from + 12), (int)from[18], last.p);
    memcpy(last.from, from, sizeof from);
    last.known = 1;
  }
  const int out = out_of(last.p, P(c->r[6] + RC_OFF(object_sphere)));
  busy_leave();
  if (m == BUSY_BOTH) {
    BUSY_GAMES(highway_sphere_out, c);
    busy_checked(&part, "a sphere out of the picture", (uint8_t)c->r[0] == out);
    return;
  }
  ov_ret_u32(c, (uint32_t)out);
}

// --- the meshes from far to near ------------------------------------------------------------------------------------
// A quicksort of the list and of the numbers it goes by, the largest first: the engine's own, so that meshes as far
// away as each other come out in its order. The number in the middle of three:
static inline float middle(float a, float m, float b) {
  if (m > a) return b > m ? m : b > a ? b : a;
  return b > a ? a : b > m ? b : m;
}
static void sort(uint64_t *mesh, float *key, int32_t lo, int32_t hi) {
  while (lo < hi) {
    const float pivot = middle(key[lo], key[(lo + hi) >> 1], key[hi]);
    int32_t i = lo - 1, j = hi + 1;
    for (;;) {
      do j--; while (key[j] < pivot);
      do i++; while (key[i] > pivot);
      if (i >= j) break;
      const uint64_t m = mesh[i];
      const float k = key[i];
      mesh[i] = mesh[j], mesh[j] = m;
      key[i] = key[j], key[j] = k;
    }
    if (j == hi) {
      hi = j - 1;
    } else {
      sort(mesh, key, lo, j);
      lo = j + 1;
    }
  }
}
// (highway, the list, the first, the last)
void RC_FN(highway_sort)(rc_ctx *c) {
  static _Thread_local int inside;  // (the game's own calls itself)
  const int m = busy_mode(&part);
  const uint64_t list = c->r[6];
  const int32_t lo = (int32_t)c->r[2], hi = (int32_t)c->r[1];
  if (m == BUSY_OWN || inside) {
    BUSY_GAMES(highway_sort, c);
    return;
  }
  busy_enter();
  float *key = P(r64(c->r[7] + RC_OFF(highway_depths)));
  if (m == BUSY_NATIVE) {
    if (lo < hi) sort(P(r64(list)), key, lo, hi);
    busy_leave();
    ov_ret_void(c);
    return;
  }
  const size_t n = lo < hi && lo >= 0 ? (size_t)hi + 1 : 0;
  uint64_t *mesh = malloc(12 * n + 1);
  if (mesh && n) {
    memcpy(mesh, P(r64(list)), 8 * n), memcpy(mesh + n, key, 4 * n);
    sort(mesh, (float *)(mesh + n), lo, hi);
  }
  busy_leave();
  inside = 1;
  BUSY_GAMES(highway_sort, c);
  inside = 0;
  if (mesh && n)
    busy_checked(&part, "the meshes from far to near",
                 !memcmp(mesh, P(r64(list)), 8 * n) && same_bits_or_nan((const float *)(mesh + n), key, n));
  free(mesh);
}

// --- what is on at this time ----------------------------------------------------------------------------------------
// Four rows of lists of things with a beginning and an end; of each row the list asked for, and in it the last thing
// that has begun and hasn't ended: its own method runs it. The search goes from the end of a list to its beginning,
// one block after another, so some are fetched ahead.
static inline uint64_t timed_now(uint64_t list, float t) {  // where the list has it: 0 if nothing is on
  const uint64_t first = r64(list);
  const int32_t n = (int32_t)((r64(list + 8) - first) >> 3);
  for (int64_t k = (int64_t)n - 1; k >= 0; k--) {
    if (k >= 8) __builtin_prefetch(P(r64(first + 8 * (uint64_t)(k - 8)) + RC_OFF(timed_begin)));
    const uint64_t o = r64(first + 8 * (uint64_t)k);
    if (t >= rf(o + RC_OFF(timed_begin)) && rf(o + RC_OFF(timed_end)) > t) return o;
  }
  return 0;
}
// (this, what fades it out or 0, which list, the time@xmm0). The way there (a wait that is still running, things that
// aren't ready yet) is the game's own
#define FADE_TIME 1.5f  // 0x1004a173a
void RC_FN(timed_run)(rc_ctx *c) {
  const uint64_t self = c->r[7], fades = c->r[6];
  if (busy_mode(&part) != BUSY_NATIVE || rf(self + RC_OFF(timed_wait)) >= 0 || !r8(self + RC_OFF(timed_ready))) {
    BUSY_GAMES(timed_run, c);
    return;
  }
  const uint64_t whole = RC_GA(timed_whole);  // a byte: nothing fades, and the first list of each
  const float t = rc_f32((uint32_t)c->x[0][0]);
  const uint32_t asked = (uint32_t)c->r[2];
  ENTER(c);
  const uint32_t which = r8(whole) ? 0 : asked;
  const float left = fades ? from_0_to_1((rf(fades + RC_OFF(timed_fade_at)) - t) / FADE_TIME) : 1;
  for (uint64_t row = 0; row < 4; row++) {
    const uint64_t lists = self + RC_OFF(timed_rows) + 24 * row, first = r64(lists);
    if (row != 2 && which >= (uint64_t)((int64_t)(r64(lists + 8) - first) / 24)) continue;
    if (!row && r32(self) - 1 > 2) continue;  // (the first is for three of its kinds alone)
    const uint64_t o = timed_now(first + (row == 2 ? 0 : 24 * (uint64_t)which), t);
    if (!o) continue;
    c->x[0] = (rc_v128){rc_u32f(t), 0};
    c->x[1] = (rc_v128){rc_u32f((row == 0 || row == 3) && !r8(whole) ? left : 1), 0};
    call(c, METHOD(o, timed_run), FROM(timed_run), o, self);
  }
  LEAVE(c);
  ov_ret_void(c);
}

// --- what a key has -------------------------------------------------------------------------------------------------
// (table, mesh, ...): a mesh with a property of kind 14 gets its place in the table, by the property's number, and the
// place the first of the two references that the tree of them has for one key. The game holds both references and lets
// them go again before it writes the first; so does this, as the counts are other threads' too.
#define MESH_KEY 0xecfe0017u  // 0x100413f20
#define KEYED_KIND 14
enum { KEYED_NUMBER = 0x48, KEYED_PLACE = 0x40, KEYED_TABLE = 0x470, KEYED_EACH = 0x20, KEYED_REF = 0x18 };
void RC_FN(highway_mesh_ref)(rc_ctx *c) {
  if (busy_mode(&part) != BUSY_NATIVE) {
    BUSY_GAMES(highway_mesh_ref, c);
    return;
  }
  const uint64_t table = c->r[7], mesh = c->r[6];
  if (!mesh) {
    ov_ret_void(c);
    return;
  }
  ENTER(c);
  const uint64_t p = call(c, RC_GA(object_property), FROM(highway_mesh_ref), mesh, KEYED_KIND);
  if (p) {
    const uint64_t place = table + KEYED_TABLE + KEYED_EACH * (uint64_t)r16(p + KEYED_NUMBER);
    const uint64_t owner = r64(RC_GA(keyed_owner));
    if (owner) {
      uint64_t found = 0, o = 0;
      for (uint64_t at = r64(owner + RC_OFF(keyed_root)); at;) {  // the first that isn't less
        const int less = r32(at + RC_OFF(keyed_key)) < MESH_KEY;
        if (!less) found = at;
        at = r64(at + (less ? RC_OFF(keyed_more) : RC_OFF(keyed_less)));
      }
      if (found && r32(found + RC_OFF(keyed_key)) == MESH_KEY) {
        o = r64(found + RC_OFF(keyed_refs));
        hold(o);
        const uint64_t other = r64(found + RC_OFF(keyed_refs) + 8);
        hold(other);
        let_go(c, other, FROM(highway_mesh_ref));
        let_go(c, o, FROM(highway_mesh_ref));
      }
      w64(place + KEYED_REF, o);
    }
    w64(p + KEYED_PLACE, place);
  }
  LEAVE(c);
  ov_ret_void(c);
}

// --- a map of names -------------------------------------------------------------------------------------------------
// (this): an engine's map from a name to a counted reference: what nobody but the map holds is taken out. The map: {its
// methods, u32 how many rings, the rings, u32 how many entries}, an entry {the next in its ring, the name, the
// reference}. To find out which ring the walk is in, the game works out the name's hash at the end of each ring; here
// the ring is known. The game holds each reference as it asks how many there are (three, then, where somebody else has
// it); here that is asked without holding it, as the map's own keeps it.
enum { NAMED_MAP = 0x10, MAP_RINGS = 8, MAP_RING = 0x10, MAP_USED = 0x18, ENTRY_NAME = 8, ENTRY_REF = 0x10 };
enum { LOCK_BY = 0x40, LOCK_TIMES = 0x48 };  // the lock: a mutex, who has it, how many times
static uint32_t ring_of(uint64_t name, uint32_t rings) {
  uint32_t hash = 0;
  for (const int8_t *t = P(name); *t; t++) hash = 33 * hash + (uint32_t)(int32_t)*t;
  return hash % rings;
}
void RC_FN(named_let_go)(rc_ctx *c) {
  if (busy_mode(&part) != BUSY_NATIVE) {
    BUSY_GAMES(named_let_go, c);
    return;
  }
  const uint64_t map = c->r[7] + NAMED_MAP, lock = RC_GA(named_lock);
  ENTER(c);
  ((int (*)(uint64_t))P(r64(RC_GA(mutex_lock_at))))(lock);
  w64(lock + LOCK_BY, ((uint64_t (*)(void))P(r64(RC_GA(thread_self_at))))());
  w32(lock + LOCK_TIMES, r32(lock + LOCK_TIMES) + 1);
  for (uint32_t k = 0; k < r32(map + MAP_RINGS); k++) {
    for (uint64_t e = r64(r64(map + MAP_RING) + 8 * (uint64_t)k); e;) {
      const uint64_t name = r64(e + ENTRY_NAME), o = r64(e + ENTRY_REF), next = r64(e);
      e = next;
      if (!o || __atomic_load_n((const uint32_t *)P(o + 8), __ATOMIC_SEQ_CST) >= 2) continue;
      // (the first of that name in its ring: this entry, or one put in after it)
      uint64_t at = r64(map + MAP_RING) + 8 * (uint64_t)ring_of(name, r32(map + MAP_RINGS)), it;
      while ((it = r64(at)) && strcmp(P(name), P(r64(it + ENTRY_NAME)))) at = it;
      if (!it) continue;
      w64(at, r64(it));
      call(c, r64(r64(map) + 0x18), FROM(named_let_go), map, it);
      call(c, r64(r64(map) + 0x28), FROM(named_let_go), map, it);
      w32(map + MAP_USED, r32(map + MAP_USED) - 1);
    }
  }
  w32(lock + LOCK_TIMES, r32(lock + LOCK_TIMES) - 1);
  ((int (*)(uint64_t))P(r64(RC_GA(mutex_unlock_at))))(lock);
  LEAVE(c);
  ov_ret_void(c);
}

// --- the beams of light ---------------------------------------------------------------------------------------------
// One of the lights that go up from the stage and come down again: where its light is and how far it shines, how its
// beam is coloured, how thick and how bright it is by the music, by the time since it began. One that begins or ends
// now, or isn't made yet, is for the game's own.
enum {
  B_MADE = 0x18,     // a byte
  B_ON = 0x19,       // a byte
  B_LIGHT = 0x20,    // the engine's light: +0x9c where it is, +0xa8 how far it shines
  B_FROM = 0x28,     // three
  B_WAY = 0x34,      // three
  B_AT = 0x40,       // three
  B_BEGINS = 0x4c,
  B_TOP = 0x50,      // when it is the farthest up
  B_ENDS = 0x54,
  B_BRIGHT = 0x58,
  B_RUNS = 0x80,     // how fast its pattern goes
  B_NEAR = 0x84,     // how far it shines as it begins,
  B_BEATS = 0x88,    // how far at the most with the music,
  B_FAR = 0x8c,      // and at its top
  B_COLOUR = 0x90,   // a colour {..., +0x64 red, green, blue, ..., +0x78 how many times it was changed}
  B_PICTURE = 0x98,  // the numbers that go to its shader, each {..., +0x28 the number}
  B_PART = 0xa8,
  B_WIDTH = 0xb8,
  B_RUN = 0xc0,
  B_SEEN = 0xc8,
  B_REST = 0xd0,     // what the three below leave of one
  B_LOW = 0xd8,
  B_HIGH = 0xe0,
  B_MIDDLE = 0xe8,
  LIGHT_AT = 0x9c,
  LIGHT_FAR = 0xa8,
  COLOUR_IS = 0x64,
  COLOUR_CHANGES = 0x78,
  NUMBER = 0x28,
  LOUD = 0,          // how loud the music is, all of it and by its pitch, each to 100
  LOUD_LOW = 0x10,
  LOUD_MIDDLE = 0x14,
  LOUD_HIGH = 0x18,
  LOUD_BEAT = 0x5c,
  LOUD_WIDE = 0x78,
  // beam_numbers: the game's own numbers, in its data
  N_NEAR = 0,        // how far away a beam's light begins, at its top the farthest and the nearest
  N_NEAR_TOP = 4,
  N_NEAR_FROM = 8,
  N_THIN = 0x18,
  N_THICK = 0x1c,
  N_PICTURES = 0x40,
  N_PICTURES_TO = 0x44,
  N_WHITE = 0x48,    // three
};
static inline float between(float from, float to, float by) { return add(mul(sub(to, from), by), from); }
static inline void number(uint64_t beam, uint64_t which, float v) { wf(r64(beam + which) + NUMBER, v); }
// 0: this is for the game's own, and nothing has been written
static int beam(uint64_t b, uint64_t colour, uint64_t eye, uint64_t loud, float t, float by, float part_, float run) {
  static float (*volatile const sine)(float) = sinf, (*volatile const power)(float, float) = powf;
  static float (*volatile const down_to)(float) = floorf;
  const uint64_t numbers = RC_GA(beam_numbers);
  if (!r8(b + B_MADE)) return 0;
  const float begins = rf(b + B_BEGINS), top = rf(b + B_TOP), ends = rf(b + B_ENDS);
  const int on = r8(b + B_ON);
  if (t >= begins && begins >= 0 && ends > t && !on) return 0;
  if (ends >= 0 && t >= ends && on) return 0;
  if (!on) return 1;
  const float since = sub(t, begins), done = quo(since, sub(ends, begins));
  if (0 > done || done > 1) return 1;
  const float rises = quo(since, sub(top, begins)), risen = rises > 0 ? rises : 0, up = risen < 1 ? risen : 1;
  const int rising = 1 > risen;

  const uint64_t light = r64(b + B_LIGHT);
  float turn = 0;  // how far it is to its top, along a curve
  if (rising) {
    float d[3];
    for (uint64_t k = 0; k < 3; k++) d[k] = sub(rf(b + B_FROM + 4 * k), rf(eye + 4 * k));
    const float long2 = add(mul(d[2], d[2]), add(mul(d[1], d[1]), mul(d[0], d[0]))), along = root(long2);
    if (along > 1e-6f) {
      const float one = quo(1, along);
      for (int k = 0; k < 3; k++) d[k] = mul(d[k], one);
    } else {
      d[0] = d[2] = 0, d[1] = 1;
    }
    const float way[3] = {rf(b + B_WAY), rf(b + B_WAY + 4), rf(b + B_WAY + 8)};
    const float across = add(mul(d[2], way[2]), add(mul(d[1], way[1]), mul(d[0], way[0])));
    const float seen = power(rc_f32(rc_u32f(across) & 0x7fffffffu), 1.5f);
    turn = mul(add(sine(add(mul(0x1.921fb6p+2f, up), -0x1.921fb6p+0f)), 1), 0.5f);
    const float first = between(rf(numbers + N_NEAR), rf(numbers + N_NEAR_FROM), up);
    const float far = mul(mul(add(mul(sub(rf(numbers + N_NEAR_TOP), first), turn), first), seen), by);
    float at[3];
    for (uint64_t k = 0; k < 3; k++)
      at[k] = add(k == 2 ? mul(far, way[k]) : mul(way[k], far), rf(b + B_AT + 4 * k));
    memcpy(P(light + LIGHT_AT), at, 12), memcpy(P(b + B_AT), at, 12);
  }
  const uint64_t c = r64(b + B_COLOUR);
  uint32_t rgb[3];
  memcpy(rgb, P(r8(RC_GA(beams_white)) ? numbers + N_WHITE : colour), 12);
  memcpy(P(c + COLOUR_IS), rgb, 12);
  w32(c + COLOUR_CHANGES, r32(c + COLOUR_CHANGES) + 1);
  number(b, B_WIDTH, between(rf(numbers + N_THIN), rf(numbers + N_THICK), quo(rf(loud + LOUD_WIDE), 100)));

  float far = rf(b + B_FAR);
  if (rising) {
    const float from = between(rf(b + B_NEAR), far, up), beats = between(from, rf(b + B_BEATS), turn);
    far = between(from, beats, quo(rf(loud + LOUD_BEAT), 100));
  } else {
    const float down = from_0_to_1(quo(sub(t, top), sub(ends, top)));
    far = between(far, add(far, far), down);
  }
  wf(light + LIGHT_FAR, rc_f32(rc_u32f(far) & 0x7fffffffu));
  number(b, B_PICTURE, down_to(add(between(rf(numbers + N_PICTURES), rf(numbers + N_PICTURES_TO), run), 0.5f)));
  number(b, B_PART, part_);
  const float bright = rf(b + B_BRIGHT);
  // (the square root as pow gives it: of the least there is, the most there is)
  const float seen = part_ <= -INFINITY ? INFINITY : rc_f32(rc_u32f(root(part_)) & 0x7fffffffu);
  number(b, B_SEEN, mul(seen, add(mul(done, sub(0, bright)), bright)));
  number(b, B_RUN, add(mul(by, rf(b + B_RUNS)), rf(r64(b + B_RUN) + NUMBER)));

  float low, high, mid;
  if (r8(RC_GA(beams_mixed))) {
    const uint64_t mix = RC_GA(beams_mix);
    low = rf(mix), high = rf(mix + 4), mid = rf(mix + 8);
  } else {
    const float all = add(mul(quo(rf(loud + LOUD), 100), 0.5f), 0.5f);
    low = from_0_to_1(quo(rf(loud + LOUD_LOW), 100) * all);
    high = from_0_to_1(quo(rf(loud + LOUD_HIGH), 100) * all);
    mid = from_0_to_1(quo(rf(loud + LOUD_MIDDLE), 100) * all);
  }
  const float sum = (low + high) + mid, all = sum > 0 ? sum : 0;
  number(b, B_REST, all < 1 ? 1 - all : 0);
  number(b, B_LOW, low), number(b, B_HIGH, high), number(b, B_MIDDLE, mid);
  return 1;
}
// What a beam's step changes, for the check: put into V, or back from there, or (-1) compared
enum { BEAM_WORDS = 3 + 4 + 6 + 9 };
static int beam_words(uint64_t b, uint32_t *v, int back) {
  static const uint8_t numbers[9] = {B_PICTURE, B_PART, B_WIDTH, B_RUN, B_SEEN, B_REST, B_LOW, B_HIGH, B_MIDDLE};
  struct { uint64_t at, n; } of[3 + 9] = {{b + B_AT, 3}, {r64(b + B_LIGHT) + LIGHT_AT, 4},
                                          {r64(b + B_COLOUR) + COLOUR_IS, 6}};
  for (int k = 0; k < 9; k++) of[3 + k].at = r64(b + numbers[k]) + NUMBER, of[3 + k].n = 1;
  int same = 1;
  for (int k = 0; k < 12; v += of[k++].n) {
    if (back < 0) same &= same_bits_or_nan((const float *)v, P(of[k].at), (int)of[k].n);
    else if (back) memcpy(P(of[k].at), v, 4 * of[k].n);
    else memcpy(v, P(of[k].at), 4 * of[k].n);
  }
  return same;
}
// (the beam, a colour, where the eye is, the music; the time, how much of it has gone by, two numbers)
void RC_FN(beam_step)(rc_ctx *c) {
  const int m = busy_mode(&part);
  if (m == BUSY_OWN) {
    BUSY_GAMES(beam_step, c);
    return;
  }
  const uint64_t b = c->r[7];
  uint32_t was[BEAM_WORDS], native[BEAM_WORDS];
  const int made = r8(b + B_MADE);
  busy_enter();
  if (m == BUSY_BOTH && made) beam_words(b, was, 0);
  const int done = beam(b, c->r[6], c->r[2], c->r[1], rc_f32((uint32_t)c->x[0][0]), rc_f32((uint32_t)c->x[1][0]),
                        rc_f32((uint32_t)c->x[2][0]), rc_f32((uint32_t)c->x[3][0]));
  if (done && m == BUSY_BOTH) beam_words(b, native, 0), beam_words(b, was, 1);
  busy_leave();
  if (done && m == BUSY_NATIVE) {
    ov_ret_void(c);
    return;
  }
  BUSY_GAMES(beam_step, c);
  if (done) busy_checked(&part, "a beam of light", beam_words(b, native, -1));
}

// --- a line drawn through heights -----------------------------------------------------------------------------------
// Heights from -1 to 1 become a band in a mesh's vertices, two for each: how far along it is, and as much below as
// above.
enum {
  W_HEIGHTS = 0x10,
  W_COUNT = 0x18,
  W_MESH = 0x20,
  W_FOUND = 0x28,    // a property of the mesh, looked for the first time
  W_HALF = 0x30,     // half of how thick it is
  // what a stream is opened as
  O_REF = 8,         // {..., the stream, where the number of its part is}
  O_OFFSET = 0x10,
  O_DATA = 0x20,
  O_HOW = 0x28,
  R_PARTS = 0x30,    // a stream's parts, {from, how many} each
  R_OPEN = 0x62,
  PLACES = 0x30437,  // (three floats)
};
// from `at` to `end`, a vertex every `one` bytes
static void band(uint64_t at, uint64_t end, uint64_t one, const float *height, uint32_t of, float half, int calm) {
  const float count = (float)of;
  uint32_t k = 0;
  if (calm && one >= 12) {  // sixteen at a time, worked out side by side
    enum { MANY = 16 };
    for (; end - at >= 2 * MANY * one && end > at; k += MANY) {
      float h[MANY], along[MANY], low[MANY], high[MANY];
      memcpy(h, height + k, sizeof h);
      for (int j = 0; j < MANY; j++) along[j] = (float)(int32_t)(k + (uint32_t)j) / count;
      for (int j = 0; j < MANY; j++) h[j] = (h[j] + 1.0f) * 0.5f;
      for (int j = 0; j < MANY; j++) low[j] = h[j] - half, high[j] = h[j] + half;
      for (int j = 0; j < MANY; j++) {
        wf(at, along[j]), wf(at + 4, low[j]), wf(at + 8, 0), at += one;
        wf(at, along[j]), wf(at + 4, high[j]), wf(at + 8, 0), at += one;
      }
    }
  }
  for (; at != end; k++) {
    const float along = add(quo((float)k, count), 0), h = mul(add(height[k], 1), 0.5f);
    const float low = sub(h, half), high = add(h, half);
    wf(at, along), wf(at + 4, low), wf(at + 8, 0), at += one;
    wf(at, along), wf(at + 4, high), wf(at + 8, 0), at += one;
  }
}
void RC_FN(line_drawn)(rc_ctx *c) {
  const uint64_t self = c->r[7];
  if (busy_mode(&part) != BUSY_NATIVE || !r64(self + W_FOUND)) {
    BUSY_GAMES(line_drawn, c);
    return;
  }
  uint64_t opened[8] __attribute__((aligned(16)));
  const uint64_t out = G(opened);
  ENTER(c);
  c->r[2] = RC_GA(name_position), c->r[1] = 0, c->r[8] = PLACES, c->r[9] = 2;
  call(c, RC_GA(mesh_stream_open), FROM(line_drawn), out, r64(self + W_MESH));
  const uint64_t ref = r64(out + O_REF), data = r64(out + O_DATA);
  const uint32_t offset = r32(out + O_OFFSET);
  uint64_t stream = r64(ref + 8), at = 0, end = 0, method = METHOD(stream, stream_data_each);
  uint32_t each[4];
  for (int k = 0; k < 4; k++) {  // (the game asks each time)
    each[k] = (uint32_t)call(c, method, FROM(line_drawn), stream, 0);
    const uint32_t *range = P(r64(stream + R_PARTS) + 8 * (uint64_t)r16(r64(ref + 0x10)));
    if (k == 0) at = data + (each[0] * range[0] + offset);
    if (k == 2) end = data + ((range[0] + range[1]) * each[2] + offset);
  }
  const float half = rf(self + W_HALF);
  const uint32_t count = r32(self + W_COUNT);
  band(at, end, each[1], P(r64(self + W_HEIGHTS)), count, half, count && half - half == 0);
  if (data && (stream = r64(ref + 8)) && r8(stream + R_OPEN))
    call(c, METHOD(stream, stream_close), FROM(line_drawn), stream, r8(out + O_HOW));
  LEAVE(c);
  ov_ret_void(c);
}
