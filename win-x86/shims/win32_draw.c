// The engine's Direct3D 9 renderer, native where a mesh is drawn (docs/windows/DESIGN.md "Native drawing"). In a song
// two fifths of the game's thread went into the function that draws a batch of meshes and what it calls: the engine's
// own code, translated, which hands each mesh's states, textures, constants and streams to Direct3D, and the D3D9
// layer, which looks every object up again and hands them to OpenGL. A function here does what the engine's does, with
// the same reads and writes of the engine's own records, and calls the layer's functions (d3d9_internal.h) in the place
// of the device's methods. So what stands in the device after it is the same, but nothing goes through method tables
// and argument words, what lies far off in memory is fetched for several objects at once, the vertices are copied once,
// and a matrix is worked out once for all the constants and draws that want it.
//
// LP_NATIVE_DRAW=0: the engine's own. =check: both, call by call: the native one makes a plan (what it would write and
// ask of Direct3D), the engine's own runs, and the two are compared (docs/windows/TESTING.md).
//
// Whatever a function doesn't know, it leaves to the engine's own: a rare case by giving the whole call back before it
// has done anything, a step that is another class's method by calling it as the engine does.
//
// Nothing here is a hook point, and no mod is known to change a method in the device's table: one that did would not
// see the calls made here.
//
// One thread draws at a time (the engine's own records have no lock), and it holds the device while it is in here, so
// what these functions keep for themselves needs no other lock; a call of the engine's own code lets go of the device,
// as that code may wait for a thread that uses it. The reads and writes of the engine's records are plain, on arm64
// too: a mesh another thread has made is reached through a pointer that the game's own code read, with its fences, and
// what two threads draw one after the other is ordered by the device's passing between them.
#include <stdlib.h>

#include "d3d9/d3d9_internal.h"
#include "rc_abi.h"
#include "win32_draw.h"
#include "win32_native.h"
#include "win32_render.h"
#include "win32_shims.h"

w32_native w32_native_draw = {"LP_NATIVE_DRAW", "drawing", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }
static inline uint16_t rd16(uint32_t g) {
  uint16_t v;
  memcpy(&v, RC32_H(g), 2);
  return v;
}
static inline void ahead(uint32_t g) { __builtin_prefetch(RC32_H(g)); }

// --- a function's run ---------------------------------------------------------------------------------------------
#define STREAMS 16  // a mesh's, at most: Direct3D's

// A plan, for the check: what a function would write into the engine's records and ask of the device (d3d9_internal.h's
// D3D9W_ names). A buffer's fill is noted as the Lock and the Unlock the engine makes of it, with the bytes that have
// to be there after it.
enum { MOST = 1024 };
// How what is there afterwards has to compare with what was planned
enum { EXACT, NOT_ABOVE, NOT_BELOW, IF_ALL, A_FLOAT };
enum { LOST = 1, MORE_ASKED = 2, MORE_CONSTANTS = 4 };  // what a plan leaves open: all of it; what else is asked for at
                                                        // the end; other constants
typedef struct {
  uint32_t what, a[4];
  uint64_t bytes;
} ask;
typedef struct {
  ask asked[MOST];
  struct {
    uint32_t g, v;
    uint8_t size, how;
  } wrote[MOST];
  struct {
    uint32_t to, from, size;
  } sent[STREAMS + 1];
  int nasked, nwrote, nsent, open;
} plan;

typedef struct {
  plan *p;  // the plan being made, or 0: it acts
  rc_ctx *c;
  d3d9_device *d;   // held (d3d9_dev_lock)
  uint32_t states;  // the engine's record of what it last set in Direct3D
  uint64_t was[3];  // the registers a call may change, as they came
} run;

static __attribute__((noinline)) void plan_write(plan *p, uint32_t g, uint32_t v, uint32_t size, int how) {
  if (p->nwrote == MOST) p->open |= LOST;
  else
    p->wrote[p->nwrote].g = g, p->wrote[p->nwrote].v = v, p->wrote[p->nwrote].size = (uint8_t)size,
    p->wrote[p->nwrote++].how = (uint8_t)how;
}
static __attribute__((noinline)) uint32_t plan_read(plan *p, uint32_t g, uint32_t size) {
  for (int k = p->nwrote - 1; k >= 0; k--)
    if (p->wrote[k].g == g && p->wrote[k].size == size) return p->wrote[k].v;
  return size == 1 ? rd8(g) : rd(g);
}
#define PLANNING(r) __builtin_expect((r)->p != 0, 0)
static inline void wr(run *r, uint32_t g, uint32_t v) {
  if (PLANNING(r)) plan_write(r->p, g, v, 4, EXACT);
  else w32_wr32(g, v);
}
static inline void wr8(run *r, uint32_t g, uint8_t v) {
  if (PLANNING(r)) plan_write(r->p, g, v, 1, EXACT);
  else *(uint8_t *)RC32_H(g) = v;
}
// A read of what the function may have written itself
static inline uint32_t rd_own(run *r, uint32_t g) { return PLANNING(r) ? plan_read(r->p, g, 4) : rd(g); }
static inline uint8_t rd8_own(run *r, uint32_t g) { return PLANNING(r) ? (uint8_t)plan_read(r->p, g, 1) : rd8(g); }

static uint64_t bytes_of(const void *data, uint32_t size) {
  uint64_t h = size;
  for (uint32_t k = 0; k < size; k++) h = (h ^ ((const uint8_t *)data)[k]) * 0x100000001b3ull;
  return h;
}
// The same of floats: one that is no number is as good as another
static uint64_t floats_of(const uint32_t *data, uint32_t n) {
  uint32_t v[16];
  for (uint32_t k = 0; k < n; k++) v[k] = (data[k] & 0x7fffffff) > 0x7f800000 ? 0x7fc00000 : data[k];
  return bytes_of(v, 4 * n);
}
static __attribute__((noinline)) void note(plan *p, uint32_t what, uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                                           const void *data, uint32_t size) {
  if (p->nasked == MOST) p->open |= LOST;
  else p->asked[p->nasked++] = (ask){what, {a, b, c, d}, bytes_of(data, size)};
}

// A call as the guest's code makes one, of whatever it has a pointer to: SELF in ecx, the arguments on the stack
static uint32_t as_guest(rc_ctx *c, uint32_t fn, uint32_t self, const uint32_t *args, int n) {
  enum { BACK = 0x0d3d9001 };
  uint32_t esp = (uint32_t)c->r[4], sp = esp - 4 * (uint32_t)(n + 1), ret_to = c->ret_to;
  w32_wr32(sp, BACK);
  memcpy(RC32_H(sp + 4), args, 4 * (size_t)n);
  c->r[1] = self;
  c->r[4] = sp;
  RC32_ICALL(c, fn);
  if (c->ret_to != BACK) rc_fail("the engine's drawing returned to another address", c->ret_to);
  c->ret_to = ret_to;
  c->r[4] = esp;
  return (uint32_t)c->r[0];
}
// The engine's own function at FN
static uint32_t engine(run *r, uint32_t fn, uint32_t self, const uint32_t *args, int n) {
  if (r->p) {
    r->p->open |= LOST;
    return 0;
  }
  d3d9_dev_unlock(r->d);
  uint32_t a = as_guest(r->c, fn, self, args, n);
  d3d9_dev_lock(r->d);
  return a;
}
static uint32_t engine_eax(run *r, uint32_t fn, uint32_t eax) {  // (its only argument in eax)
  if (!r->p) r->c->r[0] = eax;
  return engine(r, fn, 0, 0, 0);
}
static inline uint32_t method(uint32_t obj, uint32_t slot) { return rd(rd(obj) + 4 * slot); }
static inline int is(uint32_t obj, uint32_t slot, uint64_t fn) { return method(obj, slot) == (uint32_t)fn; }

// --- states -------------------------------------------------------------------------------------------------------
// The engine keeps the value each state has and sets the ones that change.
static inline void render_state(run *r, uint32_t k, uint32_t v) {
  uint32_t at = r->states + RC_OFF(states_render) + 8 * k;
  if (rd_own(r, at) == v) return;
  if (r->p) note(r->p, D3D9W_RS, k, v, 0, 0, 0, 0);
  else d3d9_dev_set_rs(r->d, k, v);
  wr(r, at, v);
}
#define STAGE_STATES 33
#define SAMPLER_STATES 14
static inline void stage_state(run *r, uint32_t stage, uint32_t k, uint32_t v) {
  uint32_t at = r->states + RC_OFF(states_stage) + 8 * (STAGE_STATES * stage + k);
  if (rd_own(r, at) == v) return;
  if (r->p) note(r->p, D3D9W_TSS, stage, k, v, 0, 0, 0);
  else d3d9_dev_set_tss(r->d, stage, k, v);
  wr(r, at, v);
}
static inline void sampler_state(run *r, uint32_t sampler, uint32_t k, uint32_t v) {
  uint32_t at = r->states + RC_OFF(states_sampler) + 8 * (SAMPLER_STATES * sampler + k);
  if (rd_own(r, at) == v) return;
  if (r->p) note(r->p, D3D9W_SS, sampler, k, v, 0, 0, 0);
  else d3d9_dev_set_ss(r->d, sampler, k, v);
  wr(r, at, v);
}
static inline void texture(run *r, uint32_t sampler, uint32_t tex) {
  uint32_t at = r->states + RC_OFF(states_texture) + 4 * sampler;
  if (rd_own(r, at) == tex) return;
  wr(r, at, tex);
  if (r->p) note(r->p, D3D9W_TEXTURE, sampler, tex, 0, 0, 0, 0);
  else d3d9_dev_set_texture(r->d, sampler, tex);
}

// A material: Direct3D's record of it is made again when the engine's has changed; 0: there is none yet
static void material(run *r, uint32_t m) {
  uint32_t rec = rd(m + RC_OFF(material_d3d)), set = r->states + RC_OFF(states_material), changed = set + 4;
  uint32_t age = rd(m + RC_OFF(material_age));
  if (rd(rec + RC_OFF(material_d3d_age)) != age) {
    wr(r, rec + RC_OFF(material_d3d_age), age);
    // the engine's ambient, diffuse, specular and emissive colours, to Direct3D's diffuse, ambient, specular and
    // emissive, each with the one alpha; the shine last
    static const uint8_t to[4] = {0x10, 0x00, 0x20, 0x30};
    uint32_t v[17], alpha = rd(m + RC_OFF(material_alpha));
    for (uint32_t k = 0; k < 4; k++) {
      for (uint32_t j = 0; j < 3; j++) v[to[k] / 4 + j] = rd(m + RC_OFF(material_colours) + 12 * k + 4 * j);
      v[to[k] / 4 + 3] = alpha;
    }
    v[16] = rd(m + RC_OFF(material_shine));
    for (uint32_t k = 0; k < 17; k++) wr(r, rec + 4 * k, v[k]);
    wr8(r, changed, 1);
  }
  if (rec != rd(set)) {
    wr8(r, changed, 1);
    wr(r, set, rec);
  }
  if (!rd8_own(r, changed)) return;
  wr8(r, changed, 0);
  if (r->p) {
    uint32_t v[17];
    for (uint32_t k = 0; k < 17; k++) v[k] = rd_own(r, rec + 4 * k);
    note(r->p, D3D9W_MATERIAL, 0, 0, 0, 0, v, 68);
  } else {
    d3d9_dev_set_material(r->d, RC32_H(rec));
  }
}

