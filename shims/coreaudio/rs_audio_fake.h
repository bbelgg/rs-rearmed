// The test input, for both editions: a capture device that isn't there, for game runs with nobody to play.
//
// RS_AUDIO_FAKE_INPUT names its channels, comma-separated, each one of:
//   PATH                    a WAV file, looped: 44.1 or 48 kHz, mono or stereo (mixed to one channel), 16-bit,
//                           24-bit or 32-bit float
//   tone:MIDI[:SECONDS]     a plucked string's note at MIDI (a fraction is cents: 40.5 is E2 50 cents sharp),
//                           decaying, again every SECONDS (default 2)
//   calibrate[:MIDI]        what the game's calibration needs: RS_AUDIO_FAKE_CALIBRATE_PLAY seconds of loud plucks
//                           of MIDI (default 40, E2), then RS_AUDIO_FAKE_CALIBRATE_QUIET of silence ("mute the
//                           strings"), over and over
//   live[:CHANNEL]          CHANNEL (from 1, default 1) of a capture the host feeds it (rs_audio_fake_live_*): on
//                           iOS the Mac game's guitar input, RemoteIO's (ios/compat/rs_audio_live_ios.m). Nothing
//                           feeds one on the Mac, so there it is silence.
//   silence                 nothing
// e.g. RS_AUDIO_FAKE_INPUT=tone:35,silence. Unset, empty or 0: no test input, and nothing of this runs (the
// calls below go straight to the system's). RS_AUDIO_FAKE_GAIN_DB raises or lowers every channel (default 0;
// a tone peaks at -6 dBFS). An entry that can't be used is logged and is silence, so the channels stay where the
// switch put them.
//
// The device is "RS Re-ARMed Test Input" (rs_audio_host.h's calls list it first), an interface of as many input
// channels as the switch names and no outputs: the list of inputs gives it an entry per channel as any interface
// (rs_audio_input.h), and its input level is RS Re-ARMed's as on any input but the cable. It runs at 44.1 or
// 48 kHz, as the game sets it, with the I/O buffer the game sets, on a real-time thread of its own: its clock is the
// host's, kept at the default output device's measured rate while that runs, so the game's input queue neither
// fills nor runs dry. An I/O function registered on it is called as the HAL calls one, with its input in one
// interleaved buffer.
//
// A capture reaches the device through a ring: the clock reads its buffers from it once it holds a few of the
// capture's, and keeps it there by running a little faster or slower than the host (the capture has a clock of its
// own); the ring's fill is logged every 10 s with RS_AUDIO_LOG=1. RS_AUDIO_FAKE_LIVE_MARGIN is the frames it keeps
// beyond a buffer of each (default 64): more if the log shows it running dry, at that much more latency.
//
// The log says "[audio] fake input: N channels: ..." when it is on; RS_AUDIO_LOG=1 says what each channel holds
// and what the game does with the device.
//
// RS_AUDIO_FAKE_CABLES: Real Tone Cables that aren't there, comma-separated, a cable an entry of the same kinds as
// above but live (a cable has no capture: silence), e.g. RS_AUDIO_FAKE_CABLES=tone:40,tone:52 for two cables, the
// first playing an E2 and the second an E3. Each is a device of its own, as two cables plugged in are: named
// "Rocksmith USB Guitar Adapter", with the cable's vendor and product in its model UID (rs_audio_is_cable and the
// game's own test of the name both take it for a cable), one input channel at 48 kHz alone, no outputs, USB, its own
// id (RS_AUDIO_FAKE_CABLE_DEV) and UID ("rs-rearmed-test-cable-N"). They are listed after the test input and before the
// system's devices, and can be used with it or without. A cable's clock is a real-time thread of its own on the
// host's clock (not the output's, as the test input's: a short run doesn't drift far). RS_AUDIO_FAKE_GAIN_DB applies
// to them too; the input level is the game's, as a cable's. Unset, empty or 0: no cable, and nothing of them runs. The
// log says "[audio] fake input: N cables, ..." when they are on; RS_AUDIO_LOG=1 names each one's "test cable N" lines.
#ifndef RS_AUDIO_FAKE_H
#define RS_AUDIO_FAKE_H

#include <CoreAudio/CoreAudio.h>
#include <stddef.h>
#include <stdint.h>

