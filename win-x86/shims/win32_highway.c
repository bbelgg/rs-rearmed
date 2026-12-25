// What the game thread does around the note highway, native on Linux (docs/windows/DESIGN.md "Libraries"): small
// functions of the game's and the engine's that every frame of a song calls many times, on blocks all over the heap.
// What each does is the game's: the same reads and writes, and the same calls in their order. Where a function goes
// through a list, what comes next is fetched ahead by the trail of the scene's walks (win32_trail.h).
//
// LP_NATIVE_HIGHWAY=0: the game's own. =check: both, compared, for what only answers or puts in order: a mesh's stream,
// the meshes from far to near, a sphere out of the picture. What calls methods or changes counts can't be done twice:
// that is the game's own then, and highway_compare.c holds it.
//
// Memory order (arm64): as in win32_scene.c. The reads and writes are plain; enter() stands before a function's first
// write and leave() after its last read, and around every call of the game's code.
#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"
#include "win32_scene.h"
#include "win32_trail.h"

w32_native w32_native_highway = {"LP_NATIVE_HIGHWAY", "note highway", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline void enter(void) { w32_fence_write(); }
static inline void leave(void) { w32_fence_read(); }
static inline int mode(void) { return w32_native_mode(&w32_native_highway, 1); }
static inline void touch(uint32_t g) { w32_trail_note(g & ~63u); }  // it comes here: what came next is fetched

// --- a mesh's stream by what is in it ------------------------------------------------------------------------------
// A mesh has some streams of data (places, normals, colours, ...), each with one or more elements side by side. An
// element goes by its name, a string the engine keeps once, so that the pointers tell, and a number. The stream and
// the element of that name: 0 if there is none.
static inline int stream_find(uint32_t mesh, uint32_t name, uint32_t number, uint32_t *stream, uint32_t *element) {
  const uint32_t streams = rd(mesh + RC_OFF(mesh_streams_used));
  if (!streams) return 0;
  const uint32_t refs = rd(mesh + RC_OFF(mesh_streams));
  const uint64_t both = (uint64_t)number << 32 | rd(name);
  for (uint32_t i = 0; i < streams; i++) {
    const uint32_t ref = rd(refs + 4 * i), n = rd(rd(ref) + RC_OFF(stream_elements_used));
    if (!n) continue;
    const uint8_t *at = RC32_H(rd(ref + RC_OFF(stream_ref_names)));
    for (uint32_t k = 0; k < n; k++) {
      uint64_t v;
      memcpy(&v, at + 8 * (size_t)k, 8);
      if (v != both) continue;
      *stream = i, *element = k;
      return 1;
    }
  }
  return 0;
}
// (mesh@eax, where the name is, its number, the stream, the element), ret 0x10
void RC_WFN(mesh_stream_find)(rc_ctx *c);
void RC_FN(mesh_stream_find)(rc_ctx *c) {
  const int m = mode();
  if (!m) {
    RC_WFN(mesh_stream_find)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4], mesh = (uint32_t)c->r[0], out = rd(sp + 12), out2 = rd(sp + 16);
  uint32_t stream = ~0u, element = ~0u;
  const int found = stream_find(mesh, rd(sp + 4), rd(sp + 8), &stream, &element);
  if (m == W32_BOTH) {
    RC_WFN(mesh_stream_find)(c);
    w32_native_checked(&w32_native_highway, "a mesh's stream",
                       (uint8_t)c->r[0] == found && rd(out2) == element && (out == out2 || rd(out) == stream));
    return;
  }
  enter();
  w32_wr32(out, stream);
  w32_wr32(out2, element);
  leave();
  w32_guest_ret(c, ((found ? element : out) & ~0xffu) | (uint32_t)found, 0x10);
}

// --- what the highway shows ----------------------------------------------------------------------------------------
// A call of the game's code: registers as they stand, the arguments on the guest's stack, what it answers in eax
#define BACK 0xfffffff0u  // the return address of a call from native code (rc32_teb.c), where no code is
static inline uint32_t call(rc_ctx *c, uint32_t fn, uint32_t self, const uint32_t *a, int n) {
  const uint64_t esp = c->r[4];
  uint32_t sp = (uint32_t)esp;
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, BACK);
  c->r[4] = sp;
  c->r[1] = self;
  leave();
  RC32_ICALL(c, fn);
  enter();
  if (__builtin_expect(c->ret_to != BACK, 0)) rc_fail("the highway: a call returned to another address", c->ret_to);
  c->r[4] = esp;
  return (uint32_t)c->r[0];
}
#define METHOD(object, name) rd(rd(object) + 4 * RC_SLOT(name))
#define HIDDEN 1u  // object_flags

