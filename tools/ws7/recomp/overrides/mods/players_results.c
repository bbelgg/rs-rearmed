// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the results after it. Written as a mod is
// (rc_mod.h), one source for every edition; nothing here runs with the switch unset, or after a song for two.
//
// What the game has for two. A song leads to the stage LearnASong_SongReview, one picture with both players: the
// name, the mastery of the arrangement before the song and after it, and what each did this time, all gathered once,
// as the stage is made. The song's own results are the session's, by the player's number, and players 3 and 4 have
// theirs there as the others do, from their own games (players_song.c). The mastery is the statistics', which are for
// two: they take nothing of anyone else's and answer 0.
//
// What is added for players 3 and 4. From the game's page, CONTINUE leads to the same page once more: a second stage
// of the overlay's (cache_overlay.py, edit_players_review), as a page can't lead to itself. While that one is made,
// what it asks of players 0 and 1 is answered for 2 and 3: the session's results, the song, the statistics, the
// pictures' levels and the names. From there the way is the game's. With three playing it is the page as the game has
// it for one player, with Player 3's name in the artist's line, as that page has no place for a name.
//
// The statistics of ours are worked out here by the game's own rules, over what the player's saved profile has. The
// game keeps statistics for players 1 and 2 alone, so these are in no profile: they are kept from run to run by the
// profile and the arrangement in the file of what players 3 and 4 chose (players_saved.c), each time one changes.
//
// Not done a second time as the page is shown again: the leaderboard isn't asked, and the count of songs played and
// what hangs on it is left alone. What the page waits for, the save of Player 1's, is not asked of ours.
//
// Not here: the page between the songs of Nonstop Play, which is on a clock (players_nonstop.c). It shows what is
// kept here.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

#define STAGE "LearnASong_SongReview34"
#define U64(p) ((uint64_t)(uintptr_t)(p))

static int g_played;    // how many played the song that has ended, until its results have been left; 0: the game's own
static int g_next;      // the page asked for next is ours
static uint64_t g_page; // our page, for as long as it is there
static uint64_t g_info; // what the game's page knew of the song ("PreSongInfo"), a reference, for ours
static char g_then[64]; // where the game's page was to lead, empty: where it always does

static int player_of(int i) { return i + RS_PLAYERS_GAME; }

// --- JSON --------------------------------------------------------------------------------------------------
enum { OUT = 0, KEY = 16, VALUE = 32, READ = 48, NAME = READ + RS_MODS_TEXT, TEXT = NAME + 64,
       WHO = TEXT + RS_PLAYERS_NAME, SIZE = WHO + RS_PLAYERS_MORE * RS_PLAYERS_NAME };
static uint8_t *g_mem;  // room in the game's memory for what its calls read and write here
static int have_mem(void) { return g_mem || (g_mem = rc_guest_alloc(SIZE)); }

static uint64_t ptr_at(const void *at) {
  uint64_t g = 0;
  memcpy(&g, at, (size_t)rc_guest_ptr_size);
  return g;
}
static uint64_t name_at(const char *name) {
  snprintf((char *)g_mem + NAME, TEXT - NAME, "%s", name);
  return U64(g_mem + NAME);
}
static uint64_t child(uint64_t object, const char *name) {
  return object ? OV_GUEST(json_find, object, name_at(name)) : 0;
}
static void release(uint64_t node) {
  if (node) OV_VCALL(node, RC_SLOT(json_node_release));
}
static uint64_t key_begin(const char *name) {
  memset(g_mem, 0, VALUE);
  OV_GUEST(json_key_make, U64(g_mem + KEY), name_at(name));
  return U64(g_mem + KEY);
}
static void key_end(void) {
  release(ptr_at(g_mem + OUT));
  OV_GUEST(json_key_free, U64(g_mem + KEY));
}
static void set_text(uint64_t object, const char *name, const char *text) {
  const uint64_t key = key_begin(name);
  snprintf((char *)g_mem + TEXT, WHO - TEXT, "%s", text);
  OV_GUEST(json_set_text, U64(g_mem + OUT), object, key, U64(g_mem + TEXT));
  key_end();
}
static void set_number(uint64_t object, const char *name, double v) {
  const uint64_t ints[] = {U64(g_mem + OUT), object, key_begin(name)};
  uint64_t d;
  memcpy(&d, &v, sizeof d);
  rc_call_guest(RC_GA(json_set_number), ints, 3, &d, 1, NULL);
  key_end();
}
static void take_out(uint64_t object, const char *name) {
  if (!object) return;
  OV_GUEST(json_object_remove, object, key_begin(name));
  key_end();
}
static double number(uint64_t object, const char *name) {
  double v = 0;
  memset(g_mem + VALUE, 0, 8);
  if (object && (uint8_t)OV_GUEST(json_get_number, U64(g_mem + VALUE), object, name_at(name)))
    memcpy(&v, g_mem + VALUE, 8);
  return v;
}

