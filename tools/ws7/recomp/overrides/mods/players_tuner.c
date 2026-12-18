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
// players, and as they end it begins again for ours as a pair, instead of going on: the same places and numbers, on
// the inputs of players 3 and 4, and while a tuner or the stage is at work the session's tuning and the profile of
// player 0 and 1 are those of 2 and 3. Outside that work they are whose they always were. With three playing the
// second neck is let go as soon as it is made.
//
// A player who is Disconnected has nothing to tune, and the page doesn't ask about them (a player on a microphone has,
// and is asked as anyone is). It has ours to ask about then too, and at the stage nobody waits for them: their neck is
// let go as that of a fourth who isn't there. The game, with two, makes one for them to skip.
//
// Who they are is on a panel of its own, with a name, a path and an input for each of the two, which is written again
// as the stage changes hands.
//
// At its right is a line with each one's tuning, which the stage writes into its data as it is shown, for the pair it
// is for; the movie made them once, and the overlay's edit of it (edit_tuner) shows them again. A player who isn't
// there has no line.
//
// What else is asked during that work is not the stage's, and gets the game's own answer about player 0 and 1: what
// is told to the rest of the game (an event is heard by everyone before the stage goes on, the one that the song may
// begin by the keeper of guitars, which makes a guitar again when it isn't as the player's profile has it), and the
// guitars' descriptions. And the stage's end is the game's: our two tuners are gone by then.
//
// The necks are those of ours, with the strings they have: the guitars of players_guitars.c, asked for as their turn
// begins, which waits for them, and emptied as it ends. In a song's pause menu they are the song's: a tuner puts all
// of its guitar in the half of the picture it is for, and they go back to where the song has them. The picture is the
// game's for two while the stage is there (players_view.c). Without a guitar of their own a player gets the game's.
//
// Calibrate, pressed in our turn, opens the game's calibration page for two (CalibrationMeter_MP), which serves ours
// the way the stage does: as it takes its data its inputs are those of players 3 and 4 and the names of its sound
// parameters and events say P3 and P4, and while it is at work the profile of player 0 and 1 is that of 2 and 3, so
// what it measures is written into theirs, under the game's own keys. With three playing it is the page for one, and
// the second meter is nobody's. Back at the stage our turn begins again at once. Pressed in the game's turn, or from
// anywhere else, the page is the game's own.
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

#define ID 33         // an arrangement's identity as text: 32 letters and digits
#define STAYS 0x12    // ui_stage_state: on the screen, with nothing new to show
#define LOADED 2      // made, and not yet asked to come
#define CHANGED 0xf
#define PLACE(p) (2 * (p))  // where the stage has the tuner of player 0 and 1

static int g_ours;                  // the stage is at our pair
static int g_done;                  // it has been, and ends
static int g_ask;                   // the page is to have the tuner, for ours, as it asks about its second player
static _Thread_local int g_work;    // how deep in the stage's or a tuner's work this thread is

// And in what is not its work though done from there, which may lead back to the stage (a button is an event): how
// deep the work was at each of these, the innermost last
#define DEEP 32
static _Thread_local int g_aside[DEEP + 1], g_asides;

// The calibration page: NONE, ASKED for by a button of our turn (at g_asked), OPEN for ours, BACK to our turn
enum { NONE, ASKED, OPEN, BACK };
static int g_calib;
static double g_asked;

static int deep_at_work(void) { return g_work > g_aside[g_asides < DEEP ? g_asides : DEEP]; }
static int ours_at_work(void) { return g_ours && deep_at_work(); }
static int page_at_work(void) { return g_calib == OPEN && deep_at_work(); }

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

// Disconnected: with nothing to tune. For ours that is to have no input on their page of the options
static int silent(int player) {
  if (player >= RS_PLAYERS_GAME) return !rs_players_input_name(player);
  return RC_ADDR(input_is_disconnected) && (uint8_t)OV_GUEST(input_is_disconnected, (uint64_t)player);
}

// How many there are to tune: those of the song that is on (its pause menu has the tuner too), or who would play it
static int players(void) {
  const int n = rs_players_in_song();
  return n ? n : rs_players_scene() ? rs_players_playing() : 0;
}

