// What mods are given of the game (runtime/rc_game.h, rc_keys.h, rc_button.h, rc_settings.h) and the companion feed, without a game:
// the objects as both editions link them, over a small stand-in for the runtime and the game (its menu, its sound
// engine, a song's chart). What the real game's memory looks like is the tables', and a game run's to show.
//   test_mod_api DIR   DIR: a folder for the settings' file and the feed's socket
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <objc/runtime.h>
#endif

#include "rc.h"
#include "rc_asset.h"
#include "rc_button.h"
#include "rc_game.h"
#include "rc_hook.h"
#include "rc_keys.h"
#include "rc_mid.h"
#include "rc_settings.h"
#include "rc_play.h"
#include "rs_overlay.h"

#include "feed.h"
#include "mod_settings.h"
#include "mods_shared.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

// --- the runtime -------------------------------------------------------------------------------------------------
uint64_t rc_slide;
const int rc_guest_ptr_size = 8;
const char *rc_target(void) { return "test"; }
void *rc_guest_alloc(size_t n) { return calloc(1, n); }
static struct { const char *name; rc_hook_pre_fn pre; rc_hook_post_fn post; } hooks[32];
static int nhooks, no_keys;
int rc_hook_add_order(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order) {
  (void)user, (void)order;
  if (no_keys && !strcmp(name, "input_sink")) return -1;
  hooks[nhooks].name = name, hooks[nhooks].pre = pre, hooks[nhooks++].post = post;
  return 0;
}
static int run(const char *name, uint64_t a, uint64_t b, uint64_t c, uint64_t ret) {  // the game calls it
  int taken = 0;
  rc_ctx ctx;
  for (int k = 0; k < nhooks; k++) {
    if (strcmp(hooks[k].name, name)) continue;
    memset(&ctx, 0, sizeof ctx);
    ctx.r[7] = a, ctx.r[6] = b, ctx.r[2] = c;
    static uint64_t stack[8];
    ctx.r[4] = (uint64_t)(uintptr_t)stack;
    if (hooks[k].pre) taken |= hooks[k].pre(&ctx, NULL);
    ctx.r[0] = ret;
    if (hooks[k].post) hooks[k].post(&ctx, NULL);
  }
  return taken;
}
static rc_mid_fn on_loaded;
int rc_mid_add_name(const char *name, rc_mid_fn fn, void *user) { (void)name, (void)user; on_loaded = fn; return 0; }
int rc_mid_add_order(const char *name, rc_mid_fn fn, void *user, int order) { (void)order; return rc_mid_add_name(name, fn, user); }
int rc_mid_value(int point, const char *v) { (void)point, (void)v; return 0; }
static rc_asset_fn edit_actions;
static int no_edits;
int rc_asset_edit(const char *name, rc_asset_fn fn, void *user) {
  (void)user;
  CHECK(!strcmp(name, "manifests/ui_inputactions.database.json"));
  edit_actions = fn;
  return no_edits ? -1 : 0;
}
struct rc_asset_out { char text[2000]; size_t n; };
void rc_asset_set(rc_asset_out *out, const void *data, size_t n) {
  CHECK(n < sizeof out->text);
  memcpy(out->text, data, n), out->text[n] = 0, out->n = n;
}
int rc_mid_is_none(int point) { (void)point; return 0; }
static uint64_t loaded_song;
uint64_t rc_mid_get(const rc_mid_frame *f, int v) { (void)f, (void)v; return loaded_song; }
void rc_mid_set(rc_mid_frame *f, int v, uint64_t x) { (void)f, (void)v, (void)x; }
static char dir[900];
static const void *dir_for;
int rc_mod_dir_for(const void *caller, char *out, size_t n) { dir_for = caller; snprintf(out, n, "%s", dir); return 0; }
int rs_mods_env_on(const char *name, int dflt) { const char *v = getenv(name); return v ? *v == '1' : dflt; }

// --- the game: the menu's name, the sounds and where each is ------------------------------------------------------
enum { O_MENU = 8, O_NAME = 0x10, O_SIZE = 0x10, O_INLINE = 0x18 };
enum { N_TIME = 0xc, N_STRING = 0x10, N_FRET = 0x11, N_CHORD = 0x14, N_ITERATION = 0x20, N_SUSTAIN = 0x3c, N_SIZE = 0x40,
       L_NOTES = 8, L_SIZE = 0x20, T_FRETS = 4, T_NAME = 0x28, T_SIZE = 0x48, S_LEVELS = 0, S_TEMPLATES = 0x18,
       J_CHART = 8, J_HIT_TIME = 0x10, G_PLAYER = 0xc, G_TIME = 0x10, G_SONG = 0x18 };
static const struct { const char *name; int32_t v; } offs[] = {
    {"ui_current_menu", O_MENU}, {"menu_name", O_NAME}, {"efd_str_size", O_SIZE}, {"efd_str_inline", O_INLINE},
    {"std_vector_begin", 0}, {"std_vector_end", 8}, {"sng_note_mask", 0}, {"sng_note_time", N_TIME},
    {"sng_note_string", N_STRING}, {"sng_note_fret", N_FRET}, {"sng_note_chord", N_CHORD},
    {"sng_note_iteration", N_ITERATION}, {"sng_note_sustain", N_SUSTAIN}, {"sng_note_size", N_SIZE},
    {"sng_level_notes", L_NOTES}, {"sng_level_size", L_SIZE}, {"sng_template_frets", T_FRETS},
    {"sng_template_name", T_NAME}, {"sng_template_size", T_SIZE}, {"sng_song_levels", S_LEVELS},
    {"sng_song_templates", S_TEMPLATES}, {"judged_note_chart", J_CHART}, {"judged_note_hit_time", J_HIT_TIME},
    {"song_part_player", G_PLAYER}, {"song_part_time", G_TIME}, {"tone_session_song", G_SONG},
    {"song_search_key", 0x2c}, {"song_search_key2", 0x38}};  // `/`, and Shift as in Learn & Play
