// The app without a game: what its two halves, the checks (stub_main.c) and the phone probe (probe.c), share
#ifndef RS_STUB_H
#define RS_STUB_H

#include <stdio.h>

#define LOG(...) fprintf(stderr, "probe: " __VA_ARGS__)

double now_s(void);
int probe_main(const char *guard_log);
void stub_catch_crashes(void);  // a crash's signal and the way to it, in the log

// The sound through the game's layer (linux/darwin/dw_audio.c on AAudio)
typedef struct {
  unsigned played, heard;  // frames
  float peak;              // the loudest the input was, of 1
  int beeps;               // that came back, and how long the middle one took
  double loop_ms;
} stub_heard;
int stub_input(int microphone);  // the first the layer lists that is the phone's microphone, or that isn't; or -1
stub_heard stub_audio(int input, double secs, int loop, void (*tick)(float peak));

#endif
