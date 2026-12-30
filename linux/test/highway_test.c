// What the Mac game's thread does around the note highway, native (overrides/src/highway_glue.c), held to the game's
// own machine code: busy_test.h says how, on x86-64 and on arm64. Every case is made up of numbers and of objects of
// the test's own, whose methods write down who was called, in what order and with what.
//
// x86-64's alone, as arm64's test has no code of the game's to go on in: what looks a property up, takes a lock, opens
// a mesh's vertices or gathers a scene, and a beam of light that begins or ends.
#include <math.h>

#include "busy_test.h"

#define G(p) ((uint64_t)(uintptr_t)(p))
#define AT(p, at, T) (*(T *)((uint8_t *)(p) + (at)))
#define NATIVE(name) void RC_FN(name)(rc_ctx *c)
NATIVE(frustum_planes); NATIVE(highway_gather); NATIVE(highway_sphere_out); NATIVE(highway_sort); NATIVE(timed_run);
NATIVE(highway_mesh_ref); NATIVE(named_let_go); NATIVE(beam_step); NATIVE(line_drawn);
#define COUNT(a) (sizeof(a) / sizeof *(a))
#define ARGS(...) (const uint64_t[]){__VA_ARGS__}, (int)COUNT(((const uint64_t[]){__VA_ARGS__}))
#define NO_FLOATS NULL, 0

static uint64_t out[4];
static uint64_t odd_one = 200;  // one float of so many is an odd one
static float some(void) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0x7f800001, 0xffa00003, 0, 0x80000000,
                                 1, 0x80012345, 0x7f7fffff, 0x7fd55555};
  if (!busy_rnd(odd_one) && !busy_timing) return rc_f32(odd[busy_rnd(COUNT(odd))]);
  const float x = (float)busy_rnd(1 << 24) / (1 << 23) - 1;
  return busy_rnd(4) ? x : x * 300;
}
static void many(void *p, int n) {
  for (int k = 0; k < n; k++) ((float *)p)[k] = some();
}
static float from_to(float a, float b) { return a + (b - a) * (float)busy_rnd(1 << 20) / (1 << 20); }

static uint64_t told[1 << 12];
static uint32_t tolds;
static void tell(uint64_t x) {
  if (tolds < COUNT(told)) told[tolds++] = x;
}
static uint64_t kept[1 << 12];
static uint32_t kepts;
static void keep(void) { memcpy(kept, told, 8 * tolds), kepts = tolds, tolds = 0; }
static int as_kept(void) {
  const int same = tolds == kepts && !memcmp(told, kept, 8 * tolds);
  tolds = 0;
  return same;
}