// What the page asks of each of its own: whether the tuning the session has is tuned to, and is the one they had last
static int to_tune(int player) {
  const uint64_t p = (uint64_t)player;
  if (silent(player)) return 0;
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
void rs_players_id_text(const uint64_t id[2], char text[ID]) {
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
  g_calib = NONE;
  return 0;
}

static void after_set(rc_ctx *c, void *user) {
  const int nonstop = user != NULL;
  if (g_set.player != RS_PLAYERS_GAME - 1 || !rs_players_scene()) return;
  const int n = rs_players_playing();
  if (n <= RS_PLAYERS_GAME) return;
  const uint64_t was = c->r[0], page = g_set.page, second[] = {g_set.id[0], g_set.id[1]};
  char text[ID];
  rs_players_id_text(second, text);
  rs_players_instruments();  // a bass's tuning is kept as a bass's
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {  // always both: the second neck looks for one, if briefly
    uint64_t id[] = {second[0], second[1]};
    const char *theirs = rs_players_arrangement(p, text);
    if (theirs && !id_read(theirs, id)) theirs = NULL;
    if (nonstop) OV_GUEST(nonstop_tuning_set, page, (uint64_t)p, id[0], id[1]);
    else OV_GUEST(song_tuning_set, page, (uint64_t)p, id[0], id[1]);
    if (p < n) rs_mods_logf("player %d tuning: of %s, %s", p + 1, theirs ? theirs : "Player 2's arrangement",
                            silent(p) ? "with no input to tune" : to_tune(p) ? "to be tuned to" : "tuned to already");
  }
  g_ask = any_to_tune(n);
  c->r[0] = was;
}

// The page's next question, of the same player: whether they are Disconnected, which would be the last
static int before_silent(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (!g_ask || OV_U32(a) != RS_PLAYERS_GAME - 1) return 0;
  ov_ret_u64(c, 0);
  return 1;
}

// (player) -> whether they have tuned to it: no for the second, when one of ours hasn't, and the page has the tuner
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

static uint64_t part_now(uint64_t *holder) {
  *holder = OV_GUESTV(input_apply_holder, NULL, 0);
  const uint64_t spawner = *holder ? AT(uint64_t, *holder, RC_OFF(scene_spawner)) : 0;
  return spawner ? AT(uint32_t, spawner, RC_OFF(scene_spawner_part)) : 0;
}

// Skipped tuners are there still, fading, at work on necks that the song is about to have. One ends as it does when it
// has faded, with its part at work: let go before that it leaves the picks on the highway, and its light in the
// guitar's list of them, which stops the game when the guitar's next light goes. It has none of them until its neck
// is there.
static void end_both(uint64_t m) {
  uint64_t holder;
  const uint64_t was = part_now(&holder);
  for (int i = 0; i < RS_PLAYERS_GAME; i++) {
    const uint64_t tuner = tuner_at(m, PLACE(i));
    if (tuner && AT(uint8_t, tuner, RC_OFF(player_tuner_live)) && AT(uint64_t, tuner, RC_OFF(player_tuner_guitar))) {
      OV_GUEST(game_part_set, holder, (uint64_t)(i + 1));
      OV_GUEST(tuner_end, tuner);
      OV_GUEST(game_part_set, holder, was);
    }
    OV_GUEST(tuner_drop, m, PLACE(i));
  }
}

// A tuner has put their guitars in the game's halves of the picture
static void necks_back(void) {
  uint64_t holder;
  const uint64_t was = part_now(&holder);
  if (!holder) return;
  for (int p = RS_PLAYERS_GAME; p < RS_PLAYERS_MAX; p++) {
    const uint64_t guitar = rs_players_guitar(p);
    if (!guitar) continue;
    OV_GUEST(game_part_set, holder, (uint64_t)rs_players_game_id(p));
    OV_GUEST(guitar_group_now, guitar);
  }
  OV_GUEST(game_part_set, holder, was);
}

// Ours have had their turn: their tuners end, and the guitars made for it go, or are the song's again
static int g_made;
static void ours_end(uint64_t m) {
  end_both(m);
  if (g_made) rs_players_guitars_ask(0);
  else necks_back();
  g_made = g_ours = 0;
  g_done = 1;
  rs_players_view_empty(-1);
}

static uint64_t g_panel;
static void no_line(uint64_t stage, int i);
static int g_redraw;    // the movie is to be told of the stage's data again
static int g_lineless;  // the stage's players whose line of a tuning is left empty, a bit each

// The tuner the stage has made for its player i goes, as one who has ended, and the line of their tuning
static void leave_out(uint64_t stage, uint64_t m, int i) {
  OV_GUEST(tuner_drop, m, PLACE(i));
  (&AT(uint8_t, stage, RC_OFF(tuner_stage_ended)))[i] = 1;
  if (g_ours) rs_players_view_empty(i);  // its half of the picture is empty, as before a song
  g_lineless |= 1 << i;
  no_line(stage, i);
}

int rs_players_tuner_neck(int player) {
  const int theirs = player + RS_PLAYERS_GAME;
  return ours_at_work() && player >= 0 && player < RS_PLAYERS_GAME && rs_players_guitar(theirs) ? theirs : player;
}

// (stage): both have ended, or have been skipped, and the stage goes on. From the first pair to ours, and from ours
// to what comes after it, which is told at once and is the game's own.
//
// Not before it is on the screen. Its frames begin as it is made, while the page before it is still leaving, and a
// stage that goes on from there the game keeps for good among the pages that are coming: whatever leaves the screen
// after that waits for them all to have come, and no page has the buttons from then on (a song can't be paused, its
// page afterwards takes no key). The game's two can't be that fast; with a player left out the other one alone ends
// it, or nobody has to, so the frame asks again until the stage has come (before_in sees to it that it does). Only
// until then: Skip Tuner's answer ends the stage in the one frame that has it, as the stage comes back from under
// the question.
static _Thread_local int g_early;  // in a frame of a stage that has not been on the screen yet
static int g_came;                 // the stage has been there since it was made
static int before_complete(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (g_early) {
    ov_ret_void(c);
    return 1;
  }
  const uint64_t stage = OV_U64(a), m = manager();
  const int n = players(), third = !silent(RS_PLAYERS_GAME), fourth = n == RS_PLAYERS_MAX && !silent(n - 1);
  g_ask = 0;
  if (g_ours && m) {
    ours_end(m);
    rs_mods_logf("players: the tuner for players 3 and 4 has ended");
    return 0;
  }
  const int again = g_calib == BACK;
  g_calib = NONE;
  if (g_done || !m || n <= RS_PLAYERS_GAME || (!third && !fourth) ||
      (!again && !rs_players_in_song() && !any_to_tune(n)))
    return 0;
  uint8_t *ended = &AT(uint8_t, stage, RC_OFF(tuner_stage_ended));
  const uint8_t was[] = {ended[0], ended[1]};
  end_both(m);
  ended[0] = ended[1] = 0;
  g_ours = 1;
  g_made = !rs_players_in_song();
  if (g_made) rs_players_guitars_ask(n);  // the tuners wait for them
  g_panel = 0;
  g_lineless = 0;
  // As the stage is shown it makes the tuners that aren't there. It also has the manager split the screen, which takes
  // a screen that is split by now for someone else's, to be left so at the end
  uint8_t *left = &AT(uint8_t, m, RC_OFF(tuner_manager_split_before));
  const uint8_t left_was = *left;
  OV_GUEST(tuner_stage_show, stage);
  *left = left_was;
  if (!tuner_at(m, PLACE(0))) {  // nothing came of it: on, as without us
    rs_mods_logf("players: no tuner for players 3 and 4 (the stage made none)");
    ours_end(m);
    memcpy(ended, was, sizeof was);
    return 0;
  }
  if (!third) leave_out(stage, m, 0);
  if (!fourth) leave_out(stage, m, 1);
  g_redraw = 1;  // its lines have the tunings of ours by now
  rs_mods_logf("players: the tuner is for player%s", !fourth ? " 3" : !third ? " 4" : "s 3 and 4");
  ov_ret_void(c);
  return 1;
}

// (stage): a frame of it. The stage tells its movie of its data only when that changes, which the lines of ours
// don't make it do: it is told once it is on the screen with nothing new to show
static _Thread_local uint64_t g_updated;
static int before_update(rc_ctx *c, void *user) {
  OV_ARGS(a, c);
  g_updated = OV_U64(a);
  const uint32_t state = AT(uint32_t, g_updated, RC_OFF(ui_stage_state));
  if (state == LOADED) g_came = 0;
  if (state == STAYS || state == CHANGED) g_came = 1;  // the two in which a page is taken to have come (0x1002f19d0)
  g_early = !g_came;
  return before_work(c, user);
}
static void after_update(rc_ctx *c, void *user) {
  after_work(c, user);
  g_early = 0;
  uint32_t *state = &AT(uint32_t, g_updated, RC_OFF(ui_stage_state));
  if (g_calib == BACK && !g_ours && !g_done && *state == STAYS) {  // back from the calibration: ours again at once
    const uint64_t was = c->r[0];
    rs_mods_logf("players: back from the calibration of players 3 and 4, to their turn");
    OV_GUEST(tuner_stage_complete, g_updated);
    c->r[0] = was;
    return;
  }
  if (g_redraw && g_ours && *state == STAYS) {
    *state = CHANGED;
    g_redraw = 0;
  }
}

static _Thread_local uint64_t g_shown;
static int before_show(rc_ctx *c, void *user) {  // (stage): called until it is up
  OV_ARGS(a, c);
  g_shown = OV_U64(a);
  if (rs_players_in_song()) rs_players_view_tuner(1);
  return before_work(c, user);
}

// (stage, how, &with) -> 1 while the stage has not come onto the screen, which the menus ask each frame as its page
// comes. The game's waits for both of its tuners to be there and ready (0x1008abda0), so a stage with one who was
// left out, or whose tuner has ended, never came: it stayed behind the page before it, and when the other had tuned
// it went on to the song from there (before_complete). With such a one the answer is the stages' own, and the wait
// is for the tuners that are there.
static int before_in(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint64_t stage = OV_U64(a), how = OV_U32(a), with = OV_U64(a), m = manager();
  if (!m) return 0;
  const uint8_t *ended = &AT(uint8_t, stage, RC_OFF(tuner_stage_ended));
  int gone = 0;
  for (int i = 0; i < RS_PLAYERS_GAME; i++) gone |= ended[i] && !tuner_at(m, PLACE(i));
  if (!gone) return 0;
  uint32_t coming = (uint32_t)OV_GUEST(ui_stage_in, stage, how, with);
  for (int i = 0; i < RS_PLAYERS_GAME; i++) {
    const uint64_t t = tuner_at(m, PLACE(i));
    if (t && !AT(uint8_t, t, RC_OFF(player_tuner_ready))) coming = 1;
  }
  ov_ret_u32(c, coming);
  return 1;
}

// Nor does one of the game's two who is Disconnected hold the stage up, when ours are to have it after them. Each time
// the stage is shown it writes the lines of both tunings again, and the movie shows them again (the overlay's
// edit_tuner): one who isn't there keeps none.
static void after_show(rc_ctx *c, void *user) {
  after_work(c, user);
  const uint64_t stage = g_shown, m = manager(), was = c->r[0];
  for (int i = 0; i < RS_PLAYERS_GAME; i++)
    if (g_lineless >> i & 1) no_line(stage, i);
  c->r[0] = was;
  if (g_ours || g_done || !m || players() <= RS_PLAYERS_GAME) return;
  for (int i = 0; i < RS_PLAYERS_GAME; i++) {
    if (!tuner_at(m, PLACE(i)) || !silent(i)) continue;
    leave_out(stage, m, i);
    rs_mods_logf("player %d: Disconnected, no tuner", i + 1);
  }
  c->r[0] = was;
}

static int before_leave(rc_ctx *c, void *user) {  // cancelled, or on the way to the calibration
  (void)c; (void)user;
  const uint64_t m = manager();
  if (g_ours && m) ours_end(m);
  return 0;
}
static void after_leave(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0];
  rs_players_view_tuner(0);
  c->r[0] = was;
  g_ours = g_done = g_ask = g_lineless = g_redraw = g_came = 0;
}

