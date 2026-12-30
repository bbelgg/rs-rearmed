// Override module `audio`: lower guitar-to-sound latency and the guitar input (audio_out.c, audio_in.c,
// audio_chan.c, audio_devs.c, audio_ring.c, audio_conv.c, audio_ask.c, audio_trace.c).
//
// The guitar reaches the speakers through three buffers the game sets up (Wwise 2013-era integration):
//   * the cable's I/O buffer (128 frames) and a 5-slot queue of such buffers that the Wwise thread drains
//     (SoundInput, writer 0x10133b280, reader 0x10133b310);
//   * the Wwise sink's ring, LatencyBuffer x 256 frames (Rocksmith.ini [Audio] LatencyBuffer, Wwise
//     uNumRefillsInVoice at 0x101907df4), filled by the Wwise LEngine thread (entry 0x100b049b0);
//   * the output device's I/O buffer, which the game never sets (the system default, 512 frames).
// This module sets the output device's buffer (RS_AUDIO_FRAMES, default 256; never above half the ring,
// see audio_out.c), runs the LEngine thread as a real-time thread in the output device's
// audio workgroup (RS_AUDIO_RT), keeps the input queue from holding stale audio (RS_AUDIO_INPUT_TRIM; with no
// spare slot: RS_AUDIO_INPUT_LEAN, off by default), gives
// each device one UID string so the device scan doesn't skip an interface as failed (RS_AUDIO_STABLE_UIDS), and
// lists input devices first so an unreadable output-only device can't end that scan (RS_AUDIO_INPUTS_FIRST).
// LatencyBuffer is also the audio engine setting in the game's Audio settings (Get/SetAudioLatency,
// 0x100093040/0x100093560), which the game saves to Rocksmith.ini; Wwise reads it at start-up only. At 1 the
// engine runs with 2 (double-buffered voices) and only the sink's ring with 1 (audio_ring.c).
// RS_AUDIO_LOG=1 logs what it does to stderr (logs/last-run.log), and why an input device didn't open
// (audio_trace.c).
#ifndef RS_AUDIO_H
#define RS_AUDIO_H

#include <stdatomic.h>
#include <stdint.h>

#include "rc_ov.h"
#include "rs_audio_host.h"  // switches, log, device buffer, real-time thread, device list (shared with Learn & Play)

// Wwise's AkPlatformInitSettings copy (0x101907da0): +0x54 uNumRefillsInVoice (u16), the ring is
// refills x 256 frames per channel (sink Init 0x100aa7be0).
#define AK_PD_REFILLS (RC_ADDR(ak_platform_settings) + RC_OFF(ak_ps_refills))
// The frames of a block: 256, or what RS_WWISE_BLOCK says (a trial; the edit groups wwise_block_N)
uint32_t rs_audio_block_frames(void);
void rs_audio_conv_init(void);  // the cabinets with such a block (audio_conv.c)
#define AK_REFILL_FRAMES rs_audio_block_frames()
// The frames of an input's buffer, which are one place of the game's queue: 128, or a smaller block's (its edits)
static inline uint32_t rs_audio_input_slot(void) {
  uint32_t block = rs_audio_block_frames();
  return block < RS_AUDIO_INPUT_FRAMES ? block : RS_AUDIO_INPUT_FRAMES;
}

// The output device's I/O buffer size in frames as last applied or read back (0: not known yet). Written by
// audio_out.c when the Wwise sink picks its device, read by audio_in.c on the Wwise thread.
extern _Atomic uint32_t rs_audio_out_frames;

// Called from the AudioUnitSetProperty import thunk (thunks/gen_thunks.py) when the game sets an output
// unit's current device (kAudioOutputUnitProperty_CurrentDevice), before the call.
void rs_audio_output_device(uint32_t device);
// The same thunk, after that: the unit itself. And the AUGraphStart and AUGraphStop thunks: the sink's graph
// while it runs, NULL once the game stops it. With both known the sink follows the default output.
void rs_audio_output_unit(void *unit);
void rs_audio_output_graph(void *graph);
// iOS (ios/compat/rs_audio_live_ios.m): the graph stopped and started again once an interruption is over; after a
// reset of the media services (reset 1) also uninitialized and initialized. Nothing on the Mac calls it.
void rs_audio_output_restart(int reset);

