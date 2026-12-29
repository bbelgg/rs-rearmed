// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the guitar each highway is drawn on. Written
// as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch at 2.
//
// What the game has for two. A highway's neck and strings are a guitar, made before the song by the keeper of
// guitars: for Player 1 and Player 2, from a description by the song's kind and the player's number
// ("GameSplitLAS0", "GameSplitLAS1") that their profile and arrangement fill. The keeper has two places, and
// answers none for another player; a player's part of a song then has no guitar, and stops the game.
//
// What is added for players 3 and 4: a keeper each, a copy of the game's with empty places, whose second player they
// are. It is asked, updated and emptied after the game's own, with the game's own methods, and while it is at work
// the second player's number is theirs: in the description, in the guitar, and in the part of the song that what it
// makes belongs to.
//
// Learn & Play has what its keeper does in place in many functions, so there the keeper itself has four places (the
// edits GK of the group four_players), and a player's own number goes all the way through. What asks for Player 1's or
// Player 2's guitar alone still finds it where the game has it: those two are kept there too.
//
// The tuner before the song (players_tuner.c) has them made for itself as it comes to ours, takes them as its own
// two's, and has them emptied as it ends: the song makes its own. Not while it is at the game's two: a guitar is
// hidden as it is made, and those that are on the screen went with it.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define SECOND 1        // the second player's number, whose place theirs is
#define MADE 3          // guitar_state_stage
#define ANY_KIND 0xff   // player_instrument_fixed: by the player's arrangement

static uint64_t g_game;                      // the game's keeper
static uint64_t g_keeper[RS_PLAYERS_MORE];   // theirs
static int g_wanted;                         // how many play the song the guitars were last asked for
static _Thread_local int g_at_work;          // the player whose keeper is at work on this thread, 0: none of ours

static void ask_four(int n);
static void empty_ours(void);

// For a mod (rearmed-mods' Seven-String, which builds each player's guitar with its own count, found with dlsym): the
// player, from 0, whose guitar a keeper is asked for, loads or lets go of now, on the thread that asks: 2 or 3 while a
// third or fourth player's is, -1 otherwise (the game's own two: the number the game passes is theirs). On the Mac
// theirs is asked of a copy of the game's keeper as its second player, so what the game passes is 1 then.
int rs_players_guitar_for(void) { return rs_players_guitar_by ? rs_players_guitar_by() : g_at_work ? g_at_work : -1; }

static int ours(uint32_t player) { return player >= RS_PLAYERS_GAME && player < RS_PLAYERS_MAX; }

static uint64_t keeper_of(int player) {
  uint64_t *k = &g_keeper[player - RS_PLAYERS_GAME];
  if (!*k && g_game) {
    const size_t size = (size_t)RC_OFF(rs_object_size_guitar_keeper), head = (size_t)RC_OFF(guitar_keeper_guitars);
    uint8_t *mem = rc_guest_alloc(size);
    if (!mem) return 0;
    memset(mem, 0, size);
    memcpy(mem, RC_HOST(g_game), head);  // the list of kinds is the game's, as what it was made with
    *k = RC_GUEST(mem);
  }
  return *k;
}

// The Mac game's keepers

// The game has asked for the guitars of a song, by its definition
static uint64_t g_def;
static int before_request(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_game = OV_U64(a);
  const uint64_t at = OV_U64(a);
  g_def = at ? *(uint64_t *)RC_HOST(at) : 0;
  return 0;
}

// The game looks up what a player's instrument is in a table first, which says "ask" for its two and has nothing
// for ours: it says so for them too, from before the first thing asked about them (the tuning a song has for a
// player is kept by their instrument, and a bass's kept as a guitar's is not found by the tuner). Learn & Play's table
// has no room for them, and player_instrument is answered for them instead (before_instrument)
void rs_players_instruments(void) {
  if (!RC_ADDR(player_instrument_fixed)) return;
  uint32_t *fixed = (uint32_t *)(uintptr_t)RC_GA(player_instrument_fixed);
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) fixed[p] = ANY_KIND;
}

// Theirs of N who play, as the game asks for its second player's: 1 when there is one to make
static int request(int n) {
  static uint8_t *mem;
  if (!g_game || n <= RS_PLAYERS_GAME || (!mem && !(mem = rc_guest_alloc(64)))) return 0;
  strcpy((char *)mem + sizeof(rs_game_string), "GameSplitLAS1");
  rs_game_string_over((rs_game_string *)mem, (char *)mem + sizeof(rs_game_string), 64 - sizeof(rs_game_string));
  rs_players_instruments();
  int result = 0;
  for (int p = RS_PLAYERS_GAME; p < n; p++) {
    uint64_t k = keeper_of(p);
    if (!k) continue;
    g_at_work = p;
    if ((uint8_t)OV_GUEST(guitar_request, k, SECOND, RC_GUEST(mem))) result = 1;
    OV_GUEST(guitar_keeper_load, k);  // as the game does for its own, next: a bass has packages of its own
    g_at_work = 0;
  }
  return result;
}