int64_t rc_off(const char *name) {
  for (size_t k = 0; k < sizeof offs / sizeof *offs; k++) if (!strcmp(name, offs[k].name)) return offs[k].v;
  return RC_NO_OFF;
}
static uint8_t ak_on = 1;
static char *ui;  // the UI manager
static char menu[256], manager[64];
static uint32_t keycodes[255];
uint64_t rc_addr(const char *name) {
  if (!strcmp(name, "scaleform_keycode_table")) return (uint64_t)(uintptr_t)keycodes;
  if (!strcmp(name, "ak_initialized")) return (uint64_t)(uintptr_t)&ak_on;
  if (!strcmp(name, "ui_manager")) return (uint64_t)(uintptr_t)&ui;
  return 0;
}
static int32_t sound[64];  // by its playing ID: ms, -1 gone
static int32_t halted;     // not 0: the sound engine has stopped here, and guesses the position on from it
static char seeked[200];
static int sunk[64], sunk_as[64], sunk_ch[64], nsunk;
static uint32_t stretched_by;
static float stretch;
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) {
  (void)n;
  if (!strcmp(name, "ak_source_play_position")) {
    if (sound[a[0]] < 0) return 2;
    *(int32_t *)(uintptr_t)a[1] = halted && !a[2] ? halted : sound[a[0]];
    return 1;
  }
  if (!strcmp(name, "ak_seek_on_event_name"))
    return (uint64_t)(snprintf(seeked, sizeof seeked, "%s %d", (char *)(uintptr_t)a[0], (int)a[2]) > 0);
  if (!strcmp(name, "ak_query_objects_name")) {
    CHECK(!strcmp((char *)(uintptr_t)a[0], "Play_CherubRock"));
    if (a[2]) *(uint32_t *)(uintptr_t)a[2] = 0x77;
    *(int32_t *)(uintptr_t)a[1] = 40;
    return a[2] ? 1 : 3;
  }
  if (!strcmp(name, "ak_set_actor_mixer_effect")) {
    CHECK(a[0] == 0x77 && a[1] == 2);
    stretched_by = (uint32_t)a[2];
  }
  if (!strcmp(name, "input_sink")) sunk_as[nsunk] = (int)a[0], sunk_ch[nsunk] = (int)a[2], sunk[nsunk++] = (int)a[1];
  return 0;
}
uint64_t ov_vcall_n(uint64_t self, int slot, const uint64_t *a, int n) { (void)self, (void)slot, (void)a, (void)n; return 0; }
uint64_t rc_call_name_f(const char *name, const uint64_t *a, int n, uint32_t f) {
  (void)n, (void)f;
  if (!strcmp(name, "ak_set_rtpc_name")) {
    CHECK(f == 2 && !strcmp((char *)(uintptr_t)a[0], "Time_Stretch"));
    memcpy(&stretch, &a[1], 4);
  }
  return 0;
}
static void set_menu(const char *name) {
  ui = manager;
  *(char **)(manager + O_MENU) = menu;
  snprintf(menu + O_NAME, 64, "%s", name);
  static char text[64];  // longer than the inline room: elsewhere
  snprintf(text, sizeof text, "%s", name);
  *(char **)(menu + O_NAME) = text;
  *(char **)(menu + O_NAME + O_INLINE) = text;
}
static void post(const char *event, uint32_t id) { run("ak_post_event_name", (uint64_t)(uintptr_t)event, 0x1234, 0, id); }
static double skip;  // what the game's clock is ahead of the real one
double rs_game_clock(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9 + skip;
}
static int waits = 1;
static void frames(int n) {  // of 20 ms, a playing sound's position with them
  while (n--) {
    if (waits) usleep(20000); else skip += 0.02;
    for (int k = 0; k < 64; k++) if (sound[k] > 0) sound[k] += 20;
    run("game_frame", 0, 0, 0, 1);
  }
}

// --- the events, as the feed's lines have them ---------------------------------------------------------------------
static char told[4096];
static rc_judged note;
static void on_event(const rc_game_event *e, void *user) {
  (void)user;
  static const char *const names[] = {"menu", "selected", "start", "pause", "resume", "end", "frame", "notes", "tone", "note", "chart", "players"};
  int k = __builtin_ctz(e->kind);
  size_t n = strlen(told);
  snprintf(told + n, sizeof told - n, "%s%s%s%s ", names[k], *e->song ? ":" : "", e->song, e->finished ? "!" : "");
  if (e->kind == RC_GAME_NOTE) note = *e->note;
}
static int is(const char *want) {
  int same = !strcmp(told, want);
  if (!same) fprintf(stderr, "told \"%s\", not \"%s\"\n", told, want);
  told[0] = 0;
  return same;
}

