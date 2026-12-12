// The game's sound on Linux: the backends of the Darwin layer's audio graph (linux/darwin/dw.h's dw_audio_backend).
//
// Each sound server's backend is a module of its own beside the program, linked to that server's library alone, so a
// system without the library has the others: libRSAudioPipeWire.so (audio_pipewire.c), libRSAudioJack.so
// (audio_jack.c), libRSAudioPulse.so (audio_pulse.c). ALSA's is the program's (audio_exclusive.c): the cards opened
// directly, where no server answers, and for exclusive mode on any system. audio_select.c chooses (RS_AUDIO_BACKEND).
#ifndef RSL_AUDIO_H
#define RSL_AUDIO_H

#include "dw.h"

// --- a module: what each one exports ---
// 1 when its server answers now (asked without starting one)
typedef int (*rsl_audio_running_fn)(void);
// Its backend
typedef const dw_audio_backend *(*rsl_audio_backend_fn)(void);
#define RSL_AUDIO_RUNNING "rs_audio_module_running"
#define RSL_AUDIO_BACKEND "rs_audio_module_backend"

// --- the program's, for every backend (audio_common.c) ---
int rsl_audio_realtime(void);  // the calling thread real-time: 0 when it is
typedef struct {
  int number;
  char id[32];                    // its short id ("Adapter")
  char name[128], longname[256];  // "Rocksmith USB Guitar Adapter", "Hercules Rocksmith USB Guitar Adapter at usb-..."
  unsigned vendor, product;       // 0 when not a USB card
} rsl_proc_card;
// The card whose name's words are all in DESCRIPTION, or card NUMBER, from /proc/asound: 1 when found
int rsl_audio_proc_card(const char *description, rsl_proc_card *out);
int rsl_audio_proc_card_number(int number, rsl_proc_card *out);
// IN's name, maker and model from its card's (or the server's) NAME and LONGNAME and its USB ids (0 without):
// IN's uid set first, its fallback for a name
void rsl_audio_name_input(dw_audio_input *in, const char *name, const char *longname, unsigned vendor, unsigned product);

// --- ALSA (audio_alsa.c) ---
// The cards' inputs as ALSA has them: a card that records is an input of its channels
int rsl_alsa_inputs(dw_audio_input *list, int max);
unsigned rsl_alsa_changes(void);  // a count that goes up when a card comes or goes
int rsl_alsa_input_free(int card);  // 1 when the card's input can be opened now (no other program has it)
// A card's capture level, 0 to 1 over its control's range: 1 when the card has the control
int rsl_alsa_level_get(int card, float *level);
int rsl_alsa_level_set(int card, float level);

// --- ALSA's backend (audio_exclusive.c) ---
// The cards opened through ALSA. With SERVER, exclusive mode: the cards the game uses taken from the server for the
// game alone (the device reservation), the server keeping its device list and what cannot be had for itself. Without,
// every card through ALSA, the list ALSA's.
const dw_audio_backend *rsl_audio_alsa(const dw_audio_backend *server, int exclusive);
// An input read straight from its ALSA card (a backend whose server does not have the card: JACK's), or NULL
void *rsl_alsa_capture_start(const dw_audio_input *input, double rate, uint32_t frames, dw_audio_capture capture, void *ctx);
void rsl_alsa_capture_stop(void *handle);
int rsl_alsa_capture_ended(void *handle);  // its card's reader stopped on its own (pulled out, or failed)

// --- the choice (audio_select.c) ---
// The game's sound from the next start of its audio graph: RS_AUDIO_BACKEND's (pipewire, jack, pulse, alsa), else
// the first server that answers of PipeWire, JACK and PulseAudio, else ALSA; with exclusive mode, ALSA over it.
void rsl_audio_choose(void);

#endif
