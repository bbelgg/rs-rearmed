// The Darwin layer: what the Mac game imports from macOS, answered on Linux.
//
// linux/darwin-imports.tsv classes every import. A `same` row is the host's own function and has nothing here. The
// others are functions and objects of this folder, each registered under the name the image imports it by:
//
//     int dw_pthread_key_create(unsigned long *key, void (*destructor)(void *)) { ... }
//     DW_FUNCTION("_pthread_key_create", dw_pthread_key_create);
//
// Rules:
//   - Layouts, flags and numbers are Darwin's at this boundary, the host's below it. Each function says what differs.
//   - A function that returns an error number (pthreads) returns Darwin's: DW_ERR(r).
//   - A function that fails through errno just fails: the game reads errno through __error(), which moves a set
//     host errno into a Darwin-numbered value of its own (dw_errno.c).
//   - Nothing here reaches a network.
#ifndef DW_H
#define DW_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
  const char *symbol;  // with Mach-O's underscore in front
  void *at;
} dw_entry;

// The entries are gathered by the linker: a section whose name is a C identifier gets __start_ and __stop_ symbols.
#define DW_FUNCTION(symbol, fn) \
  static dw_entry dw_function_##fn __attribute__((used, section("dw_set_functions"), aligned(8))) = {symbol, (void *)(fn)}
// DW_FUNCTION for a function that Android's build alone has. A name of its own, as the thunks' generator reads the
// registrations from the sources' text (tools/ws7/recomp/thunks/gen_thunks.py) and wants a prototype for each: one
// inside an #ifdef __ANDROID__ has none in a Linux build, whose thunks take the C library's.
#define DW_ANDROID_FUNCTION(symbol, fn) DW_FUNCTION(symbol, fn)
#define DW_DATA(symbol, object) \
  static dw_entry dw_data_##object __attribute__((used, section("dw_set_objects"), aligned(8))) = {symbol, (void *)&(object)}

void *dw_function(const char *symbol);  // NULL: the layer has none of that name
void *dw_data(const char *symbol);
const dw_entry *dw_functions(size_t *n);
const dw_entry *dw_objects(size_t *n);
void dw_init(void);  // once, before the image is bound: the objects that are made at start

// Four floats in one 16-byte vector, as Apple's vFloat and simd_float4 are: in one vector register at a call, as
// SSE's __m128 on x86-64 and NEON's float32x4_t on arm64 (dw_accelerate.c, dw_simd.c). Spelled with vector_size,
// which the recompiler's thunk prototypes read as that vector (tools/ws7/recomp/thunks/sigs.py, classify).
typedef float dw_v4f __attribute__((vector_size(16)));

// A line on stderr, `[darwin] ...`: what the layer refused or did not know. RS_DARWIN_LOG=0 turns them off.
void dw_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// A path as the game wrote it, found on a file system that tells letter cases apart (dw_file.c): PATH itself
// when it is there, else BUF with each missing part replaced by the name that differs in case alone.
const char *dw_path(const char *path, char *buf, size_t n);

// The display's modes as the shell knows them, {width, height} each, for the renderer's list (dw_display.c).
void dw_display_set_modes(const int (*modes)[2], int n);

