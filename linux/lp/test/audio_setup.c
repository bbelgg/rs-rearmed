// test_audio (win-x86/shims/audio/tests) on Linux: Learn & Play's audio layer on the Linux edition's sound, started as
// its program starts it (lp_audio_init), in folders of the test's own: an rs-rearmed home (the guitar input's
// settings file, RS_NATIVE_HOME), Learn & Play's (LP_HOME: the mark that calibration has run) and its user and game
// folders (Learn & Play's Rocksmith.ini).
//
//   (no argument)   no sound system: RS_AUDIO=silent, the output on the layer's clock and no inputs
//   --system        the sound system the Linux edition chooses (RS_AUDIO_BACKEND and the rest as they are set)
//   --made-up       a made-up sound system (made_up_backend.c), and after the shared test lp_audio_test_more;
//                   --made-up hand: its inputs handed over on the output's thread
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "lp_audio.h"

void lp_audio_made_up(int hand);

void lp_audio_test_setup(int argc, char **argv) {
  static char root[] = "/tmp/lp-audio-test-XXXXXX";
  char dir[256];
  if (!mkdtemp(root)) {
    perror("mkdtemp");
    exit(1);
  }
  static const char *const sub[] = {"home", "learn-play", "user", "user/game", "game"};
  for (size_t i = 0; i < sizeof sub / sizeof *sub; i++) {
    snprintf(dir, sizeof dir, "%s/%s", root, sub[i]);
    mkdir(dir, 0755);
  }
  snprintf(dir, sizeof dir, "%s/home", root);
  setenv("RS_NATIVE_HOME", dir, 1);
  snprintf(dir, sizeof dir, "%s/learn-play", root);
  setenv("LP_HOME", dir, 1);
  unsetenv("RS_AUDIO_INPUT_FILE");
  int system = argc > 1 && !strcmp(argv[1], "--system");
  int made_up = argc > 1 && !strcmp(argv[1], "--made-up"), hand = made_up && argc > 2 && !strcmp(argv[2], "hand");
  if (!system) setenv("RS_AUDIO", "silent", 1);
  char user[256], game[256];
  snprintf(user, sizeof user, "%s/user", root);
  snprintf(game, sizeof game, "%s/game", root);
  lp_audio_init(user, game);
  if (made_up) {  // (as lp_audio_init would have chosen it)
    lp_audio_made_up(hand);
    lp_audio_use();
  }
  printf("sound: %s; folders in %s\n",
         system ? "the system's" : made_up ? (hand ? "made up, inputs handed over" : "made up") : "none (RS_AUDIO=silent)",
         root);
}