static void songs(void) {
  set_menu("LearnASong_Songs");
  frames(1);
  CHECK(is("menu "));
  post("Play_CherubRock_Preview", 1);
  post("Play_Crowd", 2);  // never has a position
  frames(8);
  CHECK(is("selected:CherubRock "));
  set_menu("LearnASong_Game");
  post("Play_CherubRock", 3);
  sound[3] = 4000;
  frames(10);
  CHECK(is("menu start:CherubRock "));
  rc_game_state s = {.size = sizeof s};
  CHECK(!rc_game_get(&s) && s.playing && !s.paused && s.time > 4 && s.time < 5 && !strcmp(s.song, "CherubRock"));
  CHECK(!strcmp(s.menu, "LearnASong_Game") && !strcmp(s.selected, "CherubRock"));
  uint32_t head[2] = {sizeof head, 77};  // a mod built with a shorter struct gets that much
  CHECK(!rc_game_get((rc_game_state *)head) && head[0] == sizeof head && head[1] == 1);
  CHECK(!rc_game_seek(12.5) && !strcmp(seeked, "Play_CherubRock 12500"));
  // half the speed, and a part of it over and over
  const int32_t was = sound[3];
  CHECK(!rc_play_speed(50) && stretch == 200 && stretched_by && rc_play_speed_now() == 50 && rc_play_speed(5) == -1);
  CHECK(!rc_play_speed(100) && stretch == 100 && !stretched_by && !rc_play_speed(200) && stretch == 50);
  CHECK(rc_play_loop(3, 3.5) == -1 && !rc_play_loop(1.5, 4));
  frames(1);
  CHECK(!strcmp(seeked, "Play_CherubRock 1500"));
  *seeked = 0, frames(20);
  CHECK(!*seeked);  // the sound isn't there yet
  CHECK(!rc_play_loop(0, 0));
  sound[3] = was, frames(1);
  // a pause ends its sound; going on posts it again, from where it was
  set_menu("LearnASong_Pause");
  sound[3] = -1;
  frames(80);  // (longer than the second a song that is gone gets)
  CHECK(is("menu:CherubRock pause:CherubRock "));
  set_menu("LearnASong_Game");
  post("Play_CherubRock", 4);
  sound[4] = 4300;
  frames(10);
  CHECK(is("menu:CherubRock resume:CherubRock "));
  // the pause as Learn & Play's window goes behind another: the sound engine stops first, so the sound isn't ended
  // until the window is back, and its position goes on by the clock
  const int32_t stopped = halted = sound[4];
  set_menu("LearnASong_Pause");
  frames(50);
  CHECK(is("menu:CherubRock pause:CherubRock ") && !rc_game_get(&s) && s.playing && s.paused && s.time * 1000 == stopped);
  halted = 0, frames(5);  // back: for a moment it moves again
  sound[4] = -1, frames(80);
  CHECK(is("") && !rc_game_get(&s) && s.paused && s.time * 1000 == stopped);
  set_menu("LearnASong_Game");
  post("Play_CherubRock", 4);
  sound[4] = stopped;
  frames(10);
  CHECK(is("menu:CherubRock resume:CherubRock "));
  // Riff Repeater jumps in it: the same song goes on
  post("Play_CherubRock", 5);
  sound[4] = -1, sound[5] = 1500;
  frames(10);
  CHECK(is(""));
  // Restart: from its start
  set_menu("LearnASong_Pause");
  sound[5] = -1;
  frames(4);
  run("song_play_reset", 0, 0, 0, 0);
  set_menu("LearnASong_Game");
  post("Play_CherubRock", 6);
  sound[6] = 1600;
  frames(10);
  CHECK(is("menu:CherubRock pause:CherubRock menu:CherubRock end:CherubRock start:CherubRock "));
  // its end, and then leaving another
  run("song_play_end", 0, 0, 0, 0);
  sound[6] = -1;
  frames(60);
  CHECK(is("end:CherubRock! "));
  post("Play_Satisfaction", 7);
  sound[7] = 100;
  frames(10);
  set_menu("LearnASong_SongOptions");
  sound[7] = -1;
  frames(60);
  CHECK(is("start:Satisfaction menu:Satisfaction end:Satisfaction "));
  // Restart soon after the start: as its first sound was. Then left by the pause menu, where the game says its end too
  set_menu("LearnASong_Game");
  post("Play_Satisfaction", 8);
  sound[8] = 4100;
  frames(10);
  sound[8] = 7200;
  frames(1);
  set_menu("LearnASong_Pause");
  sound[8] = -1;
  frames(4);
  set_menu("LearnASong_Game");
  post("Play_Satisfaction", 9);
  sound[9] = 4120;
  frames(10);
  CHECK(is("menu start:Satisfaction menu:Satisfaction pause:Satisfaction menu:Satisfaction end:Satisfaction start:Satisfaction "));
  set_menu("LearnASong_Pause");
  sound[9] = -1;
  frames(4);
  run("song_play_end", 0, 0, 0, 0);
  set_menu("LearnASong_SongOptions");
  frames(60);
  CHECK(is("menu:Satisfaction pause:Satisfaction menu:Satisfaction end:Satisfaction "));
  CHECK(rc_game_seek(1) == -1 && rc_play_speed(50) == -1 && rc_play_speed_now() == 100 && stretch == 100 && !stretched_by);
}

// --- the chart and the notes judged --------------------------------------------------------------------------------
static void put_note(char *p, float time, int string, int fret, int chord, int iteration, uint32_t mask) {
  memset(p, 0, N_SIZE);
  memcpy(p, &mask, 4), memcpy(p + N_TIME, &time, 4), memcpy(p + N_CHORD, &chord, 4), memcpy(p + N_ITERATION, &iteration, 4);
  p[N_STRING] = (char)string, p[N_FRET] = (char)fret;
}
static void vec(char *at, char *first, size_t n) { *(char **)at = first, *(char **)(at + 8) = first + n; }
static void chart(void) {
  static char low[2 * N_SIZE], high[3 * N_SIZE], levels[2 * L_SIZE], tpl[T_SIZE], song[64];
  put_note(low, 1, 0, 3, -1, 0, 0), put_note(low + N_SIZE, 9, 1, 5, -1, 1, 0);  // iteration 1 has no higher level
  put_note(high, 1, 0, 3, -1, 0, 0), put_note(high + N_SIZE, 1.5f, -1, -1, 0, 0, 2), put_note(high + 2 * N_SIZE, 2, 2, 0, -1, -1, 0);
  memcpy(tpl + T_FRETS, "\0\2\2\0\0\0", 6), strcpy(tpl + T_NAME, "Em");
  vec(levels + L_NOTES, low, sizeof low), vec(levels + L_SIZE + L_NOTES, high, sizeof high);
  vec(song + S_LEVELS, levels, sizeof levels), vec(song + S_TEMPLATES, tpl, sizeof tpl);
  loaded_song = (uint64_t)(uintptr_t)song;
  CHECK(on_loaded);
  on_loaded(NULL, NULL);
  frames(1);
  CHECK(is("chart "));
  const rc_note *n;
  CHECK(rc_chart_get(RC_CHART_LOADED, &n) == 3 && !rc_chart_get(1, &n) && rc_chart_get(RC_CHART_LOADED, &n) == 3 && n[0].time == 1 && n[1].time == 1.5f && n[2].time == 9);
  CHECK(n[0].string == 0 && n[0].fret == 3 && n[0].frets[0] == 3 && n[0].frets[1] == -1 && !*n[0].chord);
  CHECK(n[1].string == -1 && n[1].frets[1] == 2 && !strcmp(n[1].chord, "Em") && n[2].frets[1] == 5);

  // a player's own chart, once their game puts notes on their highway
  char game[64] = {0}, live[64] = {0};
  *(int32_t *)(game + G_PLAYER) = 1;
  *(char **)(game + G_SONG) = song;
  run("highway_place", (uint64_t)(uintptr_t)game, 0, 0, 0);
  CHECK(rc_chart_get(1, &n) == 3 && n[2].frets[1] == 5 && !rc_chart_get(0, &n));
  *(char **)(live + J_CHART) = high + N_SIZE;
  *(float *)(live + J_HIT_TIME) = 1.625f;
  run("note_judged", (uint64_t)(uintptr_t)game, 0xffffff01, (uint64_t)(uintptr_t)live, 0);  // (a bool's low byte alone)
  frames(1);
  CHECK(is("players note ") && note.player == 1 && note.hit && note.counted && note.hit_time == 1.625f && !strcmp(note.note.chord, "Em"));
  *(char **)(live + J_CHART) = high + 2 * N_SIZE;
  run("note_judged", (uint64_t)(uintptr_t)game, 0xffffff00, (uint64_t)(uintptr_t)live, 0);
  frames(1);
  CHECK(is("note ") && !note.hit && !note.counted && note.hit_time == 2);
}

