// The Mac game's guitar input on iOS: the session's input through a RemoteIO unit of input only, into the test input's
// ring (shims/coreaudio/rs_audio_fake.h, its live channels). The game lists, opens and calibrates the test input's
// device as on the Mac, named after the session's input port, an entry per channel; its clock calls the game with the
// 128 frames it asks for whatever buffer RemoteIO gives, and follows RemoteIO's clock by the ring's fill. The game's
// sound has a RemoteIO unit of its own (the output swap, ios/mac/rc_ios_bind.c).
//
// It turns itself on once the session is up (rs_hal_ios.m calls start) when the microphone is allowed and the session
// has an input, unless RS_AUDIO_FAKE_INPUT is set (the test input as it says). The unit runs while the game has the
// device started, at the rate the game set; a new route with other channels starts it again. After an interruption
// or a reset of the media services both units start again (rs_hal_ios.m calls resume). Linked with the game only.
#import <AVFAudio/AVFAudio.h>
#include <AudioToolbox/AudioToolbox.h>

#include "CoreAudio/CoreAudio.h"
#include "rs_audio_fake.h"
#include "rs_audio_host.h"

void rs_audio_output_restart(int reset);  // tools/ws7/recomp/overrides/src/audio_out.c

#define MAX_FRAMES RS_AUDIO_FAKE_MAX_FRAMES

static void say(NSString *s) { fprintf(stderr, "[rs-audio] ios: %s\n", s.UTF8String); }

static dispatch_queue_t g_q;  // all of it but the callback
static AudioUnit g_unit;
static uint32_t g_rate, g_ch;  // the unit's while it runs; g_rate 0: stopped
static int g_want;             // the game has the device started, at g_want_rate
static uint32_t g_want_rate;
static float g_buf[MAX_FRAMES * RS_AUDIO_FAKE_MAX_CHANNELS];

static OSStatus input(void *arg, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *t, UInt32 bus, UInt32 n,
                      AudioBufferList *unused) {
  (void)arg, (void)bus, (void)unused;
  if (n > MAX_FRAMES) return kAudioUnitErr_TooManyFramesToProcess;
  AudioBufferList l = {1, {{g_ch, n * 4 * g_ch, g_buf}}};
  OSStatus st = AudioUnitRender(g_unit, flags, t, 1, n, &l);
  if (!st) rs_audio_fake_live_write(g_buf, n, g_ch);
  return st;
}

static uint32_t session_channels(void) {
  NSInteger n = [AVAudioSession sharedInstance].inputNumberOfChannels;
  return n < 1 ? 1 : n > RS_AUDIO_FAKE_MAX_CHANNELS ? RS_AUDIO_FAKE_MAX_CHANNELS : (uint32_t)n;
}

static void stop_unit(void) {
  if (!g_rate) return;
  AudioOutputUnitStop(g_unit);
  AudioUnitUninitialize(g_unit);
  g_rate = 0;
}

static OSStatus make_unit(void) {
  AudioComponentDescription d = {kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0};
  AudioComponent c = AudioComponentFindNext(NULL, &d);
  OSStatus st = c ? AudioComponentInstanceNew(c, &g_unit) : kAudioUnitErr_InvalidElement;
  UInt32 on = 1, off = 0, most = MAX_FRAMES;
  AURenderCallbackStruct cb = {input, NULL};
  if (!st) st = AudioUnitSetProperty(g_unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &on, 4);
  if (!st) st = AudioUnitSetProperty(g_unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &off, 4);
  if (!st) st = AudioUnitSetProperty(g_unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &most, 4);
  if (!st)
    st = AudioUnitSetProperty(g_unit, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0, &cb,
                              sizeof cb);
  if (st && g_unit) {
    AudioComponentInstanceDispose(g_unit);
    g_unit = NULL;
  }
  return st;
}

