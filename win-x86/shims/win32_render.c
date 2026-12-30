// More of the engine's Direct3D 9 renderer, native (docs/windows/DESIGN.md "Native drawing"): what win32_draw.c still
// called the engine's own code for, or is called by for every mesh. Here is what finds, counts and works out something
// in the engine's own records; what asks Direct3D for something is there. The same switch, LP_NATIVE_DRAW.
//
// As there, whatever a function doesn't know goes to the engine's own. The search for a mesh's textures does the same
// again when it is done twice, so a call can be given back in its middle: the engine's own then does all of it.
//
// =check: the native one runs and writes down what it changed, the changes are taken back, the engine's own runs, and
// what is there afterwards is held to what the native one had left.
#include "rc_abi.h"
#include "win32_draw.h"
#include "win32_efd.h"
#include "win32_native.h"
#include "win32_render.h"

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }
static inline uint16_t rd16(uint32_t g) {
  uint16_t v;
  memcpy(&v, RC32_H(g), 2);
  return v;
}
static inline void ahead(uint32_t g) { __builtin_prefetch(RC32_H(g)); }

// --- the check's record of what is changed ------------------------------------------------------------------------
// (one thread draws at a time, so there is one record; what another thread draws in the meantime isn't compared)
enum { MOST = 4096 };
static struct {
  struct {
    uint32_t g, was, is;
  } at[MOST];
  int n, lost;
} changes;
static _Thread_local int noting;
static __attribute__((noinline)) void note(uint32_t g, uint32_t v, int byte) {
  if (changes.n == MOST) {  // (nothing more is changed: the call is the engine's then)
    changes.lost = 1;
    return;
  }
  // a byte is kept with the three beside it, so that all can be taken back in the opposite order
  changes.at[changes.n].g = g, changes.at[changes.n++].was = rd(g);
  if (byte) *(uint8_t *)RC32_H(g) = (uint8_t)v;
  else w32_wr32(g, v);
}
static inline void wr(uint32_t g, uint32_t v) {
  if (__builtin_expect(noting, 0)) note(g, v, 0);
  else w32_wr32(g, v);
}
static inline void wr8(uint32_t g, uint8_t v) {
  if (__builtin_expect(noting, 0)) note(g, v, 1);
  else *(uint8_t *)RC32_H(g) = v;
}
static inline void add(uint32_t g, uint32_t by) { wr(g, rd(g) + by); }
static void note_begin(void) { changes.n = changes.lost = 0, noting = 1; }
static void note_undone(void) {
  noting = 0;
  for (int k = 0; k < changes.n; k++) changes.at[k].is = rd(changes.at[k].g);
  for (int k = changes.n; k--;) w32_wr32(changes.at[k].g, changes.at[k].was);
}
static int note_held(void) {
  int same = 1;
  for (int k = 0; k < changes.n; k++) same &= rd(changes.at[k].g) == changes.at[k].is;
  return same;
}

