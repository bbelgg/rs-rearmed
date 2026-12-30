// The Mac game's drawing, natively, on Linux (busy.h; names/overrides/drawing.list): what the engine does of its
// own between two calls of OpenGL for every mesh of every frame. A mesh's states, its textures and their sampler
// states, its vertex streams, a shader's constants given to Cg, and the loop that draws a list of meshes with a shader.
//
// Learn & Play's counterpart (win-x86/shims/win32_draw.c) draws by Direct3D, and the two share nothing but the idea:
// this is written from the Mac game's own code.
//
// GL and Cg are called with what the game gives them, in its order, through the image's own import slots, as its code
// does: what a mod or another renderer has put there is called here too. Only the game's part is shorter, the driver's
// isn't.
//
// What is rare is left to the game's own function, before anything is written: a constant that isn't looked up yet, a
// stage whose texture is a light's or an effect's, a texture GL doesn't have yet, a list of sampler states that grows.
//
// Memory order: busy.h's. Each stretch between two calls of the game's code is as one step to the other threads. The
// functions wait for nothing and tell another thread nothing by plain memory. The references to a stage and to a
// mesh's streams are taken and given back by atomic steps, as in the game. A call of GL or Cg needs no fence of ours:
// they are the host's libraries, and hand their work to a thread of their own by their own locks.
//
// RS_NATIVE_DRAWING=check compares the stages' textures and sampler states alone, which can be found twice. The rest
// calls GL, and a frame drawn twice is another frame: there check is the native function. linux/test/drawing_test.c
// holds every one to the game's own code, call by call.

#include "busy.h"

static busy_part part = {"RS_NATIVE_DRAWING", "the drawing", -1};

static inline uint8_t r8(uint64_t at) { return *(const uint8_t *)(uintptr_t)at; }
static inline uint16_t r16(uint64_t at) { uint16_t v; memcpy(&v, (const void *)(uintptr_t)at, sizeof v); return v; }
static inline uint32_t r32(uint64_t at) { uint32_t v; memcpy(&v, (const void *)(uintptr_t)at, sizeof v); return v; }
static inline uint64_t r64(uint64_t at) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)at, sizeof v); return v; }
static inline void w8(uint64_t at, uint8_t v) { *(uint8_t *)(uintptr_t)at = v; }
static inline void w32(uint64_t at, uint32_t v) { memcpy((void *)(uintptr_t)at, &v, sizeof v); }
static inline void w64(uint64_t at, uint64_t v) { memcpy((void *)(uintptr_t)at, &v, sizeof v); }
#define U8(p, field) r8((p) + RC_OFF_##field)
#define U16(p, field) r16((p) + RC_OFF_##field)
#define U32(p, field) r32((p) + RC_OFF_##field)
#define PTR(p, field) r64((p) + RC_OFF_##field)
static inline uint32_t in_table(uint64_t table, uint32_t i) { return r32(table + 4 * (uint64_t)i); }

// An import by its slot. One that a mod has pointed at a function of the game's is made one native code can call.
static inline void *import_at(uint64_t slot) {
  const uint64_t f = r64(slot);
#if defined(__aarch64__)
  if (rc_in_image(f)) return rc_tramp_get(f);
#endif
  return (void *)(uintptr_t)f;
}
#define IMPORT(name, ...) ((void (*)(__VA_ARGS__))import_at(RC_GA(name)))

// A call of the game's code, the arguments in c's registers. The stack is as aligned as a caller of the game's has it.
static inline void game_call(rc_ctx *c, uint64_t target, uint64_t back) {
  busy_leave();
  c->r[4] -= 8;
  busy_call(c, target, back);
  c->r[4] += 8;
  busy_enter();
}
#define METHOD(p, name) r64(r64(p) + 8 * RC_OFF_##name##_slot)

// --- a constant -----------------------------------------------------------------------------------------------------
// 0: it isn't looked up yet, or was for another program, and nothing is done.
static int constant_set(rc_ctx *c, uint64_t program, uint64_t constant, uint64_t value, uint32_t kind) {
  if (PTR(program, draw_program_handle) != PTR(constant, draw_constant_program) ||
      !U16(constant, draw_constant_handle_count))
    return 0;
  const uint64_t handle = r64(PTR(constant, draw_constant_handles));
  if (!handle) return 1;
  if (!U32(program, draw_program_kind)) {
    static const uint16_t back[2] = {0x141, 0x152};
    for (int i = 0; i < 2; i++) {
      const uint64_t renderer = r64(RC_GA(draw_renderer));
      if (!renderer) break;
      c->r[7] = renderer;
      game_call(c, METHOD(renderer, draw_renderer_constants), RC_ADDR(draw_constant_set) + back[i]);
    }
  }
  if (kind - 3 < 2) IMPORT(cg_gl_set_matrix_parameterfr_at, uint64_t, uint64_t)(handle, value);
  else if (kind == 1) IMPORT(cg_gl_set_parameter4fv_at, uint64_t, uint64_t)(handle, value);
  return 1;
}
void RC_FN(draw_constant_set)(rc_ctx *c) {
  OV_ARGS_OF(draw_constant_set, a, c);
  const uint64_t program = OV_U64(a), constant = OV_U64(a), value = OV_U64(a);
  const uint32_t kind = OV_U32(a);
  if (busy_mode(&part) == BUSY_OWN) {
    BUSY_GAMES(draw_constant_set, c);
    return;
  }
  busy_enter();
  const int known = constant_set(c, program, constant, value, kind);
  busy_leave();
  if (known) ov_ret_u32(c, 1);
  else BUSY_GAMES(draw_constant_set, c);
}

