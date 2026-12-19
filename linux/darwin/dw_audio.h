// The Darwin layer's Core Audio (dw_audio.c): the types its calls take, in Core Audio's layouts, and the calls, by
// the layer's own names. The Mac game reaches them through its imports (DW_FUNCTION); the program's own code (the
// Learn & Play edition's audio host, linux/lp/lp_audio.c) calls them by these names. dw_audio.c includes this, so the
// compiler holds the two to each other. The names are exported as they were: rearmed-mods' Linux build finds some of
// them in the process by name.
#ifndef DW_AUDIO_H
#define DW_AUDIO_H

#include <stdint.h>

typedef struct {  // AudioObjectPropertyAddress
  uint32_t selector, scope, element;
} prop_address;

typedef struct {  // AudioStreamBasicDescription, 40 bytes
  double rate;
  uint32_t format, flags, bytes_per_packet, frames_per_packet, bytes_per_frame, channels, bits, reserved;
} stream_format;

typedef struct {  // AudioBuffer
  uint32_t channels, bytes;
  void *data;
} audio_buffer;

typedef struct {  // AudioBufferList with room for 8 buffers
  uint32_t count;
  audio_buffer buffers[8];
} buffer_list;

typedef struct {  // AudioTimeStamp, 64 bytes
  double sample_time;
  uint64_t host_time;
  double rate_scalar;
  uint64_t word_clock;
  uint8_t smpte[24];
  uint32_t flags, reserved;
} time_stamp;
_Static_assert(sizeof(stream_format) == 40 && sizeof(time_stamp) == 64 && sizeof(audio_buffer) == 16, "CoreAudio's layouts");

typedef struct {  // AudioComponentDescription
  uint32_t type, subtype, manufacturer, flags, mask;
} component;

// A graph's input callback (AURenderCallback) and what sets one (AURenderCallbackStruct)
typedef int (*render_proc)(void *ref, uint32_t *flags, const time_stamp *when, uint32_t bus, uint32_t frames, buffer_list *data);
typedef struct {
  render_proc proc;
  void *ref;
} render_callback;

// The layer's devices: the one output, and the inputs' entries, each a device of its own from DW_AUDIO_INPUT_FIRST on,
// DW_AUDIO_INPUTS of them at most in a run (the system object is 1)
#define DW_AUDIO_OUTPUT 0x101u
#define DW_AUDIO_INPUT_FIRST 0x110u
#define DW_AUDIO_INPUTS 32

typedef struct graph graph;  // an AUGraph
typedef struct unit unit;    // a unit of one (AudioUnit)

// The hardware: the system object (1), its devices and their streams
int dw_AudioObjectGetPropertyData(uint32_t obj, const prop_address *a, uint32_t qsize, const void *q, uint32_t *size, void *out);
int dw_AudioObjectGetPropertyDataSize(uint32_t obj, const prop_address *a, uint32_t qsize, const void *q, uint32_t *size);
unsigned char dw_AudioObjectHasProperty(uint32_t obj, const prop_address *a);
int dw_AudioObjectSetPropertyData(uint32_t obj, const prop_address *a, uint32_t qsize, const void *q, uint32_t size, const void *in);
// A listener (AudioObjectPropertyListenerProc). The game's callbacks have their own types, as Core Audio's
// prototypes have them, not void *: where the game is translated (arm64), its thunks take the types from these
// declarations, and hand a function pointer over as a trampoline the native code can call.
typedef int (*listener_proc)(uint32_t object, uint32_t count, const prop_address *addresses, void *client);
int dw_AudioObjectAddPropertyListener(uint32_t obj, const prop_address *a, listener_proc proc, void *client);
int dw_AudioObjectRemovePropertyListener(uint32_t obj, const prop_address *a, listener_proc proc, void *client);

// An input device's I/O procedure (AudioDeviceIOProc), one on each device; its id (AudioDeviceIOProcID) is the
// procedure
typedef int (*io_proc)(uint32_t device, const void *now, const void *input, const void *input_time, void *output,
                       const void *output_time, void *client);
int dw_AudioDeviceCreateIOProcID(uint32_t device, io_proc proc, void *client, io_proc *id);
int dw_AudioDeviceDestroyIOProcID(uint32_t device, io_proc id);
int dw_AudioDeviceStart(uint32_t device, io_proc id);
int dw_AudioDeviceStop(uint32_t device, io_proc id);

// The graph, into the one output device
int dw_NewAUGraph(graph **out);
int dw_DisposeAUGraph(graph *g);
int dw_AUGraphAddNode(graph *g, const component *desc, int32_t *node);
int dw_AUGraphNodeInfo(graph *g, int32_t node, component *desc, unit **out);
int dw_AUGraphOpen(graph *g);
int dw_AUGraphClose(graph *g);
int dw_AUGraphInitialize(graph *g);
int dw_AUGraphConnectNodeInput(graph *g, int32_t from, uint32_t output, int32_t to, uint32_t input);
int dw_AUGraphSetNodeInputCallback(graph *g, int32_t node, uint32_t input, const render_callback *cb);
int dw_AUGraphStart(graph *g);
int dw_AUGraphStop(graph *g);
int dw_AudioUnitSetProperty(unit *u, uint32_t id, uint32_t scope, uint32_t element, const void *data, uint32_t size);
int dw_AudioUnitSetParameter(unit *u, uint32_t id, uint32_t scope, uint32_t element, float value, uint32_t offset);
int dw_AudioUnitUninitialize(unit *u);
int dw_AudioOutputUnitStop(unit *u);

#endif