// --- the picture's planes -------------------------------------------------------------------------------------------
typedef struct { float left, right, top, bottom, near, far; uint32_t straight; } view_of;
static void a_view(uint8_t *world, view_of *v, int real) {
  many(world, 13), many(v, 6);
  if (real) {  // as a song's camera: a turn, a place, a picture around its middle
    const float a = from_to(-3, 3), b = from_to(-1, 1);
    const float turn[9] = {cosf(a) * cosf(b), -sinf(b), sinf(a), cosf(a) * sinf(b), cosf(b), 0, -sinf(a), 0, cosf(a)};
    memcpy(world + 4, turn, sizeof turn);
    *v = (view_of){from_to(-1, -.2f), from_to(.2f, 1), from_to(.2f, 1), from_to(-1, -.2f), .1f, from_to(50, 500), 0};
  }
  v->straight = busy_rnd(4) ? 0 : (uint32_t)busy_rnd(256) | 0xabcd00;  // (a byte)
}
static int nearly(const void *y, const void *z, int n) {  // the same bits, whichever they are
  return !memcmp(y, z, 4 * (size_t)n);
}
static void planes(void) {
  uint8_t world[0x40];
  view_of v;
  uint32_t y[32], z[32];
  for (int t = 0; t < 20000; t++) {
    odd_one = t % 3 ? 100000 : 12;
    a_view(world, &v, t % 3 == 1);
    memset(y, 0x55, sizeof y), memset(z, 0x55, sizeof z);
    busy_game(RC_ADDR(frustum_planes), ARGS(G(y), G(&v), G(world)), NO_FLOATS, out);
    busy_answer(y, sizeof y);
    busy_native(RC_FN(frustum_planes), ARGS(G(z), G(&v), G(world)), NO_FLOATS, out);
    BUSY_CHECK(nearly(y, z, 32), "the planes, case %d", t);
  }
  odd_one = 200;
}
static uint8_t highway[0x400], camera[0x400];
static void spheres(void) {
  static uint8_t object[0x200];
  float *s = &AT(object, RC_OFF(object_sphere), float);
  uint32_t outside = 0;
  AT(highway, RC_OFF(gatherer_camera), void *) = camera;
  for (int t = 0; t < 40000; t++) {
    if (t % 40 == 0) a_view(camera + RC_OFF(object_world), (view_of *)(camera + RC_OFF(camera_frustum)), t % 3);
    float *const odd = t % 40 == 17   ? &AT(camera, RC_OFF(object_world) + 4 + 4 * busy_rnd(12), float)
                       : t % 40 == 23 ? &AT(camera, RC_OFF(camera_frustum) + 4 * busy_rnd(6), float)
                                      : NULL;
    if (odd) *odd = some();
    if (t % 40 == 31) AT(camera, RC_OFF(camera_frustum) + 0x18, uint8_t) ^= 1;
    many(s, 4), s[3] = busy_rnd(9) ? fabsf(s[3]) : s[3];
    uint8_t y = 0;
    if (busy_game(RC_ADDR(highway_sphere_out), ARGS(G(highway), G(object)), NO_FLOATS, out)) y = (uint8_t)out[0];
    busy_answer(&y, 1);
    busy_native(RC_FN(highway_sphere_out), ARGS(G(highway), G(object)), NO_FLOATS, out);
    BUSY_CHECK((uint8_t)out[0] == y, "a sphere, case %d: %d, not %d", t, (uint8_t)out[0], y);
    outside += y;
  }
  BUSY_CHECK(outside > 1000 && outside < 39000, "%u spheres of 40000 were out of the picture", outside);
}

// --- the meshes from far to near ------------------------------------------------------------------------------------
static void sorted(void) {
  enum { MOST = 300 };
  static uint64_t mesh[3][MOST];
  static float key[3][MOST];
  for (int t = 0; t < 6000; t++) {
    const int n = t < 40 ? t : (int)busy_rnd(MOST), how = (int)busy_rnd(4);
    for (int k = 0; k < MOST; k++) {
      mesh[0][k] = (uint64_t)k << 32 | busy_rnd(1000);
      key[0][k] = how == 0 ? (float)busy_rnd(9) : how == 1 ? (float)k : how == 2 ? (float)(MOST - k) : from_to(-9, 900);
    }
    const int lo = n > 4 && !busy_rnd(8) ? (int)busy_rnd(4) : 0, hi = n - 1;
    for (int k = 1; k < 3; k++) {
      memcpy(mesh[k], mesh[0], sizeof *mesh), memcpy(key[k], key[0], sizeof *key);
      uint64_t *list = mesh[k];
      const uint64_t args[] = {G(highway), G(&list), (uint32_t)lo, (uint32_t)hi};
      AT(highway, RC_OFF(highway_depths), void *) = key[k];
      if (k == 1) {
        busy_game(RC_ADDR(highway_sort), args, 4, NO_FLOATS, out);
        busy_answer(mesh[1], sizeof *mesh), busy_answer(key[1], sizeof *key);
      } else {
        busy_native(RC_FN(highway_sort), args, 4, NO_FLOATS, out);
      }
    }
    BUSY_CHECK(!memcmp(mesh[1], mesh[2], sizeof *mesh) && !memcmp(key[1], key[2], sizeof *key), "a sort of %d, case %d",
               n, t);
  }
}