// What will be asked of the meshes next, as the highway is drawn right after this: how far away each is (its sphere),
// and what properties it has, a list of small blocks with one more behind each. The meshes are many and their lists
// have nothing to do with each other, so the lists are fetched side by side, each a step behind the one before it.
// (Only what the game itself reads next is read here, and a fetch reads nothing.) LP_TRAIL=0 leaves this out too.
static void meshes_fetch(uint32_t list) {
  enum { SIDE = 8, STEPS = 4 };
  if (!w32_trail_ahead) return;
  const uint32_t n = rd(list + 4), all = rd(list);
  uint32_t at[SIDE];
  for (uint32_t k = 0; k < n; k += SIDE) {
    const uint32_t m = n - k < SIDE ? n - k : SIDE;
    for (uint32_t i = 0; i < SIDE && k + SIDE + i < n; i++)
      __builtin_prefetch(RC32_H(rd(all + 4 * (k + SIDE + i)) + RC_OFF(object_properties)));
    for (uint32_t i = 0; i < m; i++) {
      at[i] = rd(rd(all + 4 * (k + i)) + RC_OFF(object_properties));
      __builtin_prefetch(RC32_H(at[i]));
    }
    for (uint32_t step = 0; step < STEPS; step++)
      for (uint32_t i = 0; i < m; i++) {
        if (!at[i]) continue;
        __builtin_prefetch(RC32_H(rd(at[i] + RC_OFF(list_item_value))));
        at[i] = rd(at[i]);
        __builtin_prefetch(RC32_H(at[i]));
      }
  }
}

// What of the highway's scene is in the picture: the camera's planes, then every object at the top that isn't hidden,
// with all below it (scene_gather, win32_scene.c). (this@ecx), no arguments
void RC_WFN(highway_gather)(rc_ctx *c);
void RC_FN(scene_gather)(rc_ctx *c);
void RC_FN(highway_gather)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(highway_gather)(c);
    return;
  }
  enter();
  const uint32_t g = (uint32_t)c->r[1], camera = rd(g + RC_OFF(gatherer_camera));
  const uint64_t esp = c->r[4], esi = c->r[6], edi = c->r[7];
  const uint32_t view = (uint32_t)esp - 0x38;
  memcpy(RC32_H(view), RC32_H(camera + RC_OFF(camera_view)), 0x34);
  c->r[4] = view;
  c->r[0] = camera + RC_OFF(object_world), c->r[6] = g + RC_OFF(gatherer_planes), c->r[7] = view;
  call(c, RC_ADDR(camera_planes), (uint32_t)c->r[1], 0, 0);
  c->r[6] = esi, c->r[7] = edi;
  uint32_t v = rd(g + RC_OFF(gatherer_view));
  call(c, METHOD(v, view_begin), v, 0, 0);
  for (uint32_t at = rd(g + RC_OFF(gatherer_roots)); at;) {
    touch(at);
    const uint32_t o = rd(at + RC_OFF(list_item_value));
    touch(o + RC_OFF(object_flags));
    const uint8_t flags = *(const uint8_t *)RC32_H(o + RC_OFF(object_flags));
    at = rd(at);
    if (flags & HIDDEN) continue;
    touch(o + RC_OFF(node_children_used));
    const uint32_t sp = (uint32_t)c->r[4];
    w32_wr32(sp - 4, o);
    w32_wr32(sp - 8, BACK);
    c->r[4] = sp - 8;
    c->r[1] = g;
    leave();
    RC_FN(scene_gather)(c);
    enter();
    c->r[4] = sp;
  }
  v = rd(g + RC_OFF(gatherer_view));
  call(c, METHOD(v, view_end), v, 0, 0);
  meshes_fetch(g + RC_OFF(gatherer_list));
  c->r[4] = esp;
  leave();
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}

