// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the game's words over their highways.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has is placed for two, one above the other: the lyrics over the lower one's highway, and the notices
// (the song's title, a switch of tone, the difficulty), which are one movie's, each at its own place on the whole
// screen. With more than two:
//   the lyrics       in the strip between the upper highways' near ends and the lower ones' far ends, which is free
//   the song's title once, in the same strip; the game takes it away before the first words
//   a tone's name    in its player's own cell and smaller, each player's in a queue of its own, so that nobody's
//                    waits for another's to go
//   the difficulty   not said: the two boxes of it are Override to Max and Dynamic Difficulty, over the highways
// The movie takes a notice's place from three numbers given with it, which its edit in the overlay reads
// (cache_overlay.py, edit_notifications); without that edit they are where the game has them.
#include <stdio.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define U64(p) ((uint64_t)(uintptr_t)(p))
#define WIDTH 1280.f  // the movie's and the lyrics' own screen, down from its top
#define HEIGHT 720.f
#define LYRICS_Y 328.f  // three lines of 32, the words in the last two: from the middle of the screen

int rs_players_notice(int players, int player, int kind, rs_players_place_of *out) {
  rs_players_cell cell;
  if (!rs_players_layout(players, player, &cell)) return RS_PLAYERS_NOTICE_OWN;
  if (kind == RS_PLAYERS_NOTICE_DIFFICULTY || (kind == RS_PLAYERS_NOTICE_TITLE && player))
    return RS_PLAYERS_NOTICE_NONE;
  if (kind == RS_PLAYERS_NOTICE_TITLE) {
    *out = (rs_players_place_of){0, 200, 80};  // (its lines are from .29 to .36 of the screen)
    return RS_PLAYERS_NOTICE_PLACED;
  }
  if (kind != RS_PLAYERS_NOTICE_TONE) return RS_PLAYERS_NOTICE_OWN;
  // its lines end near the right edge of the screen, from .2 of it down: so in the cell, from its right edge, and
  // below the bar of the song's phrases
  const float scale = .6f;
  *out = (rs_players_place_of){(cell.cut[1] - scale) * WIDTH, (1 - cell.cut[2]) * HEIGHT, scale * 100};
  return RS_PLAYERS_NOTICE_PLACED;
}

// --- the notices -------------------------------------------------------------------------------------------
enum { OUT = 0, KEY = 16, NAME = 32, SIZE = NAME + 16 };
static uint8_t *g_mem;  // room in the game's memory for what its calls read and write here

static void set_number(uint64_t object, const char *name, double v) {
  memset(g_mem, 0, NAME);
  snprintf((char *)g_mem + NAME, SIZE - NAME, "%s", name);
  rs_g_key(g_mem + KEY, (const char *)g_mem + NAME);
  rs_g_set_number(g_mem + OUT, object, g_mem + KEY, v);
  const uint64_t set = rs_g_ptr(g_mem + OUT);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  rs_g_key_free(g_mem + KEY);
}

static _Thread_local rs_players_place_of t_place;  // the notice being made, scale 0: one of the game's own
static _Thread_local int t_queue;                  // and its queue, 0: the kind's

// (the notice's id, player, title, body, int, its data, kind, ...): the data's place on the Mac, the data itself in
// Learn & Play, which the function lets go of
static int before_show(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint64_t id = RS_G_ARG(a);
  const int player = (int)OV_U32(a);
  for (int i = 0; i < 3; i++) (void)OV_U64(a);
  const uint64_t data = RS_G_ARG(a);
  const int kind = (int)OV_U32(a);
  t_place.scale = 0;
  t_queue = 0;
  switch (rs_players_notice(rs_players_in_song(), player, kind, &t_place)) {
    case RS_PLAYERS_NOTICE_NONE:  // no notice, whose id is empty: the game has nothing to take away then
      *(char *)RC_HOST(id) = 0;  // (a short text is in the string itself, up to where its end is kept)
      rs_g_set_at(id, RC_OFF(efd_str_size), id);
      rs_g_set_at(id, RC_OFF(efd_str_inline), id + (uint64_t)RC_OFF(efd_str_size));
      if (!RS_G64() && data) OV_VCALL(data, RC_SLOT(json_node_release));
      ov_ret_u64(c, U64(RC_HOST(id)));
      return 1;
    case RS_PLAYERS_NOTICE_PLACED:
      // Score Attack's four kinds of notice have a queue each, 1 to 4, and it is for one player
      if (kind == RS_PLAYERS_NOTICE_TONE) t_queue = 1 + player;
      break;
    default: t_place.scale = 0;
  }
  return 0;
}

static void after_show(rc_ctx *c, void *user) {
  (void)c; (void)user;
  t_place.scale = 0;
}

// The Mac's (the notice's id, the queues, style, &data, int, int, the queue's number, ...); Learn & Play's (the
// notice's id, the queues, data, int, float, int, the queue's number, ...)
static int before_queue(rc_ctx *c, void *user) {
  (void)user;
  if (!(t_place.scale > 0)) return 0;
  OV_ARGS(a, c);
  for (int i = 0; i < (RS_G64() ? 3 : 2); i++) (void)OV_U64(a);
  const uint64_t at = RS_G_ARG(a), data = !RS_G64() ? at : at ? rs_g_ptr(RC_HOST(at)) : 0;
  if (!data) return 0;
  set_number(data, "PlaceX", t_place.x);
  set_number(data, "PlaceY", t_place.y);
  set_number(data, "PlaceScale", t_place.scale);
  if (!t_queue) return 0;
  if (RS_G64()) *(uint32_t *)RC_HOST(c->r[4] + 8) = (uint32_t)t_queue;  // (past the return address)
  else c->r[9] = (uint32_t)t_queue;  // (the sixth integer)
  return 0;
}

// --- the lyrics --------------------------------------------------------------------------------------------
static int before_lyrics(rc_ctx *c, void *user) {  // a frame; the game says where they go as each song starts
  (void)user;
  OV_ARGS(a, c);
  const uint64_t lyrics = RS_G_ARG(a);
  if (lyrics && rs_players_in_song()) AT(float, lyrics, RC_OFF(lyrics_y)) = LYRICS_Y;
  return 0;
}

void rs_players_text_start(void) {
  if (!RC_HAS_OFF(lyrics_y) || rc_hook_add_name("lyrics_update", before_lyrics, NULL, NULL))
    rs_mods_logf("players: the lyrics are where two players have them (a name is missing)");
  if (!rs_g_has_keys() || !RC_ADDR(json_set_number) || !RC_HAS_OFF(efd_str_size) || !(g_mem = rc_guest_alloc(SIZE)) ||
      rc_hook_add_name(RS_G64() ? "notification_queue" : "notification_queue_by_value", before_queue, NULL, NULL) ||
      rc_hook_add_name(RS_G64() ? "notification_show" : "notification_show_by_value", before_show, after_show, NULL))
    rs_mods_logf("players: the song's title and the tones' names are where two players have them (a name is missing)");
}