// --- their names -------------------------------------------------------------------------------------------
// The panel's data is written by the game for its two, and ours go over them; it has it written again when the
// second pair's turn begins, and when it has ended.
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
static uint64_t child(uint64_t object, const char *name) {
  if (!object) return 0;
  snprintf((char *)g_mem + NAME, TEXT, "%s", name);
  return OV_GUEST(json_find, object, RC_GUEST(g_mem + NAME));
}

static uint64_t g_panel;      // the one that has ours, for as long as the stage is there
static uint64_t g_filled;     // the one being written

static int named(void) { return g_ours || g_calib == OPEN || (g_done && g_panel); }

static int before_fill(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_filled = OV_U64(a);
  return 0;
}
static void after_fill(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0], panel = g_filled, data = AT(uint64_t, panel, RC_OFF(ui_stage_data));
  if (!named()) {
    if (g_panel == panel) g_panel = 0;
    return;
  }
  if (!data || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return;
  static const char *const field[RS_PLAYERS_GAME][3] = {{"Player1Name", "Player1Path", "Player1InputMode"},
                                                        {"Player2Name", "Player2Path", "Player2InputMode"}};
  const int n = players();
  for (int i = 0; i < RS_PLAYERS_GAME; i++) {
    const uint64_t player = (uint64_t)(i + RS_PLAYERS_GAME);
    const char *name = (int)player < n ? rs_players_profile((int)player) : NULL;
    set_text(data, field[i][0], name ? name : "");
    if (name) {
      set_number(data, field[i][1], (uint8_t)OV_GUEST(player_path, player));
      set_number(data, field[i][2], (uint8_t)OV_GUEST(input_mode, player));
    } else {  // as the game has it for one player
      take_out(data, field[i][1]);
      take_out(data, field[i][2]);
    }
  }
  if (g_panel != panel) rs_mods_logf("players: the tuner's names are those of players 3 and 4");
  g_panel = panel;
  c->r[0] = was;
}

