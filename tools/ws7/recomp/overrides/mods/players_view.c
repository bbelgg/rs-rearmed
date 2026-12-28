// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): where each highway is on the screen.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch at 2.
//
// What the game has for two. Everything drawn belongs to an entity, and an entity to a group: 10 and 11 are what
// Player 1's and Player 2's part of a song made (the number game_part_set has says whose is made now). Each of the
// two has a view, the list of what is drawn in it, and a render click, a view drawn through a camera into a part
// of the screen. The pipeline has the two rectangles of each (where the picture goes, and what is seen of it), and
// copies them into the clicks and the cameras for each frame.
//
// What is added for players 3 and 4: groups 12 and 13, a view and a click each, made as the game makes its own and
// put in the same place of the frame, and the camera their part of the song asks for. The two of the game's keep
// their views and clicks, with other rectangles while more than two play. The clicks of ours are on for a frame
// with a highway of theirs in it, and are the game's to skip otherwise.
//
// How a picture gets to its part of the screen. A step of the frame (the glow) takes every picture for one of the
// whole screen, so each is drawn over the whole of it, through a camera that sees as much more as puts the highway
// in its place (rs_players_see), and a box for what is seen of it, which is not to outlast the click: it would cut
// what is cleared next. What is drawn many at once has no entity and goes by the part that is worked on. The room is
// left out, and the guitars' heads: ours never come into a view, the two of the game's are hidden for each frame.
//
// The tuner of a song's pause menu is for two, one above the other, and so is the picture while it is on: the game's
// own, with the room and the heads, and ours off. The song's comes back as the tuner is left. The objects' effects
// (the strings' glow, the mask of the headstocks) are drawn once for each camera they know, over the whole picture,
// and they know Player 3's from the song: at the tuner the cameras of ours see nothing.
#include <math.h>
#include <string.h>

#include "rc_mid.h"
#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define GROUP 12  // Player 3's, and Player 4's the next
#define GROUP_HALVES 0x20   // the entity is in both halves, and in the single picture
#define GROUP_EVERY 200     // in those, and in the list of everything
#define CLEAR_DEPTH 6       // what the two of the game clear before they draw: depth and stencil, not the colour,
#define CLEAR_ALL 7         // which the first of ours does, the first of all that are drawn

int rs_players_layout(int players, int player, rs_players_cell *out) {
  static const rs_players_cell QUARTER[RS_PLAYERS_MAX] = {
      {{0, .5f, 1, .5f}, {0, .5f, 1, .5f}},
      {{.5f, 1, 1, .5f}, {.5f, 1, 1, .5f}},
      {{0, .5f, .5f, 0}, {0, .5f, .5f, 0}},
      {{.5f, 1, .5f, 0}, {.5f, 1, .5f, 0}},
  };
  static const rs_players_cell LOWER_HALF = {{0, 1, 1, 0}, {0, 1, .5f, 0}};
  if (players <= RS_PLAYERS_GAME || players > RS_PLAYERS_MAX || player < 0 || player >= players) return 0;
  // three: the first has the lower half, and the other two the upper quarters, side by side
  *out = players != 3 ? QUARTER[player] : player ? QUARTER[player - 1] : LOWER_HALF;
  return 1;
}

void rs_players_see(const float own[4], const rs_players_cell *cell, float out[4]) {
  const float *v = cell->view, w = (own[1] - own[0]) / (v[1] - v[0]), h = (own[2] - own[3]) / (v[2] - v[3]);
  out[0] = own[0] - v[0] * w;
  out[1] = out[0] + w;
  out[3] = own[3] - v[3] * h;
  out[2] = out[3] + h;
}

static const float WHOLE[4] = {0, 1, 1, 0};
#define U64(p) ((uint64_t)(uintptr_t)(p))

static struct {
  uint64_t view, click;
  uint64_t camera;  // the entity their part of the song has for a camera, as the game numbers them; 0: none
} g_v[RS_PLAYERS_MORE];
static int g_players;         // how many play the song that is on; 0: the picture is the game's own business
static int g_tuner;           // and how many do while its tuner has the picture, 0 when it hasn't
static uint64_t g_pipeline;   // the one the two were made in
// The steps of a frame that draw the room (the background, the loft and what is drawn after its blur, the venue), the
// first of the pipeline's own: off while more than two play, whose highways are on black
#define ROOM_STEPS 4
static uint8_t g_room[ROOM_STEPS];  // what they were
static float g_was[RS_PLAYERS_GAME][4];  // what the game shows of its two
static uint8_t *g_mem;        // room in the game's memory
enum { OUT = 0, ID = 16, FRUSTUM = 32, CLIP = 96, ENTITY = 112, NAME = 128, SIZE = 192 };

static uint64_t ref(uint64_t object) {
  if (object) __atomic_add_fetch(&AT(int32_t, object, RC_OFF(scene_object_refs)), 1, __ATOMIC_ACQ_REL);
  return object;
}

static uint64_t pipeline(void) {
  uint64_t holder = rs_g_holder();
  return holder ? rs_g_at(holder, RC_OFF(scene_pipeline)) : 0;
}

static uint64_t holder_part(void) {
  uint64_t holder = rs_g_holder();
  uint64_t spawner = holder ? rs_g_at(holder, RC_OFF(scene_spawner)) : 0;
  return spawner ? (uint64_t)AT(int32_t, spawner, RC_OFF(scene_spawner_part)) : 0;
}