// --- the keys -------------------------------------------------------------------------------------------------------
static int keyed, take;
static int on_key(const rc_key_event *e, void *user) { (void)user; keyed += e->down ? 1 : 100; return take; }
// The modifiers held, as mod_keys.c asks the system for them
static uint32_t held;  // RC_KEY_ bits
#ifdef __APPLE__
static unsigned long flags(Class c, SEL s) {
  (void)c, (void)s;
  return (held & RC_KEY_SHIFT ? 1ul << 17 : 0) | (held & RC_KEY_CTRL ? 1ul << 18 : 0);
}
static void modifiers_here(void) {
  Class c = objc_allocateClassPair(objc_getClass("NSObject"), "NSEvent", 0);
  CHECK(c);
  objc_registerClassPair(c);
  class_addMethod(object_getClass((id)c), sel_registerName("modifierFlags"), (IMP)flags, "Q@:");
}
#else
uint16_t SDL_GetModState(void) { return (held & RC_KEY_SHIFT ? 1 : 0) | (held & RC_KEY_CTRL ? 0x40 : 0); }
static void modifiers_here(void) {}
#endif

static int key(int code, int what) { return run("input_sink", (uint64_t)what, (uint64_t)code, 0, 0); }
static void keys(void) {
  CHECK(rc_key_code("F5") == 0x60 && rc_key_code("vk_f5") == 0x60 && rc_key_code("nope") == -1);
  CHECK(!rc_key_on("F5", on_key, NULL) && rc_key_on("ctrl+nope", on_key, NULL) == -1);
  set_menu("LearnASong_Songs"), frames(1);
  CHECK(!key(0x60, 1) && !key(0x60, 2) && keyed == 1);  // the game has it too, as the mod let it
  take = 1, keyed = 0;
  CHECK(key(0x60, 1) && key(0x60, 2) && keyed == 101);
  keyed = 0;
  CHECK(!key(0x2c, 1) && rc_key_typing() && !key(0x60, 1) && !key(0x60, 2) && !keyed);  // the search is open
  CHECK(!key(0x35, 1) && !key(0x35, 2) && !rc_key_typing() && key(0x60, 1) && keyed == 1);
  key(0x60, 2);
  key(0x2c, 1), set_menu("MainMenu"), frames(1);
  CHECK(!rc_key_typing());

  // held, a key is pressed again and again: the mod's until it is let go, whatever the mod says of it by then
  keyed = 0;
  CHECK(key(0x60, 1) && key(0x60, 1) && keyed == 2);
  take = 0;
  CHECK(key(0x60, 1) && key(0x60, 2) && keyed == 103 && !key(0x60, 1) && !key(0x60, 2));
  take = 1;

  // Shift opens a list's search in Learn & Play, and is part of hotkeys. A screen without a search: only the latter
  CHECK(!rc_key_on("ctrl+shift+LEFT", on_key, NULL));
  keyed = 0;
  CHECK(!key(0x38, 1) && !rc_key_typing() && !key(0x38, 2) && key(0x60, 1) && key(0x60, 2) && keyed == 101);
  held = RC_KEY_CTRL | RC_KEY_SHIFT, keyed = 0;
  CHECK(!key(0x3b, 1) && !key(0x38, 1) && key(0x7b, 1) && key(0x7b, 2) && keyed == 101);
  CHECK(!key(0x38, 2) && !key(0x3b, 2));
  CHECK(key(0x7b, 1));
  held = RC_KEY_CTRL;  // Shift is let go first
  CHECK(key(0x7b, 1) && key(0x7b, 2));
  held = RC_KEY_CTRL | RC_KEY_SHIFT;
  // in a list the hotkey works too, again and again; without Shift a key is typing, and then Shift with it is as well
  set_menu("LearnASong_Songs"), frames(1);
  keyed = 0;
  for (int i = 0; i < 2; i++) CHECK(!key(0x38, 1) && rc_key_typing() && key(0x7b, 1) && key(0x7b, 2) && !key(0x38, 2));
  CHECK(keyed == 202);
  held = 0, keyed = 0;
  CHECK(!key(0x60, 1) && !key(0x60, 2) && !keyed && rc_key_typing());
  held = RC_KEY_CTRL | RC_KEY_SHIFT;
  CHECK(!key(0x38, 1) && !key(0x7b, 1) && !key(0x7b, 2) && !key(0x38, 2) && !keyed);
  held = 0;
  CHECK(!key(0x35, 1) && !key(0x35, 2) && !rc_key_typing());
  // every screen with a search box, by a click on it
  static const char *const lists[] = {"ScoreAttack_Songs", "H2H_Songs", "Duet_Songs", "NonStopPlay_SongList", "ShopSongs", "ShopPacks"};
  for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) {
    set_menu(lists[i]), frames(1);
    CHECK(!rc_key_typing() && !key(0, 5) && !key(0, 4) && rc_key_typing());
  }
  set_menu("MainMenu"), frames(1);
  CHECK(!key(0, 5) && !key(0, 4) && !rc_key_typing());
  rc_key_send(0x24, '\r');
  CHECK(nsunk == 2 && sunk[0] == 0x24);
}

