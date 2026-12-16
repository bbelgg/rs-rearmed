// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the tuner before it. Written as a mod is
// (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. As a song is chosen, its page (the Nonstop Play's, before each of its songs) has the
// session keep the tuning of each player's arrangement, and asks of each whether they have tuned to it; when one
// hasn't, the tuner's stage comes first. That stage has two tuners, for players 0 and 1, kept in the first and third
// of the tuner manager's four places: each with a neck, a listener on the player's input, and the player's number, by
// which it asks the session for the tuning and the profile for the instrument. When both have ended it goes on.
//
// What is added for players 3 and 4. The page's question is also theirs. The stage is the game's, with its two
// players, and as they end it begins again for ours as a pair, instead of going on: the same necks, places and
// numbers, on the inputs of players 3 and 4, and while a tuner or the stage is at work the session's tuning and the
// profile of player 0 and 1 are those of 2 and 3. Outside that work they are whose they always were. With three
// playing the second neck is let go as soon as it is made.
//
// What else is asked during that work is not the stage's, and gets the game's own answer about player 0 and 1: what
// is told to the rest of the game (an event is heard by everyone before the stage goes on, the one that the song may
// begin by the keeper of guitars, which makes a guitar again when it isn't as the player's profile has it), and the
// guitars' descriptions. And the stage's end is the game's: our two tuners are gone by then.
//
// Not here: a bass on a guitar and back (the stage's button for it) does nothing for ours, and the necks are the
// guitars the game made for its own two, whatever ours play.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

#define ID 33         // an arrangement's identity as text: 32 letters and digits
#define PLACE(p) (2 * (p))  // where the stage has the tuner of player 0 and 1

static int g_ours;                  // the stage is at our pair
static int g_done;                  // it has been, and ends
static int g_ask;                   // the page is to have the tuner, for ours, as it asks about its second player
static _Thread_local int g_work;    // how deep in the stage's or a tuner's work this thread is

// And in what is not its work though done from there, which may lead back to the stage (a button is an event): how
// deep the work was at each of these, the innermost last
#define DEEP 32
static _Thread_local int g_aside[DEEP + 1], g_asides;

static int ours_at_work(void) { return g_ours && g_work > g_aside[g_asides < DEEP ? g_asides : DEEP]; }

static uint64_t manager(void) {
  uint64_t m = 0;
  memcpy(&m, (const void *)(uintptr_t)RC_GA(tuner_manager), (size_t)rc_guest_ptr_size);
  return m;
}

static uint64_t tuner_at(uint64_t m, int place) {
  uint64_t t = 0;
  memcpy(&t, (uint8_t *)RC_HOST(m) + RC_OFF(tuner_manager_tuners) + place * rc_guest_ptr_size, (size_t)rc_guest_ptr_size);
  return t;
}

// How many there are to tune: those of the song that is on (its pause menu has the tuner too), or who would play it
static int players(void) {
  const int n = rs_players_in_song();
  return n ? n : rs_players_scene() ? rs_players_playing() : 0;
}

// What the page asks of each of its own: whether the tuning the session has is tuned to, and is the one they had last
static int to_tune(int player) {
  const uint64_t p = (uint64_t)player;
  return !(uint8_t)OV_GUEST(tuning_done, p) || (uint8_t)OV_GUEST(tuning_differs, p) ||
         (uint8_t)OV_GUEST(tuning_cents_differ, p) || (uint8_t)OV_GUEST(tuning_capo_differs, p);
}

static int any_to_tune(int n) {
  for (int p = RS_PLAYERS_GAME; p < n; p++)
    if (to_tune(p)) return 1;
  return 0;
}

// --- the page ----------------------------------------------------------------------------------------------
// The identity goes in two registers, its bytes as a GUID's are in memory
static void id_text(const uint64_t id[2], char text[ID]) {
  uint32_t a;
  uint16_t b[2];
  uint8_t d[8];
  memcpy(&a, id, 4);
  memcpy(b, (const uint8_t *)id + 4, 4);
  memcpy(d, id + 1, 8);
  int n = snprintf(text, ID, "%08X%04X%04X", a, b[0], b[1]);
  for (int i = 0; i < 8; i++) n += snprintf(text + n, (size_t)(ID - n), "%02X", d[i]);
}