// --- what is on at this time ----------------------------------------------------------------------------------------
enum { THINGS = 64 };
static uint8_t thing[THINGS][0x40];
static uint32_t which(uint64_t p) {
  return p - G(thing) < sizeof thing ? (uint32_t)(p - G(thing)) / 0x40 : 0xffffffffu;
}
static void its_run(void *o, void *by, float t, float left) {
  tell(which(G(o))), tell(which(G(by))), tell(rc_u32f(t)), tell(rc_u32f(left));
}
static void stray(void) { tell(0xbad); }
static void timed(void) {
  static uint64_t methods[8], list[4][5][THINGS], ends[4][5][3];
  static uint8_t self[0x100], fades[0x40];
  uint8_t *const whole = (uint8_t *)RC_A(RC_ADDR(timed_whole)), was = *whole;
  uint32_t ran = 0;
  for (int k = 0; k < 8; k++) methods[k] = G(stray);
  methods[RC_SLOT(timed_run)] = G(its_run);
  for (int t = 0; t < 20000; t++) {
    odd_one = t % 4 ? 100000 : 40;
    for (int k = 0; k < THINGS; k++) {
      AT(thing[k], 0, void *) = methods;
      const float begin = busy_rnd(5) ? from_to(0, 20) : some();
      AT(thing[k], RC_OFF(timed_begin), float) = begin, AT(thing[k], RC_OFF(timed_end), float) = begin + from_to(0, 9);
    }
    for (int row = 0; row < 4; row++) {
      const uint64_t lists = busy_rnd(6);
      for (uint64_t l = 0; l < 5; l++) {
        const uint64_t n = busy_rnd(busy_rnd(4) ? 6 : THINGS);
        for (uint64_t k = 0; k < n; k++) list[row][l][k] = G(thing[busy_rnd(THINGS)]);
        ends[row][l][0] = G(list[row][l]), ends[row][l][1] = G(list[row][l] + n), ends[row][l][2] = 0;
      }
      AT(self, RC_OFF(timed_rows) + 24 * row, void *) = ends[row];
      AT(self, RC_OFF(timed_rows) + 24 * row + 8, void *) = ends[row] + (row == 2 ? 5 : lists > 5 ? 5 : lists);
    }
    AT(self, 0, uint32_t) = (uint32_t)busy_rnd(6);
    AT(self, RC_OFF(timed_wait), float) = busy_rnd(20) ? -1 : rc_f32(0x7fc00001);
    AT(self, RC_OFF(timed_ready), uint8_t) = 1;
    AT(fades, RC_OFF(timed_fade_at), float) = from_to(0, 20);
    *whole = !busy_rnd(5);
    const float now = busy_rnd(9) ? from_to(0, 20) : some();
    const uint64_t args[] = {G(self), busy_rnd(3) ? G(fades) : 0, busy_rnd(6)}, fl[] = {rc_u32f(now)};
    tolds = 0;
    busy_game(RC_ADDR(timed_run), args, 3, fl, 1, out);
    busy_answer(&tolds, 4), busy_answer(told, 8 * tolds);
    ran += tolds, keep();
    busy_native(RC_FN(timed_run), args, 3, fl, 1, out);
    BUSY_CHECK(as_kept(), "what is on at a time, case %d", t);
  }
  *whole = was, odd_one = 200;
  BUSY_CHECK(ran > 1000, "next to nothing was on");
}