// The states a mesh's properties stand for. PROPS: a pointer to each kind of property; 0 for the engine's own
static int properties(run *r, uint32_t props) {
  enum { ALPHA, DITHER, FOG, MATERIAL, SHADE, SPECULAR, STENCIL, WIRE, DEPTH, KINDS };
  static const uint8_t at[KINDS] = {RC_OFF(props_alpha),    RC_OFF(props_dither), RC_OFF(props_fog),
                                    RC_OFF(props_material), RC_OFF(props_shade),  RC_OFF(props_specular),
                                    RC_OFF(props_stencil),  RC_OFF(props_wire),   RC_OFF(props_depth)};
  uint32_t p[KINDS], flags[KINDS], f;
  for (int k = 0; k < KINDS; k++) ahead((p[k] = rd(props + at[k])) + RC_OFF(property_flags));
  if (!rd(p[MATERIAL] + RC_OFF(material_d3d))) return 0;
  for (int k = 0; k < KINDS; k++) flags[k] = rd16(p[k] + RC_OFF(property_flags));
#define MAPPED(table, k) rd(r->states + (table) + 4 * (k))  // Direct3D's number for one of the engine's
  render_state(r, RS_FILLMODE, 2 | (~flags[WIRE] & 1));
  render_state(r, RS_SHADEMODE, 1 + (flags[SHADE] & 1));
  f = flags[ALPHA];
  render_state(r, RS_ALPHABLENDENABLE, f & 1);
  if (f & 1) {
    render_state(r, RS_SRCBLEND, MAPPED(RC_OFF(states_blends), f >> 1 & 15));
    render_state(r, RS_DESTBLEND, MAPPED(RC_OFF(states_blends), f >> 5 & 15));
  }
  render_state(r, RS_ALPHATESTENABLE, f >> 9 & 1);
  if (f >> 9 & 1) {
    render_state(r, RS_ALPHAFUNC, MAPPED(RC_OFF(states_alpha_tests), f >> 10 & 7));
    render_state(r, RS_ALPHAREF, rd8(p[ALPHA] + RC_OFF(alpha_ref)));
  }
  f = flags[DEPTH];
  render_state(r, RS_ZENABLE, (f & 3) != 0);
  if (f & 3) render_state(r, RS_ZFUNC, f & 1 ? MAPPED(RC_OFF(states_depth_tests), f >> 2 & 15) : 8);
  render_state(r, RS_ZWRITEENABLE, f >> 1 & 1);
  render_state(r, RS_DITHERENABLE, flags[DITHER] & 1);
  render_state(r, RS_SPECULARENABLE, flags[SPECULAR] & 1);
  f = flags[STENCIL];
  render_state(r, RS_STENCILENABLE, f & 1);
  if (f & 1) {
    render_state(r, RS_STENCILFUNC, MAPPED(RC_OFF(states_stencil_tests), f >> 12));
    render_state(r, RS_STENCILREF, rd(p[STENCIL] + RC_OFF(stencil_ref)));
    render_state(r, RS_STENCILMASK, rd(p[STENCIL] + RC_OFF(stencil_mask)));
    render_state(r, RS_STENCILFAIL, MAPPED(RC_OFF(states_stencil_ops), f >> 1 & 7));
    render_state(r, RS_STENCILZFAIL, MAPPED(RC_OFF(states_stencil_ops), f >> 4 & 7));
    render_state(r, RS_STENCILPASS, MAPPED(RC_OFF(states_stencil_ops), f >> 7 & 7));
  }
  render_state(r, RS_CULLMODE,
               MAPPED(RC_OFF(states_culls), rd(r->states + RC_OFF(states_mirrored)) + 2 * (f >> 10 & 3)));
#undef MAPPED
  material(r, p[MATERIAL]);
  if (!(flags[FOG] & 1)) render_state(r, RS_FOGENABLE, 0);
  else if (r->p) r->p->open |= MORE_ASKED;
  else engine(r, RC_ADDR(fog_states_set), 0, (uint32_t[]){r->states, p[FOG]}, 2);
  return 1;
}

// A list of states a shader or a pass has: some set, some set with the old value kept beside the new one
static void state_group(run *r, uint32_t g) {
  for (uint32_t e = rd(g + RC_OFF(group_set)); e; e = rd(e + 8)) render_state(r, rd(e), rd(e + 4));
  for (uint32_t e = rd(g + RC_OFF(group_kept)); e; e = rd(e + 8)) {
    uint32_t at = r->states + RC_OFF(states_render) + 8 * rd(e), was = rd_own(r, at);
    render_state(r, rd(e), rd(e + 4));
    wr(r, at + 4, was);
  }
}
static void state_group_back(run *r, uint32_t g) {
  for (uint32_t e = rd(g + RC_OFF(group_kept)); e; e = rd(e + 8))
    render_state(r, rd(e), rd(r->states + RC_OFF(states_render) + 8 * rd(e) + 4));
}

// --- textures -----------------------------------------------------------------------------------------------------
// A pass has a record for each stage, and that a map of the states it sets there: a byte for each state it has, and the
// values, both twice, as those the pass has for itself come before the others.
typedef struct {
  uint32_t has, own, value, value_own;
} map_part;
static const map_part MAP_STAGE = {RC_OFF(map_has_stage), RC_OFF(map_has_stage_own), RC_OFF(map_stage),
                                   RC_OFF(map_stage_own)},
                      MAP_SAMPLER = {RC_OFF(map_has_sampler), RC_OFF(map_has_sampler_own), RC_OFF(map_sampler),
                                     RC_OFF(map_sampler_own)};
static inline int map_has(uint32_t map, const map_part *t, uint32_t k) {
  return (rd8(map + t->own + k) | rd8(map + t->has + k)) != 0;
}
static inline uint32_t map_value(uint32_t map, const map_part *t, uint32_t k) {
  return rd(map + (rd8(map + t->own + k) ? t->value_own : t->value) + 4 * k);
}
// Which of the N it has, a bit for each
static inline uint64_t map_which(uint32_t map, const map_part *t, uint32_t n) {
  uint64_t bits = 0;
  for (uint32_t k = 0; k < n; k += 8) {
    uint64_t a, b;
    memcpy(&a, RC32_H(map + t->own + k), 8), memcpy(&b, RC32_H(map + t->has + k), 8);
    a |= b;
    a = (((a & 0x7f7f7f7f7f7f7f7full) + 0x7f7f7f7f7f7f7f7full) | a) >> 7 & 0x0101010101010101ull;
    bits |= (a * 0x0102040810204080ull >> 56) << k;
  }
  return bits & ((1ull << n) - 1);
}

// Direct3D's texture for the engine's, whether it has smaller ones of itself (MIPS) and whether its size is no power of
// two (ODD): the engine's texture manager's answer. One that Direct3D doesn't have yet, one that sees to itself before
// each use and one that another thread may be making go to the engine's own.
static uint32_t d3d_texture(run *r, uint32_t tex, int *mips, int *odd) {
  uint32_t renderer = rd(RC_ADDR(renderer)), manager = rd(renderer + RC_OFF(renderer_textures)),
           data = rd(tex + RC_OFF(texture_data));
  uint32_t lock = renderer + RC_OFF(renderer_texture_lock);
  if (data && is(manager, RC_SLOT(texture_ready), RC_ADDR(texture_ready)) &&
      (!(rd8(data + RC_OFF(texture_data_flags)) & 1) ||
       (rd8(tex + RC_OFF(texture_settled)) && rd(data + RC_OFF(texture_data_d3d)))) &&
      w32_cs_try(r->c, lock)) {
    uint32_t h = rd(data + RC_OFF(texture_data_size)), w = rd(data + RC_OFF(texture_data_size) + 4);
    w32_cs_leave(lock);
    *odd = !w || (w & (w - 1)) || !h || (h & (h - 1));
    *mips = rd16(data + RC_OFF(texture_data_levels)) > 1;
    return rd(data + RC_OFF(texture_data_d3d));
  }
  if (r->p) {
    r->p->open |= LOST;
    return 0;
  }
  uint64_t esp = r->c->r[4];
  uint32_t room = ((uint32_t)esp - 32) & ~15u;  // three bytes it answers with: made just now, MIPS, ODD
  memset(RC32_H(room), 0, 16);
  r->c->r[4] = room;
  uint32_t t = engine(r, method(manager, RC_SLOT(texture_ready)), manager, (uint32_t[]){tex, room, room + 4, room + 8},
                      4);
  r->c->r[4] = esp;
  *mips = rd8(room + 4), *odd = rd8(room + 8);
  return t;
}

// What a stage samples: the texture, which coordinates, and how those are changed
static void stage_texture(run *r, uint32_t st, uint32_t stages) {
  uint32_t stage = rd(st + RC_OFF(stage_number)), map = rd(st + RC_OFF(stage_map)),
           tex = rd(st + RC_OFF(stage_texture)), t = 0;
  int mips = 0, odd = 0;
  if (stage < stages)
    stage_state(r, stage, TSS_TEXCOORDINDEX,
                map_has(map, &MAP_STAGE, TSS_TEXCOORDINDEX) ? map_value(map, &MAP_STAGE, TSS_TEXCOORDINDEX) : stage);
  if (tex) t = d3d_texture(r, tex, &mips, &odd);
  texture(r, stage, t);
  if (!t) return;
  if (!mips) sampler_state(r, stage, SS_MIPFILTER, 0);
  if (odd) engine_eax(r, RC_ADDR(stage_texture_odd), st);
  if (rd8(st + RC_OFF(stage_moves))) engine_eax(r, RC_ADDR(stage_transform_set), st);
  else if (stage < stages) stage_state(r, stage, TSS_TEXTURETRANSFORMFLAGS, 0);
}

// What a pass samples; whether it samples anything
static uint32_t pass_textures(run *r, uint32_t pass) {
  uint32_t group = rd(pass + RC_OFF(pass_group)), n = rd16(pass + RC_OFF(pass_stages_used)),
           list = rd(pass + RC_OFF(pass_stages)), k = 0;
  uint32_t stages = rd(RC_ADDR(fixed_stages)), samplers = rd(RC_ADDR(samplers));
  if (group) state_group(r, group);
  for (uint32_t j = 0; j < n; j++) ahead(rd(list + 4 * j));
  for (; k < n; k++) {
    uint32_t st = rd(list + 4 * k);
    if (!st) break;
    uint32_t stage = rd(st + RC_OFF(stage_number)), map = rd(st + RC_OFF(stage_map));
    if (stage < stages)
      for (uint64_t b = map_which(map, &MAP_STAGE, STAGE_STATES); b; b &= b - 1) {
        uint32_t j = (uint32_t)__builtin_ctzll(b);
        stage_state(r, stage, j, map_value(map, &MAP_STAGE, j));
      }
    for (uint64_t b = map_which(map, &MAP_SAMPLER, SAMPLER_STATES); b; b &= b - 1) {
      uint32_t j = (uint32_t)__builtin_ctzll(b);
      sampler_state(r, stage, rd(RC_ADDR(sampler_states) + 4 * j), map_value(map, &MAP_SAMPLER, j));
    }
    stage_texture(r, st, stages);
  }
  uint32_t any = k != 0;
  if (k < samplers) {  // the rest sample nothing
    for (; k < stages; k++) {
      texture(r, k, 0);
      stage_state(r, k, TSS_COLOROP, 1);
      stage_state(r, k, TSS_ALPHAOP, 1);
      stage_state(r, k, TSS_TEXTURETRANSFORMFLAGS, 0);
    }
    for (; k < samplers; k++) texture(r, k, 0);
  }
  return any;
}

