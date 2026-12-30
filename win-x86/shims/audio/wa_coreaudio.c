// The audio layer's host on the Mac and on iPhone and iPad (wa_host.h): a stream is a HAL output unit (AUHAL; on
// iOS RemoteIO) on its device, in or out, with the shared core's ring behind it (wa_engine.c); the test input and its
// cables (rs_audio_fake.h) an I/O function on their device in place of the unit. The system's default devices and their
// changes are Core Audio's. With RS_AUDIO_ONE_CALLBACK=1 (a trial, off; on with a block smaller than the game's own) a
// render unit's callback asks the game for each piece as the device needs it, and waits for it (wa_ask.c, as on Linux).
#include <AudioToolbox/AudioToolbox.h>
#include <stdint.h>

#include "rs_audio_fake.h"
#include "rs_audio_host.h"
#include "rs_audio_input.h"
#include "wa_host.h"

// ------------------------------------------------------------------------------------------------
// Endpoints
// ------------------------------------------------------------------------------------------------
int wa_host_entries_budget(void) { return rs_audio_entries_budget(); }

int wa_default_endpoint(int flow, wa_endpoint *out) {
  AudioObjectPropertyAddress a = {flow == WA_CAPTURE ? kAudioHardwarePropertyDefaultInputDevice
                                                     : kAudioHardwarePropertyDefaultOutputDevice,
                                  kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  AudioObjectID dev = kAudioObjectUnknown;
  UInt32 sz = sizeof dev;
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, NULL, &sz, &dev) != noErr ||
      dev == kAudioObjectUnknown)
    return 0;
  return wa_fill_endpoint(dev, flow == WA_CAPTURE ? WA_CAPTURE : WA_RENDER, out);
}

static void (*g_default_fn)(void);
static OSStatus default_changed(AudioObjectID obj, UInt32 n, const AudioObjectPropertyAddress *a, void *arg) {
  (void)obj; (void)n; (void)a; (void)arg;
  g_default_fn();
  return noErr;
}
void wa_watch_default_output(void (*fn)(void)) {
  if (g_default_fn) return;
  g_default_fn = fn;
  AudioObjectPropertyAddress a = {kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal,
                                  kAudioObjectPropertyElementMain};
  AudioObjectAddPropertyListener(kAudioObjectSystemObject, &a, default_changed, NULL);
}


// ------------------------------------------------------------------------------------------------
// Streams
// ------------------------------------------------------------------------------------------------
int wa_host_applies_input(void) { return 0; }  // (the core applies the input's settings)
int wa_host_wakes_polls(void) { return wa_ask_on(); }  // (else not tried on Core Audio yet)
int wa_host_asks(void) { return wa_ask_on(); }
int wa_host_lean(void) { return wa_ask_lean(); }
uint32_t wa_host_capture_room(void) { return 0; }  // (a unit's pieces are its I/O buffer, within a period)

// An input's level is wa_com.c's own software gain here (wa_engine.h): the other two are never called.
int wa_host_input_levels(void) { return 0; }
float wa_host_level_get(const wa_endpoint *ep) {
  (void)ep;
  return 1.f;
}
void wa_host_level_set(const wa_endpoint *ep, float level) { (void)ep, (void)level; }

static OSStatus render_cb(void *ref, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts, UInt32 bus,
                          UInt32 frames, AudioBufferList *io) {
  (void)ts; (void)bus;
  wa_stream *s = ref;
  float *out = io->mBuffers[0].mData;
  uint32_t given = 0, most = s->on_ask && s->period_frames ? s->period_frames : frames;
  int64_t deadline = s->on_ask ? rs_audio_now_ns() + (int64_t)frames * 1000000000 / s->fmt.rate * 3 / 4 : 0;
  for (uint32_t done = 0; done < frames;) {
    uint32_t n = frames - done < most ? frames - done : most;
    if (s->on_ask && atomic_load_explicit(&s->fed, memory_order_relaxed)) wa_ask_piece(s, n, deadline);
    given += wa_stream_render_io(s, out + (size_t)done * s->fmt.channels, n);
    done += n;
  }
  if (s->on_ask) wa_ask_ahead(s, frames < most ? frames : most);
  if (!given && frames) *flags |= kAudioUnitRenderAction_OutputIsSilence;
  return noErr;
}

static OSStatus input_cb(void *ref, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts, UInt32 bus,
                         UInt32 frames, AudioBufferList *unused) {
  (void)unused;
  wa_stream *s = ref;
  if (frames > s->in_max) frames = s->in_max;
  AudioBufferList abl;
  abl.mNumberBuffers = 1;
  abl.mBuffers[0].mNumberChannels = s->dev_ch;
  abl.mBuffers[0].mDataByteSize = frames * s->dev_ch * sizeof(float);
  abl.mBuffers[0].mData = s->in_buf;
  if (AudioUnitRender(s->unit, flags, ts, bus, frames, &abl) == noErr) wa_stream_capture_io(s, s->in_buf, frames);
  return noErr;
}