// --- the beams of light ---------------------------------------------------------------------------------------------
enum { NUMBERS = 9 };
static const uint8_t numbers_at[NUMBERS] = {0x98, 0xa8, 0xb8, 0xc0, 0xc8, 0xd0, 0xd8, 0xe0, 0xe8};
typedef struct { uint8_t beam[0x100], light[0x100], colour[0x100], number[NUMBERS][0x40]; } a_beam;
static a_beam b;
static uint64_t engine_methods[44], *engine = engine_methods;
static uint64_t *ended(uint64_t *what, void *self, uint8_t *light) {  // (its answer: something that nobody holds)
  tell(0x150), tell(self == &engine), tell(light == b.light);
  *what = 0;
  return what;
}
static void begun(void *self, uint8_t *light, uint32_t on) {
  tell(0x148), tell(self == &engine), tell(light == b.light), tell(on & 255);
}
static void beam_answer(a_beam *a) {  // without the addresses in it
  *a = b;
  memset(a->beam + 0x10, 0, 8), memset(a->beam + 0x20, 0, 8), memset(a->beam + 0x90, 0, 8);
  for (int k = 0; k < NUMBERS; k++) memset(a->beam + numbers_at[k], 0, 8);
}
static void beams(void) {
  static a_beam from, y, z;
  float colour[3], eye[3], loud[0x20];
  uint8_t *const white = (uint8_t *)RC_A(RC_ADDR(beams_white)), *const mixed = (uint8_t *)RC_A(RC_ADDR(beams_mixed));
  float *const mix = (float *)RC_A(RC_ADDR(beams_mix)), *const by = (float *)RC_A(RC_ADDR(beam_numbers));
  float its_mix[3], its_numbers[20];
  const uint8_t was[2] = {*white, *mixed};
  memcpy(its_mix, mix, sizeof its_mix), memcpy(its_numbers, by, sizeof its_numbers);
  uint32_t on = 0, begins = 0;
  for (int k = 0; k < 44; k++) engine_methods[k] = G(stray);
  engine_methods[41] = G(begun), engine_methods[42] = G(ended);
  for (int t = 0; t < 60000; t++) {
    odd_one = t % 4 ? 1000000 : 30;
    many(&b, sizeof b / 4);
    // when it began, is at its top, ends; and the time
    const float begin = from_to(0, 5), top = begin + from_to(0, 5), end = top + from_to(0, 5);
    AT(b.beam, 0x4c, float) = begin, AT(b.beam, 0x50, float) = top, AT(b.beam, 0x54, float) = end;
    float *const odd = busy_rnd(30) ? NULL : &AT(b.beam, 0x4c + 4 * busy_rnd(3), float);
    if (odd) *odd = some();
    float now = from_to(begin, end), part = from_to(0, 1), run = from_to(0, 1), gone = from_to(0, .1f);
    AT(b.beam, 0x18, uint8_t) = 1, AT(b.beam, 0x19, uint8_t) = busy_rnd(20) != 0;
#if defined(__x86_64__)
    if (!busy_file && !busy_rnd(9)) now = from_to(begin - 2, end + 2);  // (it begins or ends)
#else
    (void)begins;
#endif
    // (with the answers' file it is on already, or stays off)
    if (busy_file) AT(b.beam, 0x19, uint8_t) = now >= AT(b.beam, 0x4c, float) && AT(b.beam, 0x54, float) > now;
    if (t % 4 == 0) {
      float *const which[4] = {&now, &part, &run, &gone};
      float *const other = busy_rnd(3) ? NULL : which[busy_file ? 1 + busy_rnd(3) : busy_rnd(4)];
      if (other) *other = some();
    }
    const float long_way = 1 / sqrtf(3);  // its way: a direction
    if (busy_rnd(8)) for (int k = 0; k < 3; k++) AT(b.beam, 0x34 + 4 * k, float) = busy_rnd(2) ? long_way : -long_way;
    many(colour, 3), many(eye, 3);
    if (!busy_rnd(50)) memcpy(eye, b.beam + 0x28, 12);  // (the eye is where it comes from)
    for (int k = 0; k < 0x20; k++) loud[k] = busy_rnd(20) ? from_to(0, 100) : some();
    *white = !busy_rnd(6), *mixed = !busy_rnd(6);
    for (int k = 0; k < 3; k++) mix[k] = busy_rnd(9) ? from_to(0, .6f) : some();
    for (int k = 0; k < 20; k++) by[k] = busy_rnd(3) ? its_numbers[k] : some();
    AT(b.beam, 0x10, void *) = &engine, AT(b.beam, 0x20, void *) = b.light, AT(b.beam, 0x90, void *) = b.colour;
    for (int k = 0; k < NUMBERS; k++) AT(b.beam, numbers_at[k], void *) = b.number[k];
    from = b, tolds = 0;
    const uint64_t args[] = {G(b.beam), G(colour), G(eye), G(loud)};
    const uint64_t fl[] = {rc_u32f(now), rc_u32f(gone), rc_u32f(part), rc_u32f(run)};
    busy_game(RC_ADDR(beam_step), args, 4, fl, 4, out);
    on += memcmp(&from, &b, sizeof b) != 0, begins += tolds != 0;
    beam_answer(&y), busy_answer(&y, sizeof y);
    keep(), b = from;
    busy_native(RC_FN(beam_step), args, 4, fl, 4, out);
    beam_answer(&z);
    const uint32_t *p = (uint32_t *)&y, *q = (uint32_t *)&z;
    size_t at = 0;
    while (at < sizeof y / 4 && p[at] == q[at]) at++;
    BUSY_CHECK(as_kept() && at == sizeof y / 4, "a beam of light, case %d: at 0x%zx %08x, not %08x", t, 4 * at,
               at < sizeof y / 4 ? q[at] : 0, at < sizeof y / 4 ? p[at] : 0);
  }
  *white = was[0], *mixed = was[1], odd_one = 200;
  memcpy(mix, its_mix, sizeof its_mix), memcpy(by, its_numbers, sizeof its_numbers);
#if !defined(__x86_64__)
  (void)on;
#else
  BUSY_CHECK(on > 20000 && (busy_file || begins > 1000), "%u beams changed, %u began or ended", on, begins);
#endif
}

