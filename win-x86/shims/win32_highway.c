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
#include <math.h>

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
  c->r[0] = camera + RC_OFF(object_world), c->r[6] = g + RC_OFF(gatherer_picture_planes), c->r[7] = view;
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

// A map from a name to a counted reference {..., +4 how many rings, the rings}: an entry {the next in its ring, the
// name, the reference}. One step of a walk over it: the entry that the walk is at is answered, and the walk goes to the
// next in the ring or to the first of the next ring that has any. To find out which ring it is in, the game works out
// the name's hash each time. Here the ring where the last step ended is known; it is looked through first, as the map
// may have changed since.
enum { MAP_RINGS = 4, MAP_RING = 8, ENTRY_NAME = 4, ENTRY_REF = 8 };
static uint32_t ring_of(uint32_t name, uint32_t rings) {
  uint32_t hash = 0;
  for (const int8_t *t = RC32_H(name); *t; t++) hash = 33 * hash + (uint32_t)(int32_t)*t;
  return hash % rings;
}
static uint32_t entry_after(uint32_t map, uint32_t entry) {
  static __thread uint32_t last;  // the ring
  const uint32_t rings = rd(map + MAP_RINGS), all = rd(map + MAP_RING), next = rd(entry);
  if (next) return next;
  uint32_t at = last < rings ? rd(all + 4 * last) : 0;
  while (at && at != entry) at = rd(at);
  for (uint32_t k = (at ? last : ring_of(rd(entry + ENTRY_NAME), rings)) + 1; k < rings; k++)
    if ((at = rd(all + 4 * k))) return last = k, at;
  return 0;
}
// (the name's place@edx, map, where the walk is, the reference's place), ret 12
void RC_WFN(named_next)(rc_ctx *c);
void RC_FN(named_next)(rc_ctx *c) {
  const int m = mode();
  if (!m) {
    RC_WFN(named_next)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4], map = rd(sp + 4), walk = rd(sp + 8), to = rd(sp + 12), entry = rd(walk);
  if (m == W32_BOTH) {
    const uint32_t name = (uint32_t)c->r[2], is = rd(entry + ENTRY_NAME), next = entry_after(map, entry);
    const uint32_t was = rd(to), ends = was && rd(was + RC_OFF(object_users)) == 1;  // (that may change the map)
    RC_WFN(named_next)(c);
    if (!ends) w32_native_checked(&w32_native_highway, "the next of a map of names", rd(walk) == next && rd(name) == is);
    return;
  }
  enter();
  w32_wr32((uint32_t)c->r[2], rd(entry + ENTRY_NAME));
  const uint32_t was = rd(to);
  if (was != rd(entry + ENTRY_REF)) {
    let_go(c, was);
    const uint32_t o = rd(entry + ENTRY_REF);
    w32_wr32(to, o);
    hold(o);
  }
  const uint32_t next = entry_after(map, entry);
  w32_wr32(walk, next);
  leave();
  w32_guest_ret(c, next, 12);
}