static int id_read(const char *text, uint64_t id[2]) {
  unsigned a, b[2], d[8];
  if (strlen(text) != ID - 1 || sscanf(text, "%8x%4x%4x%2x%2x%2x%2x%2x%2x%2x%2x", &a, &b[0], &b[1], &d[0], &d[1], &d[2],
                                       &d[3], &d[4], &d[5], &d[6], &d[7]) != 11)
    return 0;
  id[0] = a | (uint64_t)b[0] << 32 | (uint64_t)b[1] << 48;
  id[1] = 0;
  for (int i = 0; i < 8; i++) id[1] |= (uint64_t)d[i] << (8 * i);
  return 1;
}

// (page, player, identity): the page has the session keep the tuning of a player's arrangement. After its second
// player's, the same for ours. (The page's own method, which makes no use of the page.)
static _Thread_local struct {
  uint64_t page, id[2];
  uint32_t player;
} g_set;

static int before_set(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_set.page = OV_U64(a);
  g_set.player = OV_U32(a);
  g_set.id[0] = OV_U64(a);
  g_set.id[1] = OV_U64(a);
  if (g_set.player < RS_PLAYERS_GAME) g_ask = 0;
  return 0;
}

static void after_set(rc_ctx *c, void *user) {
  const int nonstop = user != NULL;
  if (g_set.player != RS_PLAYERS_GAME - 1 || !rs_players_scene()) return;
  const int n = rs_players_playing();
  if (n <= RS_PLAYERS_GAME) return;
  const uint64_t was = c->r[0], page = g_set.page, second[] = {g_set.id[0], g_set.id[1]};
  char text[ID];
  id_text(second, text);
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {  // always both: the second neck looks for one, if briefly
    uint64_t id[] = {second[0], second[1]};
    const char *theirs = rs_players_arrangement(p, text);
    if (theirs && !id_read(theirs, id)) theirs = NULL;
    if (nonstop) OV_GUEST(nonstop_tuning_set, page, (uint64_t)p, id[0], id[1]);
    else OV_GUEST(song_tuning_set, page, (uint64_t)p, id[0], id[1]);
    if (p < n) rs_mods_logf("player %d tuning: of %s, %s", p + 1, theirs ? theirs : "Player 2's arrangement",
                            to_tune(p) ? "to be tuned to" : "tuned to already");
  }
  g_ask = any_to_tune(n);
  c->r[0] = was;
}

// (player) -> whether they have tuned to it: no for the second, when one of ours hasn't, and the page has the tuner.
// (It doesn't ask of a second player on a microphone, who has nothing to tune.)
static int before_done(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (!g_ask || OV_U32(a) != RS_PLAYERS_GAME - 1) return 0;
  g_ask = 0;
  ov_ret_u64(c, 0);
  return 1;
}

// --- the stage ---------------------------------------------------------------------------------------------
static int before_work(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_work++;
  return 0;
}
static void after_work(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_work--;
}

static int before_aside(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (++g_asides <= DEEP) g_aside[g_asides] = g_work;
  return 0;
}
static void after_aside(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_asides--;
}

// Skipped tuners are there still, fading, at work on necks that the song is about to have
static void drop_both(uint64_t m) {
  for (int i = 0; i < RS_PLAYERS_GAME; i++) OV_GUEST(tuner_drop, m, PLACE(i));
}

// (stage): both have ended, or have been skipped, and the stage goes on. From the first pair to ours, and from ours
// to what comes after it, which is told at once and is the game's own.
static int before_complete(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint64_t stage = OV_U64(a), m = manager();
  const int n = players();
  g_ask = 0;
  if (g_ours && m) {
    drop_both(m);
    g_ours = 0;
    g_done = 1;
    rs_mods_logf("players: the tuner for players 3 and 4 has ended");
    return 0;
  }
  if (g_done || !m || n <= RS_PLAYERS_GAME || (!rs_players_in_song() && !any_to_tune(n))) return 0;
  uint8_t *ended = &AT(uint8_t, stage, RC_OFF(tuner_stage_ended));
  const uint8_t was[] = {ended[0], ended[1]};
  drop_both(m);
  ended[0] = ended[1] = 0;
  g_ours = 1;
  // As the stage is shown it makes the tuners that aren't there. It also has the manager split the screen, which takes
  // a screen that is split by now for someone else's, to be left so at the end
  uint8_t *left = &AT(uint8_t, m, RC_OFF(tuner_manager_split_before));
  const uint8_t left_was = *left;
  OV_GUEST(tuner_stage_show, stage);
  *left = left_was;
  if (!tuner_at(m, PLACE(0))) {  // nothing came of it: on, as without us
    rs_mods_logf("players: no tuner for players 3 and 4 (the stage made none)");
    drop_both(m);
    memcpy(ended, was, sizeof was);
    g_ours = 0;
    g_done = 1;
    return 0;
  }
  if (n < RS_PLAYERS_MAX) {
    OV_GUEST(tuner_drop, m, PLACE(1));
    ended[1] = 1;
  }
  rs_mods_logf("players: the tuner is for player%s", n < RS_PLAYERS_MAX ? " 3" : "s 3 and 4");
  ov_ret_void(c);
  return 1;
}

