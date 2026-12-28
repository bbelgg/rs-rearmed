// Override module `passes`: more of the Mac game's drawing, native, on Linux (drawing_glue.c has the most of it, and
// busy.h the switch, RS_NATIVE_DRAWING): what is seen drawn mesh by mesh, a mesh's place given to the renderer, and
// what a pass of a shader sets before it: its states, its textures and its programs' constants. The counterpart of
// Learn & Play's mesh_drawn, mesh_place_set, renderer_place_set, state_group_set, pass_textures_set and
// pass_programs_set (win-x86/shims/win32_draw.c, win32_render.c), which hand all of it to Direct3D. Here a state is set
// by a function of the engine's, a texture by draw_texture_bind and a constant by draw_constants_set, which are native
// in drawing_glue.c.
//
// =check: a place is worked out both ways and compared; the rest calls GL, which can't be done twice, so there the
// game's own does it.
//
// Memory order: busy.h's, busy_enter and busy_leave stand around each function and around every call.
#include "busy_at.h"
#include "rc_ov.h"

static busy_part part = {"RS_NATIVE_DRAWING", "the drawing's passes", -1};
#define WALK(name)                                                                             \
  static uint64_t name##_both(rc_ctx *c, const uint64_t a[6]) { return name##_own(c, a); }     \
  BUSY_PLAIN(name, part)

// --- where a mesh stands --------------------------------------------------------------------------------------------
// A place in the world (thirteen floats after a word: a turn of nine, a place, a size) as the matrix of sixteen that
// the shaders take: its turn's columns with the size in them, then its place
static inline void place_put(uint64_t to, uint64_t place) {
  const float *t = P(place + 4), size = t[12];
  float m[16];
  for (int k = 0; k < 3; k++) {
    for (int i = 0; i < 3; i++) m[4 * k + i] = t[3 * i + k] * size;
    m[4 * k + 3] = 0;
  }
  memcpy(m + 12, t + 9, 12), m[15] = 1;
  memcpy(P(to), m, sizeof m);
}
static inline int same_place(uint64_t renderer, uint64_t place) {
  float m[16];
  place_put(G(m), place);
  return same_bits_or_nan(m, P(renderer + RC_OFF(renderer_place)), 16);
}
// (renderer, place, one that isn't looked at)
BUSY_PLAIN_OWN(renderer_place_set)
static int renderer_place_set_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)c, (void)r;
  return place_put(a[0] + RC_OFF(renderer_place), a[1]), 1;
}
static uint64_t renderer_place_set_both(rc_ctx *c, const uint64_t a[6]) {
  const uint64_t own = renderer_place_set_own(c, a);
  busy_checked(&part, "a mesh's place", same_place(a[0], a[1]));
  return own;
}
BUSY_PLAIN(renderer_place_set, part)
// A shader's, before its first pass. (shader, call)
BUSY_PLAIN_OWN(mesh_place_set)
static int mesh_place_set_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)c;
  *r = 0;
  if (!r32(a[0] + RC_OFF(shader_pass_number)))
    place_put(r64(RC_GA(draw_drawing)) + RC_OFF(renderer_place), r64(a[1] + RC_OFF(draw_call_place)));
  return 1;
}
static uint64_t mesh_place_set_both(rc_ctx *c, const uint64_t a[6]) {
  const uint64_t own = mesh_place_set_own(c, a);
  if (!r32(a[0] + RC_OFF(shader_pass_number)))
    busy_checked(&part, "a mesh's place", same_place(r64(RC_GA(draw_drawing)), r64(a[1] + RC_OFF(draw_call_place))));
  return own;
}
BUSY_PLAIN(mesh_place_set, part)

