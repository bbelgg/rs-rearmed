// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h) on the mixer: the volume of their guitar and bass.
// Written as a mod is (rc_mod.h), one source for every edition; it does something only where the switch is taken,
// which is the Mac game so far. With the switch unset nothing is hooked and nothing here runs.
//
// What the game has for two. The mixer (the stage MixerMenu, reached from the options and from a song's pause menu)
// is a list of sliders from its definition, 0 to 100: guitarVolume, bassVolume, guitarVolumePlayer2,
// bassVolumePlayer2 and the four that are nobody's. The class knows each by its ID, which has a key of Player 1's
// profile: all of them, Player 2's volumes too, are kept there. It reads the key where it makes a row and writes it
// where a row moved, and the profile's change sets every volume again (volumes_apply): Mixer_Player1 and
// Mixer_Player2 each to their player's guitar or bass volume, by what the player plays. A row with an ID it doesn't
// know it shows and moves like any other, at 0 to begin with, and writes nowhere.
//
// What is added. The overlay made with the switch (cache_overlay.py's edit_players_mixer) gives the definition four
// more rows, guitarVolumePlayer3, bassVolumePlayer3 and the same of 4, which the game itself takes out in single
// player, and the movie room for them. Here:
//   - where the page has its rows, those of a player who isn't in are taken out, as the game takes out its own;
//   - where a row of ours is made, it gets the player's volume, and where one moved, the volume is kept;
//   - Mixer_Player3 and Mixer_Player4 (bank_players.py's copies of the second's) are set where the game sets its
//     own, and when the volume, the profile, the input or what the player plays has changed since; at 0 while the
//     player has no input, as the game mutes one of its own whose cable isn't there.
//
// The game fades none of the Mixer_PlayerN: it glides three parameters of its sound by name, and of a player's only
// P1_Instrument_Volume, Player 1's part of a song. Its other fades (the music, the whole) are nobody's. So there is
// nothing to follow for players 3 and 4 that Player 2 has.
//
// A volume starts as the player's own profile has it ("GuitarVolume", "BassVolume": what the player set for
// themselves as Player 1). A volume moved here is put into the player's profile in memory (profile_set_float), which
// is written back to its file with the rest of it (players.c).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define U64(p) ((uint64_t)(uintptr_t)(p))
#define FRAMES 30     // a look at what changed, every so many of the game's
#define SLOTS 10      // the game's slots of open inputs
#define FULL 100.0f   // a volume's most, and what it is without a profile's

enum { GUITAR, BASS, KINDS };
static const char *const ROW[KINDS] = {[GUITAR] = "guitarVolumePlayer", [BASS] = "bassVolumePlayer"};
static const char *const KEY[KINDS] = {[GUITAR] = "GuitarVolume", [BASS] = "BassVolume"};
static const char *const WORD[KINDS] = {[GUITAR] = "guitar", [BASS] = "bass"};

static struct {
  float volume[KINDS];
  char profile[RS_PLAYERS_NAME];  // the one the volumes were read from; empty: none
  int read;
  float set;                      // what the sound has; below 0: not set yet
} g_p[RS_PLAYERS_MORE];

static int g_page, g_row, g_value, g_slider;  // the mid points' values

// the scratch block, where the game can read it: a string of the game's, then the text of a call
enum { STRING = 0, TEXT = RS_MODS_TEXT, TEXT_SIZE = 64, SIZE = TEXT + TEXT_SIZE };
static _Thread_local uint8_t *t_mem;
static int mem(void) { return t_mem || (t_mem = rc_guest_alloc(SIZE)); }

static uint64_t text(const char *s) {
  snprintf((char *)t_mem + TEXT, TEXT_SIZE, "%s", s);
  return RC_GUEST(t_mem + TEXT);
}

