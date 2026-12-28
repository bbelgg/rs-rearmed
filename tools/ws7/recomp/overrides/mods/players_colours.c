// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the colours of their strings and notes.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch at 2.
//
// What the game has for two. One object has the colours, in two sets, the usual and the one for the colour-blind, and
// which of them each of the two players has: what their profile's ColorBlindMode says, put there as the options
// change. Everything that has a string's colour asks it with a player, and a third gets no answer, which is black.
//
// What is added. The set of each player of ours is read from their own profile as a song or its tuner begins. Where
// they are asked for, the player of the game's with the same set is asked about instead, and with neither of the two
// on it, the answer is read where the game has it.
//
// Learn & Play asks in place, as string_colour_at does, in 16 functions: each checks the player against the game's
// two before it reads its set. A mid point where each has the player before that (colours_player1-19) gives one of
// ours the game's player with the same set. With neither of the two on it there is no answer of our own to give
// there, and they are given Player 1, whose colours are of the other set.
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

enum { USUAL, COLOUR_BLIND, SETS };
#define WHATS 28  // what has a colour: the string, its notes, their glow, ...
#define STRINGS 6

static int g_set[RS_PLAYERS_MORE];
static int g_other_said[RS_PLAYERS_MORE];  // Learn & Play: said that the set is neither of the game's two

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
    if (g_set[i] != said[i]) {
      rs_mods_logf("player %d: the %s colours of the strings", i + RS_PLAYERS_GAME + 1,
                   g_set[i] == COLOUR_BLIND ? "colour-blind" : "usual");
      g_other_said[i] = 0;
    }
    said[i] = g_set[i];
  }
}

// The game's player with SET in COLOURS, -1 when neither of the two has it
static int with_set(uint64_t colours, int set) {
  for (int player = RS_PLAYERS_GAME - 1; player >= 0; player--)
    if ((&AT(int32_t, colours, RC_OFF(colours_set)))[player] == set) return player;
  return -1;
}

// The player of ours whose colour the game is reading now as one of its two's (the Mac's getters, between the hook
// before and the one after): 2 or 3, -1 otherwise. For a mod whose colours differ by player (rearmed-mods'
// Seven-String: an extended bass's low B and high C), which sees the game's player there; found with dlsym.
static _Thread_local int g_for = -1;
int rs_players_colour_for(void) { return rs_players_colour_by ? rs_players_colour_by() : g_for; }
static void after_colour(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_for = -1;
}

// (colours, player, what, string, out): asked as one of the game's two with the same set. 0: nobody has it, and
// SET is what is asked for
static int as_another(rc_ctx *c, int *set) {
  const uint32_t i = (uint32_t)c->r[6] - RS_PLAYERS_GAME;
  g_for = -1;
  if (i >= RS_PLAYERS_MORE || !c->r[7]) return 1;
  *set = g_set[i];
  const int player = with_set(c->r[7], *set);
  if (player < 0) return 0;
  c->r[6] = (uint64_t)player;
  g_for = (int)i + RS_PLAYERS_GAME;
  return 1;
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
  const uint64_t rgb = (at = place(c, set)) < 0 ? 0 : rs_g_at(c->r[7], RC_OFF(colours_rgb) + at * rc_guest_ptr_size);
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

// Learn & Play's places (mids.map: the player each has before its check)
#define ASKED 19
static const struct {
  const char *name, *value;
} g_asked[ASKED] = {
    {"colours_player1", "player"},  {"colours_player2", "player"},  {"colours_player3", "player"},
    {"colours_player4", "player"},  {"colours_player5", "player"},  {"colours_player6", "player"},
    {"colours_player7", "player"},  {"colours_player8", "player"},  {"colours_player9", "player"},
    {"colours_player10", "player"}, {"colours_player11", "player"}, {"colours_player12", "player"},
    {"colours_player13", "player"}, {"colours_player14", "player"}, {"colours_player15", "player"},
    {"colours_player16", "player"}, {"colours_player17", "player"}, {"colours_player18", "player"},
    {"colours_player19", "player"}};
static int g_asked_player[ASKED];

static void on_asked(rc_mid_frame *f, void *user) {
  const int value = *(const int *)user;
  const uint32_t i = (uint32_t)rc_mid_get(f, value) - RS_PLAYERS_GAME;
  if (i >= RS_PLAYERS_MORE) return;
  const uint64_t colours = rs_g_ptr((const void *)(uintptr_t)RC_GA(game_color_manager));
  if (!colours) return;
  int player = with_set(colours, g_set[i]);
  if (player < 0) {
    if (!g_other_said[i])
      rs_mods_logf("player %d: the strings in Player 1's colours (the %s ones are neither Player 1's nor Player 2's)",
                   (int)i + RS_PLAYERS_GAME + 1, g_set[i] == COLOUR_BLIND ? "colour-blind" : "usual");
    g_other_said[i] = 1;
    player = 0;
  }
  rc_mid_set(f, value, (uint64_t)player);
}

static int asked_start(void) {
  if (RC_ADDR(string_colour_at)) return !rc_hook_add_name("string_colour_at", before_packed, after_colour, NULL);
  if (!RC_ADDR(game_color_manager)) return 0;
  for (int k = 0; k < ASKED; k++) {
    const int at = rc_mid_add_name(g_asked[k].name, on_asked, &g_asked_player[k]);
    if (at < 0 || rc_mid_is_none(at) || (g_asked_player[k] = rc_mid_value(at, g_asked[k].value)) < 0) return 0;
  }
  return 1;
}

void rs_players_colours_start(void) {
  // (the Mac asks two functions; Learn & Play the first in two places alone, and the rest in place: asked_start)
  if (!RC_HAS_OFF(colours_set) || !RC_HAS_OFF(colours_rgb) || !RC_HAS_OFF(colours_packed) ||
      !RC_ADDR(string_colour) || rc_hook_add_name("string_colour", before_colour, after_colour, NULL) || !asked_start())
    rs_mods_logf("players: no colours for the strings of players 3 and 4 (a name is missing)");
}
