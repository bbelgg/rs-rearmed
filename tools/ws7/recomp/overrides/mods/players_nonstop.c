// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the page between the songs of Nonstop Play.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset, and the page
// of a game for one or for two is left as it is.
//
// What the game has for two. Between two songs the stage NonStopPlay_Hub is there on a clock of eleven seconds, some
// nine or ten of which are left when it is seen: the song that was played at the left, the next one in the middle. Under the played one are two numbers, the best mastery
// of its arrangement and its accuracy, and they are Player 1's alone, with two playing as well: the page asks the
// statistics about player 0 and has one place for each number. What it adds up over the whole of Nonstop Play (the
// mastery, the accuracy, the longest streak, the songs played) it keeps in the session for players 0 and 1, the sum of
// the accuracies in a field for Player 1 and one for anybody else, and shows at the end of a game for one only.
//
// What is added, with more than two playing. The two numbers are each player's in turn, for as long as the page is
// there, with whose they are in front of the words: "P1 MASTERY", then "P2 MASTERY", and so on, the page's time shared
// out between them. The page shows its data again whenever the next song is changed, by a count in the data that its
// movie watches, and a turn is shown that way.
// Player 1's are the game's. Player 2's are the game's statistics, asked about the arrangement Player 2's were last
// written for; those of players 3 and 4 are the ones kept in players_results.c, as the game's statistics take nothing
// of theirs. A player the song left nothing of has a dash.
//
// Not done: the sums for players 3 and 4. Nothing shows them with more than one playing, and with no call of ours the
// two the game keeps have nothing of anybody else's in them.
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define U64(p) ((uint64_t)(uintptr_t)(p))
#define PANEL "PreviousSongData"  // the played song's part of the page's data
#define TIME 9.0    // seconds for a turn of each, from when the page is seen
#define STAYS 0x12  // ui_stage_state: on the screen, with nothing new to show
#define ROOM 48     // a text of the page's, at most
enum { MASTERY = 0, ACCURACY = 18 };  // the game's numbers of the two statistics

// The texts under the played song, by the names the page's movie knows them by: a word, and a number in two pieces
enum { M_WORD, M_WHOLE, M_REST, A_WORD, A_WHOLE, A_REST, TEXTS };
static const char *const TEXT_OF[TEXTS] = {"masteryTF",  "masteryValueTF",  "masteryValueSmallTF",
                                           "accuracyTF", "accuracyValueTF", "accuracyValueSmallTF"};

static int g_played;             // how many played the last song, 2 for the game's own
static int g_turn = -1;          // whose numbers the page has, -1 while it is the game's business
static int g_said;               // whose have been in the log since the page was filled, a bit each
static double g_seen;            // when the page was first seen with them, 0 until it is
static char g_own[TEXTS][ROOM];  // what the game wrote, Player 1's
static struct {
  uint64_t stats;  // the game's statistics
  uint8_t id[16];  // the arrangement Player 2's were written for in the last song
  int have;
} g_second;

void rs_players_percent(double v, char whole[8], char rest[8]) {
  float p = (float)v * 100;
  uint32_t bits;
  memcpy(&bits, &p, sizeof bits);
  bits &= ~0x1fffu;  // the page keeps ten binary digits of it, and cuts the rest off
  memcpy(&p, &bits, sizeof bits);
  if (!(p > 0)) p = 0;
  if (p > 100) p = 100;
  snprintf(whole, 8, "%d", (int)p);
  snprintf(rest, 8, ".%d%%", (int)(p * 10.f) % 10);
}

int rs_players_turn(double t, int n) {
  if (n <= 0 || !(t > 0)) return 0;
  return (int)(t * n / TIME) % n;
}

void rs_players_nonstop_song(int players) {
  g_played = players;
  g_second.have = 0;
}

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// --- JSON --------------------------------------------------------------------------------------------------
enum { OUT = 0, KEY = 16, VALUE = 32, ID = 48, READ = 64, NAME = READ + RS_MODS_TEXT, TEXT = NAME + 32,
       SIZE = TEXT + ROOM };
static uint8_t *g_mem;  // room in the game's memory for what its calls read and write here
static int have_mem(void) { return g_mem || (g_mem = rc_guest_alloc(SIZE)); }

