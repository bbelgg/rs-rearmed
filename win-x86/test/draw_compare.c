// The native drawing (win-x86/shims/win32_draw.c, win32_render.c) held to the engine's own functions, translated, in
// one process: every function called on the same made-up meshes, shaders, passes, constants and streams, first the
// engine's own, then the native one and then both as LP_NATIVE_DRAW=check has them, and what each asked of Direct3D,
// what it wrote and what it answered compared. No picture is drawn: the device is this file's own, which writes down
// what it is asked.
//
//   draw_compare IMAGE DLLS [CASES [SEED]]
//     IMAGE   the game's code image (lp_game.exe beside the program, build/image of an install)
//     DLLS    the folder with Microsoft's msvcr100.dll, msvcp100.dll and d3dx9_42.dll, where the build has them
//   env ONLY=NAME: one of the functions alone; TIME=1: how long each takes, nothing compared
//
// Built by draw_compare.sh beside this file, with the translation of an install's build and the program's own host
// part. Nothing of the game's is printed: counts, and for a difference the number of the case.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "d3d9/d3d9_internal.h"
#include "lp_dlls.h"
#include "rc_abi.h"
#include "win32_draw.h"
#include "win32_guestobj.h"
#include "win32_native.h"
#include "win32_shims.h"

// --- the device ---------------------------------------------------------------------------------------------------
typedef struct {
  uint32_t what, a[4], data, words;
} said;  // (data: where in the words beside)
enum { MOST_SAID = 60000, MOST_WORDS = 4 << 20, T_STEP = 100, T_MADE, STREAM_SLOTS = 16 };
static said (*book)[MOST_SAID];
static uint32_t (*beside)[MOST_WORDS];
static int lines[3], side, depth, taken;  // (how deep the device is held, and how often it was taken)
static uint32_t words[3];
static void say(uint32_t what, uint32_t a, uint32_t b, uint32_t c, uint32_t d, const void *p, uint32_t n) {
  if (lines[side] == MOST_SAID || words[side] + n / 4 > MOST_WORDS)
    fprintf(stderr, "too much is asked for in one case\n"), exit(2);
  book[side][lines[side]++] = (said){what, {a, b, c, d}, words[side], n / 4};
  if (n) memcpy(&beside[side][words[side]], p, n);
  words[side] += n / 4;
  if (d3d9_watch && what < T_STEP) d3d9_watch((int)what, a, b, c, d, p, n);
}
#define DEV d3d9_device *d
static void t_lock(DEV) { (void)d, depth++, taken++; }
static void t_unlock(DEV) { (void)d, depth--; }
static void t_rs(DEV, uint32_t k, uint32_t v) { (void)d, say(D3D9W_RS, k, v, 0, 0, 0, 0); }
static void t_tss(DEV, uint32_t s, uint32_t k, uint32_t v) { (void)d, say(D3D9W_TSS, s, k, v, 0, 0, 0); }
static void t_ss(DEV, uint32_t s, uint32_t k, uint32_t v) { (void)d, say(D3D9W_SS, s, k, v, 0, 0, 0); }
static void t_texture(DEV, uint32_t s, uint32_t g) { (void)d, say(D3D9W_TEXTURE, s, g, 0, 0, 0, 0); }
static void t_material(DEV, const void *m) { (void)d, say(D3D9W_MATERIAL, 0, 0, 0, 0, m, 68); }
static void t_transform(DEV, uint32_t k, const void *m) { (void)d, say(D3D9W_TRANSFORM, k, 0, 0, 0, m, 64); }
static int t_shader(DEV, int ps, uint32_t g) {
  (void)d, say(ps ? D3D9W_PS : D3D9W_VS, g, 0, 0, 0, 0, 0);
  return 1;
}
static int t_decl(DEV, uint32_t g) {
  (void)d, say(D3D9W_DECL, g, 0, 0, 0, 0, 0);
  return 1;
}
static void t_const(DEV, int what, int ps, uint32_t at, uint32_t g, uint32_t n) {
  (void)d, say((uint32_t)what, (uint32_t)ps, at, n, 0, RC32_H(g), n * (what == D3D9W_CONST_B ? 4 : 16));
}
static void t_stream_g(uint32_t k, uint32_t g, uint32_t off, uint32_t stride) {
  say(D3D9W_STREAM, k, g, off, stride, 0, 0);
}
// What a fill leaves out of a stream, the draws may not read of it: each stream as it is set, with the fill it got just
// before, and each draw's reads worked out from what Direct3D is asked. (The stream is written whole all the same, to
// be compared with the engine's.)
typedef struct {
  d3d9_buffer *b;
  uint32_t off, n, lo, hi;
} filled;
static struct {
  d3d9_buffer *b;
  uint32_t off, stride, freq;
  filled f;
} set_now[STREAM_SLOTS];
static filled last_fill;
static d3d9_buffer *indices_now;
static uint64_t reads_, missed_, left_, owed_, wrapped_;
static void drawn_reads_(uint32_t type, uint32_t start, uint32_t prims, int indexed) {
  static const uint8_t each[7] = {0, 1, 2, 1, 3, 1, 1}, more[7] = {0, 0, 0, 1, 0, 2, 2};
  uint32_t n = type < 7 ? prims * each[type] + more[type] : 0, lo = start, hi = start + n;
  if (indexed) {
    if (!indices_now) return;
    lo = 0xffffffffu, hi = 0;
    for (uint32_t k = start; k < start + n && 2 * k + 2 <= indices_now->size; k++) {
      uint16_t v;
      memcpy(&v, RC32_H(indices_now->mem + 2 * k), 2);
      if (v < lo) lo = v;
      if (v + 1u > hi) hi = v + 1u;
    }
  }
  uint32_t many = !(set_now[0].freq & STREAMSOURCE_INDEXEDDATA) ? 0 : set_now[0].freq & 0x3fffffffu;
  if (prims >> 28) {  // (a part with fewer elements than one primitive has: the engine's count of them has wrapped)
    wrapped_++;
    return;
  }
  for (int k = 0; k < STREAM_SLOTS && hi > lo; k++) {
    const filled *f = &set_now[k].f;
    if (!set_now[k].b || !f->b || !set_now[k].stride) continue;
    int by_instance = many && set_now[k].freq & STREAMSOURCE_INSTANCEDATA;
    uint64_t a = set_now[k].off + (uint64_t)(by_instance ? 0 : lo) * set_now[k].stride,
             z = set_now[k].off + (uint64_t)(by_instance ? many : hi) * set_now[k].stride, end = f->off + f->n;
    if (a < f->off) a = f->off;
    if (z > end) z = end;
    reads_++;
    if (a < z && (a < f->off + f->lo || z > f->off + f->hi)) missed_++;
  }
}
static void drawn_reads(uint32_t type, uint32_t start, uint32_t prims, int indexed) {
  drawn_reads_(type, start, prims, indexed);
  memset(set_now, 0, sizeof set_now);  // (each draw has its own set, and none reads one that a mesh before it had)
}
static void t_stream(DEV, uint32_t k, d3d9_buffer *b, uint32_t off, uint32_t stride) {
  (void)d, t_stream_g(k, D3D9_GUEST(b), off, stride);
  if (k >= STREAM_SLOTS) return;
  set_now[k].b = b, set_now[k].off = off, set_now[k].stride = stride;
  set_now[k].f = last_fill.b == b ? last_fill : (filled){0};
  last_fill.b = 0;
}
static void t_freq_g(uint32_t k, uint32_t f) { say(D3D9W_FREQ, k, f, 0, 0, 0, 0); }
static void t_freq(DEV, uint32_t k, uint32_t f) {
  (void)d, t_freq_g(k, f);
  if (k < STREAM_SLOTS) set_now[k].freq = f;
}
static void t_indices(DEV, d3d9_buffer *b) {
  (void)d, say(D3D9W_INDICES, D3D9_GUEST(b), 0, 0, 0, 0, 0);
  indices_now = b;
}
static void t_draw_g(uint32_t type, uint32_t start, uint32_t n) { say(D3D9W_DRAW, type, start, n, 0, 0, 0); }
static void t_draw(DEV, uint32_t type, uint32_t start, uint32_t n) {
  (void)d, t_draw_g(type, start, n);
  drawn_reads(type, start, n, 0);
}
static void t_draw_indexed_g(uint32_t type, int32_t base, uint32_t start, uint32_t n) {
  say(D3D9W_DRAW_INDEXED, type, (uint32_t)base, start, n, 0, 0);
}
static void t_draw_indexed(DEV, uint32_t type, int32_t base, uint32_t start, uint32_t n) {
  (void)d, t_draw_indexed_g(type, base, start, n);
  drawn_reads(type, start, n, 1);
}
static int t_fill(d3d9_buffer *b, uint32_t off, const void *src, uint32_t n, uint32_t flags, uint32_t lo, uint32_t hi) {
  say(D3D9W_LOCK, b->o.guest, flags, 0, 0, 0, 0);
  memcpy(RC32_H(b->mem + off), src, n);
  say(D3D9W_UNLOCK, b->o.guest, 0, 0, 0, 0, 0);
  last_fill = (filled){b, off, n, lo, hi};
  left_ += n - (hi - lo);
  return 1;
}
// (the layer takes it for a whole buffer alone, and not the first time; which one that is, the stream's size says here)
static int t_from(d3d9_buffer *b, const void *src, uint32_t n) {
  if (n & 16) return 0;
  owed_++;
  return t_fill(b, 0, src, n, 0, 0, n);
}
static int t_index_range(d3d9_buffer *ib, uint32_t start, uint32_t n, uint32_t *mn, uint32_t *mx) {
  if (!n || 2 * ((uint64_t)start + n) > ib->size) return 0;
  *mn = 0xffffffffu, *mx = 0;
  for (uint32_t k = start; k < start + n; k++) {
    uint16_t v;
    memcpy(&v, RC32_H(ib->mem + 2 * k), 2);
    if (v < *mn) *mn = v;
    if (v > *mx) *mx = v;
  }
  return 1;
}