// --- the statistics ----------------------------------------------------------------------------------------
// Those of a song that the page and the song's game use, by the game's numbers for them; and the accuracy, which
// Nonstop Play shows between songs
enum { PEAK, PEAK_BEFORE, LAST, LAST_BEFORE, LEARNED, COUNT, STATS, ACCURACY = 18 };
_Static_assert(STATS == RS_PLAYERS_STATS, "the statistics kept are these");
#define SONGS 64  // songs at hand for each, the oldest gone first
typedef struct {
  uint8_t id[16];  // the arrangement's identity
  int used;
  double v[STATS], accuracy;
} song_stats;
static song_stats g_stats[RS_PLAYERS_MORE][SONGS];
static int g_oldest[RS_PLAYERS_MORE];
static char g_whose[RS_PLAYERS_MORE][RS_PLAYERS_NAME];  // the profile they are over
static struct {
  song_stats *song;  // the one they have just played
  double before;     // its peak before that
} g_now[RS_PLAYERS_MORE];

double rs_players_stat(double had, double v, int mode) {
  switch (mode) {
    case 1: return v > had ? v : had;
    case 2: return v < had ? v : had;
    case 3: return had + v;
    case 4: return had - v;
    default: return v;
  }
}

static uint64_t context(void) { return ptr_at((const void *)(uintptr_t)RC_GA(tone_context)); }

void rs_players_stats_begin(double *v, const double *kept, double peak, double count) {
  memset(v, 0, STATS * sizeof *v);
  if (kept) memcpy(v, kept, STATS * sizeof *v);
  if (peak > v[PEAK]) v[PEAK] = peak;
  if (count > v[COUNT]) v[COUNT] = count;
}

static void id_text(const song_stats *s, char text[33]) {
  uint64_t id[2];
  memcpy(id, s->id, sizeof id);
  rs_players_id_text(id, text);
}

// What was kept of the arrangement for the profile, and what the saved profile has of it
static void stats_read(int i, song_stats *s) {
  char text[33];
  double kept[STATS], peak = 0, count = 0;
  id_text(s, text);
  s->accuracy = 0;
  if (have_mem()) {
    memset(g_mem + VALUE, 0, 8);
    OV_GUEST(profile_of_player, U64(g_mem + VALUE), context(), (uint64_t)player_of(i));
    const uint64_t profile = ptr_at(g_mem + VALUE), song = child(child(child(profile, "Stats"), "Songs"), text);
    peak = number(song, "MasteryPeak");
    count = number(song, "PlayedCount");
    s->accuracy = number(song, "AccuracyGlobal");
    release(profile);
  }
  const int has = rs_players_saved_song(g_whose[i], text, kept);
  rs_players_stats_begin(s->v, has ? kept : NULL, peak, count);
  if (has) rs_mods_logf("player %d mastery, as last time: best %.1f%%, last %.1f%%", player_of(i) + 1,
                        100 * s->v[PEAK], 100 * s->v[LAST]);
}

