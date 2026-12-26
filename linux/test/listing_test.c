// Exclusive mode's device list (src/audio_exclusive.c) asked for by several threads at once, as the watch for new
// devices and the start of the output do: the sound server's own listing is made for one at a time (PipeWire's and
// PulseAudio's keep their state in one place). With a made-up server, and no sound card.
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>

#include "rsl_audio.h"

static atomic_int g_in, g_together, g_listings;

static int inputs(dw_audio_input *list, int max) {
  (void)list, (void)max;
  if (atomic_fetch_add(&g_in, 1)) atomic_fetch_add(&g_together, 1);
  nanosleep(&(struct timespec){0, 200000}, NULL);
  atomic_fetch_add(&g_listings, 1);
  atomic_fetch_sub(&g_in, 1);
  return 0;
}
static const dw_audio_backend k_server = {.name = "a made-up server", .inputs = inputs};
static const dw_audio_backend *g_exclusive;

static void *ask(void *arg) {
  dw_audio_input list[4];
  for (int i = 0; i < 100; i++) g_exclusive->inputs(list, 4);
  return arg;
}

int main(void) {
  pthread_t t[4];
  g_exclusive = rsl_audio_alsa(&k_server, 1);
  for (int i = 0; i < 4; i++) pthread_create(&t[i], NULL, ask, NULL);
  for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
  int bad = atomic_load(&g_together);
  printf("exclusive mode's device list: %d listings of 4 threads, %d of them during another: %s\n",
         atomic_load(&g_listings), bad, bad ? "FAILED" : "ok");
  return bad != 0;
}