// --- the meshes from far to near -----------------------------------------------------------------------------------
// A quicksort of the list and of the numbers it goes by, the largest first: the engine's own, so that meshes as far
// away as each other come out in its order. The number in the middle of three:
static inline float middle(float a, float m, float b) {
  if (m > a) return b > m ? m : b > a ? b : a;
  return b > a ? a : m < b ? b : m;
}
static void sort(uint32_t meshes, float *key, int32_t lo, int32_t hi) {
  while (lo < hi) {
    uint32_t *mesh = (uint32_t *)RC32_H(meshes);
    const float pivot = middle(key[lo], key[(lo + hi) >> 1], key[hi]);
    int32_t i = lo - 1, j = hi + 1;
    for (;;) {
      do j--; while (key[j] < pivot);
      do i++; while (key[i] > pivot);
      if (i >= j) break;
      const uint32_t m = mesh[i];
      const float k = key[i];
      mesh[i] = mesh[j], mesh[j] = m;
      key[i] = key[j], key[j] = k;
    }
    if (j == hi) {
      hi = j - 1;
    } else {
      sort(meshes, key, lo, j);
      lo = j + 1;
    }
  }
}
// (this@ecx, the list, the first, the last), ret 0xc
void RC_WFN(highway_sort)(rc_ctx *c);
void RC_FN(highway_sort)(rc_ctx *c) {
  const int m = mode();
  const uint32_t sp = (uint32_t)c->r[4], keys = rd((uint32_t)c->r[1] + RC_OFF(highway_depths)), list = rd(sp + 4);
  const int32_t lo = (int32_t)rd(sp + 8), hi = (int32_t)rd(sp + 12);
  if (m == W32_NATIVE) {
    leave();
    enter();
    if (lo < hi) sort(rd(list), (float *)RC32_H(keys), lo, hi);
    leave();
    w32_guest_ret(c, (uint32_t)c->r[0], 0xc);
    return;
  }
  static __thread int inside;  // (the game's own calls itself)
  const size_t n = m && !inside && lo < hi && lo >= 0 ? (size_t)hi + 1 : 0;
  const uint32_t block = n ? w32_galloc((uint32_t)(8 * n)) : 0;
  const uint32_t meshes = n ? rd(list) : 0;
  if (block) {
    memcpy(RC32_H(block), RC32_H(meshes), 4 * n), memcpy(RC32_H(block + 4 * (uint32_t)n), RC32_H(keys), 4 * n);
    sort(block, (float *)RC32_H(block + 4 * (uint32_t)n), lo, hi);
    inside = 1;
  }
  RC_WFN(highway_sort)(c);
  if (!block) return;
  inside = 0;
  int same = !memcmp(RC32_H(block), RC32_H(meshes), 4 * n);
  const float *x = (const float *)RC32_H(block + 4 * (uint32_t)n), *y = (const float *)RC32_H(keys);
  for (size_t k = 0; k < n; k++) same &= !memcmp(x + k, y + k, 4) || (x[k] != x[k] && y[k] != y[k]);
  w32_native_checked(&w32_native_highway, "the meshes from far to near", same);
  w32_gfree(block, (uint32_t)(8 * n));
}