static song_stats *stats_of(int i, const void *id) {
  for (int k = 0; k < SONGS; k++)
    if (g_stats[i][k].used && !memcmp(g_stats[i][k].id, id, 16)) return &g_stats[i][k];
  song_stats *s = &g_stats[i][g_oldest[i]++ % SONGS];
  memset(s, 0, sizeof *s);
  memcpy(s->id, id, 16);
  s->used = 1;
  stats_read(i, s);
  return s;
}

static _Thread_local int g_depth, g_work;  // calls of our page's that are on, and the one that is its work

// (value, statistics, which, player, &identity, how): the game's own does nothing for a player past its two
static int before_stat_set(rc_ctx *c, void *user) {
  (void)user;
  const int i = (int)(uint32_t)c->r[2] - RS_PLAYERS_GAME;
  const uint32_t stat = (uint32_t)c->r[6];
  if (i < 0 || i >= RS_PLAYERS_MORE || (stat >= STATS && stat != ACCURACY) || !c->r[1]) return 0;
  double v;
  memcpy(&v, &c->x[0], sizeof v);
  song_stats *s = stats_of(i, RC_HOST(c->r[1]));
  if (g_now[i].song != s) {
    g_now[i].song = s;
    g_now[i].before = s->v[PEAK];
  }
  double *had = stat == ACCURACY ? &s->accuracy : &s->v[stat];
  *had = rs_players_stat(*had, v, (int)(uint32_t)c->r[8]);
  if (stat == ACCURACY) return 0;
  char text[33];
  id_text(s, text);
  rs_players_saved_set_song(g_whose[i], text, s->v);
  return 0;
}

int rs_players_results_last(int player, double *mastery, double *accuracy) {
  const int i = player - RS_PLAYERS_GAME;
  if (i < 0 || i >= RS_PLAYERS_MORE || !g_now[i].song) return 0;
  *mastery = g_now[i].song->v[PEAK];
  *accuracy = g_now[i].song->accuracy;
  return 1;
}

// (statistics, which, player, &identity, double *out, int) -> bool. A song's game asks for the mastery of this time,
// which it has just set; anything else is asked by our page, and of the song they have just played
static int before_stat_get(rc_ctx *c, void *user) {
  (void)user;
  const uint32_t stat = (uint32_t)c->r[6], player = (uint32_t)c->r[2];
  const int page = g_work != 0, i = (int)player - (page && player < RS_PLAYERS_GAME ? 0 : RS_PLAYERS_GAME);
  if (i < 0 || i >= RS_PLAYERS_MORE || stat >= STATS || (!page && stat != LAST) || !c->r[8]) return 0;
  const song_stats *s = g_now[i].song;
  if (!page && c->r[1]) s = stats_of(i, RC_HOST(c->r[1]));
  const double v = s ? s->v[stat] : 0;
  memcpy(RC_HOST(c->r[8]), &v, sizeof v);
  ov_ret_u64(c, s != NULL);
  return 1;
}

void rs_players_results_song(int players) {
  g_played = players > RS_PLAYERS_GAME ? players : 0;
  g_next = 0;
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    g_now[i].song = NULL;
    g_now[i].before = 0;
    const char *name = rs_players_profile(player_of(i));
    if (!name) name = "";
    if (!strcmp(name, g_whose[i])) continue;
    snprintf(g_whose[i], sizeof g_whose[i], "%s", name);
    memset(g_stats[i], 0, sizeof g_stats[i]);
    g_oldest[i] = 0;
  }
}

// --- from the game's page to ours --------------------------------------------------------------------------
static uint64_t session_holder(void) {
  const uint64_t at = context();
  return at ? ptr_at((uint8_t *)RC_HOST(at) + RC_OFF(context_session_holder)) : 0;
}