// --- constants, on their way --------------------------------------------------------------------------------------
// The engine gathers the constants of a draw in a store of its own, six lists (floats, integers and bools, the vertex
// shader's and the pixel shader's), each with the range written since, and sends those before the draw.
typedef struct {
  uint32_t data, from, to, most, wide;
} store_part;
static inline store_part part_of(uint32_t store, int what, int ps) {
  uint32_t at = store + (uint32_t)(what == D3D9W_CONST_F   ? RC_OFF(store_floats)
                                   : what == D3D9W_CONST_I ? RC_OFF(store_ints)
                                                           : RC_OFF(store_bools)),
           k = (uint32_t)ps;
  return (store_part){at + 8 * k, at + RC_OFF(store_from) + 8 * k, at + RC_OFF(store_to) + 8 * k,
                      at + RC_OFF(store_most) + 4 * k, what == D3D9W_CONST_B ? 4 : 16};
}
static void store_send(run *r, uint32_t store) {
  static const uint8_t order[3] = {D3D9W_CONST_F, D3D9W_CONST_B, D3D9W_CONST_I};
  for (int k = 0; k < 6; k++) {
    store_part t = part_of(store, order[k / 2], k & 1);
    uint32_t from = rd(t.from), to = rd(t.to);
    if (from < to) {
      uint32_t at = rd(t.data) + from * t.wide;
      if (r->p) note(r->p, order[k / 2], (uint32_t)k & 1, from, to - from, 0, RC32_H(at), (to - from) * t.wide);
      else d3d9_dev_set_const(r->d, order[k / 2], k & 1, from, at, to - from);
    }
    wr(r, t.from, rd(t.most));
    wr(r, t.to, 0);
  }
}
// N rows of four floats at place K, and the range grown over them; 0 when the store has no room for them
static int store_put(run *r, uint32_t store, int ps, uint32_t k, const uint32_t *rows, uint32_t n) {
  store_part t = part_of(store, D3D9W_CONST_F, ps);
  if (k + n > rd(t.most)) return 0;
  uint32_t at = rd(t.data) + 16 * k;
  if (r->p) {
    for (uint32_t j = 0; j < 4 * n; j++) plan_write(r->p, at + 4 * j, rows[j], 4, A_FLOAT);
    if (plan_read(r->p, t.from, 4) > k) plan_write(r->p, t.from, k, 4, NOT_ABOVE);
    if (plan_read(r->p, t.to, 4) < k + n) plan_write(r->p, t.to, k + n, 4, NOT_BELOW);
    return 1;
  }
  memcpy(RC32_H(at), rows, 16 * n);
  if (rd(t.from) > k) w32_wr32(t.from, k);
  if (rd(t.to) < k + n) w32_wr32(t.to, k + n);
  return 1;
}

// --- constants, by what they stand for ----------------------------------------------------------------------------
// The constants a pass or a shader has for a program are listed three times over (those for every draw, for a new
// mesh's lights, for a new pass). An entry says where its value comes from, what type it is and, once it has been set
// for the first time, where the program has it.
enum { KIND_FIXED = 1, KIND_NAMED, KIND_MESHS_OWN, KIND_EVERYWHERE, KIND_WORKED_OUT, KIND_OBJECT };
enum { WHICH_BONES = 0x23 };
enum {
  TYPE_BOOL = 1, TYPE_INT = 3, TYPE_FLOAT, TYPE_FLOAT2, TYPE_FLOAT3, TYPE_FLOAT4, TYPE_MATRIX3, TYPE_MATRIX4,
  TYPE_COLOUR, TYPE_ARRAY = 14
};
static inline uint32_t type_of(uint32_t e) { return rd(RC_ADDR(constant_types) + 4 * rd8(e + RC_OFF(constant_flags))); }
static inline uint32_t kind_of(uint32_t e) { return rd(e + RC_OFF(constant_flags)) >> 28; }

// A program that takes its constants as the engine's own two classes do: whether it is a pixel shader, and its store
typedef struct {
  uint32_t g, store;
  int known, ps;
} program;
static program program_of(uint32_t shader) {
  program s = {shader, 0, 0, is(shader, RC_SLOT(program_constant_set), RC_ADDR(pixel_constant_set))};
  if (!s.ps && !is(shader, RC_SLOT(program_constant_set), RC_ADDR(vertex_constant_set))) return s;
  if (!rd(shader + RC_OFF(program_code)) ||
      !rd(shader + (uint32_t)(s.ps ? RC_OFF(pixel_shader_table) : RC_OFF(vertex_shader_table))))
    return s;
  s.store = rd(rd(shader + RC_OFF(program_states)) + RC_OFF(states_store));
  s.known = 1;
  return s;
}
// One row, or a matrix, TURNED over when the program has it by columns (as Direct3D's compiler does unless told); 0:
// for the engine's own
static int row_put(run *r, const program *s, uint32_t e, const uint32_t *row) {
  return s->known && rd8(e + RC_OFF(constant_found)) && rd(e + RC_OFF(constant_rows)) == 1 &&
         store_put(r, s->store, s->ps, rd(e + RC_OFF(constant_at)), row, 1);
}
static int matrix_put(run *r, const program *s, uint32_t e, const uint32_t *m, int turned) {
  uint32_t n = rd(e + RC_OFF(constant_rows)), t[16];
  if (!s->known || !rd8(e + RC_OFF(constant_found)) || n > 4 || n < 3) return 0;
  if (turned != (rd8(e + RC_OFF(constant_turned)) != 0)) {
    for (int j = 0; j < 16; j++) t[j] = m[4 * (j & 3) + (j >> 2)];
    m = t;
  }
  return store_put(r, s->store, s->ps, rd(e + RC_OFF(constant_at)), m, n);
}
// A constant that the engine's own code has the value of (a light's, a shader's of a class of its own): the rows the
// program has for it, from VALUE or, without one, as the program came with it. 0: for the engine's own
static int constant_put(run *r, uint32_t shader, uint32_t e, uint32_t value) {
  const program s = program_of(shader);
  const uint32_t type = type_of(e);
  if (!s.known || !rd8(e + RC_OFF(constant_found)) ||
      !((type >= TYPE_FLOAT && type <= TYPE_FLOAT4) || type == TYPE_COLOUR))
    return 0;
  if (!value) value = rd(e + RC_OFF(constant_value));
  return store_put(r, s.store, s.ps, rd(e + RC_OFF(constant_at)), RC32_H(value), rd(e + RC_OFF(constant_rows)));
}

// A value of N floats, 1 to 4, as a row, laid out where the engine lays it out: one float four times, two twice, three
// with a one
static const uint32_t *row_of(run *r, uint32_t values, uint32_t n) {
  static uint32_t v[4];
  for (uint32_t k = 0; k < 4; k++) {
    v[k] = n == 3 && k == 3 ? 0x3f800000u : rd(values + 4 * (n == 1 ? 0 : n == 2 ? k & 1 : k));
    if (r->p) plan_write(r->p, RC_ADDR(constant_row) + 4 * k, v[k], 4, IF_ALL);
  }
  if (!r->p) memcpy(RC32_H(RC_ADDR(constant_row)), v, 16);
  return v;
}
// A value the program came with
static int fixed_put(run *r, const program *s, uint32_t e) {
  uint32_t type = type_of(e), each = rd(e + RC_OFF(constant_count));
  if (!((type >= TYPE_FLOAT && type <= TYPE_FLOAT4) || type == TYPE_COLOUR) || !each || !s->known ||
      rd(e + RC_OFF(constant_rows)) != 1)
    return 0;
  uint32_t n = rd(e + RC_OFF(constant_floats)) / each;
  return n >= 1 && n <= 4 && row_put(r, s, e, row_of(r, rd(e + RC_OFF(constant_value)), n));
}
// The mesh's own, X
static int own_put(run *r, const program *s, uint32_t e, uint32_t x) {
  uint32_t type = type_of(e), many = rd(x + RC_OFF(extra_floats)), one = x + RC_OFF(extra_float), table = rd(x);
  switch (type) {
    case TYPE_FLOAT: return row_put(r, s, e, row_of(r, one, 1));
    case TYPE_FLOAT2:
    case TYPE_FLOAT3: return many && row_put(r, s, e, row_of(r, many, type - TYPE_FLOAT + 1));
    case TYPE_FLOAT4:
      if (table == RC_ADDR(extra_floats_table)) return many && row_put(r, s, e, row_of(r, many, 4));
      return table == RC_ADDR(extra_colour_table) && row_put(r, s, e, row_of(r, one, 4));
    case TYPE_COLOUR: return row_put(r, s, e, row_of(r, one, 4));
    case TYPE_MATRIX4: return many && matrix_put(r, s, e, RC32_H(many), 0);
  }
  return 0;
}

// The camera's and the mesh's matrices by number: 1 the projection, 3 the view, 5 the mesh's place, 7 place and view, 9
// view and projection, 11 all three; each one's second, inverted. (13 to 24 are the same twelve, turned over.) The
// engine works them out for every constant of every draw. Here each is kept with what it was made of, as the camera's
// are the same for all the draws of a pass, and all of a mesh's constants want the same few. The arithmetic is the
// D3DX library's, as the engine calls it.
typedef struct {
  uint32_t in[3][16], out[16];
  int made;
} matrix_kept;
static const uint32_t *matrix(run *r, uint32_t renderer, uint32_t which) {
  static matrix_kept kept[13];
  static const uint8_t of[6] = {4, 2, 1, 3, 6, 7};  // the place 1, the view 2, the projection 4
  const uint32_t from[3] = {renderer + RC_OFF(renderer_place), renderer + RC_OFF(renderer_draw_view),
                            renderer + RC_OFF(renderer_projection)};
  uint32_t need = of[(which - 1) / 2];
  if (which < 6 && (which & 1)) return RC32_H(from[which == 1 ? 2 : which == 3 ? 1 : 0]);
  matrix_kept *k = &kept[which];
  int same = k->made;
  for (int j = 0; same && j < 3; j++) same = !(need >> j & 1) || !memcmp(k->in[j], RC32_H(from[j]), 64);
  if (same) return k->out;
  const uint32_t *a = 0, *b = 0;
  if (!(which & 1)) a = matrix(r, renderer, which - 1);
  else
    a = which == 9   ? RC32_H(from[1])
        : which == 7 ? RC32_H(from[0])
                     : matrix(r, renderer, 7),
    b = which == 7 ? RC32_H(from[1]) : RC32_H(from[2]);
  // the engine's own stack is free below its pointer: the matrices there, as D3DX wants them, and the call's words
  // below
  uint64_t esp = r->c->r[4];
  uint32_t m = ((uint32_t)esp - 256) & ~15u;
  memcpy(RC32_H(m), a, 64);
  if (b) memcpy(RC32_H(m + 64), b, 64);
  r->c->r[4] = m - 16;
  if (b) as_guest(r->c, rd(RC_ADDR(d3dx_multiply)), 0, (uint32_t[]){m + 128, m, m + 64}, 3);
  else as_guest(r->c, rd(RC_ADDR(d3dx_inverse)), 0, (uint32_t[]){m, 0, m}, 3);
  r->c->r[4] = esp;
  for (int j = 0; j < 3; j++) memcpy(k->in[j], RC32_H(from[j]), 64);
  memcpy(k->out, RC32_H(b ? m + 128 : m), 64);
  k->made = 1;
  return k->out;
}