// The same, asked as the engine's own code asks: the methods of a Direct3D device and its buffers
#define M(name, body) \
  static uint64_t m_##name(rc_ctx *c, uint32_t self, const uint32_t *a) { \
    (void)c, (void)self, (void)a; \
    body; \
    return 0; \
  }
M(transform, t_transform(0, a[1], RC32_H(a[2])))
M(material, t_material(0, RC32_H(a[1])))
M(rs, t_rs(0, a[1], a[2]))
M(texture, t_texture(0, a[1], a[2]))
M(tss, t_tss(0, a[1], a[2], a[3]))
M(ss, t_ss(0, a[1], a[2], a[3]))
M(draw, t_draw_g(a[1], a[2], a[3]))
M(draw_indexed, t_draw_indexed_g(a[1], (int32_t)a[2], a[5], a[6]))
M(decl, t_decl(0, a[1]))
M(vs, t_shader(0, 0, a[1]))
M(ps, t_shader(0, 1, a[1]))
M(vsf, t_const(0, D3D9W_CONST_F, 0, a[1], a[2], a[3]))
M(vsi, t_const(0, D3D9W_CONST_I, 0, a[1], a[2], a[3]))
M(vsb, t_const(0, D3D9W_CONST_B, 0, a[1], a[2], a[3]))
M(psf, t_const(0, D3D9W_CONST_F, 1, a[1], a[2], a[3]))
M(psi, t_const(0, D3D9W_CONST_I, 1, a[1], a[2], a[3]))
M(psb, t_const(0, D3D9W_CONST_B, 1, a[1], a[2], a[3]))
M(stream, t_stream_g(a[1], a[2], a[3], a[4]))
M(freq, t_freq_g(a[1], a[2]))
M(indices, say(D3D9W_INDICES, a[1], 0, 0, 0, 0, 0))
M(lock, d3d9_obj *b = d3d9_obj_get(a[0], D3D9K_VB); if (!b) b = d3d9_obj_get(a[0], D3D9K_IB);
  say(D3D9W_LOCK, a[0], a[4], 0, 0, 0, 0); w32_wr32(a[3], ((d3d9_buffer *)b)->mem + a[1]))
M(unlock, say(D3D9W_UNLOCK, a[0], 0, 0, 0, 0, 0))
static void t_made(int indices, uint32_t bytes, uint32_t usage, uint32_t form, uint32_t pool, uint32_t out);
M(make_vertices, t_made(0, a[1], a[2], a[3], a[4], a[5]))
M(make_indices, t_made(1, a[1], a[2], a[3], a[4], a[5]))
static w32_slot device_slots[119] = {[26] = {"CreateVertexBuffer", 7, 0, m_make_vertices, 0},
                                     [27] = {"CreateIndexBuffer", 7, 0, m_make_indices, 0},
                                     [44] = {"SetTransform", 3, 0, m_transform, 0},
                                     [49] = {"SetMaterial", 2, 0, m_material, 0},
                                     [57] = {"SetRenderState", 3, 0, m_rs, 0},
                                     [65] = {"SetTexture", 3, 0, m_texture, 0},
                                     [67] = {"SetTextureStageState", 4, 0, m_tss, 0},
                                     [69] = {"SetSamplerState", 4, 0, m_ss, 0},
                                     [81] = {"DrawPrimitive", 4, 0, m_draw, 0},
                                     [82] = {"DrawIndexedPrimitive", 7, 0, m_draw_indexed, 0},
                                     [87] = {"SetVertexDeclaration", 2, 0, m_decl, 0},
                                     [92] = {"SetVertexShader", 2, 0, m_vs, 0},
                                     [94] = {"SetVertexShaderConstantF", 4, 0, m_vsf, 0},
                                     [96] = {"SetVertexShaderConstantI", 4, 0, m_vsi, 0},
                                     [98] = {"SetVertexShaderConstantB", 4, 0, m_vsb, 0},
                                     [100] = {"SetStreamSource", 5, 0, m_stream, 0},
                                     [102] = {"SetStreamSourceFreq", 3, 0, m_freq, 0},
                                     [104] = {"SetIndices", 2, 0, m_indices, 0},
                                     [107] = {"SetPixelShader", 2, 0, m_ps, 0},
                                     [109] = {"SetPixelShaderConstantF", 4, 0, m_psf, 0},
                                     [111] = {"SetPixelShaderConstantI", 4, 0, m_psi, 0},
                                     [113] = {"SetPixelShaderConstantB", 4, 0, m_psb, 0}};
static w32_slot buffer_slots[14] = {[11] = {"Lock", 5, 0, m_lock, 0}, [12] = {"Unlock", 1, 0, m_unlock, 0}};

// --- the native drawing, on that device and under names of its own --------------------------------------------------
#define d3d9_dev_lock t_lock
#define d3d9_dev_unlock t_unlock
#define d3d9_dev_set_rs t_rs
#define d3d9_dev_set_tss t_tss
#define d3d9_dev_set_ss t_ss
#define d3d9_dev_set_texture t_texture
#define d3d9_dev_set_material t_material
#define d3d9_dev_set_transform t_transform
#define d3d9_dev_set_shader t_shader
#define d3d9_dev_set_decl t_decl
#define d3d9_dev_set_const t_const
#define d3d9_dev_set_stream t_stream
#define d3d9_dev_set_stream_freq t_freq
#define d3d9_dev_set_indices t_indices
#define d3d9_dev_draw t_draw
#define d3d9_dev_draw_indexed t_draw_indexed
#define d3d9_buffer_fill t_fill
#define d3d9_buffer_from t_from
#define d3d9_index_range t_index_range
#define w32_native_draw native_draw
#undef RC_FN
#define RC_FN(name) native_##name
// (win32_render.c first, its helpers under other names: both files have their own)
extern w32_native native_draw;
#define w32_mesh_textures t_mesh_textures
#define w32_mesh_textures_plain t_mesh_textures_plain
#define rd r_rd
#define rd8 r_rd8
#define rd16 r_rd16
#define ahead r_ahead
#define wr r_wr
#define wr8 r_wr8
#define note r_note
#define MOST R_MOST
#include "../shims/win32_render.c"
#undef rd
#undef rd8
#undef rd16
#undef ahead
#undef wr
#undef wr8
#undef note
#undef MOST
#include "../shims/win32_draw.c"
#undef w32_native_draw
// (w32_native_draw, without that, is the program's own: that part does nothing here, as it has the real device)

// --- made-up things -------------------------------------------------------------------------------------------------
static uint64_t seed = 1, first;
static uint32_t rnd(void) {
  seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
  return (uint32_t)(seed >> 24);
}
static uint32_t pick(uint32_t n) { return rnd() % n; }
static int often(void) { return pick(4) != 0; }
static int seldom(void) { return pick(8) == 0; }
static uint32_t few(void) { return pick(5); }  // (so that a state is often what it was)
static uint32_t number(
    void) {  // a float's bits: mostly ordinary, the rest zeros, NaNs of both kinds, infinities, the smallest
  static const uint32_t odd[] = {0,           0x80000000u, 0x7fc00000u, 0xffc12345u, 0x7f800001u, 0xff923456u,
                                 0x7f800000u, 0xff800000u, 1,           0x807fffffu, 0x7f7fffffu, 0x3f800000u};
  if (pick(6) == 0) return odd[pick(sizeof odd / sizeof *odd)];
  float f = ((float)(int32_t)rnd() / 2147483648.0f) * (float)(1u << pick(12));
  uint32_t v;
  memcpy(&v, &f, 4);
  return v;
}

static uint32_t near_one(void) {  // a scale: just at the edges of what the engine takes for none, or one, or any
  static const uint32_t odd[] = {0x3f800000u, 0x3f7d70a3u, 0x3f7d70a4u, 0x3f7d70a5u, 0x3f8147adu, 0x3f8147aeu,
                                 0x3f8147afu, 0x3f000000u};
  return pick(3) ? odd[pick(sizeof odd / sizeof *odd)] : number();
}

enum {
  ROOM = 3 << 20, DATA_FROM = 0x01dd0000, DATA_TO = 0x01f06000, BUFFERS = 12, SPARE = 12, HEAP = 4096,
  BUFFER_ROOM = 8192, STAGES_MOST = 8,
  SAMPLERS_MOST = 16
};
static uint32_t arena, used;
static uint32_t al(uint32_t n) {
  uint32_t g = arena + used;
  used += (n + 15) & ~15u;
  if (used > ROOM) fprintf(stderr, "the made-up world is too large\n"), exit(2);
  return g;
}
#define W(g, name, v) w32_wr32((g) + RC_OFF(name), v)
#define W8(g, name, v) (*(uint8_t *)RC32_H((g) + RC_OFF(name)) = (uint8_t)(v))
static void w16(uint32_t g, uint32_t v) {
  uint16_t x = (uint16_t)v;
  memcpy(RC32_H(g), &x, 2);
}
#define W16(g, name, v) w16((g) + RC_OFF(name), v)
static void at_image(uint64_t g, uint32_t v) { w32_wr32((uint32_t)g, v); }

static uint32_t dev_guest, own_table, texture_table, modifier_table, renderer_table, keeper_table, controller_table,
    shader_table[2], camera[3][32];
