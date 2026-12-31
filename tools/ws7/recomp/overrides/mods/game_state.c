// The game's state and its events for the mods (runtime/rc_game.h). One source for both editions, built as a mod is:
// the names are looked up at run time. No hook is added before a mod, or the companion feed (feed.c), asks.
//
// The menu is the UI manager's (ui_manager, ui_current_menu). A song is told by its sound events: its preview is
// "Play_<key>_Preview" ("_Invalid" with previews off), the song itself "Play_<key>", posted on the game object the game
// plays songs on. The crowd, the menus' sounds and the count-in are posted there the same way, but only a song's sound
// has a position that moves (the source position of the playing ID the post returned), so a sound is a song once its
// has. A pause stops that sound, and going on posts it again, from where it was. The counts are
// read where the game's own code reads them, or in Learn & Play where RSMods found them; every pointer on the way is
// read with a check that the memory is there.
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __APPLE__
#include <mach/mach.h>
#else
#include <sys/uio.h>
#include <unistd.h>
#endif

#include "player_info.h"
#include "rc_game.h"
#include "rc_mod.h"
#include "rc_player.h"
#include "rs_mod_time.h"
#include "song_chart.h"

#define SONG_OBJECT 0x1234u  // the game object the game plays songs on
#define MAX_ON 64

static struct { rc_game_fn fn; void *user; uint32_t kinds; } g_on[MAX_ON];
static int g_non;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
// Written by PostEvent's hooks on any thread, read by the frame, under g_lock
#define NPOSTED 16
static struct { char selected[128]; uint32_t selects, posts; struct { char song[128]; uint32_t id; } at[NPOSTED]; } g_posted;
static rc_game_state g_now = {.hits = -1, .misses = -1, .time = -1};  // the last frame's, under g_lock
static int g_known;          // hooks taken: 1, refused: -1
static __thread char t_song[128];  // the PostEvent running on this thread is this song's

// --- memory ---------------------------------------------------------------------------------------------------
static int peek(const void *at, void *out, size_t n) {
  if (!at) return 0;
#ifdef __APPLE__
  vm_size_t got = 0;
  return !vm_read_overwrite(mach_task_self(), (vm_address_t)at, n, (vm_address_t)out, &got) && got == n;
#else
  struct iovec to = {out, n}, from = {(void *)at, n};
  return process_vm_readv(getpid(), &to, 1, &from, 1, 0) == (ssize_t)n;
#endif
}
static const char *peek_ptr(const char *at) {
  uint64_t v = 0;
  if (!peek(at, &v, (size_t)rc_guest_ptr_size) || !v) return NULL;
  return rc_guest_ptr_size == 8 ? (const char *)(uintptr_t)v : RC_HOST((uint32_t)v);
}
static int peek_i32(const char *at, int32_t *v) { return peek(at, v, 4); }

// --- the sound engine -------------------------------------------------------------------------------------------
static int ak_ready(void) {
  uint64_t a = RC_ADDR(ak_initialized);
  return a && RC_LD(uint8_t, RC_A(a)) != 0;
}
typedef struct { char name[192]; int32_t pos; } scratch;
static scratch *game_memory(void) {  // what the game reads or fills is its own memory; the game thread's alone
  static scratch *s;
  if (!s) s = rc_guest_alloc(sizeof *s);
  return s;
}
static double position_as(uint32_t id, int guess) {  // guess: on from the last the engine played, by the clock
  scratch *s = id && ak_ready() ? game_memory() : NULL;
  if (!s) return -1;
  s->pos = 0;
  if ((int)OV_GUEST(ak_source_play_position, id, (uint64_t)(uintptr_t)&s->pos, (uint64_t)guess) != 1) return -1;
  return s->pos / 1000.0;
}
static double position(uint32_t id) { return position_as(id, 1); }

int rc_game_seek(double seconds) {
  scratch *s = ak_ready() ? game_memory() : NULL;
  if (!s || !g_now.playing || !(seconds < 36000)) return -1;
  snprintf(s->name, sizeof s->name, "Play_%s", g_now.song);
  int32_t ms = seconds > 0 ? (int32_t)(seconds * 1000) : 0;
  return (int)OV_GUEST(ak_seek_on_event_name, (uint64_t)(uintptr_t)s->name, SONG_OBJECT, (uint32_t)ms, 0) == 1 ? 0 : -1;
}