// The test input's I/O function: its one buffer, its channels interleaved, as the unit renders a device's.
static OSStatus fake_input_cb(AudioObjectID dev, const AudioTimeStamp *now, const AudioBufferList *in,
                              const AudioTimeStamp *in_time, AudioBufferList *out, const AudioTimeStamp *out_time,
                              void *ref) {
  wa_stream *s = ref;
  if (!in || !in->mNumberBuffers || !in->mBuffers[0].mData || in->mBuffers[0].mNumberChannels != s->dev_ch)
    return noErr;
  uint32_t frames = in->mBuffers[0].mDataByteSize / (s->dev_ch * (uint32_t)sizeof(float));
  wa_stream_capture_io(s, in->mBuffers[0].mData, frames > s->in_max ? s->in_max : frames);
  return noErr;
}

// The unit made, its input side on for a capture, before the core sets the device's I/O buffer (the Mac build sets it
// at the same point, before the unit takes the device).
int wa_host_open(wa_stream *s) {
  int capture = s->ep.flow == WA_CAPTURE;
  // The test input and its cables have no unit: an I/O function, as the HAL would call one, does the input callback's
  // work.
  int fake = rs_audio_fake_ours(s->ep.dev);
  if (fake && !capture) return -1;
#if TARGET_OS_IPHONE
  // iOS: the session's route is the device (ios/compat/rs_hal_ios.m), which RemoteIO plays and records
  AudioComponentDescription d = {kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0};
#else
  AudioComponentDescription d = {kAudioUnitType_Output, kAudioUnitSubType_HALOutput, kAudioUnitManufacturer_Apple, 0,
                                 0};
#endif
  AudioComponent comp = fake ? NULL : AudioComponentFindNext(NULL, &d);
  if (!fake && (!comp || AudioComponentInstanceNew(comp, &s->unit) != noErr)) return -1;
  UInt32 one = 1, zero = 0;
  if (capture && !fake) {
    AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &one, sizeof one);
    AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &zero, sizeof zero);
  }
  return 0;
}

// The unit on its device, in the stream's format, with the stream's callback.
int wa_host_attach(wa_stream *s) {
  const wa_endpoint *ep = &s->ep;
  const wa_fmt *fmt = &s->fmt;
  int capture = ep->flow == WA_CAPTURE, fake = rs_audio_fake_ours(ep->dev);
#if !TARGET_OS_IPHONE
  AudioObjectID dev = ep->dev;
  if (!fake && AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &dev,
                                    sizeof dev) != noErr)
    return -1;
  // The unit takes the most frames it handles at a time from the device's buffer as it has it, which is still the
  // size from before the core set the stream's own: after a stream with a smaller buffer (waveIn's 32 frames, then the
  // guitar input's 128) every buffer was refused (kAudioUnitErr_TooManyFramesToProcess), and the stream ran with no
  // sound.
  UInt32 most = UNIT_MAX_FRAMES;
  if (!fake) AudioUnitSetProperty(s->unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &most,
                                  sizeof most);
#endif
  AudioStreamBasicDescription c = {0};
  c.mFormatID = kAudioFormatLinearPCM;
  c.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
  c.mFramesPerPacket = 1;
  c.mBitsPerChannel = 32;
  if (capture) {
    c.mSampleRate = s->dev_rate;  // the input side of a HAL unit does not convert rates
    c.mChannelsPerFrame = s->dev_ch;
    c.mBytesPerFrame = c.mBytesPerPacket = 4u * s->dev_ch;
    if (!fake &&
        AudioUnitSetProperty(s->unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, &c, sizeof c) != noErr)
      return -1;
    AURenderCallbackStruct cb = {input_cb, s};
    if (fake) {
      if (rs_audio_hal_io_create(ep->dev, fake_input_cb, s, &s->fake_io) != noErr) return -1;
    } else if (AudioUnitSetProperty(s->unit, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0, &cb,
                                    sizeof cb) != noErr) {
      return -1;
    }
  } else {
    c.mSampleRate = fmt->rate;
    c.mChannelsPerFrame = fmt->channels;
    c.mBytesPerFrame = c.mBytesPerPacket = 4u * fmt->channels;
    if (AudioUnitSetProperty(s->unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &c, sizeof c) !=
        noErr)
      return -1;
    AURenderCallbackStruct cb = {render_cb, s};
    if (AudioUnitSetProperty(s->unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb,
                             sizeof cb) != noErr)
      return -1;
  }
  if (!fake && AudioUnitInitialize(s->unit) != noErr) return -1;
  if (wa_host_asks()) {
    if (capture) s->taken = wa_ask_taken;
    else s->written = wa_ask_written, s->on_ask = 1;
    if (!capture) rs_audio_log("WASAPI render: \"%s\": each piece mixed as the output asks for it", ep->name);
  }
  return 0;
}

void wa_host_close(wa_stream *s) {
  if (s->fake_io) {
    rs_audio_hal_stop(s->ep.dev, s->fake_io);
    rs_audio_hal_io_destroy(s->ep.dev, s->fake_io);
  }
  if (s->unit) {
    AudioOutputUnitStop(s->unit);
    AudioUnitUninitialize(s->unit);
    AudioComponentInstanceDispose(s->unit);
  }
}

int wa_host_start(wa_stream *s) {
  if (s->on_ask) wa_ask_start(s);
  return s->fake_io ? rs_audio_hal_start(s->ep.dev, s->fake_io) : AudioOutputUnitStart(s->unit);
}

void wa_host_stop(wa_stream *s) {
  if (s->fake_io) rs_audio_hal_stop(s->ep.dev, s->fake_io);
  else AudioOutputUnitStop(s->unit);
  if (s->on_ask) wa_ask_stopped(s);
}
