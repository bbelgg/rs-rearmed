// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): which arrangement they play. Written as a mod
// is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. A song's page in multiplayer has a button for each player, "songOptions1P" and
// "songOptions2P", which open one list of the song's arrangements. Whose list it is the session says, as a number
// that a press of a button sets, 0 or 1; the list begins at that player's place in the song's arrangements and
// writes the one chosen there, both in the session too, and the page is then made again.
//
// What is added. The overlay (cache_overlay.py's edit_players_arrangements) gives the page two more buttons, after
// Player 2's and made from it. The movie has a place and a look only for the buttons it knows by name, so these have
// two names it knows and the game has no button for. A press of one goes on as a press of Player 2's, with Player 2's
// place in the list put away and the place of the player's arrangement there instead. When the page is made again what
// is there is the player's, and Player 2's is put back. A list that was left without a choice has it unchanged.
//
// What is chosen is kept for the run, by the arrangement's identity, so each song has its own; and where the song's
// page asks which arrangement is a player's, it is the one chosen, when the song has it, and else the one of the
// profile's path (players_song.c). Nonstop Play asks on its own page, and goes by the path.
//
// The button's words are the game's for Player 2 with the player's number, and the arrangement's name, which the
// buttons of players 1 and 2 get too.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

#define ID RS_PLAYERS_ID
#define PLACE_P1 "LAS_ArrangementIdx"    // the session's: Player 1's place in the song's arrangements
#define PLACE_P2 "LAS_ArrangementIdxP2"  // and Player 2's
#define SONG "LAS_SongKey"               // and the song the page is of
#define BUTTON_P1 "songOptions1P"
#define BUTTON_P2 "songOptions2P"
// the buttons, as cache_overlay.py's PLAYERS_CHOICES
static const char *const BUTTON[RS_PLAYERS_MORE] = {
    "techniquesMP",
    "guitarcadeMP",
};

// --- what is kept ------------------------------------------------------------------------------------------
#define KEPT 64  // songs, for each; the oldest goes
static char g_kept[RS_PLAYERS_MORE][KEPT][ID];
static int g_kept_n[RS_PLAYERS_MORE];  // how many were ever put there

int rs_players_choice_on(int player, const char (*page)[ID], int n) {
  const int i = player - RS_PLAYERS_GAME;
  if (i < 0 || i >= RS_PLAYERS_MORE) return -1;
  for (int k = 0; k < KEPT; k++)
    for (int at = 0; *g_kept[i][k] && at < n; at++)
      if (!strcmp(g_kept[i][k], page[at])) return at;
  return -1;
}

void rs_players_choice_keep(int player, const char (*page)[ID], int n, int at) {
  const int i = player - RS_PLAYERS_GAME;
  if (i < 0 || i >= RS_PLAYERS_MORE || at < 0 || at >= n || !*page[at]) return;
  char *to = NULL;
  for (int k = 0; k < KEPT && !to; k++)  // over the one this song has
    for (int other = 0; *g_kept[i][k] && other < n; other++)
      if (!strcmp(g_kept[i][k], page[other])) to = g_kept[i][k];
  if (!to) to = g_kept[i][g_kept_n[i]++ % KEPT];
  memcpy(to, page[at], ID);
}

void rs_players_choice_label(char *out, size_t room, const char *second, int player, const char *name) {
  snprintf(out, room, "%s", second);
  char *number = strrchr(out, '0' + RS_PLAYERS_GAME);
  if (number) *number = (char)('1' + player);
  if (!*name) return;
  const size_t n = strlen(out);
  snprintf(out + n, room - n, ": %s", name);
}

// A button's words after its first part are dim, as the game draws "PLAYER 2", which with a name after them reads as
// a button that can't be pressed: the first part is all of it. In characters, as the movie counts them.
static double whole(const char *label) {
  int n = 0;
  for (const unsigned char *c = (const unsigned char *)label; *c; c++) n += (*c & 0xc0) != 0x80;
  return n;
}

// --- the game's --------------------------------------------------------------------------------------------
#define U64(p) ((uint64_t)(uintptr_t)(p))
#define TEXT 256
enum { OUT = 0, KEY = 16, NUMBER = 32, NAME = 48, WORDS = 80, STRING = WORDS + TEXT, SIZE = STRING + RS_MODS_TEXT };
static uint8_t *t_mem;  // room in the game's memory for what its calls read and write here
static int mem(void) { return t_mem || (t_mem = rc_guest_alloc(SIZE)); }