// --- the volumes -------------------------------------------------------------------------------------------
// A volume into the player's profile (its Options, as the game keeps Player 1's), which is then written with it
static void put_volume(int player, int kind, float v) {
  if (!RC_ADDR(profile_set_float)) return;
  const uint64_t ints[] = {(uint64_t)player, text(KEY[kind])};
  uint64_t xmm = 0;
  memcpy(&xmm, &v, sizeof v);
  rc_call_guest(RC_GA(profile_set_float), ints, 2, &xmm, 1, NULL);
}

// A player's volumes, read from their profile when it is another one than before; one kept by the profile in
// players.txt (from before profiles were written) is put into it
static float *volumes(int player) {
  const int i = player - RS_PLAYERS_GAME;
  const char *now = rs_players_profile(player);
  if (!now) now = "";
  if (g_p[i].read && !strcmp(g_p[i].profile, now)) return g_p[i].volume;
  for (int kind = 0; kind < KINDS; kind++) {
    float v = FULL;
    if (*now) {
      float *out = (float *)(void *)(t_mem + STRING);
      *out = FULL;
      if ((uint8_t)OV_GUEST(profile_get_float, (uint64_t)player, text(KEY[kind]), RC_GUEST(out))) v = *out;
      const float had = v;
      rs_players_saved_volume(now, KEY[kind], &v);
      if (v != had && v >= 0 && v <= FULL) put_volume(player, kind, v);
    }
    g_p[i].volume[kind] = v >= 0 && v <= FULL ? v : FULL;
  }
  snprintf(g_p[i].profile, sizeof g_p[i].profile, "%s", now);
  g_p[i].read = 1;
  return g_p[i].volume;
}

// Whether the player has an input: one of the game's slots serves theirs
static int has_input(int player) {
  const int32_t *binding = (const int32_t *)(uintptr_t)RC_GA(input_binding);
  for (int k = 0; k < SLOTS; k++)
    if (binding[k] == rs_players_input(player)) return 1;
  return 0;
}

// The sound of each player of ours given the volume of what they play, when it is another one than it has, or `again`
static void apply(int again) {
  if (!mem()) return;
  for (int player = RS_PLAYERS_GAME; player < rs_players_playing(); player++) {
    const int i = player - RS_PLAYERS_GAME;
    const uint32_t plays = (uint32_t)OV_GUEST(player_instrument, (uint64_t)player);  // 1 a guitar, 2 a bass
    if (plays != 1 && plays != 2) continue;
    const int kind = plays == 2 ? BASS : GUITAR;
    const int heard = has_input(player);
    const float v = heard ? volumes(player)[kind] : 0;
    const int other = v != g_p[i].set;
    if (!other && !again) continue;
    rs_game_string *name = (rs_game_string *)(void *)(t_mem + STRING);
    snprintf((char *)t_mem + TEXT, TEXT_SIZE, "Mixer_Player%d", player + 1);
    rs_game_string_over(name, (char *)t_mem + TEXT, TEXT_SIZE);
    const uint64_t ints[] = {U64(name)};
    uint64_t xmm = 0;
    memcpy(&xmm, &v, sizeof v);
    rc_call_guest(RC_GA(tone_set_parameter), ints, 1, &xmm, 1, NULL);
    g_p[i].set = v;
    if (other) rs_mods_logf("player %d mixer: %s %.0f%s", player + 1, WORD[kind], v, heard ? "" : " (no input)");
  }
}

static void after_volumes(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0];
  apply(1);
  c->r[0] = was;
}

static int before_frame(rc_ctx *c, void *user) {
  (void)c;
  (void)user;
  static unsigned n;
  if (++n % FRAMES == 0) apply(0);
  return 0;
}

// --- the page ----------------------------------------------------------------------------------------------
// Whose volume a row's definition is, by its ID: the player, and the kind in *kind; -1 for a row of the game's
static int row_player(uint64_t definition, int *kind) {
  char id[RS_MODS_TEXT] = "";
  if (!definition) return -1;
  rs_mods_text_begin(t_mem + STRING);
  OV_GUEST(json_get_text, RC_GUEST(t_mem + STRING), definition, text("ID"));
  rs_mods_text_end(t_mem + STRING, id, sizeof id);
  for (int k = 0; k < KINDS; k++) {
    const size_t n = strlen(ROW[k]);
    if (strncmp(id, ROW[k], n) || id[n] <= '0' + RS_PLAYERS_GAME || id[n] > '0' + RS_PLAYERS_MAX || id[n + 1]) continue;
    *kind = k;
    return id[n] - '1';
  }
  return -1;
}

