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
// it too. A USB input (a cable, an interface) is taken over the built-in microphone whenever it is plugged in. The app
// asks for the microphone before the game starts (ios/app). An interruption (a call, Siri) and a reset of the media
// services are followed here: when one ends the session is made active again (set up again after a reset) and the
// input below resumed.
void rs_hal_ios_session(void);
// The app back in the foreground: an interruption that ended while it slept is ended here, and a USB input plugged in
// meanwhile is taken.
void rs_hal_ios_foreground(void);

// The Mac game's guitar input (rs_audio_live_ios.m) puts itself here when the app has it: start once the session is
// up, resume once an interruption (0) or a media services reset (1) is over and the session active again, foreground
// when the app is back from the background without either. Learn & Play's app has none: its input is a RemoteIO unit
// of its own (win-x86/shims/audio/wa_engine.c).
typedef struct {
  void (*start)(void);
  void (*resume)(int reset);
  void (*foreground)(void);
} rs_hal_ios_input_fns;
extern const rs_hal_ios_input_fns *rs_hal_ios_input;
// The session's input is the test input's device dev (shims/coreaudio/rs_audio_fake.h) and no device of its own,
// and the session's I/O buffer is held at frames for it: what the output asks is logged and left.
void rs_hal_ios_live(AudioObjectID dev, UInt32 frames);
// The device list changed other than by the route (the test input's device left it or is back): its listeners hear.
void rs_hal_ios_devices_changed(void);

#ifdef __cplusplus
}
#endif
#endif