static d3d9_buffer *buffers[BUFFERS];
// What the engine makes while it draws: buffers for streams that have none (in one case of three), out of these, and
// its own records of them, out of a piece of the arena
static d3d9_buffer *spare[2][SPARE];
static int bare_ones, spares_used[2];
static uint64_t made_;
static uint32_t heap, heap_used, heap_object, map_table;
static uint32_t from_heap(uint32_t n) {
  uint32_t g = heap + heap_used;
  heap_used += (n + 15) & ~15u;
  if (heap_used > HEAP) fprintf(stderr, "the engine makes too much in one case\n"), exit(2);
  return g;
}
static uint64_t heap_alloc(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  return from_heap(rd(a[0]));
}
static uint64_t map_node(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self, (void)a;
  return from_heap(12);
}
static uint64_t map_node_set(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  w32_wr32(a[0] + 4, a[1]), w32_wr32(a[0] + 8, a[2]);
  return 0;
}
static uint64_t map_node_gone(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self, (void)a;
  return 0;
}
static void t_made(int indices, uint32_t bytes, uint32_t usage, uint32_t form, uint32_t pool, uint32_t out) {
  say(T_MADE, bytes, usage, form, pool, 0, 0);
  made_ += side == 1;
  if (spares_used[indices] == SPARE) fprintf(stderr, "too many buffers are made in one case\n"), exit(2);
  w32_wr32(out, spare[indices][spares_used[indices]++]->o.guest);
  // (one that streams share has a megabyte, and here less: the engine has just written its size into the record)
  uint32_t room = out - RC_OFF(stream_buffer_d3d) + RC_OFF(stream_buffer_room);
  if (rd(room) > BUFFER_ROOM) w32_wr32(room, BUFFER_ROOM);
}
// Whether a constant has rows of its own and a stream a buffer of its own, as in the game. (The check can't tell a
// value it planned from one written over it afterwards, so it has those cases alone.)
static int apart;
static uint32_t rows_given, buffers_given;
static uint32_t R, S, stages, samplers, names[24], extras[24], store, before_answer, caps;
enum {
  SHADER_TABLE = 0x1d9b308, PASS_TABLE = 0x1d9ab10, VALUES_TABLE = 0x1d9db40, VS_TABLE = 0x1d9d488,
  PS_TABLE = 0x1d9d420, LAYOUT_TABLE = 0x1d9b748, INTS_TABLE = 0x1d6a278, TEXTURED_TABLE = 0x1d9cf58,
  PLAIN_TABLE = 0x1da2328
};
// Whether the shaders are of a class that samples the mesh's own textures (2: the plain one): then what lights a mesh is
// a real record
static int textured, timing;
static uint32_t lights_there[2], property_table[3], cast_ways, maker, program_table;

static uint32_t counted_object(uint32_t bytes, uint32_t table) {
  uint32_t g = al(bytes);
  w32_wr32(g, table);
  W(g, object_users, 1000);
  return g;
}
static uint32_t state_list(void) {  // entries of a group: state, value, next
  uint32_t first = 0;
  for (uint32_t n = pick(4); n; n--) {
    uint32_t e = al(12);
    w32_wr32(e, 7 + pick(12)), w32_wr32(e + 4, few()), w32_wr32(e + 8, first);
    first = e;
  }
  return first;
}
static uint32_t group(void) {
  if (seldom()) return 0;
  uint32_t g = al(0x20);
  W(g, group_set, state_list());
  W(g, group_kept, state_list());
  return g;
}
static uint32_t made_material(void) {
  uint32_t m = al(0x70), rec = al(0x50);
  for (uint32_t k = RC_OFF(material_colours); k < RC_OFF(material_age); k += 4) w32_wr32(m + k, number());
  for (uint32_t k = 0; k < 0x44; k += 4) w32_wr32(rec + k, number());
  W(m, property_flags, rnd());
  W(m, material_d3d, rec);
  W(m, material_age, 5);
  W(rec, material_d3d_age, often() ? 5 : 4);
  if (often()) W(S, states_material, rec);
  w32_wr32(S + RC_OFF(states_material) + 4, seldom());
  return m;
}
static uint32_t made_texture(void);
static uint32_t made_use(void) {  // the use of a texture: how it is sampled, by which coordinates, and the texture
  uint32_t u = al(0x28);
  for (uint32_t k = 0; k < 4; k++) w32_wr32(u + RC_OFF(use_colour) + 4 * k, number());
  W16(u, use_flags, pick(3) ? pick(4) << 12 | pick(7) << 8 | pick(256) : rnd()), W16(u, use_sharp, pick(20));
  W(u, use_texture, seldom() ? 0 : made_texture());
  return u;
}
static void made_uses(uint32_t of, uint32_t list) {
  uint32_t n = pick(13), more = al(16), n_more = pick(5), list_more = al(4 * 5);
  for (uint32_t k = 0; k < 12; k++) w32_wr32(list + 4 * k, k && pick(3) == 0 ? 0 : made_use());
  for (uint32_t k = 0; k < n_more; k++) w32_wr32(list_more + 4 * k, seldom() ? 0 : made_use());
  W16(of, textures_count, n);
  W(of, textures_more, seldom() ? 0 : more);
  W(more, more_list, list_more), W16(more, more_count, n_more);
}
// What lights a mesh, with the textures that are cast and the maps of shadows
static uint32_t made_cast(int kinds) {
  uint32_t x = al(0x1a0), shadows = al(0x60);
  *(uint8_t *)RC32_H(x + RC_OFF(light_on)) = (uint8_t)(seldom() ? pick(4) : pick(5) != 0);
  W8(x, light_kind, kinds ? 4 + pick(4) : rnd());
  W(x, light_shadows, shadows), W(shadows, shadows_map_of, RC_ADDR(shadow_map_of)), W(shadows, shadows_map, made_use());
  W(x, cast_texture, seldom() ? 0 : made_texture()), W(x, cast_filter, pick(7)), W(x, cast_clamp, pick(4));
  W16(x, cast_sharp, pick(20)), w32_wr32(x + 0x178, pick(4));
  return x;
}
static uint32_t made_cast_list(uint32_t n, int kinds) {
  uint32_t first = 0;
  for (; n; n--) {
    uint32_t e = al(8);
    w32_wr32(e, first), w32_wr32(e + 4, !kinds && seldom() ? 0 : made_cast(kinds));
    first = e;
  }
  return first;
}
static uint32_t made_lights(void) {
  uint32_t l = al(0x20), list = made_cast_list(pick(5), 1);
  for (uint32_t kind = 5; kind < 8; kind++)
    for (uint32_t n = 0; n < 2; n++) {  // (one that isn't there is read from no light at all: two of each kind)
      uint32_t e = al(8), x = made_cast(1);
      W8(x, light_on, 1), W8(x, light_kind, kind);
      w32_wr32(e, list), w32_wr32(e + 4, x), list = e;
    }
  W(l, lights_list, list), W(l, lights_cast, made_cast_list(pick(4), 0));
  W(l, lights_shadows_cast, made_cast_list(pick(4), 0));
  W(l, lights_around, seldom() ? 0 : made_cast(0)), W(l, lights_fog, seldom() ? 0 : made_cast(0));
  return l;
}
static uint32_t made_property_list(void) {  // some of a mesh's properties, one of them with two textures
  uint32_t first = 0;
  for (uint32_t n = pick(5); n; n--) {
    uint32_t e = al(12), p = al(0x30), made = al(0x18), k = pick(6);
    w32_wr32(e, first), w32_wr32(e + 8, seldom() ? 0 : p);
    w32_wr32(p, property_table[k < 3 ? 0 : k < 5 ? 1 : pick(4) ? 1 : 2]);
    W(p, pair_made, seldom() ? 0 : made);
    W(made, pair_first, seldom() ? 0 : made_texture()), W(made, pair_second, seldom() ? 0 : made_texture());
    first = e;
  }
  return first;
}
static uint32_t made_properties(void) {
  uint32_t p = al(0x50), own_row = al(16);
  for (uint32_t k = 0; k < 0x40; k += 4) {
    uint32_t q = al(0x40);
    for (uint32_t j = 0; j < 0x40; j += 4) w32_wr32(q + j, rnd());
    w16(q + RC_OFF(property_flags), rnd());
    w32_wr32(p + k, q);
  }
  W(p, props_material, made_material());
  uint32_t fog = rd(p + RC_OFF(props_fog));
  if (often()) w16(fog + RC_OFF(property_flags), rnd() & ~1u);
  w32_wr32(fog + 0x24, number());
  // the lights look at the first texture alone, when this says so
  uint32_t lit = rd(p + RC_OFF(props_lit)), list = al(4 * 12), first = al(16);
  w16(lit + 0x20, 0), w32_wr32(lit + 0x28, list), w32_wr32(list, first), w32_wr32(first + 8, 1);
  for (uint32_t k = 0; k < 4; k++) w32_wr32(own_row + 4 * k, number());
  for (uint32_t k = 0; k < 4; k++) w32_wr32(rd(p + RC_OFF(props_fog)) + RC_OFF(fog_depth) + 4 * k, number());
  if (often()) W(p, props_row, al(0x30)), W(rd(p + RC_OFF(props_row)), row_there, seldom() ? 0 : own_row);
  if (textured) made_uses(lit, list);
  return p;
}
static uint32_t made_texture(void) {
  uint32_t t = al(0x60), d = al(0x80);
  w32_wr32(d, texture_table);
  W(t, texture_data, d);
  w32_wr32(d + RC_OFF(texture_data_size), seldom() ? pick(1000) : 1u << pick(11));
  w32_wr32(d + RC_OFF(texture_data_size) + 4, seldom() ? pick(1000) : 1u << pick(11));
  W(d, texture_data_d3d, seldom() ? 0 : 0x5000 + 16 * pick(20));
  W16(d, texture_data_levels, pick(3));
  W8(d, texture_data_flags, pick(3) ? rnd() & ~1u : rnd());  // (1: it asks the texture to see to itself)
  *(uint8_t *)RC32_H(t + 0x4c) = (uint8_t)pick(2);
  return t;
}
static uint32_t made_map(void) {
  uint32_t m = al(0x220);
  for (uint32_t k = 0; k < STAGE_STATES; k++) {
    w32_wr32(m + RC_OFF(map_stage) + 4 * k, few()),
        w32_wr32(m + RC_OFF(map_stage_own) + 4 * k, few() | (seldom() ? 0x100 : 0));
    if (pick(3) == 0) *(uint8_t *)RC32_H(m + RC_OFF(map_has_stage) + k) = (uint8_t)(1u << pick(8));
    if (pick(5) == 0) *(uint8_t *)RC32_H(m + RC_OFF(map_has_stage_own) + k) = (uint8_t)(1u << pick(8));
  }
  for (uint32_t k = 0; k < SAMPLER_STATES; k++) {
    w32_wr32(m + RC_OFF(map_sampler) + 4 * k, few()), w32_wr32(m + RC_OFF(map_sampler_own) + 4 * k, few());
    if (pick(2)) *(uint8_t *)RC32_H(m + RC_OFF(map_has_sampler) + k) = (uint8_t)(1u << pick(8));
    if (pick(5) == 0) *(uint8_t *)RC32_H(m + RC_OFF(map_has_sampler_own) + k) = (uint8_t)(1u << pick(8));
  }
  for (uint32_t k = 0; k < SAMPLER_STATES; k++)
    if (pick(4) == 0) *(uint8_t *)RC32_H(m + RC_OFF(map_has_sampler_saved) + k) = (uint8_t)(1u << pick(8));
  W(m, map_stage_count, pick(20)), W(m, map_stage_own_count, pick(20)), W(m, map_sampler_count, pick(20));
  W(m, map_sampler_own_count, pick(20));
  W(m, map_sampler_saved_count, textured > 1 && (timing || pick(20)) ? 0 : pick(20));
  if (often()) w32_wr32(m + RC_OFF(map_stage) + 4 * TSS_TEXCOORDINDEX, rnd());
  return m;
}
static uint32_t made_stage(uint32_t k) {
  uint32_t s = al(0x70);
  w32_wr32(s, own_table), W(s, object_users, pick(200) ? 1 + pick(3) : 0);
  if (pick(4)) {  // which texture it samples: one of the mesh's, for the most
    static const uint8_t kinds[] = {0, 0, 0, 1, 1, 2, 2, 3, 4, 5};
    uint32_t kind = kinds[pick(sizeof kinds)];
    W(s, stage_which, (pick(3) ? 1u : pick(16)) << 28 | kind << 24 | (kind ? pick(5) : pick(12) << 20));
  }
  if (pick(4) == 0 && !timing) {  // or one of a light's; (the engine reads from no light where a kind has too few)
    // (the plain one asks for what is cast without a look whether there is any light)
    uint32_t of = textured < 2 ? 7 + pick(10) : lights_there[0] ? 1 + pick(12) : 2 + pick(6);
    W16(s, stage_light, of << 8 | (seldom() && (of < 12 || of > 14 || textured > 1) ? pick(5) : pick(2)));
    W(s, stage_which, (pick(5) ? 0 : 1u) << 28);
  }
  W(s, stage_number, seldom() ? pick(samplers) : k);
  W(s, stage_texture, seldom() ? 0 : made_texture());
  W(s, stage_map, made_map());
  W8(s, stage_moves, seldom());
  for (uint32_t j = 0; j < 16; j++) w32_wr32(s + 0x20 + 4 * j, number());
  w32_wr32(s + 0x18, 0);  // (changed by a matrix of its own)
  return s;
}