// --- a shader's constants -------------------------------------------------------------------------------------------
// What a constant's function answers: 0, or what went wrong
enum { SET = 0, NO_VALUE = 0x10, NO_KIND = 0x40, NOT_SET = 0x50, NO_EFFECT = 0x60 };

static void says(rc_ctx *c, uint64_t how, uint64_t format, uint64_t constant, uint32_t number, uint32_t back) {
  c->r[7] = format, c->r[6] = PTR(constant, draw_value_name), c->r[2] = number, c->r[0] = 0;
  game_call(c, how, RC_ADDR(draw_constants_set) + back);
}
#define CALLED(name, back) game_call(c, RC_GA(name), RC_ADDR(draw_constants_set) + (back))

// An effect asked for by the constant before is kept: they come in rows
typedef struct { uint64_t effect; uint32_t kind, number; } effect_kept;
static uint32_t effect_set(rc_ctx *c, uint64_t call, uint64_t program, uint64_t constant, effect_kept *last) {
  const uint32_t number = U32(constant, draw_value_effect);
  const uint32_t kind = in_table(RC_GA(draw_effect_kinds), U32(constant, draw_value_kind) >> 8 & 0xff);
  if (!last->effect || last->number != number || last->kind != kind) {
    c->r[7] = PTR(call, draw_call_effects), c->r[6] = kind, c->r[2] = number;
    CALLED(draw_effect_find, 0x23e);
    last->effect = c->r[0], last->kind = kind, last->number = number;
  }
  const uint32_t which = U32(constant, draw_value_which), low = which & 0xffff, count = which >> 16;
  const uint64_t about = RC_GA(draw_effect_values) + 12 * (uint64_t)(low < 0x23 ? low : 0x23);
  if (!r32(about + 8)) return NO_VALUE;
  const uint32_t rows = r32(about + 4);
  const uint64_t value = RC_GA(draw_effect_scratch);
  c->r[7] = value, c->r[6] = rows * count << 4, c->r[2] = low, c->r[1] = last->effect, c->r[8] = call;
  CALLED(draw_effect_value, 0x2a9);
  const uint32_t wrong = (uint8_t)c->r[0] ? SET : NO_EFFECT;
  if (which >= 0x20000) {
    c->r[7] = program, c->r[6] = constant, c->r[2] = value, c->r[1] = count, c->r[8] = rows, c->r[9] = 0;
    CALLED(draw_constants_array_set, 0x2e2);
    return (uint8_t)c->r[0] ? SET : wrong;
  }
  if (constant_set(c, program, constant, value, rows)) return wrong;
  c->r[7] = program, c->r[6] = constant, c->r[2] = value, c->r[1] = rows;
  CALLED(draw_constant_set, 0x305);
  return (uint8_t)c->r[0] ? wrong : NOT_SET;
}

void RC_FN(draw_constants_set)(rc_ctx *c) {
  OV_ARGS_OF(draw_constants_set, a, c);
  const uint64_t constants = OV_U64(a), call = OV_U64(a), program = OV_U64(a);
  const uint32_t late = (uint8_t)OV_U32(a);
  if (busy_mode(&part) == BUSY_OWN) {
    BUSY_GAMES(draw_constants_set, c);
    return;
  }
  effect_kept last = {0, 0, 0};
  uint64_t wrong = 0;
  busy_enter();
  w64(constants + RC_OFF(draw_values_program), program);
  for (uint32_t g = 0; g < 3; g++) {
    if (!(U32(call, draw_call_groups) & in_table(RC_GA(draw_constant_groups), g))) continue;
    const uint64_t group = constants + RC_OFF(draw_values_groups) + 24 * (uint64_t)g;
    const uint32_t n = r16(group + 12);
    for (uint32_t i = 0; i < n; i++) {
      const uint64_t constant = r64(r64(group) + 8 * (uint64_t)i);
      if (i + 1 < n) busy_soon(r64(r64(group) + 8 * (uint64_t)(i + 1)), RC_OFF(draw_constant_handle_count) + 2);
      if (!constant) continue;
      if (U32(constant, draw_value_place) == 0xffffffff && !PTR(constant, draw_value_text)) continue;
      const uint32_t which = U32(constant, draw_value_which);
      if (U32(call, draw_call_later_part) && which != 0x23) continue;
      uint32_t answer = NO_KIND;
      c->r[7] = constants, c->r[6] = call, c->r[2] = program, c->r[1] = constant;
      switch (U32(constant, draw_value_kind) >> 28) {
        case 1: CALLED(draw_constant_kind1, 0x120), answer = (uint32_t)c->r[0]; break;
        case 2: {
          const uint64_t value = r64(r64(r64(RC_GA(draw_values_defined)) + 8) + 8 * (uint64_t)which);
          c->r[7] = value, c->r[2] = which, c->r[1] = program, c->r[8] = constant;
          game_call(c, METHOD(value, draw_value_set), RC_ADDR(draw_constants_set) + 0x191);
          answer = (uint32_t)c->r[0];
          break;
        }
        case 3: c->r[8] = late, c->r[9] = 0, CALLED(draw_constant_kind3, 0x156), answer = (uint32_t)c->r[0]; break;
        case 4: CALLED(draw_constant_kind4, 0x1d8), answer = (uint32_t)c->r[0]; break;
        case 5: CALLED(draw_constant_kind5, 0x1b4), answer = (uint32_t)c->r[0]; break;
        case 6: answer = effect_set(c, call, program, constant, &last); break;
        default: break;
      }
      if (answer == SET) continue;
      wrong = 1;
      if (answer == NO_VALUE)
        says(c, RC_GA(draw_says_wrong), RC_GA(draw_said_unknown), constant, U32(constant, draw_value_which), 0x3af);
      else if (answer == NO_KIND)
        says(c, RC_GA(draw_says_wrong), RC_GA(draw_said_kind), constant,
             U32(constant, draw_value_kind) & 0xf0000000u, 0x3af);
      else if (answer == NOT_SET) says(c, RC_GA(draw_says_wrong), RC_GA(draw_said_not_set), constant, 0, 0x41f);
      else if (answer != NO_EFFECT) says(c, RC_GA(draw_says_wrong), RC_GA(draw_said_failed), constant, 0, 0x41f);
      else if (r8(RC_GA(draw_effect_missing_said)))
        says(c, RC_GA(draw_says), RC_GA(draw_said_no_effect), constant, 0, 0x3f9);
    }
  }
  busy_leave();
  ov_ret_u64(c, wrong);
}

