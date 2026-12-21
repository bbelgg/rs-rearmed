// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the games that play their arrangements.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset, or while
// fewer than three play.
//
// What the game has for two. A song of the Multiplayer menu is a split game (GameSplitLAS): a small object that
// makes two Learn a Song games, each with its player's part of the song's definition ("Player1", "Player2"), and
// passes every call on to both. A number says whose part is worked on: 1 and 2 while one of them is called, 0
// between. What a part makes (its notes, its camera, its tone) is the player's by that number.
//
// What is added for players 3 and 4, numbers 3 and 4:
//   - a part of the definition each, the second player's with their own number and arrangement;
//   - a Learn a Song game each, made and called as the split game does its two, from its own methods' hook points.
//     The split game's object is left as it is: it knows nothing of them;
//   - the answers of the small tables from a part's number to a player, and from a player to an input, which stop
//     at two.
// With three playing there is no fourth game.
//
// The arrangement is the one chosen for them on the song's page (players_arrangement.c), and until one is, the one the
// game itself would pick for the player's path (their profile's PATH), among those of the song on that page. Nonstop
// Play has no page: there it is the first of the song's arrangements of the player's path.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define ID RS_PLAYERS_ID
#define TEXT 32
#define DONE 2   // what the methods that are called until they are done return then

static struct {
  uint64_t game;        // the player's Learn a Song game, a reference; 0: none
  int loaded, left;     // it has loaded, and it has ended
  uint16_t ready;       // the moment of the song it waits at for the others (split_ready)
} g_part[RS_PLAYERS_MORE];
static uint64_t g_split;  // the split game they belong to, 0: none
static int g_players;     // how many play it, 0 when it is the game's own business
static int g_game_loaded; // the split game's own two have loaded
static int g_counted;     // the notes are in the log
static uint16_t g_first;  // the first player's moment, as last seen
static uint16_t g_held;   // the second player's, put away while ours are behind
static char g_song[RS_PLAYERS_MORE][ID];  // the arrangement picked for each, empty: none
#define PAGE 24
static char g_page[PAGE][ID];  // the arrangements of the song they were picked on the page of
static int g_page_n;

int rs_players_game_id(int player) {
  return player >= RS_PLAYERS_GAME && player < RS_PLAYERS_MAX ? player + 1 : 0;
}

int rs_players_of_game_id(int id) { return id > RS_PLAYERS_GAME && id <= RS_PLAYERS_MAX ? id - 1 : -1; }

int rs_players_in_song(void) { return g_players; }

static int parts(void) { return g_players > RS_PLAYERS_GAME ? g_players - RS_PLAYERS_GAME : 0; }

#define U64(p) ((uint64_t)(uintptr_t)(p))

static _Thread_local int g_at_work;  // the number of the part of ours that is called, 0: none
static void part_on(int id) {
  g_at_work = id;
  rs_g_set_part(id);
}
static void mine_on(int i) { part_on(rs_players_game_id(i + RS_PLAYERS_GAME)); }

// --- the definition ----------------------------------------------------------------------------------------
enum {
  OUT = 0, KEY = 16, VALUE = 32, NAME = 48, STRING = NAME + ID, LAST = STRING + ID, READ = LAST + 16,
  SIZE = READ + RS_MODS_TEXT
};
static uint8_t *g_mem;  // room in the game's memory for what its calls read and write here

static const char *text_at(int at, const char *text) {
  snprintf((char *)g_mem + at, ID, "%s", text);
  return (const char *)g_mem + at;
}

static uint64_t find(uint64_t object, const char *name) {
  return object ? OV_GUEST(json_find, object, U64(text_at(NAME, name))) : 0;
}

static void key_begin(const char *name) {
  memset(g_mem, 0, VALUE);
  rs_g_key(g_mem + KEY, text_at(NAME, name));
}

static void key_end(void) {
  uint64_t set = rs_g_ptr(g_mem + OUT);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  rs_g_key_free(g_mem + KEY);
}

static void set_text(uint64_t object, const char *name, const char *text) {
  key_begin(name);
  OV_GUEST(json_set_text, U64(g_mem + OUT), object, U64(g_mem + KEY), U64(text_at(STRING, text)));
  key_end();
}

static void set_number(uint64_t object, const char *name, double v) {
  key_begin(name);
  rs_g_set_number(g_mem + OUT, object, g_mem + KEY, v);
  key_end();
}

static const char *part_name(int player) {
  static char name[TEXT];
  snprintf(name, sizeof name, "Player%d", player + 1);
  return name;
}

int rs_players_of_def(uint64_t def) {
  int n = RS_PLAYERS_GAME;
  if (!g_mem) return n;
  while (n < RS_PLAYERS_MAX && find(def, part_name(n))) n++;
  return n;
}

