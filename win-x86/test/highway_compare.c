// What the game thread does around the note highway, native (win-x86/shims/win32_highway.c), held to the game's own
// code, translated, in one process, on made-up meshes, nodes and lists. engine_compare.h has how it is started.
//
// Every call is made from the same memory with the game's own, with the native one and with the check on: what it
// answers, what a callee keeps, the calls it makes of methods (this test's own, which write down who was called with
// what, and change what is being walked), and all of the memory afterwards have to be the same.
// HIGHWAY_NO_TIMES=1 leaves out the times.
#include "engine_compare.h"
#include "win32_native.h"
#include "win32_scene.h"
#include "win32_trail.h"

extern w32_native w32_native_highway, w32_native_scene;

#define ROOM (64u << 10)
static uint32_t memory, used;
static uint8_t *before, *after[2];
static uint32_t room(uint32_t n) {  // n bytes in the memory, now and then with a gap before them
  const uint32_t g = memory + used + 16 * below(3);
  used = (g - memory + n + 15) & ~15u;
  if (used > ROOM) fprintf(stderr, "the made-up memory is too small\n"), exit(2);
  return g;
}
static void fresh(void) {  // all of it numbers that mean nothing, so that a read out of place shows
  uint32_t *p = RC32_H(memory);
  for (uint32_t k = 0; k < ROOM / 4; k++) p[k] = 0x7ff00000u | (k * 2654435761u >> 16);
  used = 0;
}

// --- the test's own methods: who was called with what, in order
#define CALLS 4096u
static struct call { uint32_t what, self, arg; } calls[3][CALLS];
static uint32_t ncalls[3], now_calls, dice_state;
static uint32_t dice(uint32_t n) {  // the methods' own, the same for each way
  dice_state = dice_state * 1664525u + 1013904223u;
  return (uint32_t)((uint64_t)dice_state * n >> 32);
}
static void (*change)(uint32_t self);  // what a method does to what is being walked
static void note(uint32_t what, uint32_t self, uint32_t arg) {
  const uint32_t n = ncalls[now_calls]++;
  if (n < CALLS) calls[now_calls][n] = (struct call){what, self, arg};
}
static void called(uint32_t what, uint32_t self, uint32_t arg) {
  note(what, self, arg);
  if (change) change(self);
}
static int same_calls(int a, int b) {
  const uint32_t n = ncalls[a] < CALLS ? ncalls[a] : CALLS;
  return ncalls[a] == ncalls[b] && !memcmp(calls[a], calls[b], sizeof **calls * n);
}

// The call three ways from the same memory; what it answers
static uint32_t before_each;  // a byte of the game's own data that is the same before each way too, and its value after
static uint8_t before_value, *each_after;
#define ANY_ANSWER 1  // the function answers nothing: what eax holds afterwards doesn't matter
#define LOW_BYTE 2    // yes or no, in al
static uint32_t three_ways(const char *what, rc_fn f, const uint32_t in[8], const uint32_t *a, int n, int pops, int how,
                           uint64_t no) {
  uint32_t r[3];
  const uint32_t seed = rnd();
  memcpy(before, RC32_H(memory), ROOM);
  for (int s = 0; s < 3; s++) {
    if (s) memcpy(RC32_H(memory), before, ROOM);
    w32_native_highway.mode = (int[]){W32_GAMES_OWN, W32_NATIVE, W32_BOTH}[s];
    now_calls = (uint32_t)s, ncalls[s] = 0, dice_state = seed;
    if (before_each) *(uint8_t *)RC32_H(before_each) = before_value;
    r[s] = run(f, in, a, n, pops, KEPT, what, no);
    if (before_each) each_after[s] = *(uint8_t *)RC32_H(before_each);
    if (s < 2) memcpy(after[s], RC32_H(memory), ROOM);
  }
  checks++;
  if (how & LOW_BYTE) for (int s = 0; s < 3; s++) r[s] &= 0xff;
  if (!(how & ANY_ANSWER) && (r[0] != r[1] || r[0] != r[2])) differ(what, no);
  if (memcmp(after[0], after[1], ROOM) && !same_floats(after[0], after[1], ROOM / 4)) differ(what, no);
  if (memcmp(after[0], RC32_H(memory), ROOM) && !same_floats(after[0], RC32_H(memory), ROOM / 4))
    differ("the game's with the check on", no);
  if (!same_calls(0, 1) || !same_calls(0, 2)) differ("the calls it makes", no);
  if (w32_native_highway.bad) differ("the game's check finds something", no);
  w32_native_highway.bad = 0;
  return r[0];
}