static uint64_t ptr_at(const void *at) { return rs_g_ptr(at); }
static uint64_t name_at(const char *name) {
  snprintf((char *)g_mem + NAME, TEXT - NAME, "%s", name);
  return U64(g_mem + NAME);
}
static uint64_t child(uint64_t object, const char *name) {
  return object ? OV_GUEST(json_find, object, name_at(name)) : 0;
}
static void key_begin(const char *name) {
  memset(g_mem, 0, VALUE);
  rs_g_key(g_mem + KEY, (const char *)(uintptr_t)name_at(name));
}
static void key_end(void) {
  const uint64_t set = ptr_at(g_mem + OUT);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  rs_g_key_free(g_mem + KEY);
}
static void set_text(uint64_t object, const char *name, const char *text) {
  if (!object) return;
  key_begin(name);
  snprintf((char *)g_mem + TEXT, SIZE - TEXT, "%s", text);
  OV_GUEST(json_set_text, U64(g_mem + OUT), object, U64(g_mem + KEY), U64(g_mem + TEXT));
  key_end();
}
static void set_number(uint64_t object, const char *name, double v) {
  key_begin(name);
  rs_g_set_number(g_mem + OUT, object, g_mem + KEY, v);
  key_end();
}
static void get_text(uint64_t object, const char *name, char *text, size_t room) {
  text[0] = 0;
  if (!object) return;
  rs_mods_text_begin(g_mem + READ);
  OV_GUEST(json_get_text, U64(g_mem + READ), object, name_at(name));
  rs_mods_text_end(g_mem + READ, text, room);
}

// --- whose numbers -----------------------------------------------------------------------------------------
// (value, statistics, which, player, &identity, how): the arrangement Player 2's are written for
static int before_stat_set(rc_ctx *c, void *user) {
  (void)user;
  if ((uint32_t)c->r[2] != RS_PLAYERS_GAME - 1 || !c->r[1] || !c->r[7]) return 0;
  g_second.stats = RS_G_REG(c, 7);
  memcpy(g_second.id, (const void *)(uintptr_t)c->r[1], sizeof g_second.id);  // a hook's pointer is the host's
  g_second.have = 1;
  return 0;
}

static double second_stat(int which) {
  double v = 0;
  memset(g_mem + VALUE, 0, 8);
  OV_GUEST(song_stat_get, g_second.stats, (uint64_t)which, (uint64_t)(RS_PLAYERS_GAME - 1), U64(g_mem + ID),
           U64(g_mem + VALUE), 0);
  memcpy(&v, g_mem + VALUE, sizeof v);
  return v;
}

// The best mastery and the accuracy of what a player other than the first has just played: 0 with none
static int numbers(int player, double *mastery, double *accuracy) {
  if (player >= RS_PLAYERS_GAME) return rs_players_results_last(player, mastery, accuracy);
  if (!g_second.have) return 0;
  memcpy(g_mem + ID, g_second.id, sizeof g_second.id);
  *mastery = second_stat(MASTERY);
  *accuracy = second_stat(ACCURACY);
  return 1;
}

// What signs the players in: Learn & Play has the Mac's getter in place, the object made long before this page
static int has_signin(void) {
  return RS_G64() ? RC_ADDR(autosave_signin_query) != 0 : RC_ADDR(rs_connect_service) != 0;
}
static uint64_t signin(void) {
  if (RS_G64()) return OV_GUESTV(autosave_signin_query, NULL, 0);
  return rs_g_ptr((const void *)(uintptr_t)RC_GA(rs_connect_service));
}

// Whether a second player is in the game, as the page asks it before it adds up Player 2's
static int for_several(void) {
  const uint64_t who = signin();
  return who && (uint8_t)OV_VCALL(who, RC_SLOT(autosave_query), (uint64_t)(RS_PLAYERS_GAME - 1));
}

static uint64_t texts(uint64_t page) {
  return child(child(rs_g_at(page, RC_OFF(ui_stage_data)), PANEL), "TextFields");
}

