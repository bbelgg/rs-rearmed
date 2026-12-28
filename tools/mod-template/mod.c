// A mod to start from: it shows the song and the notes hit in a corner of the game, with a setting and a hotkey.
// It builds as it is for every edition (build.sh). docs/MODS.md is the guide.
#include <stdatomic.h>
#include <stdio.h>

#include "rc_game.h"
#include "rc_keys.h"
#include "rc_mod.h"
#include "rc_settings.h"
#include "rs_overlay.h"

#define NAME "my mod"  // in front of each line in the log

RC_MOD_NEEDS(2, "1.25.0");

static atomic_int g_corner;  // the setting: 0 off, 1 left, 2 right
static int g_setting = -1;

// The game told something. On the game's thread, so a mod may call the game here (OV_GUEST).
static void on_game(const rc_game_event *e, void *user) {
  (void)user;
  if (e->kind == RC_GAME_SONG_START) fprintf(stderr, "[" NAME "] %s starts\n", e->song);
  if (e->kind == RC_GAME_SONG_END)
    fprintf(stderr, "[" NAME "] %s %s: %d hit, %d missed\n", e->song, e->finished ? "is over" : "was left", e->hits,
            e->misses);
}

// The player changed the setting on the MOD SETTINGS page
static void on_setting(int value, void *user) {
  (void)user;
  g_corner = value;
}

// F9: the next choice
static int on_key(const rc_key_event *e, void *user) {
  (void)user;
  if (e->down) {
    g_corner = (g_corner + 1) % 3;
    rc_setting_set(g_setting, g_corner);
  }
  return 1;  // the game doesn't get the key
}

// Drawn over each frame, on the thread that draws: the game must not be called here, rc_game_get may
static void on_draw(rs_overlay_frame *f, void *user) {
  (void)user;
  rc_game_state s = {.size = sizeof s};
  int corner = g_corner;
  if (!corner || rc_game_get(&s) || !s.playing) return;
  char line[200];
  if (s.hits >= 0) snprintf(line, sizeof line, "%s  %d hit  %d missed", s.song, s.hits, s.misses);
  else snprintf(line, sizeof line, "%s", s.song);
  float size = f->height / 30.0f, edge = size / 2;
  rs_overlay_draw_text(f, line, corner == 1 ? edge : f->width - edge, edge, size,
                       corner == 1 ? RS_OVERLAY_LEFT : RS_OVERLAY_RIGHT, 0xffffffff);
}

// Runs as the game starts, before any of its code: what a mod wants is asked for here
__attribute__((constructor)) static void init(void) {
  static const char *const corners[] = {"OFF", "LEFT", "RIGHT", NULL};
  static const rc_setting setting = {.size = sizeof setting, .page = "MY MOD", .id = "corner", .label = "SONG AND NOTES",
                                     .help = "The song and the notes hit, in a corner.", .choices = corners, .value = 1,
                                     .changed = on_setting};
  g_setting = rc_setting_add(&setting);
  if (g_setting >= 0) g_corner = rc_setting_get(g_setting);
  rc_game_on(RC_GAME_SONG_START | RC_GAME_SONG_END, on_game, NULL);
  rc_key_on("F9", on_key, NULL);
  rs_overlay_register(on_draw, NULL);
}