#if defined(__x86_64__)
// --- what a key has -------------------------------------------------------------------------------------------------
typedef struct { uint64_t vtable; uint32_t held, id; uint8_t rest[0x70]; } counted;
typedef struct { uint64_t next, unused, value; } entry;
static uint64_t counted_methods[48];
static void its_end(counted *o) { tell(0x10), tell(o->id); }
static uint64_t its_kind(const counted *p) { return 0x500000000ull | p->id; }
static void a_counted(counted *o, uint32_t id, uint32_t held) {
  memset(o, 0, sizeof *o), o->vtable = G(counted_methods), o->held = held, o->id = id;
}
static uint32_t odd_or(uint32_t v) { return busy_rnd(3) ? v : (uint32_t)busy_rnd(0); }
static void keys(void) {
  enum { NODES = 9, TABLE = 0x470 + 0x20 * 40 };
  static uint8_t table[3][TABLE], owner[0x40], node[NODES][0x40], mesh[0x200];
  static counted property[3], ref[2 * NODES], refs_were[2 * NODES], y[2 * NODES];
  static entry entries[3];
  uint64_t *const its_owner = (uint64_t *)RC_A(RC_ADDR(keyed_owner)), was = *its_owner;
  uint32_t found = 0;
  for (int t = 0; t < 20000; t++) {
    many(table[0], TABLE / 4), memcpy(table[1], table[0], TABLE), memcpy(table[2], table[0], TABLE);
    // (0: it ends as it is let go)
    for (uint32_t k = 0; k < 2 * NODES; k++)
      a_counted(&ref[k], k, (uint32_t)busy_rnd(4));
    memcpy(refs_were, ref, sizeof ref);
    for (int k = 0; k < 3; k++) {
      a_counted(&property[k], busy_rnd(2) ? 14 : (uint32_t)busy_rnd(20), 1);
      AT(&property[k], 0x48, uint16_t) = (uint16_t)busy_rnd(40);
      entries[k] = (entry){k < 2 ? G(&entries[k + 1]) : 0, 0, G(&property[k])};
    }
    AT(mesh, RC_OFF(object_properties), uint64_t) = busy_rnd(9) ? G(entries) : 0;
    // a tree in order of its keys: the least on the left
    uint32_t key[NODES] = {0};
    const int n = (int)busy_rnd(NODES + 1);
    for (int k = 0; k < n; k++) key[k] = (k ? key[k - 1] : 0xecfe0010u) + (uint32_t)busy_rnd(5);
    memset(node, 0, sizeof node);
    for (int k = 0; k < n; k++) {
      AT(node[k], RC_OFF(keyed_key), uint32_t) = key[k];
      AT(node[k], RC_OFF(keyed_refs), uint64_t) = busy_rnd(5) ? G(&ref[2 * k]) : 0;
      AT(node[k], RC_OFF(keyed_refs) + 8, uint64_t) = busy_rnd(5) ? G(&ref[2 * k + busy_rnd(2)]) : 0;
    }
    uint64_t *at = &AT(owner, RC_OFF(keyed_root), uint64_t);
    struct { int lo, hi; uint64_t *at; } todo[2 * NODES + 2] = {{0, n, at}};
    for (int left = 1; left;) {
      const int lo = todo[--left].lo, hi = todo[left].hi;
      at = todo[left].at;
      if (lo >= hi) {
        *at = 0;
        continue;
      }
      const int mid = lo + (int)busy_rnd((uint64_t)(hi - lo));
      *at = G(node[mid]);
      todo[left].lo = lo, todo[left].hi = mid, todo[left++].at = &AT(node[mid], RC_OFF(keyed_less), uint64_t);
      todo[left].lo = mid + 1, todo[left].hi = hi, todo[left++].at = &AT(node[mid], RC_OFF(keyed_more), uint64_t);
    }
    *its_owner = busy_rnd(20) ? G(owner) : 0;
    const uint64_t of = busy_rnd(20) ? G(mesh) : 0, unused = odd_or(0);
    tolds = 0;
    busy_game(RC_ADDR(highway_mesh_ref), ARGS(G(table[1]), of, unused), NO_FLOATS, out);
    uint64_t place[3];
    for (int k = 0; k < 3; k++) {
      place[k] = AT(&property[k], 0x40, uint64_t), AT(&property[k], 0x40, uint64_t) = 0;
      if (place[k]) place[k] -= G(table[1]);
    }
    keep(), memcpy(y, ref, sizeof y), memcpy(ref, refs_were, sizeof ref);
    busy_native(RC_FN(highway_mesh_ref), ARGS(G(table[2]), of, unused), NO_FLOATS, out);
    int same = 1;
    for (int k = 0; k < 3; k++) {
      const uint64_t z = AT(&property[k], 0x40, uint64_t);
      same &= (z ? z - G(table[2]) : 0) == place[k];
    }
    found += memcmp(table[0], table[1], TABLE) != 0;
    BUSY_CHECK(same && as_kept() && !memcmp(table[1], table[2], TABLE) && !memcmp(y, ref, sizeof y),
               "a mesh's key, case %d", t);
  }
  *its_owner = was;
  BUSY_CHECK(found > 1000, "next to no key was found");
}

