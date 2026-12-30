// The game's controller buttons by name, from a pipe in this mod's folder, and Start going on with a paused song too:
//   echo START > "$HOME/Library/Application Support/RS Re-ARMed/mods-data/remote/buttons"
// PAUSE, RESUME, LEAVE and PLAY do that with the song, whatever buttons it takes.
// "DOWN 1500" holds the button for that many milliseconds and sends it again meanwhile, as a list needs.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_button.h"
#include "rc_game.h"
#include "rc_mod.h"

RC_MOD_NEEDS(2, "1.25.0");

static const char *const NAMES[RC_BUTTON_COUNT] = {
    [RC_BUTTON_UP] = "UP", [RC_BUTTON_DOWN] = "DOWN", [RC_BUTTON_LEFT] = "LEFT", [RC_BUTTON_RIGHT] = "RIGHT",
    [RC_BUTTON_CONFIRM] = "CONFIRM", [RC_BUTTON_BACK] = "BACK", [RC_BUTTON_WEST] = "WEST", [RC_BUTTON_NORTH] = "NORTH",
    [RC_BUTTON_L1] = "L1", [RC_BUTTON_R1] = "R1", [RC_BUTTON_L2] = "L2", [RC_BUTTON_R2] = "R2",
    [RC_BUTTON_L3] = "L3", [RC_BUTTON_R3] = "R3", [RC_BUTTON_START] = "START", [RC_BUTTON_VIEW] = "VIEW",
    [RC_BUTTON_PAGE_UP] = "PAGE_UP", [RC_BUTTON_PAGE_DOWN] = "PAGE_DOWN", [RC_BUTTON_TOP] = "TOP",
    [RC_BUTTON_BOTTOM] = "BOTTOM", [RC_BUTTON_TONE_1] = "TONE_1", [RC_BUTTON_TONE_2] = "TONE_2",
    [RC_BUTTON_TONE_3] = "TONE_3", [RC_BUTTON_TONE_4] = "TONE_4",
};
static const struct { const char *name; int (*call)(void); } SONG[] = {
    {"PAUSE", rc_game_pause}, {"RESUME", rc_game_resume}, {"LEAVE", rc_game_leave_song}, {"PLAY", rc_game_play_song}};
static char path[1100];

static void press(const char *line) {
  char name[40];
  int ms = 100;
  if (sscanf(line, "%39s %d", name, &ms) < 1) return;
  for (int k = 0; k < 4; k++)
    if (!strcmp(name, SONG[k].name) && SONG[k].call()) fprintf(stderr, "[remote] no %s from here\n", name);
  for (int b = 0; b < RC_BUTTON_COUNT; b++) {
    if (strcmp(name, NAMES[b])) continue;
    for (int at = 0; at < ms; at += 100) {
      if (at == 0 || at >= 400) rc_button_send(b, 1);
      usleep(100000);
    }
    rc_button_send(b, 0);
  }
}

// (read, not fgets: a thread waiting in stdio holds its file's lock, and Learn & Play then never quits)
static void *reader(void *unused) {
  int fd = open(path, O_RDWR);  // (for writing too, so that it doesn't end when a writer goes)
  char line[80], c;
  size_t n = 0;
  while (fd >= 0 && read(fd, &c, 1) == 1) {
    if (c != '\n') {
      if (n < sizeof line - 1) line[n++] = c;
      continue;
    }
    line[n] = 0, n = 0;
    press(line);
  }
  return NULL;
}

// Start doesn't leave the game's pause menu by itself: there it is Back. Not the Start still held from pausing the song
static int on_button(const rc_button_event *e, void *user) {
  rc_game_state s = {.size = sizeof s};
  if (e->button != RC_BUTTON_START || !e->down || e->repeat) return 0;
  if (rc_game_get(&s) || !strstr(s.menu, "_Pause")) return 0;
  rc_button_send(RC_BUTTON_BACK, 1);
  rc_button_send(RC_BUTTON_BACK, 0);
  return 1;
}

__attribute__((constructor)) static void init(void) {
  char dir[1000];
  pthread_t t;
  if (rc_button_on(on_button, NULL) || rc_mod_dir(dir, sizeof dir)) return;
  rc_game_can_control();  // (without it the four words do nothing, and say so)
  snprintf(path, sizeof path, "%s/buttons", dir);
  if (mkfifo(path, 0600) && errno != EEXIST) return;
  if (!pthread_create(&t, NULL, reader, NULL)) pthread_detach(t);
}
