// The audio layer's seam between its shared core (wa_engine.c: formats, endpoints, the rings, the hook point si_io,
// the guest side) and the host that moves a stream's frames to and from a device: Core Audio's units on the Mac and
// on iPhone and iPad (wa_coreaudio.c), the Linux edition's sound on Linux (linux/lp/lp_audio.c). Private to the
// layer and its hosts.
//
// wa_stream_open makes a stream in this order: its sizes and its ring, the device's rate (RS_AUDIO_SET_RATE),
// wa_host_open, the device's I/O buffer (rs_audio_set_device_buffer), a capture's state (the device's channels, the
// input's settings, its buffers, si_io's self, the rate's step), wa_host_attach, then the latencies and the log.
// A host's I/O thread calls wa_stream_render_io with the room it has for a render stream's frames, and
// wa_stream_capture_io with what a capture stream's device gave.
#ifndef WA_HOST_H
#define WA_HOST_H

#include <stdatomic.h>
#include <stdint.h>

#include "rs_audio_bell.h"
#include "rs_audio_input.h"
#include "wa_engine.h"

#ifdef __APPLE__
#include <AudioToolbox/AudioToolbox.h>
#endif

#define MAX_DEVS 64
#define MAX_CH 8
#define MAX_DEV_CH 32  // a device's channels read, of which the game gets at most MAX_CH
#define UNIT_MAX_FRAMES 8192  // the most frames a stream's device gives or takes at a time, whatever its buffer
#define WA_RATE 48000u  // the rate the game opens every stream at (sink and guitar input)

// A render stream whose output's thread waits for the guest's writes (wa_ask.c)
#define WA_TOOK 8  // the times a piece took that the log tells apart, each a quarter of a millisecond
typedef struct {
  rs_audio_bell writes;     // the guest's writes counted, a waiter woken by one
  uint32_t gave_up;         // the writes when a wait last ran out (the output's thread's)
  int given_up;
  _Atomic uint32_t missed;  // waits that ran out, since the stream started
  // mixing at the last moment (the output's thread's, but for what the log has)
  int late;                 // pieces that came too late since LATE_SINCE
  int64_t late_since, spare_until, hold;  // until when one is kept ready, and for how long the next time
  _Atomic int spare, say;   // one is kept ready; to be said
  _Atomic uint32_t asks, took_in[WA_TOOK];  // the pieces asked for and waited for, by how long each took
} wa_pace;

struct wa_stream {
  wa_endpoint ep;
  wa_fmt fmt;
  int event_mode;
  uint32_t buffer_frames, period_frames, ring_frames, io_frames, latency_frames;
  double dev_rate;
  // ring: interleaved float, fmt.channels wide; w by the producer, r by the consumer
  float *ring;
  _Atomic uint64_t w, r;
  _Atomic uint32_t event;
  void (*notify)(void *);
  void *notify_arg;
  _Atomic int running, fed;
  _Atomic float gain;
  _Atomic uint64_t played;
  _Atomic uint32_t underruns, overruns;
  // capture: the device's channels at its rate, the stream's channels of them (what si_io's hooks see), and
  // the resampler's state
  uint16_t dev_ch;
  float *in_buf, *in_game;
  uint32_t in_max;
  double step, phase;
  float last[MAX_CH];
  void *si_self;  // the input as si_io's hooks know it
  // the guitar input's settings (rs_audio_input.h): in_ch -1 = the game's channels as they are
  int in_ch;
  float in_gain;
  rs_audio_input_stats in_stats;
  char in_name[128];
  float *conv;  // guest-format conversions on the guest side (ring_frames x channels)
  // a render stream: where the device is in it (wa_render_ahead). The moment it begins the stream's frame 0, on a
  // straight line through its calls (CLOCK_MONOTONIC, ns; 0: not called yet), and how long after a write the frame
  // that comes next in the stream is begun, with the frames of that write
  _Atomic int64_t line, ahead;
  _Atomic uint32_t piece;
  int64_t line_held, line_latest;  // (the I/O thread's: device_line)
  int64_t ahead_sum, ahead_least, ahead_most;  // for the log, the guest's thread's (RS_AUDIO_LOG=1)
  uint32_t ahead_n, ahead_frames;
  // a capture's frames waiting that the stale-input trim leaves (the host's largest pieces); 0: two periods
  _Atomic uint32_t trim_floor;
  void (*written)(wa_stream *s);  // the host told of each of the guest's writes to a render stream (NULL: not)
  void (*taken)(wa_stream *s);    // and of each piece the guest has taken from a capture
  // a render stream whose host asks for each piece as the device needs it (wa_render_ask), with nothing kept ready:
  // once the guest has written, it is told of room, and finds some, only when asked. What it had written by then is
  // played first
  int on_ask;
  _Atomic int asked;
  wa_pace pace;
  // the host's own
#ifdef __APPLE__
  AudioUnit unit;
  AudioDeviceIOProcID fake_io;  // the test input's I/O function (rs_audio_fake.h), in place of the unit
#else
  int host_slot;    // a render stream's bus of the output, or a capture's place among its entry's streams, from 1;
                    // 0: none (a stream is made zeroed)
  int host_entry;   // a capture's entry (its place in the host's list of them), from 1; 0: none
  float *host_buf;  // a render stream's frames before they are made the output's two channels
#endif
};