static void after_request(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t result = c->r[0];
  g_wanted = rs_players_of_def(g_def);
  c->r[0] = request(g_wanted) ? 1 : result;
}

static void empty(void) {
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {
    if (!g_keeper[p - RS_PLAYERS_GAME]) continue;
    g_at_work = p;
    OV_GUEST(guitar_keeper_empty, g_keeper[p - RS_PLAYERS_GAME]);
    g_at_work = 0;
  }
}

void rs_players_guitars_ask(int n) {
  if (n) {
    rs_players_colours_read();
    if (RS_G64()) request(n);
    else ask_four(n);
  } else if (RS_G64()) {
    empty();
  } else {
    empty_ours();
  }
  g_wanted = n;
}

uint64_t rs_players_guitar(int player) {
  if (player < 0 || player >= RS_PLAYERS_MAX) return 0;
  const int apart = RS_G64() && ours((uint32_t)player);  // in the keeper that is theirs, and not in the game's
  const uint64_t k = apart ? g_keeper[player - RS_PLAYERS_GAME] : g_game;
  const int place = apart ? SECOND : player;
  const uint64_t entry = k ? rs_g_at(k, RC_OFF(guitar_keeper_guitars) + place * rc_guest_ptr_size) : 0;
  const uint64_t state = entry ? rs_g_at(entry, RC_OFF(guitar_entry_state)) : 0;
  if (!state || AT(int32_t, state, RC_OFF(guitar_state_stage)) != MADE) return 0;
  return rs_g_at(entry, RC_OFF(guitar_entry_guitar));
}

static uint64_t g_updated;
static int before_update(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t k = OV_U64(a);
  if (!g_at_work) g_updated = k;
  if (!g_game) g_game = k;  // there is one, and the tuner comes before the first song
  return 0;
}
static void after_update(rc_ctx *c, void *user) {
  (void)user;
  if (g_at_work || !g_game || g_updated != g_game) return;
  const uint64_t was = c->r[0];
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {
    if (!g_keeper[p - RS_PLAYERS_GAME]) continue;
    g_at_work = p;
    OV_GUEST(guitar_keeper_update, g_keeper[p - RS_PLAYERS_GAME]);
    g_at_work = 0;
  }
  c->r[0] = was;
}

static int before_empty(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (g_at_work || OV_U64(a) != g_game) return 0;
  empty();
  return 0;
}

// Whether it still makes one: what a song waits for
static void after_busy(rc_ctx *c, void *user) {
  (void)user;
  for (int i = 0; i < g_wanted - RS_PLAYERS_GAME; i++)  // not for one left from a song for more
    if (g_keeper[i] && AT(uint8_t, g_keeper[i], RC_OFF(guitar_keeper_busy))) c->r[0] = 1;
}

// The number their keeper's second player has, where it names one
static int before_new(rc_ctx *c, void *user) {  // (guitar, player)
  (void)user;
  if (g_at_work) c->r[6] = (uint64_t)g_at_work;
  return 0;
}
static int before_describe(rc_ctx *c, void *user) {  // (player, description)
  (void)user;
  if (g_at_work) c->r[7] = (uint64_t)g_at_work;
  return 0;
}
static int before_part_set(rc_ctx *c, void *user) {  // (holder, part)
  (void)user;
  if (g_at_work && (uint32_t)c->r[6] == SECOND + 1) c->r[6] = (uint64_t)rs_players_game_id(g_at_work);
  return 0;
}

// What the game asks its keeper of a player's guitar: (keeper, player, ...), or with the place of the answer first
static void ask(uint64_t *keeper, uint64_t *player) {
  if (!ours((uint32_t)*player) || *keeper != g_game) return;
  uint64_t k = g_keeper[(uint32_t)*player - RS_PLAYERS_GAME];
  if (!k) return;
  *keeper = k;
  *player = SECOND;
}
// A guitar's inlays are loaded on request, and the one that asks first drops what has been asked for, unless the
// other player's guitar is still being made. With more than two that is any of the others.
static _Thread_local uint64_t g_inlays_of, g_other;

static int unfinished(uint64_t entry) {
  const uint64_t state = entry && entry != g_inlays_of ? AT(uint64_t, entry, RC_OFF(guitar_entry_state)) : 0;
  const int at = state ? AT(int32_t, state, RC_OFF(guitar_state_stage)) : 0;
  return at == 1 || at == 2;  // its parts are being loaded, or put together
}