// --- what is on at this time ---------------------------------------------------------------------------------------
// Four rows of lists of things with a beginning and an end; of each row the list asked for, and in it the last thing
// that has begun and hasn't ended: its own method runs it. The search goes from the end of a list to its beginning,
// one block after another, so some are fetched ahead.
#define BEGUN(o) ((const float *)RC32_H((o) + RC_OFF(timed_begin)))
static inline uint32_t timed_now(uint32_t list, float t) {  // where the list has it: 0 if nothing is on
  const uint32_t first = rd(list);
  const int32_t n = (int32_t)(rd(list + 4) - first) >> 2;
  for (int32_t k = n - 1; k >= 0; k--) {
    if (k >= 8) __builtin_prefetch(BEGUN(rd(first + 4 * (uint32_t)(k - 8))));
    const uint32_t o = rd(first + 4 * (uint32_t)k);
    if (*BEGUN(o) <= t && *(const float *)RC32_H(o + RC_OFF(timed_end)) > t) return o;
  }
  return 0;
}
// (this, the time, what fades it out or 0, which list), ret 0x10. The way there (a wait that is still running, things
// that aren't ready yet) is the game's own
void RC_WFN(timed_run)(rc_ctx *c);
void RC_FN(timed_run)(rc_ctx *c) {
  const uint32_t sp = (uint32_t)c->r[4], self = rd(sp + 4), fades = rd(sp + 12);
  const float wait = *(const float *)RC32_H(self + RC_OFF(timed_wait));
  if (mode() != W32_NATIVE || wait >= 0 || !*(const uint8_t *)RC32_H(self + RC_OFF(timed_ready))) {
    RC_WFN(timed_run)(c);
    return;
  }
  enter();
  const float t = *(const float *)RC32_H(sp + 8);
  const uint8_t *whole = RC32_H(RC_ADDR(timed_whole));
  const uint32_t which = *whole ? 0 : rd(sp + 16);
  float left = 1;  // how much of it there is, for the first row and the last
  if (fades) {
    double over;
    memcpy(&over, RC32_H(RC_ADDR(timed_fade)), 8);
    left = (float)(((double)*(const float *)RC32_H(fades + RC_OFF(timed_fade_at)) - t) / over);
    left = left > 0 ? 1 > left ? left : 1 : 0;
  }
  for (uint32_t row = 0; row < 4; row++) {
    const uint32_t lists = self + RC_OFF(timed_rows) + 12 * row, first = rd(lists);
    if (which >= (uint32_t)((int32_t)(rd(lists + 4) - first) / 12) && row != 2) continue;
    if (!row && rd(self) - 1 > 2) continue;  // (the first is for three of its kinds alone)
    const uint32_t o = timed_now(first + (row == 2 ? 0 : 12 * which), t);
    if (!o) continue;
    const float part = (row == 0 || row == 3) && !*whole ? left : 1;
    uint32_t a[3] = {self};
    memcpy(&a[1], &t, 4), memcpy(&a[2], &part, 4);
    call(c, METHOD(o, timed_run), o, a, 3);
  }
  leave();
  w32_guest_ret(c, (uint32_t)c->r[0], 0x10);
}

// --- two counted references, and the ones a key has -----------------------------------------------------------------
// An object that others hold counts them behind its vtable. The game does it with InterlockedIncrement and
// InterlockedDecrement, imports both; here it is the same atomic step without the way through an import. Whoever takes
// the last one away has the object end itself.
static inline void hold(uint32_t o) {
  if (o) __atomic_add_fetch((uint32_t *)RC32_H(o + RC_OFF(object_users)), 1, __ATOMIC_SEQ_CST);
}
static inline void let_go(rc_ctx *c, uint32_t o) {
  if (o && !__atomic_sub_fetch((uint32_t *)RC32_H(o + RC_OFF(object_users)), 1, __ATOMIC_SEQ_CST))
    call(c, METHOD(o, object_free), o, 0, 0);
}
// (to@edi, from), ret 4: two references copied, one after the other; `to`
void RC_WFN(two_refs_set)(rc_ctx *c);
void RC_FN(two_refs_set)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(two_refs_set)(c);
    return;
  }
  enter();
  const uint32_t to = (uint32_t)c->r[7], from = rd((uint32_t)c->r[4] + 4);
  for (uint32_t k = 0; k < 8; k += 4) {
    const uint32_t was = rd(to + k);
    if (was == rd(from + k)) continue;
    let_go(c, was);
    const uint32_t o = rd(from + k);
    w32_wr32(to + k, o);
    hold(o);
  }
  leave();
  w32_guest_ret(c, to, 4);
}
// (the key@eax, whose@edx): the first of the two references that a tree of them has for a key, 0 if it has none. The
// game takes both and lets them go again before it answers; so does this, as the counts are other threads' too
void RC_WFN(keyed_ref)(rc_ctx *c);
void RC_FN(keyed_ref)(rc_ctx *c) {
  if (mode() != W32_NATIVE) {
    RC_WFN(keyed_ref)(c);
    return;
  }
  enter();
  const uint32_t key = (uint32_t)c->r[0];
  uint32_t found = 0, o = 0;
  for (uint32_t at = rd((uint32_t)c->r[2] + RC_OFF(keyed_root)); at;) {  // the first that isn't less
    const int less = rd(at + RC_OFF(keyed_key)) < key;
    if (!less) found = at;
    at = rd(at + (less ? RC_OFF(keyed_more) : RC_OFF(keyed_less)));
  }
  if (found && rd(found + RC_OFF(keyed_key)) == key) {
    o = rd(found + RC_OFF(keyed_refs));
    hold(o);
    const uint32_t other = rd(found + RC_OFF(keyed_refs) + 4);
    hold(other);
    let_go(c, other);
    let_go(c, o);
  }
  leave();
  w32_guest_ret(c, o, 0);
}