// --- the views and the clicks ------------------------------------------------------------------------------
// The lists here are the engine's, words of the width of the game's pointers: next, previous, item in an entry, and
// first, last, count after the list's own table, which has a method that makes an entry
enum { NEXT, PREV, ITEM };
enum { TABLE, FIRST, LAST, COUNT };
static uint64_t word(uint64_t object, int i) { return rs_g_at(object, i * rc_guest_ptr_size); }
static void word_set(uint64_t object, int i, uint64_t v) { rs_g_set_at(object, i * rc_guest_ptr_size, v); }

// An entry with the item, put before `beside`, 0: at the end
static int entry_add(uint64_t list, uint64_t item, uint64_t beside) {
  const uint64_t e = OV_VCALL(list, RC_SLOT(scene_list_entry));
  if (!e) return 0;
  const uint64_t prev = word(beside ? beside : list, beside ? PREV : LAST);
  word_set(e, ITEM, ref(item));
  word_set(e, NEXT, beside);
  word_set(e, PREV, prev);
  word_set(prev ? prev : list, prev ? NEXT : FIRST, e);
  word_set(beside ? beside : list, beside ? PREV : LAST, e);
  AT(uint32_t, list, COUNT * rc_guest_ptr_size)++;
  return 1;
}

// The list of the step of the frame that the click of the game's second half is in, and its entry there
static uint64_t step_of(uint64_t pipe, uint64_t click, uint64_t *at) {
  uint64_t steps[16];
  int n = 0;
  uint64_t frames = rs_g_at(pipe, RC_OFF(scene_frames));
  const uint64_t end = rs_g_at(pipe, RC_OFF(scene_frames_end));
  for (; frames && frames < end && n < 8; frames += (unsigned)rc_guest_ptr_size)
    if (word(frames, 0)) steps[n++] = rs_g_at(word(frames, 0), RC_OFF(scene_frame_step));
  // the pipeline's own seven, one after another
  for (int i = 0; i < 7; i++) steps[n++] = rs_g_at(pipe, RC_OFF(scene_steps) + i * rc_guest_ptr_size);
  for (int i = 0; i < n; i++) {
    if (!steps[i]) continue;
    const uint64_t list = steps[i] + (uint64_t)RC_OFF(scene_step_clicks);
    for (uint64_t e = word(list, FIRST); e; e = word(e, NEXT))
      if (word(e, ITEM) == click) {
        *at = e;
        return list;
      }
  }
  return 0;
}

// A view's constructor, and that of a click's processor with what the game makes its own clicks' with: Learn & Play
// has the first in place, on top of what a view is made from
static void view_construct(uint64_t view) {
  if (RS_G64()) {
    OV_GUEST(scene_view_ctor, view);
    return;
  }
  OV_GUEST(scene_view_base, view);
  word_set(view, 0, RC_GUEST((const void *)(uintptr_t)RC_GA(scene_view_table)));
  rs_g_set_at(view, RC_OFF(scene_view_camera), 0);
  rs_g_set_at(view, RC_OFF(scene_view_sorter), 0);
  const uint64_t list = view + (uint64_t)RC_OFF(scene_view_list);
  word_set(list, TABLE, RC_GUEST((const void *)(uintptr_t)RC_GA(scene_view_list_table)));
  word_set(list, FIRST, 0);
  word_set(list, LAST, 0);
  word_set(list, COUNT, 0);
  AT(uint8_t, view, RC_OFF(scene_view_open)) = 1;
}

static void processor_construct(uint64_t processor) {
  const float floats[] = {0, -1};
  if (!RS_G64()) {
    uint32_t last;
    memcpy(&last, &floats[1], 4);
    const uint64_t args[] = {0, 0, last}, regs[8] = {[6] = processor};  // itself in esi
    rc_call_name_regs("scene_processor_ctor", args, 3, regs, 1u << 6);
    return;
  }
  const uint64_t ints[] = {processor, 0x20, 0x25, 0x200, 0x80};
  uint64_t xmm[2] = {0, 0};
  memcpy(&xmm[0], &floats[0], 4);
  memcpy(&xmm[1], &floats[1], 4);
  rc_call_guest(RC_GA(scene_processor_ctor), ints, 5, xmm, 2, NULL);
}

static int view_make(int i, uint64_t step, uint64_t beside) {
  uint64_t view = OV_GUEST(efd_alloc, (uint64_t)RC_OFF(rs_object_size_scene_view), 0);
  uint64_t click = OV_GUEST(efd_alloc, (uint64_t)RC_OFF(rs_object_size_scene_click), 0);
  uint64_t processor = OV_GUEST(efd_alloc, (uint64_t)RC_OFF(rs_object_size_scene_processor), 0);
  if (!view || !click || !processor) return 0;
  view_construct(view);
  rs_g_set_at(view, RC_OFF(scene_view_sorter), ref(OV_GUESTV(scene_sorter_new, NULL, 0)));
  OV_GUEST(scene_click_ctor, click);
  AT(uint16_t, click, RC_OFF(scene_click_flags)) &= (uint16_t)~1;  // off, until a frame has their highway
  processor_construct(processor);
  rs_g_set_at(click, RC_OFF(scene_click_processor), ref(processor));
  AT(uint32_t, click, RC_OFF(scene_click_clear)) = i ? CLEAR_DEPTH : CLEAR_ALL;
  if (!entry_add(click + (uint64_t)RC_OFF(scene_click_views), view, 0) || !entry_add(step, click, beside)) return 0;
  g_v[i].view = ref(view);
  g_v[i].click = ref(click);
  return 1;
}