// --- the textures of a mesh ---------------------------------------------------------------------------------------
// A shader's passes say for each stage which texture it samples: one of the mesh's own, by its place in the mesh's
// property, one its lights cast, a light's shadows, or one of the shader's. Before a mesh is drawn the ones that are
// the mesh's or its lights' are looked up and written into the stages, with how they are sampled. The engine counts
// itself into every stage and out again as it goes, with two calls of Windows and two locked instructions each; the
// pass has it all the while, so that is left out here.
//
// A stage's map of states has each kind of state in groups, by who has set them, with a byte for each state it has and
// how many those are.
static inline void sampler_own(uint32_t map, uint32_t k, uint32_t v) {
  const uint32_t own = map + RC_OFF(map_has_sampler_own) + k, plain = map + RC_OFF(map_has_sampler) + k,
                 saved = map + RC_OFF(map_has_sampler_saved) + k;
  const uint8_t had = rd8(own), s = rd8(saved);
  if (!had) {
    if (rd8(plain)) {
      add(map + RC_OFF(map_sampler_count), -1u);
      wr8(plain, 0);
      if (s) add(map + RC_OFF(map_sampler_saved_count), -1u);
    }
    wr8(own, 1);
    add(map + RC_OFF(map_sampler_own_count), 1);
  } else if (s) {
    add(map + RC_OFF(map_sampler_saved_count), -1u);
  }
  wr(map + RC_OFF(map_sampler_own) + 4 * k, v);
  if (s) wr8(saved, 0);
}
// Which coordinates a stage takes: the texture's number goes into the low half of the state
static void stage_coordinates(uint32_t st, uint32_t number) {
  enum { K = 11 };  // Direct3D's D3DTSS_TEXCOORDINDEX
  const uint32_t map = rd(st + RC_OFF(stage_map)), own = map + RC_OFF(map_has_stage_own) + K,
                 plain = map + RC_OFF(map_has_stage) + K, own_at = map + RC_OFF(map_stage_own) + 4 * K,
                 plain_at = map + RC_OFF(map_stage) + 4 * K;
  const uint8_t has_own = rd8(own), has = rd8(plain);
  const uint32_t was = has_own ? rd(own_at) : has ? rd(plain_at) : rd(st + RC_OFF(stage_number));
  const uint32_t v = (was & 0xffff0000u) | (number & 0xff);
  if (has_own || !has) {
    if (!has_own) wr8(own, 1), add(map + RC_OFF(map_stage_own_count), 1);
    wr(own_at, v);
  } else {
    wr(plain_at, v);
  }
}

typedef struct {
  uint32_t texture, clamp, filter, sharp;
} sampled;

// The property of a mesh of one kind, or 0 for none; NOT_KNOWN when a property's class answers in another way than the
// engine's classes do, whose method gives a number and nothing else
#define NOT_KNOWN 0xffffffffu
static uint32_t property_of(uint32_t mesh, uint32_t kind) {
  for (uint32_t e = rd(mesh + RC_OFF(object_properties)), next; e; e = next) {
    const uint32_t p = rd(e + 8);
    next = rd(e);
    if (!p) continue;
    const uint8_t *code = RC32_H(rd(rd(p) + 4 * RC_SLOT(property_kind)));
    uint32_t is;
    if (code[0] != 0xb8 || code[5] != 0xc3) return NOT_KNOWN;  // (mov eax, kind; ret)
    memcpy(&is, code + 1, 4);
    if (is == kind) return p;
  }
  return 0;
}

// How a texture is sampled where one of the engine's records says so
static inline void sampled_as(uint32_t use, sampled *s) {
  const uint32_t f = rd16(use + RC_OFF(use_flags));
  s->texture = rd(use + RC_OFF(use_texture)), s->sharp = rd16(use + RC_OFF(use_sharp));
  s->clamp = f >> 12 & 3, s->filter = f >> 8 & 15;
}

// One of the mesh's own textures, by the numbers a shader gives them; PAIRS: this shader knows those of a pair. 0: this
// is for the engine's own
static int own_texture(uint32_t call, uint32_t st, uint32_t which, int pairs, sampled *s) {
  enum { FROM_BASE = 0, FROM_SHADERS = 1 << 24, FROM_MORE = 2 << 24, FROM_PAIR = 3 << 24, FROM_PAIR_TOO = 4 << 24 };
  const uint32_t from = which & 0x0f000000;
  if (pairs && (from == FROM_PAIR || from == FROM_PAIR_TOO)) {
    enum { KIND = 14 };
    const uint32_t p = property_of(rd(call), KIND), made = p && p != NOT_KNOWN ? rd(p + RC_OFF(pair_made)) : 0;
    if (p == NOT_KNOWN) return 0;
    if (made) s->texture = rd(made + (from == FROM_PAIR ? RC_OFF(pair_first) : RC_OFF(pair_second)));
    return 1;
  }
  const uint32_t p = rd(rd(call + RC_OFF(draw_properties)) + RC_OFF(props_textures)), k = which & 0xffff;
  uint32_t t = 0;
  if (from == FROM_BASE) {
    const uint32_t n = (which >> 20 & 15) - 2;
    if (n >= 8) return 1;
    t = rd(rd(p + RC_OFF(textures_list)) + 4 * n);
  } else if (from == FROM_SHADERS) {
    if (k >= (uint32_t)rd16(p + RC_OFF(textures_count)) - 8) return 1;
    t = rd(rd(p + RC_OFF(textures_list)) + 4 * k + 32);
  } else if (from == FROM_MORE) {
    const uint32_t more = rd(p + RC_OFF(textures_more));
    if (!more || k >= rd16(more + RC_OFF(more_count))) return 1;
    t = rd(rd(more + RC_OFF(more_list)) + 4 * k);
  }
  if (!t) return 1;
  sampled_as(t, s);
  if (which >> 28 == 1) stage_coordinates(st, rd16(t + RC_OFF(use_flags)));
  return 1;
}