static int before_inlays(rc_ctx *c, void *user) {  // (inlays, entry)
  (void)user;
  g_other = 0;
  if (!g_game || (!g_keeper[0] && !g_keeper[1])) return 0;
  g_inlays_of = c->r[6];
  const uint64_t keepers[] = {g_game, g_keeper[0], g_keeper[1]};
  for (int i = 0; i < 6 && !g_other; i++) {
    const int64_t at = RC_OFF(guitar_keeper_guitars) + (i & 1) * rc_guest_ptr_size;
    uint64_t k = keepers[i / 2], entry = k ? AT(uint64_t, k, at) : 0;
    if (unfinished(entry)) g_other = entry;
  }
  return 0;
}
static void after_inlays(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_inlays_of = g_other = 0;
}
static int before_is(rc_ctx *c, void *user) {  // (keeper, player) -> whether they have a guitar
  (void)user;
  if (!g_other) return 0;
  ov_ret_u64(c, 1);
  return 1;
}

static int before_entry(rc_ctx *c, void *user) {
  (void)user;
  if (g_other) {
    ov_ret_u64(c, g_other);
    return 1;
  }
  ask(&c->r[7], &c->r[6]);
  return 0;
}
static int before_ask(rc_ctx *c, void *user) {
  (void)user;
  ask(&c->r[7], &c->r[6]);
  return 0;
}
static int before_ask_out(rc_ctx *c, void *user) {
  (void)user;
  ask(&c->r[6], &c->r[2]);
  return 0;
}

static int before_guitar(rc_ctx *c, void *user) {  // (&out, keeper, player)
  c->r[2] = (uint64_t)rs_players_tuner_neck((int)(uint32_t)c->r[2]);
  return before_ask_out(c, user);
}

static int start_mac(void) {
  return rc_hook_add_name("guitar_request_song", before_request, after_request, NULL) ||
         rc_hook_add_name("guitar_keeper_update", before_update, after_update, NULL) ||
         rc_hook_add_name("guitar_keeper_empty", before_empty, NULL, NULL) ||
         rc_hook_add_name("guitar_keeper_is_busy", NULL, after_busy, NULL) ||
         rc_hook_add_name("guitar_new", before_new, NULL, NULL) ||
         rc_hook_add_name("guitar_describe", before_describe, NULL, NULL) ||
         rc_hook_add_name("game_part_set", before_part_set, NULL, NULL) ||
         rc_hook_add_name("guitar_inlays", before_inlays, after_inlays, NULL) ||
         rc_hook_add_name("guitar_is", before_is, NULL, NULL) ||
         rc_hook_add_name("guitar_entry", before_entry, NULL, NULL) ||
         rc_hook_add_name("guitar_has", before_ask, NULL, NULL) ||
         rc_hook_add_name("guitar_piece_set", before_ask, NULL, NULL) ||
         rc_hook_add_name("guitar_of_player", before_guitar, NULL, NULL) ||
         rc_hook_add_name("guitar_piece_on", before_ask_out, NULL, NULL) ||
         rc_hook_add_name("guitar_piece_off", before_ask_out, NULL, NULL);
}

// Learn & Play's keeper, with room for four

#define ENTRY(player) (RC_OFF(guitar_keeper_guitars) + (player) * rc_guest_ptr_size)
#define GAMES(player) (RC_OFF(guitar_manager_holders) + (player) * rc_guest_ptr_size)

// The game's two where the game has them
static void keep_two(void) {
  for (int p = 0; g_game && p < RS_PLAYERS_GAME; p++) rs_g_set_at(g_game, GAMES(p), rs_g_at(g_game, ENTRY(p)));
}

// Theirs of N who play, as the game asks for its second player's
static void ask_four(int n) {
  static uint8_t *mem;
  if (!g_game || n <= RS_PLAYERS_GAME || (!mem && !(mem = rc_guest_alloc(64)))) return;
  strcpy((char *)mem + RS_G_STRING, "GameSplitLAS1");
  rs_g_string_over(mem, (char *)mem + RS_G_STRING, 64 - RS_G_STRING);
  for (int p = RS_PLAYERS_GAME; p < n; p++) {
    g_at_work = p;
    OV_GUEST(guitar_request, g_game, (uint64_t)p, RC_GUEST(mem));
    g_at_work = 0;
    const uint64_t entry = rs_g_at(g_game, ENTRY(p));
    if (entry) OV_GUEST(guitar_entry_load, entry);  // a bass has packages of its own
  }
}