static uint32_t made_program(int ps) {
  uint32_t p = counted_object(0x60, ps ? PS_TABLE : VS_TABLE);
  W(p, program_code, 1);
  W(p, program_states, S);
  if (ps) W(p, pixel_shader_handle, 0x6000 + 16 * few()), W(p, pixel_shader_table, program_table);
  else W(p, vertex_shader_handle, 0x7000 + 16 * few()), W(p, vertex_shader_table, program_table);
  return p;
}
static uint32_t made_constant(void) {
  static const uint8_t types[] = {TYPE_FLOAT,  TYPE_FLOAT2,  TYPE_FLOAT3,  TYPE_FLOAT4,  TYPE_FLOAT4, TYPE_FLOAT4,
                                  TYPE_COLOUR, TYPE_MATRIX4, TYPE_MATRIX4, TYPE_MATRIX3, TYPE_INT,    TYPE_BOOL};
  uint32_t e = al(0x40), kind = 1 + pick(3), type = types[pick(sizeof types)], v = al(80), n;
  uint32_t which = 1 + pick(24);
  if (kind == KIND_NAMED) {
    type = seldom() ? TYPE_MATRIX3 : TYPE_MATRIX4;
    if (pick(2)) {  // a row: the material's, the camera's, the fog's; and four numbers the engine has nothing for
      static const uint8_t rows[] = {0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x64, 0x65, 0x66, 0x67, 0x77};
      which = seldom() ? 0x45 + pick(4) : rows[pick(sizeof rows)];
      type = seldom() ? TYPE_COLOUR : often() ? TYPE_FLOAT4 : TYPE_FLOAT + pick(3);
    }
  }
  n = type == TYPE_FLOAT || type == TYPE_INT || type == TYPE_BOOL ? 1
      : type == TYPE_FLOAT2                                       ? 2
      : type == TYPE_FLOAT3                                       ? 3
      : type == TYPE_MATRIX4                                      ? 16
      : type == TYPE_MATRIX3                                      ? 9
                                                                  : 4;
  for (uint32_t k = 0; k < 20; k++) w32_wr32(v + 4 * k, number());
  // (a value of many floats is a pointer in the ones that have it: names 1 to 15; 16 to 19 are colours, 20 to 23
  // integers)
  int many = type == TYPE_FLOAT2 || type == TYPE_FLOAT3 || type == TYPE_MATRIX3 || type == TYPE_MATRIX4;
  W(e, constant_name, names[1 + pick(many ? 15 : 23)]);
  W(e, constant_which, which);
  W(e, constant_flags, kind << 28 | type);
  W(e, constant_at, apart ? 4 * rows_given++ : pick(60));
  W(e, constant_rows, type == TYPE_MATRIX4 ? 3 + often() : type == TYPE_MATRIX3 ? 3 : seldom() ? pick(3) : 1);
  // (the engine makes a row by number on its stack, and would send what lies behind it for a second one)
  if (kind == KIND_NAMED && which >= 0x45 && rd(e + RC_OFF(constant_rows)) > 1) W(e, constant_rows, 0);
  W(e, constant_name_there, 1);
  W(e, constant_floats, n), W(e, constant_count, 1);
  W(e, constant_value, v);
  W8(e, constant_found, 1);
  W8(e, constant_turned, (type == TYPE_MATRIX4 || type == TYPE_MATRIX3) && often());
  // (an integer that a program has as a float takes three words of the stack with it: not made up here)
  *(uint8_t *)RC32_H(e + 0x33) = (uint8_t)(type == TYPE_INT ? 1 : type == TYPE_BOOL ? 0 : 2);
  return e;
}
static uint32_t made_values(void) {
  if (seldom()) return 0;
  uint32_t v = al(0x70);
  rows_given = 0;
  w32_wr32(v, VALUES_TABLE);
  W(v, values_side, pick(3));
  W(v, values_renderer, R);
  uint32_t camera_ = al(0x90);
  W(v, values_camera, camera_);
  W(camera_, camera_near, number()), W(camera_, camera_far, number()), W(camera_, camera_most, number());
  for (uint32_t f = 0; f < 3; f++) {
    uint32_t n = pick(7), list = al(4 * n + 4), at = v + RC_OFF(values_lists) + 16 * f;
    for (uint32_t k = 0; k < n; k++) w32_wr32(list + 4 * k, pick(20) ? made_constant() : 0);
    w32_wr32(at, list), w16(at + 8, n);
  }
  return v;
}
static uint32_t made_pass(void) {
  uint32_t p = counted_object(0x70, PASS_TABLE), n = pick(5), list = al(4 * STAGES_MOST), room = n + pick(3);
  for (uint32_t k = 0; k < n; k++) w32_wr32(list + 4 * k, seldom() ? 0 : made_stage(k));
  W(p, pass_stages_room, room < STAGES_MOST ? room : STAGES_MOST);
  W(p, pass_stages, list);
  W16(p, pass_stages_used, n);
  W(p, pass_group, group());
  if (!seldom()) W(p, pass_pixel_shader, made_program(1));
  if (!seldom()) W(p, pass_vertex_shader, made_program(0));
  W(p, pass_pixel_values, made_values());
  W(p, pass_vertex_values, made_values());
  return p;
}
static uint32_t made_shader(void) {
  uint32_t s = counted_object(0x80, textured > 1 ? (uint32_t)PLAIN_TABLE
                                    : textured   ? (uint32_t)TEXTURED_TABLE
                                    : pick(3)    ? (uint32_t)SHADER_TABLE
                                                 : shader_table[pick(2)]),
           n = seldom() ? 0 : 1 + pick(3),
           list = al(16);
  for (uint32_t k = 0; k < 3; k++) w32_wr32(list + 4 * k, made_pass());
  W8(s, shader_ready, !seldom());
  w32_wr32(s + 0x3c, dev_guest);
  W(s, shader_renderer, R);
  W(s, shader_states, S);
  W8(s, shader_takes_properties, often());
  W8(s, shader_lit, !textured && pick(2));
  W16(s, shader_passes_listed, pick(4));
  W(s, shader_group, group());
  W(s, shader_pixel_values, made_values());
  W(s, shader_vertex_values, made_values());
  W(s, shader_passes_used, n);
  W(s, shader_passes, list);
  if (often()) W(s, shader_pass, rd(list));
  return s;
}