// "Play_<key>" -> 1, "Play_<key>_Preview" -> 2, with the key; else 0
static int song_event(const char *name, char key[128]) {
  if (!name || strncmp(name, "Play_", 5)) return 0;
  size_t n = strnlen(name, 256), tail = 0;
  if (n <= 5 || n >= 5 + 128) return 0;
  if (n > 13 && (!strcmp(name + n - 8, "_Preview") || !strcmp(name + n - 8, "_Invalid"))) tail = 8;
  memcpy(key, name + 5, n - 5 - tail);
  key[n - 5 - tail] = 0;
  return tail ? 2 : 1;
}

static int before_post(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  char key[128];
  t_song[0] = 0;
  const char *name = OV_PTR(a, const char);
  uint32_t object = (uint32_t)OV_U64(a);
  int kind = song_event(name, key);
  if (kind == 2) {
    pthread_mutex_lock(&g_lock);
    memcpy(g_posted.selected, key, sizeof key);
    g_posted.selects++;
    pthread_mutex_unlock(&g_lock);
  } else if (kind == 1 && object == SONG_OBJECT) {
    memcpy(t_song, key, sizeof key);
  }
  return 0;
}
static void after_post(rc_ctx *c, void *user) {
  (void)user;
  if (!t_song[0]) return;
  uint32_t id = (uint32_t)c->r[0];
  if (id) {
    pthread_mutex_lock(&g_lock);
    memcpy(g_posted.at[g_posted.posts % NPOSTED].song, t_song, sizeof t_song);
    g_posted.at[g_posted.posts++ % NPOSTED].id = id;
    pthread_mutex_unlock(&g_lock);
  }
  t_song[0] = 0;
}

