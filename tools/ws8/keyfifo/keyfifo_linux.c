// keyfifo.m for Linux: keys for a running game from a FIFO, for test runs of either game, the display's or none. It takes
// the same commands and names, and it is a mod, as nothing is inserted into the program there:
//
//   tools/ws8/keyfifo/build.sh OUTDIR                     (needs SDL 3's headers, as `make -C linux all` does)
//   RS_KEY_FIFO=/path/fifo RS_MODS_PATH=OUTDIR/keyfifo.so <the game's start>       or OUTDIR/keyfifo.so in <home>/mods/
//
// One command a line:
//   key NAME [MS]      press and hold for MS ms (default 120). NAME: return esc delete fwddelete tab space up down left
//                      right shift ctrl alt cmd (lpshift and lpctrl are the same here), one letter or digit, / or -
//   down NAME, up NAME a key held over other commands (a modifier)
//   text STRING [MS]   each character of STRING, MS ms between them (default 1500: the song search drops faster ones)
//   click X Y          a left click at X, Y in the window, in its own units from the top left
//   quit               the window's close button
//   front              the window raised (a run without a display has the keyboard as it is)
// Lines are logged to stderr as "keyfifo: ...". The keys are SDL's own events, so nothing else on the PC gets them, and
// the game takes them as it takes a keyboard's.
#include <SDL3/SDL.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_mod.h"

static const struct { const char *name; SDL_Scancode code; SDL_Keymod mod; } keys[] = {
    {"return", SDL_SCANCODE_RETURN, 0},    {"esc", SDL_SCANCODE_ESCAPE, 0},  {"delete", SDL_SCANCODE_BACKSPACE, 0},
    {"fwddelete", SDL_SCANCODE_DELETE, 0}, {"tab", SDL_SCANCODE_TAB, 0},     {"space", SDL_SCANCODE_SPACE, 0},
    {"up", SDL_SCANCODE_UP, 0},            {"down", SDL_SCANCODE_DOWN, 0},   {"left", SDL_SCANCODE_LEFT, 0},
    {"right", SDL_SCANCODE_RIGHT, 0},      {"/", SDL_SCANCODE_SLASH, 0},     {"-", SDL_SCANCODE_MINUS, 0},
    {"shift", SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT},   {"lpshift", SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT},
    {"ctrl", SDL_SCANCODE_LCTRL, SDL_KMOD_LCTRL},      {"lpctrl", SDL_SCANCODE_LCTRL, SDL_KMOD_LCTRL},
    {"alt", SDL_SCANCODE_LALT, SDL_KMOD_LALT},         {"cmd", SDL_SCANCODE_LGUI, SDL_KMOD_LGUI},
};

static SDL_Window *game_window(void) {
  int n = 0;
  SDL_Window **all = SDL_GetWindows(&n), *w = all && n ? all[0] : NULL;
  SDL_free(all);
  return w;
}

// NAME going down or up; 0 for a name there is no key of
static int send_key(const char *name, int down) {
  static SDL_Keymod held;
  SDL_Scancode code = SDL_SCANCODE_UNKNOWN;
  SDL_Keymod mod = 0;
  for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
    if (!strcmp(keys[i].name, name)) code = keys[i].code, mod = keys[i].mod;
  char c = name[0] && !name[1] ? name[0] : 0;
  if (c >= 'a' && c <= 'z') code = (SDL_Scancode)(SDL_SCANCODE_A + (c - 'a'));
  if (c >= '1' && c <= '9') code = (SDL_Scancode)(SDL_SCANCODE_1 + (c - '1'));
  if (c == '0') code = SDL_SCANCODE_0;
  if (code == SDL_SCANCODE_UNKNOWN) {
    fprintf(stderr, "keyfifo: no key \"%s\"\n", name);
    return 0;
  }
  held = down ? held | mod : held & ~mod;
  SDL_Window *w = game_window();
  if (!w) fprintf(stderr, "keyfifo: no window\n");
  SDL_Event e;
  SDL_zero(e);  // (= {0} clears a union's first member alone, and a key then came as a repeat, which the games ignore)
  e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  e.key.timestamp = SDL_GetTicksNS();
  e.key.windowID = w ? SDL_GetWindowID(w) : 0;
  e.key.scancode = code;
  e.key.mod = held;
  e.key.key = SDL_GetKeyFromScancode(code, held, false);
  e.key.down = down;
  SDL_PushEvent(&e);
  return 1;
}

static void press(const char *name, int ms) {
  if (!send_key(name, 1)) return;
  fprintf(stderr, "keyfifo: key %s\n", name);
  usleep((useconds_t)ms * 1000);
  send_key(name, 0);
}

static void click(float x, float y) {
  fprintf(stderr, "keyfifo: click %.0f %.0f\n", x, y);
  SDL_Window *w = game_window();
  if (!w) return;
  for (int i = 0; i < 2; i++) {
    SDL_Event e;
    SDL_zero(e);
    e.type = i ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.timestamp = SDL_GetTicksNS();
    e.button.windowID = SDL_GetWindowID(w);
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = !i;
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    SDL_PushEvent(&e);
    usleep(120000);
  }
}

static void raise_window(void *user) {
  (void)user;
  if (game_window()) SDL_RaiseWindow(game_window());
}

static void run_line(char *line) {
  char name[256];
  int ms = 0, n;
  float x, y;
  line[strcspn(line, "\r\n")] = 0;
  if ((n = sscanf(line, "key %255s %d", name, &ms)) >= 1) press(name, n == 2 ? ms : 120);
  else if (sscanf(line, "down %255s", name) == 1) send_key(name, 1);
  else if (sscanf(line, "up %255s", name) == 1) send_key(name, 0);
  else if ((n = sscanf(line, "text %255s %d", name, &ms)) >= 1) {
    for (char *c = name; *c; c++) {
      char one[2] = {*c, 0};
      press(one, 120);
      usleep((useconds_t)(n == 2 ? ms : 1500) * 1000);
    }
  } else if (sscanf(line, "click %f %f", &x, &y) == 2) click(x, y);
  else if (!strcmp(line, "quit")) {
    fprintf(stderr, "keyfifo: quit\n");
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
  } else if (!strcmp(line, "front")) {
    fprintf(stderr, "keyfifo: front\n");
    SDL_RunOnMainThread(raise_window, NULL, false);
  } else if (*line) fprintf(stderr, "keyfifo: what is \"%s\"?\n", line);
}

static void *reader(void *arg) {
  // read and write, so that a writer's close is no end of file
  int fd = open((const char *)arg, O_RDWR | O_CLOEXEC);
  char line[512];
  size_t n = 0;
  for (char c; fd >= 0 && read(fd, &c, 1) == 1;) {
    if (c == '\n' || n == sizeof line - 1) {
      line[n] = 0;
      n = 0;
      run_line(line);
    } else {
      line[n++] = c;
    }
  }
  return NULL;
}

__attribute__((constructor)) static void keyfifo_start(void) {
  const char *path = getenv("RS_KEY_FIFO");
  if (!path || !*path) return;
  mkfifo(path, 0600);
  pthread_t t;
  pthread_create(&t, NULL, reader, strdup(path));
  pthread_detach(t);
  fprintf(stderr, "keyfifo: keys from %s\n", path);
}