static _Thread_local uint64_t g_drawn;
static int before_draw(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_drawn = OV_U64(a);
  return 0;
}
static void after_draw(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t panel = g_drawn;
  if (named() ? g_panel != 0 : g_panel != panel) return;
  if (AT(uint32_t, panel, RC_OFF(ui_stage_state)) != STAYS) return;
  const uint64_t was = c->r[0];
  OV_GUEST(input_names_fill, panel, 1);
  if (g_ours) g_panel = panel;  // once, whatever came of it
  else g_panel = 0;
  c->r[0] = was;
}

// The stage's line of a tuning that is nobody's
static void no_line(uint64_t stage, int i) {
  if (!g_mem && !(g_mem = rc_guest_alloc(SIZE))) return;
  const uint64_t lines = child(AT(uint64_t, stage, RC_OFF(ui_stage_data)), "TextFields");
  const uint64_t line = child(lines, i ? "P2Tuning" : "P1Tuning");
  if (line) set_text(line, "Text", "");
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

// (lights, player, ...): where the neck's light is. The guitar has its player's number there, the tuner its own
static int before_light(rc_ctx *c, void *user) {
  (void)user;
  const int player = (int)(uint32_t)c->r[6], neck = rs_players_tuner_neck(player);
  if (neck == player) return 0;
  const uint64_t m = manager(), tuner = m ? tuner_at(m, PLACE(player)) : 0;
  if (tuner && AT(uint64_t, tuner, RC_OFF(player_tuner_guitar)) == rs_players_guitar(neck)) c->r[6] = (uint64_t)neck;
  return 0;
}

static void whose(uint64_t *player) {
  if ((ours_at_work() || page_at_work()) && (uint32_t)*player < RS_PLAYERS_GAME) *player = (uint32_t)*player + RS_PLAYERS_GAME;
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

// The stage's button for one who plays a bass on a guitar, or a bass again (tuner_stage_switch). What it asks of the
// session and the profile is ours as all of the stage's work is. What is left: that the profile says the other from
// now on, and the rest of the game hears of it, (player) -> whether it is a guitar now; and then the input whose
// detector is tuned again, which the game takes to be in the slot of the player's number.
static _Thread_local int g_switched;  // the player of ours whose input is asked for next, 0: none
static int before_bass(rc_ctx *c, void *user) {
  const int theirs = ours_at_work();
  whose(&c->r[7]);
  g_switched = theirs ? (int)(uint32_t)c->r[7] : 0;
  return before_aside(c, user);
}
static void after_bass(rc_ctx *c, void *user) {
  const uint64_t was = c->r[0];
  after_aside(c, user);
  if (g_switched) rs_mods_logf("player %d: plays bass on a %s", g_switched + 1, (uint8_t)was ? "guitar" : "bass");
  c->r[0] = was;
}
static int before_input(rc_ctx *c, void *user) {  // (slot) -> the input it is bound to
  (void)user;
  OV_ARGS(a, c);
  const int player = g_switched;
  if (!player || !ours_at_work() || (int)OV_U32(a) != player - RS_PLAYERS_GAME) return 0;
  g_switched = 0;
  ov_ret_u64(c, (uint32_t)rs_players_input(player));
  return 1;
}

// --- the calibration ---------------------------------------------------------------------------------------
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + t.tv_nsec / 1e9;
}

// (stage, ...): a button of the stage. One pressed in our turn may be Calibrate, whose page comes next
static int before_button(rc_ctx *c, void *user) {
  if (g_ours) {
    g_calib = ASKED;
    g_asked = now();
  }
  return before_work(c, user);
}

// A name of the page's that ends in the player's number, or has it after a P at the start: the number of ours, which
// is as long. In the text where the game has it, so the page lets it go as its own
static void name_ours(uint64_t at) {
  const rs_game_string *s = RC_HOST(at);
  char *text = s->room == at + 16 ? (char *)(void *)s : RC_HOST(s->text);
  const size_t n = strlen(text);
  char *digit = n > 1 && text[0] == 'P' && (text[1] == '1' || text[1] == '2') ? &text[1]
                : n && (text[n - 1] == '1' || text[n - 1] == '2') ? &text[n - 1] : NULL;
  if (digit) *digit = (char)(*digit + RS_PLAYERS_GAME);
}

#define NAMES 7  // a player's: the swell, the level, its return, the noise floor; the events to start, stop, fill
static _Thread_local uint64_t g_page;
static int before_load(rc_ctx *c, void *user) {  // (page, data)
  OV_ARGS(a, c);
  g_page = OV_U64(a);
  const int asked = g_calib == ASKED && now() - g_asked < 3;
  g_calib = NONE;
  const int n = players();
  if (asked && n > RS_PLAYERS_GAME && g_page) {
    for (int i = 0; i < RS_PLAYERS_GAME; i++) {
      const int input = RS_PLAYERS_GAME + i < n ? rs_players_input(RS_PLAYERS_GAME + i) : -1;
      (&AT(uint32_t, g_page, RC_OFF(calibration_inputs)))[i] = input >= 0 ? (uint32_t)input : 5;  // 5: none
      for (int k = 0; k < NAMES; k++)
        name_ours(g_page + (uint64_t)(RC_OFF(calibration_names) + i * RC_OFF(calibration_names_size) + k * 0x20));
    }
    g_calib = OPEN;
    g_panel = 0;
    rs_mods_logf("players: the calibration is for player%s", n < RS_PLAYERS_MAX ? " 3" : "s 3 and 4");
  }
  return before_work(c, user);
}
static void after_load(rc_ctx *c, void *user) {
  after_work(c, user);
  if (g_calib == OPEN && players() < RS_PLAYERS_MAX) AT(uint8_t, g_page, RC_OFF(calibration_two)) = 0;
}

static void after_page_leave(rc_ctx *c, void *user) {
  after_work(c, user);
  if (g_calib != OPEN) return;
  g_calib = BACK;  // the stage, shown again, goes on to our turn
  g_panel = 0;
  rs_mods_logf("players: the calibration of players 3 and 4 has ended");
}

// --- the saves of players 1 and 2 --------------------------------------------------------------------------
// The game saves a player's profile where it is asked to, on the thread that asks: the text is made at once
// (profile_save_now) if saving is on. Asked from the work of the stage or of the calibration page, its questions
// about player 0 and 1 would get the profile of 2 and 3, and Player 1's file theirs: the save is aside from that work.
// And the saves are a table of two: one asked for player 2 or 3 (the number of a player of ours, as the stage's work
// tells the rest of the game) is let go, for there is nothing of the game's to save it with.
static int before_save_asked(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  const uint32_t player = OV_U32(a);
  if (player < RS_PLAYERS_GAME) return 0;
  static int said;
  if (!said++) rs_mods_logf("players: the game's save of player %u's profile is let go: it saves two", player + 1);
  ov_ret_void(c);
  return 1;
}

void rs_players_tuner_start(void) {
  if (!RC_ADDR(tuner_drop) || !RC_ADDR(tuner_end) || !RC_ADDR(tuning_differs) || !RC_ADDR(tuning_cents_differ) ||
      !RC_ADDR(tuning_capo_differs) || !RC_ADDR(tuner_manager) || !RC_ADDR(guitar_group_now) ||
      !RC_HAS_OFF(tuner_stage_ended) || !RC_HAS_OFF(tuner_manager_split_before) || !RC_HAS_OFF(ui_stage_state) ||
      !RC_HAS_OFF(player_tuner_live) || !RC_HAS_OFF(player_tuner_ready) || !RC_ADDR(ui_stage_in) ||
      !RC_HAS_OFF(guitar_entry_guitar) ||
      // the game's saves first, aside from all of it; then whose: the stage is not asked to begin for ours unless they are in
      rc_hook_add_name("profile_save_now", before_aside, after_aside, NULL) ||
      rc_hook_add_name("profile_save", before_save_asked, NULL, NULL) ||
      rc_hook_add_name("neck_light_set", before_light, NULL, NULL) ||
      rc_hook_add_name("player_tuner_start", before_start, NULL, NULL) ||
      rc_hook_add_name("session_tuning", before_entry, NULL, NULL) ||
      rc_hook_add_name("profile_of_player", before_entry, NULL, NULL) ||
      rc_hook_add_name("tuning_save", before_save, after_aside, NULL) ||
      rc_hook_add_name("event_send", before_aside, after_aside, NULL) ||
      rc_hook_add_name("guitar_describe", before_aside, after_aside, NULL) ||
      rc_hook_add_name("tuners_update", before_work, after_work, NULL) ||
      rc_hook_add_name("tuner_stage_show", before_show, after_show, NULL) ||
      rc_hook_add_name("tuner_stage_in", before_in, NULL, NULL) ||
      rc_hook_add_name("tuner_stage_update", before_update, after_update, NULL) ||
      rc_hook_add_name("tuner_stage_button", before_button, after_work, NULL) ||
      rc_hook_add_name("tuner_stage_back", before_work, after_work, NULL) ||
      rc_hook_add_name("input_of_slot", before_input, NULL, NULL) ||
      rc_hook_add_name("bass_on_guitar_switch", before_bass, after_bass, NULL) ||
      rc_hook_add_name("input_is_disconnected", before_silent, NULL, NULL) ||
      rc_hook_add_name("tuner_stage_leave", before_leave, after_leave, NULL) ||
      rc_hook_add_name("tuner_stage_complete", before_complete, NULL, NULL) ||
      rc_hook_add_name("tuning_done", before_done, NULL, NULL) ||
      rc_hook_add_name("song_tuning_set", before_set, after_set, NULL) ||
      rc_hook_add_name("nonstop_tuning_set", before_set, after_set, (void *)1)) {
    rs_mods_logf("players: no tuner for players 3 and 4 (a hook point is missing)");
    return;
  }
  if (rc_hook_add_name("input_names_fill", before_fill, after_fill, NULL) ||
      rc_hook_add_name("input_names_update", before_draw, after_draw, NULL))
    rs_mods_logf("players: the tuner has the names of players 1 and 2 for 3 and 4 too (a hook point is missing)");
  // the page is ours only once all of these are in: the last of them makes it so
  if (!RC_HAS_OFF(calibration_inputs) || !RC_HAS_OFF(calibration_names) || !RC_HAS_OFF(calibration_names_size) ||
      !RC_HAS_OFF(calibration_two) || !RC_ADDR(calibration_show) || !RC_ADDR(calibration_update) ||
      !RC_ADDR(calibration_back) || !RC_ADDR(calibration_button) ||
      rc_hook_add_name("calibration_show", before_work, after_work, NULL) ||
      rc_hook_add_name("calibration_update", before_work, after_work, NULL) ||
      rc_hook_add_name("calibration_back", before_work, after_work, NULL) ||
      rc_hook_add_name("calibration_button", before_work, after_work, NULL) ||
      rc_hook_add_name("calibration_leave", before_work, after_page_leave, NULL) ||
      rc_hook_add_name("calibration_load", before_load, after_load, NULL))
    rs_mods_logf("players: Calibrate in the tuner of players 3 and 4 is the game's for players 1 and 2 (a hook point is missing)");
}
