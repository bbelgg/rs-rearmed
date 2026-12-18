// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): each one's tone, and what listens to them.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. The tone system keeps, for each player, the tone that plays, the one asked for while
// another loads, and the definitions of the song's; all of them in pairs, by the player's number. A tone is a
// chain of effects on the player's buses, each a copy of a stored effect, and its knobs are sound parameters by
// name: "<knob>" for Player 1, "<knob>_01" for Player 2, whose effects are stored twice over with that name.
//
// What is added for players 3 and 4:
//   - room for four in the tone system: the edit group four_players puts the pairs that have no room at its end;
//     what starts them, and what plays what waited, is here;
//   - the definitions of their songs, in a store of their own with the game's store's own methods;
//   - effects of their own from Player 1's stored ones, listening to "<knob>_02" and "<knob>_03", and knobs that
//     set those;
//   - the sound of their input, which players.c starts, with the gain and the noise floor of their profile;
//   - the end of a change of tone, which for the game's two is told by the gear in the room;
//   - the tuning their detector listens for, from their own profile and arrangement.
// The buses, and the parameters a player has one of, are the overlay's copies (tools/play-native/bank_players.py).
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

#define U64(p) ((uint64_t)(uintptr_t)(p))
#define MALLOC_HINT 0x400  // what the game asks its allocator with for strings and lists
#define NO_TONE (-1)

static int is_ours(uint32_t player) { return player >= RS_PLAYERS_GAME && player < RS_PLAYERS_MAX; }

static int player_of_input(uint32_t input) {
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++)
    if ((int)input == rs_players_input(p)) return p;
  return -1;
}

// --- strings and parameters --------------------------------------------------------------------------------
static const char *string_text(uint64_t at) {
  const rs_game_string *s = RC_HOST(at);
  return s->room == at + 16 ? (const char *)s : RC_HOST(s->text);
}

#define TEXT 128
static _Thread_local uint8_t *t_mem;  // a string and its text, where the game can read them

static rs_game_string *string_of(const char *text, const char *end) {
  if (!t_mem && !(t_mem = rc_guest_alloc(sizeof(rs_game_string) + TEXT))) return NULL;
  char *at = (char *)t_mem + sizeof(rs_game_string);
  snprintf(at, TEXT, "%s%s", text, end);
  rs_game_string_over((rs_game_string *)t_mem, at, TEXT);
  return (rs_game_string *)t_mem;
}

static void parameter(int player, const char *name, float value) {
  char text[TEXT];
  snprintf(text, sizeof text, "P%d_%s", player + 1, name);
  rs_game_string *s = string_of(text, "");
  if (!s) return;
  const uint64_t ints[] = {U64(s)};
  uint64_t xmm = 0;
  memcpy(&xmm, &value, sizeof value);
  rc_call_guest(RC_GA(tone_set_parameter), ints, 1, &xmm, 1, NULL);
}

// --- the tone system's four --------------------------------------------------------------------------------
static uint64_t g_manager;  // the one made ready
static uint64_t g_update;   // the one updated now
static int g_four;          // it has room for four: the edit group is on, which made it larger and moved its pairs

// The names of the events that start and stop a player's sound: a list of two in each player's record, where the
// player's own is looked up by their number
static void events_for(uint64_t record, int player) {
  const size_t size = RS_PLAYERS_MAX * 2 * sizeof(rs_game_string);
  uint64_t at = OV_GUEST(efd_malloc, size, MALLOC_HINT);
  if (!at) return;
  rs_game_string *s = RC_HOST(at);
  for (int i = 0; i < RS_PLAYERS_MAX * 2; i++, s++) {
    char text[TEXT] = "";
    if (i / 2 == player) snprintf(text, sizeof text, "%s_Player%d_Input", i % 2 ? "Stop" : "Play", player + 1);
    char *room = RC_HOST(OV_GUEST(efd_malloc, strlen(text) + 1, MALLOC_HINT));
    if (!room) return;
    strcpy(room, text);
    rs_game_string_over(s, room, strlen(text) + 1);
  }
  uint64_t *list = &AT(uint64_t, record, RC_OFF(tone_player_events));
  list[0] = at;
  list[1] = list[2] = at + size;
}