// --- the menu --------------------------------------------------------------------------------------------------
static void menu_now(char out[64]) {
  out[0] = 0;
  uint64_t a = RC_ADDR(ui_manager);
  const char *m = a ? rc_mod_ptr((const void *)(uintptr_t)RC_A(a)) : NULL;
  if (m) m = rc_mod_ptr(m + RC_OFF(ui_current_menu));
  if (!m) return;
  const char *s = m + RC_OFF(menu_name);  // an efd string: inline while efd_str_inline points at its size word
  const char *p = rc_mod_ptr(s + RC_OFF(efd_str_inline)) == s + RC_OFF(efd_str_size) ? s : rc_mod_ptr(s);
  if (p) snprintf(out, 64, "%s", p);
}
// A song's own screens, and those that open over it (RSMods' GameState.hpp): it is on until another comes
static int song_menu(const char *m) {
  static const char *const over[] = {"RiffRepeater", "LearnASong_RiffRepeater", "RiffRepeater_AdvancedSettings", "Tuner",
                                     "MixerMenu", "HelpList", "SideList", "CalibrationMeter", NULL};
  size_t n = strlen(m);
  if ((n > 5 && !strcmp(m + n - 5, "_Game")) || (n > 6 && !strcmp(m + n - 6, "_Pause"))) return 1;
  for (int k = 0; over[k]; k++) if (!strcmp(m, over[k])) return 1;
  return 0;
}
// --- the note counts --------------------------------------------------------------------------------------------
static int counts_at(const char *s, const char *hits, const char *misses, int32_t *h, int32_t *m) {
  (void)s;
  return peek_i32(hits, h) && peek_i32(misses, m) && *h >= 0 && *m >= 0 && *h < 100000 && *m < 100000;
}
static int counts(const char *menu, int32_t *h, int32_t *m) {
  static int way = -1;  // 1 the game's own (the Mac), 2 from the UI manager (Learn & Play), 0 none
  if (way < 0) {
    if (RC_HAS_OFF(ui_note_stats_0)) way = RC_HAS_OFF(note_stats_hits) ? 2 : 0;
    else way = RC_ADDR(game_root) && RC_ADDR(note_stats_type) && RC_HAS_OFF(note_stats_hits) ? 1 : 0;
  }
  if (way == 2) {
    const char *p = peek_ptr((const char *)(uintptr_t)RC_A(RC_ADDR(ui_manager)));
    if (p) p = peek_ptr(p + RC_OFF(ui_note_stats_0));
    if (p) p = peek_ptr(p + RC_OFF(ui_note_stats_1));
    if (p) p = peek_ptr(p + RC_OFF(ui_note_stats_2));
    if (!p) return 0;
    if (!strncmp(menu, "ScoreAttack_", 12)) {
      const char *s = RC_HAS_OFF(ui_score_attack_stats) ? peek_ptr(p + RC_OFF(ui_score_attack_stats)) : NULL;
      return s && counts_at(s, s + RC_OFF(score_attack_hits), s + RC_OFF(score_attack_misses), h, m);
    }
    const char *s = peek_ptr(p + RC_OFF(ui_note_stats_3));
    return s && peek_ptr(s + RC_OFF(note_stats_track)) &&
           counts_at(s, s + RC_OFF(note_stats_hits), s + RC_OFF(note_stats_misses), h, m);
  }
  if (way != 1) return 0;
  const char *g = peek_ptr((const char *)(uintptr_t)RC_A(RC_ADDR(game_root)));
  if (g) g = peek_ptr(g + RC_OFF(game_root_state));
  if (g) g = peek_ptr(g + RC_OFF(game_state_current));
  const char *list = g ? peek_ptr(g + RC_OFF(game_components)) : NULL;
  int32_t want = 0, type;
  if (!list || !peek_i32((const char *)(uintptr_t)RC_A(RC_ADDR(note_stats_type)), &want)) return 0;
  list += RC_OFF(components_list);
  const char *at = peek_ptr(list + RC_OFF(std_vector_begin)), *end = peek_ptr(list + RC_OFF(std_vector_end));
  int64_t size = RC_OFF(component_entry_size);
  for (int n = 0; at && end && size > 0 && at < end && n < 256; at += size, n++) {
    const char *s = peek_ptr(at + RC_OFF(component_entry_component));
    if (s && peek_i32(s + RC_OFF(component_type), &type) && type == want && peek_ptr(s + RC_OFF(note_stats_track)) == g)
      return counts_at(s, s + RC_OFF(note_stats_hits), s + RC_OFF(note_stats_misses), h, m);
  }
  return 0;
}

// --- the notes judged -------------------------------------------------------------------------------------------
// The game's own thread for a song's play judges them, in the frame that is told after it
#define NJUDGED 128
static rc_judged g_judged[NJUDGED], g_judging;
static uint32_t g_njudged;
static int g_finished;  // the song came to its end
static int g_over;      // 1: it was set back to its start, or its play is over, so what comes next starts

static int before_judged(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *game = OV_PTR(a, const char);
  int hit = OV_I32(a) & 0xff;
  const char *live = OV_PTR(a, const char);
  const char *chart = live ? rc_mod_ptr(live + RC_OFF(judged_note_chart)) : NULL;
  if (!game || !chart) return 0;
  rc_judged j = {.player = RC_LD(int32_t, game + RC_OFF(song_part_player)), .hit = hit != 0};
  rs_chart_note(chart, &j.note);
  j.counted = !(j.note.mask & 0x40000) && RC_LD(int32_t, chart + RC_OFF(sng_note_iteration)) != -1;
  j.hit_time = hit ? RC_LD(float, live + RC_OFF(judged_note_hit_time)) : j.note.time;
  pthread_mutex_lock(&g_lock);
  g_judged[g_njudged++ % NJUDGED] = j;
  pthread_mutex_unlock(&g_lock);
  return 0;
}
// At the song's end, and when the player leaves it, which the pause menu does: paused
static int before_end(rc_ctx *c, void *user) {
  (void)c, (void)user;
  pthread_mutex_lock(&g_lock);
  int paused = g_now.paused;
  pthread_mutex_unlock(&g_lock);
  __atomic_store_n(&g_finished, !paused, __ATOMIC_RELAXED);
  __atomic_store_n(&g_over, 1, __ATOMIC_RELAXED);
  return 0;
}
static int before_reset(rc_ctx *c, void *user) {
  (void)c, (void)user;
  __atomic_store_n(&g_over, 1, __ATOMIC_RELAXED);
  return 0;
}