// --- the settings ----------------------------------------------------------------------------------------------------
static int changed = -1, drawn;
static void on_change(int v, void *user) { (void)user; changed = v; }
static int no_text;  // as on Linux without FreeType
int rs_overlay_text_size(rs_overlay_frame *f, const char *s, float size, float *w, float *h) {
  (void)f, (void)s, (void)size, (void)w, (void)h;
  return no_text ? -1 : 0;
}
static rs_overlay_fn page;
int rs_overlay_api_version(void) { return 2; }
int rs_overlay_register(rs_overlay_fn fn, void *user) { (void)user; page = fn; return 0; }
int rs_overlay_fill_rect(rs_overlay_frame *f, float x, float y, float w, float h, uint32_t c) { (void)f, (void)x, (void)y, (void)w, (void)h, (void)c; return 0; }
int rs_overlay_draw_text(rs_overlay_frame *f, const char *s, float x, float y, float size, int at, uint32_t c) {
  (void)f, (void)x, (void)y, (void)size, (void)at, (void)c;
  drawn += !strcmp(s, "My mod:  Speed") || !strcmp(s, "FAST");
  return 0;
}
static void in_a_child(void (*run_)(void)) {  // for what is settled once in a run
  int st = 1;
  pid_t p = fork();
  if (!p) run_(), _exit(0);
  CHECK(p > 0 && waitpid(p, &st, 0) == p && !st);
}
static const rc_setting one = {sizeof one, "My mod", "one", "One", NULL, NULL, 0, NULL, NULL};
static void without_keys(void) {  // nothing would close the page: it doesn't open
  no_keys = 1;
  CHECK(!rc_setting_add(&one) && rc_settings_open() == -1 && !rs_settings_is_open());
}
static void without_text(void) {  // the page goes as it is first drawn, and the game has its keys again
  no_text = 1;
  CHECK(!rc_setting_add(&one) && !rc_settings_open() && rs_settings_is_open() && page);
  CHECK(dir_for == (const void *)&one);  // (no function to go by)
  page(&(rs_overlay_frame){.width = 1280, .height = 720}, NULL);
  CHECK(!drawn && !rs_settings_is_open() && !key(0x7c, 1) && rc_settings_open() == -1);
}
static void settings(void) {
  char path[1000], line[100] = "";
  snprintf(path, sizeof path, "%s/settings.txt", dir);
  FILE *f = fopen(path, "w");
  fprintf(f, "# mine\nspeed = fast\nolder = 7");  // (its last line without an end, as an editor may leave it)
  fclose(f);
  static const char *const speeds[] = {"SLOW", "FAST", "FASTEST", NULL};
  rc_setting s = {sizeof s, "My mod", "speed", "Speed", NULL, speeds, 0, on_change, NULL}, bad = s;
  int h = rc_setting_add(&s);
  CHECK(h >= 0 && rc_setting_get(h) == 1 && rs_settings_count() == 1);
  CHECK(dir_for == (const void *)on_change);  // the mod is found by what it gave, not by who called
  bad.id = "a b";
  CHECK(rc_setting_add(&bad) == -1 && rc_setting_get(5) == -1);
  CHECK(rc_setting_add(&s) == -1 && rs_settings_count() == 1);  // the same id again
  s.id = "on", s.choices = NULL, s.changed = NULL, s.label = "On";
  int on = rc_setting_add(&s);
  CHECK(!rc_setting_get(on));
  CHECK(!rc_settings_open() && rs_settings_is_open() && page);
  rs_overlay_frame frame = {.width = 1280, .height = 720};
  page(&frame, NULL);
  CHECK(drawn == 2);
  keyed = 0;
  CHECK(key(0x60, 1) && key(0x60, 2) && !keyed);              // every key is the page's
  CHECK(key(0x7c, 1) && changed == 2 && rc_setting_get(h) == 2);  // Right
  CHECK(key(0x7d, 1) && key(0x31, 1) && rc_setting_get(on) == 1);  // Down, Space
  CHECK(!key(0x7a, 2));                                        // let go what the game saw pressed
  CHECK(key(0x7e, 1) && key(0x7e, 1) && key(0x7e, 1) && key(0x7e, 2));  // Up held goes on: from the second, to the first
  CHECK(key(0x7c, 1) && changed == 0 && key(0x7c, 1) && changed == 1 && key(0x7c, 1) && changed == 2 && key(0x7c, 2));
  CHECK(key(0x35, 1) && !rs_settings_is_open());
  CHECK(key(0x35, 1) && key(0x35, 1) && key(0x35, 2));  // Escape is held on: not the game's, until it is pressed again
  CHECK(!key(0x35, 1) && !key(0x35, 2));
  // Control+O, held, opens the page or closes it, once
  held = RC_KEY_CTRL;
  CHECK(key(0x1f, 1) && rs_settings_is_open() && key(0x1f, 1) && key(0x1f, 1) && rs_settings_is_open() && key(0x1f, 2));
  CHECK(key(0x1f, 1) && !rs_settings_is_open() && key(0x1f, 1) && key(0x1f, 1) && !rs_settings_is_open() && key(0x1f, 2));
  held = 0;
  // Return, held as it opens the page from the game's menu, changes nothing there, and its release is the game's
  CHECK(!key(0x24, 1) && !rc_settings_open() && key(0x24, 1) && changed == 2 && rc_setting_get(h) == 2 && !key(0x24, 2));
  CHECK(key(0x35, 1) && key(0x35, 2) && !rs_settings_is_open());
  // a button the game saw pressed before the page was there is let go there; one pressed on the page is the page's
  CHECK(!key(0, 5) && !rc_settings_open() && !key(0, 4) && key(0, 5) && key(0, 4));
  CHECK(!rc_settings_open() && key(1, 5) && key(0x35, 1) && !rs_settings_is_open() && key(1, 4) && !key(1, 5) && !key(1, 4));
  f = fopen(path, "r");
  char all[300] = "";
  while (fgets(line, sizeof line, f)) strcat(all, line);
  fclose(f);
  CHECK(!strcmp(all, "# mine\nolder = 7\nspeed = FASTEST\non = ON\n"));
}