// The Nth light of a list that is on
static uint32_t light_on(uint32_t e, uint32_t n) {
  for (uint16_t k = 0; e;) {
    const uint32_t x = rd(e + 4);
    e = rd(e);
    if (x && rd8(x + RC_OFF(light_on)) == 1 && k++ == n) return x;
  }
  return 0;
}
// The Nth light of a kind that has shadows; 0: there is none, and the engine's own reads from no light at all
static uint32_t light_of(uint32_t e, uint32_t kind, uint32_t n) {
  for (uint32_t k = 0; e; e = rd(e)) {
    const uint32_t x = rd(e + 4);
    if (!x) return 0;
    if (rd8(x + RC_OFF(light_kind)) == kind && (rd8(x + RC_OFF(light_on)) & 1) && k++ == n) return x;
  }
  return 0;
}
// A texture that is a light's, WHICH: what it is in the upper byte, and the how manieth
static int light_texture(uint32_t lights, uint32_t which, uint32_t light, sampled *s) {
  enum { AROUND = 8, SHADOW_CAST, LIGHT_CAST, FOG, SHADOWS_OF_5, SHADOWS_OF_6, SHADOWS_OF_7, NOISE };
  const uint32_t n = light & 0xff;
  uint32_t x = 0;
  if (!lights) return 1;
  switch (light >> 8) {
    case AROUND: x = rd(lights + RC_OFF(lights_around)); break;
    case SHADOW_CAST: x = light_on(rd(lights + RC_OFF(lights_shadows_cast)), n); break;
    case LIGHT_CAST: x = light_on(rd(lights + RC_OFF(lights_cast)), n); break;
    case FOG: x = rd(lights + RC_OFF(lights_fog)); break;
    case SHADOWS_OF_5:
    case SHADOWS_OF_6:
    case SHADOWS_OF_7: {
      static const uint8_t kinds[3] = {5, 6, 7};
      const uint32_t of = light_of(rd(lights + RC_OFF(lights_list)), kinds[(light >> 8) - SHADOWS_OF_5], n);
      const uint32_t shadows = of ? rd(of + RC_OFF(light_shadows)) : 0;
      if (!shadows || rd(shadows + RC_OFF(shadows_map_of)) != RC_ADDR(shadow_map_of)) return 0;
      const uint32_t t = rd(shadows + RC_OFF(shadows_map));
      if (!t) return 0;
      sampled_as(t, s);
      return 1;
    }
    case NOISE: {
      const uint32_t all = rd(RC_ADDR(shadow_makers)), k = rd(all + RC_OFF(makers_now));
      if ((int32_t)k < 0) return 0;
      const uint32_t t = rd(rd(rd(all + RC_OFF(makers_list)) + 4 * k) + RC_OFF(maker_noise));
      if (!t) return 1;
      const uint32_t f = rd16(t + RC_OFF(use_flags));
      s->texture = rd(t + RC_OFF(use_texture)), s->clamp = f >> 9 & 15, s->filter = f >> 2 & 0x7f;
      return 1;
    }
    default: return 1;
  }
  if (!x || ((light >> 8 == AROUND || light >> 8 == FOG) && !rd8(x + RC_OFF(light_on)))) return 1;
  if (which >> 28 == 1) return 0;  // (its place is worked out for the stage, by a function for each way to cast it)
  s->texture = rd(x + RC_OFF(cast_texture)), s->filter = rd(x + RC_OFF(cast_filter));
  s->clamp = rd(x + RC_OFF(cast_clamp)), s->sharp = rd16(x + RC_OFF(cast_sharp));
  return 1;
}