// The engine's other values by number that are a row of four floats and simple to come by: the mesh's material, the
// camera's place, the fog. (The matrices of its textures, its bones and lights, and the times are the engine's own to
// make.) 0: not one of these; NONE: the mesh hasn't got it, and the constant stays as it is
enum { NONE = -1 };
static inline float float_at(uint32_t g) {
  float f;
  memcpy(&f, RC32_H(g), 4);
  return f;
}
static int named_row(uint32_t call, uint32_t values, uint32_t which, float v[4]) {
  enum {
    DIFFUSE = 0x49, AMBIENT, SPECULAR, EMISSIVE, SHINE, CAMERA_AT, CAMERA_LOOKS,
    FOG_SCALE = 0x64, FOG_RANGE, FOG_COLOUR, TEXTURE_COLOUR, OWN_ROW = 0x77
  };
  const uint32_t props = rd(call + RC_OFF(draw_properties));
  uint32_t from;
  switch (which) {
    case DIFFUSE:
    case AMBIENT:
    case SPECULAR:
    case EMISSIVE: {
      static const uint8_t colours[4] = {1, 0, 2, 3};
      const uint32_t m = rd(props + RC_OFF(props_material));
      if (!m) return NONE;
      from = m + RC_OFF(material_colours) + 12 * colours[which - DIFFUSE];
      for (uint32_t k = 0; k < 3; k++) v[k] = float_at(from + 4 * k);
      v[3] = float_at(m + RC_OFF(material_alpha));
      return 1;
    }
    case SHINE:
      if (!(from = rd(props + RC_OFF(props_material)))) return NONE;
      v[0] = v[1] = v[2] = v[3] = float_at(from + RC_OFF(material_shine));
      return 1;
    case CAMERA_AT:
    case CAMERA_LOOKS:
      from = rd(values + RC_OFF(values_renderer)) + RC_OFF(renderer_draw_camera) + (which == CAMERA_AT ? 48 : 32);
      break;
    case FOG_SCALE:
    case FOG_RANGE: {
      const uint32_t camera = rd(values + RC_OFF(values_camera));
      const float depth = rd8(RC_ADDR(fog_depth_given)) ? float_at(RC_ADDR(fog_given_depth))
                                                        : float_at(rd(props + RC_OFF(props_fog)) + RC_OFF(fog_depth));
      float near = float_at(camera + RC_OFF(camera_near)), far = float_at(camera + RC_OFF(camera_far));
      if (which == FOG_SCALE) {
        v[0] = v[1] = v[2] = v[3] = (float)(1 / (depth * ((double)far - near)));
        return 1;
      }
      if (rd8(RC_ADDR(fog_range_given)))
        near = float_at(RC_ADDR(fog_given_near)), far = float_at(RC_ADDR(fog_given_far));
      const float all = (float)((double)far - near), deep = (float)((double)depth * all);
      v[0] = (float)((double)far - deep);
      v[1] = (float)((double)far + (double)deep * float_at(camera + RC_OFF(camera_most)));
      v[2] = v[3] = 0;
      return 1;
    }
    case FOG_COLOUR:
      from = rd8(RC_ADDR(fog_depth_given)) ? (uint32_t)RC_ADDR(fog_given_colour)
                                           : rd(props + RC_OFF(props_fog)) + RC_OFF(fog_colour);
      break;
    case TEXTURE_COLOUR: {
      const uint32_t p = rd(props + RC_OFF(props_textures)), use = p ? rd(rd(p + RC_OFF(textures_list)) + 20) : 0;
      v[0] = v[1] = v[2] = v[3] = 1;
      if (!use) return 1;
      from = use + RC_OFF(use_colour);
      break;
    }
    case OWN_ROW: {
      const uint32_t p = rd(props + RC_OFF(props_row));
      v[0] = v[1] = v[2] = v[3] = 0;
      if (!p || !(from = rd(p + RC_OFF(row_there)))) return 1;
      break;
    }
    default: return 0;
  }
  for (uint32_t k = 0; k < 4; k++) v[k] = float_at(from + 4 * k);
  return 1;
}
static int named_put(run *r, const program *s, uint32_t values, uint32_t call, uint32_t e, uint32_t which,
                     uint32_t type) {
  float v[4];
  uint32_t row[4];
  if (!((type >= TYPE_FLOAT && type <= TYPE_FLOAT4) || type == TYPE_COLOUR) || !s->known) return 0;
  const int is = named_row(call, values, which, v);
  memcpy(row, v, 16);
  return is == NONE || (is && row_put(r, s, e, row));
}

// The entry of a mesh's own values with the name KEY: names are one object each, so a name is its address, and they are
// sorted by it
static uint32_t extra_of(uint32_t mesh, uint32_t key) {
  if (!key) return 0;
  uint32_t list = rd(mesh + RC_OFF(object_extras));
  int lo = 0, hi = (int16_t)(rd16(mesh + RC_OFF(object_extras_used)) - 1);
  while (lo <= hi) {
    int mid = (int16_t)((lo + hi) >> 1);
    uint32_t x = rd(list + 4 * (uint32_t)mid);
    int32_t d = (int32_t)(key - rd(x + RC_OFF(extra_name)));
    if (!d) return x;
    if (d > 0) lo = (int16_t)(mid + 1);
    else hi = (int16_t)(mid - 1);
  }
  return 0;
}

// What setting constants changes beside the store, for a call that has to be given back: the places where the engine
// lays a value out, which it may read again as they are, and what the mesh keeps of where its values were found
typedef struct {
  uint32_t row[4], ints[5], matrix[16], used;
  struct {
    uint32_t at, used, was[2];
  } found[64];
  int nfound, all;
} before;
static void before_undone(before *b) {
  memcpy(RC32_H(RC_ADDR(constant_row)), b->row, sizeof b->row);
  if (b->all)
    memcpy(RC32_H(RC_ADDR(constant_ints)), b->ints, sizeof b->ints),
        memcpy(RC32_H(RC_ADDR(constant_matrix)), b->matrix, sizeof b->matrix);
  for (int k = b->nfound; k--;) memcpy(RC32_H(b->found[k].at), b->found[k].was, 8), w32_wr32(b->used, b->found[k].used);
}

// A constant by the engine's own function for its kind; whether it failed
static uint32_t by_engine(run *r, before *b, uint32_t values, uint32_t slot, const uint32_t *args, int n) {
  if (!r->p) {
    if (!b->all)
      memcpy(b->ints, RC32_H(RC_ADDR(constant_ints)), sizeof b->ints),
          memcpy(b->matrix, RC32_H(RC_ADDR(constant_matrix)), sizeof b->matrix);
    b->all = 1;
    return engine(r, method(values, slot), values, args, n);
  }
  r->p->open |= MORE_CONSTANTS;
  return 0;
}

// uint(void *values [ecx], void *call, void *shader, uint late): the constants VALUES has for SHADER. 0: one of them
// can't be set; the engine's own then does it all again, the same, and says so in its log.
static int constants(run *r, uint32_t values, uint32_t call, uint32_t shader, uint32_t late) {
  uint32_t mesh = rd(call), pass = rd(call + RC_OFF(draw_pass)), fresh = rd(call + RC_OFF(draw_fresh)),
           part = rd(call + RC_OFF(draw_part));
  // the mesh keeps, for each of the three users of this, what it found for the draw before, by pass and place
  uint32_t shared = extra_of(mesh, rd(RC_ADDR(shared_name))), side = 4 * rd(values + RC_OFF(values_side));
  uint32_t used = shared ? shared + RC_OFF(shared_used) + side : 0,
           found = shared ? rd(shared + RC_OFF(shared_found) + side) : 0;
  before was;
  was.nfound = was.all = 0, was.used = used;
  memcpy(was.row, RC32_H(RC_ADDR(constant_row)), sizeof was.row);
  uint32_t object = 0, object_kind = 0, object_number = 0;  // the light the one before was about
  const program s = program_of(shader);
  wr(r, values + RC_OFF(values_program), shader);
  for (uint32_t f = 0; f < 3; f++) {
    if (!(fresh & rd(RC_ADDR(values_when) + 4 * f))) continue;
    uint32_t lists = values + RC_OFF(values_lists) + 16 * f, list = rd(lists), n = rd16(lists + 8);
    for (uint32_t k = 0; k < n; k++) {
      uint32_t e = rd(list + 4 * k), bad;
      if (k + 2 < n) ahead(rd(list + 4 * (k + 2)) + RC_OFF(constant_flags));
      if (!e || (rd(e + RC_OFF(constant_at)) == 0xffffffffu && !rd(e + RC_OFF(constant_name_there)))) continue;
      uint32_t which = rd(e + RC_OFF(constant_which)), type = type_of(e);
      if (part && which != WHICH_BONES) continue;  // (a mesh's further parts have new bones alone)
      const uint32_t args[5] = {call, shader, e, late, shared};
      switch (kind_of(e)) {
        case KIND_FIXED:
          bad = !fixed_put(r, &s, e) && by_engine(r, &was, values, RC_SLOT(values_fixed), args, 3);
          break;
        case KIND_NAMED:
          bad = !(which >= 1 && which <= 24 && (type == TYPE_MATRIX4 || type == TYPE_MATRIX3) && s.known &&
                  matrix_put(r, &s, e, matrix(r, rd(values + RC_OFF(values_renderer)), (which - 1) % 12 + 1),
                             which > 12)) &&
                !named_put(r, &s, values, call, e, which, type) &&
                by_engine(r, &was, values, RC_SLOT(values_named), args, 3);
          break;
        case KIND_MESHS_OWN: {
          uint32_t key = rd(e + RC_OFF(constant_name)), at = shared ? found + 8 * rd_own(r, used) : 0, x = 0;
          uint32_t place = rd(e + RC_OFF(constant_at));
          if (shared && rd_own(r, at) == (pass << 16 | place)) x = rd_own(r, at + 4);
          int kept = x && rd(x + RC_OFF(extra_name)) == key;
          if (!kept) x = extra_of(mesh, key);
          if (shared && x && !kept && !r->p && was.nfound < 64)
            was.found[was.nfound].at = at, was.found[was.nfound].used = rd(used),
            memcpy(was.found[was.nfound++].was, RC32_H(at), 8);
          int done = x ? own_put(r, &s, e, x) : fixed_put(r, &s, e);
          bad = !done && by_engine(r, &was, values, RC_SLOT(values_meshs_own), args, 5);
          if (shared && x && !kept && (done || r->p)) {  // (the engine's own has written it down itself)
            wr(r, at, (late ? 0xffu : pass) << 16 | place);
            wr(r, at + 4, x);
            wr(r, used, rd_own(r, used) + 1);
          }
          break;
        }
        case KIND_EVERYWHERE: bad = by_engine(r, &was, values, RC_SLOT(values_everywhere), args, 3); break;
        case KIND_WORKED_OUT: bad = by_engine(r, &was, values, RC_SLOT(values_worked_out), args, 3); break;
        case KIND_OBJECT: {
          uint32_t kind = rd(RC_ADDR(object_kinds) + 4 * rd8(e + RC_OFF(constant_flags) + 1)),
                   number = rd(e + RC_OFF(constant_object));
          if (!r->p && (!object || object_number != number || object_kind != kind))
            object = engine(r, RC_ADDR(object_of), rd(call + RC_OFF(draw_effects)), (uint32_t[]){kind, number}, 2);
          object_kind = kind, object_number = number;
          bad = by_engine(r, &was, values, RC_SLOT(values_object), (uint32_t[]){call, shader, e, object}, 4);
          break;
        }
        default: bad = 1;
      }
      if (bad) {
        if (!r->p) before_undone(&was);
        return 0;
      }
    }
  }
  return 1;
}

