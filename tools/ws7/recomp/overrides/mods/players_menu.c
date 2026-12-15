// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h) in the menus: the Multiplayer options. Written as a
// mod is (rc_mod.h), one source for every edition; it does something only where the switch is taken, which is the
// Mac game so far. With the switch unset no mid point is hooked and nothing here runs.
//
// What the game has for two. The screen (the stage MP_Options) is a list of rows from its definition, five a
// player: NameP1, InstrumentP1, HandP1, HeadStockP1, StringsP1 and the same with P2, then two buttons. Its movie
// draws a panel for each name row and does not scroll: two players fill the screen. The class builds the screen by
// calling one function a player (mp_options_player_rows, with 0 and with 1), which finds the rows named for the
// player's number plus one, returns at once when there are none, and fills them from the player's profile; each
// row then carries its player's number, and a change of a row goes to that player's profile by it.
//
// What is added: a page for the next players. The overlay made with the switch (cache_overlay.py's
// edit_players_options) gives the game's manifest two more stages of the same class and movie, MP_Options3 with
// the rows of P3 and MP_Options34 with those of P3 and P4, back from which is MP_Options; and a mark, "Players", in
// the action of MP_Options' CONTINUE. Here, where the class is about to fill the two players' rows:
//   - on a page that has rows of P3 the function is called for players 2 and 3 as well (as many as the switch
//     asks for), and the name row's label gets the name of the saved profile read for the player (players.c);
//   - on the first page CONTINUE's action goes to the page of this run's count, where the overlay left its mark.
//
// A row of our own, for every player on every page: OVERRIDE TO MAX, the "DDOverrideMax" of the profile's Options,
// which the game has in a song's pause menu alone. The overlay adds the row, MaxP<n>, a slider of NO and YES as
// INVERT STRINGS is; the game shows it and moves it as any slider of the page, and knows nothing more of it. So
// where the rows are filled its slider is set from the player's profile, with the game's own calls; and where the
// page hears of a slider that changed (the mid point players_options_row) one named MaxP<n> is written to that
// player's profile. Players 1 and 2's is then saved with their profile by CONTINUE, as the rest of the page.
//
// Not here yet: the two meters at the right are Player 1's and Player 2's on every page, and MP_Main's way back is
// the first page.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"

#define NAME 256  // a profile's name, at most (players.c)

#define MAX_ROW "Max"            // our row of a player: MaxP<n>
#define MAX_KEY "DDOverrideMax"  // the switch of the profile's Options it shows

// the scratch block, in the game's memory
enum { OUT = 0, KEY = 8, KEYTEXT = 24, TEXT = 56, PATH = 56 + 256 + 16, STRING = PATH + 32, SIZE = STRING + RS_MODS_TEXT };
static uint8_t *g_mem;
static int g_page_value = -1, g_row_slider = -1, g_rows;

static int mem(void) { return g_mem || (g_mem = rc_guest_alloc(SIZE)); }

static uint64_t get_ptr(const uint8_t *at) {
  uint64_t g = 0;
  memcpy(&g, at, (size_t)rc_guest_ptr_size);
  return g;
}

// An object's member, borrowed, or 0
static uint64_t find(uint64_t object, const char *name) {
  if (!object) return 0;
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", name);
  return OV_GUEST(json_find, object, (uint64_t)(uintptr_t)(g_mem + KEYTEXT));
}

static void set_text(uint64_t object, const char *name, const char *text) {
  uint8_t *out = g_mem + OUT, *key = g_mem + KEY;
  memset(g_mem, 0, KEYTEXT);
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", name);
  snprintf((char *)g_mem + TEXT, SIZE - TEXT, "%s", text);
  OV_GUEST(json_key_make, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(g_mem + KEYTEXT));
  OV_GUEST(json_set_text, (uint64_t)(uintptr_t)out, object, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)(g_mem + TEXT));
  uint64_t set = get_ptr(out);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  OV_GUEST(json_key_free, (uint64_t)(uintptr_t)key);
}

// The slider of a player's row on the page, or 0: the page's control at "Buttons.<row>P<n>.States", as the game
// looks its own up. The path is one of the game's strings, made here as a long one: the text, its end, its room's
static uint64_t slider(const uint8_t *page, const char *row, int player) {
  char *text = (char *)g_mem + TEXT;
  uint8_t *path = g_mem + PATH;
  int n = snprintf(text, SIZE - TEXT, "Buttons.%sP%d.States", row, player + 1);
  uint64_t at = RC_GUEST(text), end = at + (uint64_t)n, room = end + 1;
  memset(path, 0, 32);
  memcpy(path, &at, 8);
  memcpy(path + 16, &end, 8);
  memcpy(path + 24, &room, 8);
  return OV_GUEST(ui_find, RC_GUEST(page), RC_GUEST(path));
}