// The stages of all of a shader's passes for the mesh of CALL. 0: the engine's own has to do it
int w32_mesh_textures(uint32_t shader, uint32_t call) {
  const uint32_t passes = rd(shader + RC_OFF(shader_passes)), n = rd16(shader + RC_OFF(shader_passes_listed));
  const uint32_t sharpest = rd16(rd(RC_ADDR(texture_renderer)) + RC_OFF(renderer_sharpest));
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t pass = rd(passes + 4 * k);
    if (!pass) continue;
    const uint32_t room = rd(pass + RC_OFF(pass_stages_room)), used = rd16(pass + RC_OFF(pass_stages_used)),
                   list = rd(pass + RC_OFF(pass_stages)), last = room < used ? room : used;
    for (uint32_t j = 0; j < last; j++) ahead(rd(list + 4 * j));
    for (uint32_t j = 0; j < last; j++) {
      const uint32_t st = rd(list + 4 * j);
      if (!st) continue;
      if (!rd(st + RC_OFF(object_users))) return 0;  // (nobody has it: counted in and out, it would be freed)
      const uint32_t which = rd(st + RC_OFF(stage_which)), light = rd16(st + RC_OFF(stage_light));
      sampled s = {0, 0, 0, 1};
      if (light ? !light_texture(rd(call + RC_OFF(draw_effects)), which, light, &s)
                : which && !own_texture(call, st, which, 1, &s))
        return 0;
      const uint32_t map = rd(st + RC_OFF(stage_map));
      const uint32_t clamps = (uint32_t)RC_ADDR(texture_clamps) + 8 * s.clamp,
                     filters = (uint32_t)RC_ADDR(texture_filters) + 12 * s.filter;
      // Direct3D's sampler states by the engine's numbers for them: how it goes on past the sides, how it is made
      // larger and smaller, between its sizes, and how sharp it is seen from the side
      wr(st + RC_OFF(stage_texture), s.texture);
      sampler_own(map, 0, rd(clamps)), sampler_own(map, 1, rd(clamps + 4));
      sampler_own(map, 4, rd(filters + 4)), sampler_own(map, 5, rd(filters)), sampler_own(map, 6, rd(filters + 8));
      sampler_own(map, 9, s.sharp < sharpest ? s.sharp : sharpest);
    }
  }
  return 1;
}