// --- a map of names -------------------------------------------------------------------------------------------------
typedef struct { uint64_t next, name, ref; uint32_t id, gone; } named;
static void its_name_gone(const void *map, const named *e) { tell(0x18), tell(G(map)), tell(e->id); }
static void its_entry_gone(const void *map, named *e) {  // as the map's does: the reference let go, the entry freed
  counted *o = (counted *)(uintptr_t)e->ref;
  tell(0x28), tell(G(map)), tell(e->id), e->gone = 1;
  if (o && !--o->held) its_end(o);
}
static void names(void) {
  enum { ENTRIES = 40, RINGS = 11 };
  static uint8_t self[0x40];
  static uint64_t map_methods[8], ring[RINGS];
  static named e[ENTRIES], first[ENTRIES], y[ENTRIES];
  static counted ref[ENTRIES], refs_were[ENTRIES], y_ref[ENTRIES];
  static char text[ENTRIES][8];
  uint32_t taken = 0;
  for (int k = 0; k < 8; k++) map_methods[k] = G(stray);
  map_methods[3] = G(its_name_gone), map_methods[5] = G(its_entry_gone);
  const uint8_t *const lock = (const uint8_t *)RC_A(RC_ADDR(named_lock));
  for (int t = 0; t < 20000; t++) {
    const uint32_t rings = busy_rnd(30) ? 1 + (uint32_t)busy_rnd(RINGS) : 0, n = (uint32_t)busy_rnd(ENTRIES + 1);
    uint64_t rings_were[RINGS], y_ring[RINGS];
    uint8_t before[0x40], y_self[0x40];
    memset(self, 0x5a, sizeof self), memset(ring, 0, sizeof ring);
    for (uint32_t k = 0; k < ENTRIES; k++) a_counted(&ref[k], k, 0), memset(&e[k], 0, sizeof e[k]);
    for (uint32_t k = 0; k < n && rings; k++) {
      const uint64_t length = busy_rnd(7), same = busy_rnd(12);
      for (uint64_t j = 0; j < 8; j++) text[k][j] = j < length ? (char)(1 + busy_rnd(255)) : 0;
      if (!same && k) memcpy(text[k], text[busy_rnd(k)], 8);  // a name twice
      uint32_t hash = 0;
      for (const char *c = text[k]; *c; c++) hash = hash * 33 + (uint32_t)(int32_t)(int8_t)*c;
      counted *o = busy_rnd(9) ? &ref[busy_rnd(9) ? k : busy_rnd(ENTRIES)] : NULL;
      if (o) o->held++;
      e[k] = (named){ring[hash % rings], G(text[k]), G(o), k, 0}, ring[hash % rings] = G(&e[k]);
    }
    for (uint32_t k = 0; k < ENTRIES; k++) ref[k].held += busy_rnd(2) ? (uint32_t)busy_rnd(3) : 0;
    AT(self, 0x10, void *) = map_methods, AT(self, 0x18, uint32_t) = rings, AT(self, 0x20, void *) = ring;
    AT(self, 0x28, uint32_t) = n;
    memcpy(first, e, sizeof e), memcpy(refs_were, ref, sizeof ref), memcpy(rings_were, ring, sizeof ring);
    memcpy(before, self, sizeof self);
    tolds = 0;
    busy_game(RC_ADDR(named_let_go), ARGS(G(self)), NO_FLOATS, out);
    keep(), memcpy(y, e, sizeof e), memcpy(y_ref, ref, sizeof ref), memcpy(y_ring, ring, sizeof ring);
    memcpy(y_self, self, sizeof self), taken += kepts;
    const uint32_t times = AT(lock, 0x48, uint32_t);
    memcpy(e, first, sizeof e), memcpy(ref, refs_were, sizeof ref), memcpy(ring, rings_were, sizeof ring);
    memcpy(self, before, sizeof self);
    busy_native(RC_FN(named_let_go), ARGS(G(self)), NO_FLOATS, out);
    BUSY_CHECK(as_kept() && !memcmp(y, e, sizeof e) && !memcmp(y_ref, ref, sizeof ref) &&
                   !memcmp(y_ring, ring, sizeof ring) && !memcmp(y_self, self, sizeof self) &&
                   times == AT(lock, 0x48, uint32_t),
               "a map of names, case %d", t);
  }
  BUSY_CHECK(taken > 1000, "next to nothing was taken out of the maps");
}