// --- a pass's programs --------------------------------------------------------------------------------------------
static int own_next;  // the next function called is to be the engine's own: a native one gave the call back
static void values_set(run *r, uint32_t values, uint32_t call, uint32_t shader, uint32_t late) {
  uint32_t fn = method(values, RC_SLOT(values_set));
  if (fn == RC_ADDR(constants_set)) {
    if (constants(r, values, call, shader, late)) return;
    own_next = !r->p;
  }
  engine(r, fn, values, (uint32_t[]){call, shader, late}, 3);
}

static void program_set(run *r, int ps, uint32_t handle) {
  uint32_t at = r->states + (uint32_t)(ps ? RC_OFF(states_pixel_shader) : RC_OFF(states_vertex_shader));
  if (rd_own(r, at) == handle) return;
  wr(r, at, handle);
  if (r->p) note(r->p, ps ? D3D9W_PS : D3D9W_VS, handle, 0, 0, 0, 0, 0);
  else d3d9_dev_set_shader(r->d, ps, handle);
}

// A pass's two programs with the constants it has for them, and what the fixed stages do beside a vertex shader
static void pass_programs(run *r, uint32_t pass, uint32_t call) {
  uint32_t ps = rd(pass + RC_OFF(pass_pixel_shader)), vs = rd(pass + RC_OFF(pass_vertex_shader)), values;
  program_set(r, 1,
              !ps ? 0
              : is(ps, RC_SLOT(pixel_shader_handle), RC_ADDR(pixel_shader_handle_of))
                  ? rd(ps + RC_OFF(pixel_shader_handle))
                  : engine(r, method(ps, RC_SLOT(pixel_shader_handle)), ps, 0, 0));
  if (ps && (values = rd(pass + RC_OFF(pass_pixel_values)))) values_set(r, values, call, ps, 0);
  if (!vs) {
    program_set(r, 0, 0);
    uint32_t decl = rd(rd(call + RC_OFF(draw_streams)) + RC_OFF(streams_decl));
    uint32_t known = r->states + RC_OFF(states_decl_known), at = r->states + RC_OFF(states_decl);
    if (decl && (!rd8_own(r, known) || rd_own(r, at) != decl)) {
      wr8(r, known, 1);
      wr(r, at, decl);
      if (r->p) note(r->p, D3D9W_DECL, decl, 0, 0, 0, 0, 0);
      else d3d9_dev_set_decl(r->d, decl);
    }
    return;
  }
  program_set(r, 0,
              is(vs, RC_SLOT(vertex_shader_handle), RC_ADDR(vertex_shader_handle_of))
                  ? rd(vs + RC_OFF(vertex_shader_handle))
                  : engine(r, method(vs, RC_SLOT(vertex_shader_handle)), vs, 0, 0));
  if ((values = rd(pass + RC_OFF(pass_vertex_values)))) values_set(r, values, call, vs, 0);
  uint32_t stages = rd(RC_ADDR(fixed_stages)), n = rd(pass + RC_OFF(pass_stages_room)),
           list = rd(pass + RC_OFF(pass_stages));
  for (uint32_t k = 0; k < stages; k++) {
    uint32_t st = k < n ? rd(list + 4 * k) : 0, map = st ? rd(st + RC_OFF(stage_map)) : 0;
    stage_state(r, k, TSS_TEXCOORDINDEX, k);
    uint32_t flags = map && map_has(map, &MAP_STAGE, TSS_TEXTURETRANSFORMFLAGS)
                         ? map_value(map, &MAP_STAGE, TSS_TEXTURETRANSFORMFLAGS)
                         : 0;
    stage_state(r, k, TSS_TEXTURETRANSFORMFLAGS, flags & 0x100);  // (projected coordinates alone)
  }
}

// --- a mesh's streams and indices ---------------------------------------------------------------------------------
// The engine keeps a mesh's data in streams of its own memory, each with a place in a Direct3D buffer. A stream that
// was written since, or is rewritten for every draw, goes to its place first: a dynamic one into a buffer it shares
// with others of its stride, one after the other, from the start again with each new frame.
typedef struct {
  uint32_t g, ref, buf;  // the stream, the mesh's reference to it, its buffer's record
  uint32_t usage, data, size, stride;
  d3d9_buffer *d3d;
  int always;  // rewritten for every draw
  int again;   // written now and then, and its memory stays the stream's
  int bare;    // it has no buffer yet
} stream;

enum { USAGE_INDICES, USAGE_VERTICES, USAGE_NONE = 3 };
// (The engine frees a stream's own memory once Direct3D has it only when it has the first of these: 0x1764158. Whoever
// writes into one says so as it is done, and it is sent again before the next draw.)
#define ACCESS_WRITTEN_ONCE 2u
#define ACCESS_WRITTEN 4u
#define ACCESS_REWRITTEN 8u
#define ACCESS_DRAWN 16u

// What a stream's record says; 0 when it is for the engine's own function: a buffer that is locked by another, or a
// kind of stream this one doesn't know
static inline int stream_read(stream *s, int kind) {
  uint32_t access = rd8(s->g + RC_OFF(stream_access));
  s->usage = access & ACCESS_DRAWN ? rd(s->g + RC_OFF(stream_usage)) : USAGE_NONE;
  s->buf = rd(s->g + RC_OFF(stream_buffer));
  s->always = (access & ACCESS_REWRITTEN) != 0;
  s->again = (access & (ACCESS_WRITTEN | ACCESS_WRITTEN_ONCE)) == ACCESS_WRITTEN;
  int send = s->always || rd8(s->g + RC_OFF(stream_changed));
  s->d3d = 0;
  s->size = 0;
  s->bare = 0;
  if (!send && !s->buf) return 1;                 // (bound as none)
  if (s->usage != (uint32_t)kind) return !send;  // (so is this)
  if (send) {
    s->data = rd(s->g + RC_OFF(stream_data));
    s->size = rd(s->g + RC_OFF(stream_size));
    if (!s->data) return 0;
    if (!s->buf) return s->bare = 1;
  }
  s->d3d = (d3d9_buffer *)d3d9_obj_get(rd(s->buf + RC_OFF(stream_buffer_d3d)),
                                       kind == USAGE_INDICES ? D3D9K_IB : D3D9K_VB);
  return s->d3d && (!send || !rd(s->buf + RC_OFF(stream_buffer_locks)));
}

// A buffer for a stream that has none, by the engine's own function (in the engine's order: when the stream is about to
// go to it). To give the whole call back for one would have the engine lock the buffer that this mesh's other streams
// share, and what they were filled with read back from the GPU first. 0: it could make none.
static int stream_buffer_got(run *r, stream *s) {
  if (!s->bare) return 1;
  uint64_t edi = r->c->r[7];
  if (!r->p) r->c->r[7] = s->g;
  engine(r, RC_ADDR(stream_buffer_made), 0, 0, 0);
  r->c->r[7] = edi;
  s->bare = 0;
  s->buf = r->p ? 0 : rd(s->g + RC_OFF(stream_buffer));
  s->d3d = !s->buf ? 0
                   : (d3d9_buffer *)d3d9_obj_get(rd(s->buf + RC_OFF(stream_buffer_d3d)),
                                                 s->usage == USAGE_INDICES ? D3D9K_IB : D3D9K_VB);
  return s->d3d && !rd(s->buf + RC_OFF(stream_buffer_locks));
}

// A stream to its place, if it has to go. The engine locks the whole buffer, copies the stream into it and unlocks it.
// Here only what the coming draw reads of it is copied ([LO, HI) in bytes), if it is written again for the next one,
// and what any draw reads of a large one that is static and written now and then (d3d9_buffer_from).
static void stream_send(run *r, const stream *s, uint32_t frame, uint32_t lo, uint32_t hi) {
  if (!s->always && !rd8_own(r, s->g + RC_OFF(stream_changed)))
    return;  // (asked again: a mesh may have a stream twice)
  uint32_t flags = 0, dynamic = rd(s->g + RC_OFF(stream_d3d_usage)) & USAGE_DYNAMIC;
  int again = rd_own(r, s->buf + RC_OFF(stream_buffer_frame)) != frame;
  wr(r, s->buf + RC_OFF(stream_buffer_frame), frame);
  if (s->usage == USAGE_INDICES) {
    if (dynamic) flags = LOCK_DISCARD;
  } else if (dynamic) {
    uint32_t used = rd_own(r, s->buf + RC_OFF(stream_buffer_used));
    if (rd8(s->buf + RC_OFF(stream_buffer_shared)) && !again && used &&
        used + s->size <= rd(s->buf + RC_OFF(stream_buffer_room))) {
      flags = LOCK_NOOVERWRITE;
      wr(r, s->g + RC_OFF(stream_place), used);
      wr(r, s->buf + RC_OFF(stream_buffer_used), used + s->size);
    } else {
      flags = LOCK_DISCARD;
      wr(r, s->buf + RC_OFF(stream_buffer_used), s->size);
      wr(r, s->g + RC_OFF(stream_place), 0);
    }
  }
  uint32_t place = rd_own(r, s->g + RC_OFF(stream_place));
  plan *p = r->p;
  if (p) {
    note(p, D3D9W_LOCK, s->d3d->o.guest, flags, 0, 0, 0, 0);
    note(p, D3D9W_UNLOCK, s->d3d->o.guest, 0, 0, 0, 0, 0);
    p->sent[p->nsent].to = s->d3d->mem + place, p->sent[p->nsent].from = s->data, p->sent[p->nsent++].size = s->size;
  } else if (s->always) {
    d3d9_buffer_fill(s->d3d, place, RC32_H(s->data), s->size, flags, lo, hi);
  } else if (!s->again || dynamic || place || !d3d9_buffer_from(s->d3d, RC32_H(s->data), s->size)) {
    d3d9_buffer_fill(s->d3d, place, RC32_H(s->data), s->size, flags, 0, s->size);
  }
  wr(r, s->buf + RC_OFF(stream_buffer_at), 0);
  wr8(r, s->g + RC_OFF(stream_changed), 0);
}

