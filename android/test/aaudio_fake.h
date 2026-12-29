// A made-up AAudio for aaudio_unit_test.c, on any machine: it opens what it is asked for, remembers how, and calls the
// callbacks when the test says so.
#ifndef AAUDIO_FAKE_H
#define AAUDIO_FAKE_H

#include <aaudio/AAudio.h>

struct AAudioStreamStruct {
  int input, asked, device, rate, channels, preset, usage;  // asked: setDeviceId's; device: the one it is on now
  _Atomic int started;
  int buffer, xruns, float_format, low_latency, exclusive;
  AAudioStream_dataCallback data;
  AAudioStream_errorCallback error;
  void *u;
};

extern int fake_choice;       // the phone's choice of an output, and
extern int fake_refuse;       // a device that can't be opened, or 0
extern int fake_burst;        // the frames of a burst
extern _Atomic int fake_opened;      // the streams opened till now
extern _Atomic int fake_hold;        // 1: a stream asked to stop goes on until this is 0 again; 2: one does
AAudioStream *fake_output(void), *fake_input(void);  // the open one, or NULL
int fake_play(AAudioStream *s, float *frames, int n);  // N frames asked for, or handed over: 0 when S isn't running
void fake_disconnect(AAudioStream *s);  // its device is gone: the error callback, from a thread of its own

#endif