// --- the tone ---------------------------------------------------------------------------------------------------
#define PLAYERS 4
static int32_t g_tone[PLAYERS] = {-1, -1, -1, -1}, g_tone_player;
static uint32_t g_tone_new;  // a bit a player: the game asked for another since the last frame
static int before_tone(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  int player = OV_I32(a), tone = OV_I32(a);
  // (asked again each frame while a change is under way: only another tone is news)
  if (player >= 0 && player < PLAYERS && g_tone[player] != tone) {
    g_tone[player] = tone;
    __atomic_fetch_or(&g_tone_new, 1u << player, __ATOMIC_RELAXED);
  }
  return 0;
}

// --- a frame ---------------------------------------------------------------------------------------------------
static int32_t g_new_player;
static void tell(uint32_t kind, const rc_game_state *s, const char *song) {
  rc_game_event e = {.size = sizeof e, .kind = kind, .menu = s->menu, .song = song, .time = s->time, .hits = s->hits,
                     .misses = s->misses, .player = -1, .tone = -1};
  if (kind == RC_GAME_TONE) e.player = g_tone_player, e.tone = g_tone[g_tone_player];
  if (kind == RC_GAME_PLAYERS) e.player = g_new_player;
  if (kind == RC_GAME_NOTE) e.note = &g_judging, e.player = g_judging.player;
  if (kind == RC_GAME_SONG_END) e.finished = __atomic_exchange_n(&g_finished, 0, __ATOMIC_RELAXED);
  for (int k = 0; k < g_non; k++)
    if (g_on[k].kinds & kind) RS_MOD_CALL(g_on[k].fn, g_on[k].fn(&e, g_on[k].user));
}