// --- a mesh's stream by the name of what is in it -----------------------------------------------------------------
void RC_FN(mesh_stream_find)(rc_ctx *c);
static uint64_t streams_found;
static uint32_t names[8];
static uint32_t a_mesh(uint32_t (*take)(uint32_t), uint32_t streams) {
  const uint32_t mesh = take(0x160), refs = take(4 * streams + 4);
  wr(mesh + RC_OFF(mesh_streams), refs), wr(mesh + RC_OFF(mesh_streams_used), streams);
  for (uint32_t i = 0; i < streams; i++) {
    const uint32_t ref = take(0x10), stream = take(0x60), n = below(6) ? 1 + below(3) : below(2) * below(9);
    const uint32_t at = take(8 * n + 8);
    wr(refs + 4 * i, ref), wr(ref, stream), wr(ref + RC_OFF(stream_ref_names), at);
    wr(stream + RC_OFF(stream_elements_used), n);
    for (uint32_t k = 0; k < n; k++)
      wr(at + 8 * k, names[below(8)]), wr(at + 8 * k + 4, below(3) ? below(2) : below(5) ? below(4) : rnd());
  }
  return mesh;
}
static void a_stream(uint64_t no) {
  fresh();
  for (int k = 0; k < 8; k++) names[k] = below(4) ? 0x01f04000 + 4 * below(64) : below(2) ? 0 : rnd();
  const uint32_t mesh = a_mesh(room, below(8) ? 1 + below(9) : 0), name = room(4), out = room(4);
  const uint32_t out2 = below(9) ? room(4) : out;
  uint32_t number = below(3) ? below(2) : below(4);
  wr(name, names[below(8)]);
  if (below(2) && rd(mesh + RC_OFF(mesh_streams_used))) {  // one that is there, maybe not the first of its kind
    const uint32_t ref = rd(rd(mesh + RC_OFF(mesh_streams)) + 4 * below(rd(mesh + RC_OFF(mesh_streams_used))));
    const uint32_t n = rd(rd(ref) + RC_OFF(stream_elements_used));
    const uint32_t at = rd(ref + RC_OFF(stream_ref_names)) + 8 * below(n);
    if (n) wr(name, rd(at)), number = rd(at + 4);
  }
  // (what it writes over the names it looks through, too)
  const uint32_t to = below(20) ? out : name;
  const uint32_t in[8] = {mesh, 0x22222222, 0x33333333, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  const uint32_t a[] = {name, number, to, out2};
  streams_found += three_ways("a mesh's stream", RC_FN(mesh_stream_find), in, a, 4, 4, 0, no) & 1;
}

// --- what of the highway's scene is in the picture ----------------------------------------------------------------
// A list of things at the top of a scene, hidden and shown, whose class is a method of this test's: it says none, so
// that the walk below them ends there, and every one that is asked is written down. On the way things are hidden and
// shown, and the list is cut and goes on elsewhere.
void RC_FN(highway_gather)(rc_ctx *c);
static uint32_t highway, camera, views[2], things[64], items[64], nthings;
static uint64_t asked;
static void a_change_of_the_list(uint32_t self) {
  (void)self;
  if (!nthings || dice(4)) return;
  const uint32_t k = dice(nthings), j = dice(nthings);
  switch (dice(6)) {
    case 0: *(uint8_t *)RC32_H(things[k] + RC_OFF(object_flags)) ^= 1; break;
    case 1: wr(items[k], 0); break;
    case 2: if (j > k) wr(items[k], items[j]); break;  // (never back, or it would go round)
    case 3: wr(items[k] + RC_OFF(list_item_value), things[j]); break;
    case 4: wr(highway + RC_OFF(gatherer_roots), items[k]); break;
    case 5: wr(highway + RC_OFF(gatherer_view), views[dice(2)]); break;
  }
}
static uint64_t m_class(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, (void)a, called(1, self, 0); return 0; }
static uint64_t m_begin(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, (void)a, called(2, self, 0); return 0; }
static uint64_t m_end(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, (void)a, called(3, self, 0); return 77; }
static uint64_t m_run(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, note(a[1], a[2], 0), called(4, self, a[0]);
  return 0;
}
static uint32_t thing_class, view_class, timed_class, counted_class;
static uint64_t m_free(rc_ctx *c, uint32_t self, const uint32_t *a);
static void classes(void) {
  counted_class = w32_galloc(4 * 64);
  for (uint32_t k = 0; k < 64; k++) wr(counted_class + 4 * k, 0);
  wr(counted_class + 4 * RC_SLOT(object_free), w32_hostfn_new("m_free", W32_THISCALL, 0, m_free, 0));
  thing_class = w32_galloc(4 * 64), view_class = w32_galloc(4 * 64), timed_class = w32_galloc(4 * 64);
  for (uint32_t k = 0; k < 64; k++) wr(thing_class + 4 * k, 0), wr(view_class + 4 * k, 0), wr(timed_class + 4 * k, 0);
  wr(thing_class + 4 * RC_SLOT(object_class), w32_hostfn_new("m_class", W32_THISCALL, 0, m_class, 0));
  wr(view_class + 4 * RC_SLOT(view_begin), w32_hostfn_new("m_begin", W32_THISCALL, 0, m_begin, 0));
  wr(view_class + 4 * RC_SLOT(view_end), w32_hostfn_new("m_end", W32_THISCALL, 0, m_end, 0));
  wr(timed_class + 4 * RC_SLOT(timed_run), w32_hostfn_new("m_run", W32_THISCALL, 3, m_run, 0));
}
static uint32_t a_property_list(uint32_t (*take)(uint32_t), uint32_t n) {
  uint32_t first = 0;
  while (n--) {
    const uint32_t at = take(12), p = below(9) ? take(0x40) : 0;
    wr(at, first), wr(at + 4, 0), wr(at + RC_OFF(list_item_value), p), first = at;
  }
  return first;
}
static void a_highway(uint32_t (*take)(uint32_t)) {
  highway = take(0xc0), camera = take(0x160);
  for (int k = 0; k < 2; k++) wr(views[k] = take(0x20), view_class);
  wr(highway + RC_OFF(gatherer_camera), camera), wr(highway + RC_OFF(gatherer_view), views[0]);
  fill(camera + RC_OFF(object_world), 13, 0);
  static const float looks[13] = {-0.5f, 0.5f, 0.4f, -0.4f, 1, 5000, 0, 0, 1, 1, 0, 1, 1};
  for (uint32_t k = 0; k < 13; k++) {
    const float v = looks[k] * (1 + 0.1f * (float)below(4));
    memcpy(RC32_H(camera + RC_OFF(camera_view) + 4 * k), &v, 4);
  }
}
static void a_gathering(uint64_t no) {
  fresh(), a_highway(room);
  if (!below(8)) fill(camera + RC_OFF(object_world), 13, 4), fill(camera + RC_OFF(camera_view), 13, 4);
  nthings = below(6) ? below(40) : below(2);
  uint32_t first = 0;
  for (uint32_t k = nthings; k--;) {
    things[k] = room(0xe0), items[k] = room(12);
    wr(things[k], thing_class), wr(things[k] + RC_OFF(object_flags), rnd() & (below(3) ? ~1u : ~0u));
    wr(items[k], first), wr(items[k] + RC_OFF(list_item_value), things[k]), first = items[k];
  }
  wr(highway + RC_OFF(gatherer_roots), first);
  const uint32_t meshes = room(4 * 40), n = below(40), list = highway + RC_OFF(gatherer_list);
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t mesh = room(0xc0);
    wr(meshes + 4 * k, mesh), wr(mesh + RC_OFF(object_properties), a_property_list(room, below(5)));
  }
  wr(list, meshes), wr(list + 4, n), wr(list + 8, 40);
  const uint32_t in[8] = {0x11111111, highway, 0x33333333, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  change = below(3) ? a_change_of_the_list : 0;
  w32_native_scene.mode = below(4) ? W32_NATIVE : W32_GAMES_OWN;  // (whichever walk is called for each)
  three_ways("what is in the picture", RC_FN(highway_gather), in, 0, 0, 0, 0, no);
  change = 0, asked += ncalls[0], w32_native_scene.mode = W32_NATIVE;
}

// --- the meshes from far to near ------------------------------------------------------------------------------------
void RC_FN(highway_sort)(rc_ctx *c);
static void a_sort(uint64_t no) {
  fresh();
  const uint32_t n = below(4) ? below(24) : below(700), self = room(0x100), list = room(16), meshes = room(4 * n + 4);
  const uint32_t keys = room(4 * n + 4), few = below(2) ? 1 + below(6) : 0;
  const int style = below(5) ? 1 : 2 + (int)below(3);
  wr(self + RC_OFF(highway_depths), keys), wr(list, meshes);
  for (uint32_t k = 0; k < n; k++) {
    const float v = (float)below(few);
    wr(meshes + 4 * k, 0x03000000 + 16 * k), wr(keys + 4 * k, odd_float(style));
    if (few) memcpy(RC32_H(keys + 4 * k), &v, 4);  // many as far away as each other
    if (no % 7 == 0) wr(keys + 4 * k, 0x3f800000 + (no & 1 ? k : n - k));  // in order already, either way
  }
  uint32_t first = 0, last = n - 1;
  if (n && !below(4)) first = below(n), last = below(n);  // (a part of them, or an empty one)
  const uint32_t in[8] = {0x11111111, self, 0x33333333, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  three_ways("far to near", RC_FN(highway_sort), in, (uint32_t[]){list, first, last}, 3, 3, ANY_ANSWER, no);
}

// --- what is on at this time ---------------------------------------------------------------------------------------
void RC_FN(timed_run)(rc_ctx *c);
static uint64_t ran;
static uint32_t timed;
static void a_change_of_time(uint32_t self) {
  if (dice(4)) return;
  switch (dice(4)) {
    case 0: *(uint8_t *)RC32_H(RC_ADDR(timed_whole)) ^= 1; break;
    case 1: {  // a row becomes another
      const uint32_t rows = timed + RC_OFF(timed_rows), to = rows + 12 * dice(4), from = rows + 12 * dice(4);
      memmove(RC32_H(to), RC32_H(from), 12);
      break;
    }
    case 2: wr(self + RC_OFF(timed_end), 0); break;
    case 3: wr(timed, dice(5)); break;
  }
}
static void a_time(uint64_t no) {
  fresh();
  const uint32_t whole = RC_ADDR(timed_whole), clock = 0x1ee0bfc, was = rd(clock);  // (what the wait goes down by)
  const uint8_t whole_was = *(uint8_t *)RC32_H(whole);
  float t = 0.25f * (float)below(80);
  if (!below(30)) wr(memory, odd_float(3)), memcpy(&t, RC32_H(memory), 4);
  timed = room(0xa0);
  wr(timed, below(4) ? 1 + below(3) : below(2) ? below(6) : rnd());
  *(float *)RC32_H(timed + RC_OFF(timed_wait)) = -1;
  if (!below(12)) wr(timed + RC_OFF(timed_wait), below(2) ? 0x7fc00000 : 0x80800000);
  *(uint8_t *)RC32_H(timed + RC_OFF(timed_ready)) = 1;
  wr(clock, room(0xd0)), *(float *)RC32_H(rd(clock) + 0xc0) = 0.016f;
  if (!below(12)) *(float *)RC32_H(timed + RC_OFF(timed_wait)) = 1;  // it hasn't started: the game's own
  // (a wait of nothing is still one. A clock that goes back keeps it from ending here, where nothing is to start)
  if (!below(12)) wr(timed + RC_OFF(timed_wait), rnd() & 0x80000000), *(float *)RC32_H(rd(clock) + 0xc0) = -1;
  if (!below(12)) *(uint8_t *)RC32_H(timed + RC_OFF(timed_ready)) = 0;  // and here nothing is there to be ready
  for (uint32_t row = 0; row < 4; row++) {
    const uint32_t lists = below(8), at = room(12 * lists + 12), places = timed + RC_OFF(timed_rows) + 12 * row;
    wr(places, at), wr(places + 4, at + 12 * lists), wr(places + 8, at + 12 * lists);
    for (uint32_t k = 0; k <= lists; k++) {
      const uint32_t n = below(4) ? below(12) : below(40) * below(2), list = room(4 * n + 4);
      wr(at + 12 * k, list), wr(at + 12 * k + 4, list + 4 * n), wr(at + 12 * k + 8, list + 4 * n);
      float when = 0;
      for (uint32_t i = 0; i < n; i++) {
        const uint32_t o = room(0x10);
        when += 0.25f * (float)below(9);
        const float end = when + 0.25f * (float)below(12);
        wr(list + 4 * i, o), wr(o, timed_class);
        memcpy(RC32_H(o + RC_OFF(timed_begin)), &when, 4), memcpy(RC32_H(o + RC_OFF(timed_end)), &end, 4);
        if (!below(40)) wr(o + RC_OFF(timed_begin) + 4 * below(2), odd_float(3));
      }
    }
  }
  uint32_t fades = 0;
  if (below(4)) {
    fades = room(0x40);
    double over;
    memcpy(&over, RC32_H(RC_ADDR(timed_fade)), 8);
    *(float *)RC32_H(fades + RC_OFF(timed_fade_at)) = t + (float)over * (0.1f * (float)below(16) - 0.25f);
    if (!below(20)) wr(fades + RC_OFF(timed_fade_at), odd_float(3));
  }
  uint32_t a[4] = {timed, 0, fades, below(8)};
  memcpy(&a[1], &t, 4);
  if (!below(30)) a[3] = rnd();
  const uint32_t in[8] = {0x11111111, 0x22222222, 0x33333333, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  change = below(3) ? 0 : a_change_of_time;
  const uint8_t now_whole = !below(5);
  static uint8_t whole_after[3];
  before_each = whole, before_value = now_whole, each_after = whole_after;
  three_ways("what is on", RC_FN(timed_run), in, a, 4, 4, ANY_ANSWER, no);
  before_each = 0;
  if (whole_after[0] != whole_after[1] || whole_after[0] != whole_after[2]) differ("what is on", no);
  change = 0, ran += ncalls[0] / 2;
  wr(clock, was), *(uint8_t *)RC32_H(whole) = whole_was;
}

// --- counted references --------------------------------------------------------------------------------------------
void RC_FN(two_refs_set)(rc_ctx *c);
void RC_FN(keyed_ref)(rc_ctx *c);
static uint32_t refs[4], held[6];
static uint64_t ended, keys_found;
static uint64_t m_free(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, called(5, self, rd(self + 4));
  return 5;
}
static void a_change_of_refs(uint32_t self) {  // an object's end takes others with it, or puts others there
  (void)self;
  if (!dice(2)) wr(refs[dice(4)], dice(3) ? held[dice(6)] : 0);
}
static void counted(void) {
  for (int k = 0; k < 6; k++) {
    held[k] = room(0x10);
    wr(held[k], counted_class), wr(held[k] + RC_OFF(object_users), below(2) ? below(3) : below(9) ? below(100) : rnd());
  }
}
static uint32_t one_of_them(void) { return below(5) ? held[below(6)] : 0; }
static void two_references(uint64_t no) {
  fresh(), counted();
  const uint32_t at = room(24);
  for (uint32_t k = 0; k < 6; k++) wr(at + 4 * k, one_of_them());
  const uint32_t to = at + 8, from = at + 4 * below(5);  // (the one over the other, too)
  refs[0] = to, refs[1] = to + 4, refs[2] = from, refs[3] = from + 4;
  const uint32_t in[8] = {0x11111111, 0x22222222, 0x33333333, 0x44444444, 0, 0x55555555, 0x66666666, to};
  change = below(2) ? a_change_of_refs : 0;
  three_ways("two references", RC_FN(two_refs_set), in, &from, 1, 1, 0, no);
  change = 0, ended += ncalls[0];
}
static uint32_t tree(uint32_t (*take)(uint32_t), uint32_t n, uint32_t least, uint32_t step) {  // n keys in order
  if (!n) return 0;
  const uint32_t at = take(0x20), left = below(5) ? n / 2 : below(n);
  wr(at + RC_OFF(keyed_less), tree(take, left, least, step));
  wr(at + RC_OFF(keyed_more), tree(take, n - 1 - left, least + step * (left + 1), step));
  wr(at + RC_OFF(keyed_key), least + step * left);
  wr(at + RC_OFF(keyed_refs), one_of_them()), wr(at + RC_OFF(keyed_refs) + 4, one_of_them());
  return at;
}
static void a_key(uint64_t no) {
  fresh(), counted();
  const uint32_t owner = room(0x20), n = below(5) ? below(40) : below(2), step = below(3), least = rnd();
  const uint32_t many = step == 2 ? 100000000 : step;  // (the same one again and again; one after another; far apart)
  const uint32_t root = tree(room, n, step == 2 ? below(1000) : least > ~100u ? 0 : least, many);
  wr(owner + RC_OFF(keyed_root), root);
  uint32_t key = root ? rd(root + RC_OFF(keyed_key)) + many * (below(n + 2) - n / 2) : rnd();
  if (!below(5)) key += below(3) - 1;
  if (!below(20)) key = below(2) ? 0 : ~0u;
  const uint32_t in[8] = {key, 0x22222222, owner, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  // (and an object's end puts others in the tree, where the two were)
  const uint32_t at = root ? root + RC_OFF(keyed_refs) : owner + 0x18;
  refs[0] = refs[2] = at, refs[1] = refs[3] = at + 4, change = below(2) ? a_change_of_refs : 0;
  keys_found += three_ways("a key's reference", RC_FN(keyed_ref), in, 0, 0, 0, 0, no) != 0;
  change = 0, ended += ncalls[0];
}

// --- the walk over a map of names ------------------------------------------------------------------------------------
void RC_FN(named_next)(rc_ctx *c);
static uint64_t walked;
// A map whose entries are in the rings that the game's own hash of their names gives
static uint32_t a_name_map(uint32_t (*take)(uint32_t), uint32_t rings, uint32_t entries, uint32_t *first) {
  const uint32_t map = take(12), all = take(4 * rings);
  wr(map + 4, rings), wr(map + 8, all);
  for (uint32_t k = 0; k < rings; k++) wr(all + 4 * k, 0);
  for (uint32_t k = 0; k < entries; k++) {
    const uint32_t n = below(24), name = take(n + 1), e = take(12);
    uint8_t *t = RC32_H(name);
    uint32_t hash = 0;
    for (uint32_t j = 0; j < n; j++) t[j] = (uint8_t)(below(4) ? 'a' + below(26) : 1 + below(255));
    t[n] = 0;
    for (uint32_t j = 0; j < n; j++) hash = hash * 33 + (uint32_t)(int8_t)t[j];
    const uint32_t ring = all + 4 * (hash % rings);
    wr(e, rd(ring)), wr(e + 4, name), wr(e + 8, one_of_them()), wr(ring, e);
  }
  *first = 0;
  for (uint32_t k = 0; k < rings && !*first; k++) *first = rd(all + 4 * k);
  return map;
}
// The map's own methods: a name that is let go of, with its reference, and the entry's end
static uint32_t name_class;
static uint64_t m_let_go(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, called(14, self, a[0]);
  const uint32_t o = rd(a[0] + 8), users = o + RC_OFF(object_users);
  if (o) wr(users, rd(users) - 1), called(15, o, rd(users));
  return 5;
}
static uint64_t m_entry_end(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (its place is another's from now on)
  (void)c, called(16, self, a[0] + 31 * rd(a[0]));
  for (uint32_t k = 0; k < 3; k++) wr(a[0] + 4 * k, dice(1 << 30));
  return 5;
}
void RC_FN(named_let_go)(rc_ctx *c);
static uint64_t let_go, left;
static void names_let_go(uint64_t no) {
  fresh(), counted();
  uint32_t first;
  const uint32_t map = a_name_map(room, 1 + below(40), below(60), &first), self = room(0x18);
  for (uint32_t k = 0, rings = rd(map + 4); k < rings; k++)  // each its own reference, mostly; and some names twice
    for (uint32_t e = rd(rd(map + 8) + 4 * k), last = 0; e; last = e, e = rd(e)) {
      if (below(4) && rd(e + 8)) {
        const uint32_t o = room(0x10);
        wr(o, counted_class), wr(o + RC_OFF(object_users), 1 + (below(3) ? 0 : below(3))), wr(e + 8, o);
      }
      if (last && !below(3)) wr(e + 4, rd(last + 4));
    }
  uint32_t entries = 0;
  for (int k = 0; k < 6; k++) wr(held[k] + RC_OFF(object_users), below(2));
  for (uint32_t k = 0; k < rd(map + 4); k++)  // (every entry counts in what it has)
    for (uint32_t e = rd(rd(map + 8) + 4 * k); e; e = rd(e), entries++)
      for (int j = 0; j < 6; j++)
        if (rd(e + 8) == held[j]) wr(held[j] + RC_OFF(object_users), rd(held[j] + RC_OFF(object_users)) + 1);
  wr(self + 8, name_class), wr(self + 12, rd(map + 4)), wr(self + 16, rd(map + 8)), wr(self + 20, entries);
  const uint32_t in[8] = {rnd(), self, rnd(), rnd(), 0, rnd(), rnd(), rnd()}, lock = RC_ADDR(named_lock);
  const uint32_t by = rd(lock + 0x18), times = rd(lock + 0x1c);
  three_ways("names let go", RC_FN(named_let_go), in, 0, 0, 0, ANY_ANSWER, no);
  if (rd(lock + 0x18) != by || rd(lock + 0x1c) != times) differ("the names' lock", no);
  left += rd(self + 20), let_go += entries - rd(self + 20);
}
static uint32_t name_map, name_walk;
static void a_change_of_the_map(uint32_t self) {  // the walk's entry has another reference now, or is the last
  (void)self;
  const uint32_t e = rd(name_walk);
  if (dice(3) == 0) wr(e + 8, held[dice(6)]);
  if (dice(6) == 0) wr(e, 0);
}
static void a_walk(uint64_t no) {
  fresh();
  counted();
  uint32_t first;
  name_map = a_name_map(room, 1 + below(40), below(30), &first), name_walk = room(4);
  const uint32_t name = room(4), ref = room(4);
  if (!first) return;
  wr(name_walk, first), wr(ref, below(3) ? 0 : one_of_them());
  change = a_change_of_the_map;
  for (int k = 0; k < 40 && rd(name_walk); k++, walked++) {
    if (!below(8)) {  // from anywhere in it, not where the last step has ended
      const uint32_t at = rd(rd(name_map + 8) + 4 * below(rd(name_map + 4)));
      if (at) wr(name_walk, at);
    }
    const uint32_t in[8] = {rnd(), rnd(), name, rnd(), 0, rnd(), rnd(), rnd()};
    three_ways("a step of a walk over names", RC_FN(named_next), in, (uint32_t[]){name_map, name_walk, ref}, 3, 3,
               ANY_ANSWER, no);
    memcpy(RC32_H(memory), after[0], ROOM);
    for (int j = 0; j < 6; j++) if ((int32_t)rd(held[j] + 4) < 1) wr(held[j] + 4, 1 + below(3));
  }
  change = 0;
}

// --- a beam of light ---------------------------------------------------------------------------------------------------
void RC_FN(beam_step)(rc_ctx *c);
#define BEAMS_WHITE 0x1ee0595u  // two bytes, and from 0x1ee059c on three floats
static uint64_t beams;
static float part_of(float most) { return most * ((float)rnd() / 4294967296.0f); }
static uint32_t put_float(float f) { uint32_t u; return memcpy(&u, &f, 4), u; }
static uint32_t a_beam(uint32_t (*take)(uint32_t), uint32_t *a) {
  static const uint8_t numbers[9] = {0x80, 0x88, 0x90, 0x94, 0x98, 0x9c, 0xa0, 0xa4, 0xa8};
  const uint32_t b = take(0xb0), light = take(0x80), hue = take(0x60), eye = take(12), colour = take(12), loud = take(0x80);
  const float began = part_of(100), lasts = 0.5f + part_of(5), at = began + part_of(1.0f) * lasts;
  fill(b, 0xb0 / 4, 0), fill(light, 0x20, 0), fill(hue, 0x18, 0), fill(eye, 3, 1), fill(colour, 3, 0);
  *(uint8_t *)RC32_H(b + 0xc) = 1, *(uint8_t *)RC32_H(b + 0xd) = 1;
  wr(b + 0x10, light), wr(b + 0x7c, hue);
  for (int k = 0; k < 9; k++) wr(b + numbers[k], take(0x18)), wr(rd(b + numbers[k]) + 0x14, odd_float(0));
  for (uint32_t k = 0x14; k < 0x38; k += 4) wr(b + k, odd_float(k < 0x20 ? 1 : 0));
  wr(b + 0x38, put_float(began)), wr(b + 0x3c, put_float(began + part_of(1) * lasts)), wr(b + 0x40, put_float(began + lasts));
  for (uint32_t k = 0x6c; k < 0x7c; k += 4) wr(b + k, put_float(part_of(200)));
  for (uint32_t k = 0; k < 0x80; k += 4) wr(loud + k, put_float(part_of(120)));
  a[0] = b, a[1] = put_float(at), a[2] = put_float(part_of(0.1f)), a[3] = put_float(part_of(1));
  a[4] = put_float(part_of(1)), a[5] = colour, a[6] = loud;
  return eye;
}
static void a_light(uint64_t no) {
  fresh();
  uint32_t a[7];
  const uint32_t eye = a_beam(room, a), b = a[0];
  if (!below(8)) a[1] = rd(b + 0x38 + 4 * below(3));  // just at its begin, its top or its end
  if (!below(8)) a[1] = put_float(part_of(110));
  if (!below(8)) wr(b + 0x3c, rd(b + 0x38 + 8 * below(2)));  // (no time to its top, or from there)
  if (!below(12)) memcpy(RC32_H(b + 0x14), RC32_H(eye), 12);  // the eye is where it comes from
  if (!below(12)) a[3] = 0;
  if (!below(4)) {
    const int odd = 3 + (int)below(4);
    for (int k = 0; k < 2; k++) wr(b + 0x14 + 4 * below(9), odd_float(odd)), wr(b + 0x6c + 4 * below(4), odd_float(odd));
    if (below(2)) wr(a[6] + 4 * below(0x20), odd_float(odd));
    if (!below(4)) wr(b + 0x38 + 4 * below(4), odd_float(odd));
    if (!below(4)) a[1 + below(2)] = odd_float(odd);
    if (!below(4)) a[3] = odd_float(odd) & 0x7fffffff, a[4] = odd_float(odd);
  }
  // one that isn't on begins when its time has come, and one ends: both by calls of the engine's, which can't be made
  // here; so it isn't on only outside of its time
  float t, from, to;
  memcpy(&t, &a[1], 4), memcpy(&from, RC32_H(b + 0x38), 4), memcpy(&to, RC32_H(b + 0x40), 4);
  if (0 <= to && to <= t) *(uint8_t *)RC32_H(b + 0xd) = 0;
  else if (!(0 <= from && from <= t && to > t) && !below(3)) *(uint8_t *)RC32_H(b + 0xd) = 0;
  beams += *(uint8_t *)RC32_H(b + 0xd);
  const uint32_t was = rd(BEAMS_WHITE & ~3u);
  *(uint8_t *)RC32_H(BEAMS_WHITE) = !below(4), *(uint8_t *)RC32_H(BEAMS_WHITE + 1) = !below(4);
  for (uint32_t k = 0; k < 3; k++) wr(0x1ee059c + 4 * k, odd_float(0));
  const uint32_t in[8] = {eye, rnd(), rnd(), rnd(), 0, rnd(), rnd(), rnd()};
  three_ways("a beam of light", RC_FN(beam_step), in, a, 7, 7, ANY_ANSWER, no);
  wr(BEAMS_WHITE & ~3u, was);
}

// --- a line drawn through heights ----------------------------------------------------------------------------------------
void RC_FN(line_drawn)(rc_ctx *c);
#define STREAM_NAME 0x1f04dfcu
static uint32_t line_data, line_each, stream_class, data_class, line_empty;
static uint64_t m_ready(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, called(10, self, a[0]); return !line_empty; }
static uint64_t m_open(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, called(11, self, a[0]); return line_data; }
static uint64_t m_close(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, called(12, self, (uint8_t)a[0]); return 5; }  // (a byte)
static uint64_t m_each(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c, (void)a, called(13, self, 0); return line_each; }
static void line_classes(void) {
  stream_class = w32_galloc(0x60), data_class = w32_galloc(0x10);
  wr(stream_class + 0x4c, w32_hostfn_new("ready", W32_THISCALL, 1, m_ready, 0));
  wr(stream_class + 0x54, w32_hostfn_new("open", W32_THISCALL, 1, m_open, 0));
  wr(stream_class + 0x58, w32_hostfn_new("close", W32_THISCALL, 1, m_close, 0));
  wr(data_class + 8, w32_hostfn_new("each", W32_THISCALL, 0, m_each, 0));
}
// A mesh with a stream of places among others, and a line of some heights
static uint32_t a_line(uint32_t (*take)(uint32_t), uint32_t count) {
  const uint32_t line = take(0x20), mesh = a_mesh(take, 1 + below(3)), refs = rd(mesh + RC_OFF(mesh_streams));
  const uint32_t heights = take(4 * count + 4), used = rd(mesh + RC_OFF(mesh_streams_used)), from = below(4);
  // (a stream that can't be opened: the game writes at nowhere then, unless there is nothing to write)
  line_empty = !count && !from && below(2);
  line_each = 12 + 4 * below(4), line_data = take(line_each * 2 * (count + from) + 0x40);
  for (uint32_t i = 0; i < used; i++) {
    const uint32_t ref = rd(refs + 4 * i), stream = rd(ref), parts = take(0x20), elements = take(8 * 9);
    wr(stream, stream_class), wr(stream + 0x10, data_class), wr(stream + 0x18, parts), wr(stream + 0x24, elements);
    *(uint8_t *)RC32_H(stream + 0x3e) = below(4) != 0;
    const uint32_t part = below(3), at = take(4);
    wr(ref + 4, at), wr(at, part | rnd() << 16);
    wr(parts + 8 * part, 2 * from), wr(parts + 8 * part + 4, 2 * count);
    for (uint32_t k = 0; k < 9; k++) wr(elements + 8 * k, 4 * below(3)), wr(elements + 8 * k + 4, below(12) ? 0x30437 : 0x20437);
  }
  const uint32_t which = rd(refs + 4 * below(used)), n = rd(rd(which) + RC_OFF(stream_elements_used));
  if (n) wr(rd(which + RC_OFF(stream_ref_names)), rd(STREAM_NAME)), wr(rd(which + RC_OFF(stream_ref_names)) + 4, 0);
  fill(heights, (int)count + 1, below(4) ? 0 : 4);
  wr(line + 8, heights), wr(line + 0xc, count), wr(line + 0x10, mesh), wr(line + 0x14, 1), wr(line + 0x18, odd_float(below(8) ? 0 : 4));
  return line;
}
static uint32_t line_named(uint32_t line) {  // whether its mesh has the stream (the game reads from nowhere if not)
  const uint32_t mesh = rd(line + 0x10), refs = rd(mesh + RC_OFF(mesh_streams));
  for (uint32_t i = 0; i < rd(mesh + RC_OFF(mesh_streams_used)); i++) {
    const uint32_t ref = rd(refs + 4 * i), names_ = rd(ref + RC_OFF(stream_ref_names));
    for (uint32_t k = 0; k < rd(rd(ref) + RC_OFF(stream_elements_used)); k++)
      if (rd(names_ + 8 * k) == rd(STREAM_NAME) && !rd(names_ + 8 * k + 4))
        return rd(rd(rd(ref) + 0x24) + 8 * k + 4) == 0x30437;
  }
  return 0;
}
static uint64_t lines;
static void line(uint64_t no) {
  fresh();
  const uint32_t was = rd(STREAM_NAME);
  wr(STREAM_NAME, 0x01f04c00);
  const uint32_t l = a_line(room, below(8) ? below(70) : 0);
  const uint32_t in[8] = {rnd(), rnd(), rnd(), rnd(), 0, rnd(), rnd(), rnd()};
  if (line_named(l)) three_ways("a line through heights", RC_FN(line_drawn), in, &l, 1, 1, ANY_ANSWER, no), lines++;
  wr(STREAM_NAME, was);
}

// --- out of the picture ----------------------------------------------------------------------------------------------
void RC_FN(highway_sphere_out)(rc_ctx *c);
static uint64_t outs;
static void a_sphere(uint64_t no) {
  // a camera that stays as it is for some calls, moves a little, or is another; one in eight has any numbers at all
  static uint32_t kept[13 + 13];
  fresh(), a_highway(room);
  uint8_t *world = RC32_H(camera + RC_OFF(object_world)), *looks = RC32_H(camera + RC_OFF(camera_view));
  *(uint8_t *)RC32_H(camera + RC_OFF(camera_view) + 24) = !below(3);  // (all lines side by side, or not)
  if (!below(8)) fill(camera + RC_OFF(object_world), 13, 4), fill(camera + RC_OFF(camera_view), 13, 4);
  if (no && below(4)) {
    if (!below(4)) kept[below(26)] ^= 1u << below(32);
    if (!below(4)) kept[13 + 6] ^= 1;  // (the byte alone)
    memcpy(world, kept, 52), memcpy(looks, kept + 13, 52);
  }
  memcpy(kept, world, 52), memcpy(kept + 13, looks, 52);
  const uint32_t o = room(0x60);
  float *s = RC32_H(o + RC_OFF(object_sphere));
  for (int k = 0; k < 3; k++) s[k] = (float)(int32_t)rnd() / 2147483648.0f * (float[]){1, 10, 100, 3000}[below(4)];
  s[3] = below(5) ? 0.01f * (float)below(3000) : 0;
  if (!below(10)) fill(o + RC_OFF(object_sphere), 4, 4);
  if (!below(4)) {  // one that just touches a plane: in the middle of it all, as large as the plane is far
    const uint32_t planes = room(0x60);
    run(rc32_lookup(RC_ADDR(camera_planes)), (uint32_t[8]){[EAX] = camera + RC_OFF(object_world), [ESI] = planes,
        [EDI] = camera + RC_OFF(camera_view)}, 0, 0, 0, 0, "the planes", no);
    s[0] = s[1] = s[2] = 0, s[3] = *(float *)RC32_H(planes + 16 * below(6) + 12);
  }
  const uint32_t in[8] = {0x11111111, highway, 0x33333333, 0x44444444, 0, 0x55555555, 0x66666666, 0x77777777};
  outs += (uint8_t)three_ways("a sphere", RC_FN(highway_sphere_out), in, &o, 1, 1, LOW_BYTE, no);
}

// --- the times ----------------------------------------------------------------------------------------------------
// As a song has it: some thousand meshes all over a heap larger than the processor's caches, gone through once a frame,
// and the same again when it is all in the caches
#define HEAP (64u << 20)
#define PLACE 512u
static uint32_t heap, *places, taken;
static uint32_t anywhere(uint32_t n) {  // the next of the heap's places, which come in no order
  if (n > PLACE || taken == HEAP / PLACE) fprintf(stderr, "the made-up heap is too small\n"), exit(2);
  return heap + PLACE * places[taken++];
}
static int cold;  // before each frame the caches are filled with something else, as by the rest of a song's frame
static uint8_t *other;
static double best(int mode, void (*frame)(void), uint32_t calls_of) {  // of some frames, a call in ns
  double least = 1e9;
  w32_native_highway.mode = mode;
  for (int k = 0; k < 12; k++) {
    for (size_t i = 0; cold && i < HEAP; i += 64) other[i]++;
    const double t = now();
    frame();
    const double e = now() - t;
    if (k > 2 && e < least) least = e;
  }
  return least * 1e9 / calls_of;
}
static uint32_t meshes[4096], nmeshes, wanted;
static void streams_frame(void) {
  for (uint32_t k = 0; k < nmeshes; k++)
    for (uint32_t j = 0; j < 4; j++) {
      const uint32_t in[8] = {meshes[k]};
      run(RC_FN(mesh_stream_find), in, (uint32_t[]){wanted + 4 * j, 0, wanted + 64, wanted + 68}, 4, 4, 0, "timed", 0);
    }
}
static uint32_t key_list, key_was, meshes_was, mesh_count, time_now;
static void sort_frame(void) {  // some hundred meshes, by numbers that come in no order
  memcpy(RC32_H(rd(highway + RC_OFF(highway_depths))), RC32_H(key_was), 4 * mesh_count);
  memcpy(RC32_H(rd(key_list)), RC32_H(meshes_was), 4 * mesh_count);
  run(RC_FN(highway_sort), (uint32_t[8]){0, highway}, (uint32_t[]){key_list, 0, mesh_count - 1}, 3, 3, 0, "timed", 0);
}
static void time_frame(void) {
  run(RC_FN(timed_run), (uint32_t[8]){0}, (uint32_t[]){timed, time_now, 0, 0}, 4, 4, 0, "timed", 0);
}
static void key_frame(void) {
  for (uint32_t k = 0; k < 100; k++)
    run(RC_FN(keyed_ref), (uint32_t[8]){5000 + 6 * k, 0, timed}, 0, 0, 0, 0, "timed", 0);
}
static void refs_frame(void) {  // two places that take two references each in turn, so that all four change
  for (uint32_t k = 0; k < 100; k++) {
    const uint32_t from = wanted + 8 * (k & 1);
    run(RC_FN(two_refs_set), (uint32_t[8]){[EDI] = wanted + 16}, &from, 1, 1, 0, "timed", 0);
  }
}
static uint32_t first_name, beam_eye[8], beam_args[8][7];
static void walk_frame(void) {  // over all of a map
  wr(wanted + 0x20, first_name);
  while (rd(wanted + 0x20))
    run(RC_FN(named_next), (uint32_t[8]){0, 0, wanted + 0x24}, (uint32_t[]){name_map, wanted + 0x20, wanted + 0x28}, 3, 3,
        0, "timed", 0);
}
static uint32_t names_owner;
static void names_frame(void) {  // a map whose names all stay, as in most frames
  run(RC_FN(named_let_go), (uint32_t[8]){0, names_owner}, 0, 0, 0, 0, "timed", 0);
}
static void beams_frame(void) {
  for (int k = 0; k < 80; k++) run(RC_FN(beam_step), (uint32_t[8]){beam_eye[k & 7]}, beam_args[k & 7], 7, 7, 0, "timed", 0);
}
static uint32_t timed_line;
static void line_frame(void) {
  for (int k = 0; k < 50; k++) run(RC_FN(line_drawn), (uint32_t[8]){0}, &timed_line, 1, 1, 0, "timed", 0);
}
static void sphere_frame(void) {  // the camera moves once a frame
  *(float *)RC32_H(camera + RC_OFF(object_world) + 36) += 0.01f;
  for (uint32_t k = 0; k < 100; k++)
    run(RC_FN(highway_sphere_out), (uint32_t[8]){0, highway}, &held[k % 6], 1, 1, 0, "timed", 0);
}
// A gathering, and after it what the game does first with the meshes it has: how far away each is, and the property of
// one kind. (The game's own function around it can't run here: this stands for its first loop, in plain C either way.)
static int look_after;
static uint32_t looked;
static void gather_frame(void) {
  const uint32_t list = highway + RC_OFF(gatherer_list), n = rd(list + 4);
  run(RC_FN(highway_gather), (uint32_t[8]){0, highway}, 0, 0, 0, 0, "timed", 0);
  for (uint32_t k = 0; look_after && k < n; k++) {
    const uint32_t mesh = rd(rd(list) + 4 * k);
    looked += rd(mesh + RC_OFF(object_sphere));
    for (uint32_t at = rd(mesh + RC_OFF(object_properties)); at; at = rd(at)) {
      const uint32_t p = rd(at + RC_OFF(list_item_value));
      if (p && rd(rd(p)) == 1) break;
    }
  }
}
static void more_times(void) {
  taken = 0, ncalls[0] = ncalls[1] = now_calls = 0;
  // the highway: 600 things at the top of its scene, some hidden, and 400 meshes
  a_highway(anywhere);
  const uint32_t list = highway + RC_OFF(gatherer_list);
  uint32_t first = 0;
  for (uint32_t k = 0; k < 600; k++) {
    const uint32_t o = anywhere(0xe0), at = anywhere(12);
    wr(o, thing_class), wr(o + RC_OFF(object_flags), k % 3 != 0), wr(at, first), wr(at + 8, o), first = at;
  }
  wr(highway + RC_OFF(gatherer_roots), first);
  mesh_count = 400;
  const uint32_t all = rc32_alloc(1 << 16);
  wr(list, all), wr(list + 4, mesh_count), wr(list + 8, mesh_count);
  for (uint32_t k = 0; k < mesh_count; k++) {
    const uint32_t mesh = anywhere(0x160);
    wr(all + 4 * k, mesh), wr(mesh + RC_OFF(object_properties), a_property_list(anywhere, 4));
    for (uint32_t at = rd(mesh + RC_OFF(object_properties)); at; at = rd(at))
      if (rd(at + 8)) wr(rd(at + 8), thing_class);
  }
  other = calloc(1, HEAP);
  for (cold = other != 0; cold >= 0; cold--)
    for (look_after = 0; look_after < 2; look_after++) {
      const double own = best(W32_GAMES_OWN, gather_frame, 1), native = best(W32_NATIVE, gather_frame, 1);
      printf("a gathering of 600%s%s: the game's own %.1f us, native %.1f\n",
             look_after ? ", and a look at 400 meshes after it" : "", cold ? ", from memory" : "", own / 1000,
             native / 1000);
    }
  cold = 0;
  key_list = list, meshes_was = all + 0x4000, key_was = all + 0x8000;
  wr(highway + RC_OFF(highway_depths), all + 0xc000);
  for (uint32_t k = 0; k < mesh_count; k++) wr(meshes_was + 4 * k, rd(all + 4 * k)), wr(key_was + 4 * k, odd_float(1));
  const double own = best(W32_GAMES_OWN, sort_frame, 1), native = best(W32_NATIVE, sort_frame, 1);
  printf("400 meshes from far to near: the game's own %.1f us, native %.1f\n", own / 1000, native / 1000);
  // a key of a tree of 200, a hundred times
  for (int k = 0; k < 6; k++) {
    held[k] = anywhere(0x60), fill(held[k] + 0x20, 8, 0);
    wr(held[k], counted_class), wr(held[k] + 4, 9);
  }
  timed = anywhere(0x20), wr(timed + RC_OFF(keyed_root), tree(anywhere, 200, 5000, 3));
  const double own3 = best(W32_GAMES_OWN, key_frame, 100), native3 = best(W32_NATIVE, key_frame, 100);
  printf("a key's reference in a tree of 200: the game's own %.1f ns, native %.1f, with the test's call\n", own3,
         native3);
  for (uint32_t k = 0; k < 6; k++) wr(wanted + 4 * k, held[k]);
  const double own5 = best(W32_GAMES_OWN, refs_frame, 100), native5 = best(W32_NATIVE, refs_frame, 100);
  printf("two references: the game's own %.1f ns, native %.1f, with the test's call\n", own5, native5);
  const double own4 = best(W32_GAMES_OWN, sphere_frame, 100), native4 = best(W32_NATIVE, sphere_frame, 100);
  printf("a sphere out of the picture or in it: the game's own %.1f ns, native %.1f, with the test's call\n", own4,
         native4);
  name_map = a_name_map(anywhere, 37, 60, &first_name), wr(wanted + 0x28, 0);
  const double own6 = best(W32_GAMES_OWN, walk_frame, 60), native6 = best(W32_NATIVE, walk_frame, 60);
  printf("a step of a walk over 60 names: the game's own %.1f ns, native %.1f, with the test's call\n", own6, native6);
  names_owner = anywhere(0x18), wr(names_owner + 8, name_class), wr(names_owner + 20, 60);
  memcpy(RC32_H(names_owner + 12), RC32_H(name_map + 4), 8);
  for (uint32_t k = 0; k < 37; k++)
    for (uint32_t e = rd(rd(name_map + 8) + 4 * k); e; e = rd(e))
      wr(e + 8, anywhere(0x10)), wr(rd(e + 8), counted_class), wr(rd(e + 8) + RC_OFF(object_users), 3);
  const double own9 = best(W32_GAMES_OWN, names_frame, 60), native9 = best(W32_NATIVE, names_frame, 60);
  printf("60 names looked over, each: the game's own %.1f ns, native %.1f\n", own9, native9);
  for (int k = 0; k < 8; k++) beam_eye[k] = a_beam(anywhere, beam_args[k]);
  const double own7 = best(W32_GAMES_OWN, beams_frame, 80), native7 = best(W32_NATIVE, beams_frame, 80);
  printf("a beam of light: the game's own %.1f ns, native %.1f, with the test's call\n", own7, native7);
  const uint32_t was = rd(STREAM_NAME);
  wr(STREAM_NAME, 0x01f04c00), dice_state = 1;
  do timed_line = a_line(rc32_alloc, 200); while (!line_named(timed_line));
  for (uint32_t k = 0; k < 200; k++) *(float *)RC32_H(rd(timed_line + 8) + 4 * k) = 0.004f * (float)k;
  *(float *)RC32_H(timed_line + 0x18) = 0.02f;
  const double own8 = best(W32_GAMES_OWN, line_frame, 50), native8 = best(W32_NATIVE, line_frame, 50);
  printf("a line through 200 heights: the game's own %.2f us, native %.2f\n", own8 / 1000, native8 / 1000);
  wr(STREAM_NAME, was);
  // four lists of 300 things, of which the first is on
  timed = anywhere(0xa0), wr(timed, 1), *(float *)RC32_H(timed + RC_OFF(timed_wait)) = -1;
  *(uint8_t *)RC32_H(timed + RC_OFF(timed_ready)) = 1;
  for (uint32_t row = 0; row < 4; row++) {
    const uint32_t at = anywhere(12), places = timed + RC_OFF(timed_rows) + 12 * row, l = rc32_alloc(4096);
    wr(places, at), wr(places + 4, at + 12), wr(at, l), wr(at + 4, l + 1200);
    for (uint32_t i = 0; i < 300; i++) {
      const uint32_t o = anywhere(0x10);
      wr(l + 4 * i, o), wr(o, timed_class);
      *(float *)RC32_H(o + RC_OFF(timed_begin)) = (float)i, *(float *)RC32_H(o + RC_OFF(timed_end)) = (float)i + 1;
    }
  }
  *(float *)RC32_H(wanted) = 0.5f, time_now = rd(wanted);
  const double own2 = best(W32_GAMES_OWN, time_frame, 1), native2 = best(W32_NATIVE, time_frame, 1);
  printf("what is on of 4 lists of 300: the game's own %.2f us, native %.2f\n", own2 / 1000, native2 / 1000);
}
static void times(void) {
  heap = rc32_alloc(HEAP), places = malloc(4 * (HEAP / PLACE));
  if (!heap || !places) return;
  for (uint32_t k = 0; k < HEAP / PLACE; k++) {
    const uint32_t j = below(k + 1);
    places[k] = places[j], places[j] = k;
  }
  wanted = anywhere(PLACE);
  for (uint32_t k = 0; k < 8; k++) names[k] = 0x01f04000 + 4 * k;
  for (uint32_t few = 0; few < 2; few++) {
    nmeshes = few ? 32 : 3000;
    for (uint32_t k = 0; k < nmeshes; k++) meshes[k] = a_mesh(anywhere, 3 + below(4));
    for (uint32_t j = 0; j < 4; j++) wr(wanted + 4 * j, names[2 * j]);
    const double own = best(W32_GAMES_OWN, streams_frame, 4 * nmeshes);
    const double native = best(W32_NATIVE, streams_frame, 4 * nmeshes);
    printf("a mesh's stream, %u meshes: the game's own %.1f ns, native %.1f, with the test's call\n", nmeshes, own,
           native);
  }
  more_times();
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM), before = malloc(ROOM), after[0] = malloc(ROOM), after[1] = malloc(ROOM);
  if (!memory || !before || !after[0] || !after[1]) fprintf(stderr, "no memory\n"), exit(2);
  w32_native_highway.mode = w32_native_scene.mode = W32_NATIVE;
  w32_trail_start();  // (as the game thread does)
  classes(), line_classes();
  name_class = w32_galloc(5 * 4);
  wr(name_class + 8, w32_hostfn_new("let go", W32_THISCALL, 1, m_let_go, 0));
  wr(name_class + 16, w32_hostfn_new("an entry's end", W32_THISCALL, 1, m_entry_end, 0));
  static void (*const each[])(uint64_t) = {a_stream, a_gathering, a_sort, a_time, two_references, a_key, a_sphere,
                                          a_walk, names_let_go, a_light, line};
  for (int r = 0; r < rounds; r++)
    for (size_t k = 0; k < sizeof each / sizeof *each; k++) each[k]((uint64_t)r);
  printf("%d of each: %llu streams found, %llu calls of a gathering, %llu things on, %llu keys found, %llu objects "
         "ended, %llu spheres out, %llu steps over names, %llu names let go, %llu kept, %llu beams, "
         "%llu lines\n", rounds, (unsigned long long)streams_found, (unsigned long long)asked,
         (unsigned long long)ran, (unsigned long long)keys_found, (unsigned long long)ended, (unsigned long long)outs,
         (unsigned long long)walked, (unsigned long long)let_go,
         (unsigned long long)left, (unsigned long long)beams, (unsigned long long)lines);
  if (!getenv("HIGHWAY_NO_TIMES")) times();
}
