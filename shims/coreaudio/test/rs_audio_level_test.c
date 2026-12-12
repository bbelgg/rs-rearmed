// The inputs' levels of the Mac game's device list (tools/ws7/recomp/overrides/src/audio_devs.c), on the live test
// input: each input that takes its place (iOS: a cable or an interface plugged in or out while the game runs) has a
// level of its own, though the device and its channels keep their ids. No device of the system is opened.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "audio.h"
#include "rs_audio_fake.h"
#include "rs_audio_input.h"

#define CHECK(x)                                              \
  do {                                                        \
    if (!(x)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
      exit(1);                                                \
    }                                                         \
  } while (0)

void rs_audio_trace_get(uint32_t obj, const void *addr, int32_t st, uint32_t size, const void *data) {  // audio_trace.c
  (void)obj, (void)addr, (void)st, (void)size, (void)data;
}

static void run(int on, uint32_t rate) { (void)on, (void)rate; }

static const AudioObjectPropertyAddress k_volume = {kAudioDevicePropertyVolumeScalar, kAudioObjectPropertyScopeInput, 1};
static int set(uint32_t id, float level) { return rs_audio_soft_volume_set(id, &k_volume, sizeof level, &level); }
static float level_of(uint32_t id) {
  float v = -1;
  uint32_t size = sizeof v;
  return rs_audio_get_property_data(id, &k_volume, 0, NULL, &size, &v) == 0 ? v : -1;
}
static void swap(const char *name, int channels) {
  rs_audio_fake_live_away();
  CHECK(rs_audio_fake_live_back(name, name, channels));
}

int main(void) {
  // a folder without the marker of a calibration (rs_audio_input.h)
  char dir[1024], marker[1100];
  const char *tmp = getenv("TMPDIR"), *cable = "Rocksmith USB Guitar Adapter";
  snprintf(dir, sizeof dir, "%s/rs-audio-level.XXXXXX", tmp && *tmp ? tmp : "/tmp");
  CHECK(mkdtemp(dir));
  snprintf(marker, sizeof marker, "%s/input-level-calibrated", dir);
  unsetenv("LP_HOME");
  unsetenv("LP_USER_DIR");
  setenv("RS_NATIVE_HOME", dir, 1);
  setenv("RS_AUDIO_FAKE_INPUT", "live", 1);
  const uint32_t dev = RS_AUDIO_FAKE_DEV;
  rs_audio_fake_live_source("Microphone", "Microphone", run);
  CHECK(rs_audio_fake_channels() == 1);

  // one level each for inputs that take turns is no calibration, which is many for one
  for (int i = 0; i < 8; i++) {
    CHECK(set(dev, i & 1 ? 0.5f : 0.6908f));
    swap(i & 1 ? "Microphone" : "Interface", 1);
  }
  CHECK(access(marker, F_OK) && rs_audio_level_applied(0.6908f) == 1.0f);
  for (int i = 0; i <= RS_AUDIO_LEVEL_RUN; i++) CHECK(set(dev, 0.4f + 0.01f * (float)i));
  CHECK(!access(marker, F_OK));

  // the microphone's level, then the cable in its place: none of it, and the cable takes none of ours
  const float mic = rs_audio_level_gain(0.6908f);
  CHECK(mic > 4 && set(dev, 0.6908f) && rs_audio_soft_gain(dev) == mic && level_of(dev) == 0.6908f);
  swap(cable, 1);
  CHECK(rs_audio_is_cable(dev) && rs_audio_soft_gain(dev) == 1.0f);
  CHECK(!set(dev, 0.5f) && rs_audio_soft_gain(dev) == 1.0f);
  // the microphone again, as a device plugged in again on the Mac: as it comes until the game sets its level
  swap("Microphone", 1);
  CHECK(rs_audio_soft_gain(dev) == 1.0f && level_of(dev) == RS_AUDIO_LEVEL_UNITY);
  CHECK(set(dev, 0.6908f) && rs_audio_soft_gain(dev) == mic);

  // an interface, with a level for each channel, and another in its place
  swap("Interface", 2);
  uint32_t one = rs_audio_entry_id(dev, 0), two = rs_audio_entry_id(dev, 1);
  CHECK(one && two && rs_audio_soft_gain(dev) == 1.0f);
  CHECK(set(one, 0.5f) && set(two, 0.2f));
  CHECK(rs_audio_soft_gain(one) == rs_audio_level_gain(0.5f) && rs_audio_soft_gain(two) == rs_audio_level_gain(0.2f));
  swap("Another Interface", 2);
  CHECK(rs_audio_soft_gain(one) == 1.0f && rs_audio_soft_gain(two) == 1.0f);
  // more of them than there is room for: the one there now has its level
  for (int i = 0; i < 100; i++) {
    swap(i & 1 ? "Microphone" : "Interface", 1);
    CHECK(rs_audio_soft_gain(dev) == 1.0f && set(dev, 0.6908f) && rs_audio_soft_gain(dev) == mic);
  }
  unlink(marker);
  rmdir(dir);
  printf("ok\n");
  return 0;
}
