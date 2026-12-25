// The colours of each player's strings, for the mods (runtime/rc_highway.h: rc_highway_on_colours). One source for both
// editions, built as a mod is. No hook is added before a mod asks.
//
// The game has one table for everybody: two sets, the usual and the one for the colour-blind, of 28 kinds of colour for
// each of six strings, by pointer (string_colour). Everything that wants a colour asks with a player. So just before
// each question the table is filled with that player's colours, when it has another's: what is written is the colours
// the pointers lead to, as the released mods write them, and where the tables themselves are doesn't matter
// (Seven-String Guitar moves them). As a frame ends the game's own are back, for the mods that write there.
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "highway.h"
#include "rc_highway.h"
#include "rc_mid.h"
#include "rc_mod.h"
#include "rc_who.h"
#include "rs_mod_time.h"

#define PLAYERS 4
#define MAX_FN 32
#define STRINGS 6
enum { SETS = 2, KINDS = RC_COLOUR_KINDS };
typedef float table[SETS][KINDS][STRINGS][3];

static struct { rc_colours_fn fn; void *user; } g_on[MAX_FN];
static int g_non;
static table g_own, g_has[PLAYERS];     // the game's, and each player's as the mods have them
static int g_known;                     // g_own is read
static atomic_int g_dirty = 1;          // g_has is to be made again
static uint32_t g_other;                // the players whose colours aren't the game's
static int g_in = -1;                   // whose the table has now, -1 the game's

static float *at(const char *colours, int set, int kind, int string) {
  return rc_mod_ptr(colours + RC_OFF(colours_rgb) + ((set * KINDS + kind) * STRINGS + string) * rc_guest_ptr_size);
}
static const char *manager(void) { return rc_mod_ptr((const void *)(uintptr_t)RC_A(RC_ADDR(game_color_manager))); }
static void copy(const char *colours, table t, int out) {
  for (int s = 0; s < SETS; s++)
    for (int k = 0; k < KINDS; k++)
      for (int i = 0; i < STRINGS; i++) {
        float *p = at(colours, s, k, i);
        if (p && out) memcpy(p, t[s][k][i], sizeof t[s][k][i]);
        else if (p) memcpy(t[s][k][i], p, sizeof t[s][k][i]);
      }
}

static void own_back(void) {
  const char *m = g_in >= 0 ? manager() : NULL;
  if (m) copy(m, g_own, 1);
  g_in = -1;
}

static void ask(void) {
  g_dirty = 0;
  g_other = 0;
  memcpy(&g_has[0], &g_own, sizeof g_own);
  for (int p = 0; p < PLAYERS; p++) {
    for (int s = 0; s < SETS; s++) {
      rc_colours c = {.size = sizeof c, .player = p, .colour_blind = s};
      for (int k = 0; k < KINDS; k++) memcpy(c.rgb[k], g_own[s][k], sizeof g_own[s][k]);
      for (int i = 0; i < g_non; i++) {
        rc_colours_fn fn = g_on[i].fn;
        RS_MOD_CALL(fn, fn(&c, g_on[i].user));
      }
      for (int k = 0; k < KINDS; k++) memcpy(g_has[p][s][k], c.rgb[k], sizeof g_has[p][s][k]);
    }
    if (memcmp(&g_has[p], &g_own, sizeof g_own)) g_other |= 1u << p;
  }
}

// The mods that write in the table do it as a frame ends: the game's own are there then, and read once they have
static void frame_over(rc_ctx *c, void *user) { (void)c, (void)user; own_back(); }
static void frame_known(rc_ctx *c, void *user) {
  (void)c, (void)user;
  static table now;
  const char *m = manager();
  if (!m) { g_known = 0; return; }
  if (g_known) memcpy(&now, &g_own, sizeof now);
  copy(m, now, 0);
  if (!g_known || memcmp(&now, &g_own, sizeof now)) memcpy(&g_own, &now, sizeof now), g_known = g_dirty = 1;
  if (g_dirty) ask();
}

static void asked_for(int player) {
  if (!g_known || player == g_in || !rs_highway_on_thread()) return;
  if (player < 0 || player >= PLAYERS || !(g_other >> player & 1)) { own_back(); return; }
  const char *m = manager();
  if (m) copy(m, g_has[player], 1), g_in = player;
}
static int before_colour(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  asked_for(OV_I32(a));
  return 0;
}
// Learn & Play reads the table in place: mids.map's colours_player1-19 have the player before each
static int g_value[19];
static void on_place(rc_mid_frame *f, void *user) { asked_for((int)(int32_t)rc_mid_get(f, *(const int *)user)); }

static int start(void) {
  if (!RC_ADDR(game_color_manager) || !RC_HAS_OFF(colours_rgb) || rs_highway_follow() ||
      rc_hook_add_order("string_colour", before_colour, NULL, NULL, -200))
    return -1;
  if (RC_ADDR(string_colour_at)) {
    if (rc_hook_add_order("string_colour_at", before_colour, NULL, NULL, -200)) return -1;
  } else {
    for (int k = 0; k < 19; k++) {
      char name[24];
      snprintf(name, sizeof name, "colours_player%d", k + 1);
      const int point = rc_mid_add_order(name, on_place, &g_value[k], -200);
      if (point < 0 || rc_mid_is_none(point) || (g_value[k] = rc_mid_value(point, "player")) < 0) return -1;
    }
  }
  return rc_hook_add_order("game_frame", NULL, frame_over, NULL, -200) ||
                 rc_hook_add_order("game_frame", NULL, frame_known, NULL, 200) ? -1 : 1;
}

int rc_highway_on_colours(rc_colours_fn fn, void *user) {
  static int state;
  if (!state) state = start();
  if (!fn || state < 0) return -1;
  if (g_non == MAX_FN) {
    fprintf(stderr, "[rc] highway: the %d places for colours are taken, none left for %s\n", MAX_FN, RC_CALLER());
    return -1;
  }
  g_on[g_non].user = user;
  g_on[g_non++].fn = fn;
  g_dirty = 1;
  return 0;
}
void rc_highway_colours_changed(void) { g_dirty = 1; }
