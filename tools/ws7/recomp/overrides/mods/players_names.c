// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): who plays which highway, named in its pause
// menu. Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. Over a song's pause menu (and its Riff Repeater's) is a panel of its own, the stage
// PanelBib, which the game fills with a name, a path and an input for each of its two players (input_names_fill), and
// says that the screen is split. Its movie then puts each one's icon of a path and an input at the top right of their
// half of the screen, with the name at its left. The tuner of the pause menu has the same panel, which says so
// (IsTuner), with the names at other places; players_tuner.c has the pairs' names in it.
//
// What is added for players 3 and 4. In a song of ours, on the panel of the pause menu and not the tuner's, the same
// for each of ours under the names the overlay's movie draws them by (cache_overlay.py's edit_names), and for every
// player who plays how far from the place the game has for them their icon and name go, so that each is at the top
// right of their own part of the screen (players_view.c's layout). Anywhere else that is taken out again: the movie
// then draws the game's two where the game has them.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

#define WIDTH 1280.f  // the movie's own screen, its y down from the top
#define HEIGHT 720.f

int rs_players_name_move(int players, int player, float out[2]) {
  rs_players_cell cell;
  if (!rs_players_layout(players, player, &cell)) return 0;
  // The game's two are at the top right of the screen's upper and lower half: the first and the third, and the
  // second and the fourth, have the same places there (the overlay's movie draws ours as the game's)
  out[0] = (cell.cut[1] - 1) * WIDTH;
  out[1] = (1 - cell.cut[2] - .5f * (player & 1)) * HEIGHT;
  return 1;
}

// What the panel's data has for a player, counted from 1: the name, path and input of ours, how far each one's goes
static const char *const FIELD[] = {"Name", "Path", "InputMode"};
static const char *const MOVE[] = {"MoveX", "MoveY"};
static void field(char *out, size_t size, int player, const char *what) {
  snprintf(out, size, "Player%d%s", player + 1, what);
}

enum { OUT = 0, KEY = 16, NAME = 32, TEXT = 96, SIZE = NAME + 2 * TEXT };  // what a call into the game reads or writes
static uint8_t *g_mem;

static uint64_t key_begin(const char *name) {
  memset(g_mem, 0, NAME);
  snprintf((char *)g_mem + NAME, TEXT, "%s", name);
  OV_GUEST(json_key_make, RC_GUEST(g_mem + KEY), RC_GUEST(g_mem + NAME));
  return RC_GUEST(g_mem + KEY);
}
static void key_end(void) {
  uint64_t set = 0;
  memcpy(&set, g_mem + OUT, (size_t)rc_guest_ptr_size);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  OV_GUEST(json_key_free, RC_GUEST(g_mem + KEY));
}
static void set_text(uint64_t object, const char *name, const char *text) {
  const uint64_t key = key_begin(name);
  snprintf((char *)g_mem + NAME + TEXT, TEXT, "%s", text);
  OV_GUEST(json_set_text, RC_GUEST(g_mem + OUT), object, key, RC_GUEST(g_mem + NAME + TEXT));
  key_end();
}
static void set_number(uint64_t object, const char *name, double v) {
  const uint64_t ints[] = {RC_GUEST(g_mem + OUT), object, key_begin(name)};
  uint64_t d;
  memcpy(&d, &v, sizeof d);
  rc_call_guest(RC_GA(json_set_number), ints, 3, &d, 1, NULL);
  key_end();
}
static void take_out(uint64_t object, const char *name) {
  OV_GUEST(json_object_remove, object, key_begin(name));
  key_end();
}
static int flag(uint64_t object, const char *name) {
  snprintf((char *)g_mem + NAME, TEXT, "%s", name);
  g_mem[NAME + TEXT] = 0;
  return OV_GUEST(json_get_bool, RC_GUEST(g_mem + NAME + TEXT), object, RC_GUEST(g_mem + NAME)) & 0xff &&
         g_mem[NAME + TEXT];
}

static int g_named;  // the data of a panel has ours (one at a time is shown)

// (panel, redraw)
static _Thread_local uint64_t g_filled;
static int before_fill(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_filled = OV_U64(a);
  return 0;
}
static void after_fill(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0], data = AT(uint64_t, g_filled, RC_OFF(ui_stage_data));
  const int n = rs_players_in_song();
  if (!data || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return;
  char name[32];
  const int ours = n > RS_PLAYERS_GAME && flag(data, "IsSplitscreen") && !flag(data, "IsTuner");
  if (!ours) {
    if (!g_named) return;
    for (int p = 0; p < RS_PLAYERS_MAX; p++)
      for (int i = 0; i < 5; i++) {
        if (i < 3 && p < RS_PLAYERS_GAME) continue;  // (the game's own)
        field(name, sizeof name, p, i < 3 ? FIELD[i] : MOVE[i - 3]);
        take_out(data, name);
      }
    g_named = 0;
    c->r[0] = was;
    return;
  }
  for (int p = 0; p < RS_PLAYERS_MAX; p++) {
    float move[2];
    const int plays = rs_players_name_move(n, p, move);
    if (p >= RS_PLAYERS_GAME) {
      const char *who = plays ? rs_players_profile(p) : NULL;
      field(name, sizeof name, p, FIELD[0]);
      if (who) set_text(data, name, who);
      else take_out(data, name);
      for (int i = 1; i < 3; i++) {
        field(name, sizeof name, p, FIELD[i]);
        if (!who) take_out(data, name);
        else set_number(data, name, (uint8_t)(i == 1 ? OV_GUEST(player_path, (uint64_t)p)
                                                     : OV_GUEST(input_mode, (uint64_t)p)));
      }
    }
    for (int i = 0; i < 2; i++) {
      field(name, sizeof name, p, MOVE[i]);
      if (plays) set_number(data, name, move[i]);
      else take_out(data, name);
    }
  }
  if (!g_named) rs_mods_logf("players: the pause menu names the %d players by their highways", n);
  g_named = 1;
  c->r[0] = was;
}

void rs_players_names_start(void) {
  if (!RC_ADDR(json_get_bool) || !RC_ADDR(json_object_remove) || !RC_ADDR(player_path) || !RC_ADDR(input_mode) ||
      !RC_HAS_OFF(ui_stage_data) || rc_hook_add_name("input_names_fill", before_fill, after_fill, NULL))
    rs_mods_logf("players: the pause menu names players 1 and 2 alone (a name is missing)");
}