// Made once, at the first frame of the pipeline: what is in every half is put in each view as it appears, so they
// are there from the start
static int before_frame(rc_ctx *c, void *user) {
  (void)c; (void)user;
  // (nothing where the tables lack the pipeline's offsets: this hook is added before the view's other hook points,
  // which are missing then too, and a field read at RC_NO_OFF is outside any object)
  if (g_pipeline || !RC_HAS_OFF(scene_pipeline) || !RC_HAS_OFF(scene_click_lower)) return 0;
  uint64_t pipe = pipeline(), beside = pipe ? rs_g_at(pipe, RC_OFF(scene_click_lower)) : 0;
  if (!beside || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return 0;
  g_pipeline = pipe;
  uint64_t at = 0;
  const uint64_t step = step_of(pipe, beside, &at);
  int made = 0;
  for (int i = 0; step && i < rs_players_more(); i++) made += view_make(i, step, at);
  if (made != rs_players_more())
    rs_mods_logf("players: no picture for players 3 and 4 (the frame's steps are not as expected)");
  return 0;
}

static int mine_now(void);

// The head of each guitar with its pegs, which a small picture has no room for. Those of ours are in no view. The
// game's two have theirs from before the song, for the tuner's screen: they are hidden in each
// frame while more than two play, as the game shows a guitar again on its own.
#define HEADS 32
static uint64_t g_heads[HEADS];
static uint8_t g_own[HEADS];  // how the game has each in this song; 0: not looked at yet
enum { SHOWN = 1, HIDDEN };

static void hide(uint64_t node, int on) {
  uint16_t *flags = &AT(uint16_t, node, RC_OFF(ni_flags));
  *flags = (uint16_t)(on ? *flags | 1 : *flags & ~1);
}

static int headstock(uint64_t node) {
  uint64_t name = node ? rs_g_at(node, RC_OFF(ni_name)) : 0;
  return name && (!strncmp(RC_HOST(name), "MeshGuitarFrame", 15) || !strncmp(RC_HOST(name), "MeshGuitarPeg", 13));
}

static void head_comes(uint64_t node, int comes) {
  int at = -1;
  for (int i = 0; i < HEADS; i++) {
    if (g_heads[i] == node) g_heads[i] = 0;
    if (!g_heads[i]) g_own[at = i] = 0;
  }
  if (!comes || at < 0) return;
  g_heads[at] = node;
}

// A drawn thing comes or goes: 1 when the game must not place it itself (it is ours alone)
static int placed(uint64_t pipe, int group, uint64_t node, int64_t slot) {
  if (!pipe || pipe != g_pipeline || !g_v[0].view) return 0;
  const int comes = slot == RC_SLOT(scene_view_add);
  const int mine = group >= GROUP && group < GROUP + RS_PLAYERS_MORE ? group - GROUP : -1;
  if (headstock(node)) {
    if (mine >= 0) return 1;
    head_comes(node, comes);
  }
  if (mine < 0 && group != GROUP_HALVES && group != GROUP_EVERY) return 0;
  for (int i = 0; i < RS_PLAYERS_MORE; i++)
    if (g_v[i].view && (mine < 0 || mine == i)) OV_VCALL(g_v[i].view, slot, node);
  *(uint8_t *)(uintptr_t)RC_GA(scene_changed) = 1;
  return mine >= 0;
}

static int place(rc_ctx *c, uint64_t pipe, int group, uint64_t node, int64_t slot) {
  if (!placed(pipe, group, node, slot)) return 0;
  ov_ret_void(c);
  return 1;
}

// The group of an entity, by the place its id is at
static int group_of(uint64_t id) {
  if (RS_G64()) {
    uint64_t entity = OV_GUEST(scene_entity, rs_g_holder(), id);
    return entity ? (int)OV_GUEST(scene_entity_group, entity) : GROUP_EVERY;
  }
  const uint64_t things = rs_g_holder() + (uint64_t)RC_OFF(scene_things);
  const uint64_t thing = OV_GUEST(scene_things_find, things, id) & 0xffffffff;
  const uint64_t entity = thing && thing != things ? rs_g_at(thing, RC_OFF(scene_thing_place)) : 0;
  if (!entity) return GROUP_EVERY;
  const int group = AT(int32_t, entity, RC_OFF(scene_place_group));
  return group ? group : AT(int32_t, entity, RC_OFF(scene_place_group_own));
}

// An entity's id as an argument: its place on the Mac, the id itself in two words in Learn & Play, which is put in
// `at` for who asks for a place
static uint64_t id_arg(rc_args *a, uint8_t *at) {
  if (RS_G64()) return OV_U64(*a);
  uint32_t id[2];
  for (int i = 0; i < 2; i++) id[i] = OV_U32(*a);
  memcpy(at, id, sizeof id);
  return U64(at);
}

static int closed(uint64_t pipe) { return !pipe || AT(uint8_t, pipe, RC_OFF(scene_closed)); }

static int before_add(rc_ctx *c, void *user) {  // an entity's, by the group it is in
  (void)user;
  OV_ARGS(a, c);
  uint64_t pipe = RS_G_ARG(a);
  if (!g_mem || pipe != g_pipeline || closed(pipe)) return 0;
  uint64_t id = id_arg(&a, g_mem + ENTITY), node = RS_G_ARG(a);
  return place(c, pipe, group_of(id), node, RC_SLOT(scene_view_add));
}

static int before_remove(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t pipe = RS_G_ARG(a);
  if (!g_mem || pipe != g_pipeline) return 0;
  uint64_t id = id_arg(&a, g_mem + ENTITY), node = RS_G_ARG(a);
  return place(c, pipe, group_of(id), node, RC_SLOT(scene_view_remove));
}

static int before_add_to(rc_ctx *c, void *user) {  // no entity's, with the group
  (void)user;
  OV_ARGS(a, c);
  uint64_t pipe = RS_G_ARG(a);
  int group = (int)OV_U32(a);
  return closed(pipe) ? 0 : place(c, pipe, group, RS_G_ARG(a), RC_SLOT(scene_view_add));
}

static int before_remove_from(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t pipe = RS_G_ARG(a);
  int group = (int)OV_U32(a);
  return place(c, pipe, group, RS_G_ARG(a), RC_SLOT(scene_view_remove));
}

static int before_remove_all(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t pipe = RS_G_ARG(a);
  (void)OV_U64(a);
  return place(c, pipe, GROUP_HALVES, RS_G_ARG(a), RC_SLOT(scene_view_remove));
}

// What a part of a song puts in the half of its player, by questions that know the two: for ours neither is asked for.
// Nor is it for the glow of a guitar of ours that a tuner has: that goes in the tuner's half, which is its part's
static int before_add_halves(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t pipe = RS_G_ARG(a);
  (void)OV_U64(a);
  uint64_t node = RS_G_ARG(a);
  const int split = (uint8_t)OV_U32(a), upper = (uint8_t)OV_U32(a), lower = (uint8_t)OV_U32(a), group = mine_now();
  if (closed(pipe) || !split || upper != lower) return 0;
  if (!upper && !group) {
    const int half = (int)holder_part() - 1;
    if (rs_players_tuner_neck(half) != half) rc_mod_set_arg(c, half ? 5 : 4, 1);
    return 0;
  }
  return place(c, pipe, upper ? GROUP_HALVES : group, node, RC_SLOT(scene_view_add));
}

// --- whose a thing is --------------------------------------------------------------------------------------
static int mine_now(void) {  // the group of what is made now, 0 when it isn't one of ours
  int player = rs_players_of_game_id((int)holder_part());
  return player < 0 ? 0 : GROUP + player - RS_PLAYERS_GAME;
}

static int before_group_set(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t holder = RS_G_ARG(a), entity = RS_G_ARG(a);
  int group = mine_now();
  if (!group) return 0;
  OV_GUEST(entity_group_set, holder, entity, (uint64_t)group);
  ov_ret_void(c);
  return 1;
}

static int before_group(rc_ctx *c, void *user) {
  (void)user;
  int group = mine_now();
  if (!group) return 0;
  ov_ret_u64(c, (uint64_t)group);
  return 1;
}

// An entity made from a stored one gets its group in the maker: 10 or 11, or stays in none
#define DEEP 16
static _Thread_local uint64_t g_spawned[DEEP];
static _Thread_local int g_deep;
static int before_spawn(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (g_deep < DEEP) g_spawned[g_deep] = RS_G_ARG(a);
  g_deep++;
  return 0;
}

static void after_spawn(rc_ctx *c, void *user) {
  (void)user;
  if (--g_deep >= DEEP) return;
  int group = mine_now();
  if (!group) return;
  uint64_t out = g_spawned[g_deep], entity = out ? rs_g_ptr(RC_HOST(out)) : 0;
  if (!entity) return;
  const uint64_t was = c->r[0];
  OV_GUEST(entity_group_set, rs_g_holder(), entity, (uint64_t)group);
  c->r[0] = was;
}

// --- the cameras -------------------------------------------------------------------------------------------
static int before_song_camera(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  uint64_t camera = 0;
  const uint64_t id = id_arg(&a, (uint8_t *)&camera);
  if (RS_G64() && id) camera = *(uint64_t *)RC_HOST(id);
  int player = rs_players_of_game_id((int)(OV_U32(a) & 0xffff));
  if (player < 0) return 0;
  g_v[player - RS_PLAYERS_GAME].camera = camera;
  ov_ret_void(c);
  return 1;
}

static uint64_t camera_service(void) {
  uint64_t services = OV_GUESTV(service_manager, NULL, 0);
  const uint64_t id = (uint64_t)RC_OFF(camera_service_id);
  uint64_t at = services ? OV_VCALL(services, RC_SLOT(service_find), id) : 0;
  if (!at) return 0;
  memset(g_mem + OUT, 0, 8);
  return (uint8_t)OV_VCALL(at, RC_SLOT(object_query), id, U64(g_mem + OUT)) ? rs_g_ptr(g_mem + OUT) : 0;
}

// The service's two questions, by the id's place on the Mac and by the id itself in Learn & Play
static uint64_t camera_id(int i) {
  *(uint64_t *)(g_mem + ID) = g_v[i].camera;
  return U64(g_mem + ID);
}
static uint64_t camera_record(int i, uint64_t service) {
  const uint64_t id = g_v[i].camera;
  *(uint64_t *)(g_mem + OUT) = 0;
  if (RS_G64()) OV_GUEST(camera_find, U64(g_mem + OUT), service, camera_id(i));
  else OV_GUEST(camera_find, U64(g_mem + OUT), (uint32_t)id, id >> 32, service);
  return rs_g_ptr(g_mem + OUT);
}
static void camera_follow(int i, uint64_t service) {
  const uint64_t id = g_v[i].camera, list = rs_g_at(g_pipeline, RC_OFF(scene_camera_list));
  if (RS_G64()) OV_GUEST(camera_update, service, camera_id(i), list);
  else OV_GUEST(camera_update, service, list, (uint32_t)id, id >> 32);
}

// The camera as the engine draws with it. The game's find gives a counted record that the service keeps too
static uint64_t camera_of(int i) {
  uint64_t service = g_v[i].camera ? camera_service() : 0;
  if (!service) return 0;
  uint64_t record = camera_record(i, service);
  if (!record) return 0;
  AT(int32_t, record, RC_OFF(camera_record_refs))--;
  return rs_g_at(record, RC_OFF(camera_record_camera));
}

// Each frame the cameras of the game's two follow their entities; then ours
static void after_cameras(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (!g_players || !g_pipeline) return;
  for (int i = 0; i < g_players - RS_PLAYERS_GAME; i++) {
    uint64_t service = g_v[i].camera ? camera_service() : 0;
    if (service) camera_follow(i, service);
  }
}

// The step for the objects' effects draws the glow of a guitar's strings through the camera that the guitar was given
// (guitar_camera), and a part of the song gives its guitar its own as that camera is turned on. The game has places for
// three such cameras (0x13d4310 in Learn & Play). The fourth part's gets none of them, so that part finds no camera to
// give, and Player 4's strings didn't glow. But the camera is there, as every picture of ours is drawn through it: the
// guitar gets it here, under the name by which the part takes it back as it ends.
#define SONG_CAMERAS 3
static void song_glow(int player, int again) {
  const uint64_t camera = camera_of(player - RS_PLAYERS_GAME), guitar = rs_players_guitar(player);
  if (!camera || !guitar) return;
  char *text = strcpy((char *)g_mem + NAME + RS_G_STRING, "GamePlaysong");
  rs_g_string_over(g_mem + NAME, text, SIZE - NAME - RS_G_STRING);
  if (again) OV_GUEST(guitar_camera_drop, guitar, U64(g_mem + NAME));
  OV_GUEST(guitar_camera, guitar, camera, U64(g_mem + NAME));
}

// A tuner that ends takes its camera back from the guitar, which gets the glow for the one below made again: as the
// tuner's part has it made, in the tuner's half of the picture. Made once more, it is where the part at work is
void rs_players_view_glow(int player) {
  if (g_mem && player >= RS_PLAYERS_GAME && player < (g_players ? g_players : g_tuner)) song_glow(player, 1);
}

static int before_camera_on(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint64_t part = RS_G_ARG(a);
  if (!g_mem || !part) return 0;
  uint64_t id;
  memcpy(&id, &AT(uint8_t, part, RC_OFF(part_camera_id)), sizeof id);
  for (int p = SONG_CAMERAS; p < g_players; p++) {
    if (g_v[p - RS_PLAYERS_GAME].camera != id) continue;
    song_glow(p, 0);
    return 0;
  }
  return 0;
}

// A song camera's own picture is for a whole screen, and every picture is drawn over the whole of it, as the game's
// two are: the glow of the strings is a step of its own that takes each for that. So a player's picture gets to its
// place in the camera: what the camera sees is made as much wider and higher as the place is smaller, on the sides
// the rest of the screen is on. Beside another highway it is a piece of the camera's picture (rs_players_closer).
static struct {
  float own[4], set[4];  // left, right, top and bottom, as the camera's and as they were made
} g_seen[RS_PLAYERS_MAX];

static void see(int player, uint64_t camera, uint8_t *frustum, const rs_players_cell *cell) {
  float f[4], own[4];
  memcpy(f, frustum, sizeof f);
  // a camera that nothing has set since has what was made here
  if (memcmp(f, g_seen[player].set, sizeof f)) memcpy(g_seen[player].own, f, sizeof f);
  memcpy(own, g_seen[player].own, sizeof own);
  rs_players_closer(player, camera, cell, own);
  rs_players_see(own, cell, f);
  memcpy(g_seen[player].set, f, sizeof f);
  memcpy(frustum, f, sizeof f);
  *(float *)(frustum + RC_OFF(frustum_offset)) = 0;
}

// The game gives the camera of its upper half an offset that moves the highway up into it: here it has none
static int before_frustum(rc_ctx *c, void *user) {
  (void)user;
  if (!g_players && !g_tuner) return 0;
  OV_ARGS(a, c);
  uint64_t camera = RS_G_ARG(a);
  uint8_t *f = OV_PTR(a, uint8_t);
  if (!f) return 0;
  // at the tuner they see what they did before it was made to fit a cell: the game begins with what the camera has
  for (int player = 0; g_tuner && player < RS_PLAYERS_GAME; player++)
    if (!memcmp(f + RC_OFF(frustum_rect), g_was[player], sizeof g_was[player]) &&
        !memcmp(f, g_seen[player].set, sizeof g_seen[player].set))
      memcpy(f, g_seen[player].own, sizeof g_seen[player].own);
  if (g_tuner) return 0;
  for (int player = 0; player < RS_PLAYERS_GAME; player++) {
    rs_players_cell cell;
    rs_players_layout(g_players, player, &cell);
    if (!memcmp(f + RC_OFF(frustum_rect), cell.cut, sizeof cell.cut)) see(player, camera, f, &cell);
  }
  return 0;
}

static void blind_again(void);
static void empty_halves(int on);
static uint64_t half_camera(int i);
static uint64_t g_halves[RS_PLAYERS_GAME];  // the cameras of the game's two halves in the song

// The frame is put together: the game has given every click that is on its camera and its place, and ours, off
// till now, get theirs
static void frame_begins(void) {
  if (g_tuner && g_pipeline) blind_again();
  if (g_tuner && g_pipeline) empty_halves(1);
  for (int i = 0; g_players && g_pipeline && i < RS_PLAYERS_GAME; i++) g_halves[i] = half_camera(i);
  for (int i = 0; g_players && i < HEADS; i++) {
    if (!g_heads[i]) continue;
    if (!(AT(uint16_t, g_heads[i], RC_OFF(ni_flags)) & 1)) g_own[i] = SHOWN;
    else if (!g_own[i]) g_own[i] = HIDDEN;
    hide(g_heads[i], 1);
  }
  if (!g_players || !g_pipeline || !AT(uint32_t, g_pipeline, RC_OFF(scene_split))) return;
  for (int i = 0; i < g_players - RS_PLAYERS_GAME; i++) {
    uint64_t camera = g_v[i].click ? camera_of(i) : 0;
    rs_players_cell cell;
    if (!camera || !rs_players_layout(g_players, i + RS_PLAYERS_GAME, &cell)) continue;
    uint8_t *f = g_mem + FRUSTUM;
    memcpy(f, &AT(uint8_t, camera, RC_OFF(camera_frustum)), (size_t)RC_OFF(frustum_size));
    memcpy(f + RC_OFF(frustum_rect), cell.cut, sizeof cell.cut);
    see(i + RS_PLAYERS_GAME, camera, f, &cell);
    OV_GUEST(camera_set_frustum, camera, U64(f));
    memcpy(&AT(float, camera, RC_OFF(camera_port)), WHOLE, sizeof WHOLE);
    memcpy(&AT(float, g_v[i].click, RC_OFF(scene_click_port)), WHOLE, sizeof WHOLE);
    memcpy(&AT(float, g_v[i].click, RC_OFF(scene_click_cut)), cell.cut, sizeof cell.cut);
    const uint64_t had = rs_g_at(g_v[i].view, RC_OFF(scene_view_camera));
    if (had != camera) {
      rs_g_set_at(g_v[i].view, RC_OFF(scene_view_camera), ref(camera));
      if (had && __atomic_sub_fetch(&AT(int32_t, had, RC_OFF(scene_object_refs)), 1, __ATOMIC_ACQ_REL) == 0)
        OV_VCALL(had, RC_SLOT(scene_object_delete));
    }
    AT(uint16_t, g_v[i].click, RC_OFF(scene_click_flags)) |= 1;
  }
}

// What is seen of a picture. Learn & Play cuts each click's itself, by its box in Direct3D. The Mac game gives OpenGL
// the part of the screen for it and never turns its test on: two pictures one above the other don't meet. Ours do, so
// the test is on for the views of a click that has a part.
#define SCISSOR_TEST 0x0C11
static int g_clip;
static void clip_off(void) {
  if (g_clip) OV_GUEST(gl_switch, SCISSOR_TEST, 0);
  g_clip = 0;
}

static int before_clip(rc_ctx *c, void *user) {
  (void)user;
  if (!g_players || !g_mem) return 0;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  const float *cut = OV_PTR(a, const float);
  if (!cut || !memcmp(cut, WHOLE, sizeof WHOLE)) {
    clip_off();
    return 0;
  }
  // the box from the corner below, in the order that makes x, y, width and height of it
  const float box[4] = {cut[0], cut[1] - cut[0], 1 - cut[3], 1 - (cut[2] - cut[3])};
  memcpy(g_mem + CLIP, box, sizeof box);
  c->r[6] = U64(g_mem + CLIP);
  OV_GUEST(gl_switch, SCISSOR_TEST, 1);
  g_clip = 1;
  return 0;
}

// Learn & Play's box is in the target's pixels: scene_clip takes the target's size times the numbers. In the back
// buffer that is not the picture's size. With Fullscreen=1 the buffer is the desktop's size, and the game draws at its
// resolution in the buffer's upper left corner (its whole picture's viewport has the renderer's size there, 0x174f1a1)
// and stretches that over the buffer at the end. A box of the buffer's size is too big by as much as the desktop is
// bigger than the game's resolution (half as big again with RS_METAL_SCALE=150 and the game at 1920x1080), and each
// highway shows past its part of the screen. So the game gets numbers that make its box the part of its picture: whole
// pixels of the renderer's size, with half a pixel more for the game to drop. The game's own halves (the tuner's, a
// song for two) get the same.
static int before_clip_lp(rc_ctx *c, void *user) {
  (void)user;
  if (!g_mem || !RC_HAS_OFF(renderer_target)) return 0;
  OV_ARGS(a, c);
  const uint64_t renderer = RS_G_ARG(a);
  const float *cut = OV_PTR(a, const float);
  const uint64_t target = renderer ? rs_g_at(renderer, RC_OFF(renderer_target)) : 0;
  if (!cut || !target || target != rs_g_at(renderer, RC_OFF(renderer_target_main))) return 0;
  const uint32_t w = AT(uint32_t, renderer, RC_OFF(renderer_width));
  const uint32_t h = AT(uint32_t, renderer, RC_OFF(renderer_height));
  if (!w || !h || !(uint32_t)OV_VCALL(target, RC_SLOT(target_colour))) return 0;
  const uint32_t tw = (uint32_t)OV_VCALL(target, RC_SLOT(target_width), 0);
  const uint32_t th = (uint32_t)OV_VCALL(target, RC_SLOT(target_height), 0);
  if (!tw || !th || (tw == w && th == h)) return 0;
  // left and right times the width, and the top and bottom from above: 1 less each, times the height (in double, whose
  // products of these are exact, as the game's are in the x87's)
  const float box[4] = {(float)((floor((double)cut[0] * w) + .5) / tw), (float)((floor((double)cut[1] * w) + .5) / tw),
                        (float)(1 - (floor((1 - (double)cut[2]) * h) + .5) / th),
                        (float)(1 - (floor((1 - (double)cut[3]) * h) + .5) / th)};
  memcpy(g_mem + CLIP, box, sizeof box);
  rc_mod_set_arg(c, 1, U64(g_mem + CLIP));
  return 0;
}

static void after_click(rc_ctx *c, void *user) {
  (void)c; (void)user;
  clip_off();
}

// The test is over the whole of a target, its clearing too: the next one starts without
static int before_target(rc_ctx *c, void *user) {
  (void)c; (void)user;
  clip_off();
  return 0;
}

static void frame_ends(void) {
  clip_off();
  empty_halves(0);
  for (int i = 0; i < RS_PLAYERS_MORE; i++)
    if (g_v[i].click) AT(uint16_t, g_v[i].click, RC_OFF(scene_click_flags)) &= (uint16_t)~1;
}

// The pipeline's draw of a frame is a function on the Mac, and in place in Learn & Play
static int before_draw(rc_ctx *c, void *user) {
  (void)c; (void)user;
  frame_begins();
  return 0;
}
static void after_draw(rc_ctx *c, void *user) {
  (void)c; (void)user;
  frame_ends();
}
static void on_draw_begin(rc_mid_frame *f, void *user) {
  (void)f; (void)user;
  frame_begins();
}
static void on_draw_end(rc_mid_frame *f, void *user) {
  (void)f; (void)user;
  frame_ends();
}

// The picture is for PLAYERS from now on, 0: as the game has it
static void picture(uint64_t pipe, int players) {
  float *cuts = &AT(float, pipe, RC_OFF(scene_halves_cut));
  if (!g_players) memcpy(g_was, cuts, sizeof g_was);
  for (int i = 0; i < RS_PLAYERS_GAME; i++) {
    rs_players_cell cell;
    const int ours = rs_players_layout(players, i, &cell);
    memcpy(cuts + 4 * i, ours ? cell.cut : g_was[i], sizeof g_was[i]);
  }
  for (int i = 0; i < ROOM_STEPS; i++) {
    uint64_t step = rs_g_at(pipe, RC_OFF(scene_steps) + i * rc_guest_ptr_size);
    if (!step) continue;
    uint8_t *on = &AT(uint8_t, step, RC_OFF(ni_step_active));
    if (!g_players) g_room[i] = *on;
    *on = players ? 0 : g_room[i];
  }
  for (int i = 0; i < HEADS; i++) {
    if (g_heads[i] && g_own[i] == SHOWN) hide(g_heads[i], 0);
    g_own[i] = 0;
  }
  g_players = players;
}

void rs_players_view_song(int players) {
  uint64_t pipe = g_pipeline;
  rs_players_view_tuner(0);
  if (!pipe || players == g_players) return;
  memset(g_seen, 0, sizeof g_seen);
  rs_players_camera_song();
  if (players) rs_players_colours_read();
  for (int i = 0; i < RS_PLAYERS_MORE; i++) g_v[i].camera = 0;
  picture(pipe, players);
}

// The step of the frame for the objects' effects keeps a camera for each guitar it draws them for, as the song had
// them: the game's two halves', and ours. Its pictures are over the whole of the target, so while the tuner has
// the picture another camera's would be a third or a fourth over the tuner's two: the first of ours at the game's
// pair, and the halves' of the song at the pair of ours, whose guitars the step takes back to them. Those cameras see
// nothing then, to the side of where they look, for as long as the tuner is on; what they saw is given back after.
static struct {
  uint64_t camera;
  uint8_t frustum[64];
} g_blind[RS_PLAYERS_MAX];

// The click of the game's half I: the upper half's is just before the lower's
static uint64_t half_click(int i) {
  return rs_g_at(g_pipeline, RC_OFF(scene_click_lower) + (i - 1) * rc_guest_ptr_size);
}

static uint64_t half_camera(int i) {
  const uint64_t click = half_click(i);
  const uint64_t e = click ? word(click + (uint64_t)RC_OFF(scene_click_views), FIRST) : 0;
  const uint64_t view = e ? word(e, ITEM) : 0;
  return view ? rs_g_at(view, RC_OFF(scene_view_camera)) : 0;
}

static const float ASIDE[4] = {1000, 1001, 1001, 1000};  // left, right, top and bottom: far from the middle

static void aside(uint64_t camera, const uint8_t *was) {
  uint8_t *f = g_mem + FRUSTUM;
  memcpy(f, was, (size_t)RC_OFF(frustum_size));
  memcpy(f, ASIDE, sizeof ASIDE);
  OV_GUEST(camera_set_frustum, camera, U64(f));
}

static void blind(int on) {
  const size_t size = (size_t)RC_OFF(frustum_size);
  if (!g_mem || size > sizeof g_blind[0].frustum) return;
  for (int i = 0; i < RS_PLAYERS_MAX; i++) {
    uint64_t camera = !on ? g_blind[i].camera : i < RS_PLAYERS_GAME ? g_halves[i] : camera_of(i - RS_PLAYERS_GAME);
    if (!camera) continue;
    if (on) {
      memcpy(g_blind[i].frustum, &AT(uint8_t, camera, RC_OFF(camera_frustum)), size);
    } else {
      memcpy(g_mem + FRUSTUM, g_blind[i].frustum, size);
      OV_GUEST(camera_set_frustum, camera, U64(g_mem + FRUSTUM));
    }
    g_blind[i].camera = on ? camera : 0;
  }
}

// Each frame of the tuner: the game sets its cameras again, and one that a half draws with is left as it is
static void blind_again(void) {
  const uint64_t upper = half_camera(0), lower = half_camera(1);
  for (int i = 0; i < RS_PLAYERS_MAX; i++) {
    const uint64_t camera = g_blind[i].camera;
    if (!camera || camera == upper || camera == lower) continue;
    if (memcmp(&AT(uint8_t, camera, RC_OFF(camera_frustum)), ASIDE, sizeof ASIDE)) aside(camera, g_blind[i].frustum);
  }
}

// A half of the tuner with nobody in it, the fourth's with three playing, is empty, as it is before a song: its click
// is off for the frame, and its camera sees nothing for the objects' effects, which would draw the song's guitar of
// that half in it otherwise
static int g_empty;  // the halves to be empty, a bit each
static struct {
  uint64_t click, camera;
  uint8_t frustum[64];
} g_off[RS_PLAYERS_GAME];

void rs_players_view_empty(int half) { g_empty = half < 0 ? 0 : g_empty | 1 << half; }

static void empty_halves(int on) {
  const size_t size = (size_t)RC_OFF(frustum_size);
  for (int i = 0; i < RS_PLAYERS_GAME; i++) {
    if (on) {
      g_off[i].click = g_off[i].camera = 0;
      uint64_t click = half_click(i);
      uint64_t camera = half_camera(i);
      if (!(g_empty >> i & 1) || !click || !g_mem || size > sizeof g_off[i].frustum) continue;
      uint16_t *flags = &AT(uint16_t, click, RC_OFF(scene_click_flags));
      if (*flags & 1) {
        *flags &= (uint16_t)~1;
        g_off[i].click = click;
      }
      if (camera) {
        memcpy(g_off[i].frustum, &AT(uint8_t, camera, RC_OFF(camera_frustum)), size);
        aside(camera, g_off[i].frustum);
        g_off[i].camera = camera;
      }
    } else {
      if (g_off[i].click) AT(uint16_t, g_off[i].click, RC_OFF(scene_click_flags)) |= 1;
      if (g_off[i].camera) {
        memcpy(g_mem + FRUSTUM, g_off[i].frustum, size);
        OV_GUEST(camera_set_frustum, g_off[i].camera, U64(g_mem + FRUSTUM));
      }
      g_off[i].click = g_off[i].camera = 0;
    }
  }
}

// What the song has given stays for after it: the cameras of ours, and what each camera sees
void rs_players_view_tuner(int on) {
  if (!g_pipeline || !on == !g_tuner || (on && !g_players)) return;
  const int players = on ? g_players : g_tuner;
  g_tuner = on ? players : 0;
  g_empty = 0;
  picture(g_pipeline, on ? 0 : players);
  blind(on);
}

int rs_players_view_at_tuner(void) { return g_tuner != 0; }

// What each game has its own way: the groups of what a part of ours makes, which the edit group four_players gives in
// Learn & Play; what is seen of a picture; and the draw of a frame
static int own_way(void) {
  if (!RS_G64())
    return !rc_edit_is_on("four_players") || rc_mid_add_name("scene_draw_begin", on_draw_begin, NULL) < 0 ||
           rc_mid_add_name("scene_draw_end", on_draw_end, NULL) < 0 ||
           rc_hook_add_name("scene_clip", before_clip_lp, NULL, NULL);
  return rc_hook_add_name("entity_group_now", before_group_set, NULL, NULL) ||
         rc_hook_add_name("part_group", before_group, NULL, NULL) ||
         rc_hook_add_name("entity_spawn", before_spawn, after_spawn, NULL) ||
         rc_hook_add_name("scene_clip", before_clip, NULL, NULL) ||
         rc_hook_add_name("scene_target", before_target, NULL, NULL) ||
         rc_hook_add_name("scene_click_draw", NULL, after_click, NULL) ||
         rc_hook_add_name("scene_draw", before_draw, after_draw, NULL);
}

int rs_players_view_start(void) {
  if (rc_hook_add_name("game_frame", before_frame, NULL, NULL) ||
      rc_hook_add_name(RS_G64() ? "scene_add" : "scene_add_id", before_add, NULL, NULL) ||
      rc_hook_add_name(RS_G64() ? "scene_remove" : "scene_remove_id", before_remove, NULL, NULL) ||
      rc_hook_add_name("scene_add_to", before_add_to, NULL, NULL) ||
      rc_hook_add_name("scene_remove_from", before_remove_from, NULL, NULL) ||
      rc_hook_add_name("scene_add_halves", before_add_halves, NULL, NULL) ||
      rc_hook_add_name("scene_remove_all", before_remove_all, NULL, NULL) ||
      !rs_players_skyline_start() ||
      rc_hook_add_name(RS_G64() ? "song_camera" : "song_camera_id", before_song_camera, NULL, NULL) ||
      rc_hook_add_name("part_camera_on", before_camera_on, NULL, NULL) ||
      rc_hook_add_name("scene_cameras", NULL, after_cameras, NULL) ||
      rc_hook_add_name("camera_set_frustum", before_frustum, NULL, NULL) ||
      own_way()) {
    rs_mods_logf("players: no picture for players 3 and 4 (a hook point is missing)");
    return 0;
  }
  rs_players_camera_start();
  rs_players_colours_start();
  rs_players_text_start();
  return 1;
}