// --- a line drawn through heights -----------------------------------------------------------------------------------
static struct { uint8_t bytes[0x80]; } stream;
static uint8_t vertices[32 * 2 * 300 + 64] __attribute__((aligned(16)));
static uint32_t each_vertex;
static uint64_t its_may_open(void *self) { return tell(0xe0), tell(self == &stream), 0xabcd01; }
static void *its_open(void *self, uint32_t how) {
  tell(0xf0), tell(self == &stream), tell(how), AT(&stream, 0x62, uint8_t) = 1;
  return vertices;
}
static uint64_t its_each(void *self) { return tell(0x98), tell(self == &stream), 0xabcd00000000 | each_vertex; }
static void its_close(void *self, uint32_t how) {
  tell(0xf8), tell(self == &stream), tell(how & 255), AT(&stream, 0x62, uint8_t) = 0;
}
static void lines(void) {
  static uint64_t methods[40];
  static uint8_t self[0x40], mesh[0x200], y[sizeof vertices], was[sizeof vertices];
  static struct { uint64_t a, stream, part, names; uint32_t used, b; } ref;
  static struct { uint64_t a, name; uint32_t number, b; } called_[2];
  static struct { uint32_t from, count; } parts[3];
  static struct { uint32_t offset, kind; } element[2];
  static uint64_t streams[1];
  static uint16_t part;
  static float height[320];
  static const uint32_t sizes[] = {12, 16, 20, 24, 32};
  for (int k = 0; k < 40; k++) methods[k] = G(stray);
  methods[28] = G(its_may_open), methods[30] = G(its_open), methods[19] = G(its_each), methods[31] = G(its_close);
  AT(&stream, 0, void *) = methods, AT(&stream, 0x30, void *) = parts, AT(&stream, 0x40, void *) = element;
  AT(&stream, 0x4c, uint32_t) = 2;
  streams[0] = G(&ref), AT(mesh, 0x168, void *) = streams, AT(mesh, 0x174, uint32_t) = 1;
  ref.stream = G(&stream), ref.part = G(&part), ref.names = G(called_);
  called_[0].name = 0, called_[0].number = 7;
  called_[1].name = *(const uint64_t *)RC_A(RC_ADDR(name_position)), called_[1].number = 0;
  uint64_t in_all = 0;
  for (int t = 0; t < 8000; t++) {
    odd_one = t % 4 ? 1000000 : 60;
    const uint32_t count = busy_rnd(9) ? 2 + (uint32_t)busy_rnd(255) : (uint32_t)busy_rnd(3);
    each_vertex = sizes[busy_rnd(COUNT(sizes))], part = (uint16_t)busy_rnd(3);
    parts[part].from = (uint32_t)busy_rnd(20), parts[part].count = 2 * count;
    element[1].offset = each_vertex > 12 ? (uint32_t)busy_rnd(2) * 4 : 0, element[1].kind = 0x30437;
    many(height, 320), many(vertices, sizeof vertices / 4), memcpy(was, vertices, sizeof was);
    AT(self, 0x10, void *) = height, AT(self, 0x18, uint32_t) = busy_rnd(30) ? count : 0, AT(self, 0x20, void *) = mesh;
    AT(self, 0x28, void *) = mesh, AT(self, 0x30, float) = busy_rnd(9) ? from_to(0, .1f) : some();
    tolds = 0;
    busy_game(RC_ADDR(line_drawn), ARGS(G(self)), NO_FLOATS, out);
    keep(), memcpy(y, vertices, sizeof y), memcpy(vertices, was, sizeof was), in_all += kepts;
    busy_native(RC_FN(line_drawn), ARGS(G(self)), NO_FLOATS, out);
    size_t at = 0;
    const uint32_t *p = (const uint32_t *)y, *q = (const uint32_t *)vertices;
    while (at < sizeof y / 4 && p[at] == q[at]) at++;
    BUSY_CHECK(as_kept() && at == sizeof y / 4, "a line of %u, case %d: at 0x%zx %08x, not %08x", count, t, 4 * at,
               at < sizeof y / 4 ? q[at] : 0, at < sizeof y / 4 ? p[at] : 0);
  }
  odd_one = 200;
  BUSY_CHECK(in_all > 8000 * 12, "no line was drawn");
}

