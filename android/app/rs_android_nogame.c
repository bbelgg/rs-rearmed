// The APK's own start (libmain.so), with no game in it. The game's library isn't in the APK, which holds nothing of a
// game: it is in the app's private storage, where the owner's PC put it (RsGame.java, android/deploy.py), and has this
// whole app in it with the game. This one is loaded in its place to take the files from the PC (--deploy PACKAGE WORD),
// and, when there is no library yet or not a whole one (--no-game), to wait behind the screen that says so and takes
// the files from the phone's own storage (RsImport.java).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rs_android.h"
#include "rs_audio_aaudio.h"

const char rs_android_tag[] = "app", rs_android_search[] = "SHIFT";
const int rs_android_takes_args = 0;
void rs_android_edition_env(const char *home) { (void)home; }
// (no sound here: the calls of rs_android_app.c's)
void rs_aaudio_microphone(int allowed) { (void)allowed; }
void rs_aaudio_devices(const rs_aaudio_device *d, int n) { (void)d, (void)n; }
void rs_aaudio_background(int on) { (void)on; }
unsigned rs_aaudio_gaps(void) { return 0; }

void rs_netguard_start(const char *default_log);  // netguard_linux.c
int rs_netguard_filter(void);

int SDL_main(int argc, char **argv);
__attribute__((visibility("default"))) int SDL_main(int argc, char **argv) {
  char log[600];
  snprintf(log, sizeof log, "%s/logs/netguard.log", rs_android_home());
  rs_netguard_start(log);
  fprintf(stderr, "network guard: the system-call filter %s\n",
          rs_netguard_filter() ? "could not be set (its log says why)" : "is on");
  if (argc > 3 && !strcmp(argv[1], "--deploy")) rs_android_deploy(argv[2], argv[3]), rs_android_close();
  if (argc > 1 && !strcmp(argv[1], "--no-game"))
    for (;;) pause();  // (nativeEnd ends it)
  SDL_Init(SDL_INIT_VIDEO);
  rs_android_fail("No game was started.");
  return 1;
}