// --- out of the picture --------------------------------------------------------------------------------------------
// Whether an object's sphere is behind one of the six planes that bound the highway's picture. The game works the
// planes out again for each object, though they come of nothing but where the camera stands and how it looks. So they
// are kept here, with those numbers, for as long as the numbers stay the same bits.
typedef struct {
  uint32_t known, from[19];  // where the camera stands (12 floats), how it looks (6, and a byte)
  float plane[6][4];
} picture;
static int out_of(const picture *p, const float *s) {
  const float back = -s[3];
  for (int k = 0; k < 6; k++) {
    const float *n = p->plane[k];
    const float along = (float)((double)n[1] * s[1] + (double)n[0] * s[0] + (double)s[2] * n[2]);
    if ((float)((double)along - n[3]) <= back) return 1;
  }
  return 0;
}
// (this@ecx, the object), ret 4
void RC_WFN(highway_sphere_out)(rc_ctx *c);
void RC_FN(highway_sphere_out)(rc_ctx *c) {
  static __thread picture last;
  const int m = mode();
  if (!m) {
    RC_WFN(highway_sphere_out)(c);
    return;
  }
  const uint64_t esp = c->r[4], ecx = c->r[1], esi = c->r[6], edi = c->r[7];
  const uint32_t camera = rd((uint32_t)ecx + RC_OFF(gatherer_camera)), o = rd((uint32_t)esp + 4);
  uint32_t from[19];
  memcpy(from, RC32_H(camera + RC_OFF(object_world)), 48);
  memcpy(from + 12, RC32_H(camera + RC_OFF(camera_view)), 28);
  enter();
  if (!last.known || memcmp(from, last.from, sizeof from)) {
    const uint32_t view = (uint32_t)esp - 0x40, planes = view - 0x70;
    memcpy(RC32_H(view), from + 12, 28);
    c->r[4] = planes;
    c->r[0] = camera + RC_OFF(object_world), c->r[6] = planes, c->r[7] = view;
    call(c, RC_ADDR(camera_planes), (uint32_t)ecx, 0, 0);
    c->r[4] = esp, c->r[1] = ecx, c->r[6] = esi, c->r[7] = edi;
    memcpy(last.plane, RC32_H(planes), sizeof last.plane);
    memcpy(last.from, from, sizeof from);
    last.known = 1;
  }
  const int out = out_of(&last, (const float *)RC32_H(o + RC_OFF(object_sphere)));
  leave();
  if (m == W32_BOTH) {
    RC_WFN(highway_sphere_out)(c);
    w32_native_checked(&w32_native_highway, "a sphere out of the picture", (uint8_t)c->r[0] == out);
    return;
  }
  w32_guest_ret(c, (uint32_t)out, 4);
}
