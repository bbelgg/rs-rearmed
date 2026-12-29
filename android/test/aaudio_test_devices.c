// For the audio tests run from adb's shell, which have no Java half: the devices of RS_ANDROID_TEST_INPUTS,
// "ID TYPE CHANNELS NAME;...", told as the app tells them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rs_audio_aaudio.h"

__attribute__((constructor)) static void devices(void) {
  const char *e = getenv("RS_ANDROID_TEST_INPUTS");
  rs_aaudio_device d[8];
  int n = 0;
  memset(d, 0, sizeof d);
  for (const char *p = e; p && *p && n < 8; p = strchr(p, ';') ? strchr(p, ';') + 1 : NULL)
    if (sscanf(p, "%d %d %d %127[^;]", &d[n].id, &d[n].type, &d[n].channels, d[n].name) == 4) d[n++].is_input = 1;
  rs_aaudio_devices(d, n);
  rs_aaudio_microphone(1);
}
