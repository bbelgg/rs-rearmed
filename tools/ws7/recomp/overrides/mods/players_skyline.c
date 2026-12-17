// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the bar of the song's phrases, the skyline.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two: each one's part of the song has a skyline, a picture of its own across the screen, the
// first player's along the top and the second's along the top of the lower half. They are on in the pause menu and
// off while the song plays; the part is told so, and tells its picture at the next frame.
//
// With more than two there is one, the first player's, along the top, above the highways: on while the song plays
// and in its pause menu, off at that menu's tuner. The second player's, which would be over the lower highways, is
// off, and a part of ours has no picture for one, so it is left out of it.
#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

static int before_banner(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint64_t banner = RS_G_ARG(a), game = banner ? rs_g_at(banner, RC_OFF(song_banner_game)) : 0;
  if (!game) return 0;
  const uint32_t player = AT(uint32_t, game, RC_OFF(song_part_player));
  if (player >= RS_PLAYERS_GAME) {
    ov_ret_u64(c, 1);
    return 1;
  }
  if (rs_players_in_song()) AT(uint8_t, banner, RC_OFF(song_banner_shown)) = !player && !rs_players_view_at_tuner();
  return 0;
}

int rs_players_skyline_start(void) {
  return RC_HAS_OFF(song_banner_shown) && !rc_hook_add_name("song_banner_update", before_banner, NULL, NULL);
}
