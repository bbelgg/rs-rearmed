// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the colours of their strings and notes.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. One object has the colours, in two sets, the usual and the one for the colour-blind, and
// which of them each of the two players has: what their profile's ColorBlindMode says, put there as the options
// change. Everything that has a string's colour asks it with a player, and a third gets no answer, which is black.
//
// What is added. The set of each player of ours is read from their own profile as a song or its tuner begins. Where
// they are asked for, the player of the game's with the same set is asked about instead, and with neither of the two
// on it, the answer is read where the game has it.
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

enum { USUAL, COLOUR_BLIND, SETS };
#define WHATS 28  // what has a colour: the string, its notes, their glow, ...
#define STRINGS 6

static int g_set[RS_PLAYERS_MORE];

int rs_players_colour_set(const char *mode) {
  return strcmp(mode, "ColorBlindMild") && strcmp(mode, "ColorBlindExtreme") ? USUAL : COLOUR_BLIND;
}

void rs_players_colours_read(void) {
  static uint8_t *mem;
  static int said[RS_PLAYERS_MORE];
  enum { KEY = RS_MODS_TEXT, SIZE = KEY + 32 };
  if (!mem && !(mem = rc_guest_alloc(SIZE))) return;
  strcpy((char *)mem + KEY, "ColorBlindMode");
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    char mode[32];
    rs_mods_text_begin(mem);
    OV_GUEST(input_profile_string, (uint64_t)(i + RS_PLAYERS_GAME), RC_GUEST(mem + KEY), RC_GUEST(mem));
    rs_mods_text_end(mem, mode, sizeof mode);
    g_set[i] = rs_players_colour_set(mode);
    if (g_set[i] != said[i])
      rs_mods_logf("player %d: the %s colours of the strings", i + RS_PLAYERS_GAME + 1,
                   g_set[i] == COLOUR_BLIND ? "colour-blind" : "usual");
    said[i] = g_set[i];
  }
}

// (colours, player, what, string, out): asked as one of the game's two with the same set. 0: nobody has it, and
// SET is what is asked for
static int as_another(rc_ctx *c, int *set) {
  const uint32_t i = (uint32_t)c->r[6] - RS_PLAYERS_GAME;
  if (i >= RS_PLAYERS_MORE || !c->r[7]) return 1;
  *set = g_set[i];
  for (int player = RS_PLAYERS_GAME - 1; player >= 0; player--) {
    if ((&AT(int32_t, c->r[7], RC_OFF(colours_set)))[player] != *set) continue;
    c->r[6] = (uint64_t)player;
    return 1;
  }
  return 0;
}

static int place(const rc_ctx *c, int set) {
  const int32_t what = (int32_t)c->r[2];
  const uint32_t string = (uint32_t)c->r[1];
  return what < 0 || what >= WHATS || string >= STRINGS || !c->r[8] ? -1
                                                                  : (int)((set * WHATS + what) * STRINGS + string);
}

static int before_colour(rc_ctx *c, void *user) {
  (void)user;
  int set, at;
  if (as_another(c, &set)) return 0;
  const uint64_t rgb = (at = place(c, set)) < 0 ? 0 : (&AT(uint64_t, c->r[7], RC_OFF(colours_rgb)))[at];
  if (rgb) memcpy(RC_HOST(c->r[8]), RC_HOST(rgb), 3 * sizeof(float));
  ov_ret_u64(c, rgb != 0);
  return 1;
}

static int before_packed(rc_ctx *c, void *user) {
  (void)user;
  int set, at;
  if (as_another(c, &set)) return 0;
  if ((at = place(c, set)) >= 0) AT(uint32_t, c->r[8], 0) = (&AT(uint32_t, c->r[7], RC_OFF(colours_packed)))[at];
  ov_ret_u64(c, 0);
  return 1;
}

void rs_players_colours_start(void) {
  // (both or neither: Learn & Play has the first in two places alone, the rest of its asking in place)
  if (!RC_HAS_OFF(colours_set) || !RC_HAS_OFF(colours_rgb) || !RC_HAS_OFF(colours_packed) ||
      !RC_ADDR(string_colour) || !RC_ADDR(string_colour_at) ||
      rc_hook_add_name("string_colour", before_colour, NULL, NULL) ||
      rc_hook_add_name("string_colour_at", before_packed, NULL, NULL))
    rs_mods_logf("players: no colours for the strings of players 3 and 4 (a name is missing)");
}