// The same of the engine's other kind of shader that looks for a mesh's textures: a stage gets its texture and, where
// one says so, the coordinates; how it is sampled matters only where a state has been saved (that is for the engine's
// own, and rare). Its numbers for the lights are others, and it doesn't ask whether a light that casts a texture is on.
static uint32_t nth_of(uint32_t e, uint32_t n) {
  for (; e; e = rd(e))
    if (!n--) return rd(e + 4);
  return 0;
}
static int light_texture_plain(uint32_t lights, uint32_t which, uint32_t light, sampled *s) {
  enum { ANY_OF_2 = 2, ANY_OF_4 = 4, OF_5, OF_7 = 7, AROUND, SHADOW_CAST, LIGHT_CAST, FOG };
  const uint32_t n = light & 0xff, what = light >> 8;
  if (what < ANY_OF_2 || what > FOG) return 1;
  if (!lights) return what < AROUND;
  if (what < AROUND) {
    const uint32_t list = rd(lights + RC_OFF(lights_list));
    uint32_t of = 0, left = n;
    for (uint32_t e = list; e && !of; e = rd(e)) {
      const uint32_t x = rd(e + 4);
      if (!x) return 0;
      if (rd8(x + RC_OFF(light_kind)) == what && (rd8(x + RC_OFF(light_on)) & 1) && !left--) of = x;
    }
    // (of the first three kinds: one that isn't there is one of the kinds with shadows of their own)
    if (!of && what <= ANY_OF_4) of = light_of(list, what + 3, left);
    const uint32_t shadows = of ? rd(of + RC_OFF(light_shadows)) : 0;
    if (!shadows) return 1;
    if (rd(shadows + RC_OFF(shadows_map_of)) != RC_ADDR(shadow_map_of)) return 0;
    if (rd(shadows + RC_OFF(shadows_map))) sampled_as(rd(shadows + RC_OFF(shadows_map)), s);
    return 1;
  }
  const uint32_t x = what == AROUND        ? rd(lights + RC_OFF(lights_around))
                     : what == FOG         ? rd(lights + RC_OFF(lights_fog))
                     : what == SHADOW_CAST ? nth_of(rd(lights + RC_OFF(lights_shadows_cast)), n)
                                           : nth_of(rd(lights + RC_OFF(lights_cast)), n);
  if (!x) return 1;
  s->texture = rd(x + RC_OFF(cast_texture));
  return which >> 28 != 1;  // (as above)
}
int w32_mesh_textures_plain(uint32_t shader, uint32_t call) {
  const uint32_t passes = rd(shader + RC_OFF(shader_passes)), n = rd16(shader + RC_OFF(shader_passes_listed));
  for (uint32_t k = 0; k < n; k++) {
    const uint32_t pass = rd(passes + 4 * k);
    if (!pass) continue;
    const uint32_t room = rd(pass + RC_OFF(pass_stages_room)), used = rd16(pass + RC_OFF(pass_stages_used)),
                   list = rd(pass + RC_OFF(pass_stages)), last = room < used ? room : used;
    for (uint32_t j = 0; j < last; j++) ahead(rd(list + 4 * j));
    for (uint32_t j = 0; j < last; j++) {
      const uint32_t st = rd(list + 4 * j);
      if (!st) continue;
      const uint32_t map = rd(st + RC_OFF(stage_map));
      if (!rd(st + RC_OFF(object_users)) || (map && rd(map + RC_OFF(map_sampler_saved_count)))) return 0;
      const uint32_t which = rd(st + RC_OFF(stage_which)), light = rd16(st + RC_OFF(stage_light));
      sampled s = {0, 0, 0, 1};
      if (light ? !light_texture_plain(rd(call + RC_OFF(draw_effects)), which, light, &s)
                : which && !own_texture(call, st, which, 0, &s))
        return 0;
      wr(st + RC_OFF(stage_texture), s.texture);
    }
  }
  return 1;
}

// Either of the two, called as the game does
static void textures_found(rc_ctx *c, int (*native)(uint32_t, uint32_t), rc_fn own, const char *name) {
  const int m = noting ? W32_GAMES_OWN : w32_native_mode(&w32_native_draw, 1);
  const uint32_t shader = (uint32_t)c->r[1], call = rd((uint32_t)c->r[4] + 4);
  if (m == W32_BOTH) {
    note_begin();
    const int done = native(shader, call) && !changes.lost;
    note_undone();
    own(c);
    if (done) w32_native_checked(&w32_native_draw, name, note_held());
  } else if (m == W32_NATIVE && native(shader, call)) {
    w32_guest_ret(c, 0, 4);
  } else {
    own(c);
  }
}
void RC_WFN(mesh_textures_find)(rc_ctx *c);
void RC_FN(mesh_textures_find)(rc_ctx *c) {
  textures_found(c, w32_mesh_textures, RC_WFN(mesh_textures_find), "mesh_textures_find");
}
void RC_WFN(mesh_textures_find_plain)(rc_ctx *c);
void RC_FN(mesh_textures_find_plain)(rc_ctx *c) {
  textures_found(c, w32_mesh_textures_plain, RC_WFN(mesh_textures_find_plain), "mesh_textures_find_plain");
}