// A mesh drawn many times over: how many instances are in its parts, or how many of those have any
static uint32_t instances(uint32_t mesh, int parts_alone) {
  uint32_t ref = rd(mesh + RC_OFF(mesh_instances)), n = rd16(mesh + RC_OFF(mesh_parts)), sum = 0;
  uint32_t parts = rd(ref + RC_OFF(stream_ref_parts)), regions = rd(rd(ref) + RC_OFF(stream_regions));
  for (uint32_t k = 0; k < n; k++) {
    uint32_t many = rd(regions + 8 * rd16(parts + 2 * k) + 4);
    sum += parts_alone ? many != 0 : many;
  }
  return sum;
}

// The first element of a part of a mesh in one of its streams, and how many it has there
static inline uint32_t region_of(uint32_t g, uint32_t ref, uint32_t part) {
  return rd(g + RC_OFF(stream_regions)) + 8 * rd16(rd(ref + RC_OFF(stream_ref_parts)) + 2 * part);
}

// The streams and indices of one part of a mesh, as CALL (the record the engine's shaders are called with) has it;
// 0 when this is for the engine's own function, with nothing done. The records are read for all the streams at once,
// each step's fetched while the last one's are read: they lie anywhere in the engine's memory.
static int streams_set(run *r, uint32_t call) {
  uint32_t mesh = rd(call), streams = rd(call + RC_OFF(draw_streams)), part = rd(call + RC_OFF(draw_part));
  uint32_t n = rd16(streams + RC_OFF(streams_count)), which = rd(streams + RC_OFF(streams_which));
  uint32_t refs = rd(mesh + RC_OFF(mesh_streams)), iref = rd(streams + RC_OFF(streams_indices));
  stream s[STREAMS + 1], *ix = &s[STREAMS];
  if (n > STREAMS) return 0;
  for (uint32_t k = 0; k < n; k++) ahead(s[k].ref = rd(refs + 4 * rd16(which + 2 * k)));
  if (iref) ahead(iref);
  for (uint32_t k = 0; k < n; k++) ahead((s[k].g = rd(s[k].ref)) + 0x10), ahead(s[k].g + 0x40);
  if (iref) ahead((ix->g = rd(iref)) + 0x10), ahead(ix->g + 0x40);
  for (uint32_t k = 0; k < n; k++) {
    ahead(rd(s[k].ref + RC_OFF(stream_ref_parts)) + 2 * part);
    ahead(rd(s[k].g + RC_OFF(stream_regions)));
    ahead(rd(s[k].g + RC_OFF(stream_buffer)));
  }
  if (iref) {
    ahead(rd(ix->g + RC_OFF(stream_buffer)));
    if (!stream_read(ix, USAGE_INDICES)) return 0;
  }
  for (uint32_t k = 0; k < n; k++) {
    if (!stream_read(&s[k], USAGE_VERTICES)) return 0;
    // (every class of stream the engine has answers with the same field)
    if (!is(s[k].g + RC_OFF(stream_layout), RC_SLOT(layout_stride), RC_ADDR(layout_stride_of))) return 0;
    s[k].stride = rd8(s[k].g + RC_OFF(stream_one_for_all)) ? 0
                                                           : rd(s[k].g + RC_OFF(stream_layout) + RC_OFF(layout_stride));
    if (s[k].d3d) __builtin_prefetch(s[k].d3d);
  }
  plan *p = r->p;
  uint32_t frame = rd(rd(RC_ADDR(renderer)) + RC_OFF(renderer_frame));
  if (iref) {
    if (!stream_buffer_got(r, ix)) return 0;
    stream_send(r, ix, frame, 0, ix->size);
    if (p) note(p, D3D9W_INDICES, D3D9_GUEST(ix->d3d), 0, 0, 0, 0, 0);
    else d3d9_dev_set_indices(r->d, ix->d3d);
  }
  uint32_t many = rd8(mesh + RC_OFF(mesh_instanced)) ? instances(mesh, 0) | STREAMSOURCE_INDEXEDDATA : 0;
  // the elements of its streams that the draw of this part reads, counted from the part's first in each (batch below
  // draws by the same record): [FIRST, END), and as many as there are instances of a stream that has one for each
  // All of them when the first stream has one for each instance: Direct3D has their number from that one.
  uint32_t first = 0, end = 0xffffffffu, part_alone = 0;
  for (uint32_t k = 0; k < n; k++) part_alone |= (uint32_t)s[k].always;
  if (p || (part_alone && many && rd8(s[0].ref + RC_OFF(stream_ref_instances)))) part_alone = 0;
  if (part_alone) {
    uint32_t of = iref ? region_of(ix->g, iref, part) : region_of(s[0].g, s[0].ref, part);
    if (!iref) end = rd(of + 4);
    else if (ix->d3d && d3d9_index_range(ix->d3d, rd(of), rd(of + 4), &first, &end)) end++;
    else first = 0, end = 0xffffffffu;
  }
  for (uint32_t k = 0; k < n; k++) {
    uint32_t region = region_of(s[k].g, s[k].ref, part), each = many && rd8(s[k].ref + RC_OFF(stream_ref_instances));
    uint32_t freq = !many ? 1 : each ? STREAMSOURCE_INSTANCEDATA | 1 : many;
    uint64_t lo = 0, hi = s[k].size;
    if (part_alone && s[k].always && s[k].stride) {
      enum { PAST = 16 };  // (an element may reach past the stride)
      lo = ((uint64_t)rd(region) + (each ? 0 : first)) * s[k].stride;
      hi = ((uint64_t)rd(region) + (each ? many & ~STREAMSOURCE_INDEXEDDATA : end)) * s[k].stride + PAST;
    }
    if (hi > s[k].size) hi = s[k].size;
    if (lo > hi) lo = hi;
    if (!stream_buffer_got(r, &s[k])) return 0;  // (what has been sent so far isn't marked any more, or goes again)
    stream_send(r, &s[k], frame, (uint32_t)lo, (uint32_t)hi);
    uint32_t off = rd_own(r, s[k].g + RC_OFF(stream_place)) + rd(region) * s[k].stride;
    if (p) {
      note(p, D3D9W_FREQ, k, freq, 0, 0, 0, 0);
      note(p, D3D9W_STREAM, k, D3D9_GUEST(s[k].d3d), off, s[k].stride, 0, 0);
    } else {
      d3d9_dev_set_stream_freq(r->d, k, freq);
      d3d9_dev_set_stream(r->d, k, s[k].d3d, off, s[k].stride);
    }
  }
  return 1;
}

// --- a mesh's place -----------------------------------------------------------------------------------------------
// The matrix a mesh is drawn with, from its place in the world, T: a turn of nine floats, where it is and its scale. It
// goes into the renderer's record, from where the constants take it, and to Direct3D for a pass without a vertex
// shader. Two directions the renderer keeps are turned into the mesh's own as well. The sums are the engine's, which it
// does on the x87 in double precision. 0: this is for the engine's own
static inline void wr_float(run *r, uint32_t g, float f) {
  uint32_t v;
  memcpy(&v, &f, 4);
  if (PLANNING(r)) plan_write(r->p, g, v, 4, A_FLOAT);
  else w32_wr32(g, v);
}
static int place(run *r, uint32_t renderer, uint32_t t, int to_direct3d) {
  float p[13], m[16], n[9], from[6], x[6];
  const uint32_t at = renderer + RC_OFF(renderer_place), directions = renderer + RC_OFF(renderer_directions);
  if (rd(renderer + RC_OFF(renderer_states)) != r->states ||
      rd(renderer + RC_OFF(renderer_device)) != rd(r->states + RC_OFF(states_device)) ||
      (t + sizeof p > directions && t < at + sizeof m))
    return 0;
  memcpy(p, RC32_H(t), sizeof p);
  const float scale = p[12];
  for (int k = 0; k < 9; k++) n[k] = (float)((double)p[k] * scale);
  for (int k = 0; k < 3; k++) {
    m[4 * k] = n[k], m[4 * k + 1] = n[k + 3], m[4 * k + 2] = n[k + 6], m[4 * k + 3] = 0;
    m[12 + k] = p[9 + k];
  }
  m[15] = 1;
  for (uint32_t k = 0; k < 16; k++) wr_float(r, at + 4 * k, m[k]);
  if (to_direct3d) {
    enum { THE_WORLD = 256 };
    if (r->p) note(r->p, D3D9W_TRANSFORM, THE_WORLD, 0, 0, 0, 0, 0), r->p->asked[r->p->nasked - 1].bytes =
                                                                         floats_of((const uint32_t *)(void *)m, 16);
    else d3d9_dev_set_transform(r->d, THE_WORLD, m);
  }
  // a scale changes how long the normals are: then Direct3D makes them one long again
  double least;
  float most;
  memcpy(&least, RC32_H(RC_ADDR(scale_least)), 8), memcpy(&most, RC32_H(RC_ADDR(scale_most)), 4);
  int as_they_are = scale >= least && scale <= most && !rd8(r->states + RC_OFF(states_normals_long)) &&
                    !rd8(r->states + RC_OFF(states_normals_long) + 1);
  render_state(r, RS_NORMALIZENORMALS, !as_they_are);
  memcpy(from, RC32_H(directions), sizeof from);
  for (int k = 0; k < 2; k++) {
    const double a = from[3 * k], b = from[3 * k + 1], c = from[3 * k + 2];
    for (int j = 0; j < 3; j++) x[3 * k + j] = (float)(a * n[j] + b * n[3 + j] + c * n[6 + j]);
  }
  for (uint32_t k = 0; k < 6; k++) wr_float(r, renderer + RC_OFF(renderer_directions_here) + 4 * k, x[k]);
  return 1;
}
// A shader's step for it: at the first pass of the shader alone
static int shader_place(run *r, uint32_t shader, uint32_t call) {
  if (rd(shader + RC_OFF(shader_pass_number))) return 1;
  if (rd(shader + RC_OFF(shader_states)) != r->states) return 0;
  if (rd(shader + RC_OFF(shader_renderer)) != rd(RC_ADDR(renderer))) return 0;
  render_state(r, RS_VERTEXBLEND, rd(r->states + RC_OFF(states_blend_none)));
  return place(r, rd(shader + RC_OFF(shader_renderer)), rd(call + RC_OFF(draw_place)), 1);
}