// (this): what nobody but the map holds is taken out of it, the whole map through, under the names' lock (a critical
// section, who has it, how many times). The game holds each reference as it asks how many there are (two, then, where
// nobody else has it); here that is asked without holding it, as the map's own keeps it. The entry that goes is the
// first of that name in its ring.
enum { NAMED_MAP = 8, MAP_USED = 0xc, LOCK_BY = 0x18, LOCK_TIMES = 0x1c, MAP_LETS_GO = 8, MAP_FREES = 0x10 };
static uint32_t entry_first(uint32_t map) {
  const uint32_t rings = rd(map + MAP_RINGS), all = rd(map + MAP_RING);
  for (uint32_t k = 0, at; k < rings; k++)
    if ((at = rd(all + 4 * k))) return at;
  return 0;
}
static inline int nobody_else(uint32_t o) {
  return o && __atomic_load_n((uint32_t *)RC32_H(o + RC_OFF(object_users)), __ATOMIC_SEQ_CST) < 2;
}
// Where the first entry of that name hangs in its ring
static uint32_t first_named(uint32_t map, uint32_t called) {
  const char *name = RC32_H(called);
  uint32_t at = rd(map + MAP_RING) + 4 * ring_of(called, rd(map + MAP_RINGS)), it;
  while ((it = rd(at)) && strcmp(name, RC32_H(rd(it + ENTRY_NAME)))) at = it;
  return at;
}
void RC_WFN(named_let_go)(rc_ctx *c);
void RC_FN(named_let_go)(rc_ctx *c) {
  const int m = mode();
  if (!m) {
    RC_WFN(named_let_go)(c);
    return;
  }
  const uint32_t map = (uint32_t)c->r[1] + NAMED_MAP, lock = RC_ADDR(named_lock);
  if (m == W32_BOTH) {  // how many go, counted under the lock, which the game's own then takes once more
    w32_cs_enter(c, lock);
    uint32_t left = rd(map + MAP_USED);
    int twice = 0;  // a name that is there twice: another entry goes than the one that was asked, so no count
    for (uint32_t e = entry_first(map); e; e = entry_after(map, e)) {
      left -= (uint32_t)nobody_else(rd(e + ENTRY_REF));
      twice |= rd(first_named(map, rd(e + ENTRY_NAME))) != e;
    }
    RC_WFN(named_let_go)(c);
    if (!twice) w32_native_checked(&w32_native_highway, "names let go", rd(map + MAP_USED) == left);
    w32_cs_leave(lock);
    return;
  }
  enter();
  w32_cs_enter(c, lock);
  w32_wr32(lock + LOCK_TIMES, rd(lock + LOCK_TIMES) + 1);
  w32_wr32(lock + LOCK_BY, *w32_teb(c, RC32_TEB_TID));
  for (uint32_t e = entry_first(map), next; e; e = next) {
    next = entry_after(map, e);
    if (!nobody_else(rd(e + ENTRY_REF))) continue;
    const uint32_t at = first_named(map, rd(e + ENTRY_NAME));
    uint32_t it = rd(at);
    if (!it) continue;
    w32_wr32(at, rd(it));
    call(c, rd(rd(map) + MAP_LETS_GO), map, &it, 1);
    call(c, rd(rd(map) + MAP_FREES), map, &it, 1);
    w32_wr32(map + MAP_USED, rd(map + MAP_USED) - 1);
  }
  const uint32_t times = rd(lock + LOCK_TIMES) - 1;
  w32_wr32(lock + LOCK_TIMES, times);
  if (!times) w32_wr32(lock + LOCK_BY, 0);
  leave();
  w32_cs_leave(lock);
  w32_guest_ret(c, 0, 0);
}