// A stream, its layout and its regions, in one of the buffers (or none)
static uint32_t made_stream(int indices) {
  uint32_t s = al(0x60), rec = al(0x30), regions = al(8 * 8),
           b = apart           ? (indices ? 8 : buffers_given++ & 7)
               : pick(30) == 0 ? pick(BUFFERS)
               : indices       ? 8 + pick(BUFFERS - 8)
                               : pick(8),
           stride = 4 * (1 + pick(8));
  uint32_t dynamic = pick(2), size = 4 * (1 + pick(200)), data = al(size),
           access = ACCESS_DRAWN | (pick(3) == 0 ? ACCESS_REWRITTEN : 0) | (rnd() & 7);
  w32_wr32(s + RC_OFF(stream_layout), LAYOUT_TABLE);
  w32_wr32(s + RC_OFF(stream_layout) + RC_OFF(layout_stride), stride);
  for (uint32_t j = 0; j < 8; j++)
    w32_wr32(regions + 8 * j, pick(20)), w32_wr32(regions + 8 * j + 4, seldom() ? pick(3) : pick(300));
  uint32_t vertices = 1 + pick(60);  // (an index is a small number, so that a draw leaves some vertices out)
  for (uint32_t j = 0; j < size; j += 4)
    w32_wr32(data + j, indices && often() ? pick(vertices) << 16 | pick(vertices) : rnd());
  W(s, stream_regions, regions);
  W(s, stream_size, size);
  W(s, stream_usage, indices ? USAGE_INDICES : USAGE_VERTICES);
  W8(s, stream_access, access);
  W8(s, stream_one_for_all, !indices && seldom());
  W(s, stream_buffer, rec);
  W(s, stream_data, data);
  W(s, stream_d3d_usage, dynamic ? USAGE_DYNAMIC | 8 : 8);
  W(s, stream_place, dynamic ? 0 : 16 * pick(8));
  W8(s, stream_changed, pick(3) == 0);
  W(rec, stream_buffer_used, seldom() ? 0 : 16 * pick(400));
  W(rec, stream_buffer_room, BUFFER_ROOM - 1024 * pick(4));
  W(rec, stream_buffer_frame, 100 + pick(2));
  W(rec, stream_buffer_d3d, buffers[b]->o.guest);
  W8(rec, stream_buffer_shared, pick(2));
  w32_wr32(s + 0x24, al(8));  // what an index is: of type 0
  if (bare_ones && pick(3) == 0) {
    W(s, stream_buffer, 0), W(s, stream_place, 0);
    if (often()) W8(s, stream_changed, 1);
  }
  return s;
}
static uint32_t made_extra(uint32_t k) {
  uint32_t x = al(0x60);
  W(x, extra_name, names[k]);
  if (!k) {  // what the constants of the last draw were found in
    for (uint32_t j = 0; j < 3; j++) {
      uint32_t list = al(8 * 256);
      for (uint32_t i = 0; i < 6; i++)
        w32_wr32(list + 8 * i, pick(3) << 16 | pick(60)),
            w32_wr32(list + 8 * i + 4, seldom() ? 0 : extras[1 + pick(23)]);
      w32_wr32(x + RC_OFF(shared_used) + 4 * j, pick(4));
      w32_wr32(x + RC_OFF(shared_found) + 4 * j, list);
    }
    return x;
  }
  w32_wr32(x, k < 16   ? (uint32_t)RC_ADDR(extra_floats_table)
              : k < 20 ? (uint32_t)RC_ADDR(extra_colour_table)
                       : INTS_TABLE);
  for (uint32_t j = 0; j < 4; j++) w32_wr32(x + RC_OFF(extra_float) + 4 * j, number());
  if (k < 16) {
    uint32_t v = al(80);
    for (uint32_t j = 0; j < 20; j++) w32_wr32(v + 4 * j, number());
    W(x, extra_floats, v);
  }
  return x;
}
static uint32_t made_ref(uint32_t stream, int instances) {
  uint32_t r = al(0x10), parts = al(16);
  for (uint32_t k = 0; k < 8; k++) w16(parts + 2 * k, pick(8));
  w32_wr32(r, stream);
  W(r, stream_ref_parts, parts);
  W8(r, stream_ref_instances, instances);
  return r;
}
static uint32_t made_mesh(void) {
  uint32_t m = al(0x160), n = 1 + pick(4), refs = al(4 * 8), parts = 1 + pick(3), instanced = seldom();
  for (uint32_t k = 0; k < n; k++) w32_wr32(refs + 4 * k, made_ref(made_stream(0), instanced && k == n - 1));
  W(m, object_name, names[1]);
  W(m, mesh_streams, refs), W(m, mesh_streams_used, n);
  W(m, mesh_instances, rd(refs + 4 * (n - 1)));
  W8(m, mesh_instanced, instanced);
  W(m, mesh_primitives, seldom() ? pick(7) : pick(2));
  W16(m, mesh_parts, parts);
  for (uint32_t k = 0; k < 13; k++) w32_wr32(m + RC_OFF(object_world) + 4 * k, number());
  if (often()) w32_wr32(m + RC_OFF(object_world) + 48, near_one());
  for (uint32_t k = 0; k < 4; k++) w32_wr32(m + RC_OFF(object_sphere) + 4 * k, number());
  // its further values: a sorted choice of the names, and the one that keeps what was found
  uint32_t list = al(4 * 25), used_ = 0;
  for (uint32_t k = 0; k < 24; k++)
    if (k ? pick(3) != 0 : often()) w32_wr32(list + 4 * used_++, extras[k]);
  W(m, object_extras, list), W16(m, object_extras_used, used_);
  if (seldom()) {
    uint32_t e = al(0x40);
    w32_wr32(e, controller_table);
    W(m, object_controllers, e);
  }
  if (seldom()) {  // something that still changes it: here for any data (0x8000) and for drawing (0x8040)
    uint32_t e = al(0x30), for_ = al(4);
    w32_wr32(e, modifier_table), w32_wr32(e + 0x18, 1), w32_wr32(e + 0x1c, for_), w32_wr32(e + 0x24, 1),
        w16(for_, 0x8040);
    w32_wr32(m + 0x11c, e), *(uint8_t *)RC32_H(m + 0x145) = 1;
    W8(m, mesh_modifiers_used, 1);
  }
  W(m, drawn_properties, made_properties());
  W(m, object_effects, textured ? lights_there[seldom()] : seldom() ? 0x9000 : 0x9100);
  W(m, object_properties, textured ? made_property_list() : 0);
  // what it is drawn with
  uint32_t choices = al(3 * RC_OFF(mesh_material_size)), used_c = 1 + pick(3);
  for (uint32_t c = 0; c < used_c; c++) {
    uint32_t s = counted_object(0x20, own_table), which = al(2 * STREAMS), k = seldom() ? pick(n + 1) : n;
    for (uint32_t j = 0; j < k; j++) w16(which + 2 * j, pick(n));
    if (seldom()) W(s, object_users, 0);  // (nobody else has it: freed after the draw)
    W(s, streams_decl, 0x8000 + 16 * few());
    W(s, streams_which, which), W16(s, streams_count, k);
    if (often()) W(s, streams_indices, made_ref(made_stream(1), 0));
    w32_wr32(choices + c * RC_OFF(mesh_material_size) + RC_OFF(mesh_material_streams), s);
  }
  W(m, mesh_materials, choices), W(m, mesh_materials_used, used_c), W(m, mesh_material, pick(used_c));
  return m;
}

static uint32_t section[6];  // a critical section nobody is in

