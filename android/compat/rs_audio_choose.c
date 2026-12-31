// Which sound system the game's sound goes through, on Android: AAudio alone (in the place of
// linux/src/audio_select.c), and what the shared code asks of the backends that aren't here.
#include <stdio.h>

#include "rs_audio_aaudio.h"
#include "rsl.h"
#include "rsl_audio.h"

int rsl_audio_exclusive_wanted(void) { return 0; }  // (AAudio's own exclusive streams are asked for always)
void rsl_audio_exclusive_ini(const char *path) { (void)path; }
void rsl_audio_choose(void) {
  fprintf(stderr, "[audio] sound through AAudio\n");
  dw_audio_set_backend(rs_aaudio_backend());
}
