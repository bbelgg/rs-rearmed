// Pausing the song, going on with it, starting and leaving it, and the game's window in front, for the mods
// (runtime/rc_game.h). One source for every edition, built as a mod is. Nothing is hooked before a mod asks.
//
// Each is what the player does: the game's own buttons (mod_buttons.c), pressed as its screens come. What is asked for
// is kept, and each frame does the next step of it, until the game's state (game_state.c) says it is done.
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <objc/message.h>
#endif

#include "mod_buttons.h"
#include "mod_settings.h"
#include "rc_button.h"
#include "rc_game.h"
#include "rc_mod.h"
#include "rc_who.h"

#define SONG_PAGE "LearnASong_SongOptions"
enum { NOTHING, PAUSE, RESUME, LEAVE, PLAY };
static const char *const WORDS[] = {"", "pause", "go on with", "leave", "play"};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { int what, then; uint32_t turn; } g_ask;  // under g_lock; turn: a new one was asked for
static int g_ready;                                      // 1, or -1 when this game can't
static int g_front = -1, g_opened;                       // g_front: -1 before the game was told
double rs_game_clock(void);                              // game_state.c

// --- the window ------------------------------------------------------------------------------------------------------
#if defined(__APPLE__) && !TARGET_OS_IPHONE
// By name: Learn & Play's program and the tests aren't all linked to AppKit
static void *objc(const char *name) { return dlsym(RTLD_DEFAULT, name); }
static id application(void) {
  Class (*named)(const char *) = (Class(*)(const char *))objc("objc_getClass");
  SEL (*sel)(const char *) = (SEL(*)(const char *))objc("sel_registerName");
  Class c = named && sel ? named("NSApplication") : NULL;
  return c ? ((id(*)(Class, SEL))objc("objc_msgSend"))(c, sel("sharedApplication")) : NULL;
}
static void activate(void *app) {  // on the main thread
#define SEND(ret, ...) ((ret(*)(id, SEL, ##__VA_ARGS__))objc("objc_msgSend"))
#define NAMED(name) ((SEL(*)(const char *))objc("sel_registerName"))(name)
  id windows = SEND(id)((id)app, NAMED("windows"));
  const unsigned long n = windows ? SEND(unsigned long)(windows, NAMED("count")) : 0;
  for (unsigned long k = 0; k < n; k++) {  // activating leaves a window that is in the Dock there
    id w = SEND(id, unsigned long)(windows, NAMED("objectAtIndex:"), k);
    if (SEND(BOOL)(w, NAMED("isMiniaturized"))) SEND(void, id)(w, NAMED("deminiaturize:"), NULL);
  }
  SEND(void, BOOL)((id)app, NAMED("activateIgnoringOtherApps:"), 1);
}
static int active(void) {
  id app = application();
  return !app || ((BOOL(*)(id, SEL))objc("objc_msgSend"))(app, ((SEL(*)(const char *))objc("sel_registerName"))("isActive"));
}
__attribute__((weak)) int rs_window_raise(void) {
  id app = application();
  if (!app) return -1;
  dispatch_async_f(dispatch_get_main_queue(), (void *)app, activate);
  return 0;
}
#else
static int active(void) { return 1; }
__attribute__((weak)) int rs_window_raise(void) { return -1; }  // Linux has its own (linux/src/sdl_screen.c)
#endif

static int on_focus(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  __atomic_store_n(&g_front, (OV_I32(a) & 0xff) != 0, __ATOMIC_RELAXED);
  return 0;
}
int rc_game_in_front(void) {
  const int front = __atomic_load_n(&g_front, __ATOMIC_RELAXED);
  return front < 0 ? active() : front;
}
int rc_game_to_front(void) { return g_ready <= 0 ? -1 : rs_window_raise(); }

// --- the steps -------------------------------------------------------------------------------------------------------
static int ends(const char *s, const char *with) {
  const size_t n = strlen(s), k = strlen(with);
  return n >= k && !strcmp(s + n - k, with);
}
// The song's page has a button chosen: what it leads to comes 15 to 30 s later, with the page up until then
static double g_opened_at;  // the game's thread; 0 when nothing was
static int on_open(rc_ctx *c, void *user) {
  (void)c, (void)user;
  g_opened_at = rs_game_clock();
  __atomic_store_n(&g_opened, 1, __ATOMIC_RELAXED);
  return 0;
}

