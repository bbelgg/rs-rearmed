// The game-independent half of the Mac build's audio module (tools/ws7/recomp/overrides/src/audio.h):
// environment switches, logging, the output device's I/O buffer, the real-time audio thread and
// the device's audio workgroup, stable device UIDs and the inputs-first device order. The guitar input's
// channel and gain are in rs_audio_input.h.
//
// The Mac overrides (audio_out.c, audio_devs.c) and the Learn & Play WASAPI/winmm faces
// (win-x86/shims/audio) both use them, passing in their own numbers (the Mac build: the Wwise
// ring and the LEngine thread), so both builds apply one latency policy with the same RS_AUDIO_*
// switches. Nothing here knows about a game image.
//
// Switches read here (see the README's audio section):
//   RS_AUDIO_FRAMES        the output device's I/O buffer in frames (default 256, or the smaller block of
//                          RS_WWISE_BLOCK; 0 keeps the device's)
//   RS_AUDIO_RT            the audio thread runs real-time in the device's workgroup (default on)
//   RS_AUDIO_STABLE_UIDS   one CFString per device UID (default on)
//   RS_AUDIO_INPUTS_FIRST  input devices first in the device list (default on)
//   RS_AUDIO_LOG           log to stderr with the "[rs-audio]" prefix (default off)
//   RS_AUDIO_FAKE_INPUT    the test input (rs_audio_fake.h, default none)
//   RS_AUDIO_FAKE_CABLES   Real Tone Cables that aren't there, for tests (rs_audio_fake.h, default none)
#ifndef RS_AUDIO_HOST_H
#define RS_AUDIO_HOST_H

#include <CoreAudio/CoreAudio.h>
#include <os/workgroup.h>
#include <stddef.h>
#include <stdint.h>

#include "rs_audio_block.h"

#define RS_AUDIO_DEFAULT_FRAMES 256u
// Without RS_AUDIO_FRAMES: that, or the sound engine's smaller block (RS_WWISE_BLOCK). An output that takes several
// blocks at a time gains nothing by them, and the Mac game's guitar queue, five of its blocks, has no room for the
// time between two calls: with two devices whose clocks drift apart it ran over again and again
static inline uint32_t rs_audio_default_frames(void) {
  const uint32_t block = rs_audio_block_wanted();
  return block ? block : RS_AUDIO_DEFAULT_FRAMES;
}
#define RS_AUDIO_MIN_FRAMES 32u
#define RS_AUDIO_INPUT_FRAMES 128u  // what the game gives the guitar input

// An environment switch: unset or empty = dflt; "0", "n...", "f..." = 0; anything else = 1.
int rs_audio_env_on(const char *name, int dflt);
int rs_audio_log_on(void);
void rs_audio_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// The HAL as the game sees it: the system's calls, and with RS_AUDIO_FAKE_INPUT the test input (rs_audio_fake.h),
// first in the system's device list and answered here, and with RS_AUDIO_FAKE_CABLES its cables after it. Every call this code and the editions' audio code make with
// a device the game has goes through these (rs_audio_fake.c).
OSStatus rs_audio_hal_get(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *qdata,
                          UInt32 *size, void *data);
OSStatus rs_audio_hal_get_size(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize,
                               const void *qdata, UInt32 *size);
OSStatus rs_audio_hal_set(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *qdata,
                          UInt32 size, const void *data);
Boolean rs_audio_hal_has(AudioObjectID obj, const AudioObjectPropertyAddress *a);
// AudioObjectAddPropertyListener (add 1) or AudioObjectRemovePropertyListener; the test input never changes.
OSStatus rs_audio_hal_listen(AudioObjectID obj, const AudioObjectPropertyAddress *a,
                             AudioObjectPropertyListenerProc fn, void *client, int add);
// AudioDeviceCreateIOProcID, AudioDeviceDestroyIOProcID, AudioDeviceStart and AudioDeviceStop. The test input
// takes a function's own address in place of its id as the HAL does, for the first registration of it.
OSStatus rs_audio_hal_io_create(AudioObjectID dev, AudioDeviceIOProc proc, void *client, AudioDeviceIOProcID *out);
OSStatus rs_audio_hal_io_destroy(AudioObjectID dev, AudioDeviceIOProcID id);
OSStatus rs_audio_hal_start(AudioObjectID dev, AudioDeviceIOProcID id);
OSStatus rs_audio_hal_stop(AudioObjectID dev, AudioDeviceIOProcID id);

// A global-scope property of dev of exactly size bytes; 1 on success.
int rs_audio_dev_get(AudioObjectID dev, AudioObjectPropertySelector sel, void *out, UInt32 size);
// The device's name ("?" when it has none).
void rs_audio_dev_name(AudioObjectID dev, char *buf, size_t n);
// 1 when the device has input streams.
int rs_audio_has_input(AudioObjectID dev);
// 1 when the device has output streams.
int rs_audio_has_output(AudioObjectID dev);
// The device's channels in scope, across its streams.
int rs_audio_channels(AudioObjectID dev, AudioObjectPropertyScope scope);

// RS_AUDIO_FRAMES: unset or empty = dflt, 0 = leave the device alone.
uint32_t rs_audio_frames_wanted(uint32_t dflt);
// Sets the device's I/O buffer (kAudioDevicePropertyBufferFrameSize, a per-process setting) to
// RS_AUDIO_FRAMES (default min(rs_audio_default_frames(), cap)), kept within cap, the device's range and 32 frames, and
// returns the size the device then reports (0: unknown). cap is the most the caller's buffer
// behind the device can take per callback (the Mac build: half the Wwise ring), and at most 128 on
// a device that also has inputs: one size serves both directions, and the Mac game's guitar input
// keeps only 128 frames of each I/O buffer. who names the caller in the log.
uint32_t rs_audio_set_device_buffer(AudioObjectID dev, uint32_t cap, const char *who);

// Makes the calling thread a time-constraint thread for one period of frames at rate (up to 30%
// of it computing, done within the period).
void rs_audio_make_realtime(uint32_t frames, double rate, const char *who);

// The calling thread in a device's audio workgroup (kAudioDevicePropertyIOThreadOSWorkgroup).
typedef struct {
  os_workgroup_t wg;
  os_workgroup_join_token_s token;
  int joined;
} rs_audio_workgroup;
void rs_audio_wg_join(rs_audio_workgroup *s, AudioObjectID dev, const char *who);
void rs_audio_wg_leave(rs_audio_workgroup *s);

// The string kept for uid's text: the caller's reference is swapped for one to the kept string.
CFStringRef rs_audio_stable_uid(CFStringRef uid);
// Reorders a device list in place: the devices with input streams first, each group in the
// system's order. Returns 1 when the order changed.
int rs_audio_inputs_first(AudioObjectID *devs, uint32_t n);

#endif
