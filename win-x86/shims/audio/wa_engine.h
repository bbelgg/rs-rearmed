// CoreAudio side of the Learn & Play audio faces (WASAPI in wa_com.c, winmm in wa_winmm.c): the
// endpoints the game sees and one stream per opened endpoint. Host code only; nothing here
// knows the guest except the event HANDLE it signals (w32_event_signal).
//
// A stream is a HAL output unit (AUHAL) on one device, in or out, and a ring of float frames
// between it and the guest:
//   render   the guest writes (IAudioRenderClient), the device's I/O thread reads;
//   capture  the device's I/O thread writes, the guest reads (IAudioCaptureClient, waveIn).
// The ring holds what WASAPI calls the endpoint buffer: one period more than the guest's own
// buffer in event mode, as Windows' exclusive mode double-buffers. The device's I/O buffer
// follows the Mac build's policy (shims/coreaudio/rs_audio_host.c): RS_AUDIO_FRAMES, default 256
// frames, at most half the ring, so a callback never takes more than the guest has queued.
// Event mode signals the guest's event from the I/O thread whenever a period of space (render) or
// of frames (capture) is there, which is when Windows signals it.
#ifndef WA_ENGINE_H
#define WA_ENGINE_H

#include <CoreAudio/CoreAudio.h>
#include <stddef.h>
#include <stdint.h>

#include "rc_hook.h"

enum { WA_RENDER = 0, WA_CAPTURE = 1, WA_ALL = 2 };

// A sample format as WAVEFORMATEX(TENSIBLE) states it.
typedef struct {
  uint32_t rate;
  uint16_t channels;
  uint16_t bits;        // container bits per sample (8, 16, 24, 32)
  uint16_t valid_bits;  // significant bits (24 in a 32-bit container)
  uint16_t is_float;
  uint16_t block;       // bytes per frame
  uint32_t mask;        // channel mask (0: unspecified)
} wa_fmt;

// Parses a guest WAVEFORMATEX / WAVEFORMATEXTENSIBLE; 0 when the format is not linear PCM or
// IEEE float this layer converts (8/16/24/32-bit integer, 32-bit float).
int wa_fmt_parse(const void *wfx, wa_fmt *f);
// Writes f as a 40-byte WAVEFORMATEXTENSIBLE.
void wa_fmt_write(const wa_fmt *f, void *wfx);
// The format the device mixes in: 32-bit float, the stream rate the game asks for (48 kHz),
// the endpoint's channels.
void wa_fmt_mix(uint16_t channels, wa_fmt *f);
// Guest samples <-> interleaved float.
void wa_to_float(const wa_fmt *f, const void *src, float *dst, uint32_t frames, float gain);
void wa_from_float(const wa_fmt *f, const float *src, void *dst, uint32_t frames, float gain);

// An endpoint: a CoreAudio device seen in one direction (a device with inputs and outputs is two
// endpoints, as on Windows).
typedef struct {
  AudioObjectID dev;
  int flow;              // WA_RENDER or WA_CAPTURE
  uint16_t channels;     // in that direction
  uint16_t vid, pid;     // USB vendor / product (0 when not a USB device or not known)
  double rate;           // the device's nominal rate
  char name[128];        // UTF-8
  char uid[192];         // kAudioDevicePropertyDeviceUID
  int in_ch;             // a channel of the list of inputs (rs_audio_input.h), from 0; -1: the device
} wa_endpoint;

// The endpoint name the game is given, in place: the Real Tone cable (12BA:00FF) is "Rocksmith USB
// Guitar Adapter", any other device's "Rocksmith" becomes "RS" (the game's cable warning, wa_engine.c).
void wa_game_name(char *name, size_t n, uint16_t vid, uint16_t pid);

// Endpoints in flow (WA_ALL: both), system order, inputs before outputs; returns the count.
int wa_endpoints(int flow, wa_endpoint *out, int max);
// The system's default device for flow; 0 when there is none.
int wa_default_endpoint(int flow, wa_endpoint *out);
// fn is called, on a CoreAudio thread, when the system's default output changes. Once.
void wa_watch_default_output(void (*fn)(void));
// The endpoint with this id (wa_endpoint_id); 0 when it is gone.
int wa_endpoint_by_id(const char *id, wa_endpoint *out);
// Windows-style endpoint id: "{0.0.0.00000000}.{<uid>}" (render) / "{0.0.1.00000000}.{<uid>}".
void wa_endpoint_id(const wa_endpoint *ep, char *buf, size_t n);

typedef struct wa_stream wa_stream;

typedef struct {
  uint32_t buffer_frames;  // the WASAPI buffer (GetBufferSize)
  uint32_t period_frames;  // event period / capture packet
  uint32_t ring_frames;    // what the ring holds
  uint32_t io_frames;      // the device's I/O buffer as applied
  uint32_t latency_frames; // device + stream latency + safety offset + I/O buffer
  double device_rate;
} wa_stream_info;

// Opens the device for the stream (not started). buffer_frames: the WASAPI buffer; period_frames:
// the event period (event mode) or 0; event_mode: the guest waits on an event. 0 on failure.
wa_stream *wa_stream_open(const wa_endpoint *ep, const wa_fmt *fmt, uint32_t buffer_frames, uint32_t period_frames,
                          int event_mode);