// Everything the drawing reads, made anew
static void world(void) {
  memset(RC32_H(arena), 0, used);
  used = 0;
  for (int k = 0; k < BUFFERS; k++) buffers[k]->mem = al(BUFFER_ROOM + 1024), buffers[k]->size = BUFFER_ROOM + 1024;
  for (int k = 8; k < BUFFERS; k++)
    for (uint32_t j = 0; j < 1024; j += 4) w32_wr32(buffers[k]->mem + j, pick(60) << 16 | pick(60));
  bare_ones = pick(3) == 0;
  heap = al(HEAP);
  for (int k = 0; k < 2 * SPARE; k++)
    spare[k & 1][k / 2]->mem = bare_ones ? al(BUFFER_ROOM + 1024) : 0,
                       spare[k & 1][k / 2]->size = bare_ones ? BUFFER_ROOM + 1024 : 0;
  for (int k = 0; k < 24; k++) names[k] = al(16);
  for (uint32_t k = 24; k--;) extras[k] = made_extra(k);
  stages = pick(2) ? 8 : 1 + pick(8), samplers = pick(2) ? 16 : 1 + pick(16);
  caps = 4 * pick(4), before_answer = seldom();
  S = al(0x2300), R = al(0xa00), store = al(0x90);
  // the renderer
  w32_wr32(R, renderer_table);
  uint32_t keeper = al(0x10), lights = al(0x40);
  w32_wr32(keeper, keeper_table);
  memcpy(RC32_H(R + RC_OFF(renderer_texture_lock)), section, sizeof section);
  W(R, renderer_states, S), W(R, renderer_textures, keeper), W(R, renderer_frame, 100 + pick(2));
  w32_wr32(R + 0x15c, dev_guest);
  for (uint32_t k = 0x128; k <= 0x138; k += 0x10)  // the buffers that streams share, by the vertex's or index's size
    w32_wr32(R + k, map_table), w32_wr32(R + k + 4, 3), w32_wr32(R + k + 8, al(12));
  memcpy(RC32_H(R + 0x108), section, sizeof section);
  if (often()) W(R, renderer_lights, lights), w32_wr32(lights + 0x24, S);
  for (uint32_t k = 0x500; k < 0x530; k += 4) w32_wr32(R + k, number());
  for (uint32_t k = 0; k < 16; k++) w32_wr32(R + RC_OFF(renderer_place) + 4 * k, number());
  uint32_t eye = pick(3);
  if (seldom())
    for (uint32_t k = 0; k < 32; k++) camera[eye][k] = number();
  memcpy(RC32_H(R + RC_OFF(renderer_draw_view)), camera[eye], 64);
  memcpy(RC32_H(R + RC_OFF(renderer_projection)), camera[seldom() ? pick(3) : eye] + 16, 64);
  // the record of Direct3D's states
  for (uint32_t k = 0; k < 0x2300; k += 4) w32_wr32(S + k, few());
  W(S, states_mirrored, pick(2));
  W8(S, states_normals_long, seldom()), *(uint8_t *)RC32_H(S + RC_OFF(states_normals_long) + 1) = (uint8_t)seldom();
  W(S, states_material, 0);
  for (uint32_t k = 0; k < 16; k++) w32_wr32(S + RC_OFF(states_texture) + 4 * k, pick(3) ? 0 : 0x5000 + 16 * pick(20));
  W(S, states_vertex_shader, 0x7000 + 16 * few()), W(S, states_pixel_shader, 0x6000 + 16 * few());
  W(S, states_store, store), W(S, states_device, dev_guest);
  W(S, states_decl, 0x8000 + 16 * few()), W8(S, states_decl_known, pick(2));
  // what the mesh's own textures are sampled by, and the makers of shadows, of which one is in use
  W16(R, renderer_sharpest, pick(17));
  for (uint32_t k = 0; k < 7 * 3; k++) at_image(RC_ADDR(texture_filters) + 4 * k, few());
  for (uint32_t k = 0; k < 4 * 2; k++) at_image(RC_ADDR(texture_clamps) + 4 * k, 1 + few());
  for (uint32_t k = 0; k < 4; k++) at_image(0x1edb6f8 + 4 * k, cast_ways);
  if (textured) {
    uint32_t all = al(0xb0), list = al(16);
    W(all, makers_now, pick(4)), W(all, makers_list, list), at_image(RC_ADDR(shadow_makers), all);
    for (uint32_t k = 0; k < 4; k++) {
      uint32_t maker = al(0x2c0);
      w32_wr32(list + 4 * k, maker), W(maker, maker_noise, seldom() ? 0 : made_use());
    }
    lights_there[0] = seldom() ? 0 : made_lights(), lights_there[1] = made_lights();
  }
  // the constants on their way
  w32_wr32(store + 0x80, dev_guest);
  for (uint32_t k = 0; k < 6; k++) {
    uint32_t at = store + (k < 2   ? RC_OFF(store_floats)
                           : k < 4 ? RC_OFF(store_ints)
                                   : RC_OFF(store_bools)),
             ps = k & 1, most = k < 2 ? (seldom() ? 40 : 64) : 16;
    uint32_t values = al(16 * 70), from = pick(3) ? most : pick(most), to = pick(3) ? 0 : pick(most + 1);
    for (uint32_t j = 0; j < 4 * 70; j++) w32_wr32(values + 4 * j, number());
    w32_wr32(at + 8 * ps, values);
    w32_wr32(at + RC_OFF(store_from) + 8 * ps, from), w32_wr32(at + RC_OFF(store_to) + 8 * ps, to),
        w32_wr32(at + RC_OFF(store_most) + 4 * ps, most);
  }
  for (uint32_t k = 0; k < 16; k++) w32_wr32(R + RC_OFF(renderer_draw_camera) + 4 * k, number());
  // the engine's globals
  *(uint8_t *)RC32_H(RC_ADDR(fog_depth_given)) = (uint8_t)(pick(3) == 0);
  *(uint8_t *)RC32_H(RC_ADDR(fog_range_given)) = (uint8_t)pick(2);
  at_image(RC_ADDR(fog_given_near), number()), at_image(RC_ADDR(fog_given_far), number());
  at_image(RC_ADDR(fog_given_depth), number());
  for (uint32_t k = 0; k < 4; k++) at_image(RC_ADDR(fog_given_colour) + 4 * k, number());
  *(uint8_t *)RC32_H(0x1ee1927) = 1, at_image(0x1ee196c, heap_object);              // its allocator
  at_image(0x1f050f8, 0), at_image(0x1f050fc, 0), at_image(0x1f05100, 2);  // the type 0 of an index: two bytes
  at_image(RC_ADDR(renderer), R), at_image(0x1ee1e64, R), at_image(0x1ee1e60, dev_guest);
  at_image(0x1ee1e10, S), at_image(0x1ee1e24, S), at_image(0x1ee1e30, S), at_image(0x1ee1e68, S);
  at_image(RC_ADDR(fixed_stages), stages), at_image(RC_ADDR(samplers), samplers);
  at_image(RC_ADDR(shared_name), names[0]);
  for (uint32_t k = 0; k < 16; k++) at_image(RC_ADDR(constant_types) + 4 * k, k);
  for (uint32_t k = 0; k < 3; k++) at_image(RC_ADDR(values_when) + 4 * k, 1u << (2 - k));
}
static uint32_t made_call(uint32_t mesh) {  // what a shader's steps are called with
  uint32_t x = al(0x30),
           choice = rd(mesh + RC_OFF(mesh_materials)) + RC_OFF(mesh_material_size) * rd(mesh + RC_OFF(mesh_material));
  w32_wr32(x, mesh);
  W(x, draw_sphere, mesh + RC_OFF(object_sphere)), W(x, draw_place, mesh + RC_OFF(object_world));
  W(x, draw_effects, rd(mesh + RC_OFF(object_effects))), W(x, draw_properties, rd(mesh + RC_OFF(drawn_properties)));
  W(x, draw_streams, rd(choice + RC_OFF(mesh_material_streams)));
  W(x, draw_pass, pick(3)), W(x, draw_part, seldom() ? 1 + pick(2) : 0), W(x, draw_fresh, often() ? 7 : pick(8));
  return x;
}

// --- a call of each -------------------------------------------------------------------------------------------------
static rc_ctx *C;
static uint64_t cases_, fails, asked_;
static void differ(const char *what, uint64_t n, const char *how) {
  if (fails++ < 30) printf("DIFFERS %s, case %llu: %s\n", what, (unsigned long long)n, how);
}
enum { EAX_, ECX_, EDX_, EBX_, ESP_, EBP_, ESI_, EDI_ };
#define BACK 0x00c0ffeeu
static uint32_t call_one(rc_fn f, const uint32_t *regs, const uint32_t *a, int n, const char *name) {
  uint32_t esp = (uint32_t)C->r[4], sp = esp - 4 * (uint32_t)(n + 1);
  memcpy(RC32_H(sp + 4), a, 4 * (size_t)n);
  w32_wr32(sp, BACK);
  for (int k = 0; k < 8; k++) C->r[k] = k == 4 ? sp : regs[k];
  C->ret_to = 0;
  depth = taken = own_next = 0;
  f(C);
  if (C->ret_to != BACK || (uint32_t)C->r[4] != sp + 4 + 4 * (uint32_t)n) differ(name, cases_, "the stack");
  if ((uint32_t)C->r[EBX_] != regs[EBX_] || (uint32_t)C->r[EBP_] != regs[EBP_] || (uint32_t)C->r[ESI_] != regs[ESI_] ||
      (uint32_t)C->r[EDI_] != regs[EDI_])
    differ(name, cases_, "a register it has to keep");
  if (depth) differ(name, cases_, "the device is still held");
  C->r[4] = esp;
  return (uint32_t)C->r[0];
}
#define EACH(X) \
  X(batch_draw) \
  X(mesh_streams_set) X(properties_set) X(state_group_set) X(pass_textures_set) X(pass_programs_set) X(constants_set) \
      X(constants_send) X(mesh_textures_find) X(mesh_place_set) X(renderer_place_set) \
      X(mesh_textures_find_plain) X(mesh_drawn) X(vertex_constant_set) X(pixel_constant_set)
#define X(name) \
  void RC_WFN(name)(rc_ctx * c); \
  static void own_##name(rc_ctx *c) { RC_WFN(name)(c); }
EACH(X)
#undef X
static const struct {
  const char *name;
  rc_fn own, native;
  int answers;
} what[] = {
#define X(name) {#name, own_##name, native_##name, 0},
    EACH(X)
#undef X
};
enum {
  BATCH, STREAMS_, PROPERTIES, GROUP, TEXTURES, PROGRAMS, CONSTANTS, SEND, MESH_TEXTURES, PLACE, PLACE_TOO,
  MESH_TEXTURES_PLAIN, ALONE, A_VERTEX, A_PIXEL, FUNCTIONS
};
static uint8_t *kept_arena[4], *kept_data[4];
static void keep(int k) {
  memcpy(kept_arena[k], RC32_H(arena), used), memcpy(kept_data[k], RC32_H(DATA_FROM), DATA_TO - DATA_FROM);
}
static void bring(int k) {
  memcpy(RC32_H(arena), kept_arena[k], used), memcpy(RC32_H(DATA_FROM), kept_data[k], DATA_TO - DATA_FROM);
}

