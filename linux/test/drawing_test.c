// The native drawing (overrides/src/drawing_glue.c) held to the Mac game's own machine code: busy_test.h says how, on
// x86-64 and on arm64.
//
// Each case is a mesh, a shader or a stage made up in one block of memory. GL, Cg and the methods of those objects are
// functions of the test's own, in the image's import slots and in made-up vtables, which write down what they are
// given: the two lists have to be the same, and the block too, and what the engine keeps of GL's states.
//
// A few functions of the game's that these call would want a GL context or its allocator. The test's own stand in
// their place, for the game's code (a jump written over their first instructions) as for the native.
#include <sys/mman.h>

#include "busy_test.h"

// --- the block, and what is written down ----------------------------------------------------------------------------
#define POOL 24576
#define VTABLES 128
static uint8_t *pool;
static uint64_t *tables;  // the vtables, and an object whose method is in itself
static uint32_t used;
static uint64_t make(uint32_t n) {
  const uint32_t at = used;
  used += (n + 15) & ~15u;
  if (used > POOL) fprintf(stderr, "the test's block is too small\n"), exit(2);
  return (uint64_t)(uintptr_t)(pool + at);
}
static void p8(uint64_t at, uint64_t v) { *(uint8_t *)(uintptr_t)at = (uint8_t)v; }
static void p16(uint64_t at, uint64_t v) { *(uint16_t *)(uintptr_t)at = (uint16_t)v; }
static void p32(uint64_t at, uint64_t v) { *(uint32_t *)(uintptr_t)at = (uint32_t)v; }
static void p64(uint64_t at, uint64_t v) { *(uint64_t *)(uintptr_t)at = v; }
static uint8_t g8(uint64_t at) { return *(uint8_t *)(uintptr_t)at; }
static uint32_t g32(uint64_t at) { return *(uint32_t *)(uintptr_t)at; }
static uint64_t g64(uint64_t at) { return *(uint64_t *)(uintptr_t)at; }

// Both far up, where no number made up of 32 bits is an address of theirs: the program itself lies below 4 GB on arm64
static void pool_make(void) {
  static const uint64_t places[2] = {0x5a3c00000000, 0x7b3c000000};  // (the second for a kernel of 39 bits)
  for (int i = 0; i < 2; i++) {
    void *const at = (void *)(uintptr_t)places[i];
    const int how = MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE;
    if (mmap(at, POOL + 8 * VTABLES, PROT_READ | PROT_WRITE, how, -1, 0) != at) continue;
    pool = at, tables = (uint64_t *)(uintptr_t)(places[i] + POOL);
    return;
  }
  perror("the test's block"), exit(2);
}

// A number for an address, the same in every run
static uint64_t plain(uint64_t v) {
  if (v - (uint64_t)(uintptr_t)pool < POOL) return 0xb10c000000000000ull | (v - (uint64_t)(uintptr_t)pool);
  if (v - (uint64_t)(uintptr_t)tables < 8 * VTABLES) return 0x7ab1e00000000000ull;
  if (rc_in_image(v)) return v - rc_slide;
  return v;
}

typedef struct {
  uint64_t answer, block, kept, said, n;  // sums; the calls and their number
} result;
static result now;
#define SUM(sum, v) ((sum) = ((sum) ^ (v)) * 0x100000001b3ull)
static void say(uint64_t v) {
  SUM(now.said, plain(v));
  now.n++;
}
#define SAY(...)                                                  \
  do {                                                            \
    const uint64_t v_[] = {__VA_ARGS__};                          \
    for (size_t i_ = 0; i_ < sizeof v_ / 8; i_++) say(v_[i_]);    \
  } while (0)
// a number of 32 bits that may be any: told as it is, as the block's own addresses can be as low on arm64
#define RAW(v) (1ull << 63 | (uint32_t)(v))
static uint64_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

// what the methods answer, made before a case
static uint64_t plan[64];
static uint32_t asked_n;

// --- GL and Cg ------------------------------------------------------------------------------------------------------
static void t_active_texture(uint32_t a) { SAY(1, a); }
static void t_alpha_func(uint32_t a, float f) { SAY(2, a, bits(f)); }
static void t_bind_buffer(uint32_t a, uint32_t b) { SAY(3, a, b); }
static void t_blend_equation(uint32_t a) { SAY(4, a); }
static void t_blend_func(uint32_t a, uint32_t b) { SAY(5, a, b); }
static void t_depth_func(uint32_t a) { SAY(6, a); }
static void t_depth_mask(uint8_t a) { SAY(7, a); }
static void t_disable(uint32_t a) { SAY(8, a); }
static void t_enable(uint32_t a) { SAY(9, a); }
static void t_front_face(uint32_t a) { SAY(10, a); }
static void t_polygon_mode(uint32_t a, uint32_t b) { SAY(11, a, b); }
static void t_stencil_func(uint32_t a, uint32_t b, int32_t r, uint32_t m) { SAY(12, a, b, (uint32_t)r, m); }
static void t_stencil_op(uint32_t a, uint32_t b, uint32_t d) { SAY(13, a, b, d); }
static void t_tex_f(uint32_t a, uint32_t b, float f) { SAY(14, a, b, bits(f)); }
static void t_tex_i(uint32_t a, uint32_t b, int32_t v) { SAY(15, a, b, (uint32_t)v); }
static void t_divisor(uint32_t a, uint32_t b) { SAY(16, a, b); }
static void t_client_state(uint64_t p) { SAY(17, p); }
static void t_enable_texture(uint64_t p) { SAY(18, p); }
static void t_matrix(uint64_t p, uint64_t v) { SAY(19, p, v); }
static void t_four(uint64_t p, uint64_t v) { SAY(20, p, v); }
static void t_pointer(uint64_t p, int32_t n, uint32_t type, int32_t step, uint64_t at) {
  SAY(21, p, (uint32_t)n, type, (uint32_t)step, at);
}
static void t_set_texture(uint64_t p, uint32_t name) { SAY(22, p, name); }
static void t_setup_sampler(uint64_t p, uint32_t name) { SAY(23, p, name); }
static void t_arrays(uint32_t a, uint32_t b, uint32_t n) { SAY(25, a, b, RAW(n)); }
static void t_arrays_many(uint32_t a, uint32_t b, uint32_t n, uint32_t m) { SAY(26, a, b, RAW(n), m); }
static void t_elements(uint32_t a, uint32_t n, uint32_t type, uint64_t at) {
  SAY(27, a, RAW(n), type, at >> 32, RAW(at));
}
static void t_elements_many(uint32_t a, uint32_t n, uint32_t type, uint64_t at, uint32_t m) {
  SAY(28, a, RAW(n), type, at >> 32, RAW(at), m);
}
#define SLOTS(X)                                                                                                       \
  X(gl_active_texture_at, t_active_texture) X(gl_alpha_func_at, t_alpha_func) X(gl_bind_buffer_at, t_bind_buffer)      \
  X(gl_blend_equation_at, t_blend_equation) X(gl_blend_func_at, t_blend_func) X(gl_depth_func_at, t_depth_func)        \
  X(gl_depth_mask_at, t_depth_mask) X(gl_disable_at, t_disable) X(gl_enable_at, t_enable)                              \
  X(gl_front_face_at, t_front_face) X(gl_polygon_mode_at, t_polygon_mode)                                              \
  X(gl_stencil_func_separate_at, t_stencil_func) X(gl_stencil_op_at, t_stencil_op) X(gl_tex_parameterf_at, t_tex_f)    \
  X(gl_tex_parameteri_at, t_tex_i) X(gl_vertex_attrib_divisor_arb_at, t_divisor)                                       \
  X(cg_gl_enable_client_state_at, t_client_state) X(cg_gl_enable_texture_parameter_at, t_enable_texture)               \
  X(cg_gl_set_matrix_parameterfr_at, t_matrix) X(cg_gl_set_parameter4fv_at, t_four)                                    \
  X(cg_gl_set_parameter_pointer_at, t_pointer) X(cg_gl_set_texture_parameter_at, t_set_texture)                        \
  X(cg_gl_setup_sampler_at, t_setup_sampler) X(gl_draw_arrays_at, t_arrays)                                            \
  X(gl_draw_arrays_instanced_arb_at, t_arrays_many) X(gl_draw_elements_at, t_elements)                                 \
  X(gl_draw_elements_instanced_arb_at, t_elements_many)