#define RS_AUDIO_FAKE_NAME "RS Re-ARMed Test Input"
#define RS_AUDIO_FAKE_UID "rs-rearmed-test-input"
// Ids no device of the system has (the HAL counts its objects up from 1), within what an entry id holds
// (RS_AUDIO_ENTRY_MAX_DEV).
#define RS_AUDIO_FAKE_DEV 0x3fff00u
#define RS_AUDIO_FAKE_STREAM 0x3fff01u
#define RS_AUDIO_FAKE_MAX_CHANNELS 8
#define RS_AUDIO_FAKE_MAX_FRAMES 4096u  // the largest I/O buffer it takes
#define RS_AUDIO_FAKE_PEAK 0.5f         // a tone's peak, -6 dBFS
#define RS_AUDIO_FAKE_RATES 2           // 44100 and 48000
#define RS_AUDIO_FAKE_CALIBRATE_PLAY 12.0f   // calibrate: seconds of plucks, one every half second
#define RS_AUDIO_FAKE_CALIBRATE_QUIET 15.0f  // then seconds of silence
#define RS_AUDIO_FAKE_CALIBRATE_PEAK 0.9f    // its plucks' peak, about -1 dBFS
// The cables (RS_AUDIO_FAKE_CABLES): cable k (from 0) is the device RS_AUDIO_FAKE_CABLE_DEV(k), its stream the id after
#define RS_AUDIO_FAKE_MAX_CABLES 4
#define RS_AUDIO_FAKE_CABLE_DEV(k) (0x3fff10u + 2u * (unsigned)(k))
#define RS_AUDIO_FAKE_CABLE_NAME "Rocksmith USB Guitar Adapter"
#define RS_AUDIO_FAKE_CABLE_MODEL "Rocksmith USB Guitar Adapter:12BA:00FF"  // "<product>:<VID>:<PID>", as the real one's
#define RS_AUDIO_FAKE_CABLE_UID "rs-rearmed-test-cable"

enum { RS_AUDIO_FAKE_SILENCE, RS_AUDIO_FAKE_TONE, RS_AUDIO_FAKE_WAV, RS_AUDIO_FAKE_CALIBRATE, RS_AUDIO_FAKE_LIVE };

typedef struct {
  int kind;
  float midi, seconds;  // a tone
  int channel;          // live: the capture's, from 0
  char path[1024];      // a WAV file
} rs_audio_fake_source;

// A channel's sound at one rate: n mono samples, played over and over. s NULL: silence.
typedef struct {
  float *s;
  uint32_t n;
} rs_audio_fake_loop;

// The channels the switch's text names (up to max), 0 for none. An entry not understood is logged and is silence.
int rs_audio_fake_parse(const char *text, rs_audio_fake_source *out, int max);
// One entry as the log names it.
void rs_audio_fake_describe(const rs_audio_fake_source *src, char *buf, size_t n);
// A tone's note at rate, seconds long; 0 when midi or seconds is out of range (0..127, 0.05..60 s).
int rs_audio_fake_tone(float midi, float seconds, double rate, rs_audio_fake_loop *out);
// calibrate's loop at rate: the plucks, then the silence.
int rs_audio_fake_calibrate(float midi, double rate, rs_audio_fake_loop *out);
// A WAV file's sound at rate, from its bytes or its path; 0 with why in err when it isn't one this reads.
int rs_audio_fake_wav(const void *data, size_t size, double rate, rs_audio_fake_loop *out, char *err, size_t nerr);
int rs_audio_fake_wav_file(const char *path, double rate, rs_audio_fake_loop *out, char *err, size_t nerr);
void rs_audio_fake_loop_free(rs_audio_fake_loop *l);

// live: the capture. name and uid are the device's (NULL: RS_AUDIO_FAKE_NAME, RS_AUDIO_FAKE_UID); run starts the
// capture at rate (on 1) when the device starts and stops it (on 0) when it stops, from whichever thread starts or
// stops it: it shouldn't wait. Called once, before the game sees the device.
void rs_audio_fake_live_source(const char *name, const char *uid, void (*run)(int on, uint32_t rate));
// The capture's frames, interleaved, `channels` each, at the device's rate: from its I/O thread (one writer), never
// waiting. What the ring has no room for is dropped (and counted).
void rs_audio_fake_live_write(const float *frames, uint32_t n, uint32_t channels);
// The capture is another input's from now on (iOS: a cable plugged in or out while the game runs), in the two steps
// the game sees of a device unplugged and one plugged in: away takes the device out of the system's list, where it
// still answers and runs, so the game can close it; back, once nothing has it open (rs_audio_fake_in_use), lists it
// again with the name, UID and number of channels given, each one live. The caller tells the list's listeners of both.
// back gives 0, and changes nothing, while something has it open: the game can open it again at the last moment.
void rs_audio_fake_live_away(void);
int rs_audio_fake_live_back(const char *name, const char *uid, int channels);
// How many times it has come back: what is kept of the device by its id, which stays, is another input's after one.
uint32_t rs_audio_fake_live_swaps(void);
// 1 while an I/O function is registered: the game has the device open.
int rs_audio_fake_in_use(void);

// The test input's channels, 0 when it is off. The switch is read once.
int rs_audio_fake_channels(void);
// The cables RS_AUDIO_FAKE_CABLES names, 0 when it is off. The switch is read once.
int rs_audio_fake_cables(void);
// 1 for the test input's device and stream.
static inline int rs_audio_fake_is(AudioObjectID obj) {
  return obj == RS_AUDIO_FAKE_DEV || obj == RS_AUDIO_FAKE_STREAM;
}
// 1 for a device or stream answered here, the test input's or a cable's: one with no HAL unit.
static inline int rs_audio_fake_ours(AudioObjectID obj) {
  return rs_audio_fake_is(obj) ||
         (obj >= RS_AUDIO_FAKE_CABLE_DEV(0) && obj < RS_AUDIO_FAKE_CABLE_DEV(RS_AUDIO_FAKE_MAX_CABLES));
}

#endif