static void on_frame(const rc_game_event *e, void *user) {
  (void)user;
  static uint32_t turn;
  static double until, next, raised, leaving;  // next and leaving outlast what was asked: the last press may still work
  static int down = -1, moved;
  static char menu[64];
  const double t = rs_game_clock();
  if (down >= 0) {  // a press is let go in the next frame, or the game could miss it
    rs_button_to_game(down, 0), down = -1;
    return;
  }
  if (strcmp(menu, e->menu)) {  // a screen that has just come takes no button yet
    snprintf(menu, sizeof menu, "%s", e->menu), next = t + 0.6, moved = 0;
  }
  const int page = !strcmp(menu, SONG_PAGE), pause = ends(menu, "_Pause"), game = ends(menu, "_Game");
  if (page) leaving = 0;
  if (g_opened && (!page || t - g_opened_at > 60)) __atomic_store_n(&g_opened, 0, __ATOMIC_RELAXED);
  pthread_mutex_lock(&g_lock);
  const int what = g_ask.what, fresh = turn != g_ask.turn;
  turn = g_ask.turn;
  pthread_mutex_unlock(&g_lock);
  if (!what) return;
  if (fresh) until = t + 30, raised = 0, moved = 0;
  rc_game_state s = {.size = sizeof s};
  if (rc_game_get(&s)) return;
  // (the sound stops and starts a while after the press: so the screen counts too, and not before the press had its time)
  const int done = what == PAUSE ? !s.playing || (t >= next && s.paused && !game) : what == RESUME ? !s.playing || (t >= next && !s.paused && !pause)
                   : what == LEAVE ? page : g_opened || !page;
  if (done || t > until) {
    if (!done) fprintf(stderr, "[rc] game: couldn't %s the song (on %s%s)\n", WORDS[what], menu, rc_game_in_front() ? "" : ", not in front");
    pthread_mutex_lock(&g_lock);
    if (g_ask.turn == turn) g_ask.what = done ? g_ask.then : NOTHING, g_ask.then = NOTHING, g_ask.turn++;
    pthread_mutex_unlock(&g_lock);
    return;
  }
  // without the front there is no sound, unless a mod keeps it: the song isn't to go on there
  if ((what == PLAY || (what == RESUME && pause)) && !rc_game_in_front()) {
    if (t - raised > 1) rs_window_raise(), raised = t;
    if (next < t + 0.3) next = t + 0.3;
    return;
  }
  if (t < next || t < leaving || rs_settings_is_open()) return;
  switch (what) {
    case PAUSE: if (game) down = RC_BUTTON_BACK, next = t + 1.5; break;
    case RESUME: if (pause) down = RC_BUTTON_BACK, next = t + 2; break;
    case PLAY: if (page) down = RC_BUTTON_CONFIRM, next = t + 2; break;
    case LEAVE:
      if (game) down = RC_BUTTON_BACK, next = t + 1.5;
      else if (pause && moved < 7) { moved++; rs_button_to_game(down = RC_BUTTON_DOWN, 1), next = t + 0.2; return; }  // EXIT is the last
      else if (pause) down = RC_BUTTON_CONFIRM, moved = 0, leaving = t + 6;  // (the song's screen is back for a moment on the way)
      break;
  }
  if (down >= 0) rs_button_to_game(down, 1);
}

// --- the calls -------------------------------------------------------------------------------------------------------
int rc_game_can_control(void) {
  if (g_ready) return g_ready > 0 ? 0 : -1;
  g_ready = rc_hook_add_order("set_app_focus", on_focus, NULL, NULL, -100) || rc_hook_add_order("song_page_open", on_open, NULL, NULL, -100) ||
                    rc_game_on(RC_GAME_FRAME, on_frame, NULL) ? -1 : 1;
  if (g_ready < 0) fprintf(stderr, "[rc] pausing and starting songs, asked for by %s: not in this game or build\n", RC_CALLER());
  return g_ready > 0 ? 0 : -1;
}
static int ask(int what) {
  rc_game_state s = {.size = sizeof s};
  if (g_ready <= 0 || rc_game_get(&s)) return -1;
  const int page = !strcmp(s.menu, SONG_PAGE), pause = ends(s.menu, "_Pause"), game = ends(s.menu, "_Game");
  const int can = what == PAUSE ? s.playing && (s.paused || game) : what == RESUME ? s.playing && (!s.paused || pause || game)
                  : what == LEAVE ? page || (s.playing && (pause || game) && !strncmp(s.menu, "LearnASong_", 11)) : page;
  pthread_mutex_lock(&g_lock);
  int r = 0;
  if (what == PLAY && g_ask.what == LEAVE) g_ask.then = PLAY;
  else if (what == g_ask.what) g_ask.then = NOTHING;  // on its way: a pedal that bounces, a second mod
  else if (!can) r = -1;
  else if (what != PLAY || !__atomic_load_n(&g_opened, __ATOMIC_RELAXED)) g_ask.what = what, g_ask.then = NOTHING, g_ask.turn++;
  pthread_mutex_unlock(&g_lock);
  return r;
}
int rc_game_pause(void) { return ask(PAUSE); }
int rc_game_resume(void) { return ask(RESUME); }
int rc_game_leave_song(void) { return ask(LEAVE); }
int rc_game_play_song(void) { return ask(PLAY); }