// --- the buttons -------------------------------------------------------------------------------------------------------
static char heard[200];  // "+" a first press, "*" one sent again while held, "-" the release
static int takes = -1, answers;  // the button the first listener takes; how often it sends one of its own
static int on_button(const rc_button_event *e, void *user) {
  CHECK(e->size == sizeof *e && !(e->held >> e->button & 1) == !e->down);
  snprintf(heard + strlen(heard), sizeof heard - strlen(heard), "%s%d%c ", (const char *)user, e->button, e->repeat ? '*' : e->down ? '+' : '-');
  if (answers) {
    answers--;
    CHECK(!rc_button_send(RC_BUTTON_L3, 1));
  }
  return *(const char *)user == 'a' && e->button == takes;
}
static int heard_is(const char *s) {
  int is = !strcmp(heard, s);
  if (!is) fprintf(stderr, "heard \"%s\", not \"%s\"\n", heard, s);
  heard[0] = 0;
  return is;
}
// What the game got since the last time: "+" or "-" and the button
static int game_got(const char *s) {
  char got[200] = "";
  for (int k = 0; k < nsunk; k++)
    snprintf(got + strlen(got), sizeof got - strlen(got), "%s%d ", sunk_as[k] == 1 ? "+" : "-", sunk[k] - RC_BUTTON_KEY(0));
  nsunk = 0;
  if (strcmp(got, s)) fprintf(stderr, "the game got \"%s\", not \"%s\"\n", got, s);
  return !strcmp(got, s);
}
static void without_buttons(void) {
  no_edits = 1;
  CHECK(rc_button_on(on_button, "a") == -1 && rc_button_init() == -1 && rc_button_send(RC_BUTTON_UP, 1) == -1);
}
static void bindings(void) {
  static const char in[] =
      "{ \"Static\" : { \"UI\" : { \"InputActionMap\" : \r\n{\n"
      "\t\"Sort\" :\n\t{\n\t\t\"Icon\" : \"MacOS\",\n\t\t\"Win32\" : [\"ButtonR\", \"KeyTab\"],\n"
      "\t\t\"MacOS\" : [\n\t\t\t\"KeyTab\",\n\t\t\t\"ButtonR\"\n\t\t],\n\t\t\"PS4\" : [\"ButtonR\"]\n\t},\n"
      "\t\"Select\" : { \"MacOS\" : [\"ButtonDown\", \"KeyEnter\"], \"Win32\" : [] },\n"
      "\t\"Two\" : { \"MacOS\" : [\"ButtonLeft\", \"ButtonUp\", \"KeyF8\"] },\n"
      "\t\"InputChangeInstrumentPath\" : { \"MacOS\" : [\"KeyTab\"], \"Win32\" : [] },\n"
      "\t\"InputRestoreDefaults\" : { \"MacOS\" : [\"KeyTab\"], \"Win32\" : [\"ButtonUp\"] }\n} } } }\n";
  static const char want[] =
      "{ \"Static\" : { \"UI\" : { \"InputActionMap\" : \r\n{\n"
      "\t\"Sort\" :\n\t{\n\t\t\"Icon\" : \"MacOS\",\n\t\t\"Win32\" : [\"ButtonR\", \"KeyTab\", \"KeyF3\"],\n"
      "\t\t\"MacOS\" : [\n\t\t\t\"KeyTab\",\n\t\t\t\"ButtonR\", \"KeyF3\"\n\t\t],\n\t\t\"PS4\" : [\"ButtonR\"]\n\t},\n"
      "\t\"Select\" : { \"MacOS\" : [\"ButtonDown\", \"KeyEnter\"], \"Win32\" : [] },\n"
      "\t\"Two\" : { \"MacOS\" : [\"ButtonLeft\", \"ButtonUp\", \"KeyF8\", \"KeyF7\"] },\n"
      "\t\"InputChangeInstrumentPath\" : { \"MacOS\" : [\"KeyTab\", \"KeyF3\"], \"Win32\" : [\"KeyF3\"] },\n"
      "\t\"InputRestoreDefaults\" : { \"MacOS\" : [\"KeyTab\", \"KeyF7\"], \"Win32\" : [\"ButtonUp\", \"KeyF7\"] }\n} } } }\n";
  rc_asset_out out = {0};
  CHECK(edit_actions(NULL, (const uint8_t *)in, sizeof in - 1, &out) == 1);
  if (strcmp(out.text, want)) fprintf(stderr, "%s", out.text);
  CHECK(!strcmp(out.text, want));
  // its own result again, another file, and one cut short at every place: left as they are, or edited in what is whole
  rc_asset_out again = {0};
  CHECK(edit_actions(NULL, (const uint8_t *)want, sizeof want - 1, &again) == -1 && !again.n);
  CHECK(edit_actions(NULL, (const uint8_t *)"{}", 2, &again) == -1 && edit_actions(NULL, (const uint8_t *)"", 0, &again) == -1);
  for (size_t n = 0; n < sizeof in; n++) {
    char *cut = malloc(n + 1);
    memcpy(cut, in, n), cut[n] = 0;
    edit_actions(NULL, (const uint8_t *)cut, n, &again);
    free(cut);
  }
}
static void buttons(void) {
  set_menu("MainMenu"), frames(1);
  CHECK(rc_button_send(RC_BUTTON_UP, 1) == -1);  // no mod has asked
  CHECK(!rc_button_on(on_button, "a") && !rc_button_on(on_button, "b") && !rc_button_init() && rc_button_on(NULL, NULL) == -1);
  CHECK(rc_button_send(-1, 1) == -1 && rc_button_send(RC_BUTTON_COUNT, 1) == -1);
  bindings();
  nsunk = 0, keycodes[RC_BUTTON_KEY(RC_BUTTON_VIEW)] = 5;
  // the game has it in its next frame, and the release a frame later, each with its key's code in the Mac's table
  CHECK(!rc_button_send(RC_BUTTON_CONFIRM, 1) && !rc_button_send(RC_BUTTON_CONFIRM, 0) && game_got(""));
  frames(1);
  CHECK(sunk_ch[0] == '\r' && game_got("+4 ") && heard_is("a4+ b4+ "));
  frames(1);
  CHECK(game_got("-4 ") && heard_is("a4- b4- "));
  CHECK(keycodes[RC_BUTTON_KEY(RC_BUTTON_CONFIRM)] == 13 && !keycodes[RC_BUTTON_KEY(RC_BUTTON_L2)]);
  rc_button_send(RC_BUTTON_VIEW, 1), frames(1), rc_button_send(RC_BUTTON_VIEW, 0), frames(1);
  CHECK(keycodes[RC_BUTTON_KEY(RC_BUTTON_VIEW)] == 5 && game_got("+15 -15 ") && heard_is("a15+ b15+ a15- b15- "));
  // sent again while it is held, it repeats; a release of what isn't held is nothing
  rc_button_send(RC_BUTTON_DOWN, 1), rc_button_send(RC_BUTTON_DOWN, 1), rc_button_send(RC_BUTTON_UP, 0), frames(1);
  rc_button_send(RC_BUTTON_DOWN, 0), frames(1);
  CHECK(game_got("+1 +1 -1 ") && heard_is("a1+ b1+ a1* b1* a1- b1- "));
  // one that a mod takes stays its own to the release, whatever it says by then, and those after it hear nothing of it
  takes = RC_BUTTON_L3;
  rc_button_send(RC_BUTTON_L3, 1), frames(1), takes = -1;
  rc_button_send(RC_BUTTON_L3, 1), rc_button_send(RC_BUTTON_R1, 1), frames(1);
  CHECK(game_got("+9 ") && heard_is("a12+ a12* a9+ b9+ "));
  // and one the game has can't be taken from it halfway
  takes = RC_BUTTON_R1;
  rc_button_send(RC_BUTTON_R1, 1), rc_button_send(RC_BUTTON_L3, 0), rc_button_send(RC_BUTTON_R1, 0), frames(1);
  CHECK(game_got("+9 -9 ") && heard_is("a9* b9* a12- a9- b9- "));
  takes = -1;
  // a listener that sends one for each it hears holds no frame up
  answers = 3;
  rc_button_send(RC_BUTTON_L1, 1), frames(1);
  CHECK(game_got("+8 "));
  frames(1);
  CHECK(game_got("+12 +12 "));
  answers = 0, frames(1);
  rc_button_send(RC_BUTTON_L1, 0), rc_button_send(RC_BUTTON_L3, 0), frames(2);
  nsunk = 0, heard[0] = 0;
  // the window leaves the front: what is held goes up, and nothing is pressed until it is back
  rc_button_send(RC_BUTTON_R2, 1), frames(1), rc_button_send(RC_BUTTON_L2, 1);
  CHECK(!run("set_app_focus", 0, 0, 0, 0));
  frames(1);
  CHECK(game_got("+11 -11 ") && heard_is("a11+ b11+ a11- b11- "));
  CHECK(!rc_button_send(RC_BUTTON_R2, 1));
  frames(1);
  CHECK(!run("set_app_focus", 1, 0, 0, 0));
  frames(1);
  CHECK(game_got("") && !rc_button_send(RC_BUTTON_R2, 0));
  frames(1);
  CHECK(game_got("") && heard_is(""));
  // no hotkey goes off by a button, but one opens a list's search and one closes it
  set_menu("LearnASong_Songs"), frames(1), keyed = 0;
  CHECK(!rc_key_typing() && !key(RC_BUTTON_KEY(RC_BUTTON_L1), 1) && !rc_key_typing() && !key(RC_BUTTON_KEY(RC_BUTTON_WEST), 1));
  CHECK(rc_key_typing() && !key(RC_BUTTON_KEY(RC_BUTTON_BACK), 1) && !rc_key_typing() && !keyed);
  // the mods' settings page has them while it is open, and no listener hears those
  set_menu("MainMenu"), frames(1);
  rc_button_send(RC_BUTTON_CONFIRM, 1), frames(1), heard_is("a4+ b4+ ");
  CHECK(!rc_settings_open());
  changed = -1;
  int was = rc_setting_get(0);
  rc_button_send(RC_BUTTON_CONFIRM, 1), rc_button_send(RC_BUTTON_CONFIRM, 0), frames(1);  // held as it opened
  CHECK(game_got("+4 -4 ") && changed == -1 && heard_is("a4- b4- "));
  while (rc_setting_get(0) == was) {  // (wherever the page was left, Up gets to the first setting)
    rc_button_send(RC_BUTTON_RIGHT, 1), frames(1), rc_button_send(RC_BUTTON_RIGHT, 0);
    rc_button_send(RC_BUTTON_UP, 1), frames(1), rc_button_send(RC_BUTTON_UP, 0), frames(1);
  }
  CHECK(changed >= 0 && rs_settings_is_open() && game_got(""));
  rc_button_send(RC_BUTTON_BACK, 1), frames(1);
  CHECK(!rs_settings_is_open());
  rc_button_send(RC_BUTTON_BACK, 1), frames(1), rc_button_send(RC_BUTTON_BACK, 0), frames(1);
  CHECK(game_got("") && heard_is(""));  // held on: not the game's, until it is pressed again
  rc_button_send(RC_BUTTON_BACK, 1), frames(1), rc_button_send(RC_BUTTON_BACK, 0), frames(1);
  CHECK(game_got("+5 -5 "));
  heard[0] = 0;
  // more than there is room for while no frame comes: the game sees all of it let go, and the last release still works
  rc_button_send(RC_BUTTON_L1, 1), frames(1);
  CHECK(game_got("+8 "));
  for (int k = 0; k < 256; k++) rc_button_send(RC_BUTTON_L1, 1);
  frames(1);
  CHECK(game_got("-8 "));
  heard[0] = 0;
}