// --- a mesh on its own --------------------------------------------------------------------------------------------
// What is seen is drawn mesh by mesh: each is put into a batch of one, which its shader then draws. The mesh has the
// shader, and the streams made for it, with the material it wears; where that isn't so yet, or the material may have
// changed, the engine's own makes and asks for it.
static uint32_t shader_of(uint32_t mesh, uint32_t *of) {
  const uint32_t k = rd(mesh + RC_OFF(mesh_material));
  if (k >= rd(mesh + RC_OFF(mesh_materials_used))) return 0;
  const uint32_t m = *of = rd(mesh + RC_OFF(mesh_materials)) + RC_OFF(mesh_material_size) * k,
                 asked = rd(m + RC_OFF(mesh_material_asked));
  if (!rd(m + RC_OFF(mesh_material_maker)) || asked == 1) return 0;
  if (asked == 2 && rd8(mesh + RC_OFF(mesh_materials_change))) return 0;
  return rd(m);
}
static uint32_t users(uint32_t obj, int by) {
  return (uint32_t)__atomic_add_fetch((int32_t *)RC32_H(obj + RC_OFF(object_users)), by, __ATOMIC_SEQ_CST);
}
// A method of the guest's, SELF in ecx, with one argument or none
static void method_called(rc_ctx *c, uint32_t fn, rc_fn native, uint32_t self, const uint32_t *arg) {
  enum { BACK = 0x0d3d9002 };
  const uint32_t esp = (uint32_t)c->r[4], sp = esp - (arg ? 8 : 4), ret_to = c->ret_to;
  w32_wr32(sp, BACK);
  if (arg) w32_wr32(sp + 4, *arg);
  c->r[1] = self, c->r[4] = sp;
  if (native) native(c);
  else RC32_ICALL(c, fn);
  if (c->ret_to != BACK) rc_fail("the engine's renderer returned to another address", c->ret_to);
  c->ret_to = ret_to, c->r[4] = esp;
}

// void(void *renderer [ecx], void *mesh)
void RC_FN(batch_draw)(rc_ctx *c);
void RC_WFN(mesh_drawn)(rc_ctx *c);
void RC_FN(mesh_drawn)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_draw, 1);
  const uint32_t renderer = (uint32_t)c->r[1], mesh = rd((uint32_t)c->r[4] + 4);
  const uint32_t batch = rd(RC_ADDR(batch_of_one));
  uint32_t of = 0, shader = 0;
  if (m != W32_GAMES_OWN && !rd8(renderer + RC_OFF(renderer_still))) shader = shader_of(mesh, &of);
  if (!shader || !batch || !rd(batch + RC_OFF(batch_room))) {  // (without room for one the list is made first)
    RC_WFN(mesh_drawn)(c);
    return;
  }
  const uint32_t streams = rd(of + RC_OFF(mesh_material_streams));
  const int drawn = streams && rd(streams + RC_OFF(streams_decl));
  if (m == W32_BOTH) {
    RC_WFN(mesh_drawn)(c);
    w32_native_checked(&w32_native_draw, "mesh_drawn",
                       rd(of + RC_OFF(mesh_material_asked)) == 2 &&
                           (!drawn || (rd(batch + 4) == 1 && rd(rd(batch)) == mesh)));
    return;
  }
  w32_wr32(of + RC_OFF(mesh_material_asked), 2);
  if (drawn) {
    users(streams, 1);
    w32_wr32(rd(batch), mesh), w32_wr32(batch + 4, 1);
    const uint32_t fn = rd(rd(shader) + 4 * RC_SLOT(shader_batch));
    method_called(c, fn, fn == (uint32_t)RC_ADDR(batch_draw) ? RC_FN(batch_draw) : 0, shader, &batch);
  }
  if (streams && (drawn ? !users(streams, -1) : !rd(streams + RC_OFF(object_users))))
    method_called(c, rd(rd(streams) + 4 * RC_SLOT(object_free)), 0, streams, 0);
  w32_guest_ret(c, 0, 4);
}
