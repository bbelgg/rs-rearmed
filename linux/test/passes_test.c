// More of the Mac game's drawing, native (overrides/src/passes_glue.c), held to the game's own machine code:
// busy_test.h says how, on x86-64 and on arm64, and busy_told.h what is compared. A renderer, a mesh, a shader and its
// passes are made up in one stretch of memory; what binds a texture and sends the constants, and the methods that set a
// state or draw a list, are the test's own, which write down who was called and with what.
//
// x86-64's alone, as arm64's test has no code of the game's to go on in: a mesh whose streams or material have yet to
// be made, or that can't be drawn.
#include "busy_told.h"

#define NATIVE(name) void RC_FN(name)(rc_ctx *c)
NATIVE(renderer_place_set); NATIVE(mesh_place_set); NATIVE(state_group_set); NATIVE(pass_textures_set);
NATIVE(pass_programs_set); NATIVE(mesh_drawn);

enum { RENDERER = 0, MESH = 0x1000, SHADER = 0x2000, CALL_ = 0x2400, PLACE = 0x2800, PASS = 0x3000, GROUP = 0x3400,
       SETS = 0x4000, KEEPS = 0x5000, STAGES = 0x6000, METHODS = 0x7000, SHADERS = 0x8000, STREAMS = 0x9000,
       LIST = 0xa000, MAKER = 0xb000 };
static void stray(uint64_t self) { tell(0xbad), tell(self); }
static void start(void) {
  memset(memory_, 0, ROOM);
  for (uint32_t k = 0; k < 0x200; k++) w64(M + METHODS + 8 * k, G(stray));
  answers_wide = -1;
}
static float some(void) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0x7f800001, 0, 0x80000000, 1,
                                 0x80012345, 0x7f7fffff};
  if (!busy_timing && !below(60)) return rc_f32(odd[below(COUNT(odd))]);
  const float x = (float)busy_rnd(1 << 24) / (1 << 23) - 1;
  return below(4) ? x : x * 300;
}

// --- where a mesh stands ---
static void place(int no) {
  start();
  const uint64_t shader = M + SHADER, call = M + CALL_, renderer = M + RENDERER, at = M + PLACE;
  w32(at, rnd());
  for (int k = 0; k < 13; k++) wf(at + 4 + 4 * (uint64_t)k, some());
  for (int k = 0; k < 20; k++) wf(renderer + RC_OFF(renderer_place) - 8 + 4 * (uint64_t)k, some());
  if (no & 1) {
    BOTH("the renderer's place", renderer_place_set, 0, 1, renderer, at, rnd());
    return;
  }
  w32(shader + RC_OFF(shader_pass_number), below(3) ? 0 : 1 + below(3)), w64(call + RC_OFF(draw_call_place), at);
  const uint64_t was = r64(RC_GA(draw_drawing));
  w64(RC_GA(draw_drawing), renderer);
  answers_wide = 0;
  BOTH("a mesh's place", mesh_place_set, 0, 1, shader, call);
  w64(RC_GA(draw_drawing), was);
}