// --- the song, paused, started and left for the player -------------------------------------------------------------------
static int raises;
int rs_window_raise(void) { raises++; return 0; }
static void steps(double seconds) { waits = 0, frames((int)(seconds * 50)), waits = 1; }
static void playing(uint32_t id) {
  set_menu("LearnASong_Game"), sound[id] = 1000, post("Play_CherubRock", id), frames(10);
  rc_game_state s = {.size = sizeof s};
  CHECK(!rc_game_get(&s) && s.playing && !s.paused);
}
static void control(void) {
  CHECK(rc_game_pause() == -1 && rc_game_to_front() == -1);  // no mod has asked
  CHECK(!rc_game_can_control() && !rc_game_can_control() && rc_game_in_front());
  set_menu("MainMenu"), frames(80), nsunk = 0;
  CHECK(rc_game_pause() == -1 && rc_game_resume() == -1 && rc_game_leave_song() == -1 && rc_game_play_song() == -1);
  playing(40), steps(0.6), nsunk = 0;
  CHECK(!rc_game_resume());  // it plays already
  frames(3);
  CHECK(game_got("") && !rc_game_pause());
  frames(1);
  CHECK(game_got("+5 "));
  frames(1);
  CHECK(game_got("-5 "));
  set_menu("LearnASong_Pause"), sound[40] = -1, steps(2);
  CHECK(game_got("") && !rc_game_pause());  // once is enough
  steps(1);
  CHECK(game_got(""));
  // going on waits for the window, asked for again each second, and presses nothing before
  CHECK(!run("set_app_focus", 0, 0, 0, 0) && !rc_game_in_front() && !rc_game_resume());
  steps(1.5);
  CHECK(raises == 2 && game_got(""));
  run("set_app_focus", 1, 0, 0, 0), steps(0.5);
  CHECK(rc_game_in_front() && game_got("+5 -5 "));
  set_menu("LearnASong_Game"), sound[41] = 1500, post("Play_CherubRock", 41), steps(2.5);
  CHECK(game_got(""));
  // a lost press is pressed again; pausing needs no front
  run("set_app_focus", 0, 0, 0, 0);
  CHECK(!rc_game_pause());
  steps(1.8);
  CHECK(raises == 2 && game_got("+5 -5 +5 -5 "));
  set_menu("LearnASong_Pause"), sound[41] = -1, steps(0.5);
  // leaving: down to EXIT once the pause menu is there, then the page; and what was asked right after, the song again
  CHECK(!rc_game_leave_song() && !rc_game_play_song());
  steps(2.5);
  CHECK(game_got("+1 -1 +1 -1 +1 -1 +1 -1 +1 -1 +1 -1 +1 -1 +4 -4 "));
  set_menu("LearnASong_Game"), steps(1.5);
  CHECK(game_got(""));
  set_menu("LearnASong_SongOptions"), steps(0.5);
  CHECK(game_got("") && raises == 3);
  run("set_app_focus", 1, 0, 0, 0), steps(1);
  CHECK(game_got("+4 -4 "));
  steps(2);
  CHECK(game_got("+4 -4 "));  // not taken: again, until the page opens something
  run("song_page_open", 0, 0, 0, 0), steps(3);
  CHECK(game_got(""));
  // the page stays up while the song loads: asked for again, nothing. Nor once the player is somewhere else
  CHECK(!rc_game_play_song() && !rc_game_leave_song());
  steps(3);
  CHECK(game_got(""));
  set_menu("LearnASong_PreSongTuner"), steps(1);
  CHECK(rc_game_play_song() == -1);
  set_menu("LearnASong_SongOptions"), steps(1);
  CHECK(!rc_game_play_song());
  steps(0.2);
  CHECK(game_got("+4 -4 "));
  set_menu("LearnASong_PreSongTuner"), run("set_app_focus", 0, 0, 0, 0), steps(5);
  CHECK(game_got("") && raises == 3);
  run("set_app_focus", 1, 0, 0, 0);
  // a pedal that bounces, and one thing right after the other: each waits for what the last press does
  playing(42), steps(1), nsunk = 0;
  CHECK(!rc_game_pause() && !rc_game_pause());
  steps(0.1);
  CHECK(!rc_game_pause());
  steps(0.3);
  CHECK(game_got("+5 -5 ") && !rc_game_resume());
  steps(0.3);
  set_menu("LearnASong_Pause"), sound[42] = -1, steps(2);
  CHECK(game_got("+5 -5 "));
  CHECK(!rc_game_pause());  // the song isn't heard yet, but it is going on
  set_menu("LearnASong_Game"), steps(2);
  CHECK(game_got("+5 -5 "));
  set_menu("LearnASong_Pause"), steps(3);
  CHECK(game_got(""));
  set_menu("MainMenu"), frames(80), told[0] = 0;
}