// --- the beams of light ----------------------------------------------------------------------------------------------
// One of the lights that go up from the stage and come down again: where its light is and how far it shines, how its
// beam is coloured, how thick and how bright it is by the music, by the time since it began. One that begins or ends
// now, or isn't made yet, is for the game's own. The sums are the game's, on the x87: in double precision, rounded to a
// float where the game stores one.
enum {
  B_MADE = 0xc,
  B_ON = 0xd,
  B_LIGHT = 0x10,    // the engine's light: +0x70 where it is, +0x7c how far it shines
  B_FROM = 0x14,     // three
  B_WAY = 0x20,      // three
  B_AT = 0x2c,       // three
  B_BEGINS = 0x38,
  B_TOP = 0x3c,      // when it is the farthest up
  B_ENDS = 0x40,
  B_BRIGHT = 0x44,
  B_RUNS = 0x6c,     // how fast its pattern goes
  B_NEAR = 0x70,     // how far it shines as it begins,
  B_BEATS = 0x74,    // how far at the most with the music,
  B_FAR = 0x78,      // and at its top
  B_COLOUR = 0x7c,   // a colour {..., +0x48 red, green, blue, ..., +0x5c how many times it was changed}
  B_PICTURE = 0x80,  // the numbers that go to its shader, each {..., +0x14 the number}
  B_PART = 0x88,
  B_WIDTH = 0x90,
  B_RUN = 0x94,
  B_SEEN = 0x98,
  B_REST = 0x9c,     // what the three below leave of one
  B_LOW = 0xa0,
  B_HIGH = 0xa4,
  B_MIDDLE = 0xa8,
  LIGHT_AT = 0x70,
  LIGHT_FAR = 0x7c,
  COLOUR_IS = 0x48,
  COLOUR_CHANGES = 0x5c,
  NUMBER = 0x14,
  LOUD = 0,          // how loud the music is, all of it and by its pitch, each to 100
  LOUD_LOW = 0x10,
  LOUD_MIDDLE = 0x14,
  LOUD_HIGH = 0x18,
  LOUD_BEAT = 0x5c,
  LOUD_WIDE = 0x78,
};
static inline float rf(uint32_t g) {
  float f;
  return memcpy(&f, RC32_H(g), 4), f;
}
static inline void wf(uint32_t g, float f) { memcpy(RC32_H(g), &f, 4); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }
static inline float to_one(double v) {
  float f = (float)v;
  f = f > 0 ? f : 0;
  return f < 1 ? f : 1;
}
static inline void number(uint32_t beam, uint32_t which, double v) { wf(rd(beam + which) + NUMBER, (float)v); }
// 0: this is for the game's own, and nothing has been written
static int beam(uint32_t b, uint32_t eye, float t, float by, float part, float run, uint32_t colour, uint32_t loud) {
  if (!rd8(b + B_MADE) || !(part >= 0)) return 0;
  const float begins = rf(b + B_BEGINS), top = rf(b + B_TOP), ends = rf(b + B_ENDS);
  const int on = rd8(b + B_ON);
  if (begins >= 0 && begins <= t && ends > t && !on) return 0;
  if (ends >= 0 && ends <= t) return !on;
  if (!on) return 1;
  const double since = (double)t - begins;
  const float done = (float)(since / ((double)ends - begins));
  if (done < 0 || done > 1) return 1;
  const float up = to_one(since / ((double)top - begins)), down = to_one(((double)t - top) / ((double)ends - top));

  double turn = 0;  // how far it is to its top, along a curve
  const uint32_t light = rd(b + B_LIGHT);
  if (up < 1) {
    float d[3];
    for (uint32_t k = 0; k < 3; k++) d[k] = (float)((double)rf(b + B_FROM + 4 * k) - rf(eye + 4 * k));
    const float along = (float)sqrt((float)((double)d[1] * d[1] + (double)d[0] * d[0] + (double)d[2] * d[2]));
    if (along > rf(RC_ADDR(near_zero))) {
      const float one = (float)(1.0 / along);
      for (int k = 0; k < 3; k++) d[k] *= one;
    } else {
      d[0] = d[2] = 0, d[1] = 1;
    }
    turn = ((float)sin((float)((double)rf(RC_ADDR(beam_turn)) * up - rf(RC_ADDR(beam_turn_from)))) + 1.0) * 0.5;
    const double first = up * -97.0 + 100.0;
    const float across = (float)((double)d[1] * rf(b + B_WAY + 4) + (double)d[0] * rf(b + B_WAY) +
                                 (double)d[2] * rf(b + B_WAY + 8));
    const float seen = (float)pow(fabsf(across), 1.5);
    const float far = (float)((double)(float)(((20.0 - first) * turn + first) * seen) * by);
    float at[3];
    for (uint32_t k = 0; k < 3; k++)
      at[k] = (float)((double)(float)((double)far * rf(b + B_WAY + 4 * k)) + rf(b + B_AT + 4 * k));
    for (uint32_t k = 0; k < 3; k++) wf(light + LIGHT_AT + 4 * k, at[k]), wf(b + B_AT + 4 * k, at[k]);
  }
  const uint32_t c = rd(b + B_COLOUR);
  if (rd8(RC_ADDR(beams_white))) for (uint32_t k = 0; k < 12; k += 4) wf(c + COLOUR_IS + k, 1);
  else memmove(RC32_H(c + COLOUR_IS), RC32_H(colour), 12);
  w32_wr32(c + COLOUR_CHANGES, rd(c + COLOUR_CHANGES) + 1);
  number(b, B_WIDTH, rf(loud + LOUD_WIDE) / 100.0 * 6.299999833106995 + 1.399999976158142);

  double far = rf(b + B_FAR);
  if (up < 1) {
    const double from = (far - rf(b + B_NEAR)) * up + rf(b + B_NEAR);
    const float beats = (float)((rf(b + B_BEATS) - from) * turn + from);
    far = (beats - from) * (rf(loud + LOUD_BEAT) / 100.0) + from;
  } else {
    far = (far + far - far) * down + far;
  }
  wf(light + LIGHT_FAR, fabsf((float)far));
  number(b, B_PICTURE, floor((float)(run * 40.0 + 2.0 + 0.5)));
  number(b, B_PART, part);
  const double bright = rf(b + B_BRIGHT);
  number(b, B_SEEN, ((0.0 - bright) * done + bright) * (float)pow(part, 0.5));
  number(b, B_RUN, (double)rf(b + B_RUNS) * by + rf(rd(b + B_RUN) + NUMBER));

  float low, high, middle;
  if (rd8(RC_ADDR(beams_mixed))) {
    low = rf(RC_ADDR(beams_mix)), high = rf(RC_ADDR(beams_mix) + 4), middle = rf(RC_ADDR(beams_mix) + 8);
  } else {
    const double all = rf(loud + LOUD) / 100.0 * 0.5 + 0.5;
    low = to_one(rf(loud + LOUD_LOW) / 100.0 * all), high = to_one(rf(loud + LOUD_HIGH) / 100.0 * all);
    middle = to_one(rf(loud + LOUD_MIDDLE) / 100.0 * all);
  }
  number(b, B_REST, 1.0 - to_one((double)high + low + middle));
  number(b, B_LOW, low), number(b, B_HIGH, high), number(b, B_MIDDLE, middle);
  return 1;
}
// What a beam's step changes, for the check: put into V, or back from there
enum { BEAM_WORDS = 3 + 4 + 6 + 9 };
static int beam_words(uint32_t b, uint32_t *v, int back) {
  static const uint8_t numbers[9] = {B_PICTURE, B_PART, B_WIDTH, B_RUN, B_SEEN, B_REST, B_LOW, B_HIGH, B_MIDDLE};
  uint32_t at[4 + 9][2] = {{b + B_AT, 3}, {rd(b + B_LIGHT) + LIGHT_AT, 4}, {rd(b + B_COLOUR) + COLOUR_IS, 6}};
  for (int k = 0; k < 9; k++) at[3 + k][0] = rd(b + numbers[k]) + NUMBER, at[3 + k][1] = 1;
  int same = 1;
  for (int k = 0; k < 12; v += at[k++][1])
    for (uint32_t j = 0; j < at[k][1]; j++) {
      const uint32_t g = at[k][0] + 4 * j, is = rd(g);
      if (back < 0) same &= v[j] == is || ((v[j] & 0x7fffffff) > 0x7f800000 && (is & 0x7fffffff) > 0x7f800000);
      else if (back) w32_wr32(g, v[j]);
      else v[j] = is;
    }
  return same;
}
// (where the eye is@eax, the beam, the time, how much of it has gone by, two numbers, a colour, the music), ret 28
void RC_WFN(beam_step)(rc_ctx *c);
void RC_FN(beam_step)(rc_ctx *c) {
  const int m = mode();
  if (!m) {
    RC_WFN(beam_step)(c);
    return;
  }
  const uint32_t sp = (uint32_t)c->r[4], b = rd(sp + 4), made = rd8(b + B_MADE);
  uint32_t was[BEAM_WORDS], native[BEAM_WORDS];
  if (m == W32_BOTH && made) beam_words(b, was, 0);
  enter();
  const int done = beam(b, (uint32_t)c->r[0], rf(sp + 8), rf(sp + 12), rf(sp + 16), rf(sp + 20), rd(sp + 24), rd(sp + 28));
  leave();
  if (done && m == W32_NATIVE) {
    w32_guest_ret(c, 0, 28);
    return;
  }
  if (done) beam_words(b, native, 0), beam_words(b, was, 1);
  RC_WFN(beam_step)(c);
  if (done) w32_native_checked(&w32_native_highway, "a beam of light", beam_words(b, native, -1));
}