// --- in the place of the game's functions ---------------------------------------------------------------------------
static uint64_t s_ready(uint64_t texture) {
  uint64_t data = g64(texture + 0x48);
  if (data) return data;
  SAY(30, texture);
  // (the same when it is asked again)
  data = plan[(texture - (uint64_t)(uintptr_t)pool) / 16 % 64] % 3 ? g64(texture + 0x50) : 0;
  p64(texture + 0x48, data);
  return data;
}
static void s_name_make(uint64_t gl) {
  SAY(31, gl);
  p32(gl + 0x48, 0x500 + plan[asked_n++ % 64] % 9);
}
static void s_buffer_send(uint64_t buffer) {
  if (!g8(buffer + 0x6c) && !(g8(buffer + 0x60) & 8)) return;  // (0x101101c9d: the game's returns here)
  SAY(32, buffer);
  p8(buffer + 0x6c, 0);
  if (!g32(buffer + 0x68)) p32(buffer + 0x68, 0x600 + plan[asked_n++ % 64] % 5);
  if (plan[asked_n++ % 64] % 4) p32(RC_GA(draw_buffer_bound), g32(buffer + 0x68));
}
// what a shader's constants are made of
static uint64_t one_kind(uint64_t kind, uint64_t constants, uint64_t program, uint64_t constant, uint64_t more) {
  static const uint8_t answers[8] = {0, 0, 0, 1, 0x10, 0x40, 0x50, 0x60};
  SAY(kind, constants, program, constant, more);
  const uint64_t p = plan[asked_n++ % 64];
  return 0xffff00000000ull | (p % 9 ? answers[p / 9 % 8] : 0x20 + p / 9 % 0x60);
}
static uint64_t s_kind1(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { (void)b; return one_kind(50, a, c, d, 0); }
static uint64_t s_kind3(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
  SAY((uint32_t)e, f);
  return one_kind(51, a, c, d, b);
}
static uint64_t s_kind4(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { (void)b; return one_kind(52, a, c, d, 0); }
static uint64_t s_kind5(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { return one_kind(53, a, c, d, b); }
static uint64_t s_effect(uint64_t effects, uint32_t kind, uint32_t n) {
  SAY(34, effects, kind, n);
  return g64(effects + 0x100);
}
static uint64_t s_effect_value(uint64_t value, uint32_t size, uint32_t which, uint64_t effect, uint64_t call) {
  SAY(54, value, size, which, effect, call);
  return 0x7700 | (plan[asked_n++ % 64] % 4 != 0);
}
static uint64_t s_array(uint64_t program, uint64_t constant, uint64_t value, uint32_t n, uint32_t rows, uint32_t f) {
  SAY(55, program, constant, value, n, rows, f);
  return 0x7700 | (plan[asked_n++ % 64] % 4 != 0);
}
static void s_wrong(uint64_t format, uint64_t name, uint32_t number) {
  // (a third argument where the text asks for one)
  const int has = format == RC_GA(draw_said_kind) || format == RC_GA(draw_said_unknown);
  SAY(56, format, name, has ? number : 0);
}
static void s_says(uint64_t format, uint64_t name) { SAY(57, format, name); }
// a mesh's own (0x1f0, 0x1f8: the streams and the vertices these answer with, put there by the test)
static void s_wait(uint64_t mesh, uint64_t when) { SAY(58, mesh, g32(when + 4)); }
static void s_streams_make(uint64_t drawing, uint64_t mesh, uint64_t to) {
  SAY(59, drawing, mesh, g64(to), g64(drawing + 0x38), g64(drawing + 0x40));
  const uint64_t streams = plan[asked_n++ % 64] % 3 ? g64(mesh + 0x1f0) : 0;
  if (streams) p32(streams + 8, g32(streams + 8) + 1);
  p64(to, streams);
}
static uint64_t s_vertices(uint64_t mesh) { SAY(60, mesh); return g64(mesh + 0x1f8); }
static uint64_t s_copies_parts(uint64_t mesh) { SAY(61, mesh); return 0xbeef00000000ull | plan[asked_n++ % 64] % 4; }
static uint64_t s_copies(uint64_t mesh) { SAY(62, mesh); return 0xbeef00000000ull | plan[asked_n++ % 64] % 100; }

#if defined(__x86_64__)
#define HERE 1
static uint64_t s_property(uint64_t object, uint32_t kind) {
  SAY(33, object, kind);
  return plan[kind] % 4 ? g64(object + 0x20) : 0;
}
static uint64_t s_shadow(void) { SAY(35, 0); return g64(RC_GA(draw_renderer)) + 0x300; }
static void s_room(uint64_t at, uint32_t n) { SAY(36, at, n); }
static void s_name_copy(uint64_t to, uint64_t from) { p64(to, g64(from)); }
static uint64_t s_name_there(uint64_t at) { return g64(at) != 0; }
static uint64_t s_name_text(uint64_t at) { return g64(at); }
static void s_name_end(uint64_t at) { (void)at; }
static uint64_t t_named(uint64_t program, uint64_t name) {
  SAY(24, program, name);
  return plan[asked_n++ % 64] % 3 ? 0x940 : 0;
}
static void in_place(uint64_t at, const void *fn) {
  const uint64_t page = at & ~4095ull;
  uint8_t code[14] = {0xff, 0x25, 0, 0, 0, 0};
  memcpy(code + 6, &fn, 8);
  if (mprotect((void *)(uintptr_t)page, 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) perror("mprotect"), exit(2);
  memcpy((void *)(uintptr_t)at, code, sizeof code);
}
static void stand_in(void) {
  in_place(RC_GA(draw_texture_ready), s_ready);
  in_place(RC_GA(draw_texture_name_make), s_name_make);
  in_place(RC_GA(draw_buffer_send), s_buffer_send);
  in_place(RC_GA(draw_constant_kind1), s_kind1);
  in_place(RC_GA(draw_constant_kind3), s_kind3);
  in_place(RC_GA(draw_constant_kind4), s_kind4);
  in_place(RC_GA(draw_constant_kind5), s_kind5);
  in_place(RC_GA(draw_effect_find), s_effect);
  in_place(RC_GA(draw_effect_value), s_effect_value);
  in_place(RC_GA(draw_constants_array_set), s_array);
  in_place(RC_GA(draw_says_wrong), s_wrong);
  in_place(RC_GA(draw_says), s_says);
  in_place(RC_GA(draw_mesh_wait), s_wait);
  in_place(RC_GA(draw_mesh_streams_make), s_streams_make);
  in_place(RC_GA(draw_mesh_vertices), s_vertices);
  in_place(RC_GA(draw_mesh_copies_parts), s_copies_parts);
  in_place(RC_GA(draw_mesh_copies), s_copies);
  // what draw_stage_texture and a constant's first use call, which the native leaves to the game's own function
  in_place(RC_A(0x100e3b1b0), s_property);
  in_place(RC_A(0x100ec6fb0), s_shadow);
  in_place(RC_A(0x1010ff9c0), s_room);
  in_place(RC_A(0x1012e23a0), s_name_copy);
  in_place(RC_A(0x1012e2490), s_name_copy);
  in_place(RC_A(0x1012e2510), s_name_there);
  in_place(RC_A(0x1012e2480), s_name_text);
  in_place(RC_A(0x1012e23e0), s_name_end);
  p64(RC_A(0x1017e9068), (uint64_t)(uintptr_t)t_named);
}
#else
#define HERE 0
// (the game's own on x86-64, 0x1011103a0, whose answers this one is held to with the rest: no list grows here)
static void s_state_put(uint64_t states, uint32_t which, uint64_t value) {
  uint32_t n = g32(states + 0x14), kept = g32(states + 0x24);
  const uint64_t list = g64(states + 8), other = g64(states + 0x18);
  for (uint32_t i = 0; i < n; i++)
    if (g32(list + 8 * i + 4) == which) return p32(list + 8 * i, g32(value));
  p32(list + 8 * n, g32(value)), p32(list + 8 * n + 4, which);
  p32(states + 0x14, n + 1);
  for (uint32_t i = 0; i < kept; i++)
    if (g32(other + 8 * i + 4) == which) {
      p32(other + 8 * i, g32(value)), p32(states + 0x24, kept - 1);
      return p64(other + 8 * i, g64(other + 8 * (uint64_t)(kept - 1)));
    }
}
#define GIVEN(name, call) \
  static void name(rc_ctx *c) { const uint64_t *r = c->r; call; c->r[4] += 8; }
GIVEN(c_ready, c->r[0] = s_ready(r[7]))
GIVEN(c_name_make, s_name_make(r[7]))
GIVEN(c_buffer_send, s_buffer_send(r[7]))
GIVEN(c_state_put, s_state_put(r[7], (uint32_t)r[6], r[2]))
GIVEN(c_kind1, c->r[0] = s_kind1(r[7], r[6], r[2], r[1]))
GIVEN(c_kind3, c->r[0] = s_kind3(r[7], r[6], r[2], r[1], r[8], r[9]))
GIVEN(c_kind4, c->r[0] = s_kind4(r[7], r[6], r[2], r[1]))
GIVEN(c_kind5, c->r[0] = s_kind5(r[7], r[6], r[2], r[1]))
GIVEN(c_effect, c->r[0] = s_effect(r[7], (uint32_t)r[6], (uint32_t)r[2]))
GIVEN(c_effect_value, c->r[0] = s_effect_value(r[7], (uint32_t)r[6], (uint32_t)r[2], r[1], r[8]))
GIVEN(c_array, c->r[0] = s_array(r[7], r[6], r[2], (uint32_t)r[1], (uint32_t)r[8], (uint32_t)r[9]))
GIVEN(c_wrong, s_wrong(r[7], r[6], (uint32_t)r[2]))
GIVEN(c_says, s_says(r[7], r[6]))
GIVEN(c_wait, s_wait(r[7], r[6]))
GIVEN(c_streams_make, s_streams_make(r[7], r[6], r[2]))
GIVEN(c_vertices, c->r[0] = s_vertices(r[7]))
GIVEN(c_copies_parts, c->r[0] = s_copies_parts(r[7]))
GIVEN(c_copies, c->r[0] = s_copies(r[7]))
static void stand_in(void) {
  static uint32_t place[(0x101400000 - 0x100000000) / 16];
  static const struct { uint64_t at; rc_fn fn; } of[] = {
      {RC_ADDR(draw_texture_ready), c_ready}, {RC_ADDR(draw_texture_name_make), c_name_make},
      {RC_ADDR(draw_buffer_send), c_buffer_send}, {RC_ADDR(draw_sampler_state_put), c_state_put},
      {RC_ADDR(draw_constant_kind1), c_kind1}, {RC_ADDR(draw_constant_kind3), c_kind3},
      {RC_ADDR(draw_constant_kind4), c_kind4}, {RC_ADDR(draw_constant_kind5), c_kind5},
      {RC_ADDR(draw_effect_find), c_effect}, {RC_ADDR(draw_effect_value), c_effect_value},
      {RC_ADDR(draw_constants_array_set), c_array}, {RC_ADDR(draw_says_wrong), c_wrong},
      {RC_ADDR(draw_says), c_says}, {RC_ADDR(draw_mesh_wait), c_wait},
      {RC_ADDR(draw_mesh_streams_make), c_streams_make}, {RC_ADDR(draw_mesh_vertices), c_vertices},
      {RC_ADDR(draw_mesh_copies_parts), c_copies_parts}, {RC_ADDR(draw_mesh_copies), c_copies}};
  const int n = sizeof of / sizeof *of;
  uint64_t first = ~0ull;
  for (int i = 0; i < n; i++) if ((uint64_t)(uintptr_t)of[i].fn < first) first = (uint64_t)(uintptr_t)of[i].fn;
  for (int i = 0; i < n; i++)
    place[(of[i].at - 0x100000000) / 16] =
        (uint32_t)(16 | (of[i].at & 15)) << 27 | (uint32_t)(((uint64_t)(uintptr_t)of[i].fn - first) >> 2);
  rc_disp.tab = place, rc_disp.fbase = first, rc_disp.lo = RC_A(0x100000000), rc_disp.n = sizeof place / 4;
}
#endif

// --- methods --------------------------------------------------------------------------------------------------------
static void m_renderer(uint64_t self) {
  SAY(40, self);
  if (!(plan[asked_n++ % 64] % 7)) p64(RC_GA(draw_renderer), 0);
}
static void m_free(uint64_t self) { SAY(41, self, g32(self + 8)); }
static uint64_t m_stride(uint64_t self) { SAY(42, self); return 0xdead00000000ull | g32(self + 0x50); }
static uint64_t shown_self;
static uint64_t m_asked(uint64_t self, uint64_t id, uint64_t bound) {
  SAY(43, self, g64(id), bound);
  const uint64_t p = plan[asked_n++ % 64];
  // the lists grow under it
  const uint64_t first = g64(shown_self + 0x140), end = g64(shown_self + 0x148);
  const uint64_t second = g64(shown_self + 0x158), second_end = g64(shown_self + 0x160);
  if (!(p % 11) && end - first < 12 * 8) p64(shown_self + 0x148, end + 16);
  if (!(p % 13) && second_end - second < 12 * 8) p64(shown_self + 0x160, second_end + 16);
  return 0xabcd00 | !(p % 9);
}
static uint64_t m_effect_map(uint64_t self, uint64_t object, uint32_t n) {
  SAY(44, self, object, n);
  return g64(self + 0x70);
}

static uint64_t m_value_set(uint64_t self, uint64_t call, uint32_t which, uint64_t program, uint64_t constant) {
  SAY(which);
  return one_kind(45, self, program, constant, call);
}

// --- a case ---------------------------------------------------------------------------------------------------------
// a shader's: what each is given is on its caller's stack, so what it holds is told, not where it is
static uint64_t meshes;  // the list that is drawn
static uint64_t m_given(uint64_t which, uint64_t self, uint64_t call) {
  SAY(which, self, g64(call), g64(call + 0x10), g64(call + 0x18), g64(call + 0x28), g64(call + 0x30), g32(call + 0x38));
  const uint64_t sphere = g64(call + 8), place = g64(call + 0x20);
  SAY(g64(sphere), g64(sphere + 8), RAW(g32(sphere + 16)));
  for (int i = 0; i < 56; i += 8) say(g64(place + (uint64_t)i));
  SAY(g32(RC_GA(draw_index_buffer_bound)));
  return plan[asked_n++ % 64];
}
static uint64_t m_before(uint64_t s, uint64_t call) {
  return 0xfeed00000000ull | (m_given(70, s, call) % 5 == 0) * 256;
}
static void m_states(uint64_t s, uint64_t call) { m_given(71, s, call); }
static uint64_t m_first_pass(uint64_t s) { SAY(72, s); return 0xfeed00000000ull | plan[asked_n++ % 64] % 4; }
static void m_pass(uint64_t s, uint64_t call) { m_given(73, s, call); }
static void m_pass_too(uint64_t s, uint64_t call) { m_given(74, s, call); }
static void m_part(uint64_t s, uint64_t call) { m_given(75, s, call); }
static void m_part_streams(uint64_t s, uint64_t call) { m_given(76, s, call); }
static void m_after_part(uint64_t s, uint64_t call) { m_given(77, s, call); }
static void m_after_pass(uint64_t s, uint64_t call) { m_given(78, s, call); }
static uint64_t m_next_pass(uint64_t s) {
  SAY(79, s);
  const int more = plan[asked_n++ % 64] % 3 == 0 && asked_n < 600;  // (the answers come round again)
  return 0xfeed00000000ull | (uint64_t)more * 256;
}
static void m_after_mesh(uint64_t s, uint64_t call) {
  const uint64_t p = m_given(80, s, call);
  if (!(p % 13)) p32(meshes + 8, p / 13 % 7);  // the list is another length under it
}
static void m_extra(uint64_t self) { SAY(81, self); }

#define KEPT_AT RC_A(0x101920a50)
#define KEPT 0x740  // to the samplers' end
#define OWN 0x10191d3d0  // from the renderer to draw_sizes_checked: all of the image's data the test writes
#define OWN_END 0x101921810
#define TABLES 0xc0  // draw_wraps_across to draw_filters_large
static uint64_t args[8];
static int nargs, whole;  // whole: arm64 has all of what the native function calls
static uint64_t chance(uint32_t n, uint64_t v) { return busy_rnd(n) ? v : 0; }
static uint64_t rare(uint32_t n, uint64_t v) { return busy_rnd(n) ? 0 : v; }

static void start(void) {
  memset(pool, 0, POOL);
  memset(&now, 0, sizeof now);
  used = 0, asked_n = 0, whole = 1;
  for (int i = 0; i < 64; i++) plan[i] = busy_rnd(0) >> 8;
  // the engine's record of GL's states, what forces them, and the sampler states
  for (uint32_t i = 0; i < KEPT; i += 4) p32(KEPT_AT + i, busy_rnd(0));
  // the clamp modes and filters by GL's names, which the game's initializers write as it starts: there on x86-64 alone
  for (uint32_t i = 0; i < TABLES; i += 4) p32(RC_GA(draw_wraps_across) + i, 0x2600 + busy_rnd(0x400));
  p32(RC_GA(draw_blend_forced), rare(4, 1));
  p8(RC_GA(draw_stencil_there), chance(4, busy_rnd(255) + 1));
  p32(RC_GA(draw_sizes_checked), busy_rnd(2));
  const uint64_t renderer = make(0x500);
  p64(renderer, (uint64_t)(uintptr_t)tables);
  p16(renderer + 0x208, busy_rnd(20));
  p64(RC_GA(draw_renderer), renderer);
}
static uint64_t texture(int ready) {
  const uint64_t t = make(0x80), data = make(0x80), gl = make(0x50);
  p64(t + 0x50, data);
  p64(t + 0x48, ready ? data : 0);
  p32(data + 0x28, busy_rnd(6) ? 1u << busy_rnd(12) : busy_rnd(700));
  p32(data + 0x2c, busy_rnd(6) ? 1u << busy_rnd(12) : busy_rnd(700));
  p64(data + 0x78, gl);
  p32(gl + 0x20, busy_rnd(8));
  p32(gl + 0x24, busy_rnd(4));
  p32(gl + 0x48, busy_rnd(5) ? 0x400 + busy_rnd(50) : 0xffffffff);
  return t;
}
static int all_ready;
static uint64_t map(void) {
  const uint64_t m = make(0x20);
  p16(m + 8, busy_rnd(0));
  p16(m + 10, busy_rnd(20));
  const int ready = busy_rnd(6) || all_ready;
  if (busy_rnd(12)) p64(m + 0x10, texture(ready));
  return m;
}
static void sampler_states(uint64_t at) {
  static const uint32_t offs[2][3] = {{8, 0x10, 0x14}, {0x18, 0x20, 0x24}};
  uint32_t there = (uint32_t)busy_rnd(0);
  for (int k = 0; k < 2; k++) {
    const uint64_t list = make(16 * 8);
    uint32_t n = 0;
    for (uint32_t w = 0; w < 5; w++) {
      const uint32_t which = (w * 3 + 1 + (uint32_t)k) % 5;
      if ((there >> which & 1) == (uint32_t)k || !busy_rnd(5)) continue;
      p32(list + 8 * n, busy_rnd(0)), p32(list + 8 * n + 4, which), n++;
    }
    p64(at + offs[k][0], list), p32(at + offs[k][1], 16), p32(at + offs[k][2], n);
  }
}

static void c_constant(void) {
  const uint64_t program = make(0x40), constant = make(0x80), handle = make(16);
  p32(program + 0xc, rare(2, 1 + busy_rnd(3)));
  p64(program + 0x28, 0x700 + busy_rnd(2));
  p64(constant + 0x50, busy_rnd(9) ? g64(program + 0x28) : 0x702);
  p64(constant + 0x60, handle);
  p16(constant + 0x6a, chance(9, 1));
  p64(constant + 0x10, 0x801), p64(constant + 0x30, chance(2, 0x802));
  p64(handle, chance(7, 0x900 + busy_rnd(9)));
  if (!busy_rnd(9)) p64(RC_GA(draw_renderer), 0);
  whole = g64(program + 0x28) == g64(constant + 0x50) && g32(constant + 0x68) >> 16;
  args[0] = program, args[1] = constant, args[2] = 0xa00 + busy_rnd(50), args[3] = busy_rnd(7) | 0x100000000ull;
  nargs = 4;
}
static void c_constants(void) {
  static const uint8_t kinds[16] = {1, 2, 2, 2, 3, 4, 5, 6, 6, 6, 6, 6, 6, 0, 7, 15};
  const uint64_t constants = make(0x90), call = make(0x40), program = make(0x40), effects = make(0x110);
  const uint64_t defined = make(16), values = make(0x24 * 8), about = RC_GA(draw_effect_values);
  // (the tables are the initializers' again)
  for (uint32_t i = 0; i < 3; i++) p32(RC_GA(draw_constant_groups) + 4 * i, 1u << i);
  for (uint32_t i = 0; i < 256; i++) p32(RC_GA(draw_effect_kinds) + 4 * (i & 15), i & 3);
  for (uint32_t i = 0; i < 36; i++) p32(about + 12 * i + 4, 1 + busy_rnd(4)), p32(about + 12 * i + 8, chance(9, 1));
  p8(RC_GA(draw_effect_missing_said), busy_rnd(2));
  p64(RC_GA(draw_values_defined), defined), p64(defined + 8, values);
  for (int i = 0; i < 0x24; i++) p64(values + 8 * i, (uint64_t)(uintptr_t)(tables + 56));
  p32(program + 0xc, busy_rnd(2)), p64(program + 0x28, 0x700);
  p64(call + 0x10, effects), p64(effects + 0x100, chance(4, effects));
  p32(call + 0x34, rare(4, 1)), p32(call + 0x38, busy_rnd(8));
  for (int g = 0; g < 3; g++) {
    const uint64_t list = make(6 * 8);
    p64(constants + 0x30 + 24 * g, list), p16(constants + 0x3c + 24 * g, busy_rnd(7));
    for (int i = 0; i < 6; i++) {
      const uint64_t v = make(0x80), handle = make(16);
      if (!busy_rnd(12)) continue;
      p64(list + 8 * i, v);
      p64(v + 0x10, 0x801);
      const uint64_t kind = kinds[busy_rnd(16)], many = busy_rnd(5), low = busy_rnd(0x24);
      p32(v + 0x18, (kind == 6 ? many << 16 : 0) | low);
      if (kind == 6 && !busy_rnd(20)) p32(v + 0x18, 0x40);  // past the table's end: its last
      const uint64_t which = busy_rnd(6), rest = busy_rnd(256);
      p32(v + 0x1c, kind << 28 | which << 8 | rest);
      p32(v + 0x20, busy_rnd(2));
      p32(v + 0x24, busy_rnd(3) ? busy_rnd(9) : 0xffffffff);
      p64(v + 0x30, chance(3, 0x802));
      p64(v + 0x50, 0x700), p64(v + 0x60, handle), p16(v + 0x6a, 1), p64(handle, chance(5, 0x900 + busy_rnd(9)));
      if (kind == 6 && !busy_rnd(30)) p16(v + 0x6a, 0), whole = 0;  // not looked up yet
    }
  }
  args[0] = constants, args[1] = call, args[2] = program, args[3] = 0xff00 | busy_rnd(256), nargs = 4;
}
static void c_states(void) {
  static const uint32_t offs[5] = {0x10, 0x18, 0x48, 0x60, 0x68};
  const uint64_t renderer = g64(RC_GA(draw_renderer)), states = make(0x70), first = make(16);
  p64(renderer + 0x498, first);
  p8(first, chance(2, busy_rnd(256)));
  for (int i = 0; i < 5; i++) {
    const uint64_t s = make(0x50);
    p16(s + 0x3c, busy_rnd(0));
    p32(s + 0x3e, busy_rnd(0));
    p32(s + 0x40, busy_rnd(0));
    p32(s + 0x44, busy_rnd(0));
    p64(states + offs[i], s);
  }
  args[0] = renderer, args[1] = states, nargs = 2;
}
static void c_shown(void) {
  const uint64_t self = make(0x230), asked = make(16), owner = make(0xb0);
  shown_self = self;
  p64(asked, (uint64_t)(uintptr_t)(tables + 40));
  p64(owner + 0xa0, 0x1234);
  const uint64_t first = make(14 * 8), second = make(14 * 8), there = make(14 * 8);
  const uint32_t n = (uint32_t)busy_rnd(7), m = (uint32_t)busy_rnd(7);
  for (int i = 0; i < 28; i++) {
    const uint64_t thing = make(0x80);
    p8(thing + 0x70, busy_rnd(256));
    p64(thing + 0x38, owner);
    p64((i < 14 ? first : second) + 8 * (i % 14), thing);
    if (i < 14) p64(there + 8 * i, busy_rnd(2));
  }
  p64(self + 0x140, first), p64(self + 0x148, first + 8 * n);
  p64(self + 0x158, second), p64(self + 0x160, second + 8 * m);
  p64(self + 0x220, there);
  args[0] = self, args[1] = asked, nargs = 2;
}
static uint64_t mesh_states(void) {
  const uint64_t states = make(0x70), textures = make(0x60), maps = make(12 * 8), shader_maps = make(0x20);
  const uint64_t more = make(4 * 8);
  p64(states + 0x50, textures);
  p64(textures + 0x48, maps);
  p16(textures + 0x52, 8 + busy_rnd(5));
  for (int i = 0; i < 12; i++) if (busy_rnd(5)) p64(maps + 8 * i, map());
  if (busy_rnd(5)) p64(textures + 0x58, shader_maps);
  p64(shader_maps + 8, more);
  p16(shader_maps + 0x12, busy_rnd(5));
  for (int i = 0; i < 4; i++) if (busy_rnd(5)) p64(more + 8 * i, map());
  return states;
}
static uint32_t map_number(int with_states) {
  // (one number a statement: the order within one is the compiler's own)
  const uint32_t kind = (uint32_t)busy_rnd(12), n = (uint32_t)busy_rnd(5), use = (uint32_t)busy_rnd(12);
  const uint32_t more = (uint32_t)busy_rnd(3);
  if (!kind) return 0;
  if (kind < 4) return 0x1000000 | n | use << 20;
  if (kind < 7) return 0x2000000 | n | use << 20;
  if (kind > 7) return use << 20 | n | (more & 1) << 28;
  if (with_states) whole = 0;  // the game's own function's
  return (3 + more) << 24 | n | use << 20;
}
static void c_stages(int with_states) {
  const uint64_t shader = make(0xd0), call = make(0x40), object = make(0x40), effects = make(0x140);
  const uint64_t passes = make(3 * 8);
  all_ready = busy_rnd(6) != 0;
  if (with_states && !all_ready) whole = 0;  // a texture GL doesn't have yet is the game's own function's too
  p64(call + 0x18, mesh_states());
  // an effect's texture, a light's: for the game's own function
  const uint64_t effect = make(0x160), property = make(0x50), lit = make(0x20);
  p64(call, object), p64(call + 0x10, effects), p64(object + 0x20, property);
  p64(effects + 0x100, effect), p64(effect + 0x138, (uint64_t)(uintptr_t)(tables + 48));
  tables[48 + 0x70 / 8] = map();
  p64(property + 0x40, lit), p64(lit + 0x10, texture(1)), p64(lit + 0x18, texture(1));
  p64(shader + 0xb8, passes);
  p16(shader + 0xc2, busy_rnd(4));
  for (int i = 0; i < 3; i++) {
    if (!busy_rnd(8)) continue;
    const uint64_t pass = make(0x40), stages = make(4 * 8);
    p64(passes + 8 * i, pass), p64(pass + 0x28, stages);
    p32(pass + 0x1c, busy_rnd(5)), p16(pass + 0x32, 1 + busy_rnd(4));
    for (int k = 0; k < 4; k++) {
      if (!busy_rnd(8)) continue;
      const uint64_t stage = make(0x60);
      p64(stages + 8 * k, stage);
      p64(stage, (uint64_t)(uintptr_t)(tables + 32));
      p32(stage + 8, chance(9, 1 + busy_rnd(5)));
      p64(stage + 0x10, 0xb00);
      p32(stage + 0x18, map_number(with_states));
      const uint64_t source = busy_rnd(5), number = busy_rnd(3);
      if (!busy_rnd(25)) p16(stage + 0x58, (2 + source) << 8 | number), whole = 0;
      sampler_states(stage + 0x30);
    }
  }
  args[0] = shader, args[1] = call, nargs = 2;
}
static void c_stages_with(void) { c_stages(1); }
static void c_stages_alone(void) { c_stages(0); }
static void c_bind(void) {
  const uint64_t stage = make(0x60);
  const int ready = busy_rnd(6) != 0;
  if (busy_rnd(15)) p64(stage + 0x10, texture(ready));
  p64(stage + 0x20, chance(15, 0xc00 + busy_rnd(9)));
  p32(stage + 0x28, 0x84c0 + busy_rnd(16));
  sampler_states(stage + 0x30);
  args[0] = stage, nargs = 1;
}
static void c_streams(void) {
  const uint64_t shader = make(0xb0), call = make(0x40), mesh = make(0x200), streams = make(0x20);
  const uint64_t layouts = make(4 * 16);
  const uint64_t list = make(5 * 8), parts = make(16), ranges = make(8 * 8);
  uint64_t buffer[3];
  for (int i = 0; i < 3; i++) {
    const uint64_t b = buffer[i] = make(0x80);
    p64(b, (uint64_t)(uintptr_t)(tables + 8));
    p64(b + 0x30, ranges);
    p32(b + 0x50, busy_rnd(20) ? 4 * busy_rnd(20) : busy_rnd(0));
    p8(b + 0x60, busy_rnd(256)), p8(b + 0x64, rare(4, 1 + busy_rnd(255)));
    p32(b + 0x68, chance(6, 0x600 + busy_rnd(3)));
    p8(b + 0x6c, rare(3, 1 + busy_rnd(255)));
  }
  for (int i = 0; i < 8; i++) {
    p16(parts + 2 * i, busy_rnd(8));
    p32(ranges + 8 * i, busy_rnd(9) ? busy_rnd(5000) : busy_rnd(0));
  }
  for (int i = 0; i < 5; i++) {
    const uint64_t s = make(0x30);
    p64(list + 8 * i, s), p64(s + 8, buffer[busy_rnd(3)]), p64(s + 0x10, parts), p8(s + 0x20, chance(2, busy_rnd(256)));
  }
  p64(call, mesh), p64(call + 0x28, streams), p32(call + 0x34, busy_rnd(8));
  p64(mesh + 0x168, list), p8(mesh + 0x1e0, chance(2, busy_rnd(256)));
  p64(streams + 0x18, layouts), p32(shader + 0xa0, busy_rnd(4));
  for (int i = 0; i < 4; i++) {
    const uint32_t n = (uint32_t)busy_rnd(6);
    const uint64_t elements = make(6 * 32);
    for (uint32_t k = 0; k < 6; k++) {
      const uint64_t e = elements + 32 * k;
      p32(e, busy_rnd(5)), p32(e + 4, busy_rnd(9) ? busy_rnd(64) : busy_rnd(0)), p32(e + 8, 0x1400 + busy_rnd(16));
      p8(e + 12, busy_rnd(256)), p8(e + 13, busy_rnd(256)), p64(e + 16, 0xd00 + busy_rnd(16));
    }
    p64(layouts + 16 * i, elements), p16(layouts + 16 * i + 8, n);
  }
  p32(RC_GA(draw_buffer_bound), 0x600 + busy_rnd(3));
  args[0] = shader, args[1] = call, nargs = 2;
}

static void c_meshes(void) {
  const uint64_t shader = make(0x20), list = make(0x10), all = make(6 * 8), drawing = make(0x60);
  const uint64_t parts = make(16), ranges = make(8 * 8), format[2] = {make(16), make(16)};
  uint64_t buffer[4], stream[4], held[3], states[2] = {make(16), make(16)}, extra[3];
  p32(format[0] + 4, 0x10215), p32(format[1] + 4, 0x10215 + 1 + busy_rnd(9));
  for (int i = 0; i < 8; i++) p16(parts + 2 * i, busy_rnd(8)), p64(ranges + 8 * i, busy_rnd(0));
  for (int i = 0; i < 4; i++) {
    const uint64_t b = buffer[i] = make(0x80), s = stream[i] = make(0x30);
    p64(b, (uint64_t)(uintptr_t)(tables + 8));
    p64(b + 0x30, ranges), p64(b + 0x40, format[busy_rnd(2)]);
    p32(b + 0x50, busy_rnd(20) ? 4 * busy_rnd(20) : busy_rnd(0));
    p32(b + 0x5c, chance(2, busy_rnd(3))), p8(b + 0x60, busy_rnd(256));
    p32(b + 0x68, chance(6, 0x600 + busy_rnd(3)));
    p8(b + 0x6c, rare(3, 1 + busy_rnd(255)));
    p64(s + 8, b), p64(s + 0x10, parts);
  }
  for (int i = 0; i < 3; i++) {
    held[i] = make(0x20), extra[i] = make(0x50);
    p64(held[i], (uint64_t)(uintptr_t)(tables + 112));
    p32(held[i] + 8, chance(3, 1 + busy_rnd(3)));  // (0: this mesh's is the last hold of it)
    p64(extra[i], (uint64_t)(uintptr_t)(tables + 84));
    if (i) p64(extra[i] + 0x48, extra[i - 1]);
  }
  for (int i = 0; i < 6; i++) {
    const uint64_t m = make(0x200), shaders = make(2 * 0x58 + 8), streams = make(4 * 8);
    p64(all + 8 * i, m);
    if (!busy_rnd(3)) p64(m + 0x28, extra[busy_rnd(3)]);
    for (uint32_t k = 0x4c; k < 0x60; k += 4) p32(m + k, busy_rnd(0));
    for (uint32_t k = 0xac; k < 0xe4; k += 4) p32(m + k, busy_rnd(0));
    p64(m + 0x128, chance(5, states[0] + 8)), p64(m + 0x130, chance(5, states[busy_rnd(4) == 0]));
    p64(m + 0x138, shaders), p32(m + 0x144, busy_rnd(3)), p32(m + 0x148, busy_rnd(2));
    for (int k = 0; k < 2; k++) p64(shaders + 0x58 * k + 0x20, chance(4, held[busy_rnd(3)]));
    if (!busy_rnd(9)) p64(m + 0x138, 0), p32(m + 0x148, 0);
    p64(m + 0x168, streams), p32(m + 0x174, busy_rnd(5)), p8(m + 0x1e0, rare(2, 1 + busy_rnd(255)));
    for (int k = 0; k < 4; k++) p64(streams + 8 * k, stream[busy_rnd(4)]);
    p32(m + 0x1e4, busy_rnd(4)), p16(m + 0x1ec, busy_rnd(4));
    p64(m + 0x1f0, held[busy_rnd(3)]), p64(m + 0x1f8, stream[busy_rnd(4)]);
  }
  p64(shader, (uint64_t)(uintptr_t)(tables + 64));
  p64(list, all), p32(list + 8, busy_rnd(6));
  p64(RC_GA(draw_drawing), drawing);
  p32(RC_GA(draw_index_buffer_bound), chance(3, 0x600 + busy_rnd(3)));
  meshes = list;
  args[0] = shader, args[1] = list, nargs = 2;
}

// What a run leaves behind it. what: which bits of the answer the function promises (0: none)
static void done(uint64_t answer, uint64_t what) {
  uint64_t a = 0xcbf29ce484222325ull, b = a;
  for (uint32_t i = 0; i < used; i += 8) SUM(a, plain(g64((uint64_t)(uintptr_t)pool + i)));
  for (uint32_t i = 0; i < KEPT; i += 8) SUM(b, plain(g64(KEPT_AT + i)));
  now.answer = answer & what, now.block = a, now.kept = b ^ plain(g64(RC_GA(draw_renderer)));
}
static int cases_n, left_out;
static void hold(const char *name, uint64_t addr, rc_fn native, void (*build)(void), uint64_t what, int times) {
  const char *mode = getenv("RS_NATIVE_DRAWING");
  const int twice = mode && !strcmp(mode, "check") && !strncmp(name, "draw_stages_textures", 20);
  uint64_t longest = 0, all = 0;
  for (int t = 0; t < times; t++) {
    const uint64_t seed = busy_seed;
    uint64_t out[4];
    start(), build();
    const uint64_t after = busy_seed;
    busy_game(addr, args, nargs, 0, 0, out);
    done(out[0], what);
    result games = now;
    busy_answer(&games, sizeof games);
    if (games.n > longest) longest = games.n;
    all += games.n;
    if (!whole && !HERE) {
      left_out++;
      continue;
    }
    busy_seed = seed;
    start(), build();
    busy_native(native, args, nargs, 0, 0, out);
    done(out[0], what);
    cases_n++;
    // (compared, the stages' two go twice, the native one and then the game's own, and call up to twice: there what
    // they leave behind is held alone)
    if (twice && now.n >= games.n) now.n = games.n, now.said = games.said;
    BUSY_CHECK(!memcmp(&games, &now, sizeof now),
               "%s, case %d: the same answer %d, block %d, states kept %d, calls %d (%d numbers and %d)", name, t,
               games.answer == now.answer, games.block == now.block, games.kept == now.kept, games.said == now.said,
               (int)games.n, (int)now.n);
    busy_seed = after;
  }
  BUSY_CHECK(longest > 3, "%s: nothing is called in any case", name);
  printf("  %s: %d cases, %d numbers given to what it calls, %d at most in one\n", name, times, (int)all, (int)longest);
}

void RC_FN(draw_constant_set)(rc_ctx *c);
void RC_FN(draw_constants_set)(rc_ctx *c);
void RC_FN(draw_states_set)(rc_ctx *c);
void RC_FN(draw_any_shown)(rc_ctx *c);
void RC_FN(draw_stages_textures)(rc_ctx *c);
void RC_FN(draw_stages_textures_alone)(rc_ctx *c);
void RC_FN(draw_texture_bind)(rc_ctx *c);
void RC_FN(draw_streams_set)(rc_ctx *c);
void RC_FN(draw_meshes)(rc_ctx *c);

static void run(void) {
  pool_make();
  // (the game's own code runs once more as the test ends: what is written of its own is put back)
  static uint8_t was[OWN_END - OWN];
  memcpy(was, (void *)(uintptr_t)RC_A(OWN), sizeof was);
#define SLOT(name, fn) p64(RC_GA(name), (uint64_t)(uintptr_t)(fn));
  SLOTS(SLOT)
  stand_in();
  tables[RC_SLOT(draw_renderer_constants)] = (uint64_t)(uintptr_t)m_renderer;
  tables[8 + RC_SLOT(draw_buffer_stride)] = (uint64_t)(uintptr_t)m_stride;
  tables[32 + RC_SLOT(draw_stage_free)] = (uint64_t)(uintptr_t)m_free;
  tables[56] = (uint64_t)(uintptr_t)(tables + 56 - RC_SLOT(draw_value_set) + 1);  // (an object and its vtable in one)
  tables[57] = (uint64_t)(uintptr_t)m_value_set;
  tables[40] = (uint64_t)(uintptr_t)m_asked;
  void *const shaders[] = {m_before, m_states, m_first_pass, m_pass, m_pass_too, m_part, m_part_streams, m_after_part,
                           m_after_pass, m_next_pass, m_after_mesh};  // (from the seventh)
  for (int i = 0; i < 11; i++) tables[64 + RC_SLOT(draw_shader_before) + i] = (uint64_t)(uintptr_t)shaders[i];
  tables[84 + RC_SLOT(draw_extra_before)] = (uint64_t)(uintptr_t)m_extra;
  tables[112 + 2] = (uint64_t)(uintptr_t)m_free;
  tables[48 + 0x68 / 8] = (uint64_t)(uintptr_t)m_effect_map;
#define HOLD(name, build, what, times) hold(#name, RC_ADDR(name), RC_FN(name), build, what, times)
  HOLD(draw_constant_set, c_constant, 0xff, 3000);
  HOLD(draw_constants_set, c_constants, ~0ull, 5000);
  HOLD(draw_states_set, c_states, 0, 4000);
  HOLD(draw_any_shown, c_shown, 0xff, 3000);
  HOLD(draw_stages_textures, c_stages_with, ~0ull, 4000);
  HOLD(draw_stages_textures_alone, c_stages_alone, ~0ull, 3000);
  HOLD(draw_texture_bind, c_bind, 0xff, 3000);
  HOLD(draw_streams_set, c_streams, ~0ull, 3000);
  HOLD(draw_meshes, c_meshes, 0, 5000);
  memcpy((void *)(uintptr_t)RC_A(OWN), was, sizeof was);
  printf("the drawing: %d cases", cases_n);
  if (left_out) printf(", %d more are the game's own function's and were not run here", left_out);
  printf("\n");
}

int main(int argc, char **argv, char **envp) { return busy_main("the drawing", run, argc, argv, envp); }