// The page has its rows, and is about to list them: those of a player who isn't in go
static void on_rows(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *page = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_page);
  const uint64_t rows = page ? rs_g_ptr(page + RC_OFF(menu_definition)) : 0;
  if (!rows || !mem()) return;
  for (int player = rs_players_playing(); player < RS_PLAYERS_MAX; player++)
    for (int k = 0; k < KINDS; k++) {
      char id[32];
      snprintf(id, sizeof id, "%s%d", ROW[k], player + 1);
      const uint64_t row = OV_GUEST(json_find, rows, text(id));
      if (row) OV_VCALL(rows, RC_SLOT(json_node_remove), row);
    }
}

// A row is about to be made, with the value the game read for it: none for ours
static void on_value(rc_mid_frame *f, void *user) {
  (void)user;
  int kind = 0;
  const int player = mem() ? row_player(rc_mid_get(f, g_row), &kind) : -1;
  if (player >= 0) rc_mid_set_f(f, g_value, volumes(player)[kind]);
}

static void on_moved(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *s = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_slider);
  if (!s || !mem()) return;
  int kind = 0;
  const int player = row_player(rs_g_ptr(s + RC_OFF(ui_control_definition)), &kind);
  if (player < 0) return;
  const float v = RC_LD(float, s + RC_OFF(ui_slider_value));
  float *volume = &volumes(player)[kind];
  if (fminf(fmaxf(v, 0), FULL) == *volume) return;
  *volume = fminf(fmaxf(v, 0), FULL);
  if (*g_p[player - RS_PLAYERS_GAME].profile) {
    rs_players_saved_set_volume(g_p[player - RS_PLAYERS_GAME].profile, KEY[kind], *volume);
    put_volume(player, kind, *volume);
  }
  apply(0);
}

void rs_players_mixer_start(void) {
  static int started;  // once: the hooks stay
  if (started || !rs_players_more()) return;
  started = 1;
  for (int i = 0; i < RS_PLAYERS_MORE; i++) g_p[i].set = -1;
  if (!RC_ADDR(profile_get_float) || !RC_ADDR(player_instrument) || !RC_ADDR(tone_set_parameter) ||
      !RC_ADDR(input_binding) ||
      rc_hook_add_name("volumes_apply", NULL, after_volumes, NULL) ||
      rc_hook_add_name("game_frame", before_frame, NULL, NULL)) {
    rs_mods_logf("players: no volumes for players 3 and 4 (a name or hook point is missing)");
    return;
  }
  int rows = -1, value = -1, moved = -1;
  if (RC_ADDR(json_find) && RC_ADDR(json_get_text) && RC_HAS_OFF(menu_definition) &&
      RC_HAS_OFF(json_node_remove_slot) && RC_HAS_OFF(ui_control_definition) && RC_HAS_OFF(ui_slider_value)) {
    rows = rc_mid_add_name("mixer_rows", on_rows, NULL);
    value = rc_mid_add_name("mixer_row_value", on_value, NULL);
    moved = rc_mid_add_name("mixer_row_moved", on_moved, NULL);
  }
  if (rows >= 0) g_page = rc_mid_value(rows, "page");
  if (value >= 0) g_row = rc_mid_value(value, "row"), g_value = rc_mid_value(value, "value");
  if (moved >= 0) g_slider = rc_mid_value(moved, "slider");
  if (rows < 0 || value < 0 || moved < 0)
    rs_mods_logf("players: the mixer's rows of players 3 and 4 do nothing (a name or mid point is missing)");
}