// A player's OVERRIDE TO MAX on the page, where it has the row: the profile's, set as the game sets a row of its own
static void fill_max(const uint8_t *page, int player) {
  uint64_t s = g_rows ? slider(page, MAX_ROW, player) : 0;
  if (!s) return;
  g_mem[OUT] = 0;
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", MAX_KEY);
  OV_GUEST(profile_get_bool, (uint64_t)player, RC_GUEST(g_mem + KEYTEXT), RC_GUEST(g_mem + OUT));
  float value = g_mem[OUT] ? 1.0f : 0.0f;
  uint32_t bits;
  memcpy(&bits, &value, 4);
  const uint64_t args[] = {bits, s, 0};
  rc_call_name_f("ui_slider_set", args, 3, 1u << 0);
  OV_GUEST(ui_slider_refresh, s);
}

// A slider of the page changed (and each one as it is filled): ours goes to its player's profile
static void on_row(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *s = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_row_slider);
  if (!s || !rs_players_more() || !mem()) return;
  uint64_t definition = get_ptr(s + RC_OFF(ui_control_definition));
  if (!definition) return;
  char id[RS_MODS_TEXT] = "";
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "ID");
  rs_mods_text_begin(g_mem + STRING);
  OV_GUEST(json_get_text, RC_GUEST(g_mem + STRING), definition, RC_GUEST(g_mem + KEYTEXT));
  rs_mods_text_end(g_mem + STRING, id, sizeof id);
  size_t n = strlen(MAX_ROW "P");
  if (strncmp(id, MAX_ROW "P", n) || id[n] < '1' || id[n] >= '1' + RS_PLAYERS_GAME + RS_PLAYERS_MORE || id[n + 1]) return;
  int on = RC_LD(float, s + RC_OFF(ui_slider_value)) >= 0.5f;
  snprintf((char *)g_mem + KEYTEXT, TEXT - KEYTEXT, "%s", MAX_KEY);
  OV_GUEST(profile_set_bool, (uint64_t)(id[n] - '1'), RC_GUEST(g_mem + KEYTEXT), (uint64_t)on);
}

static void on_options(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *page = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_page_value);
  int more = rs_players_more();
  if (!page || !more || !mem()) return;
  uint64_t rows = get_ptr(page + RC_OFF(mp_options_buttons));
  if (!find(rows, "NameP3")) {  // the game's page: on to the next players' where the overlay has one
    uint64_t action = find(find(rows, "ready"), "OnSelect");
    if (find(action, "Players")) set_text(action, "StageId", more > 1 ? "MP_Options34" : "MP_Options3");
    for (int player = 0; player < RS_PLAYERS_GAME; player++) fill_max(page, player);
    return;
  }
  for (int i = 0; i < more; i++) {
    int player = RS_PLAYERS_GAME + i;
    char row[16], label[NAME + 16];
    OV_GUEST(mp_options_player_rows, RC_GUEST(page), (uint64_t)player);
    fill_max(page, player);
    // the game's name of a player is beside the row's label, by a text the movie has for players 1 and 2 alone:
    // the name of the profile read for this one goes into the label
    const char *name = rs_players_profile(player);
    snprintf(row, sizeof row, "NameP%d", player + 1);
    uint64_t r = name ? find(rows, row) : 0;
    if (!r) continue;
    snprintf(label, sizeof label, "PLAYER %d - %s", player + 1, name);
    set_text(r, "Label", label);
  }
}

void rs_players_menu_start(void) {
  static int started;  // once: the hook stays, and does nothing without players
  if (started || !rs_players_more()) return;
  started = -1;
  if (RC_ADDR(mp_options_player_rows) && RC_ADDR(json_find) && RC_ADDR(json_key_make) && RC_ADDR(json_set_text) &&
      RC_ADDR(json_key_free) && RC_HAS_OFF(mp_options_buttons) && RC_HAS_OFF(json_node_release_slot)) {
    int point = rc_mid_add_name("players_options", on_options, NULL);
    if (point >= 0 && !rc_mid_is_none(point) && (g_page_value = rc_mid_value(point, "page")) >= 0) started = 1;
  }
  // our own row: without one of its names the pages are as they were, the row shown and not kept
  if (started > 0 && RC_ADDR(ui_find) && RC_ADDR(ui_slider_set) && RC_ADDR(ui_slider_refresh) && RC_ADDR(profile_get_bool) &&
      RC_ADDR(profile_set_bool) && RC_ADDR(json_get_text) && RC_HAS_OFF(ui_control_definition) && RC_HAS_OFF(ui_slider_value)) {
    int point = rc_mid_add_name("players_options_row", on_row, NULL);
    if (point >= 0 && !rc_mid_is_none(point) && (g_row_slider = rc_mid_value(point, "slider")) >= 0) g_rows = 1;
  }
  if (started > 0 && !g_rows) rs_mods_logf("players: no Override to Max on the options (a name or the mid point is missing)");
  if (started < 0) rs_mods_logf("players: no options page for players 3 and 4 (a name or the mid point is missing)");
}
