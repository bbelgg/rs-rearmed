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
// Not here yet: the two meters at the right are Player 1's and Player 2's on every page, and MP_Main's way back is
// the first page.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"

#define NAME 256  // a profile's name, at most (players.c)

enum { OUT = 0, KEY = 8, KEYTEXT = 24, TEXT = 56, SIZE = 56 + 256 + 16 };  // the scratch block, in the game's memory
static uint8_t *g_mem;
static int g_page_value = -1;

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

static void on_options(rc_mid_frame *f, void *user) {
  (void)user;
  const uint8_t *page = (const uint8_t *)(uintptr_t)rc_mid_get(f, g_page_value);
  int more = rs_players_more();
  if (!page || !more || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return;
  uint64_t rows = get_ptr(page + RC_OFF(mp_options_buttons));
  if (!find(rows, "NameP3")) {  // the game's page: on to the next players' where the overlay has one
    uint64_t action = find(find(rows, "ready"), "OnSelect");
    if (find(action, "Players")) set_text(action, "StageId", more > 1 ? "MP_Options34" : "MP_Options3");
    return;
  }
  for (int i = 0; i < more; i++) {
    int player = RS_PLAYERS_GAME + i;
    char row[16], label[NAME + 16];
    OV_GUEST(mp_options_player_rows, RC_GUEST(page), (uint64_t)player);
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
  if (started < 0) rs_mods_logf("players: no options page for players 3 and 4 (a name or the mid point is missing)");
}