// The session has the results of both of ours: the page copies them without a look at whether they are there
static int have_results(void) {
  const uint64_t holder = session_holder();
  const uint64_t session = holder ? ptr_at((uint8_t *)RC_HOST(holder) + RC_OFF(session_holder_session)) : 0;
  int n = 0;
  for (int i = 0; session && i < RS_PLAYERS_MORE; i++) {
    memset(g_mem + VALUE, 0, 8);
    OV_GUEST(session_performance, U64(g_mem + VALUE), session, (uint64_t)player_of(i));
    const uint64_t theirs = ptr_at(g_mem + VALUE);
    n += child(theirs, "Results") != 0;
    release(theirs);
  }
  return n == RS_PLAYERS_MORE;
}

static int have_stage(void) {
  memset(g_mem + VALUE, 0, 8);
  OV_GUEST(ui_stage_find, U64(g_mem + VALUE), context(), name_at(STAGE));
  const uint64_t stage = ptr_at(g_mem + VALUE);
  release(stage);
  return stage != 0;
}

static uint64_t controller(uint64_t page) {
  return child(AT(uint64_t, page, RC_OFF(ui_stage_definition)), "Controller");
}
static void lead_to(uint64_t from, const char *stage) {
  if (*stage) set_text(from, "NextStage", stage);
  else take_out(from, "NextStage");
}

// (page): CONTINUE, or twenty seconds without a button. Where it leads is in the page's definition, which is ours
// for as long as it takes.
static uint64_t g_led;
static int before_continue(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t page = c->r[7];
  g_led = 0;
  if (page == g_page || g_played <= RS_PLAYERS_GAME || !have_mem()) return 0;
  if (g_page) {  // it has led to ours already
    ov_ret_u64(c, 0);
    return 1;
  }
  // (a page for one player: the song for more was left without its results)
  const uint64_t data = AT(uint64_t, page, RC_OFF(ui_stage_data)), info = AT(uint64_t, page, RC_OFF(review_song_info));
  if (!number(child(data, "SongInfo"), "P2_Mastery") && !child(data, "P2_Results")) return 0;
  const uint64_t from = controller(page);
  const char *no = !from || !info    ? "the game's page isn't as expected"
                   : !have_stage()   ? "the overlay has no page for them"
                   : !have_results() ? "the session has none"
                                     : NULL;
  if (no) {
    rs_mods_logf("players: no results for players 3 and 4 (%s)", no);
    g_played = 0;
    return 0;
  }
  release(g_info);
  memset(g_mem + VALUE, 0, 8);
  const uint64_t copy[] = {U64(g_mem + VALUE), info};
  ov_vcall_n(info, RC_SLOT(json_node_copy), copy, 2);
  g_info = ptr_at(g_mem + VALUE);
  if (!g_info) return 0;
  rs_mods_text_begin(g_mem + READ);
  OV_GUEST(json_get_text, U64(g_mem + READ), from, name_at("NextStage"));
  rs_mods_text_end(g_mem + READ, g_then, sizeof g_then);
  lead_to(from, STAGE);
  g_led = from;
  g_next = 1;
  return 0;
}
static void after_continue(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (g_led) lead_to(g_led, g_then);
  g_led = 0;
}

// --- our page ----------------------------------------------------------------------------------------------
static int work_begin(int ours) {
  g_depth++;
  if (ours && !g_work) g_work = g_depth;
  return 0;
}
static void work_end(void) {
  if (g_work == g_depth) g_work = 0;
  g_depth--;
}
static int before_work(rc_ctx *c, void *user) {  // (page, ...)
  (void)user;
  return work_begin(g_page && c->r[7] == g_page);
}
static void after_work(rc_ctx *c, void *user) {
  (void)c; (void)user;
  work_end();
}