// Ours were picked for a song when the second player's arrangement is one of the page they were picked on, or of a
// song of Nonstop Play's (nonstop_take), whose arrangements become the page
static int page_has(const char *id) {
  for (int i = 0; *id && i < g_page_n; i++)
    if (!strcmp(g_page[i], id)) return 1;
  return 0;
}
static int nonstop_take(const char *second);
static int g_page_old;  // Nonstop Play has asked for a song's arrangements since the page was there
static int on_page_id(const char *id) {
  if (!g_page_old) return page_has(id) || nonstop_take(id);
  return nonstop_take(id) || page_has(id);  // picked again each time: a path or who plays may have changed since
}
const char *rs_players_arrangement(int player, const char *second) {
  const int i = player - RS_PLAYERS_GAME;
  return i >= 0 && i < RS_PLAYERS_MORE && on_page_id(second) && *g_song[i] ? g_song[i] : NULL;
}
int rs_players_on_page(int player) {
  const int i = player - RS_PLAYERS_GAME;
  for (int at = 0; i >= 0 && i < RS_PLAYERS_MORE && *g_song[i] && at < g_page_n; at++)
    if (!strcmp(g_page[at], g_song[i])) return at;
  return -1;
}
int rs_players_pick(int player, int at) {
  const int i = player - RS_PLAYERS_GAME;
  if (i < 0 || i >= RS_PLAYERS_MORE || at < 0 || at >= g_page_n || !*g_page[at]) return 0;
  memcpy(g_song[i], g_page[at], ID);
  rs_players_choice_keep(player, g_page, g_page_n, at);
  return 1;
}
static int on_page(uint64_t song) {
  char id[ID];
  rs_mods_text_begin(g_mem + READ);
  OV_GUEST(json_get_text, U64(g_mem + READ), song, U64(text_at(NAME, "PersistentID")));
  rs_mods_text_end(g_mem + READ, id, sizeof id);
  return on_page_id(id);
}

// The split game's definition has been made: ours get their parts of it, "Player3" and "Player4"
static struct {
  uint64_t out;
  int song;
} g_def;

static int before_split_def(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_def.out = RS_G_ARG(a);
  (void)OV_U64(a);
  const char *name = OV_PTR(a, const char);
  g_def.song = name && !strcmp(name, "GameSplitLAS");
  return 0;
}

