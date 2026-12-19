// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the small tuners of its pause menu. Written as
// a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. As a song's pause menu is made, its stage puts an object in its data for a small tuner,
// "ChromaticTuner", and in multiplayer one for the second player, "ChromaticTunerP2": each says which component it is
// for and has its name as ID. The stage makes the component of each and keeps it by that name, and tells the second
// which input to listen to, 2; the first has 0 from its maker. The menu's movie draws a bar at its bottom left for
// each that has data. A component has its input's note detector find the pitch for as long as it is there, reads it
// each frame, and tells its bar.
//
// What is added for players 3 and 4. After the game's two, in a song of ours, the same for each who plays it: the
// data, under the names the overlay's movie makes a bar for (cache_overlay.py's edit_pause), and the component, on the
// player's own input, whose detector the game finds as it finds its own (players.c). The stage lets go of them with
// the rest of what it keeps. With three there is no fourth.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define COMPONENT "ChromaticTuner"
#define SECOND COMPONENT "P2"  // the second player's, which the game makes in multiplayer alone

const char *rs_players_pause_tuner(int player) {
  static const char *const NAME[RS_PLAYERS_MORE] = {COMPONENT "P3", COMPONENT "P4"};
  return player >= RS_PLAYERS_GAME && player < RS_PLAYERS_MAX ? NAME[player - RS_PLAYERS_GAME] : NULL;
}

// What a call into the game reads or writes: a value it gives, a key, the new data, a name as the game's string
enum { OUT = 0, KEY = 16, DATA = 32, STRING = 48, NAME = STRING + RS_G_STRING, TEXT = 64, SIZE = NAME + 2 * TEXT };
static uint8_t *g_mem;

static uint64_t key_begin(const char *name) {
  memset(g_mem + OUT, 0, DATA);
  snprintf((char *)g_mem + NAME, TEXT, "%s", name);
  rs_g_key(g_mem + KEY, (const char *)g_mem + NAME);
  return RC_GUEST(g_mem + KEY);
}
static void key_end(void) {
  const uint64_t set = rs_g_ptr(g_mem + OUT);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  rs_g_key_free(g_mem + KEY);
}
static void set_text(uint64_t object, const char *name, const char *text) {
  const uint64_t key = key_begin(name);
  snprintf((char *)g_mem + NAME + TEXT, TEXT, "%s", text);
  OV_GUEST(json_set_text, RC_GUEST(g_mem + OUT), object, key, RC_GUEST(g_mem + NAME + TEXT));
  key_end();
}
static uint64_t child(uint64_t object, const char *name) {
  snprintf((char *)g_mem + NAME, TEXT, "%s", name);
  return OV_GUEST(json_find, object, RC_GUEST(g_mem + NAME));
}

// The input a small tuner listens to, and its detector told to find the pitch: one function on the Mac, in place in
// Learn & Play
static int has_input(void) {
  return RS_G64() ? RC_ADDR(chromatic_tuner_input) != 0
                  : RC_HAS_OFF(chromatic_tuner_in) && RC_HAS_OFF(detection_pitch_on) && RC_ADDR(play_get_detection);
}
static void tuner_input(uint64_t tuner, int input) {
  if (RS_G64()) {
    OV_GUEST(chromatic_tuner_input, tuner, (uint64_t)(uint32_t)input);
    return;
  }
  AT(int32_t, tuner, RC_OFF(chromatic_tuner_in)) = input;
  const uint64_t detection = OV_GUEST(play_get_detection, (uint64_t)(uint32_t)input) & 0xffffffff;
  if (detection) AT(uint8_t, detection, RC_OFF(detection_pitch_on)) = 1;
}

// A player of ours gets theirs, as the game's second has
static void add(uint64_t stage, uint64_t data, int player) {
  const char *name = rs_players_pause_tuner(player);
  if (child(data, name)) return;
  memset(g_mem + DATA, 0, STRING - DATA);
  OV_GUEST(json_set_object, RC_GUEST(g_mem + DATA), data, key_begin(name));
  rs_g_key_free(g_mem + KEY);
  const uint64_t made = rs_g_ptr(g_mem + DATA);
  if (!made) return;
  set_text(made, "Component", COMPONENT);
  set_text(made, "ID", name);
  snprintf((char *)g_mem + NAME, TEXT, "%s", name);
  rs_g_string_over(g_mem + STRING, (const char *)g_mem + NAME, TEXT);
  const uint64_t tuner = OV_GUEST(ui_component_make, stage, RC_GUEST(g_mem + DATA), RC_GUEST(g_mem + STRING));
  if (tuner) tuner_input(tuner, rs_players_input(player));
  OV_VCALL(made, RC_SLOT(json_node_release));
  rs_mods_logf("player %d: a small tuner in the pause menu%s", player + 1, tuner ? "" : " was not made");
}

// (stage, &definition) -> whether it is made
static _Thread_local uint64_t g_stage;
static int before_load(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_stage = RS_G_ARG(a);
  return 0;
}
static void after_load(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0], stage = g_stage;
  const int n = rs_players_in_song();
  if (!(uint32_t)was || n <= RS_PLAYERS_GAME || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return;
  const uint64_t data = rs_g_at(stage, RC_OFF(ui_stage_data));
  if (data && child(data, SECOND))
    for (int p = RS_PLAYERS_GAME; p < n; p++) add(stage, data, p);
  c->r[0] = was;
}

void rs_players_pause_start(void) {
  if (!rs_g_has_keys() || !RC_ADDR(json_set_object) || !RC_ADDR(ui_component_make) || !has_input() ||
      !RC_HAS_OFF(ui_stage_data) || rc_hook_add_name("pause_stage_load", before_load, after_load, NULL))
    rs_mods_logf("players: no small tuners for players 3 and 4 in the pause menu (a name is missing)");
}