// (page, &definition) -> bool: the page is made. It takes what is known of the song from the session, where the
// song's own page left it for the game's
static int before_init(rc_ctx *c, void *user) {
  (void)user;
  if (g_next) {
    g_next = 0;
    g_page = c->r[7];
    const uint64_t holder = session_holder();
    const uint64_t doc = holder ? ptr_at((uint8_t *)RC_HOST(holder) + RC_OFF(session_holder_data)) : 0;
    if (doc && g_info) {
      const uint64_t key = key_begin("PreSongInfo");
      memcpy(g_mem + VALUE, &g_info, 8);
      OV_GUEST(json_object_set, doc, key, U64(g_mem + VALUE));
      key_end();
    }
    release(g_info);
    g_info = 0;
  }
  return before_work(c, user);
}
static void after_init(rc_ctx *c, void *user) {
  (void)user;
  const int ours = g_work == g_depth;
  const uint64_t page = g_page;
  work_end();
  if (!ours || !(uint8_t)c->r[0]) return;
  const uint64_t info = AT(uint64_t, page, RC_OFF(review_song_info)), from = controller(page);
  if (info) {
    set_number(info, "Mastery", 100 * g_now[0].before);
    set_number(info, "P2_Mastery", 100 * g_now[1].before);
  }
  if (from) lead_to(from, g_then);  // from here on as the game's page would have gone
}

// (page): all of it is in the data for its movie. With three the second half is nobody's
static void after_fill(rc_ctx *c, void *user) {
  (void)c; (void)user;
  const int ours = g_work == g_depth;
  work_end();
  if (!ours) return;
  const uint64_t data = AT(uint64_t, g_page, RC_OFF(ui_stage_data)), info = child(data, "PreSongInfo");
  take_out(data, "playnexts");  // Player 1's, who has seen them
  if (g_played < RS_PLAYERS_MAX) {
    static const char *const second[] = {"P2_Results", "P2_Performance", "P2_PerformanceAudio"};
    for (size_t i = 0; i < sizeof second / sizeof *second; i++) take_out(data, second[i]);
    take_out(child(data, "SongInfo"), "P2_Mastery");
    take_out(info, "P2_Mastery");
    const char *name = rs_players_profile(player_of(0));
    if (info) {
      set_text(info, "Artist", name ? name : "PLAYER 3");
      set_text(info, "Arrangement", "");  // Player 1's
    }
  }
  rs_mods_logf("players: the results are for player%s", g_played < RS_PLAYERS_MAX ? " 3" : "s 3 and 4");
  for (int i = 0; i < g_played - RS_PLAYERS_GAME; i++) {
    const song_stats *s = g_now[i].song;
    if (s) rs_mods_logf("player %d results: mastery %.1f%% this time, best %.1f%% (before %.1f%%)", player_of(i) + 1,
                        100 * s->v[LAST], 100 * s->v[PEAK], 100 * g_now[i].before);
    else rs_mods_logf("player %d results: no mastery (the song gave none)", player_of(i) + 1);
  }
}

static int before_leave(rc_ctx *c, void *user) {
  (void)user;
  if (c->r[7] != g_page) return 0;
  g_page = 0;
  g_played = 0;
  return 0;
}

// --- whose -------------------------------------------------------------------------------------------------
static void whose(uint64_t *player) {
  if (g_work && (uint32_t)*player < RS_PLAYERS_GAME) *player = (uint32_t)*player + RS_PLAYERS_GAME;
}
static int before_performance(rc_ctx *c, void *user) {  // (&out, session, player)
  (void)user;
  whose(&c->r[2]);
  return 0;
}
static int before_level(rc_ctx *c, void *user) {  // (player, &identity, ...)
  (void)user;
  whose(&c->r[7]);
  return 0;
}

// (session, player, &identity out) -> bool: the arrangement they played. With three the page has no second one, and
// makes no picture for it
static int before_song_id(rc_ctx *c, void *user) {
  (void)user;
  const uint32_t i = (uint32_t)c->r[6];
  if (!g_work || i >= RS_PLAYERS_GAME) return 0;
  if (player_of((int)i) >= g_played) {
    ov_ret_u64(c, 0);
    return 1;
  }
  if (!g_now[i].song || !c->r[2]) return 0;  // the game's own player's: the same song
  memcpy(RC_HOST(c->r[2]), g_now[i].song->id, 16);
  ov_ret_u64(c, 1);
  return 1;
}