// --- a line drawn through heights -------------------------------------------------------------------------------------
// Heights from -1 to 1 become a band in a mesh's vertices, two for each: how far along it is, and as much below as
// above. (this), ret 4
enum {
  W_HEIGHTS = 8,
  W_COUNT = 0xc,
  W_MESH = 0x10,
  W_FOUND = 0x14,     // a property of the mesh, looked for the first time
  W_HALF = 0x18,      // half of how thick it is
  // what a stream is opened as
  O_REF = 4,          // {the stream, where the number of its part is}
  O_OFFSET = 8,
  O_DATA = 0x14,
  O_HOW = 0x18,
  OPENED = 0x20,
  R_DATA = 0x10,      // a stream's data, an object with a method that says how long a vertex is
  R_PARTS = 0x18,     // {from, how many}
  R_OPEN = 0x3e,
  PLACES = 0x30437,   // (three floats)
};
void RC_WFN(line_drawn)(rc_ctx *c);
void RC_FN(line_drawn)(rc_ctx *c) {
  const uint64_t esp = c->r[4];
  const uint32_t self = rd((uint32_t)esp + 4);
  if (mode() != W32_NATIVE || !rd(self + W_FOUND)) {
    RC_WFN(line_drawn)(c);
    return;
  }
  enter();
  const uint32_t out = ((uint32_t)esp - OPENED) & ~15u;
  c->r[4] = out, c->r[0] = rd(self + W_MESH), c->r[2] = 0;
  call(c, RC_ADDR(mesh_stream_open), 0, (uint32_t[]){out, RC_ADDR(name_position), PLACES, 2}, 4);
  const uint32_t ref = rd(out + O_REF), from = rd(out + O_OFFSET) + rd(out + O_DATA);
  if (!ref) {  // (there is none, so nothing is open)
    c->r[4] = esp;
    leave();
    RC_WFN(line_drawn)(c);
    return;
  }
  uint16_t part;
  memcpy(&part, RC32_H(rd(ref + 4)), 2);
  uint32_t range = rd(rd(ref) + R_PARTS) + 8 * part, each[4];
  uint32_t at = 0, end = 0;
  for (int k = 0; k < 4; k++) {  // (the game asks each time)
    const uint32_t data = rd(ref) + R_DATA;
    each[k] = call(c, rd(rd(data) + 4 * RC_SLOT(stream_data_each)), data, 0, 0);
    if (k == 0) at = rd(range) * each[0] + from, range = rd(rd(ref) + R_PARTS) + 8 * part;
    if (k == 2) end = (rd(range) + rd(range + 4)) * each[2] + from;
  }
  // (none of these is among the vertices)
  const double count = rd(self + W_COUNT), half = rf(self + W_HALF);
  const uint32_t one = each[1];
  uint32_t heights = rd(self + W_HEIGHTS), k = 0;
  if (one == each[3] && one >= 12) {  // sixteen at a time, worked out side by side
    enum { MANY = 16 };
    for (; end - at >= 2 * MANY * one && end > at; k += MANY, heights += 4 * MANY) {
      float h[MANY], along[MANY], low[MANY], high[MANY];
      memcpy(h, RC32_H(heights), sizeof h);
      for (int j = 0; j < MANY; j++) along[j] = (float)((double)(int32_t)(k + (uint32_t)j) / count);
      for (int j = 0; j < MANY; j++) h[j] = (float)((h[j] + 1.0) * 0.5);
      for (int j = 0; j < MANY; j++) low[j] = (float)(h[j] - half), high[j] = (float)(h[j] + half);
      for (int j = 0; j < MANY; j++) {
        wf(at, along[j]), wf(at + 4, low[j]), wf(at + 8, 0), at += one;
        wf(at, along[j]), wf(at + 4, high[j]), wf(at + 8, 0), at += one;
      }
    }
  }
  for (; at != end || one != each[3]; heights += 4, k++) {
    const float along = (float)(k / count), height = (float)((rf(heights) + 1.0) * 0.5);
    wf(at, along), wf(at + 4, (float)(height - half)), wf(at + 8, 0), at += one;
    wf(at, along), wf(at + 4, (float)(height + half)), wf(at + 8, 0), at += one;
  }
  const uint32_t stream = rd(ref);
  if (rd(out + O_DATA) && stream && rd8(stream + R_OPEN))
    call(c, METHOD(stream, stream_close), stream, (uint32_t[]){rd(out + O_HOW)}, 1);
  c->r[4] = esp;
  leave();
  w32_guest_ret(c, 0, 4);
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
