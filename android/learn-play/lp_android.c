// Learn & Play's own part of the Android app: the log lines' name, and the key bar away while a song is played, which
// the game's current menu tells, as on iOS (ios/app/rs_ios_app.m). Its start is lp_main.c's, its window and input
// linux/lp/lp_window.c's (with rs_android_face_sdl.c), its sound linux/lp/lp_audio.c's on AAudio.
#include <stdio.h>

#include "rs_android.h"

int rc_hook_add_name(const char *name, int (*pre)(void *, void *), void (*post)(void *, void *), void *user);
int lp_current_menu(char *out, int n);  // win32_overrides.c

const char rs_android_tag[] = "lp", rs_android_search[] = "SHIFT";
const int rs_android_takes_args = 0;

// game_frame's post hook, on the game's thread: the current menu, looked at every few frames
static void frame_post(void *c, void *user) {
  static unsigned frames;
  char m[64];
  (void)c, (void)user;
  if (frames++ % 6) return;
  lp_current_menu(m, sizeof m);
  rs_android_menu(m);
}

void lp_android_follow_menus(void) {
  static int done;
  if (!done++ && rc_hook_add_name("game_frame", NULL, frame_post, NULL))
    fprintf(stderr, "lp: no game_frame hook point: the key bar stays up\n");
}

// (nothing of its own: a test build's switches are the shared app's, rs_android_rules.c)
void rs_android_edition_env(const char *home) { (void)home; }