// Theirs alone let go of: by the game's own, which looks at a keeper's guitars and nothing else of it
static void empty_ours(void) {
  static uint8_t *mem;
  const size_t size = (size_t)RC_OFF(rs_object_size_guitar_keeper);
  if (!g_game || (!mem && !(mem = rc_guest_alloc(size)))) return;
  memset(mem, 0, size);
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {
    rs_g_set_at(RC_GUEST(mem), ENTRY(p), rs_g_at(g_game, ENTRY(p)));
    rs_g_set_at(g_game, ENTRY(p), 0);
  }
  OV_GUEST(guitar_keeper_empty, RC_GUEST(mem));
}

static int before_song(rc_ctx *c, void *user) {  // (keeper, definition), which is gone after it
  (void)user;
  OV_ARGS(a, c);
  g_game = RS_G_ARG(a);
  g_wanted = rs_players_of_def(RS_G_ARG(a));
  return 0;
}
static void after_song(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0];
  ask_four(g_wanted);
  c->r[0] = was;
}

static int before_frame(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_game = RS_G_ARG(a);
  return 0;
}

static _Thread_local uint64_t g_changed;
static int before_change(rc_ctx *c, void *user) {  // (keeper, ...): an entry is made, or all are let go of
  (void)user;
  OV_ARGS(a, c);
  g_changed = RS_G_ARG(a);
  return 0;
}
static void after_request_one(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (!g_at_work) g_game = g_changed;
  keep_two();
}
static void after_empty(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (g_changed == g_game) keep_two();
}

static int before_describe_one(rc_ctx *c, void *user) {  // (player, description)
  (void)user;
  if (g_at_work) rc_mod_set_arg(c, 0, (uint64_t)g_at_work);
  return 0;
}

// Their instrument, as the game has it for its two from the same string; its table of two is not looked at
static int before_instrument(rc_ctx *c, void *user) {
  (void)user;
  static _Thread_local uint8_t *mem;
  OV_ARGS(a, c);
  const uint32_t player = OV_U32(a);
  if (!ours(player) || (!mem && !(mem = rc_guest_alloc(RS_MODS_TEXT + 16)))) return 0;
  char has[16];
  strcpy((char *)mem + RS_MODS_TEXT, "GuitarClass");
  rs_mods_text_begin(mem);
  const uint64_t key = RC_GUEST(mem + RS_MODS_TEXT);
  const int set = (uint8_t)OV_GUEST(input_profile_string, (uint64_t)player, key, RC_GUEST(mem));
  rs_mods_text_end(mem, has, sizeof has);
  ov_ret_u64(c, !set || !strcmp(has, "Standard") ? 1 : !strcmp(has, "Bass") ? 2 : 0xff);
  return 1;
}

// What inlays asks of the other player's guitar, above, is asked where the game has that one: it finds any that is
// still being made there
static int before_inlays_load(rc_ctx *c, void *user) {  // (name, inlays)
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  const uint64_t inlays = RS_G_ARG(a);
  if (!g_game || !inlays) return 0;
  const int32_t player = AT(int32_t, inlays, 0);
  for (int p = 0; p < RS_PLAYERS_MAX; p++) {
    const uint64_t entry = p == player ? 0 : rs_g_at(g_game, ENTRY(p));
    const uint64_t state = entry ? rs_g_at(entry, RC_OFF(guitar_entry_state)) : 0;
    const int at = state ? AT(int32_t, state, RC_OFF(guitar_state_stage)) : 0;
    if (at != 1 && at != 2) continue;
    rs_g_set_at(g_game, GAMES(player ? 0 : 1), entry);
    break;
  }
  return 0;
}
static void after_inlays_load(rc_ctx *c, void *user) {
  (void)c; (void)user;
  keep_two();
}

static int start_lp(void) {
  return rc_hook_add_name("guitar_request_song", before_song, after_song, NULL) ||
         rc_hook_add_name("guitar_request", before_change, after_request_one, NULL) ||
         rc_hook_add_name("guitar_keeper_empty", before_change, after_empty, NULL) ||
         rc_hook_add_name("guitar_keeper_update", before_frame, NULL, NULL) ||
         rc_hook_add_name("guitar_describe", before_describe_one, NULL, NULL) ||
         rc_hook_add_name("player_instrument", before_instrument, NULL, NULL) ||
         rc_hook_add_name("guitar_inlays_load", before_inlays_load, after_inlays_load, NULL);
}

int rs_players_guitars_start(void) {
  if (RS_G64() ? start_mac() : start_lp()) {
    rs_mods_logf("players: no guitars for players 3 and 4 (a hook point is missing)");
    return 0;
  }
  return 1;
}