// --- a shader's steps for a mesh ----------------------------------------------------------------------------------
// The engine draws a mesh by calling eleven methods of its shader, one after the other (batch below). These are what
// most shaders have there; a class with a method of its own gets that one called. X: the record they are all called
// with.
static uint32_t step(run *r, uint32_t shader, uint32_t slot, uint32_t x) {
  return engine(r, method(shader, slot), shader, &x, 1);
}

// The mesh's properties and the shader's own states; an answer other than 0: this mesh is not drawn
static uint32_t step_before(run *r, uint32_t shader, uint32_t x) {
  uint32_t props = rd(x + RC_OFF(draw_properties)), lights, group;
  if (!is(shader, RC_SLOT(shader_before), RC_ADDR(shader_states_set)) ||
      rd(shader + RC_OFF(shader_states)) != r->states)
    return step(r, shader, RC_SLOT(shader_before), x);
  if (!rd8(shader + RC_OFF(shader_ready))) return 0xffffffffu;
  if (rd8(shader + RC_OFF(shader_takes_properties)) && !properties(r, props))
    return step(r, shader, RC_SLOT(shader_before), x);
  if (rd8(shader + RC_OFF(shader_lit)) && (lights = rd(rd(shader + RC_OFF(shader_renderer)) + RC_OFF(renderer_lights))))
    engine(r, RC_ADDR(lights_set), rd(props + RC_OFF(props_lit)),
           (uint32_t[]){lights, rd(x + RC_OFF(draw_effects)), rd(props + RC_OFF(props_colours))}, 3);
  if ((group = rd(shader + RC_OFF(shader_group)))) state_group(r, group);
  return 0;
}

// Whoever has one of the engine's objects counts itself in and out, and the last one frees it.
static uint32_t counted(uint32_t obj, int by) {
  return (uint32_t)__atomic_add_fetch((int32_t *)RC32_H(obj + RC_OFF(object_users)), by, __ATOMIC_SEQ_CST);
}
static void let_go(run *r, uint32_t obj) {
  if (!counted(obj, -1)) engine(r, method(obj, RC_SLOT(object_free)), obj, 0, 0);
}
static void pass_is(run *r, uint32_t shader, uint32_t at) {
  uint32_t mine = shader + RC_OFF(shader_pass), was = rd(mine), pass;
  if (was == rd(at)) return;
  if (was) let_go(r, was);
  w32_wr32(mine, pass = rd(at));
  if (pass) counted(pass, 1);
}
static uint32_t step_first_pass(run *r, uint32_t shader) {
  if (!is(shader, RC_SLOT(shader_first_pass), RC_ADDR(shader_pass_first)))
    return engine(r, method(shader, RC_SLOT(shader_first_pass)), shader, 0, 0);
  w32_wr32(shader + RC_OFF(shader_pass_number), 0);
  pass_is(r, shader, rd(shader + RC_OFF(shader_passes)));
  return rd(shader + RC_OFF(shader_passes_used));
}
static uint32_t step_next_pass(run *r, uint32_t shader) {
  if (!is(shader, RC_SLOT(shader_next_pass), RC_ADDR(shader_pass_next)))
    return engine(r, method(shader, RC_SLOT(shader_next_pass)), shader, 0, 0);
  uint32_t pass = rd(shader + RC_OFF(shader_pass)), number = shader + RC_OFF(shader_pass_number), k = rd(number), group;
  if (pass && !is(pass, RC_SLOT(pass_after), RC_ADDR(pass_states_back)))
    engine(r, method(pass, RC_SLOT(pass_after)), pass, &k, 1);
  else if (pass && (group = rd(pass + RC_OFF(pass_group)))) state_group_back(r, group);
  w32_wr32(number, k = rd(number) + 1);
  if (k == rd(shader + RC_OFF(shader_passes_used))) return 0;
  pass_is(r, shader, rd(shader + RC_OFF(shader_passes)) + 4 * k);
  return rd(shader + RC_OFF(shader_passes_used)) - rd(number);
}

static void step_textures(run *r, uint32_t shader, uint32_t x) {
  uint32_t pass = rd(shader + RC_OFF(shader_pass));
  if (is(shader, RC_SLOT(shader_textures), RC_ADDR(shader_textures_set)) &&
      is(pass, RC_SLOT(pass_textures), RC_ADDR(pass_textures_set)))
    pass_textures(r, pass);
  else step(r, shader, RC_SLOT(shader_textures), x);
}

static void step_programs(run *r, uint32_t shader, uint32_t x) {
  if (!is(shader, RC_SLOT(shader_programs), RC_ADDR(shader_programs_set))) {
    step(r, shader, RC_SLOT(shader_programs), x);
    return;
  }
  uint32_t shared = extra_of(rd(x), rd(RC_ADDR(shared_name))), pass = rd(shader + RC_OFF(shader_pass)), values, prog;
  if (shared) memset(RC32_H(shared + RC_OFF(shared_used)), 0, 12);
  if (is(pass, RC_SLOT(pass_programs), RC_ADDR(pass_programs_set))) pass_programs(r, pass, x);
  else step(r, pass, RC_SLOT(pass_programs), x);
  if ((values = rd(shader + RC_OFF(shader_pixel_values))) &&
      (prog = rd(rd(shader + RC_OFF(shader_pass)) + RC_OFF(pass_pixel_shader))))
    values_set(r, values, x, prog, 1);
  if ((values = rd(shader + RC_OFF(shader_vertex_values))) &&
      (prog = rd(rd(shader + RC_OFF(shader_pass)) + RC_OFF(pass_vertex_shader))))
    values_set(r, values, x, prog, 1);
}

static void step_streams(run *r, uint32_t shader, uint32_t x) {
  if (is(shader, RC_SLOT(shader_streams), RC_ADDR(mesh_streams_set))) {
    if (streams_set(r, x)) return;
    own_next = 1;
  }
  step(r, shader, RC_SLOT(shader_streams), x);
}

static void step_after_part(run *r, uint32_t shader, uint32_t x) {
  uint32_t mesh = rd(x);
  if (!is(shader, RC_SLOT(shader_after_part), RC_ADDR(mesh_streams_after))) {
    step(r, shader, RC_SLOT(shader_after_part), x);
  } else if (rd8(mesh + RC_OFF(mesh_instanced))) {
    uint32_t refs = rd(mesh + RC_OFF(mesh_streams)), n = rd(mesh + RC_OFF(mesh_streams_used));
    for (uint32_t j = 0, k = 0; j < n; j++) {
      uint32_t s = rd(rd(refs + 4 * j));
      if (rd(s + RC_OFF(stream_usage)) == USAGE_VERTICES && (rd8(s + RC_OFF(stream_access)) & ACCESS_DRAWN))
        d3d9_dev_set_stream_freq(r->d, k++, 1);
    }
  }
}

static void step_after_mesh(run *r, uint32_t shader, uint32_t x) {
  uint32_t group = rd(shader + RC_OFF(shader_group));
  if (!is(shader, RC_SLOT(shader_after_mesh), RC_ADDR(shader_states_back)))
    step(r, shader, RC_SLOT(shader_after_mesh), x);
  else if (group) state_group_back(r, group);
}

// (two of them have nothing to do in most shaders)
static void step_maybe(run *r, uint32_t shader, uint32_t slot, uint32_t x) {
  if (!is(shader, slot, RC_ADDR(shader_does_nothing))) step(r, shader, slot, x);
}

static void step_place(run *r, uint32_t shader, uint32_t x) {
  if (is(shader, RC_SLOT(shader_place), RC_ADDR(mesh_place_set)) && shader_place(r, shader, x)) return;
  step(r, shader, RC_SLOT(shader_place), x);
}
// What the shaders that sample a mesh's own textures do first (win32_render.c)
static void step_update(run *r, uint32_t shader, uint32_t x) {
  if (is(shader, RC_SLOT(shader_update), RC_ADDR(mesh_textures_find)) && w32_mesh_textures(shader, x)) return;
  if (is(shader, RC_SLOT(shader_update), RC_ADDR(mesh_textures_find_plain)) && w32_mesh_textures_plain(shader, x)) return;
  step_maybe(r, shader, RC_SLOT(shader_update), x);
}

// --- a batch of meshes --------------------------------------------------------------------------------------------
// void(void *shader [ecx], void *batch): the engine's loop around those steps, over LIST's meshes
static void batch(run *r, uint32_t shader, uint32_t list) {
  static const struct {
    uint8_t d3d, each, less;
  } primitives[6] = {{4, 3, 0}, {5, 1, 2}, {2, 2, 0}, {3, 1, 1}, {0, 4, 0}, {1, 1, 0}};
  uint32_t n = rd(list + 4), renderer = rd(RC_ADDR(renderer)), effects = 0;
  uint64_t esp = r->c->r[4];
  // the record and the two of its parts that are copies, on the guest's stack, with room below for a call's few words
  uint32_t x = ((uint32_t)esp - 256) & ~15u, sphere = x + 48, place = sphere + 16, room = x - 16;
  int drawn = 0;
  memset(RC32_H(x), 0, 48);
  w32_wr32(x + RC_OFF(draw_fresh), 7);  // (every list of constants)
  r->c->r[4] = room;
  for (uint32_t k = 0; k < n; k++) {
    uint32_t mesh = rd(rd(list) + 4 * k), streams, e;
    if (drawn && effects != rd(mesh + RC_OFF(object_effects)))
      w32_wr32(x + RC_OFF(draw_fresh), rd(x + RC_OFF(draw_fresh)) | 2);
    // whatever still changes the mesh (skinning and the like) comes to its end first
    if (rd8(mesh + RC_OFF(mesh_modifiers_used))) {
      w32_wr32(room + 4, 0x80408000u);  // (any data, for drawing)
      engine(r, RC_ADDR(mesh_modifiers_ready), 0, (uint32_t[]){mesh, room}, 2);
    }
    for (e = rd(mesh + RC_OFF(object_controllers)); e; e = rd(e + RC_OFF(controller_next)))
      engine(r, method(e, RC_SLOT(controller_ready)), e, 0, 0);
    uint32_t props = rd(mesh + RC_OFF(drawn_properties)), m = rd(mesh + RC_OFF(mesh_material));
    ahead(props);
    w32_wr32(renderer + RC_OFF(renderer_properties), props);
    w32_wr32(renderer + RC_OFF(renderer_effects), rd(mesh + RC_OFF(object_effects)));
    if (m < rd(mesh + RC_OFF(mesh_materials_used))) {
      if ((streams = rd(rd(mesh + RC_OFF(mesh_materials)) + RC_OFF(mesh_material_size) * m +
                        RC_OFF(mesh_material_streams))))
        counted(streams, 1);
    } else {
      w32_wr32(room, 0);
      r->c->r[0] = mesh;
      engine(r, RC_ADDR(mesh_shader_of), renderer, &room, 1);
      if (!(streams = rd(room))) continue;
    }
    memcpy(RC32_H(place), RC32_H(mesh + RC_OFF(object_world)), 52);
    memcpy(RC32_H(sphere), RC32_H(mesh + RC_OFF(object_sphere)), 16);
    w32_wr32(x, mesh);
    w32_wr32(x + RC_OFF(draw_sphere), sphere);
    w32_wr32(x + RC_OFF(draw_effects), rd(renderer + RC_OFF(renderer_effects)));
    w32_wr32(x + RC_OFF(draw_properties), rd(renderer + RC_OFF(renderer_properties)));
    w32_wr32(x + RC_OFF(draw_place), place);
    w32_wr32(x + RC_OFF(draw_streams), streams);
    w32_wr32(x + RC_OFF(draw_pass), 0);
    if (step_before(r, shader, x)) goto next;
    step_update(r, shader, x);
    uint32_t kind = rd(mesh + RC_OFF(mesh_primitives));
    if (kind > 5 || !primitives[kind].d3d) goto next;
    if (!rd16(streams + RC_OFF(streams_count))) {
      engine(r, RC_ADDR(engine_says), 0, (uint32_t[]){RC_ADDR(said_no_streams), rd(mesh + RC_OFF(object_name)), mesh},
             3);
      goto next;
    }
    // what tells a part's first element and how many: the indices, or without them the first stream
    uint32_t indices = rd(streams + RC_OFF(streams_indices)), of = indices;
    if (!of) of = rd(rd(mesh + RC_OFF(mesh_streams)) + 4 * rd16(rd(streams + RC_OFF(streams_which))));
    d3d9_dev_set_decl(r->d, rd(streams + RC_OFF(streams_decl)));
    uint32_t parts = rd8(mesh + RC_OFF(mesh_instanced)) ? instances(mesh, 1) : rd16(mesh + RC_OFF(mesh_parts));
    uint32_t passes = step_first_pass(r, shader), more = passes;
    while (more) {
      step_textures(r, shader, x);
      step_place(r, shader, x);
      for (uint32_t j = 0; j < parts; j++) {
        w32_wr32(x + RC_OFF(draw_part), j);
        uint32_t region = rd(rd(of) + RC_OFF(stream_regions)) + 8 * rd16(rd(of + RC_OFF(stream_ref_parts)) + 2 * j);
        uint32_t first = rd(region), many = (rd(region + 4) - primitives[kind].less) / primitives[kind].each;
        if (!many) continue;
        step_programs(r, shader, x);
        store_send(r, rd(r->states + RC_OFF(states_store)));
        drawn = 1;
        step_streams(r, shader, x);
        if (indices) d3d9_dev_draw_indexed(r->d, primitives[kind].d3d, 0, first, many);
        else d3d9_dev_draw(r->d, primitives[kind].d3d, 0, many);
        step_after_part(r, shader, x);
      }
      step_maybe(r, shader, RC_SLOT(shader_after_pass), x);
      more = step_next_pass(r, shader);
      w32_wr32(x + RC_OFF(draw_pass), rd(x + RC_OFF(draw_pass)) + 1);
    }
    step_after_mesh(r, shader, x);
    if (drawn) w32_wr32(x + RC_OFF(draw_fresh), passes > 1 ? 6 : 4);
    effects = rd(x + RC_OFF(draw_effects));
  next:
    if (streams) let_go(r, streams);
  }
  r->c->r[4] = esp;
}