static void ready(uint64_t manager) {
  g_manager = manager;
  // without the group (a name it needs is missing; on Linux one that could not be written is off again, patch.c)
  // the tone system is the game's size, for two: nothing of a third and a fourth is in it to write or read
  if (!(g_four = rc_edit_is_on("four_players"))) {
    rs_mods_logf("players: no tones for players 3 and 4 (the edits are off)");
    return;
  }
  const uint64_t *records = &AT(uint64_t, manager, RC_OFF(tone_players));
  const int n = (int)((records[1] - records[0]) / (uint64_t)RC_OFF(tone_player_size));
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {
    (&AT(int32_t, manager, RC_OFF(tone_now)))[p] = NO_TONE;
    (&AT(int32_t, manager, RC_OFF(tone_next)))[p] = NO_TONE;
    (&AT(uint8_t, manager, RC_OFF(tone_playing)))[p] = 0;
    (&AT(uint8_t, manager, RC_OFF(tone_change_busy)))[p] = 0;
    (&AT(uint8_t, manager, RC_OFF(tone_changing)))[p] = 0;
    (&AT(uint8_t, manager, RC_OFF(tone_drop)))[p] = 0;
    (&AT(uint8_t, manager, RC_OFF(tone_reload)))[p] = 0;
    memset(&AT(uint8_t, manager, RC_OFF(tone_name)) + p * RC_OFF(tone_name_size), 0, (size_t)RC_OFF(tone_name_size));
    if (p < n) events_for(records[0] + (uint64_t)(p * RC_OFF(tone_player_size)), p);
  }
  rs_mods_logf("players: tones for %d players", n < RS_PLAYERS_MAX ? n : RS_PLAYERS_MAX);
}

static int before_update(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_update = OV_U64(a);
  if (g_update && g_update != g_manager) ready(g_update);
  return 0;
}

// A tone asked for while another was loading: the game looks at its two
static void after_update(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0];
  for (int p = RS_PLAYERS_GAME; g_four && g_update && p < RS_PLAYERS_MAX; p++) {
    int32_t tone = (&AT(int32_t, g_update, RC_OFF(tone_next)))[p];
    if (tone != NO_TONE) OV_GUEST(tone_change, g_update, (uint64_t)p, (uint64_t)(uint32_t)tone);
  }
  c->r[0] = was;
}

// --- the definitions ---------------------------------------------------------------------------------------
#define RECORDS 18  // nine a player
static uint64_t g_store;

static uint64_t store(void) {
  if (g_store) return g_store;
  const size_t head = (size_t)RC_OFF(tone_store_records) + 3 * 8;
  const size_t size = RECORDS * (size_t)RC_OFF(tone_store_record_size);
  uint8_t *mem = rc_guest_alloc(head + size);
  if (!mem) return 0;
  memset(mem, 0, head + size);
  uint64_t *list = (uint64_t *)(mem + RC_OFF(tone_store_records));
  list[0] = U64(mem + head);
  list[1] = list[2] = list[0] + size;
  return g_store = U64(mem);
}

// put and add: (store, definition, player, slot)
static int before_put(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  (void)OV_U64(a);
  if (!is_ours(OV_U32(a)) || !store()) return 0;
  c->r[7] = g_store;
  c->r[2] = (uint32_t)c->r[2] - RS_PLAYERS_GAME;
  return 0;
}

static int before_drop(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  if (!is_ours(OV_U32(a)) || !store()) return 0;
  c->r[7] = g_store;
  c->r[6] = (uint32_t)c->r[6] - RS_PLAYERS_GAME;
  return 0;
}