static uint64_t counts[FUNCTIONS];
// Whether N bytes are the same: of two floats that are no number, whatever bits
static int no_number(uint32_t v) { return (v & 0x7fffffff) > 0x7f800000; }
static int unlike(const void *a, const void *b, size_t n) {
  if (!memcmp(a, b, n)) return 0;
  const uint32_t *x = a, *y = b;
  for (size_t k = 0; k < n / 4; k++)
    if (x[k] != y[k] && !(no_number(x[k]) && no_number(y[k]))) return 1;
  return 0;
}
static int only = -1;  // one of them alone
static void held(int f, int s, const uint32_t *answer);
// env TIME=1: how long a call of each form takes, on what is usual: textures that are the mesh's own, a material that
// has its shader, whose batch is this file's
static double took[FUNCTIONS][2];
static uint64_t timed[FUNCTIONS];
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static void time_one(int f, const uint32_t *regs, const uint32_t *a, int n) {
  enum { TIMES = 500 };
  native_draw.mode = W32_NATIVE;
  for (int form = 0; form < 2; form++) {
    double best = 1e18;
    for (int turn = 0; turn < 3; turn++) {
      bring(0);
      double t = now();
      for (int k = 0; k < TIMES; k++) {
        lines[side] = 0, words[side] = 0, heap_used = 0, spares_used[0] = spares_used[1] = 0;
        call_one(form ? what[f].native : what[f].own, regs, a, n, what[f].name);
      }
      if ((t = now() - t) < best) best = t;
    }
    took[f][form] += best / TIMES;
  }
  timed[f]++;
}
static void one(void) {
  uint32_t regs[8] = {0x11110000, 0x11110001, 0x11110002, 0x11110003, 0, 0x11110005, 0x11110006, 0x11110007},
           a[4] = {0}, answer[3];
  int f = (int)pick(2 * FUNCTIONS), n = 1;
  if (only >= 0) f = only;
  if (f >= FUNCTIONS) f = BATCH;
  counts[f]++;
  textured = f == MESH_TEXTURES || ((f == BATCH || f == ALONE) && pick(3) == 0);
  if (f == MESH_TEXTURES_PLAIN || (textured && f != MESH_TEXTURES && pick(3) == 0)) textured = 2;
  apart = (int)pick(2), buffers_given = 0;
  world();
  if (f == BATCH) {
    uint32_t k = 1 + pick(3), list = al(4 * k), batch_ = al(8);
    for (uint32_t j = 0; j < k; j++) w32_wr32(list + 4 * j, j && seldom() ? rd(list) : made_mesh());
    w32_wr32(batch_, list), w32_wr32(batch_ + 4, k);
    regs[ECX_] = made_shader(), a[0] = batch_;
  } else if (f == STREAMS_ || f == MESH_TEXTURES || f == MESH_TEXTURES_PLAIN || f == PLACE) {
    uint32_t s = made_shader(), m = made_mesh();
    regs[ECX_] = s, a[0] = made_call(m);
    if (textured)  // (a pass can have more stages in use than its list says it has room for: those are left)
      for (uint32_t k = 0; k < 3; k++) {
        uint32_t pass = rd(rd(s + RC_OFF(shader_passes)) + 4 * k);
        if (pass && seldom()) W(pass, pass_stages_room, pick(3));
      }
    if (f == PLACE && !timing) W(s, shader_pass_number, pick(3) == 0);
  } else if (f == PROPERTIES) {
    regs[EAX_] = S, a[0] = made_properties();
  } else if (f == GROUP) {
    uint32_t g;
    while (!(g = group())) {}
    a[0] = g;
  } else if (f == TEXTURES || f == PROGRAMS) {
    uint32_t p = made_pass(), m = made_mesh();
    regs[ECX_] = p, a[0] = made_call(m);
  } else if (f == CONSTANTS) {
    uint32_t v, m = made_mesh();
    while (!(v = made_values())) {}
    regs[ECX_] = v, a[0] = made_call(m), a[1] = made_program((int)pick(2)), a[2] = pick(2), n = 3;
  } else if (f == ALONE) {
    uint32_t m = made_mesh(), batch_ = al(16), list = al(16),
             choice = rd(m + RC_OFF(mesh_materials)) + RC_OFF(mesh_material_size) * rd(m + RC_OFF(mesh_material));
    w32_wr32(choice, made_shader()), W(choice, mesh_material_maker, maker), W(choice, mesh_material_asked, pick(4));
    if (seldom()) W(choice, mesh_material_streams, 0);
    else if (seldom()) W(rd(choice + RC_OFF(mesh_material_streams)), streams_decl, 0);
    W8(m, mesh_materials_change, seldom()), W8(R, renderer_still, seldom());
    if (timing) {
      w32_wr32(rd(choice), shader_table[1]), W(choice, mesh_material_asked, 2);
      W8(m, mesh_materials_change, 0), W8(R, renderer_still, 0);
    }
    w32_wr32(batch_, list), w32_wr32(batch_ + 4, pick(4)), W(batch_, batch_room, 1 + pick(4));
    if (seldom() && !timing)  // (a list without room yet, which the engine makes)
      w32_wr32(batch_, 0), w32_wr32(batch_ + 4, 0), W(batch_, batch_room, 0), w32_wr32(batch_ + 12, 1 + pick(3));
    at_image(RC_ADDR(batch_of_one), batch_);
    regs[ECX_] = R, a[0] = m;
  } else if (f == A_VERTEX || f == A_PIXEL) {
    rows_given = pick(15);
    uint32_t v = al(80), e = made_constant();
    for (uint32_t k = 0; k < 20; k++) w32_wr32(v + 4 * k, number());
    int matrix = type_of(e) == TYPE_MATRIX3 || type_of(e) == TYPE_MATRIX4;  // (of one row the engine makes no sense)
    if (pick(2) && !matrix) W(e, constant_rows, pick(5));
    if (seldom() && !matrix) {  // not found yet: the engine asks the program's table for it by name, a counted string
      uint32_t name = al(32) + 16;
      w32_wr32(name - 8, 1000), W(e, constant_name_there, name), W8(e, constant_found, 0);
    }
    regs[ECX_] = made_program(f == A_PIXEL), a[0] = e, a[1] = seldom() ? 0 : v, a[2] = 0, n = 3;
  } else if (f == PLACE_TOO) {
    uint32_t t = al(52);
    for (uint32_t k = 0; k < 13; k++) w32_wr32(t + 4 * k, number());
    if (often()) w32_wr32(t + 48, near_one());
    if (pick(2)) {  // sizes far apart that cancel: they show the order of the sums
      for (uint32_t k = 0; k < 9; k++) w32_wr32(t + 4 * k, (rnd() & 0x80000001u) | (127 - 30 * pick(3)) << 23);
      for (uint32_t k = 0; k < 6; k++)
        w32_wr32(R + RC_OFF(renderer_directions) + 4 * k, (rnd() & 0x80000000u) | (127 - 30 * pick(3)) << 23);
    }
    if (seldom()) t = R + RC_OFF(renderer_directions) - 48 + 4 * pick(220);  // (or in the record that is written)
    regs[ESI_] = R, regs[EDI_] = t, a[0] = pick(2) ? rnd() : rnd() & ~255u;
  } else {
    regs[ESI_] = store, n = 0;
  }
  keep(0);
  if (timing) {
    time_one(f, regs, a, n);
    return;
  }
  int sides = apart ? 3 : 2;
  for (side = 0; side < sides; side++) {
    if (side) bring(0);
    lines[side] = 0, words[side] = 0;
    memset(set_now, 0, sizeof set_now), last_fill.b = 0, indices_now = 0;
    heap_used = 0, spares_used[0] = spares_used[1] = 0;
    native_draw.mode = side == 2 ? W32_BOTH : W32_NATIVE;
    answer[side] = call_one(side ? what[f].native : what[f].own, regs, a, n, what[f].name);
    d3d9_watch = 0;
    // (another thread may have the device: what asks it for nothing doesn't wait for it, as the engine's own doesn't)
    if (side == 1 && taken && !lines[1] && (f == A_VERTEX || f == A_PIXEL))
      differ(what[f].name, cases_, "the device is taken for nothing");
    keep(1 + side);
  }
  asked_ += (uint64_t)lines[0];
  if (f == A_VERTEX || f == A_PIXEL)  // (a bool, in the lowest byte)
    for (int k = 0; k < sides; k++) answer[k] &= 0xff;
  for (int k = 1; k < sides; k++) held(f, k, answer);
}
// What the native one (SIDE 1), or the two of the check (2), did against the engine's own
static void held(int f, int s, const uint32_t *answer) {
  char how[300];
  if (lines[0] != lines[s] || memcmp(book[0], book[s], (size_t)lines[0] * sizeof(said))) {
    int k = 0;
    while (k < lines[0] && k < lines[s] && !memcmp(&book[0][k], &book[s][k], sizeof(said))) k++;
    const said *x = &book[0][k], *y = &book[s][k];
    snprintf(how, sizeof how, "asked %d and %d things; the %dth: %u (%x %x %x %x) and %u (%x %x %x %x)", lines[0],
             lines[s], k, k < lines[0] ? x->what : 0, x->a[0], x->a[1], x->a[2], x->a[3], k < lines[s] ? y->what : 0,
             y->a[0], y->a[1], y->a[2], y->a[3]);
    differ(what[f].name, cases_, how);
  } else if (unlike(beside[0], beside[s], 4 * (size_t)words[0])) {
    uint32_t j = 0;
    while (!unlike(&beside[0][j], &beside[s][j], 4)) j++;
    int k = 0;
    while (book[0][k].data + book[0][k].words <= j) k++;
    const said *x = &book[0][k];
    snprintf(how, sizeof how, "of %d things asked the %dth: %u (%x %x %x %x), word %u of %u: %08x and %08x", lines[0],
             k, x->what, x->a[0], x->a[1], x->a[2], x->a[3], j - x->data, x->words, beside[0][j], beside[s][j]);
    differ(what[f].name, cases_, how);
  } else if (unlike(kept_arena[1], kept_arena[1 + s], used) ||
             unlike(kept_data[1], kept_data[1 + s], DATA_TO - DATA_FROM)) {
    for (uint32_t k = 0, told = 0; k < used && told < 3; k += 4)
      if (unlike(kept_arena[1] + k, kept_arena[1 + s] + k, 4)) {
        snprintf(how, sizeof how, "written at %x (S + %x, R + %x, store + %x): %08x and %08x", arena + k, arena + k - S,
                 arena + k - R, arena + k - store, *(uint32_t *)(void *)(kept_arena[1] + k),
                 *(uint32_t *)(void *)(kept_arena[1 + s] + k));
        differ(what[f].name, cases_, how), told++;
      }
    for (uint32_t k = 0, told = 0; k < DATA_TO - DATA_FROM && told < 3; k += 4)
      if (unlike(kept_data[1] + k, kept_data[1 + s] + k, 4)) {
        snprintf(how, sizeof how, "the engine's own data at %x: %08x and %08x", DATA_FROM + k,
                 *(uint32_t *)(void *)(kept_data[1] + k), *(uint32_t *)(void *)(kept_data[1 + s] + k));
        differ(what[f].name, cases_, how), told++;
      }
  } else if (f != BATCH && f != PROPERTIES && f != SEND && f != PLACE_TOO && f != ALONE && answer[0] != answer[s]) {
    snprintf(how, sizeof how, "answered %x and %x", answer[0], answer[s]);
    differ(what[f].name, cases_, how);
  }
}

// Classes of this file's own: a shader with steps of its own, what changes a mesh, the renderer's two answers
static uint64_t own_step(rc_ctx *c, uint32_t self, const uint32_t *a, uint32_t slot) {
  (void)c;
  uint32_t x = a[0];
  say(T_STEP, slot, self, rd(x), rd(x + RC_OFF(draw_streams)), RC32_H(rd(x + RC_OFF(draw_place))), 52);
  say(T_STEP, slot, rd(x + RC_OFF(draw_pass)), rd(x + RC_OFF(draw_part)), rd(x + RC_OFF(draw_fresh)),
      RC32_H(rd(x + RC_OFF(draw_sphere))), 16);
  say(T_STEP, slot, rd(x + RC_OFF(draw_effects)), rd(x + RC_OFF(draw_properties)), 0, 0, 0);
  return slot == RC_SLOT(shader_before) ? before_answer : 0;
}
#define STEP(k) \
  static uint64_t step_##k(rc_ctx *c, uint32_t self, const uint32_t *a) { return own_step(c, self, a, k); }
