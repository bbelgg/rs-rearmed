// A third and a fourth player as a mod: the app's own feature (tools/ws7/recomp/overrides/mods/players*.c), built with
// nothing but what every mod has. It shows that the mod interface is enough for a mod of this size, and is where such a
// mod starts from. With it in the mods folder the app leaves the players to it (runtime/rc_feature.h).
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"
#include "rc_feature.h"
#include "rc_mod.h"

RC_MOD_NEEDS(2, "1.25.0");

// What the players' code takes of the app's: its switches and its log. These are this library's own
rs_mods_config rs_mods_cfg = {.multiplayer = 1, .overlay = 1};

int rs_mods_env_on(const char *name, int dflt) {
  const char *v = getenv(name);
  return !v || !*v ? dflt : *v != '0' && *v != 'n' && *v != 'N' && *v != 'f' && *v != 'F';
}
void rs_mods_logf(const char *fmt, ...) {
  if (!rs_mods_cfg.log) return;
  char line[1024];
  va_list a;
  va_start(a, fmt);
  vsnprintf(line, sizeof line, fmt, a);
  va_end(a);
  fprintf(stderr, "[players] %s\n", line);
}

__attribute__((constructor)) static void init(void) {
  if (rc_feature_replace("players") || rc_feature_on("players") != 1) return;  // another has them, or they are off
  const char *n = getenv("RS_MODS_PLAYERS");  // the app has put the number of this run there, 3 or 4
  rs_mods_cfg.players = n && *n == '3' ? 3 : 4;
  rs_mods_cfg.log = rs_mods_env_on("RS_MODS_LOG", 0);
  // Before the app's hook for Player 2's saved input, which knows of no other player: an input that one of ours has is let go
  if (rc_hook_add_order("input_bind", rs_mods_before_input_bind, NULL, NULL, -1))
    fprintf(stderr, "[players] Player 2's saved input may be another player's\n");
  rs_players_start();
  rs_players_mixer_start();
  rc_feature_answer("rs_players_colour_for", rs_players_colour_for);
  rc_feature_answer("rs_players_guitar_for", rs_players_guitar_for);
  fprintf(stderr, "[players] %d players\n", rs_mods_cfg.players);
}
