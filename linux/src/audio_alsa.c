// ALSA for every backend: an input's own level control, and the cards' inputs as ALSA has them.
//
// The level is what CoreAudio's volume scalar is on the Mac. The audio layer uses it for the Real Tone Cable, whose
// level the game sets itself (linux/darwin/dw_audio.c). The control is the card's capture volume (the cable's is
// "Mic", 38 steps over 18 dB), and a level from 0 to 1 is its place in the control's range of steps, as CoreAudio
// maps a USB device's. A sound server that has the device open follows the change as it follows any mixer program's.
#include <alsa/asoundlib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rsl.h"
#include "rsl_audio.h"

static snd_mixer_t *open_card(int card, snd_mixer_elem_t **capture) {
  snd_mixer_t *mixer = NULL;
  char name[24];
  snprintf(name, sizeof name, "hw:%d", card);
  if (card < 0 || snd_mixer_open(&mixer, 0) < 0) return NULL;
  if (snd_mixer_attach(mixer, name) < 0 || snd_mixer_selem_register(mixer, NULL, NULL) < 0 || snd_mixer_load(mixer) < 0) {
    snd_mixer_close(mixer);
    return NULL;
  }
  *capture = NULL;
  for (snd_mixer_elem_t *e = snd_mixer_first_elem(mixer); e && !*capture; e = snd_mixer_elem_next(e))
    if (snd_mixer_selem_is_active(e) && snd_mixer_selem_has_capture_volume(e)) *capture = e;
  if (!*capture) {
    snd_mixer_close(mixer);
    return NULL;
  }
  return mixer;
}

int rsl_alsa_level_get(int card, float *level) {
  snd_mixer_elem_t *e;
  snd_mixer_t *mixer = open_card(card, &e);
  if (!mixer) return 0;
  long lo = 0, hi = 0, v = 0;
  int ok = snd_mixer_selem_get_capture_volume_range(e, &lo, &hi) >= 0 && hi > lo &&
           snd_mixer_selem_get_capture_volume(e, SND_MIXER_SCHN_FRONT_LEFT, &v) >= 0;
  if (ok) *level = (float)(v - lo) / (float)(hi - lo);
  snd_mixer_close(mixer);
  return ok;
}

int rsl_alsa_level_set(int card, float level) {
  snd_mixer_elem_t *e;
  snd_mixer_t *mixer = open_card(card, &e);
  if (!mixer) return 0;
  long lo = 0, hi = 0;
  int ok = snd_mixer_selem_get_capture_volume_range(e, &lo, &hi) >= 0 && hi > lo;
  if (ok) {
    if (level < 0) level = 0;
    if (level > 1) level = 1;
    ok = snd_mixer_selem_set_capture_volume_all(e, lo + lroundf(level * (float)(hi - lo))) >= 0;
    if (snd_mixer_selem_has_capture_switch(e)) snd_mixer_selem_set_capture_switch_all(e, 1);
  }
  snd_mixer_close(mixer);
  return ok;
}

// --- the cards' inputs, without a sound server ---
// A card with a capture device 0 is an input of its channels: a USB card's from its stream0 (the Capture part's
// "Channels:"), else the most its device takes (asked of it, where nothing else has it open), else two. Named as its
// card is, its uid "alsa:<the card's id>", the same at every start; an input of a card that plays too is an
// interface's.
static int usb_capture_channels(int card) {
  char path[64], line[160];
  snprintf(path, sizeof path, "/proc/asound/card%d/stream0", card);
  FILE *f = fopen(path, "r");
  if (!f) return 0;
  int capture = 0, channels = 0;
  while (fgets(line, sizeof line, f)) {
    if (!strncmp(line, "Capture:", 8)) capture = 1;
    else if (!strncmp(line, "Playback:", 9)) capture = 0;
    int n;
    if (capture && sscanf(line, " Channels: %d", &n) == 1 && n > channels) channels = n;
  }
  fclose(f);
  return channels;
}

static int device_capture_channels(int card) {
  char dev[32];
  snprintf(dev, sizeof dev, "hw:%d,0", card);
  snd_pcm_t *pcm = NULL;
  if (snd_pcm_open(&pcm, dev, SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK) < 0) return 0;
  snd_pcm_hw_params_t *hw;
  snd_pcm_hw_params_alloca(&hw);
  unsigned most = 0;
  if (snd_pcm_hw_params_any(pcm, hw) < 0 || snd_pcm_hw_params_get_channels_max(hw, &most) < 0) most = 0;
  snd_pcm_close(pcm);
  return (int)most;
}

int rsl_alsa_inputs(dw_audio_input *list, int max) {
  const char *only = getenv("RS_AUDIO_ONLY_INPUT");  // (the one input listed, by a part of its uid or name)
  int n = 0;
  for (int card = -1; n < max && snd_card_next(&card) >= 0 && card >= 0;) {
    char path[64];
    snprintf(path, sizeof path, "/proc/asound/card%d/pcm0c", card);
    if (access(path, F_OK)) continue;  // (no capture device 0)
    rsl_proc_card pc;
    if (!rsl_audio_proc_card_number(card, &pc)) continue;
    dw_audio_input *in = &list[n];
    memset(in, 0, sizeof *in);
    snprintf(in->uid, sizeof in->uid, "alsa:%s", pc.id[0] ? pc.id : pc.name);
    rsl_audio_name_input(in, pc.name, pc.longname, pc.vendor, pc.product);
    if (only && *only && !strstr(in->uid, only) && !strstr(in->name, only)) continue;
    int channels = usb_capture_channels(card);
    if (channels <= 0) channels = device_capture_channels(card);
    if (channels <= 0) channels = 2;
    if (channels > DW_AUDIO_MAX_CHANNELS) channels = DW_AUDIO_MAX_CHANNELS;
    in->channels = channels;
    in->card = card;
    in->usb = pc.vendor != 0;
    snprintf(path, sizeof path, "/proc/asound/card%d/pcm0p", card);
    in->outputs = !access(path, F_OK);
    n++;
  }
  return n;
}

// Whether card CARD's input can be opened now (no other program has it: a JACK server's card cannot)
int rsl_alsa_input_free(int card) {
  char dev[32];
  snprintf(dev, sizeof dev, "hw:%d,0", card);
  snd_pcm_t *pcm = NULL;
  if (snd_pcm_open(&pcm, dev, SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK) < 0) return 0;
  snd_pcm_close(pcm);
  return 1;
}

// A count that goes up when /proc/asound/cards reads otherwise than it did (a card plugged in or out), looked at a
// few times a second while the game listens for its device list's changes
unsigned rsl_alsa_changes(void) {
  static unsigned count, last;
  static int read_once;
  FILE *f = fopen("/proc/asound/cards", "r");
  if (!f) return count;
  unsigned h = 2166136261u;  // FNV-1a of the file
  int c;
  while ((c = fgetc(f)) != EOF) h = (h ^ (unsigned)c) * 16777619u;
  fclose(f);
  if (read_once && h != last) count++;
  last = h, read_once = 1;
  return count;
}