// The page's data has the numbers of a player, and whose they are
static void turn_to(uint64_t page, int player) {
  const uint64_t at = texts(page);
  if (!at) return;
  char text[TEXTS][ROOM];
  double mastery = 0, accuracy = 0;
  memcpy(text, g_own, sizeof text);
  const int have = !player || numbers(player, &mastery, &accuracy);
  if (player && have) {
    rs_players_percent(mastery, text[M_WHOLE], text[M_REST]);
    rs_players_percent(accuracy, text[A_WHOLE], text[A_REST]);
  } else if (player) {
    snprintf(text[M_WHOLE], ROOM, "-");
    snprintf(text[A_WHOLE], ROOM, "-");
    text[M_REST][0] = text[A_REST][0] = 0;
  }
  snprintf(text[M_WORD], ROOM, "P%d %.*s", player + 1, ROOM - 8, g_own[M_WORD]);
  snprintf(text[A_WORD], ROOM, "P%d %.*s", player + 1, ROOM - 8, g_own[A_WORD]);
  for (int k = 0; k < TEXTS; k++) set_text(child(at, TEXT_OF[k]), "Text", text[k]);
  if (g_said & 1 << player) return;
  g_said |= 1 << player;
  if (have) rs_mods_logf("player %d between songs: mastery %s%s, accuracy %s%s", player + 1, text[M_WHOLE],
                         text[M_REST], text[A_WHOLE], text[A_REST]);
  else rs_mods_logf("player %d between songs: nothing (the song left none)", player + 1);
}

// --- the page ----------------------------------------------------------------------------------------------
// (page): the played song, the next and the one after it are written into the page's data, as the page comes and
// whenever the next song is changed. From then on the turns are ours.
static uint64_t g_filling;
static int before_fill(rc_ctx *c, void *user) {
  (void)user;
  g_filling = RS_G_REG(c, 7);
  return 0;
}
static void after_fill(rc_ctx *c, void *user) {
  (void)c; (void)user;
  const uint64_t page = g_filling;
  g_filling = 0;
  g_turn = -1;
  if (!page || g_played <= RS_PLAYERS_GAME || !have_mem() || !for_several()) return;
  const uint64_t at = texts(page);
  if (!at) return;  // no song before this one
  for (int k = 0; k < TEXTS; k++) get_text(child(at, TEXT_OF[k]), "Text", g_own[k], ROOM);
  g_seen = 0;
  g_said = 0;
  turn_to(page, g_turn = 0);
}

// (page): a frame of it
static uint64_t g_updating;
static int before_update(rc_ctx *c, void *user) {
  (void)user;
  g_updating = RS_G_REG(c, 7);
  return 0;
}
static void after_update(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t page = g_updating, was = c->r[0];  // what the page answered, which the calls below would leave changed
  g_updating = 0;
  if (!page || g_turn < 0 || AT(uint32_t, page, RC_OFF(ui_stage_state)) != STAYS) return;
  if (!g_seen) g_seen = now_s();
  const int turn = rs_players_turn(now_s() - g_seen, g_played);
  if (turn == g_turn) return;
  turn_to(page, g_turn = turn);
  // as the page does when the next song is changed: it then shows its data again by itself
  const uint32_t count = ++AT(uint32_t, page, RC_OFF(nonstop_hub_shown));
  set_number(rs_g_at(page, RC_OFF(ui_stage_data)), "ReloadIdx", count);
  AT(uint8_t, page, RC_OFF(nonstop_hub_changed)) = 1;
  c->r[0] = was;
}

void rs_players_nonstop_start(void) {
  if (!has_signin() || !rs_g_has_keys() || !RC_HAS_OFF(ui_stage_data) || !RC_HAS_OFF(ui_stage_state) ||
      !RC_HAS_OFF(nonstop_hub_changed) || !RC_HAS_OFF(nonstop_hub_shown) ||
      rc_hook_add_name(RS_G64() ? "song_stat_set" : "song_stat_store", before_stat_set, NULL, NULL) ||
      rc_hook_add_name("nonstop_hub_fill", before_fill, after_fill, NULL) ||
      rc_hook_add_name("nonstop_hub_update", before_update, after_update, NULL))
    rs_mods_logf("players: between the songs of Nonstop Play the numbers are Player 1's (a hook point is missing)");
}