// On g_q: the unit running at the game's rate with the session's channels, if the game wants it.
static void start_unit(void) {
  uint32_t ch = session_channels();
  if (!g_want || (g_rate == g_want_rate && g_ch == ch)) return;
  stop_unit();
  OSStatus st = g_unit ? noErr : make_unit();
  // what the unit gives: interleaved floats at the game's rate (RemoteIO converts from the hardware's)
  AudioStreamBasicDescription f = {.mSampleRate = g_want_rate,
                                   .mFormatID = kAudioFormatLinearPCM,
                                   .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked,
                                   .mBytesPerPacket = 4 * ch,
                                   .mFramesPerPacket = 1,
                                   .mBytesPerFrame = 4 * ch,
                                   .mChannelsPerFrame = ch,
                                   .mBitsPerChannel = 32};
  if (!st) st = AudioUnitSetProperty(g_unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, &f, sizeof f);
  g_ch = ch;
  if (!st) st = AudioUnitInitialize(g_unit);
  if (!st && (st = AudioOutputUnitStart(g_unit))) AudioUnitUninitialize(g_unit);
  AVAudioSession *s = [AVAudioSession sharedInstance];
  NSString *port = s.currentRoute.inputs.firstObject.portName ?: @"no input";
  if (st) {
    say([NSString stringWithFormat:@"the guitar input (\"%@\") could not start: %d", port, (int)st]);
    return;
  }
  g_rate = g_want_rate;
  say([NSString stringWithFormat:@"the guitar input: \"%@\", %u ch at %u Hz through RemoteIO (the session %.0f Hz, "
                                 @"I/O %.0f frames, latency in %.1f ms)",
                                 port, ch, g_rate, s.sampleRate, s.IOBufferDuration * s.sampleRate,
                                 s.inputLatency * 1000]);
}

// From the test input as the game starts (on 1) and stops its device: never waits.
static void run(int on, uint32_t rate) {
  dispatch_async(g_q, ^{
    g_want = on;
    g_want_rate = rate;
    if (on) {
      start_unit();
    } else {
      stop_unit();
      say(@"the guitar input stopped with the game's");
    }
  });
}

static void resume(int reset) {
  // no g_q when the guitar input never started (no mic, or the test input): then there is no unit to restart
  if (g_q)
    dispatch_async(g_q, ^{
      if (reset && g_unit) {  // the old unit is gone with the media services
        g_rate = 0;
        AudioComponentInstanceDispose(g_unit);
        g_unit = NULL;
      }
      stop_unit();
      start_unit();
    });
  rs_audio_output_restart(reset);  // the game's own sound comes back whether or not the guitar input runs
}

static void start(void) {
  const char *v = getenv("RS_AUDIO_FAKE_INPUT");
  if (v && *v) {
    say(@"RS_AUDIO_FAKE_INPUT is set: the test input as it says, no guitar input");
    return;
  }
  AVAudioSession *s = [AVAudioSession sharedInstance];
  AVAudioSessionPortDescription *p = s.currentRoute.inputs.firstObject;
  if (AVAudioApplication.sharedInstance.recordPermission != AVAudioApplicationRecordPermissionGranted ||
      !s.isInputAvailable || !p) {
    say(@"no guitar input: the microphone isn't allowed, or the session has no input");
    return;
  }
  g_q = dispatch_queue_create("rs guitar input", DISPATCH_QUEUE_SERIAL);
  // the channels and the name are the route's at the start; the game lists its inputs once
  char sw[96] = "";
  for (uint32_t c = 1, n = session_channels(); c <= n; c++)
    snprintf(sw + strlen(sw), sizeof sw - strlen(sw), "%slive:%u", c > 1 ? "," : "", c);
  setenv("RS_AUDIO_FAKE_INPUT", sw, 1);
  rs_audio_fake_live_source(p.portName.UTF8String, run);
  rs_hal_ios_live(RS_AUDIO_FAKE_DEV, RS_AUDIO_INPUT_FRAMES);
  [[NSNotificationCenter defaultCenter] addObserverForName:AVAudioSessionRouteChangeNotification
                                                    object:nil
                                                     queue:nil
                                                usingBlock:^(NSNotification *n) {
                                                  (void)n;
                                                  dispatch_async(g_q, ^{ start_unit(); });
                                                }];
  say([NSString stringWithFormat:@"the guitar input is \"%@\" through the test input (%s)", p.portName, sw]);
}

static const rs_hal_ios_input_fns k_fns = {start, resume};
__attribute__((constructor)) static void put_here(void) { rs_hal_ios_input = &k_fns; }