// --- the host's (wa_coreaudio.c, lp_audio.c) ---
// Before the device's buffer is set: the device's unit made (a capture's input side on). 0, or -1 on failure.
int wa_host_open(wa_stream *s);
// After it and a capture's state: the stream joined to its device, in the stream's format, with the host's I/O
// function on it. 0, or -1 on failure.
int wa_host_attach(wa_stream *s);
int wa_host_start(wa_stream *s);  // 0, or the host's error
void wa_host_stop(wa_stream *s);
void wa_host_close(wa_stream *s);  // what open and attach made, as far as they got
// The most entries the list of inputs has (rs_audio_input.h), when the core makes them of the devices; 0 when the
// host's devices are the entries already
int wa_host_entries_budget(void);
// 1 when what the host hands a capture has the input's settings (its channel, its gain) in it already
int wa_host_applies_input(void);
// The frames a capture's ring holds at least beyond a period: room for the host's largest pieces (0: none beyond
// the stream's own buffer)
uint32_t wa_host_capture_room(void);

// --- the core's, for the host's I/O thread (wa_engine.c) ---
// A render stream's next FRAMES frames into OUT (interleaved, fmt.channels wide), silence past what the ring has:
// the frames the ring gave. The guest is signalled when a period's room is there.
uint32_t wa_stream_render_io(wa_stream *s, float *out, uint32_t frames);
// What a capture stream's device gave: FRAMES frames of its dev_ch channels, at its rate, interleaved (at most
// in_max). Through the input's settings and si_io's hooks into the ring; the guest is signalled when a period is there.
void wa_stream_capture_io(wa_stream *s, const float *in, uint32_t frames);
// A render stream's frames queued and not yet played
uint32_t wa_render_queued(wa_stream *s);
// The guest told: its event signalled, or its callback (waveIn's) called
void wa_stream_signal(wa_stream *s);
// A render stream with on_ask: its guest asked for a piece now
void wa_render_ask(wa_stream *s);
// A capture's frames waiting for the guest, as they are, and whether that is a piece for it (nothing trimmed)
int wa_capture_waits(wa_stream *s);
// DEV as an endpoint of FLOW: 0 when it has no channels that way
int wa_fill_endpoint(AudioObjectID dev, int flow, wa_endpoint *ep);

// --- the guest's sound waited for, for a host's output thread (wa_ask.c) ---
// The switches: RS_AUDIO_ONE_CALLBACK, each piece asked for as the device needs it (a host that does so answers with it
// as wa_host_asks), and RS_AUDIO_INPUT_LEAN (wa_host_lean)
int wa_ask_on(void);
int wa_ask_lean(void);
// A render stream's `written`, and a capture's `taken`, of a host that waits for them
void wa_ask_written(wa_stream *s);
void wa_ask_taken(wa_stream *s);
void wa_ask_input(wa_stream *s, int runs);  // the core's: a capture with `taken` runs, or doesn't
// As a render stream starts, and when its output's thread has left it: its counts, and their lines in the log
void wa_ask_start(wa_stream *s);
void wa_ask_stopped(wa_stream *s);
// Before a piece of FRAMES is rendered (at most a period): the guest told that there is room, as the device's calls do,
// or, with on_ask, asked for the piece once the inputs' sound is with it; its write is waited for until DEADLINE
// (rs_audio_now_ns)
void wa_wait_piece(wa_stream *s, uint32_t frames, int64_t deadline);
void wa_ask_piece(wa_stream *s, uint32_t frames, int64_t deadline);
// After the device's request, with on_ask: the next piece asked for already, on a computer that is too slow for it
void wa_ask_ahead(wa_stream *s, uint32_t frames);

#endif