static int before_clear(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (g_store && OV_U64(a) != g_store) OV_GUEST(tone_store_clear, g_store);
  return 0;
}

// --- the effects and their knobs ---------------------------------------------------------------------------
static _Thread_local int t_effect, t_knob;  // the player whose effect is made, whose knob is set; 0: the game's own

static void ending(int player, char out[4]) { snprintf(out, 4, "_%02d", player); }

static int before_effect(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  (void)OV_U64(a);
  uint32_t player = OV_U32(a);
  t_effect = is_ours(player) ? (int)player : 0;
  return 0;
}
static void after_effect(rc_ctx *c, void *user) {
  (void)c; (void)user;
  t_effect = 0;
}

// The copy of a stored effect is told which parameters it listens to, by the engine's number of each name: the
// name with their ending has the number that goes on from there
static int before_listen(rc_ctx *c, void *user) {
  (void)user;
  if (!t_effect) return 0;
  char end[4];
  ending(t_effect, end);
  uint32_t id = (uint32_t)c->r[6];
  for (const char *p = end; *p; p++) id = id * 16777619u ^ (uint8_t)*p;
  c->r[6] = id;
  return 0;
}

static int before_knob_slot(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  (void)OV_U64(a);
  (void)OV_U64(a);
  uint32_t player = OV_U32(a);
  t_knob = is_ours(player) ? (int)player : 0;
  return 0;
}
static int before_knob(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  uint32_t player = OV_U32(a);
  t_knob = is_ours(player) ? (int)player : 0;
  return 0;
}
static void after_knob(rc_ctx *c, void *user) {
  (void)c; (void)user;
  t_knob = 0;
}

static int before_parameter(rc_ctx *c, void *user) {
  (void)user;
  if (!t_knob) return 0;
  OV_ARGS(a, c);
  char end[4];
  ending(t_knob, end);
  rs_game_string *s = string_of(string_text(OV_U64(a)), end);
  if (s) c->r[7] = U64(s);
  return 0;
}

// A tone has been put on: the game sets how loud it comes back, for its two by a name each
static uint64_t g_tone;
static int before_pedals(rc_ctx *c, void *user) {  // which take any other player than the second for the first
  (void)user;
  if (!is_ours((uint32_t)c->r[6])) return 0;
  ov_ret_void(c);
  return 1;
}

static int before_apply(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_tone = OV_U64(a);
  return 0;
}
static void after_apply(rc_ctx *c, void *user) {
  (void)user;
  uint32_t player = g_tone ? AT(uint32_t, g_tone, RC_OFF(tone_player)) : 0;
  if (!is_ours(player)) return;
  // a change of tone is over when the player's rack of gear in the room has it: there are two, and none of theirs
  if (g_manager && g_four) (&AT(uint8_t, g_manager, RC_OFF(tone_change_busy)))[player] = 0;
  rs_mods_logf("player %d tone: on", (int)player + 1);
  const uint64_t was = c->r[0];
  float volume = AT(float, g_tone, RC_OFF(tone_volume));
  parameter((int)player, "Meter_Tone_Balance_Return", volume < 0 ? volume : -36);
  c->r[0] = was;
}

// --- the sound of their input ------------------------------------------------------------------------------
static int before_start(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  int player = player_of_input(OV_U32(a));
  if (player < 0) return 0;
  static float *mem;
  if (mem || (mem = rc_guest_alloc(2 * sizeof *mem))) {
    mem[0] = -65;  // what the game starts from before it reads the profile
    mem[1] = 0;
    OV_GUEST(input_levels, (uint64_t)player, U64(&mem[0]), U64(&mem[1]));
    parameter(player, "InputVol_Calibration", mem[1]);
    parameter(player, "InputVol_Calibration_Return", mem[1]);
    parameter(player, "NoiseFloor", mem[0]);
  }
  ov_ret_u64(c, (uint64_t)rs_players_sound(player));
  return 1;
}

