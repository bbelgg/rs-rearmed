// The Android app's sound: AAudio as a backend of the Darwin layer's audio graph (linux/darwin/dw.h's
// dw_audio_backend), beside linux/src/audio_*.c. What it can't ask of the NDK, the list of the devices, the app's Java
// half gives it (RsAudio.java: AudioManager's devices, with their USB ids from UsbManager).
#ifndef RS_AUDIO_AAUDIO_H
#define RS_AUDIO_AAUDIO_H

#include "dw.h"

typedef struct {
  int id;                     // AudioDeviceInfo's, for AAudioStreamBuilder_setDeviceId: another at each plugging in
  int type;                   // AudioDeviceInfo.TYPE_*
  int is_input;               // a source; else a sink
  int channels;               // the most it says it takes; 0: it doesn't say
  char name[128];             // its product name
  char address[64];           // "card=1;device=0" of a USB device, "bottom" of a microphone
  unsigned vendor, product;   // its USB ids; 0 when it isn't USB, or can't be told
} rs_aaudio_device;

const dw_audio_backend *rs_aaudio_backend(void);
// The devices there are now, all of them, whenever they change; from any thread
void rs_aaudio_devices(const rs_aaudio_device *list, int n);
// RECORD_AUDIO's answer: without it there are no inputs
void rs_aaudio_microphone(int allowed);
// ON: the app is in the background. Its streams are closed (Android gives a microphone in the background silence, and
// from 17 plays nothing of it either) and the game's sound runs on a clock, dropped; off, they are opened again.
void rs_aaudio_background(int on);
unsigned rs_aaudio_gaps(void);  // the output's gaps since it was started
// What the streams are now, for the log and a test: a line each
void rs_aaudio_describe(char *out, int n);

#endif