// --- the check ----------------------------------------------------------------------------------------------------
// The plan is made, the engine's own function runs with the device's calls watched (d3d9_watch), and what it asked for
// and wrote is held to the plan.
static struct {
  plan p;
  ask seen[MOST];
  int nseen;
  uint64_t left;
} check;
static _Thread_local int checking;
static void watched(int what, uint32_t a, uint32_t b, uint32_t c, uint32_t d, const void *data, uint32_t size) {
  if (checking && check.nseen < MOST)
    check.seen[check.nseen++] = (ask){
        (uint32_t)what, {a, b, c, d}, what == D3D9W_TRANSFORM ? floats_of(data, 16) : bytes_of(data, size)};
}
static int plan_held(const plan *p, int k) {
  uint32_t g = p->wrote[k].g, v = p->wrote[k].v, now = p->wrote[k].size == 1 ? rd8(g) : rd(g);
  for (int j = k + 1; j < p->nwrote; j++)
    if (p->wrote[j].g == g) return 1;  // (the last write to a place counts)
  if (now == v || (p->wrote[k].how == IF_ALL && p->open)) return 1;
  if (p->wrote[k].how == A_FLOAT) return (now & 0x7fffffff) > 0x7f800000 && (v & 0x7fffffff) > 0x7f800000;
  if (!(p->open & MORE_CONSTANTS)) return 0;
  return p->wrote[k].how == NOT_ABOVE ? now < v : p->wrote[k].how == NOT_BELOW && now > v;
}
static void plan_check(rc_ctx *c, rc_fn own, const char *name) {
  plan *p = &check.p;
  check.nseen = 0;
  checking = 1;
  own(c);
  checking = 0;
  int same = check.nseen == p->nasked || (check.nseen > p->nasked && (p->open & MORE_ASKED)), at = -1;
  for (int k = 0; same && k < p->nasked; k++) same = !memcmp(&p->asked[k], &check.seen[k], sizeof(ask));
  for (int k = 0; same && k < p->nwrote; k++)
    if (!plan_held(p, k)) same = 0, at = k;
  for (int k = 0; same && k < p->nsent; k++)
    same = !memcmp(RC32_H(p->sent[k].to), RC32_H(p->sent[k].from), p->sent[k].size);
  w32_native_checked(&w32_native_draw, name, same);
  static int told;
  if (!same && told++ < 6) {
    for (int k = 0; k < p->nasked || k < check.nseen; k++) {
      const ask *a = k < p->nasked ? &p->asked[k] : 0, *b = k < check.nseen ? &check.seen[k] : 0;
      if (a && b && !memcmp(a, b, sizeof *a)) continue;
      if (a) fprintf(stderr, "lp:   native  %d: %u (%x %x %x %x)\n", k, a->what, a->a[0], a->a[1], a->a[2], a->a[3]);
      if (b) fprintf(stderr, "lp:   its own %d: %u (%x %x %x %x)\n", k, b->what, b->a[0], b->a[1], b->a[2], b->a[3]);
    }
    if (at >= 0)
      fprintf(stderr, "lp:   written at 0x%x: native 0x%x, its own 0x%x\n", p->wrote[at].g, p->wrote[at].v,
              rd(p->wrote[at].g));
  }
}

// --- the engine's functions ---------------------------------------------------------------------------------------
// Each as the engine calls it. A run for one: with the device held, and in the check a plan to make; 0 when the call is
// for the engine's own.
static int begin(run *r, rc_ctx *c, int plans) {
  int mode = w32_native_mode(&w32_native_draw, 1);
  uint32_t renderer = rd(RC_ADDR(renderer));
  if (own_next || mode == W32_GAMES_OWN || checking || !renderer || (mode == W32_BOTH && !plans)) {
    own_next = 0;
    return 0;
  }
  r->c = c;
  r->states = rd(renderer + RC_OFF(renderer_states));
  r->d = (d3d9_device *)d3d9_obj_get(rd(r->states + RC_OFF(states_device)), D3D9K_DEVICE);
  r->p = 0;
  if (!r->d) return 0;
  if (mode == W32_BOTH) {
    d3d9_watch = watched;
    r->p = &check.p;
    r->p->nasked = r->p->nwrote = r->p->nsent = r->p->open = 0;
  }
  memcpy(r->was, c->r, sizeof r->was);
  d3d9_dev_lock(r->d);
  return 1;
}
// Its end. 0: the engine's own has run, compared with the plan or in the place of what couldn't be DONE.
static int ended(run *r, rc_ctx *c, int done, rc_fn own, const char *name) {
  d3d9_dev_unlock(r->d);
  if (done && !r->p) return 1;
  memcpy(c->r, r->was, sizeof r->was);
  if (r->p && done && !(r->p->open & LOST)) {
    plan_check(c, own, name);
  } else {
    if (r->p) check.left++;
    if (r->p && check.left >= 64 && !(check.left & (check.left - 1)))
      fprintf(stderr, "lp: native drawing: %llu calls left uncompared, the last of %s\n",
              (unsigned long long)check.left, name);
    own(c);
  }
  return 0;
}
static inline void back(rc_ctx *c, uint32_t eax, uint32_t words) {
  uint32_t esp = (uint32_t)c->r[4];
  c->r[0] = eax;
  c->ret_to = rd(esp);
  c->r[4] = (uint32_t)(esp + 4 + 4 * words);
}
#define ARG(k) rd((uint32_t)c->r[4] + 4 + 4 * (k))
#define NATIVE_AS(fn, name, plans, words, call) \
  void RC_WFN(name)(rc_ctx * c); \
  void fn(rc_ctx *c) { \
    run r; \
    if (!begin(&r, c, plans)) { \
      RC_WFN(name)(c); \
      return; \
    } \
    uint32_t eax = 0; \
    int done = 1; \
    call; \
    if (ended(&r, c, done, RC_WFN(name), #name)) back(c, eax, words); \
  }
#define NATIVE(name, plans, words, call) NATIVE_AS(RC_FN(name), name, plans, words, call)
// One constant goes into the engine's store and asks the device for nothing, so it isn't taken for it: another thread
// may have it. (The check goes the way of the others.)
#define NATIVE_CONSTANT(name) \
  static void name##_held(rc_ctx *c); \
  NATIVE_AS(name##_held, name, 1, 3, eax = 1; done = constant_put(&r, ECX, ARG(0), ARG(1))) \
  void RC_FN(name)(rc_ctx * c) { \
    run r; \
    if (own_next || w32_native_mode(&w32_native_draw, 1) != W32_NATIVE) { \
      name##_held(c); \
      return; \
    } \
    r.p = 0, r.c = c; \
    if (constant_put(&r, ECX, ARG(0), ARG(1))) back(c, 1, 3); \
    else RC_WFN(name)(c); \
  }
#define EAX (uint32_t)c->r[0]
#define ECX (uint32_t)c->r[1]
#define ESI (uint32_t)c->r[6]
#define EDI (uint32_t)c->r[7]

NATIVE(mesh_streams_set, 1, 1, done = streams_set(&r, ARG(0)))
NATIVE(properties_set, 1, 1, done = EAX == r.states && properties(&r, ARG(0)))
NATIVE(state_group_set, 1, 1, state_group(&r, ARG(0)))
NATIVE(pass_textures_set, 1, 1, eax = pass_textures(&r, ECX))
NATIVE(pass_programs_set, 1, 1, pass_programs(&r, ECX, ARG(0)))
NATIVE(constants_set, 1, 3, done = constants(&r, ECX, ARG(0), ARG(1), ARG(2)))
NATIVE(constants_send, 1, 0, store_send(&r, ESI))
NATIVE_CONSTANT(vertex_constant_set)
NATIVE_CONSTANT(pixel_constant_set)
NATIVE(renderer_place_set, 1, 1, done = ESI == rd(RC_ADDR(renderer)) && place(&r, ESI, EDI, (uint8_t)ARG(0) != 0))
NATIVE(mesh_place_set, 1, 1, done = shader_place(&r, ECX, ARG(0)))
// (the check runs the engine's own, and compares the ones above as it calls them)
NATIVE(batch_draw, 0, 1, batch(&r, ECX, ARG(0)))