static void after_split_def(rc_ctx *c, void *user) {
  (void)c; (void)user;
  const int n = rs_players_playing();
  if (!g_def.song || n <= RS_PLAYERS_GAME || !rs_players_scene() || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return;
  uint64_t def = rs_g_ptr(RC_HOST(g_def.out)), second = find(def, part_name(1));
  if (!second) return;
  const uint64_t second_song = find(second, "Song");
  const int picked = second_song && on_page(second_song);  // before any of theirs is looked at
  for (int i = 0; i < n - RS_PLAYERS_GAME; i++) {
    const int player = i + RS_PLAYERS_GAME;
    // a copy of the second player's, whole: each part is changed on its own
    memset(g_mem, 0, NAME);
    rs_g_copy(g_mem + VALUE, second);
    uint64_t part = rs_g_ptr(g_mem + VALUE);
    if (!part) return;
    set_number(part, "GameId", rs_players_game_id(player));
    uint64_t song = find(part, "Song");
    if (song && *g_song[i] && picked) set_text(song, "PersistentID", g_song[i]);
    else *g_song[i] = 0;
    rs_g_key(g_mem + KEY, text_at(NAME, part_name(player)));
    OV_GUEST(json_object_set, def, U64(g_mem + KEY), U64(g_mem + VALUE));
    rs_g_key_free(g_mem + KEY);
    OV_VCALL(part, RC_SLOT(json_node_release));
  }
}

// --- the games ---------------------------------------------------------------------------------------------
static void game_release(uint64_t game) {
  if (game && __atomic_sub_fetch(&AT(int32_t, game, RC_OFF(game_refs)), 1, __ATOMIC_ACQ_REL) == 0)
    OV_VCALL(game, RC_SLOT(game_destroy));
}

static void part_drop(int i) {
  if (!g_part[i].game) return;
  mine_on(i);
  game_release(g_part[i].game);
  g_part[i].game = 0;
}

static void song_end(void) {
  if (!g_split) return;
  rs_players_view_song(0);
  rs_players_tones_end();
  for (int i = RS_PLAYERS_MORE - 1; i >= 0; i--) part_drop(i);
  part_on(0);
  g_split = 0;
  g_players = g_game_loaded = g_counted = 0;
  g_first = g_held = 0;
}

// What the game has one function for each on the Mac and in place in Learn & Play
static void game_begin(uint64_t game, uint64_t leader) {  // it goes by the leader's time, in the split game
  if (RS_G64()) {
    OV_GUEST(song_game_follow, game, leader);
    OV_GUEST(song_game_split, game, g_split);
    return;
  }
  AT(uint8_t, game, RC_OFF(song_game_follows)) = 1;
  rs_g_set_ptr(&AT(uint8_t, game, RC_OFF(song_game_leader)), leader);
  rs_g_set_ptr(&AT(uint8_t, game, RC_OFF(song_game_split_at)), g_split);
}

static void game_listen(uint64_t game, int input) {  // it can start, and plays on that input
  if (RS_G64()) {
    OV_GUEST(song_game_ready, game);
    OV_GUEST(song_game_input, game, (uint64_t)input);
    return;
  }
  uint64_t start = rs_g_ptr(&AT(uint8_t, game, RC_OFF(song_game_start)));
  if (start) AT(uint8_t, start, 1) = 1;
  AT(int32_t, game, RC_OFF(song_game_input_at)) = input;
}

static void game_go(uint64_t game, uint16_t moment) {  // on from the moment all wait at
  if (RS_G64()) {
    OV_GUEST(song_game_go, game, moment);
    return;
  }
  uint16_t *at = &AT(uint16_t, game, RC_OFF(song_game_moment)), *waits = &AT(uint16_t, game, RC_OFF(song_game_waits));
  if (*at != moment) {
    if (*at) OV_GUEST(song_game_finish, game, *at);
    *at = moment;
    OV_GUEST(song_game_begin, game, moment);
  }
  if (*waits == moment) *waits = 0;
}

// A definition is handed on by its place on the Mac; in Learn & Play itself, with a reference the callee gives back
static int game_start(uint64_t game, uint64_t part) {
  OV_VCALL(part, RC_SLOT(json_node_add_ref));
  if (!RS_G64()) return (uint32_t)OV_VCALL(game, RC_SLOT(game_init), part) != 0;
  rs_g_set_ptr(g_mem + VALUE, part);
  const int good = (uint32_t)OV_VCALL(game, RC_SLOT(game_init), U64(g_mem + VALUE)) != 0;
  OV_VCALL(part, RC_SLOT(json_node_release));
  return good;
}

static uint64_t g_init_self, g_init_def;  // the definition itself, with a reference while the split game has it
static int before_split_init(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_init_self = RS_G_ARG(a);
  g_init_def = RS_G_ARG(a);
  if (RS_G64()) g_init_def = g_init_def ? rs_g_ptr(RC_HOST(g_init_def)) : 0;
  if (g_init_def) OV_VCALL(g_init_def, RC_SLOT(json_node_add_ref));
  song_end();
  // what the game's two put on the screen as they are made is already for that many
  const int n = g_mem ? rs_players_of_def(g_init_def) : 0;
  if (n > RS_PLAYERS_GAME) rs_players_view_song(n);
  return 0;
}

// The split game has made its two and given each its part: ours, the same way
static void make_ours(uint64_t def) {
  const uint64_t leader = rs_g_ptr(&AT(uint8_t, g_init_self, RC_OFF(split_game_first)));
  const int n = rs_players_of_def(def) - RS_PLAYERS_GAME;
  rs_players_results_song(n + RS_PLAYERS_GAME);
  rs_players_nonstop_song(n + RS_PLAYERS_GAME);
  if (!n || !leader) {
    rs_players_view_song(0);
    return;
  }
  g_split = g_init_self;
  g_players = n + RS_PLAYERS_GAME;
  for (int i = 0; i < n; i++) {
    mine_on(i);
    uint64_t game = OV_VCALL(g_split, RC_SLOT(split_game_make), (uint64_t)rs_players_game_id(i + RS_PLAYERS_GAME));
    g_part[i].game = game;
    g_part[i].loaded = g_part[i].left = 0;
    g_part[i].ready = 0;
    if (!game) continue;
    __atomic_add_fetch(&AT(int32_t, game, RC_OFF(game_refs)), 1, __ATOMIC_ACQ_REL);
    game_begin(game, leader);
  }
  int made = 0;
  for (int i = 0; i < n; i++) {
    uint64_t game = g_part[i].game, part = find(def, part_name(i + RS_PLAYERS_GAME));
    if (!game || !part) {
      part_drop(i);
      continue;
    }
    mine_on(i);
    if (!game_start(game, part)) {  // the others play without
      part_drop(i);
      continue;
    }
    made++;
    game_listen(game, rs_players_input(i + RS_PLAYERS_GAME));
  }
  part_on(0);
  rs_mods_logf("players: a song for %d, %d of %d parts made", g_players, made, n);
  for (int i = 0; i < n; i++)
    rs_mods_logf("player %d arrangement: %s", i + RS_PLAYERS_GAME + 1, *g_song[i] ? g_song[i] : "Player 2's");
}

static void after_split_init(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (g_mem) make_ours(g_init_def);
  if (g_init_def) OV_VCALL(g_init_def, RC_SLOT(json_node_release));
  g_init_def = 0;
}

#define SELF(c, a) OV_ARGS(a, c); uint64_t self_ = RS_G_ARG(a); if (!g_split || self_ != g_split) return 0
#define RESULT(c) ((c)->r[0])
static uint64_t split_game(int second) {  // the split game's own two
  return rs_g_ptr(&AT(uint8_t, g_split, second ? RC_OFF(split_game_second) : RC_OFF(split_game_first)));
}

// Where a highway is in its picture: numbers the split game gives its two each time it loads them, for the upper
// and the lower half. Ours have the second's.
static void load_places(int i) {
  const uint64_t second = split_game(1);
  const uint8_t *from = (const uint8_t *)RC_HOST(second) + RC_OFF(song_game_places);
  memcpy((uint8_t *)RC_HOST(g_part[i].game) + RC_OFF(song_game_places), from, (size_t)RC_OFF(song_game_places_size));
}

// Loading is called until it is done. The split game's two first, then ours; the game goes on when all are.
static int before_split_load(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  if (!g_game_loaded) return 0;
  int done = 1;
  for (int i = 0; i < parts(); i++) {
    if (!g_part[i].game || g_part[i].loaded) continue;
    mine_on(i);
    load_places(i);
    g_part[i].loaded = (int)OV_VCALL(g_part[i].game, RC_SLOT(game_load)) == DONE;
    done &= g_part[i].loaded;
  }
  part_on(0);
  ov_ret_u64(c, done ? DONE : 1);
  return 1;
}

static void after_split_load(rc_ctx *c, void *user) {
  (void)user;
  if (!parts() || g_game_loaded || (uint32_t)RESULT(c) != DONE) return;
  g_game_loaded = 1;
  RESULT(c) = 1;
}

// A frame. Each game stops at a few moments of a song until the others are there: the split game compares its two's
// and lets both go on. With one of ours behind, the second's is put away while it looks.
static int before_split_update(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  uint16_t first = AT(uint16_t, g_split, RC_OFF(split_ready_first));
  uint16_t *second = &AT(uint16_t, g_split, RC_OFF(split_ready_second));
  if (g_first && !first)  // the song starts over
    for (int i = 0; i < parts(); i++) g_part[i].ready = 0;
  g_first = first;
  g_held = 0;
  for (int i = 0; i < parts(); i++)
    if (g_part[i].game && first && first == *second && g_part[i].ready != first) {
      g_held = *second;
      *second = 0;
      break;
    }
  return 0;
}

static void after_split_update(rc_ctx *c, void *user) {
  (void)user;
  if (!parts()) return;
  uint16_t first = AT(uint16_t, g_split, RC_OFF(split_ready_first));
  uint16_t *second = &AT(uint16_t, g_split, RC_OFF(split_ready_second));
  if (g_held && !*second && first == g_held) *second = g_held;  // not when the song was started over meanwhile
  const int all = first && first == *second && !g_held;
  uint64_t result = RESULT(c);
  for (int i = 0; i < parts(); i++) {
    if (!g_part[i].game) continue;
    mine_on(i);
    int r = (int)OV_VCALL(g_part[i].game, RC_SLOT(game_update));
    if (r != DONE && (uint32_t)result == DONE) result = (uint32_t)r;
  }
  for (int i = 0; i < parts(); i++) {
    if (!g_part[i].game) continue;
    if (all && g_part[i].ready == first) {
      mine_on(i);
      game_go(g_part[i].game, first);
    }
    AT(int32_t, g_part[i].game, RC_OFF(song_game_frames))++;
  }
  part_on(0);
  g_held = 0;
  RESULT(c) = result;
}

static int before_split_ready(rc_ctx *c, void *user) {  // (split, game, moment); of one game alone in Learn & Play
  (void)user;
  OV_ARGS(a, c);
  if (!g_split || (RS_G64() && RS_G_ARG(a) != g_split)) return 0;
  uint64_t game = RS_G_ARG(a);
  uint16_t moment = (uint16_t)OV_U32(a);
  for (int i = 0; i < parts(); i++)
    if (game && g_part[i].game == game) g_part[i].ready = moment;
  return 0;
}

// What a player's game has counted, for the log
static void log_notes(int player, uint64_t game) {
  if (!RC_ADDR(note_stats_type)) return;
  uint64_t all = game ? AT(uint64_t, game, RC_OFF(game_components)) : 0;
  if (!all) return;
  const uint64_t *list = &AT(uint64_t, all, RC_OFF(components_list));
  for (uint64_t e = list[0]; e && e < list[1]; e += (uint64_t)RC_OFF(component_entry_size)) {
    uint64_t k = AT(uint64_t, e, RC_OFF(component_entry_component));
    if (!k || AT(uint32_t, k, RC_OFF(component_type)) != *(uint32_t *)(uintptr_t)RC_GA(note_stats_type)) continue;
    rs_mods_logf("player %d notes: %d hit, %d missed", player + 1, AT(int32_t, k, RC_OFF(note_stats_hits)),
                 AT(int32_t, k, RC_OFF(note_stats_misses)));
    return;
  }
}

// Leaving is called until it is done: ours first, then the split game's two, whose end is the song's
static int before_split_end(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  if (!g_counted) {
    log_notes(0, split_game(0));
    log_notes(1, split_game(1));
    for (int i = 0; i < parts(); i++) log_notes(i + RS_PLAYERS_GAME, g_part[i].game);
  }
  g_counted = 1;
  int done = 1;
  for (int i = 0; i < parts(); i++) {
    if (!g_part[i].game || g_part[i].left) continue;
    mine_on(i);
    g_part[i].left = (int)OV_VCALL(g_part[i].game, RC_SLOT(game_end)) == DONE;
    done &= g_part[i].left;
  }
  part_on(0);
  if (done) return 0;
  ov_ret_u64(c, 1);
  return 1;
}

// The rest of its methods pass a call on to both games, and put the two answers together: ours are asked before
// A question can lead to another before it is answered, so what ours said is kept for each
#define NESTED 8
static struct {
  int yes, no;  // how many of ours said which
  int any;      // the question is whether any can, not whether all do
} g_asked[NESTED];
static int g_ask;  // how many are asked now

#define EACH(i) for (int i = 0; i < parts(); i++) if (g_part[i].game)
#define ASKED g_asked[(g_ask - 1) % NESTED]
static void answered(uint64_t r) { (r & 0xff) ? ASKED.yes++ : ASKED.no++; }
static void ask_begin(void) {
  g_ask++;
  ASKED.yes = ASKED.no = ASKED.any = 0;
}

static int before_split_input(rc_ctx *c, void *user) {
  (void)user;
  ask_begin();
  SELF(c, a);
  uint64_t v = OV_U64(a);
  EACH(i) answered(OV_VCALL(g_part[i].game, RC_SLOT(game_input), v));
  return 0;
}

static int before_split_pause(rc_ctx *c, void *user) {
  (void)user;
  ask_begin();
  SELF(c, a);
  uint64_t on = OV_U64(a), how = OV_U64(a);
  EACH(i) {
    mine_on(i);
    answered((uint32_t)OV_VCALL(g_part[i].game, RC_SLOT(game_pause), on, how) != 0);
  }
  part_on(0);
  return 0;
}

static int before_split_can(rc_ctx *c, void *user) {
  (void)user;
  ask_begin();
  SELF(c, a);
  uint32_t what = OV_U32(a);
  // three questions, the first asked for wins; the third is any's
  static const uint32_t QUESTION[] = {1, 8, 16};
  for (int q = 0; q < 3; q++)
    if (what & QUESTION[q]) {
      ASKED.any = q == 2;
      EACH(i) answered(OV_VCALL(g_part[i].game, RC_SLOT(game_can), QUESTION[q]));
      break;
    }
  return 0;
}

static int before_split_idle(rc_ctx *c, void *user) {
  (void)user;
  ask_begin();
  SELF(c, a);
  EACH(i) answered(OV_GUEST(song_game_idle, g_part[i].game));
  return 0;
}

static void after_any(rc_ctx *c, void *user) {
  (void)user;
  if (ASKED.yes) RESULT(c) = 1;
  g_ask--;
}
static void after_all(rc_ctx *c, void *user) {
  (void)user;
  if (ASKED.no) RESULT(c) = 0;
  g_ask--;
}
static void after_split_can(rc_ctx *c, void *user) { (ASKED.any ? after_any : after_all)(c, user); }

static int before_split_message(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  uint64_t at = RS_G_ARG(a), message = at ? rs_g_ptr(RC_HOST(at)) : 0;
  if (!message) return 0;
  EACH(i) {
    rs_g_set_ptr(&AT(uint8_t, message, RC_OFF(message_next)), rs_g_ptr(&AT(uint8_t, message, RC_OFF(message_first))));
    OV_VCALL(g_part[i].game, RC_SLOT(game_message), at);
  }
  return 0;
}

static int before_split_by_id(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  uint64_t v = OV_U64(a);
  uint32_t id = OV_U32(a) & 0xffff;
  EACH(i)
    if (AT(uint16_t, g_part[i].game, RC_OFF(song_game_id)) == id) {
      ov_ret_u64(c, OV_VCALL(g_part[i].game, RC_SLOT(game_by_id), v, (uint64_t)id));
      return 1;
    }
  return 0;
}

// The split game sets its own number before each of its two in these, and none after. Ours is taken off again all
// the same: while one of ours is at work, what the missions are told is nobody's (before_mission_event), and the
// game's two come next.
static int before_split_restart(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  EACH(i) {
    mine_on(i);
    g_part[i].ready = 0;
    OV_VCALL(g_part[i].game, RC_SLOT(song_game_restart));
  }
  part_on(0);
  return 0;
}

static int before_split_leave(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  EACH(i) {
    mine_on(i);
    OV_VCALL(g_part[i].game, RC_SLOT(song_game_leave));
  }
  part_on(0);
  return 0;
}

static int before_split_refresh(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  EACH(i) OV_GUEST(song_game_refresh, g_part[i].game);
  return 0;
}

static int before_split_destroy(rc_ctx *c, void *user) {
  (void)user;
  SELF(c, a);
  song_end();
  return 0;
}

// --- whose -------------------------------------------------------------------------------------------------
static int before_player_of_part(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  int player = rs_players_of_game_id((int)OV_U32(a));
  if (player < 0) return 0;
  ov_ret_u64(c, (uint64_t)player);
  return 1;
}

static int before_input_of_player(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  int input = rs_players_input((int)OV_U32(a));
  if (input < 0) return 0;
  ov_ret_u64(c, (uint64_t)input);
  return 1;
}

static int before_player_of_input(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  int input = (int)OV_U32(a);
  for (int player = RS_PLAYERS_GAME; player < RS_PLAYERS_MAX; player++)
    if (input == rs_players_input(player)) {
      ov_ret_u64(c, (uint64_t)player);
      return 1;
    }
  return 0;
}

// The session's switches of the adaptive difficulty are two named ones each: ours have their own here. The one the
// song page sets (DD_Active) is Player 1's for them.
static uint8_t g_level[2][RS_PLAYERS_MORE] = {{1, 1}, {1, 1}};
static int level(rc_ctx *c, int which, int set) {
  OV_ARGS(a, c);
  (void)OV_U64(a);
  int i = (int)OV_U32(a) - RS_PLAYERS_GAME;
  if (i < 0 || i >= RS_PLAYERS_MORE) return 0;
  if (set) g_level[which][i] = (uint8_t)OV_U32(a) != 0;
  ov_ret_u64(c, g_level[which][i]);
  return 1;
}
static int before_up(rc_ctx *c, void *u) { (void)u; return level(c, 0, 0); }
static int before_up_set(rc_ctx *c, void *u) { (void)u; return level(c, 0, 1); }
static int before_down(rc_ctx *c, void *u) { (void)u; return level(c, 1, 0); }
static int before_down_set(rc_ctx *c, void *u) { (void)u; return level(c, 1, 1); }
static int before_level_active(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  if (OV_U32(a) >= RS_PLAYERS_GAME) rc_mod_set_arg(c, 1, 0);
  return 0;
}

// What the session keeps of the song a player played last ("LastSong", "LastSong_Player2"), which their part of a
// song writes to: ours have their own here, a copy of the second's to begin with
static uint64_t g_last[RS_PLAYERS_MORE];
static uint64_t last_song(uint64_t session, uint32_t player) {
  const uint32_t i = player - RS_PLAYERS_GAME;
  if (i >= RS_PLAYERS_MORE || !g_mem) return 0;
  if (!g_last[i]) {
    memset(g_mem + LAST, 0, 16);
    OV_GUEST(session_last_song, U64(g_mem + LAST), session, 1);
    uint64_t second = rs_g_ptr(g_mem + LAST);
    if (!second) return 0;
    rs_g_copy(g_mem + LAST + 8, second);
    OV_VCALL(second, RC_SLOT(json_node_release));
    g_last[i] = rs_g_ptr(g_mem + LAST + 8);
  }
  return g_last[i];
}
static int before_last_song(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t out = RS_G_ARG(a), session = RS_G_ARG(a), last = last_song(session, OV_U32(a));
  if (!last) return 0;
  OV_VCALL(last, RC_SLOT(json_node_add_ref));
  rs_g_set_ptr(RC_HOST(out), last);
  ov_ret_u64(c, U64(RC_HOST(out)));
  return 1;
}
static int before_last_song_clear(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t session = RS_G_ARG(a);
  uint32_t player = OV_U32(a);
  if (player < RS_PLAYERS_GAME) return 0;
  uint64_t last = last_song(session, player);
  if (last) OV_GUEST(json_clear, last);
  ov_ret_void(c);
  return 1;  // the game has no check of its own for a player without one
}

// The missions are Player 1's, one list for whoever plays: what ours do in their games is not told to it
static int before_mission_done(rc_ctx *c, void *user) {  // (missions, player, ...)
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  if (OV_U32(a) < RS_PLAYERS_GAME) return 0;
  ov_ret_void(c);
  return 1;
}
static int before_mission_event(rc_ctx *c, void *user) {  // (missions, &event), which names no player
  (void)user;
  if (!g_at_work) return 0;
  ov_ret_void(c);
  return 1;
}

// --- the arrangement ---------------------------------------------------------------------------------------
// A song's page has a list of the song's arrangements, and asks which of them a player's path means, for the first
// of its two or both. The same question for ours says which is theirs, where none of the song's was chosen.
static int entry_id(uint64_t entry, char id[ID]) {
  // a string of the game's: long ones, as these are, have their text's place first
  uint64_t text = rs_g_ptr((uint8_t *)RC_HOST(entry) + RC_OFF(arrangement_entry_id));
  const char *s = text ? RC_HOST(text) : NULL;
  *id = 0;
  if (!s || strlen(s) >= ID) return 0;
  snprintf(id, ID, "%s", s);
  return 1;
}

static _Thread_local int g_asking;
static uint64_t g_list;
static int before_arrangement(rc_ctx *c, void *user) {
  (void)user;
  if (g_asking) return 0;
  OV_ARGS(a, c);
  (void)OV_U32(a);
  g_list = RS_G_ARG(a);
  return 0;
}
static void after_arrangement(rc_ctx *c, void *user) {
  (void)user;
  if (g_asking || !g_list || rs_players_playing() <= RS_PLAYERS_GAME) return;
  const uint64_t was = RESULT(c);
  uint64_t first = rs_g_ptr(RC_HOST(g_list)), end = rs_g_ptr((uint8_t *)RC_HOST(g_list) + rc_guest_ptr_size);
  const int64_t size = RC_OFF(rs_object_size_arrangement_entry);
  const int n = end > first ? (int)((int64_t)(end - first) / size) : 0;
  g_asking = 1;
  g_page_n = g_page_old = 0;
  for (int i = 0; i < n && g_page_n < PAGE; i++) entry_id(first + (uint64_t)(i * size), g_page[g_page_n++]);
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    *g_song[i] = 0;
    if (i + RS_PLAYERS_GAME >= rs_players_playing() || !n) continue;
    int at = rs_players_song_page() ? rs_players_choice_on(i + RS_PLAYERS_GAME, g_page, g_page_n) : -1;
    if (at < 0) at = (int)OV_GUEST(arrangement_for_player, (uint64_t)(i + RS_PLAYERS_GAME), g_list);
    if (at < 0 || at >= n) continue;
    entry_id(first + (uint64_t)(at * size), g_song[i]);
  }
  g_asking = 0;
  RESULT(c) = was;
}