static void after_leave(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_ours = g_done = g_ask = 0;
}

// (stage, player): from a guitar that plays bass to a bass and back, which writes the profile of the number it has
static int before_switch(rc_ctx *c, void *user) {
  (void)user;
  if (!g_ours) return 0;
  ov_ret_void(c);
  return 1;
}

// --- whose -------------------------------------------------------------------------------------------------
// (tuner, mode, precision): it begins to listen, on the input it was made with
static int before_start(rc_ctx *c, void *user) {
  (void)user;
  if (!ours_at_work()) return 0;
  OV_ARGS(a, c);
  const uint64_t tuner = OV_U64(a);
  const uint32_t player = AT(uint32_t, tuner, RC_OFF(player_tuner_player));
  const int input = player < RS_PLAYERS_GAME ? rs_players_input((int)player + RS_PLAYERS_GAME) : -1;
  if (input >= 0) AT(uint32_t, tuner, RC_OFF(player_tuner_input)) = (uint32_t)input;
  return 0;
}

static void whose(uint64_t *player) {
  if (ours_at_work() && (uint32_t)*player < RS_PLAYERS_GAME) *player = (uint32_t)*player + RS_PLAYERS_GAME;
}
static int before_entry(rc_ctx *c, void *user) {  // (&out, session or database, player)
  (void)user;
  whose(&c->r[2]);
  return 0;
}

// (player): the tuning they have now is the profile's. It tells the rest of the game that the profile has changed,
// and who hears of it then works for the player it names
static int before_save(rc_ctx *c, void *user) {
  const int theirs = ours_at_work();
  whose(&c->r[7]);
  if (theirs) rs_mods_logf("player %d: tuned", (int)(uint32_t)c->r[7] + 1);
  return before_aside(c, user);
}

void rs_players_tuner_start(void) {
  if (!RC_ADDR(tuner_drop) || !RC_ADDR(tuning_differs) || !RC_ADDR(tuning_cents_differ) || !RC_ADDR(tuning_capo_differs) ||
      !RC_ADDR(tuner_manager) || !RC_HAS_OFF(tuner_stage_ended) || !RC_HAS_OFF(tuner_manager_split_before) ||
      // whose comes first: the stage is not asked to begin for ours unless they are in
      rc_hook_add_name("player_tuner_start", before_start, NULL, NULL) ||
      rc_hook_add_name("session_tuning", before_entry, NULL, NULL) ||
      rc_hook_add_name("profile_of_player", before_entry, NULL, NULL) ||
      rc_hook_add_name("tuning_save", before_save, after_aside, NULL) ||
      rc_hook_add_name("event_send", before_aside, after_aside, NULL) ||
      rc_hook_add_name("guitar_describe", before_aside, after_aside, NULL) ||
      rc_hook_add_name("tuners_update", before_work, after_work, NULL) ||
      rc_hook_add_name("tuner_stage_show", before_work, after_work, NULL) ||
      rc_hook_add_name("tuner_stage_update", before_work, after_work, NULL) ||
      rc_hook_add_name("tuner_stage_button", before_work, after_work, NULL) ||
      rc_hook_add_name("tuner_stage_back", before_work, after_work, NULL) ||
      rc_hook_add_name("tuner_stage_switch", before_switch, NULL, NULL) ||
      rc_hook_add_name("tuner_stage_leave", NULL, after_leave, NULL) ||
      rc_hook_add_name("tuner_stage_complete", before_complete, NULL, NULL) ||
      rc_hook_add_name("tuning_done", before_done, NULL, NULL) ||
      rc_hook_add_name("song_tuning_set", before_set, after_set, NULL) ||
      rc_hook_add_name("nonstop_tuning_set", before_set, after_set, (void *)1))
    rs_mods_logf("players: no tuner for players 3 and 4 (a hook point is missing)");
}