// --- a pass ---
// (the game reads a list again after each state: some change it)
static void sets(uint64_t state) {
  tell(1), tell(state), tell(r64(state));
  const uint64_t to = r64(state + 0x18);  // (it is written down where the list goes on from then)
  if (to) w64(M + GROUP + 8, to);
}
static void keeps(uint64_t state) { tell(2), tell(state), tell(r64(state)); }
static void group_make(uint32_t many) {
  const uint64_t group = M + GROUP;
  const uint32_t n = below(4) ? below(many) : 0, m = below(4) ? below(many) : 0;
  w64(group + 8, M + SETS), w32(group + 0x10, below(9)), w32(group + 0x14, n);
  w64(group + 0x18, M + KEEPS), w32(group + 0x20, below(9)), w32(group + 0x24, m);
  for (uint32_t k = 0; k < 2 * many; k++) {
    w64(M + SETS + 0x20 * k, busy_rnd(0)), w64(M + SETS + 0x20 * k + 0x10, G(sets));
    w64(M + SETS + 0x20 * k + 0x18, k && k < many && !below(30) ? M + SETS + 0x20 * many : 0);
    w64(M + KEEPS + 0x20 * k, busy_rnd(0)), w64(M + KEEPS + 0x20 * k + 0x10, G(keeps));
  }
}
GIVEN(draw_texture_bind, stage, b, d, e) {
  (void)b, (void)d, (void)e;
  tell(3), tell(stage);
  if (stage && r32(stage + 4)) w64(M + PASS + RC_OFF(draw_pass_stages), M + STAGES + 0x100);  // (the list is another)
  return stage ? 0xabcd00ull | r32(stage) : 0x55;
}
GIVEN(draw_constants_set, constants, call, program, own) {
  return tell(4), tell(constants), tell(call), tell(program), tell((uint32_t)own), 0x66;
}
static void pass(int no) {
  start(), group_make(20);
  const uint64_t pass_ = M + PASS;
  if (no % 3 == 0) {
    BOTH("a list of states", state_group_set, 0, 1, M + GROUP);
    return;
  }
  answers_wide = 0;
  if (no % 3 == 1) {
    w64(pass_ + RC_OFF(pass_group), below(4) ? M + GROUP : 0), w64(pass_ + RC_OFF(draw_pass_stages), M + STAGES);
    w16(pass_ + RC_OFF(draw_pass_stage_count), below(6) ? below(9) : 0);
    for (uint32_t k = 0; k < 64; k++) {
      w64(M + STAGES + 8 * k, below(12) ? M + STAGES + 0x400 + 0x10 * k : 0);
      w32(M + STAGES + 0x400 + 0x10 * k, below(2)), w32(M + STAGES + 0x404 + 0x10 * k, !below(30));
    }
    BOTH("a pass's textures", pass_textures_set, 0, 1, pass_);
    return;
  }
  for (uint32_t k = 0; k < 6; k++) {
    w64(pass_ + RC_OFF(pass_programs) + 8 * k, below(3) ? 0x900000000ull + rnd() : 0);
    w64(pass_ + RC_OFF(pass_constants) + 8 * k, below(3) ? 0xa00000000ull + rnd() : 0);
  }
  BOTH("a pass's constants", pass_programs_set, 0, 1, pass_, 0x1234567812345678ull);
}

