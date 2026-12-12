// Which sound system the game's sound goes through (rsl_audio.h): RS_AUDIO_BACKEND (the installer's Sound system),
// else the first that answers of PipeWire, JACK and PulseAudio, else ALSA itself.
//
//   pipewire   PipeWire: the least delay on a desktop (its Pro Audio profile), every card shared. Recommended.
//   jack       a JACK server: its own low delay; the cards it does not have (the Real Tone Cable, mostly) read
//              through ALSA beside it.
//   pulse      PulseAudio: every card shared, with more delay than the others.
//   alsa       no sound server: the game opens the cards itself, and other programs have no sound on them while it
//              runs.
//   auto       (or unset) the first of these that answers.
//
// Each server's backend is a module beside the program (libRSAudio<name>.so), so a system without the server's
// library still starts the game. Exclusive mode (RS_AUDIO_EXCLUSIVE, Rocksmith.ini's ExclusiveMode) puts ALSA over
// whichever answered, as the Windows game's exclusive mode has the card to itself.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "rsl.h"
#include "rsl_audio.h"

static const struct {
  const char *key, *name, *library;
} k_servers[] = {
    {"pipewire", "PipeWire", "libRSAudioPipeWire.so"},
    {"jack", "JACK", "libRSAudioJack.so"},
    {"pulse", "PulseAudio", "libRSAudioPulse.so"},
};
#define NSERVERS (int)(sizeof k_servers / sizeof *k_servers)

// Server I's backend when it answers now; NULL when its module or its library is not here, or it does not answer
static const dw_audio_backend *server(int i, int say) {
  char exe[4096], path[4200];
  ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  if (n <= 0) return NULL;
  exe[n] = 0;
  char *slash = strrchr(exe, '/');
  if (slash) *slash = 0;
  snprintf(path, sizeof path, "%s/%s", exe, k_servers[i].library);
  void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    if (say) fprintf(stderr, "[audio] %s is not to be had here: %s\n", k_servers[i].name, dlerror());
    return NULL;
  }
  rsl_audio_running_fn running = (rsl_audio_running_fn)dlsym(lib, RSL_AUDIO_RUNNING);
  rsl_audio_backend_fn backend = (rsl_audio_backend_fn)dlsym(lib, RSL_AUDIO_BACKEND);
  if (running && backend && running()) return backend();
  if (say) fprintf(stderr, "[audio] %s does not answer here\n", k_servers[i].name);
  return NULL;  // (left loaded: a server's library may not be unloaded and loaded again in one process)
}

void rsl_audio_choose(void) {
  const char *want = getenv("RS_AUDIO_BACKEND");
  const dw_audio_backend *chosen = NULL;
  int asked = -1, alsa = want && !strcasecmp(want, "alsa");
  for (int i = 0; want && i < NSERVERS; i++)
    if (!strcasecmp(want, k_servers[i].key)) asked = i;
  if (want && *want && strcasecmp(want, "auto") && asked < 0 && !alsa)
    fprintf(stderr, "[audio] RS_AUDIO_BACKEND=%s is none of pipewire, jack, pulse, alsa and auto: the first that answers\n", want);
  if (asked >= 0 && !(chosen = server(asked, 1)))
    fprintf(stderr, "[audio] RS_AUDIO_BACKEND=%s: %s did not answer, so the first that does\n", want, k_servers[asked].name);
  for (int i = 0; !chosen && !alsa && i < NSERVERS; i++) chosen = server(i, getenv("RS_AUDIO_LOG") != NULL);
  int exclusive = rsl_audio_exclusive_wanted();
  if (chosen) {
    fprintf(stderr, "[audio] sound through %s%s\n", chosen->name,
            !strcmp(chosen->name, "PipeWire") ? ""
            : !strcmp(chosen->name, "JACK")   ? " (its own buffer size; the cards it does not have through ALSA)"
                                              : ": it works, with more delay than PipeWire, which is recommended");
    dw_audio_set_backend(exclusive ? rsl_audio_alsa(chosen, 1) : chosen);
    return;
  }
  if (!alsa)
    fprintf(stderr, "[audio] no sound server answered (PipeWire, JACK, PulseAudio): the game opens the sound cards "
            "itself through ALSA, and other programs have no sound on them while it runs\n");
  else
    fprintf(stderr, "[audio] sound through ALSA (RS_AUDIO_BACKEND=alsa): the game opens the sound cards itself\n");
  dw_audio_set_backend(rsl_audio_alsa(NULL, exclusive));
}