// --- Nonstop Play's arrangements -----------------------------------------------------------------------------
// Nonstop Play has no song's page. For each song it makes a list of its arrangements for each of its two, of that
// player's path alone (nonstop_song_arrangements), asking arrangement_on_path of every one of the song's, by the
// name of its kind; that is kept with the arrangement. When their song comes the same question is asked for ours
// (their paths are known by then, which they may not be as the lists are made, at the start), and each gets the
// first of the song's on their path, which is what the game gives its own two when none of theirs is a favourite; a
// song with none of a player's path leaves them on Player 2's. Without this they would play Player 2's arrangement
// on a neck of their own path: a bass's four strings with a guitar's notes, those of the other two drawn off the
// neck as long lines. (The game's own records here have no route or default of an arrangement, which
// arrangement_for_player goes by on a page.)
#define NONSTOP 32  // songs kept, the latest first
#define KIND 24
static struct {
  int n;
  char id[PAGE][ID], kind[PAGE][KIND];
} g_nonstop[NONSTOP];
static int g_nonstop_next, g_nonstop_song = -1;
static _Thread_local int g_making;  // while the game makes a song's lists

// A string of the game's: its text in place when its room's end is its own (efd_str_inline), else where it points
static int game_text(uint64_t s, char *out, size_t room) {
  const uint8_t *h = RC_HOST(s);
  const uint64_t text = rs_g_ptr(h + RC_OFF(efd_str_inline)) == s + (uint64_t)RC_OFF(efd_str_size) ? s : rs_g_ptr(h);
  const uint64_t end = rs_g_ptr(h + RC_OFF(efd_str_size));
  if (!text || end < text || end - text >= room) return 0;
  memcpy(out, RC_HOST(text), (size_t)(end - text));
  out[end - text] = 0;
  return 1;
}