__attribute__((weak)) double rs_game_clock(void) {  // (a test has its own)
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// The sounds posted lately that may be a song: the newest whose position has moved for a tenth of a second (one that
// goes on from a pause is at 0 for a moment first), its ID; 0 for none
#define MAYBE 8
static uint32_t new_song(char song[128], double *time) {
  static struct { char song[128]; uint32_t id; double posted, moved; } may[MAYBE];
  static uint32_t seen;
  double t = rs_game_clock();
  pthread_mutex_lock(&g_lock);
  if (g_posted.posts - seen > NPOSTED) seen = g_posted.posts - NPOSTED;
  for (; seen != g_posted.posts; seen++) {
    int to = 0;
    for (int k = 1; k < MAYBE; k++) if (may[k].posted < may[to].posted) to = k;
    memcpy(may[to].song, g_posted.at[seen % NPOSTED].song, sizeof may->song);
    may[to].id = g_posted.at[seen % NPOSTED].id;
    may[to].posted = t, may[to].moved = 0;
  }
  pthread_mutex_unlock(&g_lock);
  uint32_t id = 0;
  double posted = 0;
  for (int k = 0; k < MAYBE; k++) {
    if (!may[k].id) continue;
    double at = position(may[k].id);
    if (at > 0 && !may[k].moved) may[k].moved = t;
    if (at > 0 && t - may[k].moved >= 0.1) {
      if (may[k].posted >= posted) {
        id = may[k].id, posted = may[k].posted, *time = at;
        memcpy(song, may[k].song, sizeof may->song);
      }
      may[k].id = 0;
    } else if (t - may[k].posted > 10) {
      may[k].id = 0;
    }
  }
  return id;
}

static int ends_with(const char *s, const char *with) {
  const size_t n = strlen(s), k = strlen(with);
  return n >= k && !strcmp(s + n - k, with);
}
// On the pause menu with the song's sound still there: 1 once it stands still. Learn & Play's sound engine stops with its
// window, before the pause has ended the sound: that comes when the window is back. at: where it stands
static int stands_still(uint32_t id, int pause_menu, double t, double *at) {
  static double last, since;
  static int still;
  if (!pause_menu) { still = 0, since = 0; return 0; }
  if (still) return 1;  // (it moves for a moment as the engine starts again)
  const double now = position_as(id, 0);
  if (!since || now != last) { last = now, since = t; return 0; }
  if (now < 0 || t - since < 0.25) return 0;
  *at = now;
  return still = 1;
}

static void frame(void) {
  static uint32_t selects, id;
  static double lost;  // since when the song's sound, or its screen, is gone
  static double first;  // where the song's sound began: the pause menu's Restart posts it there again
  static int was_ready;
  if (ak_ready()) was_ready = 1;
  else if (was_ready) return;  // the game is quitting: its sound engine is gone, and a mod's calls with it
  rc_game_state old = g_now, s = {.size = sizeof s, .hits = -1, .misses = -1, .time = -1};
  menu_now(s.menu);
  pthread_mutex_lock(&g_lock);
  uint32_t new_selects = g_posted.selects;
  memcpy(s.selected, g_posted.selected, sizeof s.selected);
  pthread_mutex_unlock(&g_lock);

  double t = rs_game_clock(), at = 0;
  char song[128];
  uint32_t new_id = new_song(song, &at);
  // The same song's sound again goes on, unless the song was set back to its start: after a pause near where it stopped,
  // and with no pause from wherever Riff Repeater has gone to
  int on = song_menu(s.menu);
  int goes_on = new_id && old.playing && !__atomic_load_n(&g_over, __ATOMIC_RELAXED) && !strcmp(song, old.song) &&
                (!old.paused || (at > old.time - 5 && (at > first + 0.3 || at >= old.time || strstr(s.menu, "Riff"))));
  int started = new_id && !goes_on;
  if (new_id) __atomic_store_n(&g_over, 0, __ATOMIC_RELAXED);
  if (started) first = at;
  if (new_id) id = new_id;
  s.playing = new_id || old.playing;
  memcpy(s.song, new_id ? song : old.song, sizeof s.song);
  if (s.playing) {
    s.time = position(id);
    if (stands_still(id, on && !new_id && ends_with(s.menu, "_Pause"), t, &old.time)) s.time = -1;
    int sound = s.time >= 0, game = on && ends_with(s.menu, "_Game");
    // On a screen over the song its sound is gone for as long as the pause lasts. In the game itself it is over then,
    // and so it is on a screen of something else; each may be a moment behind the other, so has a second to be right.
    // What was paused stays so until then, wherever the player goes from the pause menu.
    s.paused = !sound && (old.paused || (on && !game));
    if (sound && on) lost = 0;
    else if (on && !game) lost = 0;
    else if (!lost) lost = t;
    else if (t - lost > (on && old.paused ? 5 : 1)) s.playing = 0;
    if (!sound) s.time = old.time;
  }
  if (s.playing) {
    if (!counts(s.menu, &s.hits, &s.misses)) s.hits = s.misses = -1;
  } else {
    s.song[0] = 0;
    s.time = -1;
    s.paused = 0;
    lost = 0;
  }
  pthread_mutex_lock(&g_lock);
  g_now = s;
  pthread_mutex_unlock(&g_lock);

  if (strcmp(s.menu, old.menu)) tell(RC_GAME_MENU, &s, s.song);
  if (new_selects != selects && strcmp(s.selected, old.selected)) tell(RC_GAME_SONG_SELECTED, &s, s.selected);
  selects = new_selects;
  if (old.playing && (started || !s.playing)) {
    rc_game_state last = old;  // the counts and the time it ended with
    memcpy(last.menu, s.menu, sizeof last.menu);
    tell(RC_GAME_SONG_END, &last, old.song);
  }
  if (rs_chart_frame()) tell(RC_GAME_CHART, &s, s.song);
  if (started) tell(RC_GAME_SONG_START, &s, s.song);
  else if (s.playing && s.paused != old.paused) tell(s.paused ? RC_GAME_SONG_PAUSE : RC_GAME_SONG_RESUME, &s, s.song);
  if (s.playing && !started && s.hits >= 0 && old.hits >= 0 && (s.hits > old.hits || s.misses > old.misses))
    tell(RC_GAME_NOTES, &s, s.song);
  uint32_t players = rs_players_new();
  for (int p = 0; players >> p; p++)
    if (players >> p & 1) g_new_player = p, tell(RC_GAME_PLAYERS, &s, s.song);
  static uint32_t judged;
  if (g_njudged - judged > NJUDGED) judged = g_njudged - NJUDGED;
  for (int more = judged != g_njudged; more;) {
    pthread_mutex_lock(&g_lock);
    g_judging = g_judged[judged++ % NJUDGED];
    more = judged != g_njudged;
    pthread_mutex_unlock(&g_lock);
    tell(RC_GAME_NOTE, &s, s.song);
  }
  uint32_t tones = __atomic_exchange_n(&g_tone_new, 0, __ATOMIC_RELAXED);
  for (g_tone_player = 0; tones && g_tone_player < PLAYERS; g_tone_player++)
    if (tones >> g_tone_player & 1) tell(RC_GAME_TONE, &s, s.song);
  g_tone_player = 0;
  tell(RC_GAME_FRAME, &s, s.song);
}
static void after_frame(rc_ctx *c, void *user) {
  (void)user;
  uint64_t r0 = c->r[0];
  frame();
  c->r[0] = r0;
}

static int start(void) {
  if (g_known) return g_known > 0;
  g_known = -1;
  if (!RC_ADDR(ui_manager) || !RC_HAS_OFF(ui_current_menu) || !RC_HAS_OFF(menu_name) || !RC_HAS_OFF(efd_str_size) ||
      !RC_HAS_OFF(efd_str_inline) || rc_hook_add_order("game_frame", NULL, after_frame, NULL, -100))
    fprintf(stderr, "[rc] game state: not known on this game (%s): no events for the mods that ask\n", rc_target());
  else {
    g_known = 1;
    if (rc_hook_add_order("ak_post_event_name", before_post, after_post, NULL, 100))
      fprintf(stderr, "[rc] game state: no songs (the hook on the sound events was refused), menus only\n");
    rc_hook_add_order("song_play_end", before_end, NULL, NULL, -100);
    rc_hook_add_order("song_play_reset", before_reset, NULL, NULL, -100);
    if (rc_hook_add_order("tone_change", before_tone, NULL, NULL, -100))
      fprintf(stderr, "[rc] game state: no tones (the hook on their change was refused)\n");
  }
  return g_known > 0;
}

int rc_game_on(uint32_t kinds, rc_game_fn fn, void *user) {
  if (!fn || !start()) return -1;
  if (g_non == MAX_ON) {
    fprintf(stderr, "[rc] game state: its %d places are taken\n", MAX_ON);
    return -1;
  }
  static uint32_t asked;
  uint32_t more = kinds & ~asked;  // these two have hooks of their own, for the first that asks
  asked |= kinds;
  if (more & RC_GAME_NOTE && (!RC_HAS_OFF(judged_note_chart) || rc_hook_add_order("note_judged", before_judged, NULL, NULL, -100)))
    fprintf(stderr, "[rc] game state: the notes judged aren't known here\n");
  if (more & (RC_GAME_NOTE | RC_GAME_CHART) && rs_chart_start())  // (a chord judged takes its frets and name from it)
    fprintf(stderr, "[rc] game state: a song's chart isn't known here\n");
  if (more & RC_GAME_PLAYERS && rc_player_follow()) fprintf(stderr, "[rc] game state: who plays isn't known here\n");
  g_on[g_non].fn = fn, g_on[g_non].user = user, g_on[g_non].kinds = kinds;
  g_non++;
  return 0;
}

int rc_game_get(rc_game_state *out) {
  if (!out || !start()) return -1;
  uint32_t n = out->size < sizeof g_now ? out->size : sizeof g_now;
  if (n < sizeof(uint32_t)) return -1;
  pthread_mutex_lock(&g_lock);
  memcpy(out, &g_now, n);
  pthread_mutex_unlock(&g_lock);
  out->size = n;
  return 0;
}
