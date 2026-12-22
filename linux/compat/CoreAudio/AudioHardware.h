// Core Audio's hardware names for the project's shared audio code on Linux: what Learn & Play's audio layer
// (win-x86/shims/audio/wa_engine.c) names when it asks the hardware through the shared policy's calls
// (rs_audio_host.h), which the Darwin layer answers (linux/darwin/dw_audio.c). Apple's values, as on the Mac, where
// this header is a part of CoreAudio.h. Apart from compat's CoreAudio.h, which the Darwin layer includes with its
// own noErr.
#ifndef RS_COMPAT_AUDIOHARDWARE_H
#define RS_COMPAT_AUDIOHARDWARE_H

#include <CoreAudio/CoreAudio.h>

typedef double Float64;
typedef uint32_t AudioStreamID;
typedef long CFIndex;
typedef struct {
  Float64 mMinimum, mMaximum;
} AudioValueRange;

enum {
  noErr = 0,
  kAudioObjectUnknown = 0,
  kAudioObjectSystemObject = 1,
  kAudioObjectPropertyScopeGlobal = RS_FOURCC('g', 'l', 'o', 'b'),
  kAudioObjectPropertyScopeOutput = RS_FOURCC('o', 'u', 't', 'p'),
  kAudioObjectPropertyElementMain = 0,
  kAudioObjectPropertyName = RS_FOURCC('l', 'n', 'a', 'm'),
  kAudioHardwarePropertyDevices = RS_FOURCC('d', 'e', 'v', '#'),
  kAudioHardwarePropertyDefaultInputDevice = RS_FOURCC('d', 'I', 'n', ' '),
  kAudioHardwarePropertyDefaultOutputDevice = RS_FOURCC('d', 'O', 'u', 't'),
  kAudioDevicePropertyDeviceUID = RS_FOURCC('u', 'i', 'd', ' '),
  kAudioDevicePropertyNominalSampleRate = RS_FOURCC('n', 's', 'r', 't'),
  kAudioDevicePropertyBufferFrameSize = RS_FOURCC('f', 's', 'i', 'z'),
  kAudioDevicePropertyBufferFrameSizeRange = RS_FOURCC('f', 's', 'z', '#'),
  kAudioDevicePropertyLatency = RS_FOURCC('l', 't', 'n', 'c'),
  kAudioDevicePropertySafetyOffset = RS_FOURCC('s', 'a', 'f', 't'),
  kAudioDevicePropertyStreams = RS_FOURCC('s', 't', 'm', '#'),
  kAudioDevicePropertyStreamConfiguration = RS_FOURCC('s', 'l', 'a', 'y'),
  kAudioDevicePropertyVolumeScalar = RS_FOURCC('v', 'o', 'l', 'm'),
  kAudioStreamPropertyLatency = RS_FOURCC('l', 't', 'n', 'c'),
  kAudioDeviceTransportTypeUSB = RS_FOURCC('u', 's', 'b', ' '),
};

#endif