static uint64_t get_ptr(const void *at) {
  uint64_t g = 0;
  memcpy(&g, at, (size_t)rc_guest_ptr_size);
  return g;
}

static uint64_t name_of(const char *name) {
  snprintf((char *)t_mem + NAME, WORDS - NAME, "%s", name);
  return U64(t_mem + NAME);
}

static uint64_t find(uint64_t object, const char *name) {
  return object ? OV_GUEST(json_find, object, name_of(name)) : 0;
}

static int get_number(uint64_t object, const char *name, double *v) {
  if (!object || !(uint8_t)OV_GUEST(json_get_number, U64(t_mem + NUMBER), object, name_of(name))) return 0;
  memcpy(v, t_mem + NUMBER, sizeof *v);
  return 1;
}

static int get_text(uint64_t object, const char *name, char *text, size_t room) {
  *text = 0;
  if (!object) return 0;
  rs_mods_text_begin(t_mem + STRING);
  OV_GUEST(json_get_text, U64(t_mem + STRING), object, name_of(name));
  rs_mods_text_end(t_mem + STRING, text, room);
  return *text != 0;
}

static void key_begin(const char *name) {
  memset(t_mem, 0, NUMBER);
  OV_GUEST(json_key_make, U64(t_mem + KEY), name_of(name));
}

static void key_end(void) {
  const uint64_t set = get_ptr(t_mem + OUT);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  OV_GUEST(json_key_free, U64(t_mem + KEY));
}

static void set_number(uint64_t object, const char *name, double v) {
  uint64_t d;
  memcpy(&d, &v, sizeof d);
  key_begin(name);
  const uint64_t ints[] = {U64(t_mem + OUT), object, U64(t_mem + KEY)};
  rc_call_guest(RC_GA(json_set_number), ints, 3, &d, 1, NULL);
  key_end();
}

static void set_text(uint64_t object, const char *name, const char *text) {
  key_begin(name);
  snprintf((char *)t_mem + WORDS, TEXT, "%s", text);
  OV_GUEST(json_set_text, U64(t_mem + OUT), object, U64(t_mem + KEY), U64(t_mem + WORDS));
  key_end();
}

static void set_bool(uint64_t object, const char *name, int v) {
  key_begin(name);
  OV_GUEST(json_set_bool, U64(t_mem + OUT), object, U64(t_mem + KEY), (uint64_t)v);
  key_end();
}

// The session's document, 0 before there is one
static uint64_t session(void) {
  const uint64_t context = get_ptr((const void *)(uintptr_t)RC_GA(tone_context));
  const uint64_t s = context ? AT(uint64_t, context, RC_OFF(context_session)) : 0;
  return s ? AT(uint64_t, s, RC_OFF(session_document)) : 0;
}

// --- the page ----------------------------------------------------------------------------------------------
static struct {
  int player;       // whose list is open, 0: nobody's of ours
  int was;          // their place in the list as it was opened
  double second;    // Player 2's, put away
  char song[TEXT];  // the song
} g_open;
static int g_page = -1;                  // the mid point's value
static int g_on;                         // the rest is in place
static _Thread_local int g_asking;       // the song's page asks whose arrangement is which

int rs_players_song_page(void) { return g_asking; }

static int before_ask(rc_ctx *c, void *user) { (void)c; (void)user; g_asking++; return 0; }
static void after_ask(rc_ctx *c, void *user) { (void)c; (void)user; g_asking--; }

static int player_in(int player) { return g_on && rs_players_scene() && player < rs_players_playing(); }