STEP(6)
STEP(7) STEP(9) STEP(10) STEP(11) STEP(12) STEP(13) STEP(14) STEP(16) static uint64_t
    ready(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, say(T_STEP, 100, self, 0, 0, 0, 0);
  return 0;
}
static uint64_t freed(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, say(T_STEP, 101, self, 0, 0, 0, 0);
  return 0;
}
static uint64_t seen_to(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)a, say(T_STEP, 102, self, 0, 0, 0, 0);
  return 0;
}
static uint64_t modified(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, say(T_STEP, 103, self, a[0], rd(a[1] + 4), 0, 0);
  return 0;
}
static uint64_t cast_way(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)self, say(T_STEP, 104, (uint32_t)c->r[2], a[2], a[3], 0, 0);
  return 0;
}
static uint64_t still_right(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self, say(T_STEP, 105, a[0], a[1], a[4], 0, 0);
  return 1;
}
static uint64_t drawn_so(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, say(T_STEP, 106, self, rd(a[0] + 4), rd(rd(a[0])), 0, 0);
  return 0;
}
static uint64_t constant_by_name(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self, say(T_STEP, 107, a[2], 0, 0, 0, 0);
  return 0x77;
}
static uint64_t constant_is(rc_ctx *c, uint32_t self, const uint32_t *a) {  // one row of floats, at place 20
  (void)c, (void)self;
  w32_wr32(a[2] + 4, 2), w32_wr32(a[2] + 8, 20), w32_wr32(a[2] + 12, 1), w32_wr32(a[2] + 16, 1);
  return 0;
}
static uint64_t kind_asked(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self, (void)a;
  return 14;
}
static uint64_t is_d3d9(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self, (void)a;
  return 2;
}
static uint64_t can(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self, (void)a;
  return caps;
}
static uint32_t table_of(uint32_t of, int n) {
  uint32_t t = w32_galloc(4 * (uint32_t)n);
  if (of) memcpy(RC32_H(t), RC32_H(of), 4 * (size_t)n);
  return t;
}
static void slot(uint32_t table, uint32_t k, const char *name, uint32_t words, w32_hostfn fn) {
  w32_wr32(table + 4 * k, w32_hostfn_new(name, W32_THISCALL, (int)words, fn, 0));
}

static uint64_t cases = 20000;
static void *guest(void *arg) {
  (void)arg;
  C = rc32_thread_ctx();
  if (rc32_images_init(C)) fprintf(stderr, "a DLL failed to start\n"), exit(2);
  extern w32_native w32_native_draw;
  w32_native_draw.mode = W32_GAMES_OWN;
  book = malloc(3 * sizeof *book), beside = malloc(3 * sizeof *beside);
  arena = (w32_galloc(ROOM + 4096) + 4095) & ~4095u;
  for (int k = 0; k < 4; k++) kept_arena[k] = malloc(ROOM), kept_data[k] = malloc(DATA_TO - DATA_FROM);
  if (!arena || !book || !beside) fprintf(stderr, "no memory\n"), exit(2);
  d3d9_device *d = calloc(1, sizeof *d);
  d->o.kind = D3D9K_DEVICE;
  dev_guest = d3d9_obj_publish(&d->o, w32_vtable(device_slots, 119, W32_STDCALL, 0));
  for (int k = 0; k < BUFFERS; k++) {
    buffers[k] = calloc(1, sizeof **buffers);
    buffers[k]->o.kind = k < 8 ? D3D9K_VB : D3D9K_IB;
    d3d9_obj_publish(&buffers[k]->o, w32_vtable(buffer_slots, 14, W32_STDCALL, 0));
  }
  for (int k = 0; k < 2 * SPARE; k++) {
    d3d9_buffer *b = spare[k & 1][k / 2] = calloc(1, sizeof *b);
    b->o.kind = k & 1 ? D3D9K_IB : D3D9K_VB;
    d3d9_obj_publish(&b->o, w32_vtable(buffer_slots, 14, W32_STDCALL, 0));
  }
  heap_object = w32_galloc(16), w32_wr32(heap_object, heap_object + 4), w32_wr32(heap_object + 4, table_of(0, 8));
  slot(rd(heap_object + 4), 1, "heap alloc", 7, heap_alloc);
  map_table = table_of(0, 5), slot(map_table, 3, "map node", 0, map_node);
  slot(map_table, 1, "map set", 3, map_node_set), slot(map_table, 2, "map unset", 1, map_node_gone);
  slot(map_table, 4, "map node freed", 1, map_node_gone);
  renderer_table = table_of(0, 80), slot(renderer_table, 20, "renderer kind", 0, is_d3d9),
  slot(renderer_table, 19, "renderer can", 0, can);
  keeper_table = table_of(0, 8), w32_wr32(keeper_table + 4 * RC_SLOT(texture_ready), RC_ADDR(texture_ready));
  controller_table = table_of(0, 30), slot(controller_table, RC_SLOT(controller_ready), "controller ready", 0, ready);
  own_table = table_of(0, 4), slot(own_table, RC_SLOT(object_free), "freed", 0, freed);
  texture_table = table_of(0, 20), slot(texture_table, 19, "texture sees to itself", 0, seen_to);
  modifier_table = table_of(0, 26), slot(modifier_table, 25, "modifier ready", 2, modified);
  for (int k = 0; k < 3; k++) property_table[k] = table_of(0, 20);
  w32_wr32(property_table[0] + 4 * RC_SLOT(property_kind), 0x1a65ee0);  // of kind 12
  w32_wr32(property_table[1] + 4 * RC_SLOT(property_kind), 0x15777a0);  // of kind 14
  slot(property_table[2], RC_SLOT(property_kind), "property kind", 0, kind_asked);
  cast_ways = w32_hostfn_new("cast", W32_CDECL, 5, cast_way, 0);
  shader_table[0] = table_of(SHADER_TABLE, 30), shader_table[1] = table_of(SHADER_TABLE, 30);
  slot(shader_table[1], RC_SLOT(shader_batch), "a batch of its own", 1, drawn_so);
  program_table = w32_galloc(16), w32_wr32(program_table, table_of(0, 12));
  w32_wr32(rd(program_table) + 4 * 9, w32_hostfn_new("a constant by its name", W32_STDCALL, 3, constant_by_name, 0));
  w32_wr32(rd(program_table) + 4 * 6, w32_hostfn_new("what a constant is", W32_STDCALL, 4, constant_is, 0));
  maker = w32_galloc(16), w32_wr32(maker, table_of(0, 8)), slot(rd(maker), 3, "still right", 5, still_right);
#define OWN(t, k) slot(shader_table[t], k, "step", 1, step_##k)
  OWN(0, 7), OWN(0, 14), OWN(1, 6), OWN(1, 9), OWN(1, 10), OWN(1, 11), OWN(1, 12), OWN(1, 13), OWN(1, 16);
  for (int k = 0; k < 3; k++)
    for (int j = 0; j < 32; j++) camera[k][j] = number();
  w32_cs_enter(C, arena), w32_cs_leave(arena);
  memcpy(section, RC32_H(arena), sizeof section);
  used = ROOM;
  for (int k = 0; k < FUNCTIONS; k++)
    if (getenv("ONLY") && !strcmp(getenv("ONLY"), what[k].name)) only = k;
  timing = getenv("TIME") && atoi(getenv("TIME"));
  for (cases_ = 0; cases_ < cases; cases_++) one();
  for (int k = 0; k < FUNCTIONS && timing; k++)
    if (timed[k])
      printf("%-20s %7.0f ns the engine's own, %7.0f native\n", what[k].name, took[k][0] / (double)timed[k],
             took[k][1] / (double)timed[k]);
  fails += native_draw.bad + missed_;
  printf(
      "draw_compare: %llu cases from seed %llu, %llu things asked of Direct3D, %llu differences; of the check's calls "
      "%llu compared, %llu left\n ",
      (unsigned long long)cases, (unsigned long long)first, (unsigned long long)asked_, (unsigned long long)fails,
      (unsigned long long)native_draw.calls, (unsigned long long)check.left);
  for (int k = 0; k < FUNCTIONS; k++) printf(" %s %llu", what[k].name, (unsigned long long)counts[k]);
  printf("\n  %llu streams read by draws after a fill, %llu of them where it had left bytes out; %llu KB left out; "
         "%llu fills owed; %llu draws of too little; %llu buffers made\n",
         (unsigned long long)reads_, (unsigned long long)missed_, (unsigned long long)left_ / 1024,
         (unsigned long long)owed_, (unsigned long long)wrapped_, (unsigned long long)made_);
  exit(fails != 0);
}

int main(int argc, char **argv) {
  if (argc < 3) return fprintf(stderr, "usage: draw_compare IMAGE DLLS [CASES [SEED]]\n"), 2;
  if (argc > 3) cases = strtoull(argv[3], 0, 0);
  if (argc > 4) seed = strtoull(argv[4], 0, 0);
  if (!seed) seed = 1;
  first = seed;
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (rc32_mem_init()) return 2;
  w32_init();
  if (!lp_dlls(argv[2])) return 2;
  if (!rc32_image_add(&rc32_mod, argv[1])) return fprintf(stderr, "cannot map %s\n", argv[1]), 2;
  lp_dlls_native();
  if (rc32_images_bind()) return 2;
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 256u << 20);  // translated code nests deeper there than the x86 code on its own
  pthread_t t;
  if (pthread_create(&t, &a, guest, NULL)) return 2;
  pthread_join(t, NULL);
  return 2;
}