// --- a pass ---------------------------------------------------------------------------------------------------------
// A list of render states: those it sets, and those it puts back at its end, each {number, value, what sets it, ...}.
// (group)
enum { GROUP_SETS = 8, GROUP_KEEPS = 0x18, GROUP_COUNT = 0xc, STATE_SETTER = 0x10, STATE_SIZE = 0x20 };
static inline void states_set(rc_ctx *c, uint64_t group, uint32_t list, uint64_t from) {
  const uint32_t n = r32(group + list + GROUP_COUNT);
  for (uint32_t k = 0; k < n; k++) {
    const uint64_t state = r64(group + list) + STATE_SIZE * (uint64_t)k;
    call_plain(c, r64(state + STATE_SETTER), from, state, 0, 0, 0);
  }
}
static inline void group_set(rc_ctx *c, uint64_t group) {
  states_set(c, group, GROUP_SETS, FROM(state_group_set));
  states_set(c, group, GROUP_KEEPS, FROM(state_group_set));
}
BUSY_PLAIN_OWN(state_group_set)
static int state_group_set_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  (void)r;
  return group_set(c, a[0]), 1;
}
WALK(state_group_set)

// Its states, and the textures of its stages. (pass) -> whether the last could be
BUSY_PLAIN_OWN(pass_textures_set)
static int pass_textures_set_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t pass = a[0], group = r64(pass + RC_OFF(pass_group));
  if (group) group_set(c, group);
  const uint32_t n = r16(pass + RC_OFF(draw_pass_stage_count));
  *r = 0;
  for (uint32_t k = 0; k < n; k++)
    *r = (uint8_t)call_plain(c, RC_GA(draw_texture_bind), FROM(pass_textures_set),
                             r64(r64(pass + RC_OFF(draw_pass_stages)) + 8 * (uint64_t)k), 0, 0, 0);
  return 1;
}
WALK(pass_textures_set)

// Its programs' constants: there are six kinds of programs, each with the constants it wants. (pass, call)
enum { PROGRAMS = 6 };
BUSY_PLAIN_OWN(pass_programs_set)
static int pass_programs_set_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  for (uint64_t k = 0; k < PROGRAMS; k++) {
    const uint64_t program = r64(a[0] + RC_OFF(pass_programs) + 8 * k);
    const uint64_t constants = program ? r64(a[0] + RC_OFF(pass_constants) + 8 * k) : 0;
    if (constants) call_plain(c, RC_GA(draw_constants_set), FROM(pass_programs_set), constants, a[1], program, 0);
  }
  *r = 0;
  return 1;
}
WALK(pass_programs_set)

// --- a mesh on its own ----------------------------------------------------------------------------------------------
// What is seen is drawn mesh by mesh: each is put into a list of one, which its shader then draws. The mesh has the
// shader, and the streams made for it, with the material it wears; where that isn't so yet, or the material may have
// changed, the game's own makes and asks for it. (renderer, mesh)
enum { ASK_AGAIN = 1, ASKED = 2 };  // mesh_material_asked
BUSY_PLAIN_OWN(mesh_drawn)
static int mesh_drawn_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t mesh = a[1], list = a[0] + RC_OFF(renderer_batch);
  const uint32_t k = r32(mesh + RC_OFF(draw_mesh_shader));
  (void)r;
  if (k >= r32(mesh + RC_OFF(draw_mesh_shader_count))) return 0;
  const uint64_t of = r64(mesh + RC_OFF(draw_mesh_shaders)) + RC_OFF(draw_mesh_shader_size) * (uint64_t)k;
  const uint32_t asked = r32(of + RC_OFF(mesh_material_asked));
  if (!r64(of + RC_OFF(mesh_material_maker)) || asked == ASK_AGAIN) return 0;
  if (asked == ASKED && r8(mesh + RC_OFF(mesh_materials_change))) return 0;
  const uint64_t shader = r64(of + RC_OFF(mesh_material_shader));
  if (!shader || !r32(list + RC_OFF(batch_room))) return 0;  // (without room for one the list is made first)
  w32(of + RC_OFF(mesh_material_asked), ASKED);
  const uint64_t streams = r64(of + RC_OFF(draw_mesh_shader_streams));
  if (!streams) return 1;
  int32_t *users = P(streams + RC_OFF(object_users));
  __atomic_add_fetch(users, 1, __ATOMIC_SEQ_CST);
  w64(r64(list), mesh);
  w32(list + 8, 1);
  call_plain(c, METHOD(shader, shader_batch), FROM(mesh_drawn), shader, list, 0, 0);
  if (!__atomic_sub_fetch(users, 1, __ATOMIC_SEQ_CST))
    call_plain(c, METHOD(streams, object_free), FROM(mesh_drawn), streams, 0, 0, 0);
  return 1;
}
WALK(mesh_drawn)