static int before_not_again(rc_ctx *c, void *user) {
  (void)user;
  if (!g_work) return 0;
  ov_ret_u64(c, 0);
  return 1;
}

// The page's movie asks for the two names itself: (unused, &call), and the text it is given is made in between
static _Thread_local const char *g_say;
static int before_name(rc_ctx *c, void *user) {
  (void)user;
  g_say = NULL;
  if (!g_page || !g_mem || !c->r[6]) return 0;
  const uint64_t args = ptr_at((uint8_t *)RC_HOST(c->r[6]) + RC_OFF(movie_call_args));
  const double player = args ? AT(double, args, RC_OFF(movie_value_number)) : -1;
  if (player != 0 && player != 1) return 0;
  const int i = (int)player;
  const char *name = player_of(i) < g_played ? rs_players_profile(player_of(i)) : "";
  char *at = (char *)g_mem + WHO + i * RS_PLAYERS_NAME;
  if (name) snprintf(at, RS_PLAYERS_NAME, "%s", name);
  else snprintf(at, RS_PLAYERS_NAME, "PLAYER %d", player_of(i) + 1);
  g_say = at;
  return 0;
}
static void after_name(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_say = NULL;
}
static int before_text(rc_ctx *c, void *user) {  // (movie, &value, text)
  (void)user;
  if (g_say) c->r[2] = U64(g_say);
  return 0;
}

void rs_players_results_start(void) {
  if (!RC_ADDR(ui_stage_find) || !RC_ADDR(tone_context) || !RC_ADDR(profile_of_player) ||
      !RC_HAS_OFF(ui_stage_definition) || !RC_HAS_OFF(review_song_info) || !RC_HAS_OFF(context_session_holder) ||
      !RC_HAS_OFF(session_holder_session) || !RC_HAS_OFF(session_holder_data) || !RC_HAS_OFF(movie_call_args) ||
      !RC_HAS_OFF(movie_value_number) ||
      // the way to our page comes last: it isn't taken unless the rest is in
      rc_hook_add_name("song_stat_set", before_stat_set, NULL, NULL) ||
      rc_hook_add_name("song_stat_get", before_stat_get, NULL, NULL) ||
      rc_hook_add_name("session_performance", before_performance, NULL, NULL) ||
      rc_hook_add_name("session_song_id", before_song_id, NULL, NULL) ||
      rc_hook_add_name("song_level_now", before_level, NULL, NULL) ||
      rc_hook_add_name("song_level_ahead", before_level, NULL, NULL) ||
      rc_hook_add_name("ranks_ask", before_not_again, NULL, NULL) ||
      rc_hook_add_name("songs_played_count", before_not_again, NULL, NULL) ||
      rc_hook_add_name("songs_played_count_second", before_not_again, NULL, NULL) ||
      rc_hook_add_name("movie_profile_name", before_name, after_name, NULL) ||
      rc_hook_add_name("movie_text_make", before_text, NULL, NULL) ||
      rc_hook_add_name("review_image", before_work, after_work, NULL) ||
      rc_hook_add_name("review_ranks", before_work, after_work, NULL) ||
      rc_hook_add_name("review_gather", before_work, after_work, NULL) ||
      rc_hook_add_name("review_fill", before_work, after_fill, NULL) ||
      rc_hook_add_name("review_leave", before_leave, NULL, NULL) ||
      rc_hook_add_name("review_init", before_init, after_init, NULL) ||
      rc_hook_add_name("review_continue", before_continue, after_continue, NULL))
    rs_mods_logf("players: no results for players 3 and 4 (a hook point is missing)");
}