// An arrangement's name on the page's list, with its place among those of one name, as the game's list has it
static void record_name(uint64_t page, int at, char *text, size_t room) {
  const uint8_t *list = (const uint8_t *)RC_HOST(page) + RC_OFF(las_page_records);
  const uint64_t first = get_ptr(list), end = get_ptr(list + rc_guest_ptr_size);
  const uint64_t size = (uint64_t)RC_OFF(arr_record_size);
  const int n = end > first ? (int)((end - first) / size) : 0;
  int same = 0, place = 0;
  *text = 0;
  for (int pass = 0; at >= 0 && at < n && pass <= n; pass++) {  // its own first, then each one's
    const int i = pass ? pass - 1 : at;
    char name[TEXT];
    rs_mods_text_begin(t_mem + STRING);
    OV_GUEST(loc_text, U64(t_mem + STRING), first + (uint64_t)i * size + (uint64_t)RC_OFF(arrangement_entry_name));
    rs_mods_text_end(t_mem + STRING, name, sizeof name);
    if (!pass) snprintf(text, room, "%s", name);
    else if (!strcmp(name, text)) same++, place += i <= at;
  }
  const size_t len = strlen(text);
  if (same > 1) snprintf(text + len, room - len, " %d", place);
}

// The list one of ours had open has been left, for the page of SONG
static void closed(void) {
  const int player = g_open.player;
  g_open.player = 0;
  char song[TEXT];
  double at = -1;
  const uint64_t s = session();
  // another song has places of its own
  if (!get_text(s, SONG, song, sizeof song) || strcmp(song, g_open.song) || !get_number(s, PLACE_P2, &at)) return;
  set_number(s, PLACE_P2, g_open.second);
  if ((int)at != g_open.was && rs_players_pick(player, (int)at))
    rs_mods_logf("player %d arrangement chosen: %d of the song's", player + 1, (int)at + 1);
}

// The page has its buttons, and is about to read the song's arrangements and the places in them
static void on_page(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *page = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_page);
  if (!page || !mem()) return;
  if (g_open.player) closed();
  const uint64_t buttons = get_ptr(page + RC_OFF(menu_page_node));
  for (int i = 0; buttons && i < RS_PLAYERS_MORE; i++) {
    if (player_in(i + RS_PLAYERS_GAME)) continue;
    const uint64_t button = find(buttons, BUTTON[i]);
    if (button) OV_VCALL(buttons, RC_SLOT(json_node_remove), button);
  }
}

// (page): the words of the game's two buttons have been put together, "OTHER ARRANGEMENTS PLAYER 2": ours from them
static uint64_t g_words_page;
static int before_words(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_words_page = OV_U64(a);
  return 0;
}
static void after_words(rc_ctx *c, void *user) {
  (void)user;
  if (!g_words_page || !mem()) return;
  const uint64_t was = c->r[0];
  const uint64_t buttons = get_ptr((const uint8_t *)RC_HOST(g_words_page) + RC_OFF(menu_page_node));
  const uint64_t second = find(buttons, BUTTON_P2);
  char words[TEXT], name[TEXT], label[TEXT];
  double first_part = 0, place;
  if (get_text(second, "Label", words, sizeof words)) {
    for (int i = 0; i < RS_PLAYERS_MORE; i++) {
      const int player = i + RS_PLAYERS_GAME;
      const uint64_t button = find(buttons, BUTTON[i]);
      if (!button) continue;
      record_name(g_words_page, rs_players_on_page(player), name, sizeof name);
      rs_players_choice_label(label, sizeof label, words, player, name);
      set_text(button, "Label", label);
      if (get_number(second, "FirstPartLength", &first_part)) set_number(button, "FirstPartLength", whole(label));
    }
    static const char *const game[RS_PLAYERS_GAME][2] = {{BUTTON_P1, PLACE_P1}, {BUTTON_P2, PLACE_P2}};
    for (int player = 0; player < RS_PLAYERS_GAME; player++) {
      const uint64_t button = find(buttons, game[player][0]);
      if (!get_text(button, "Label", words, sizeof words) || !get_number(session(), game[player][1], &place)) continue;
      record_name(g_words_page, (int)place, name, sizeof name);
      rs_players_choice_label(label, sizeof label, words, player, name);
      set_text(button, "Label", label);
      if (get_number(button, "FirstPartLength", &first_part)) set_number(button, "FirstPartLength", whole(label));
    }
  }
  c->r[0] = was;
}