// Called from the AudioObjectGetPropertyData import thunk in place of the call: the same call, with the system
// object's device list (kAudioHardwarePropertyDevices) input devices first (audio_devs.c).
int32_t rs_audio_get_property_data(uint32_t obj, const void *addr, uint32_t qsize, const void *qdata,
                                   uint32_t *size, void *data);
// The list of inputs (audio_devs.c): the real device of an id the game has, the channel of a channel's id (-1:
// none), and the size of the list the game gets. The import thunks of the calls that take a device use the first.
uint32_t rs_audio_real_dev(uint32_t id);
int rs_audio_entry_channel(uint32_t id);
uint32_t rs_audio_entry_list_size(void);
// AudioDeviceCreateIOProcID for an id the game has, and the I/O id to use for one in its place (audio_devs.c).
int32_t rs_audio_io_create(uint32_t id, void *proc, void *client, void *out);
void *rs_audio_io_id(uint32_t id, void *given);
int32_t rs_audio_io_destroy(uint32_t id, void *given);
// AudioDeviceStart (start 1) and AudioDeviceStop for an id the game has, and AudioObjectAddPropertyListener (add 1) and
// AudioObjectRemovePropertyListener: in place of the calls, so the test input (rs_audio_fake.h) can answer them.
int32_t rs_audio_io_run(uint32_t id, void *given, int start);
int32_t rs_audio_listen(uint32_t obj, const void *addr, void *fn, void *client, int add);
// An input's level (audio_devs.c): AudioObjectHasProperty, and a write the input volume takes (1: it did).
int32_t rs_audio_has_property(uint32_t obj, const void *addr);
int rs_audio_soft_volume_set(uint32_t obj, const void *addr, uint32_t size, const void *data);
// The input's level as a linear gain, 1 when the game has set none. For the I/O thread.
float rs_audio_soft_gain(uint32_t id);
// The same for AudioObjectGetPropertyDataSize and AudioObjectSetPropertyData (audio_trace.c).
int32_t rs_audio_get_property_data_size(uint32_t obj, const void *addr, uint32_t qsize, const void *qdata,
                                        uint32_t *size);
int32_t rs_audio_set_property_data(uint32_t obj, const void *addr, uint32_t qsize, const void *qdata,
                                   uint32_t size, const void *data);
// Records a property read made while SoundInput opens an input device (audio_trace.c, RS_AUDIO_LOG=1).
void rs_audio_trace_get(uint32_t obj, const void *addr, int32_t st, uint32_t size, const void *data);

// With RS_AUDIO_LOG=1 the inputs' peak and clips every few seconds (audio_chan.c). Called by the input's reader.
void rs_audio_chan_report(void);

// The sink's ring in refills of 256 frames: LatencyBuffer, also when the engine runs with more (audio_ring.c).
uint32_t rs_audio_ring_refills(void);

// The render, and RS_AUDIO_ONE_CALLBACK (audio_ask.c): the most frames the output's buffer may have; one render on the
// engine's thread, timed for the log; whether each is made when the output asks for it; that thread's loop then, until
// STOP is set, with the game's semaphore and the wait for it while no output asks; and the output's callback's part,
// before the sink's own.
uint32_t rs_audio_output_cap(void);
void rs_audio_render(const char *where, uint32_t frames);
int rs_audio_renders_when_asked(int by_default, const char *why);
void rs_audio_render_asked(const uint8_t *stop, uint32_t port, int (*signalled)(uint32_t port, int64_t ns),
                           void (*before)(void *), void *user);
void rs_audio_ask_render(uint32_t frames);
extern _Atomic int64_t rs_audio_still_asking;
// The AUGraphSetNodeInputCallback thunk, with the callback the game gives (an AURenderCallbackStruct, its function
// wrapped for the host): on the Mac audio_out.c puts one of its own before it, which asks for the render.
void rs_audio_output_callback(void *callback);

#endif