// --- a mesh's states ------------------------------------------------------------------------------------------------
// The engine keeps what it told GL, with what that was before 16 bytes on. It tells GL each time all the same.
static inline uint64_t kept(uint64_t at) {
  uint64_t was[2];
  memcpy(was, (const void *)(uintptr_t)at, 16);
  memcpy((void *)(uintptr_t)(at + 16), was, 16);
  return at;
}
static inline void turn(uint32_t what, int on) {
  if (on) IMPORT(gl_enable_at, uint32_t)(what);
  else IMPORT(gl_disable_at, uint32_t)(what);
}
static inline void kept_turn(uint64_t at, uint32_t what, int on) {
  w8(kept(at), (uint8_t)on);
  turn(what, on);
}

static inline void alpha_set(uint64_t alpha) {
  const uint32_t flags = U16(alpha, draw_state_flags);
  if (flags & 1) {
    uint32_t from = in_table(RC_GA(draw_blend_factors), flags >> 1 & 15);
    uint32_t to = in_table(RC_GA(draw_blend_factors), flags >> 5 & 15);
    const uint64_t now = kept(RC_GA(draw_kept_blend_func)), forced = RC_GA(draw_blend_forced);
    w32(now, from), w32(now + 4, to);
    uint32_t equation;
    if (r32(forced)) from = r32(forced + 4), to = r32(forced + 8), equation = r32(forced + 12);
    else equation = r32(RC_GA(draw_blend_equation));
    IMPORT(gl_blend_func_at, uint32_t, uint32_t)(from, to);
    IMPORT(gl_blend_equation_at, uint32_t)(equation);
  }
  kept_turn(RC_GA(draw_kept_blend), 0xbe2, flags & 1);
  if (flags & 0x200) {
    const uint32_t test = in_table(RC_GA(draw_alpha_functions), flags >> 10 & 7);
    const uint32_t reference = U8(alpha, draw_alpha_reference);
    const uint64_t now = kept(RC_GA(draw_kept_alpha_func));
    w32(now, test), w32(now + 4, reference);
    IMPORT(gl_alpha_func_at, uint32_t, float)(test, (float)(int32_t)reference / 255.0f);
  }
  kept_turn(RC_GA(draw_kept_alpha_test), 0xbc0, flags >> 9 & 1);
}

static inline void stencil_test_set(int on) {
  w8(kept(RC_GA(draw_kept_stencil_test)), (uint8_t)on);
  turn(0xb90, on && r8(RC_GA(draw_stencil_there)));
}
static inline void stencil_set(uint64_t part_of, uint64_t stencil) {
  const uint32_t flags = U16(stencil, draw_state_flags);
  stencil_test_set(flags & 1);
  if (flags & 1) {
    const uint32_t test = in_table(RC_GA(draw_stencil_functions), flags >> 12);
    const uint32_t reference = U32(stencil, draw_stencil_reference), mask = U32(stencil, draw_stencil_mask);
    uint64_t now = kept(RC_GA(draw_kept_stencil_func));
    w32(now, test), w32(now + 4, reference), w32(now + 8, mask);
    IMPORT(gl_stencil_func_separate_at, uint32_t, uint32_t, uint32_t, uint32_t)(0x404, test, reference, mask);
    const uint32_t fails = in_table(RC_GA(draw_stencil_actions), flags >> 1 & 7);
    const uint32_t depth_fails = in_table(RC_GA(draw_stencil_actions), flags >> 4 & 7);
    const uint32_t passes = in_table(RC_GA(draw_stencil_actions), flags >> 7 & 7);
    now = kept(RC_GA(draw_kept_stencil_op));
    w32(now, fails), w32(now + 4, depth_fails), w32(now + 8, passes);
    IMPORT(gl_stencil_op_at, uint32_t, uint32_t, uint32_t)(fails, depth_fails, passes);
  }
  const uint32_t sides = flags >> 10 & 3;  // 3: both are drawn
  kept_turn(RC_GA(draw_kept_cull), 0xb44, sides != 3);
  if (sides == 3) return;
  const uint8_t turned = r8(part_of);
  const uint32_t front = 0x900 | (sides == 2 ? turned : !turned);
  w32(kept(RC_GA(draw_kept_front_face)), front);
  IMPORT(gl_front_face_at, uint32_t)(front);
}

static inline void depth_func_set(uint32_t test) {
  w32(kept(RC_GA(draw_kept_depth_func)), test);
  IMPORT(gl_depth_func_at, uint32_t)(test);
}
static inline void depth_set(uint64_t depth) {
  static const uint16_t tests[8] = {0x207, 0x201, 0x202, 0x203, 0x204, 0x205, 0x206, 0x200};
  const uint32_t flags = U16(depth, draw_state_flags), test = flags >> 2 & 15;
  if (!(flags & 1)) depth_func_set(0x207);
  else if (test < 8) depth_func_set(tests[test]);
  kept_turn(RC_GA(draw_kept_depth_test), 0xb71, flags & 1);
  const int writes = flags >> 1 & 1;
  w8(kept(RC_GA(draw_kept_depth_mask)), (uint8_t)writes);
  IMPORT(gl_depth_mask_at, uint32_t)(writes ? r8(RC_GA(draw_stencil_there)) : 0);
}