static int before_nonstop_song(rc_ctx *c, void *user) {
  (void)c; (void)user;
  g_page_old = 1;
  g_nonstop[g_nonstop_next].n = 0;
  g_making = 1;
  return 0;
}
static void after_nonstop_song(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (g_making && g_nonstop[g_nonstop_next].n) g_nonstop_next = (g_nonstop_next + 1) % NONSTOP;
  g_making = 0;
}
static int before_on_path(rc_ctx *c, void *user) {  // (player, &name): the name is that of an arrangement's kind
  (void)user;
  const int at = g_nonstop[g_nonstop_next].n;
  if (!g_making || at >= PAGE) return 0;
  OV_ARGS(a, c);
  (void)OV_U32(a);
  const uint64_t name = RS_G_ARG(a);
  char id[ID], kind[KIND];
  if (!name || !entry_id(name - (uint64_t)RC_OFF(arrangement_entry_path_name), id) || !*id ||
      !game_text(name, kind, sizeof kind))
    return 0;
  for (int i = 0; i < at; i++)  // each is asked of for each of the two, and twice
    if (!strcmp(g_nonstop[g_nonstop_next].id[i], id)) return 0;
  memcpy(g_nonstop[g_nonstop_next].id[at], id, ID);
  memcpy(g_nonstop[g_nonstop_next].kind[at], kind, KIND);
  g_nonstop[g_nonstop_next].n = at + 1;
  return 0;
}