void wa_stream_close(wa_stream *s);
void wa_stream_info_get(wa_stream *s, wa_stream_info *i);
// The guest event HANDLE to signal (0: none).
void wa_stream_set_event(wa_stream *s, uint32_t handle);
// A host callback in place of an event (waveIn): called on the I/O thread when a period is there.
void wa_stream_set_notify(wa_stream *s, void (*fn)(void *), void *arg);
int wa_stream_start(wa_stream *s);  // 0 on success
int wa_stream_stop(wa_stream *s);
void wa_stream_reset(wa_stream *s);  // drops what the ring holds (stopped streams)
int wa_stream_running(wa_stream *s);
// Software gain (the endpoint volume) applied to the guest's samples.
void wa_stream_set_gain(wa_stream *s, float gain);

// Render: frames queued and not yet played (GetCurrentPadding).
uint32_t wa_render_padding(wa_stream *s);
// Render: writes frames of guest-format samples (src 0: silence). When the ring lacks room the
// oldest queued frames are dropped (event mode; Windows' exclusive mode would play them late).
void wa_render_write(wa_stream *s, const void *src, uint32_t frames);
// Render: frames played so far (device position).
uint64_t wa_render_played(wa_stream *s);
uint32_t wa_render_underruns(wa_stream *s);
// Render: the time from the guest's last write to the moment the device begins the frame that comes next in the stream,
// in ns: how far ahead of the device the guest is, whatever the device's pieces, and *PIECE the frames of that write.
// INT64_MIN until both have been seen.
int64_t wa_render_ahead(wa_stream *s, uint32_t *piece);
// Render, a guest that sleeps between its looks at the room (shared mode, without an event): the end for a sleep that
// begins at NOW and would end at END (CLOCK_MONOTONIC, ns). It is when the device's playing makes room for the guest's
// next piece, so that the guest looks once a piece and its pieces are as even as the device; END where the guest is
// behind, or no device runs.
uint64_t wa_render_look(wa_stream *s, uint64_t now, uint64_t end);
// The host's (wa_host.h): 1 where a polling guest's sleeps have that end, unless RS_AUDIO_WAKE says otherwise.
int wa_host_wakes_polls(void);
// The host's: 1 where it asks for each piece of the game's sound as the device needs it, and keeps none ready
// (RS_AUDIO_ONE_CALLBACK; win32_lastmoment.c is the rest of it, in the game's sound engine).
int wa_host_asks(void);
// The host's: 1 where the engine's own buffer of the guitar's sound is kept to a piece (RS_AUDIO_INPUT_LEAN; the same
// file).
int wa_host_lean(void);

// Capture: frames waiting (after the stale-input trim when trim is set).
uint32_t wa_capture_available(wa_stream *s, int trim);
// Capture: copies up to frames into dst in the guest's format without consuming; returns the count.
uint32_t wa_capture_peek(wa_stream *s, void *dst, uint32_t frames);
void wa_capture_consume(wa_stream *s, uint32_t frames);
// Capture: frames read so far (device position of the next packet) and frames dropped.
uint64_t wa_capture_position(wa_stream *s);
uint32_t wa_capture_overruns(wa_stream *s);

// The device of the stream (for the workgroup of the thread that feeds it).
AudioObjectID wa_stream_device(wa_stream *s);

// The hook point si_io (tools/targets/names/hooks.list): one I/O buffer of a guitar input, on the device's I/O
// thread, before the game has it. The Mac game has a function there, SoundInput's I/O function; this game reads
// its input from the capture stream, which runs the hooks instead (rc_hook_add_seam, win32_input.c), on the Mac's
// call: (void *self, uint32_t device, const AudioBufferList *input) -> bool.
//   input   one buffer of 32-bit floats, what the device gave in this I/O cycle at the device's rate: the
//           stream's channels interleaved (the game opens a guitar input mono), with the channel, the gain and
//           the level of the input's settings in them, as the Mac edition's own hook leaves its buffer. What a
//           pre hook writes there is what the game reads, its note detection and its tones. A pre hook may give
//           another list instead (the third argument), of the same channels and any number of frames.
//   device  the CoreAudio device the buffer comes from.
//   self    tells the inputs apart, and is the same for an input each time its stream is opened. It is not the
//           game's SoundInput: nothing is to be read through it.
// A pre hook that answers nonzero keeps the buffer from the game. The post hooks run when the game's ring has it.
// The hooks run on the I/O thread: no locks, allocation or system calls. Hooks are added before the game runs
// (a mod's constructor); 0, or RC_SEAM_FULL when the point's hooks are taken.
int wa_si_io_hook(rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order);

// Endpoint volume (wa_com.c): one software gain per endpoint, shared by IAudioEndpointVolume
// and the winmm mixer's volume and mute controls. 0..1; the gain is 0 while muted.
float wa_endpoint_volume(const wa_endpoint *ep);
void wa_endpoint_set_volume(const wa_endpoint *ep, float scalar);
int wa_endpoint_mute(const wa_endpoint *ep);
void wa_endpoint_set_mute(const wa_endpoint *ep, int mute);
float wa_endpoint_gain(const wa_endpoint *ep);

// An input's level as the audio host's own (wa_host.h's host): 1 when the host keeps a capture endpoint's level
// itself, as the Linux edition moves the Real Tone Cable's own control or applies the shared level rule to what it
// hands over (wa_com.c then keeps the mute alone, and the stream's gain is 1). 0 on the Mac, where the level is a
// software gain of wa_com.c's, and the other two are never called.
int wa_host_input_levels(void);
float wa_host_level_get(const wa_endpoint *ep);  // 0..1
void wa_host_level_set(const wa_endpoint *ep, float level);

#endif