// --- a mesh on its own ---
static void draws(uint64_t shader, uint64_t list) {
  tell(5), tell(shader), tell(list), tell(r32(list + 8)), tell(r64(r64(list)));
  tell(r32(M + STREAMS + RC_OFF(object_users)));
  if (r32(shader + 0x40)) w32(M + STREAMS + RC_OFF(object_users), 1);  // (who else had the streams lets go of them)
}
static void ends(uint64_t streams) { tell(6), tell(streams), tell(r32(streams + RC_OFF(object_users))); }
// For one that is left to the game's own: the material's maker says whether its shader still is the right one, and
// gives one or none; the renderer has one for what has none; a mesh without a material that is to be drawn gets one.
static uint64_t still_right(uint64_t maker) { return tell(7), tell(maker), 0xab00 | r32(maker + 0x40); }
static uint64_t makes(uint64_t maker) { return tell(8), tell(maker), r64(maker + 0x48); }
static uint64_t of_renderer(uint64_t renderer) { return tell(9), tell(renderer), M + SHADER; }
static uint64_t streams_do(uint64_t shader, uint64_t with) { return tell(10), tell(shader), tell(with), 1; }
static uint64_t s_material(uint64_t mesh, uint64_t maker, uint64_t how, uint64_t e) {
  (void)e;
  tell(11), tell(mesh), tell(maker), tell((uint32_t)how);
  return w32(mesh + RC_OFF(draw_mesh_shader), 0), w32(mesh + RC_OFF(draw_mesh_shader_count), 1), 0;
}
// (a name made, copied and let go: the game's own needs its table of them)
static uint64_t s_name(uint64_t at, uint64_t text, uint64_t d, uint64_t e) {
  return (void)d, (void)e, w64(at, text), at;
}
static uint64_t s_name_copy(uint64_t at, uint64_t of, uint64_t d, uint64_t e) {
  return (void)d, (void)e, w64(at, r64(of)), at;
}
static uint64_t s_name_end(uint64_t at, uint64_t b, uint64_t d, uint64_t e) { return (void)b, (void)d, (void)e, at; }
static void material(uint64_t of, int there, uint32_t asked, uint64_t shader, uint64_t streams) {
  memset(P(of), 0, RC_OFF(draw_mesh_shader_size));
  w64(of + RC_OFF(mesh_material_maker), there ? M + MAKER : 0), w32(of + RC_OFF(mesh_material_asked), asked);
  w64(of + RC_OFF(mesh_material_shader), shader), w64(of + RC_OFF(draw_mesh_shader_streams), streams);
}
static void drawn(int no) {
  start();
  const uint64_t renderer = M + RENDERER, mesh = M + MESH, shader = M + SHADER, streams = M + STREAMS;
  const uint64_t shaders = M + SHADERS, list = renderer + RC_OFF(renderer_batch), maker = M + MAKER;
  const uint32_t n = 1 + below(4), k = below(20) ? below(n) : n + below(3),
      asked = below(20) ? 2 * below(2) : below(2) ? 1 : 3;
  const int there = below(20) != 0, change = !below(9), has_streams = below(12) != 0, has_shader = below(25) != 0;
  w32(mesh + RC_OFF(draw_mesh_shader), k), w32(mesh + RC_OFF(draw_mesh_shader_count), n);
  w64(mesh + RC_OFF(draw_mesh_shaders), shaders), w8(mesh + RC_OFF(mesh_materials_change), (uint32_t)change);
  for (uint32_t i = 0; i < 8; i++)
    material(shaders + RC_OFF(draw_mesh_shader_size) * (uint64_t)i, 1, 2, shader, streams);
  material(shaders + RC_OFF(draw_mesh_shader_size) * (uint64_t)k, there, asked, has_shader ? shader : 0,
           has_streams ? streams : 0);
  uint64_t t = M + METHODS;  // the renderer's, the shader's, the maker's and the streams'
  w64(renderer, t), w64(t + 0x210, G(of_renderer)), t += 0x400;
  w64(shader, t), w64(t + 8 * RC_SLOT(shader_batch), G(draws)), w32(shader + RC_OFF(object_users), 1u << 20);
  w64(t + 0x30, G(streams_do)), w64(t + 0xd0, G(streams_do)), w64(t + 0xd8, G(streams_do)), t += 0x400;
  w64(maker, t), w64(t + 0x20, G(still_right)), w64(t + 0x28, G(makes)), w32(maker + RC_OFF(object_users), 1u << 20);
  w32(maker + 0x40, below(2)), w64(maker + 0x48, below(2) ? shader : 0), t += 0x400;
  w64(streams, t), w64(t + 8 * RC_SLOT(object_free), G(ends)),
      w32(streams + RC_OFF(object_users), below(3) ? 1 + below(4) : 0);
  w32(shader + 0x40, !below(4));
  w64(list, M + LIST), w32(list + 8, below(5)), w32(list + RC_OFF(batch_room), 1 + below(8)), w32(list + 0x10, 8);
  const int left = k >= n || !there || !has_shader || asked == 1 || (asked == 2 && change);
  BOTH("a mesh drawn on its own", mesh_drawn, left, 1, renderer, mesh);
}

static void run(void) {
  static const busy_given of[] = {IN_PLACE(draw_texture_bind), IN_PLACE(draw_constants_set),
                                  // what only the game's own calls
                                  {0x100ea9b90, s_material, NULL}, {0x1012e2340, s_name, NULL},
                                  {0x1012e2490, s_name_copy, NULL}, {0x1012e23e0, s_name_end, NULL}};
  given(of, X86 ? COUNT(of) : 2);
  quiet(1);
  for (int no = 0; no < 60000; no++) place(no), pass(no), drawn(no);
  quiet(0);
}
int main(int argc, char **argv, char **envp) { return busy_main("passes_test", run, argc, argv, envp); }