static int nonstop_take(const char *second) {
  int song = -1;
  for (int k = 1; *second && song < 0 && k <= NONSTOP; k++) {
    const int t = (g_nonstop_next + NONSTOP - k) % NONSTOP;
    for (int i = 0; i < g_nonstop[t].n && song < 0; i++)
      if (!strcmp(g_nonstop[t].id[i], second)) song = t;
  }
  if (song < 0 || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return 0;
  memcpy(g_page, g_nonstop[song].id, sizeof g_page);
  g_page_n = g_nonstop[song].n;
  char was[RS_PLAYERS_MORE][ID];
  memcpy(was, g_song, sizeof was);
  for (int i = 0; i < RS_PLAYERS_MORE; i++) *g_song[i] = 0;
  for (int at = 0; at < g_page_n; at++) {
    rs_g_string_over(g_mem + STRING, text_at(NAME, g_nonstop[song].kind[at]), ID);
    for (int i = 0; i < RS_PLAYERS_MORE; i++)
      if (!*g_song[i] && i + RS_PLAYERS_GAME < rs_players_playing() &&
          (OV_GUEST(arrangement_on_path, (uint64_t)(i + RS_PLAYERS_GAME), U64(g_mem + STRING)) & 0xff))
        memcpy(g_song[i], g_page[at], ID);
  }
  if (song != g_nonstop_song || memcmp(was, g_song, sizeof was))
    rs_mods_logf("players: Nonstop Play's song, %d arrangements; player 3's %s, player 4's %s", g_page_n,
                 *g_song[0] ? g_song[0] : "none of the path", *g_song[1] ? g_song[1] : "none of the path");
  g_nonstop_song = song;
  return 1;
}

// Learn & Play has the small tables in place wherever they are asked, and the edit group four_players has them know
// ours; its question whether the song's difficulty follows the player is for Player 1 alone; and it clears a last
// song by asking for it first
static int whose_start(void) {
  if (!RS_G64()) return !rc_edit_is_on("four_players");
  return rc_hook_add_name("player_of_part", before_player_of_part, NULL, NULL) ||
         rc_hook_add_name("player_of_input", before_player_of_input, NULL, NULL) ||
         rc_hook_add_name("input_of_player", before_input_of_player, NULL, NULL) ||
         rc_hook_add_name("session_level_active", before_level_active, NULL, NULL);
}

void rs_players_song_start(void) {
  if (!rs_players_view_start() || !rs_players_tones_start() || !rs_players_guitars_start() ||
      !rs_players_scene_start()) {
    rs_players_arrangement_start(0);
    return;
  }
  if (rc_hook_add_name("split_game_def", before_split_def, after_split_def, NULL) ||
      rc_hook_add_name("split_game_init", before_split_init, after_split_init, NULL) ||
      rc_hook_add_name("split_game_load", before_split_load, after_split_load, NULL) ||
      rc_hook_add_name("split_game_update", before_split_update, after_split_update, NULL) ||
      rc_hook_add_name(RS_G64() ? "split_game_ready" : "split_game_ready_one", before_split_ready, NULL, NULL) ||
      rc_hook_add_name("split_game_end", before_split_end, NULL, NULL) ||
      rc_hook_add_name("split_game_input", before_split_input, after_any, NULL) ||
      rc_hook_add_name("split_game_pause", before_split_pause, after_all, NULL) ||
      rc_hook_add_name("split_game_can", before_split_can, after_split_can, NULL) ||
      rc_hook_add_name("split_game_idle", before_split_idle, after_all, NULL) ||
      rc_hook_add_name("split_game_message", before_split_message, NULL, NULL) ||
      rc_hook_add_name("split_game_by_id", before_split_by_id, NULL, NULL) ||
      rc_hook_add_name("split_game_restart", before_split_restart, NULL, NULL) ||
      rc_hook_add_name("split_game_leave", before_split_leave, NULL, NULL) ||
      rc_hook_add_name("split_game_refresh", before_split_refresh, NULL, NULL) ||
      rc_hook_add_name("split_game_destroy", before_split_destroy, NULL, NULL) ||
      whose_start() ||
      rc_hook_add_name("session_level_up", before_up, NULL, NULL) ||
      rc_hook_add_name("session_level_up_set", before_up_set, NULL, NULL) ||
      rc_hook_add_name("session_level_down", before_down, NULL, NULL) ||
      rc_hook_add_name("session_level_down_set", before_down_set, NULL, NULL) ||
      rc_hook_add_name("mission_done", before_mission_done, NULL, NULL) ||
      rc_hook_add_name("mission_event", before_mission_event, NULL, NULL) ||
      rc_hook_add_name("session_last_song", before_last_song, NULL, NULL) ||
      (RS_G64() && rc_hook_add_name("session_last_song_clear", before_last_song_clear, NULL, NULL)) ||
      rc_hook_add_name("arrangement_for_player", before_arrangement, after_arrangement, NULL) ||
      rc_hook_add_name("nonstop_song_arrangements", before_nonstop_song, after_nonstop_song, NULL) ||
      rc_hook_add_name("arrangement_on_path", before_on_path, NULL, NULL)) {
    rs_mods_logf("players: no song for players 3 and 4 (a hook point is missing)");
    rs_players_arrangement_start(0);
    return;
  }
  rs_players_arrangement_start(1);
  rs_players_tuner_start();
  rs_players_results_start();
  rs_players_nonstop_start();
  rs_players_pause_start();
  rs_players_names_start();
}