void RC_FN(draw_states_set)(rc_ctx *c) {
  OV_ARGS_OF(draw_states_set, a, c);
  const uint64_t renderer = OV_U64(a), states = OV_U64(a);
  if (busy_mode(&part) == BUSY_OWN) {
    BUSY_GAMES(draw_states_set, c);
    return;
  }
  busy_enter();
  alpha_set(PTR(states, draw_states_alpha));
  w8(kept(RC_GA(draw_kept_dither)), U16(PTR(states, draw_states_dither), draw_state_flags) & 1);
  stencil_set(PTR(renderer, draw_renderer_stencil), PTR(states, draw_states_stencil));
  const uint32_t lines = 0x1b02 - (U16(PTR(states, draw_states_wireframe), draw_state_flags) & 1);
  w32(kept(RC_GA(draw_kept_polygon_mode)), lines);
  IMPORT(gl_polygon_mode_at, uint32_t, uint32_t)(0x408, lines);
  depth_set(PTR(states, draw_states_depth));
  busy_leave();
  ov_ret_void(c);
}

// --- is anything shown ----------------------------------------------------------------------------------------------
// Whether what is asked says yes to any thing that is on of two lists. A thing is given with its owner's first word.
static inline int says_yes(rc_ctx *c, uint64_t asked, uint64_t thing, uint32_t back) {
  uint64_t id = PTR(PTR(thing, draw_thing_owner), draw_owner_id);
  c->r[7] = asked, c->r[6] = (uint64_t)(uintptr_t)&id, c->r[2] = thing + RC_OFF(draw_thing_bound);
  game_call(c, r64(r64(asked)), RC_ADDR(draw_any_shown) + back);
  return (uint8_t)c->r[0] != 0;
}
void RC_FN(draw_any_shown)(rc_ctx *c) {
  OV_ARGS_OF(draw_any_shown, a, c);
  const uint64_t self = OV_U64(a), asked = OV_U64(a);
  if (busy_mode(&part) == BUSY_OWN) {
    BUSY_GAMES(draw_any_shown, c);
    return;
  }
  int yes = 0;
  busy_enter();
  // (a list is read again after each question: the answer may have changed it)
  uint64_t first = PTR(self, draw_shown_first), end = PTR(self, draw_shown_first_end);
  uint64_t there = PTR(self, draw_shown_there);
  for (uint64_t at = first; at != end; at += 8) {
    if (!r64(there + ((at - first) & ~7ull))) continue;
    const uint64_t thing = r64(at);
    if (!(U8(thing, draw_thing_flags) & 1)) continue;
    if ((yes = says_yes(c, asked, thing, 0x8b))) break;
    first = PTR(self, draw_shown_first), end = PTR(self, draw_shown_first_end), there = PTR(self, draw_shown_there);
  }
  if (!yes) {
    end = PTR(self, draw_shown_second_end);
    for (uint64_t at = PTR(self, draw_shown_second); at != end; at += 8) {
      const uint64_t thing = r64(at);
      if (!(U8(thing, draw_thing_flags) & 1)) continue;
      if ((yes = says_yes(c, asked, thing, 0xea))) break;
      end = PTR(self, draw_shown_second_end);
    }
  }
  busy_leave();
  ov_ret_u32(c, (uint32_t)yes);
}

// --- the stages' textures -------------------------------------------------------------------------------------------
// A mesh's map by a stage's number for it: one by its use (1 << 20 times 2 to 9), one by its place after the eight of
// those, or one of the shader's. 0: it has none, or the number is of another kind (1 in *other).
static inline uint64_t map_of(uint64_t call, uint32_t which, int *other) {
  *other = 0;
  if (!which) return 0;
  const uint64_t textures = PTR(PTR(call, draw_call_states), draw_states_texturing);
  const uint32_t n = which & 0xffff;
  switch (which & 0xf000000) {
    case 0: {
      const uint32_t use = (which >> 20 & 15) - 2;
      return use < 8 ? r64(PTR(textures, draw_texturing_maps) + 8 * (uint64_t)use) : 0;
    }
    case 0x1000000:
      if (n >= (uint32_t)U16(textures, draw_texturing_map_count) - 8) return 0;
      return r64(PTR(textures, draw_texturing_maps) + 8 * (uint64_t)(n + 8));
    case 0x2000000: {
      const uint64_t maps = PTR(textures, draw_texturing_shader_maps);
      if (!maps || n >= U16(maps, draw_shader_map_count)) return 0;
      return r64(PTR(maps, draw_shader_maps) + 8 * (uint64_t)n);
    }
    default: *other = 1; return 0;
  }
}

static void state_put(rc_ctx *c, uint64_t states, uint32_t which, uint32_t value) {
  const uint32_t n = U32(states, draw_sampler_state_count);
  const uint64_t list = n ? PTR(states, draw_sampler_states) : 0;
  for (uint32_t i = 0; i < n; i++) {
    if (r32(list + 8 * (uint64_t)i + 4) != which) continue;
    w32(list + 8 * (uint64_t)i, value);
    return;
  }
  c->r[7] = states, c->r[6] = which, c->r[2] = (uint64_t)(uintptr_t)&value, c->r[1] = 0, c->r[8] = 0;
  game_call(c, RC_GA(draw_sampler_state_put), RC_ADDR(draw_stage_texture) + 0x3ea);
}