// --- the feed ----------------------------------------------------------------------------------------------------------
static int dial(void) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  snprintf(a.sun_path, sizeof a.sun_path, "%s/feed.sock", dir);
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  return connect(fd, (struct sockaddr *)&a, sizeof a) ? -1 : fd;
}
static void feed_fails(void) {  // after its socket is made: nothing of it stays
  int next = dup(0);
  close(next);
  setrlimit(RLIMIT_NOFILE, &(struct rlimit){(rlim_t)next + 1, (rlim_t)next + 1});  // one more file: none for the pipe
  char path[1000];
  struct stat st;
  snprintf(path, sizeof path, "%s/feed.sock", dir);
  CHECK(rs_feed_open(dir) == -1 && lstat(path, &st) && dup(0) == next);
}
static void feed(void) {
  char line[1500];
  rc_game_event e = {.size = sizeof e, .kind = RC_GAME_SONG_END, .menu = "M\"", .song = "A\\\x01", .time = 1.5, .hits = 2, .misses = 3, .finished = 1};
  int n = rs_feed_line(&e, line, sizeof line);
  CHECK(n == (int)strlen(line) && !strcmp(line, "{\"event\":\"end\",\"menu\":\"M\\\"\",\"song\":\"A\\\\\\u0001\",\"time\":1.500,"
                                               "\"hits\":2,\"misses\":3,\"finished\":true}\n"));
  CHECK(!rs_feed_line(&e, line, 40));
  e.kind = RC_GAME_NOTE, e.note = &note;
  CHECK(rs_feed_line(&e, line, sizeof line) && strstr(line, "\"player\":1,\"hit\":false,\"counted\":false,\"at\":2.000"));
  CHECK(strstr(line, "\"chord\":\"\",\"string\":2,\"fret\":0,\"frets\":[-1,-1,0,-1,-1,-1,-1,-1]}"));
  struct stat st;
  CHECK(!rs_feed_open(dir));
  snprintf(line, sizeof line, "%s/feed.sock", dir);
  CHECK(!stat(line, &st) && (st.st_mode & 0777) == 0600);
  int one = dial(), two = dial();
  CHECK(one >= 0 && two >= 0);
  usleep(100000);
  close(two);  // one that leaves doesn't trouble the other
  set_menu("Tuner"), frames(2);
  usleep(100000);
  ssize_t got = recv(one, line, sizeof line - 1, 0);
  CHECK(got > 0);
  line[got] = 0;
  CHECK(strstr(line, "{\"event\":\"hello\",\"feed\":1,") == line && strstr(line, "\"event\":\"state\"") && strstr(line, "\"event\":\"menu\",\"menu\":\"Tuner\""));
  CHECK(rs_feed_open(dir) == -1);  // another game has it
  close(one);
}

int main(int argc, char **argv) {
  snprintf(dir, sizeof dir, "%s/api", argc > 1 ? argv[1] : ".");
  mkdir(dir, 0700);
  if (strlen(dir) > 90) snprintf(dir, sizeof dir, "/tmp/rs-api.%d", (int)getpid()), mkdir(dir, 0700);  // (a socket's path is short)
  for (int k = 0; k < 64; k++) sound[k] = -1;
  CHECK(!rc_game_on(~(uint32_t)RC_GAME_FRAME, on_event, NULL));
  songs();
  chart();
  in_a_child(without_keys);
  modifiers_here();
  keys();
  in_a_child(without_text);
  settings();
  in_a_child(without_buttons);
  buttons();
  control();
  in_a_child(feed_fails);
  feed();
  puts("test_mod_api: ok");
  return 0;
}
