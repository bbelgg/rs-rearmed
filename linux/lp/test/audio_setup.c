// test_audio (win-x86/shims/audio/tests) on Linux: Learn & Play's audio layer on the Linux edition's sound, started as
// its program starts it (lp_audio_init), in folders of the test's own: an rs-rearmed home (the guitar input's
// settings file, RS_NATIVE_HOME), Learn & Play's (LP_HOME: the mark that calibration has run) and its user and game
// folders (Learn & Play's Rocksmith.ini).
//
//   (no argument)   no sound system: RS_AUDIO=silent, the output on the layer's clock and no inputs
//   --system        the sound system the Linux edition chooses (RS_AUDIO_BACKEND and the rest as they are set);
//                   with --list after it, the devices listed and nothing opened
//   --system loop SECONDS
//                   only this: the default input played straight to the default output for SECONDS, through the
//                   layer as the game's guitar and sink open them, for linux/lp_audio_test.py's measure of the delay
//   --made-up       a made-up sound system (made_up_backend.c), and after the shared test lp_audio_test_more;
//                   --made-up hand: its inputs handed over on the output's thread. With "last" at the end, only this:
//                   mixing at the last moment (RS_AUDIO_ONE_CALLBACK=1, lp_audio_last_moment)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <semaphore.h>
#include <sys/stat.h>
#include <time.h>

#include "lp_audio.h"
#include "wa_engine.h"

void lp_audio_made_up(int hand);
void lp_audio_last_moment(void);

static sem_t g_more;
static void more(void *arg) { (void)arg, sem_post(&g_more); }

// The default input to the default output for SECS: what the guitar's stream has, as it comes, into the sink's (as
// the game's sink, 256 frames in exclusive event mode); then exits
static void loop(double secs) {
  wa_endpoint in, out;
  wa_fmt fi, fo;
  if (!wa_default_endpoint(WA_CAPTURE, &in) || !wa_default_endpoint(WA_RENDER, &out)) {
    fprintf(stderr, "loop: no input or no output\n");
    exit(1);
  }
  wa_fmt_mix(1, &fi), wa_fmt_mix(2, &fo);
  wa_stream *ci = wa_stream_open(&in, &fi, 256, 256, 1), *co = wa_stream_open(&out, &fo, 256, 256, 1);
  if (!ci || !co) {
    fprintf(stderr, "loop: \"%s\" or \"%s\" did not open\n", in.name, out.name);
    exit(1);
  }
  sem_init(&g_more, 0, 0);
  wa_stream_set_notify(ci, more, NULL);
  wa_stream_info oi;
  wa_stream_info_get(co, &oi);
  if (wa_stream_start(co) || wa_stream_start(ci)) {
    fprintf(stderr, "loop: a start failed\n");
    exit(1);
  }
  printf("loop: \"%s\" to \"%s\" for %.0f s\n", in.name, out.name, secs);
  fflush(stdout);
  static float mono[256], stereo[512];
  uint64_t moved = 0, dropped = 0;
  struct timespec end, t;
  clock_gettime(CLOCK_REALTIME, &end);
  end.tv_sec += (time_t)secs;
  for (;;) {
    clock_gettime(CLOCK_REALTIME, &t);
    if (t.tv_sec > end.tv_sec || (t.tv_sec == end.tv_sec && t.tv_nsec >= end.tv_nsec)) break;
    t.tv_nsec += 10000000;
    if (t.tv_nsec >= 1000000000) t.tv_sec++, t.tv_nsec -= 1000000000;
    sem_timedwait(&g_more, &t);
    for (uint32_t n; (n = wa_capture_available(ci, 1)) > 0;) {
      n = wa_capture_peek(ci, mono, n > 256 ? 256 : n);
      wa_capture_consume(ci, n);
      for (uint32_t i = 0; i < n; i++) stereo[2 * i] = stereo[2 * i + 1] = mono[i];
      if (oi.buffer_frames - wa_render_padding(co) >= n) wa_render_write(co, stereo, n), moved += n;
      else dropped += n;
    }
  }
  printf("loop: %llu frames played, %llu dropped for want of room; %u underruns, %u frames lost at the input\n",
         (unsigned long long)moved, (unsigned long long)dropped, wa_render_underruns(co), wa_capture_overruns(ci));
  wa_stream_close(ci);
  wa_stream_close(co);
  exit(0);
}

void lp_audio_test_setup(int argc, char **argv) {
  static char root[] = "/tmp/lp-audio-test-XXXXXX";
  char dir[256];
  if (!mkdtemp(root)) {
    perror("mkdtemp");
    exit(1);
  }
  static const char *const sub[] = {"home", "learn-play", "user", "user/game", "game"};
  for (size_t i = 0; i < sizeof sub / sizeof *sub; i++) {
    snprintf(dir, sizeof dir, "%s/%s", root, sub[i]);
    mkdir(dir, 0755);
  }
  snprintf(dir, sizeof dir, "%s/home", root);
  setenv("RS_NATIVE_HOME", dir, 1);
  snprintf(dir, sizeof dir, "%s/learn-play", root);
  setenv("LP_HOME", dir, 1);
  unsetenv("RS_AUDIO_INPUT_FILE");
  int system = argc > 1 && !strcmp(argv[1], "--system");
  int made_up = argc > 1 && !strcmp(argv[1], "--made-up"), hand = made_up && argc > 2 && !strcmp(argv[2], "hand");
  int last = made_up && !strcmp(argv[argc - 1], "last");
  if (last) setenv("RS_AUDIO_ONE_CALLBACK", "1", 1);  // (else as in a player's start without it)
  else if (!system) unsetenv("RS_AUDIO_ONE_CALLBACK");
  if (!system) setenv("RS_AUDIO", "silent", 1);
  char user[256], game[256];
  snprintf(user, sizeof user, "%s/user", root);
  snprintf(game, sizeof game, "%s/game", root);
  lp_audio_init(user, game);
  if (made_up) {  // (as lp_audio_init would have chosen it)
    lp_audio_made_up(hand);
    lp_audio_use();
  }
  if (last) {
    lp_audio_last_moment();
    exit(0);
  }
  if (system && argc > 3 && !strcmp(argv[2], "loop")) loop(atof(argv[3]));
  printf("sound: %s; folders in %s\n",
         system ? "the system's" : made_up ? (hand ? "made up, inputs handed over" : "made up") : "none (RS_AUDIO=silent)",
         root);
}