// (page): the page's texts are written. When the game's two are both on no input the page says what Disconnected Mode
// means for a song ("DisconnectedModeText"), in the room it has above one player's buttons: in multiplayer, with a
// button for each player, the words lie under the first of them. The game didn't come there, as its Player 2 had a
// cable in Multiplayer (players_menu.c lets a Disconnected one stay). In multiplayer the text is taken out, and the
// page's "IsInputModeDisconnected" unset, which draws its box: both as the game has them for a player with an input.
static uint64_t g_texts_page;
static int before_texts(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_texts_page = OV_U64(a);
  return 0;
}
static void after_texts(rc_ctx *c, void *user) {
  (void)user;
  if (!g_texts_page || !g_on || !rs_players_scene() || !mem()) return;
  const uint64_t was = c->r[0];
  const uint8_t *page = (const uint8_t *)RC_HOST(g_texts_page);
  const uint64_t root = get_ptr(page + RC_OFF(menu_page_root)), texts = find(root, "TextFields");
  const uint64_t text =
      find(get_ptr(page + RC_OFF(menu_page_node)), BUTTON_P2) ? find(texts, "DisconnectedModeText") : 0;
  if (text) {
    OV_VCALL(texts, RC_SLOT(json_node_remove), text);
    set_bool(root, "IsInputModeDisconnected", 0);
  }
  c->r[0] = was;
}

// (page, the pressed button's ID): what the button leads to is opened
static int before_open(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  const uint64_t id = OV_U64(a);
  if (!id || !mem()) return 0;
  const uint8_t *string = (const uint8_t *)RC_HOST(id);
  // a short text is in the string itself, whose room then ends at its end's place
  const int inside = get_ptr(string + RC_OFF(efd_str_inline)) == id + (uint64_t)RC_OFF(efd_str_size);
  const uint64_t at = inside ? id : get_ptr(string), end = get_ptr(string + RC_OFF(efd_str_size));
  int player = -1;
  for (int i = 0; i < RS_PLAYERS_MORE; i++)
    if (end - at == strlen(BUTTON[i]) && !memcmp(RC_HOST(at), BUTTON[i], end - at)) player = i + RS_PLAYERS_GAME;
  if (player < 0) return 0;
  const uint64_t s = session();
  g_open.was = rs_players_on_page(player);
  if (!player_in(player) || g_open.was < 0 || !get_number(s, PLACE_P2, &g_open.second) ||
      !get_text(s, SONG, g_open.song, sizeof g_open.song)) {
    rs_mods_logf("player %d arrangement: the list can't be opened", player + 1);
    ov_ret_u64(c, 0);
    return 1;
  }
  set_number(s, PLACE_P2, g_open.was);
  g_open.player = player;
  snprintf((char *)t_mem + WORDS, TEXT, "%s", BUTTON_P2);
  rs_game_string_over((rs_game_string *)(void *)(t_mem + STRING), (char *)t_mem + WORDS, TEXT);
  c->r[6] = RC_GUEST(t_mem + STRING);
  return 0;
}

void rs_players_arrangement_start(int song) {
  if (!RC_ADDR(json_find) || !RC_HAS_OFF(menu_page_node) || !RC_HAS_OFF(json_node_remove_slot)) return;
  const int point = rc_mid_add_name("las_alt_root", on_page, NULL);
  if (point >= 0) g_page = rc_mid_value(point, "page");
  if (!song || g_page < 0 || !RC_ADDR(json_get_number) || !RC_ADDR(json_get_text) || !RC_ADDR(json_set_number) ||
      !RC_ADDR(json_set_text) || !RC_ADDR(json_set_bool) || !RC_ADDR(json_key_make) || !RC_ADDR(json_key_free) ||
      !RC_ADDR(loc_text) || !RC_ADDR(tone_context) || !RC_HAS_OFF(context_session) ||
      !RC_HAS_OFF(session_document) || !RC_HAS_OFF(las_page_records) || !RC_HAS_OFF(arr_record_size) ||
      !RC_HAS_OFF(arrangement_entry_name) || !RC_HAS_OFF(efd_str_inline) || !RC_HAS_OFF(efd_str_size) ||
      !RC_HAS_OFF(menu_page_root) ||
      rc_hook_add_name("song_page_arrangements", before_ask, after_ask, NULL) ||
      rc_hook_add_name("song_page_words", before_words, after_words, NULL) ||
      rc_hook_add_name("song_page_texts", before_texts, after_texts, NULL) ||
      rc_hook_add_name("song_page_open", before_open, NULL, NULL)) {
    rs_mods_logf("players: players 3 and 4 can't choose an arrangement (a name or hook point is missing)");
    return;
  }
  g_on = 1;
}
