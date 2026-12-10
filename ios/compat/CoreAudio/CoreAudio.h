// iOS: the part of the Mac's audio hardware API (CoreAudio/AudioHardware.h, macOS only) the audio code of both
// editions uses (shims/coreaudio, win-x86/shims/audio), on the iOS audio session (rs_hal_ios.m). Found before the
// SDK's own CoreAudio/CoreAudio.h by the iOS build's include path (ios/build_lp.sh), so that code stays one source.
//
// iOS has one input and one output at a time, the session's route: here two devices, the input (a Real Tone Cable,
// an interface or the built-in microphone) and the output (the speaker, headphones, an interface), or one when a USB
// interface is both (as the Mac has it), with the Mac's properties answered from the route: name, UID, transport,
// channels (all of an interface's), sample rate, I/O buffer and latency. The selectors keep the Mac's values. The
// default devices change with the route (AVAudioSessionRouteChangeNotification), each change logged.
#ifndef RS_IOS_COREAUDIO_H
#define RS_IOS_COREAUDIO_H

#include <CoreAudio/CoreAudioTypes.h>
#include <CoreFoundation/CoreFoundation.h>

#ifdef __cplusplus
extern "C" {
#endif

// The HAL's types, as the Mac has them: every object (the system, a device, a stream) is a 32-bit id, and a property
// is found by its selector, scope and element. The iOS SDKs (26.5) have none of it: their CoreAudio holds only the
// sample types (CoreAudioTypes.h).
typedef UInt32 AudioObjectID;
typedef UInt32 AudioClassID;
typedef UInt32 AudioObjectPropertySelector;
typedef UInt32 AudioObjectPropertyScope;
typedef UInt32 AudioObjectPropertyElement;
typedef struct AudioObjectPropertyAddress {
  AudioObjectPropertySelector mSelector;
  AudioObjectPropertyScope mScope;
  AudioObjectPropertyElement mElement;
} AudioObjectPropertyAddress;
typedef AudioObjectID AudioDeviceID;
typedef AudioObjectID AudioStreamID;

// A format a stream can take, with the sample rates it takes it at.
typedef struct AudioStreamRangedDescription {
  AudioStreamBasicDescription mFormat;
  AudioValueRange mSampleRateRange;
} AudioStreamRangedDescription;

typedef OSStatus (*AudioObjectPropertyListenerProc)(AudioObjectID inObjectID, UInt32 inNumberAddresses,
                                                    const AudioObjectPropertyAddress *inAddresses, void *inClientData);

// A device's I/O function: called each cycle with the input the device took and the output it is to play.
typedef OSStatus (*AudioDeviceIOProc)(AudioObjectID dev, const AudioTimeStamp *now, const AudioBufferList *in,
                                      const AudioTimeStamp *in_time, AudioBufferList *out,
                                      const AudioTimeStamp *out_time, void *client);
typedef AudioDeviceIOProc AudioDeviceIOProcID;

// The constants the audio code uses, with the macOS SDK's values (four-character codes as the Mac's HAL has them).
// objects and classes
enum {
  kAudioDeviceClassID = 'adev',
  kAudioObjectClassID = 'aobj',
  kAudioObjectSystemObject = 1,
  kAudioObjectUnknown = 0,
  kAudioStreamClassID = 'astr',
};
// scopes and the main element
enum {
  kAudioObjectPropertyElementMain = 0,
  kAudioObjectPropertyScopeGlobal = 'glob',
  kAudioObjectPropertyScopeInput = 'inpt',
  kAudioObjectPropertyScopeOutput = 'outp',
};
// any object's properties
enum {
  kAudioObjectPropertyBaseClass = 'bcls',
  kAudioObjectPropertyClass = 'clas',
  kAudioObjectPropertyManufacturer = 'lmak',
  kAudioObjectPropertyModelName = 'lmod',
  kAudioObjectPropertyName = 'lnam',
  kAudioObjectPropertyOwnedObjects = 'ownd',
  kAudioObjectPropertyOwner = 'stdv',
};
// the system object's properties
enum {
  kAudioHardwarePropertyDefaultInputDevice = 'dIn ',
  kAudioHardwarePropertyDefaultOutputDevice = 'dOut',
  kAudioHardwarePropertyDevices = 'dev#',
  kAudioHardwarePropertyTranslateUIDToDevice = 'uidd',
};
// a device's properties
enum {
  kAudioDevicePropertyActualSampleRate = 'asrt',
  kAudioDevicePropertyAvailableNominalSampleRates = 'nsr#',
  kAudioDevicePropertyBufferFrameSize = 'fsiz',
  kAudioDevicePropertyBufferFrameSizeRange = 'fsz#',
  kAudioDevicePropertyClockDomain = 'clkd',
  kAudioDevicePropertyDeviceCanBeDefaultDevice = 'dflt',
  kAudioDevicePropertyDeviceCanBeDefaultSystemDevice = 'sflt',
  kAudioDevicePropertyDeviceIsAlive = 'livn',
  kAudioDevicePropertyDeviceIsRunning = 'goin',
  kAudioDevicePropertyDeviceIsRunningSomewhere = 'gone',
  kAudioDevicePropertyDeviceUID = 'uid ',
  kAudioDevicePropertyHogMode = 'oink',
  kAudioDevicePropertyIOCycleUsage = 'ncyc',
  kAudioDevicePropertyIOThreadOSWorkgroup = 'oswg',
  kAudioDevicePropertyIsHidden = 'hidn',
  kAudioDevicePropertyLatency = 'ltnc',
  kAudioDevicePropertyModelUID = 'muid',
  kAudioDevicePropertyNominalSampleRate = 'nsrt',
  kAudioDevicePropertyPreferredChannelsForStereo = 'dch2',
  kAudioDevicePropertyRelatedDevices = 'akin',
  kAudioDevicePropertySafetyOffset = 'saft',
  kAudioDevicePropertyStreamConfiguration = 'slay',
  kAudioDevicePropertyStreams = 'stm#',
  kAudioDevicePropertyTransportType = 'tran',
  kAudioDevicePropertyVolumeScalar = 'volm',
};
// transports
enum {
  kAudioDeviceTransportTypeAggregate = 'grup',
  kAudioDeviceTransportTypeAirPlay = 'airp',
  kAudioDeviceTransportTypeBluetooth = 'blue',
  kAudioDeviceTransportTypeBuiltIn = 'bltn',
  kAudioDeviceTransportTypeHDMI = 'hdmi',
  kAudioDeviceTransportTypeUSB = 'usb ',
  kAudioDeviceTransportTypeUnknown = 0,
  kAudioDeviceTransportTypeVirtual = 'virt',
};
// a stream's properties
enum {
  kAudioStreamPropertyAvailablePhysicalFormats = 'pfta',
  kAudioStreamPropertyAvailableVirtualFormats = 'sfma',
  kAudioStreamPropertyDirection = 'sdir',
  kAudioStreamPropertyIsActive = 'sact',
  kAudioStreamPropertyLatency = 'ltnc',
  kAudioStreamPropertyPhysicalFormat = 'pft ',
  kAudioStreamPropertyStartingChannel = 'schn',
  kAudioStreamPropertyTerminalType = 'term',
  kAudioStreamPropertyVirtualFormat = 'sfmt',
  kAudioStreamTerminalTypeLine = 'line',
};
// errors
enum {
  kAudioDeviceUnsupportedFormatError = '!dat',
  kAudioHardwareBadObjectError = '!obj',
  kAudioHardwareBadPropertySizeError = '!siz',
  kAudioHardwareIllegalOperationError = 'nope',
  kAudioHardwareUnknownPropertyError = 'who?',
  kAudioHardwareUnspecifiedError = 'what',
  kAudioHardwareUnsupportedOperationError = 'unop',
  kAudioHardwareNoError = 0,
  kAudioHardwareNotRunningError = 'stop',
};

OSStatus AudioObjectGetPropertyDataSize(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize,
                                        const void *q, UInt32 *size);
OSStatus AudioObjectGetPropertyData(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize,
                                    const void *q, UInt32 *size, void *out);
OSStatus AudioObjectSetPropertyData(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qsize,
                                    const void *q, UInt32 size, const void *in);
OSStatus AudioObjectAddPropertyListener(AudioObjectID obj, const AudioObjectPropertyAddress *a,
                                        AudioObjectPropertyListenerProc fn, void *arg);
OSStatus AudioObjectRemovePropertyListener(AudioObjectID obj, const AudioObjectPropertyAddress *a,
                                           AudioObjectPropertyListenerProc fn, void *arg);
Boolean AudioObjectHasProperty(AudioObjectID obj, const AudioObjectPropertyAddress *a);
// No device on iOS runs an I/O function (RemoteIO plays and records): these answer
// kAudioHardwareUnsupportedOperationError. The test input (rs_audio_fake.c) answers for its own device first.
OSStatus AudioDeviceCreateIOProcID(AudioObjectID dev, AudioDeviceIOProc proc, void *client, AudioDeviceIOProcID *out);
OSStatus AudioDeviceDestroyIOProcID(AudioObjectID dev, AudioDeviceIOProcID id);
OSStatus AudioDeviceStart(AudioObjectID dev, AudioDeviceIOProcID id);
OSStatus AudioDeviceStop(AudioObjectID dev, AudioDeviceIOProcID id);

// The session set up for the game (play and record, 48 kHz, a short I/O buffer), once; any of the calls above does
// it too. The app asks for the microphone before the game starts (ios/app).
void rs_hal_ios_session(void);

#ifdef __cplusplus
}
#endif
#endif