// One stage. 0: it is one for the game's own function, and nothing is written yet.
static inline int stage_alone(uint64_t stage, uint64_t call) {
  int other;
  if (U16(stage, draw_stage_source)) return 0;
  const uint64_t map = map_of(call, U32(stage, draw_stage_map), &other);
  w64(stage + RC_OFF(draw_stage_bound), map ? PTR(map, draw_map_texture) : 0);
  return 1;
}
static inline int stage_with_states(rc_ctx *c, uint64_t stage, uint64_t call) {
  int other;
  if (U16(stage, draw_stage_source)) return 0;
  const uint64_t map = map_of(call, U32(stage, draw_stage_map), &other);
  if (!map) return !other;
  const uint64_t texture = PTR(map, draw_map_texture);
  if (!texture) return 1;
  const uint64_t data = PTR(texture, draw_texture_data);
  if (!data) return 0;
  const uint32_t flags = U16(map, draw_map_flags), most = U16(map, draw_map_anisotropy);
  const uint32_t clamp = flags >> 12 & 3, filter = flags >> 8 & 15;
  const uint64_t states = stage + RC_OFF(draw_stage_states);
  w64(stage + RC_OFF(draw_stage_bound), texture);
  state_put(c, states, 3, in_table(RC_GA(draw_wraps_across), clamp));
  state_put(c, states, 4, in_table(RC_GA(draw_wraps_down), clamp));
  const uint32_t levels = U32(PTR(data, draw_texture_gl), draw_texture_levels);
  state_put(c, states, 1, in_table(RC_GA(draw_filters_small), 2 * filter + (levels > 1)));
  state_put(c, states, 2, in_table(RC_GA(draw_filters_large), filter));
  const uint32_t can = U16(r64(RC_GA(draw_renderer)), draw_renderer_anisotropy);
  const float anisotropy = (float)(int32_t)(can > most ? most : can);
  uint32_t bits;
  memcpy(&bits, &anisotropy, sizeof bits);
  state_put(c, states, 0, bits);
  return 1;
}

static inline void stages_walk(rc_ctx *c, uint64_t shader, uint64_t call, int with_states, uint64_t back) {
  for (uint32_t i = 0; i < U16(shader, draw_shader_pass_count); i++) {
    const uint64_t pass = r64(PTR(shader, draw_shader_passes) + 8 * (uint64_t)i);
    if (!pass) continue;
    for (uint32_t k = 0; k < U32(pass, draw_pass_stage_total); k++) {
      if (k >= U16(pass, draw_pass_stage_count)) continue;
      const uint64_t stage = r64(PTR(pass, draw_pass_stages) + 8 * (uint64_t)k);
      if (!stage) continue;
      int32_t *refs = (int32_t *)(uintptr_t)(stage + RC_OFF(draw_stage_refs));
      __atomic_add_fetch(refs, 1, __ATOMIC_SEQ_CST);
      if (!__atomic_sub_fetch(refs, 1, __ATOMIC_SEQ_CST)) {
        c->r[7] = stage;
        game_call(c, METHOD(stage, draw_stage_free), back + 0x92);
      }
      if (with_states ? stage_with_states(c, stage, call) : stage_alone(stage, call)) continue;
      c->r[7] = shader, c->r[6] = stage, c->r[2] = call;
      game_call(c, with_states ? RC_GA(draw_stage_texture) : RC_GA(draw_stage_texture_alone), back + 0x9e);
    }
  }
}

// What the walk leaves in the stages, in one number
static uint64_t stages_sum(uint64_t shader) {
  uint64_t sum = 0xcbf29ce484222325ull;
#define SUM(v) (sum = (sum ^ (v)) * 0x100000001b3ull)
  for (uint32_t i = 0; i < U16(shader, draw_shader_pass_count); i++) {
    const uint64_t pass = r64(PTR(shader, draw_shader_passes) + 8 * (uint64_t)i);
    for (uint32_t k = 0; pass && k < U32(pass, draw_pass_stage_total) && k < U16(pass, draw_pass_stage_count); k++) {
      const uint64_t stage = r64(PTR(pass, draw_pass_stages) + 8 * (uint64_t)k);
      if (!stage) continue;
      const uint64_t states = stage + RC_OFF(draw_stage_states);
      SUM(PTR(stage, draw_stage_bound));
      const uint32_t n = U32(states, draw_sampler_state_count);
      for (uint32_t s = 0; s < n; s++) SUM(r64(PTR(states, draw_sampler_states) + 8 * (uint64_t)s));
    }
  }
#undef SUM
  return sum;
}