// Where the game's sound goes (dw_audio.c). A backend is started when the game starts its audio graph, and from
// then calls RENDER on its own audio thread whenever it wants FRAMES more frames (at most 4096), which fills the
// two channels with what the game plays. Without one, a thread calls it on the clock and drops the sound.
typedef void (*dw_audio_render)(void *ctx, float *left, float *right, uint32_t frames);
#define DW_AUDIO_MAX_CHANNELS 32  // of one input device: a mixer's interface has twelve and more
// An input the backend has: a capture device as the game is to see it. The game knows the Real Tone Cable by
// "Rocksmith USB" in its name or maker.
typedef struct {
  char name[128], maker[64];  // "Rocksmith USB Guitar Adapter", "Hercules"
  char uid[192];              // the backend's own name for it, the same at every start
  char model[192];            // name and USB ids, as CoreAudio's model identifier has them; or empty
  int channels, usb;          // (channels: up to DW_AUDIO_MAX_CHANNELS)
  int card;                   // its ALSA card's number, or -1
  int device;                 // its PCM device on that card (hw:CARD,DEVICE), as the backend says; else 0
  int outputs;                // its device plays as well as records (an audio interface, not a microphone)
} dw_audio_input;
// What an open input hears: FRAMES frames, the channels interleaved, on the backend's audio thread.
typedef void (*dw_audio_capture)(void *ctx, const float *samples, uint32_t frames);
typedef struct {
  const char *name;
  int (*start)(double rate, uint32_t frames, dw_audio_render render, void *ctx);  // 0, or the silent clock is used
  void (*stop)(void);
  int (*inputs)(dw_audio_input *list, int max);  // the inputs there are now: how many (NULL: none ever)
  // An input opened: CAPTURE is called with FRAMES frames at a time. A handle for capture_stop, or NULL.
  void *(*capture_start)(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx);
  void (*capture_stop)(void *handle);
  // The input's own level control, where its hardware has one: 0 to 1 over the control's range, as CoreAudio's
  // volume scalar is. Each returns 1 when the hardware has the control (NULL: none ever).
  int (*level_get)(const dw_audio_input *input, float *level);
  int (*level_set)(const dw_audio_input *input, float level);
  // A count that goes up whenever an input may have come or gone (NULL: the backend is never told). The layer
  // looks at it a few times a second while the game listens for its device list's changes.
  unsigned (*changes)(void);
  // The calling thread made a real-time one, as the backend's own audio threads are: 0 when it is (NULL: no way).
  int (*realtime)(void);
  // 1: the game's sound engine is to render when the output asks for a buffer (RS_AUDIO_ONE_CALLBACK's default
  // here), as the server may ask for more of the game's buffers at once than the game's ring holds
  int render_when_asked;
  // 1: what an input captures is kept by the layer and handed to the game as the output asks for its sound, as its
  // captures come on a clock or a thread of their own (dw_audio.c, the hand-over); 0: as captured
  int hand_input;
  // 1 when an input's capture has ended on its own (its device gone, or failed), and capture_stop is then still owed
  // (NULL: never told). Called under the layer's lock, a few times a second: an answer at hand, no wait.
  int (*capture_ended)(void *handle);
  // The frames between a call for the game's sound and its playing, as far as they go with the size of the game's
  // buffer, were that FRAMES: as the output runs now (NULL: none does)
  uint32_t (*buffer_delay)(uint32_t frames);
} dw_audio_backend;
void dw_audio_set_backend(const dw_audio_backend *backend);
// The game's side of the output, where there is one (linux/src/audio_glue.c; none in a test of the layer alone):
// the most frames a call may ask of the game's ring, and the size the output started with.
// The calling thread real-time through the backend (dw_audio_backend.realtime): 0 when it is.
int dw_audio_thread_realtime(void);
int dw_audio_render_when_asked(void);  // the chosen backend's render_when_asked
uint32_t dw_audio_buffer_delay(uint32_t frames);  // its buffer_delay, 0 without
// 1 when the inputs are handed to their procedures on the output's thread, as the output asks (the backend's
// hand_input, unless RS_AUDIO_INPUT_HAND_OVER=0): then nothing comes of an input while the output does not run
int dw_audio_hands_input(void);
// A thread of the game that wants something done as it starts (dw_pthread.c): SPECIAL says which, by its start
// routine, and BEGINS is then called in the new thread before that routine. The audio module's engine thread
// (linux/src/audio_glue.c).
extern int (*dw_thread_special)(void *(*start)(void *));
extern void (*dw_thread_begins)(void *(*start)(void *));
extern uint32_t (*dw_audio_output_cap)(void);
extern void (*dw_audio_output_started)(uint32_t frames);
// An input is handed over as the output asks (hand_input): told as it starts (0), and with each buffer handed, when
// the newest of it came (CLOCK_MONOTONIC, ns). The input queue's reader is then to keep what a block reads, no more.
extern void (*dw_audio_input_handed)(int64_t arrived_ns);

// errno: Darwin's number for the host's, and DW_ERR for a returned one.
int dw_errno_from_host(int host);
#define DW_ERR(r) dw_errno_from_host(r)
int *dw_error(void);  // the game's __error()

// Darwin's _RuneLocale, which the image's inlined isalpha and the like read (dw_rune.c).
struct dw_rune_range {
  int nranges;
  void *ranges;
};
struct dw_rune_locale {
  char magic[8], encoding[32];
  void *sgetrune, *sputrune;
  int invalid_rune;
  uint32_t runetype[256], maplower[256], mapupper[256];
  struct dw_rune_range runetype_ext, maplower_ext, mapupper_ext;
  void *variable;
  int variable_len;
  int ncharclasses;
  void *charclasses;
};
extern struct dw_rune_locale dw_default_rune_locale;
void dw_rune_init(void);

#endif