static int before_again(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  int player = player_of_input(OV_U32(a));
  if (player < 0) return 0;
  ov_ret_u64(c, (uint64_t)rs_players_sound(player));
  return 1;
}

// The game stops a player's sound between two tones and starts it with the next: theirs goes on
static int before_stop(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (player_of_input(OV_U32(a)) < 0) return 0;
  ov_ret_void(c);
  return 1;
}

// A song has ended: the game has the tones of its two go and their detectors stop, and ours with them here
void rs_players_tones_end(void) {
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {
    if (g_manager) OV_GUEST(tone_let_go, g_manager, (uint64_t)p);
    if (rs_players_input(p) >= 0) OV_GUEST(detect_stop, (uint64_t)rs_players_input(p));
  }
}

static int before_volume_name(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  int player = rs_players_of_game_id((int)OV_U32(a));
  static char *names;  // the two names, where the game can read them
  if (!rs_players_in_song() || player < 0 || (!names && !(names = rc_guest_alloc(RS_PLAYERS_MORE * 32)))) return 0;
  char *name = names + (player - RS_PLAYERS_GAME) * 32;
  snprintf(name, 32, "P%d_Instrument_Volume", player + 1);
  ov_ret_u64(c, U64(name));
  return 1;
}

// --- the detector's tuning ---------------------------------------------------------------------------------
static _Thread_local int t_tuned;  // the player whose detector is tuned, 0: one of the game's
static int before_tune(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t detector = OV_U64(a);
  int player = detector ? player_of_input(AT(uint32_t, detector, RC_OFF(detector_input))) : -1;
  t_tuned = player < 0 ? 0 : player;
  return 0;
}
static void after_tune(rc_ctx *c, void *user) {
  (void)c; (void)user;
  t_tuned = 0;
}
static int before_tuning(rc_ctx *c, void *user) {  // asked for the second player's, for any input but the first's
  (void)user;
  if (t_tuned) c->r[7] = (uint64_t)t_tuned;
  return 0;
}

int rs_players_tones_start(void) {
  if (rc_hook_add_name("tone_update", before_update, after_update, NULL) ||
      rc_hook_add_name("tone_store_put", before_put, NULL, NULL) ||
      rc_hook_add_name("tone_store_add", before_put, NULL, NULL) ||
      rc_hook_add_name("tone_store_drop", before_drop, NULL, NULL) ||
      rc_hook_add_name("tone_store_clear", before_clear, NULL, NULL) ||
      rc_hook_add_name("tone_effect_load", before_effect, after_effect, NULL) ||
      rc_hook_add_name("ak_effect_listen", before_listen, NULL, NULL) ||
      rc_hook_add_name("tone_knob_slot", before_knob_slot, after_knob, NULL) ||
      rc_hook_add_name("tone_knob", before_knob, after_knob, NULL) ||
      rc_hook_add_name("tone_set_parameter", before_parameter, NULL, NULL) ||
      rc_hook_add_name("pedal_add", before_pedals, NULL, NULL) ||
      rc_hook_add_name("pedal_drop", before_pedals, NULL, NULL) ||
      rc_hook_add_name("tone_apply", before_apply, after_apply, NULL) ||
      rc_hook_add_name("input_sound_start", before_start, NULL, NULL) ||
      rc_hook_add_name("input_sound_again", before_again, NULL, NULL) ||
      rc_hook_add_name("input_sound_stop", before_stop, NULL, NULL) ||
      rc_hook_add_name("part_volume_name", before_volume_name, NULL, NULL) ||
      rc_hook_add_name("detector_tune", before_tune, after_tune, NULL) ||
      rc_hook_add_name("player_tuning", before_tuning, NULL, NULL)) {
    rs_mods_logf("players: no tones for players 3 and 4 (a hook point is missing)");
    return 0;
  }
  return 1;
}