// (both end in a method that does nothing and answers 0, 0x100eb1c50)
#define STAGES(name, with_states)                                             \
  void RC_FN(name)(rc_ctx *c) {                                               \
    OV_ARGS_OF(name, a, c);                                                   \
    const uint64_t shader = OV_U64(a), call = OV_U64(a);                      \
    const int mode = busy_mode(&part);                                        \
    if (mode == BUSY_OWN) {                                                   \
      BUSY_GAMES(name, c);                                                    \
      return;                                                                 \
    }                                                                         \
    busy_enter();                                                             \
    stages_walk(c, shader, call, with_states, RC_ADDR(name));                 \
    if (mode == BUSY_BOTH) {                                                  \
      const uint64_t mine = stages_sum(shader);                               \
      c->r[7] = shader, c->r[6] = call;                                       \
      busy_leave();                                                           \
      BUSY_GAMES(name, c);                                                    \
      busy_enter();                                                           \
      busy_checked(&part, #name, stages_sum(shader) == mine);                 \
      busy_leave();                                                           \
      return;                                                                 \
    }                                                                         \
    busy_leave();                                                             \
    ov_ret_u64(c, 0);                                                         \
  }
STAGES(draw_stages_textures, 1)
STAGES(draw_stages_textures_alone, 0)

// --- a texture to GL ------------------------------------------------------------------------------------------------
static inline void states_take(uint64_t list_at, uint64_t count_at) {
  const uint32_t n = r32(count_at);
  const uint64_t samplers = RC_GA(draw_samplers), list = n ? r64(list_at) : 0;
  for (uint32_t i = 0; i < n; i++) {
    const uint64_t to = samplers + 8 * (uint64_t)r32(list + 8 * (uint64_t)i + 4);
    w32(to + 4, r32(to));
    w32(to, r32(list + 8 * (uint64_t)i));
  }
}
// The edge's texel in the place of a repeat, for a side that isn't a power of two
static inline uint32_t wrap_of(uint32_t side, uint32_t wrap) { return side && !(side & (side - 1)) ? wrap : 0x812f; }

void RC_FN(draw_texture_bind)(rc_ctx *c) {
  OV_ARGS_OF(draw_texture_bind, a, c);
  const uint64_t stage = OV_U64(a);
  if (busy_mode(&part) == BUSY_OWN) {
    BUSY_GAMES(draw_texture_bind, c);
    return;
  }
  busy_enter();
  const uint64_t texture = PTR(stage, draw_stage_bound);
  uint64_t data = 0;
  if (texture && PTR(stage, draw_stage_parameter) && !(data = PTR(texture, draw_texture_data))) {
    c->r[7] = texture;
    game_call(c, RC_GA(draw_texture_ready), RC_ADDR(draw_texture_bind) + 0x2e);
    data = c->r[0];
  }
  if (!data) {
    busy_leave();
    ov_ret_u32(c, 0);
    return;
  }
  IMPORT(gl_active_texture_at, uint32_t)(U32(stage, draw_stage_unit));
  const uint64_t states = stage + RC_OFF(draw_stage_states), samplers = RC_GA(draw_samplers);
  states_take(states + RC_OFF(draw_sampler_states), states + RC_OFF(draw_sampler_state_count));
  states_take(states + RC_OFF(draw_sampler_states_kept), states + RC_OFF(draw_sampler_states_kept_count));
  const uint32_t checked = r32(RC_GA(draw_sizes_checked));
  uint32_t name = U32(PTR(data, draw_texture_gl), draw_texture_name);
  if (name == 0xffffffff) {
    c->r[7] = PTR(data, draw_texture_gl);
    game_call(c, RC_GA(draw_texture_name_make), RC_ADDR(draw_texture_bind) + 0x63);
    IMPORT(cg_gl_setup_sampler_at, uint64_t, uint32_t)(PTR(stage, draw_stage_parameter),
                                                       U32(PTR(data, draw_texture_gl), draw_texture_name));
    name = U32(PTR(data, draw_texture_gl), draw_texture_name);
  }
  IMPORT(cg_gl_set_texture_parameter_at, uint64_t, uint32_t)(PTR(stage, draw_stage_parameter), name);
  IMPORT(cg_gl_enable_texture_parameter_at, uint64_t)(PTR(stage, draw_stage_parameter));
  uint32_t across = r32(samplers + 8 * 3), down = r32(samplers + 8 * 4);
  float anisotropy;
  memcpy(&anisotropy, (const void *)(uintptr_t)samplers, sizeof anisotropy);
  if (checked) {
    across = wrap_of(U32(data, draw_texture_width), across);
    down = wrap_of(U32(data, draw_texture_height), down);
  }
  const uint32_t small = r32(samplers + 8 * 1), large = r32(samplers + 8 * 2);
  const uint32_t what = U32(PTR(data, draw_texture_gl), draw_texture_kind) == 6 ? 0x8513 : 0xde1;
#define TEXTURE(which, v) IMPORT(gl_tex_parameteri_at, uint32_t, uint32_t, uint32_t)(what, which, v)
#define TEXTURE_F(which, v) IMPORT(gl_tex_parameterf_at, uint32_t, uint32_t, float)(what, which, v)
  TEXTURE(0x2802, across);
  TEXTURE(0x2803, down);
  TEXTURE(0x2801, small);
  TEXTURE(0x2800, large);
  TEXTURE_F(0x84fe, anisotropy);
  TEXTURE_F(0x8501, -0.26f);  // a level of detail sharper than GL's by a quarter, for every texture
  IMPORT(gl_active_texture_at, uint32_t)(0x84c0);
  busy_leave();
  ov_ret_u32(c, 1);
}

// --- the vertex streams ---------------------------------------------------------------------------------------------
void RC_FN(draw_streams_set)(rc_ctx *c) {
  OV_ARGS_OF(draw_streams_set, a, c);
  const uint64_t shader = OV_U64(a), call = OV_U64(a);
  if (busy_mode(&part) == BUSY_OWN) {
    BUSY_GAMES(draw_streams_set, c);
    return;
  }
  busy_enter();
  // the layout: its elements, 32 bytes each {stream, offset, GL's type, u8 how many numbers, u8 GL's place, -, Cg's
  // parameter}, and how many
  const uint64_t layout =
      PTR(PTR(call, draw_call_streams), draw_streams_layouts) + 16 * (uint64_t)U32(shader, draw_shader_layout);
  const uint64_t bound = RC_GA(draw_buffer_bound);
  if (r16(layout + 8)) {
    const uint64_t mesh = PTR(call, draw_call_mesh);
    uint32_t i = 0;
    do {
      const uint64_t element = r64(layout) + 32 * (uint64_t)i;
      const uint64_t stream = r64(PTR(mesh, draw_mesh_streams) + 8 * (uint64_t)r32(element));
      if (i + 1u < r16(layout + 8)) {
        const uint64_t next = r64(PTR(mesh, draw_mesh_streams) + 8 * (uint64_t)r32(element + 32));
        busy_soon(PTR(next, draw_stream_buffer), 0x70), busy_soon(PTR(next, draw_stream_parts), 1);
      }
      const uint64_t buffer = PTR(stream, draw_stream_buffer);
      const uint32_t range = r16(PTR(stream, draw_stream_parts) + 2 * (uint64_t)U32(call, draw_call_part));
      const uint32_t first = r32(PTR(buffer, draw_buffer_ranges) + 8 * (uint64_t)range);
      c->r[7] = buffer;
      game_call(c, METHOD(buffer, draw_buffer_stride), RC_ADDR(draw_streams_set) + 0xa2);
      const uint32_t stride = (uint32_t)c->r[0], from = first * stride + r32(element + 4);
      const uint32_t step = U8(buffer, draw_buffer_one) ? 0 : stride;
      uint32_t name = U32(buffer, draw_buffer_name);
      if (!name || name != r32(bound)) {
        // (nothing of it changed: the game's function does nothing)
        if (U8(buffer, draw_buffer_changed) || U8(buffer, draw_buffer_access) & 8) {
          c->r[7] = buffer;
          game_call(c, RC_GA(draw_buffer_send), RC_ADDR(draw_streams_set) + 0xda);
          name = U32(buffer, draw_buffer_name);
        }
        if (name != r32(bound)) {
          IMPORT(gl_bind_buffer_at, uint32_t, uint32_t)(0x8892, name);
          w32(bound, name);
        }
      }
      const uint32_t each = U8(mesh, draw_mesh_instanced) && U8(stream, draw_stream_per_instance);
      IMPORT(gl_vertex_attrib_divisor_arb_at, uint32_t, uint32_t)(r8(element + 13), each);
      IMPORT(cg_gl_enable_client_state_at, uint64_t)(r64(element + 16));
      IMPORT(cg_gl_set_parameter_pointer_at, uint64_t, int32_t, uint32_t, int32_t, uint64_t)(
          r64(element + 16), r8(element + 12), r32(element + 8), (int32_t)step, from);
    } while (++i < r16(layout + 8));
  }
  busy_leave();
  ov_ret_u64(c, 0);
}

// --- the meshes -----------------------------------------------------------------------------------------------------
// What a shader's functions are given with a mesh, laid out as the game's
typedef struct {
  uint64_t mesh, sphere, effects, states, place, streams;
  uint32_t pass, part, groups, room;
} shader_call;
_Static_assert(offsetof(shader_call, streams) == RC_OFF_draw_call_streams &&
               offsetof(shader_call, effects) == RC_OFF_draw_call_effects &&
               offsetof(shader_call, states) == RC_OFF_draw_call_states &&
               offsetof(shader_call, place) == RC_OFF_draw_call_place &&
               offsetof(shader_call, part) == RC_OFF_draw_call_part &&
               offsetof(shader_call, groups) == RC_OFF_draw_call_groups, "the game's");

#define DREW(back) RC_ADDR(draw_meshes) + (back)
static inline uint32_t shader_method(rc_ctx *c, uint64_t shader, uint32_t slot, shader_call *call, uint64_t back) {
  c->r[7] = shader;
  if (call) c->r[6] = (uint64_t)(uintptr_t)call;
  game_call(c, r64(r64(shader) + 8 * (uint64_t)slot), back);
  return (uint32_t)c->r[0];
}
static inline uint32_t mesh_ask(rc_ctx *c, uint64_t mesh, uint64_t what, uint64_t back) {
  c->r[7] = mesh;
  game_call(c, what, back);
  return (uint32_t)c->r[0];
}

void RC_FN(draw_meshes)(rc_ctx *c) {
  OV_ARGS_OF(draw_meshes, a, c);
  const uint64_t shader = OV_U64(a), list = OV_U64(a);
  if (busy_mode(&part) == BUSY_OWN) {
    BUSY_GAMES(draw_meshes, c);
    return;
  }
  busy_enter();
  const uint64_t drawing = U32(list, draw_list_count) ? r64(RC_GA(draw_drawing)) : 0;
  const uint64_t index_bound = RC_GA(draw_index_buffer_bound);
  shader_call call = {.groups = 7};
  uint8_t sphere[20], place[56];
  uint64_t before = 0;
  int drawn = 0;
  for (uint32_t i = 0; i < U32(list, draw_list_count); i++) {
    const uint64_t mesh = r64(r64(list) + 8 * (uint64_t)i), effects = PTR(mesh, draw_mesh_effects);
    if (before != effects) call.groups |= 2, drawn = 0;
    before = effects;
    struct { uint32_t none; uint16_t begun, done; } when = {0, 0x8000, 0x8040};
    c->r[7] = mesh, c->r[6] = (uint64_t)(uintptr_t)&when;
    game_call(c, RC_GA(draw_mesh_wait), DREW(0xb8));
    for (uint64_t e = PTR(mesh, draw_mesh_extra); e; e = PTR(e, draw_extra_next)) {
      c->r[7] = e;
      game_call(c, METHOD(e, draw_extra_before), DREW(0xcc));
    }
    memcpy((void *)(uintptr_t)(drawing + RC_OFF(draw_drawing_states)),
           (const void *)(uintptr_t)(mesh + RC_OFF(draw_mesh_states)), 16);
    // the streams for the shader, held while the mesh is drawn
    uint64_t streams = 0;
    const uint32_t which = U32(mesh, draw_mesh_shader);
    const uint64_t of = which < U32(mesh, draw_mesh_shader_count)
                            ? PTR(mesh, draw_mesh_shaders) + RC_OFF(draw_mesh_shader_size) * (uint64_t)which : 0;
    if (of) {
      if ((streams = PTR(of, draw_mesh_shader_streams)))
        __atomic_add_fetch((int32_t *)(uintptr_t)(streams + 8), 1, __ATOMIC_SEQ_CST);
    } else {
      c->r[7] = drawing, c->r[6] = mesh, c->r[2] = (uint64_t)(uintptr_t)&streams;
      game_call(c, RC_GA(draw_mesh_streams_make), DREW(0x157));
      if (!streams) continue;
    }
    memcpy(place, (const void *)(uintptr_t)(mesh + RC_OFF(draw_mesh_place)), sizeof place);
    memcpy(sphere, (const void *)(uintptr_t)(mesh + RC_OFF(draw_mesh_sphere)), sizeof sphere);
    call.mesh = mesh, call.streams = streams, call.pass = 0;
    call.sphere = (uint64_t)(uintptr_t)sphere, call.place = (uint64_t)(uintptr_t)place;
    call.states = r64(drawing + RC_OFF(draw_drawing_states));
    call.effects = r64(drawing + RC_OFF(draw_drawing_states) + 8);
    if (!shader_method(c, shader, RC_SLOT(draw_shader_before), &call, DREW(0x22b))) {
      shader_method(c, shader, RC_SLOT(draw_shader_states), &call, DREW(0x23f));
      const uint32_t n = U32(mesh, draw_mesh_stream_count);
      const uint32_t primitive = in_table(RC_GA(draw_primitives), U32(mesh, draw_mesh_primitive));
      const uint64_t all = n ? PTR(mesh, draw_mesh_streams) : 0;
      uint64_t stream = 0, buffer = 0;
      for (uint32_t k = 0; k < n; k++) {
        stream = r64(all + 8 * (uint64_t)k), buffer = PTR(stream, draw_stream_buffer);
        if (!U32(buffer, draw_buffer_use) && U8(buffer, draw_buffer_access) & 0x10) break;
        stream = 0;
      }
      const int indexed = stream != 0;
      uint32_t type = 0x1403;  // GL_UNSIGNED_SHORT
      if (indexed) {
        mesh_ask(c, buffer, RC_GA(draw_buffer_send), DREW(0x2ad));
        const uint32_t name = U32(buffer, draw_buffer_name);
        if (name != r32(index_bound)) {
          IMPORT(gl_bind_buffer_at, uint32_t, uint32_t)(0x8893, name);
          w32(index_bound, name);
        }
        if (U32(PTR(buffer, draw_buffer_format), draw_format_number) != 0x10215) type = 0x1405;
      } else {
        mesh_ask(c, mesh, RC_GA(draw_mesh_vertices), DREW(0x318));
        stream = c->r[0], buffer = PTR(stream, draw_stream_buffer);
      }
      const int many = U8(mesh, draw_mesh_instanced) != 0;
      const uint32_t parts = many ? mesh_ask(c, mesh, RC_GA(draw_mesh_copies_parts), DREW(0x34d))
                                  : U16(mesh, draw_mesh_part_count);
      const uint32_t passes = shader_method(c, shader, RC_SLOT(draw_shader_first_pass), 0, DREW(0x36e));
      if (passes) {
        uint32_t more;
        do {
          shader_method(c, shader, RC_SLOT(draw_shader_pass), &call, DREW(0x3bf));
          shader_method(c, shader, RC_SLOT(draw_shader_pass) + 1, &call, DREW(0x3ce));
          for (uint32_t p = 0; p < parts; p++) {
            call.part = p;
            const uint32_t range = r16(PTR(stream, draw_stream_parts) + 2 * (uint64_t)p);
            const uint64_t at = PTR(PTR(stream, draw_stream_buffer), draw_buffer_ranges) + 8 * (uint64_t)range;
            const uint32_t first = r32(at), count = r32(at + 4);
            shader_method(c, shader, RC_SLOT(draw_shader_part), &call, DREW(0x436));
            shader_method(c, shader, RC_SLOT(draw_shader_part) + 1, &call, DREW(0x442));
            const uint32_t copies = many ? mesh_ask(c, mesh, RC_GA(draw_mesh_copies), DREW(0x457)) : 0;
            if (indexed) {
              const uint64_t from = first * mesh_ask(c, buffer, METHOD(buffer, draw_buffer_stride), DREW(0x469));
              if (many)
                IMPORT(gl_draw_elements_instanced_arb_at, uint32_t, uint32_t, uint32_t, uint64_t, uint32_t)(
                    primitive, count, type, from, copies);
              else IMPORT(gl_draw_elements_at, uint32_t, uint32_t, uint32_t, uint64_t)(primitive, count, type, from);
            } else if (many) {
              IMPORT(gl_draw_arrays_instanced_arb_at, uint32_t, uint32_t, uint32_t, uint32_t)(
                  primitive, 0, count, copies);
            } else {
              IMPORT(gl_draw_arrays_at, uint32_t, uint32_t, uint32_t)(primitive, 0, count);
            }
            shader_method(c, shader, RC_SLOT(draw_shader_after_part), &call, DREW(0x4dc));
            drawn = 1;
          }
          shader_method(c, shader, RC_SLOT(draw_shader_after_pass), &call, DREW(0x62c));
          more = shader_method(c, shader, RC_SLOT(draw_shader_next_pass), 0, DREW(0x638));
          call.pass++;
        } while (more);
      }
      if (indexed) {
        IMPORT(gl_bind_buffer_at, uint32_t, uint32_t)(0x8893, 0);
        w32(index_bound, 0);
      }
      shader_method(c, shader, RC_SLOT(draw_shader_after_mesh), &call, DREW(0x681));
      if (drawn) call.groups = passes < 2 ? 4 : 7;  // the next mesh of the same effects needs less
    }
    if (streams && !__atomic_sub_fetch((int32_t *)(uintptr_t)(streams + 8), 1, __ATOMIC_SEQ_CST)) {
      c->r[7] = streams;
      game_call(c, r64(r64(streams) + 16), DREW(0x6e4));
    }
  }
  busy_leave();
  ov_ret_void(c);
}