// --- what the highway shows -----------------------------------------------------------------------------------------
// Its objects are of a class of the test's own, which nothing is known of: the game's walk asks for it, and goes on
static void its_view(void *view) { tell(0x30), tell(G(view)); }
static void its_view_done(void *view) { tell(0x38), tell(G(view)); }
static uint64_t its_class(void *o) {
  static uint64_t class[4];  // (its parent: none)
  return tell(4), tell(G(o)), G(class);
}
static void gathered(void) {
  enum { OBJECTS = 24 };
  static uint8_t object[OBJECTS][0x200], view[0x40], before[sizeof highway], y[sizeof highway];
  static uint64_t view_methods[16], object_methods[48];
  static entry roots[OBJECTS];
  uint32_t shown = 0;
  for (int k = 0; k < 16; k++) view_methods[k] = G(stray);
  for (int k = 0; k < 48; k++) object_methods[k] = G(stray);
  view_methods[RC_SLOT(view_begin)] = G(its_view), view_methods[RC_SLOT(view_end)] = G(its_view_done);
  object_methods[RC_SLOT(object_class)] = G(its_class);
  AT(view, 0, void *) = view_methods;
  for (int t = 0; t < 6000; t++) {
    memset(highway, 0, sizeof highway);
    a_view(camera + RC_OFF(object_world), (view_of *)(camera + RC_OFF(camera_frustum)), t % 3);
    AT(highway, RC_OFF(gatherer_camera), void *) = camera, AT(highway, RC_OFF(gatherer_view), void *) = view;
    const uint64_t n = busy_rnd(OBJECTS + 1);
    for (uint64_t k = 0; k < OBJECTS; k++) {
      memset(object[k], 0, sizeof object[k]), AT(object[k], 0, void *) = object_methods;
      AT(object[k], RC_OFF(object_flags), uint16_t) = (uint16_t)(busy_rnd(3) ? 0 : busy_rnd(0));
      many(object[k] + RC_OFF(object_sphere), 4);
      roots[k] = (entry){k + 1 < n ? G(&roots[k + 1]) : 0, 0, G(object[k])};
    }
    AT(highway, RC_OFF(gatherer_roots), uint64_t) = n ? G(roots) : 0;
    memcpy(before, highway, sizeof highway), tolds = 0;
    busy_game(RC_ADDR(highway_gather), ARGS(G(highway)), NO_FLOATS, out);
    keep(), memcpy(y, highway, sizeof y), memcpy(highway, before, sizeof y), shown += kepts;
    busy_native(RC_FN(highway_gather), ARGS(G(highway)), NO_FLOATS, out);
    BUSY_CHECK(as_kept() && !memcmp(y, highway, sizeof y), "what the highway shows, case %d", t);
  }
  BUSY_CHECK(shown > 6000 * 6, "next to nothing was shown");
}
#endif

static void run(void) {
  planes(), spheres(), sorted(), timed(), beams();
#if defined(__x86_64__)
  counted_methods[0] = 0;
  for (int k = 0; k < 48; k++) counted_methods[k] = G(stray);
  counted_methods[2] = G(its_end), counted_methods[RC_SLOT(property_kind)] = G(its_kind);
  keys(), names(), lines(), gathered();
#endif
}

int main(int argc, char **argv, char **envp) {
  return busy_main("the note highway", run, argc, argv, envp);
}
