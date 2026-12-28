// The note highway for the mods (runtime/rc_highway.h, rc_notes.h, rc_play.h): this file has the hooks, once, and asks the
// mods in the order they came. One source for both editions, built as a mod is. No hook is added before a mod, or the
// chart of a player (song_chart.c), asks.
//
// Each player has a song game of their own (song_part_*), which each frame makes what comes into sight (highway_spawn),
// asks of each thing that can be hit whether it is (note_is_hit), and puts everything where it is (highway_place, one
// thing at a time in highway_place_note, by highway_point). Notes, chords and the beats' lines are all in one list.
// All of it is on the game's own thread for a song.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "highway.h"
#include "mods_shared.h"
#include "rc_highway.h"
#include "rc_mod.h"
#include "rc_notes.h"
#include "rc_play.h"
#include "rc_who.h"
#include "rs_mod_time.h"
#include "song_chart.h"

#define PLAYERS 4
#define MAX_FN 32

// --- who asked --------------------------------------------------------------------------------------------------
typedef struct { void *fn[MAX_FN], *user[MAX_FN]; int n; } list;
static list g_view, g_spot, g_spawn, g_look, g_judge, g_level, g_window;
static int put(list *l, void *fn, void *user, const char *what, const char *who) {
  if (!fn) return -1;
  if (l->n == MAX_FN) {
    fprintf(stderr, "[rc] highway: the %d places for %s are taken, none left for %s\n", MAX_FN, what, who);
    return -1;
  }
  l->user[l->n] = user;
  l->fn[l->n++] = fn;
  return 0;
}
#define EACH(l, type, call) \
  for (int k_ = 0; k_ < (l).n; k_++) { \
    type fn = (type)(l).fn[k_]; \
    void *user = (l).user[k_]; \
    RS_MOD_CALL((l).fn[k_], call); \
  }

// How many of `size` bytes a vector of the game's has, and the first
static size_t items(const char *vec, int64_t size, const char **first) {
  const char *b = rc_mod_ptr(vec + RC_OFF(std_vector_begin)), *e = rc_mod_ptr(vec + RC_OFF(std_vector_end));
  *first = b;
  return b && e > b ? (size_t)(e - b) / (size_t)size : 0;
}

// --- the players -------------------------------------------------------------------------------------------------
static int altering(void);
static void levels_back(int p), levels_forget(int p);
static struct {
  const char *game, *song;
  const void *track;             // what highway_point goes by, once it was asked
  uint32_t asked;                // the frame `view` is of
  float base;                    // the game's own seconds in that frame
  const char *over;              // the game whose song has ended,
  uint32_t over_at;              // and the frame it was last seen in
  rc_highway view;
} g_p[PLAYERS];
static uint32_t g_frame = 1;
static pthread_t g_thread;       // the game's
static int g_threaded, g_altered, g_next;  // g_next: altered before anything of the song was seen
static __thread int t_player = -1;      // whose highway is being worked on
static __thread uint32_t t_note;        // and which thing of it
static __thread int t_hide;
static __thread float t_move[3];

static int player_of(const char *game) {
  int p = RC_LD(int32_t, game + RC_OFF(song_part_player));
  return p >= 0 && p < PLAYERS ? p : -1;
}
static float time_of(int player) {
  return g_p[player].game ? RC_LD(float, g_p[player].game + RC_OFF(song_part_time)) : -1;
}
const char *rs_player_game(int player) { return player >= 0 && player < PLAYERS ? g_p[player].game : NULL; }
const char *rs_player_song(int player) { return player >= 0 && player < PLAYERS ? g_p[player].song : NULL; }

// 0 when its song is over. The game goes on with the highway until the results are up, and saves meanwhile. (A later song
// may be given the same memory, but not without some frames in between.)
static int seen(int player, const char *game) {
  if (g_p[player].over == game) {
    const uint32_t gone = g_frame - g_p[player].over_at;
    g_p[player].over_at = g_frame;
    if (gone <= 30) return 0;
  }
  g_p[player].over = NULL;
  if (g_p[player].game != game) {
    int others = 0;
    for (int p = 0; p < PLAYERS; p++) others |= p != player && g_p[p].game != NULL;
    if (!others) g_altered = g_next, g_next = 0;  // another song
    g_p[player].game = game, g_p[player].track = NULL;
  }
  g_p[player].song = rc_mod_ptr(game + RC_OFF(tone_session_song));
  return 1;
}

static int before_frame(rc_ctx *c, void *user) {
  (void)c, (void)user;
  g_thread = pthread_self();
  g_threaded = 1;
  g_frame++;
  return 0;
}
static int on_thread(void) { return g_threaded && pthread_equal(g_thread, pthread_self()); }
uint32_t rs_highway_frame(void) { return g_frame; }
int rs_highway_on_thread(void) { return on_thread(); }

static int before_place(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *game = OV_PTR(a, const char);
  int p = game ? player_of(game) : -1;
  if (p >= 0 && !seen(p, game)) p = -1;
  t_player = p;
  if (p >= 0 && g_view.n) rs_highway_parts(p, g_p[p].asked ? g_p[p].view.hide : 0);
  return 0;
}
static void after_any(rc_ctx *c, void *user) { (void)c, (void)user, t_player = -1; }

static int before_over(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *game = OV_PTR(a, const char);
  // (what is saved of the song is saved after this)
  for (int p = 0; p < PLAYERS; p++) if (g_p[p].game == game && g_p[p].song && rs_chart_changed(g_p[p].song)) g_altered = 1;
  for (int p = 0; p < PLAYERS; p++)
    if (g_p[p].game == game) rs_highway_parts(p, 0), levels_back(p), levels_forget(p), g_p[p].game = g_p[p].song = NULL, g_p[p].track = NULL, rs_highway_view_over(p),
                             g_p[p].over = game, g_p[p].over_at = g_frame;
  return 0;
}

int rs_highway_follow(void) {
  static int state;
  if (state) return state > 0 ? 0 : -1;
  state = RC_HAS_OFF(song_part_player) && RC_HAS_OFF(song_part_time) && RC_HAS_OFF(tone_session_song) &&
                  !rc_hook_add_order("game_frame", before_frame, NULL, NULL, -200) &&
                  !rc_hook_add_order("highway_place", before_place, after_any, NULL, -100) &&
                  !rc_hook_add_order("song_play_end", before_over, NULL, NULL, 100) ? 1 : -1;
  if (state < 0) fprintf(stderr, "[rc] highway: not known on this game (%s)\n", rc_target());
  return state > 0 ? 0 : -1;
}

// --- speed and length --------------------------------------------------------------------------------------------
static __thread int t_asks;
static const rc_highway *view_of(int player, float seconds) {
  if (g_p[player].asked == g_frame || !on_thread()) return &g_p[player].view;
  rc_highway *v = &g_p[player].view;
  g_p[player].asked = g_frame, g_p[player].base = seconds;
  *v = (rc_highway){.size = sizeof *v, .player = player, .time = time_of(player), .seconds = seconds, .length = 1};
  EACH(g_view, rc_highway_fn, fn(v, user));
  if (!(v->seconds >= 0.05f && v->seconds <= 60)) v->seconds = seconds;
  if (!(v->length >= 0.01f && v->length <= 100)) v->length = 1;
  return v;
}
static int before_seconds(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  t_asks = OV_I32(a);
  return 0;
}
static void after_seconds(rc_ctx *c, void *user) {
  (void)user;
  float s;
  memcpy(&s, &c->x[0], sizeof s);
  if (t_asks < 0 || t_asks >= PLAYERS || !(s > 0)) return;
  const rc_highway *v = view_of(t_asks, s);
  // (the game's setting may have changed since: what the mods made of it is a part of that)
  if (v->size && g_p[t_asks].base > 0) rc_ret_f32(c, s * (v->seconds / g_p[t_asks].base));
}

// The parts that a player's highway is without
static int before_beat(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  const char *game = OV_PTR(a, const char);
  int p = game ? player_of(game) : -1;
  if (p < 0 || !(g_p[p].view.hide & RC_HIDE_BEATS)) return 0;
  OV_RET_U64(c, 0);
  return 1;
}
static int before_lane(rc_ctx *c, void *user) {
  (void)user;
  if (t_player < 0 || !(g_p[t_player].view.hide & RC_HIDE_LANE_LIGHT)) return 0;
  ov_ret_void(c);
  return 1;
}

uint32_t rs_highway_hides(int player) { return player >= 0 && player < PLAYERS && g_p[player].game ? g_p[player].view.hide : 0; }
int rs_highway_whose(const char *game) { return game ? player_of(game) : -1; }
int rs_highway_whose_note(const char *note) {
  for (int p = 0; p < PLAYERS && RC_HAS_OFF(song_game_live); p++) {
    const char *at;
    size_t n = g_p[p].game ? items(g_p[p].game + RC_OFF(song_game_live), rc_guest_ptr_size, &at) : 0;
    for (; n--; at += rc_guest_ptr_size) if (rc_mod_ptr(at) == (const void *)note) return p;
  }
  return -1;
}

static int points(void);
int rc_highway_follow(void) { return rs_highway_follow() | rs_highway_view() | points() ? -1 : 0; }
int rc_highway_on(rc_highway_fn fn, void *user) {
  static int state;
  if (rs_highway_follow()) return -1;
  if (!state && (rc_hook_add_order("highway_make_beat", before_beat, NULL, NULL, -100) ||
                 rc_hook_add_order("lane_light", before_lane, NULL, NULL, -100))) state = -1;
  if (!state) rs_highway_parts_start();  // (without them the rest is as good)
  if (!state) state = rc_hook_add_order("highway_seconds", before_seconds, after_seconds, NULL, -100) ? -1 : 1;
  // (its length and rc_highway_spot go by the places)
  if (state < 0 || points() || put(&g_view, (void *)fn, user, "highways", RC_CALLER())) return -1;
  return 0;
}

// --- places --------------------------------------------------------------------------------------------------------
static __thread struct { const void *track; float *out, at; int fret, on; } t_point;
static __thread int t_spots;  // the mods are being asked about a place
static int before_point(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  t_point.track = OV_PTR(a, const void);
  t_point.fret = OV_I32(a) & 0xff;
  t_point.out = OV_PTR(a, float);
  t_point.at = OV_F32(a);
  t_point.on = t_player >= 0;
  for (int p = 0; p < PLAYERS && !t_point.on; p++)  // the markers on the neck, by the track alone
    if (t_point.track && g_p[p].track == t_point.track) t_player = p, t_point.on = 2;
  if (!t_point.on) return 0;
  g_p[t_player].track = t_point.track;
  const rc_highway *v = &g_p[t_player].view;
  if (v->size && v->length != 1) {
    float far = t_point.at * v->length;
    memcpy(&c->x[0], &far, sizeof far);
  }
  return 0;
}
static void after_point(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (!t_point.on || !t_point.out) return;
  rc_spot s = {.size = sizeof s, .player = t_player, .note = t_note, .fret = t_point.fret, .time = time_of(t_player),
               .at = t_point.at};
  memcpy(s.pos, t_point.out, sizeof s.pos);
  if (t_point.on == 2) t_player = -1;
  float *out = t_point.out;
  t_point.on = 0;  // (a mod may ask for a place itself)
  if (t_spots) return;  // (asked by a mod that is being asked: the game's own)
  t_spots = 1;
  EACH(g_spot, rc_spot_fn, fn(&s, user));
  t_spots = 0;
  for (int i = 0; i < 3; i++) s.pos[i] += t_hide ? -100000 : t_move[i];  // out of every camera's sight
  for (int i = 0; i < 3; i++) if (s.pos[i] != s.pos[i]) return;
  memcpy(out, s.pos, sizeof s.pos);
}
static int points(void) {
  static int state;
  if (rs_highway_follow()) return -1;
  if (!state) state = rc_hook_add_order("highway_point", before_point, after_point, NULL, -100) ? -1 : 1;
  return state > 0 ? 0 : -1;
}
int rc_highway_on_spot(rc_spot_fn fn, void *user) {
  return points() || put(&g_spot, (void *)fn, user, "places", RC_CALLER()) ? -1 : 0;
}

int rc_highway_spot(int player, int fret, float at, float pos[3]) {
  static float *room;
  if (fret < 1 || fret > 24) return -1;  // (the game gives any other the world's middle)
  if (player < 0 || player >= PLAYERS || !g_p[player].game || !g_p[player].track || !on_thread()) return -1;
  if (!room && !(room = rc_guest_alloc(3 * sizeof *room))) return -1;
  const int was = t_player;
  const uint32_t note = t_note;
  t_player = player, t_note = 0;
  uint32_t far;
  memcpy(&far, &at, 4);
  uint64_t in[4] = {(uint64_t)(uintptr_t)g_p[player].track, (uint64_t)fret, (uint64_t)(uintptr_t)room, far};
  rc_call_name_f("highway_point", in, 4, 1u << 3);
  t_player = was, t_note = note;
  memcpy(pos, room, 3 * sizeof *room);
  return 0;
}

// --- the notes ------------------------------------------------------------------------------------------------------
#define LIVE 2048  // a power of two, of all the players' together
typedef struct {
  const char *at, *note;  // the game's object, and its note in the chart
  int as_string;          // whose colour it has, -1 its own
  float row;              // and the row of the colours' picture, -1 its string's
  float scale, alpha;     // as the mods had it last
  uint32_t frame;         // it was last seen in
  rc_live l;
} live;
static live *g_live;
static uint32_t g_id;

static void fill(rc_live *l, int player, const char *note, float time) {
  *l = (rc_live){.size = sizeof *l, .player = player, .kind = RC_LIVE_BEAT, .phrase = -1, .now = time_of(player)};
  if (note) {
    rs_chart_note(note, &l->note);
    l->kind = l->note.mask & 2 ? RC_LIVE_CHORD : RC_LIVE_NOTE;
    l->phrase = RC_LD(int32_t, note + RC_OFF(sng_note_iteration));
  } else {
    l->note.time = time, l->note.string = l->note.fret = -1;
    memset(l->note.frets, -1, sizeof l->note.frets);
  }
}
static float how_far(const rc_live *l) {
  const rc_highway *v = &g_p[l->player].view;
  float s = v->size ? v->seconds : g_p[l->player].base;
  return s > 0 ? (l->note.time - l->now) / s : 0;
}
static uint32_t slot_of(const char *at) { return (uint32_t)(((uintptr_t)at >> 4) * 2654435761u) >> 8; }
// The game's object: the entry it has, or a new one. One gone may leave its memory to another, which has another note or time
static live *live_of(const char *at, int player) {
  if (!g_live && !(g_live = calloc(LIVE, sizeof *g_live))) return NULL;
  const char *note = rc_mod_ptr(at + RC_OFF(judged_note_chart));
  float time = RC_LD(float, at + RC_OFF(live_note_time));
  uint32_t h = slot_of(at), free_ = LIVE;
  for (uint32_t k = 0; k < 32; k++) {
    live *e = &g_live[(h + k) & (LIVE - 1)];
    if (e->at == at) {
      if (e->note != note || e->l.player != player || (!note && e->l.note.time != time)) {
        free_ = (h + k) & (LIVE - 1);
        break;
      }
      e->frame = g_frame;
      return e;
    }
    if (free_ == LIVE && (!e->at || g_frame - e->frame > 600)) free_ = (h + k) & (LIVE - 1);
  }
  live *e = &g_live[free_ == LIVE ? h & (LIVE - 1) : free_];
  *e = (live){.at = at, .note = note, .frame = g_frame, .as_string = -1, .row = -1, .scale = 1, .alpha = 1};
  fill(&e->l, player, note, time);
  if (!++g_id) g_id = 1;
  e->l.id = g_id;
  return e;
}
// A gem's scene node while the game shows it, else NULL. (The gem's own copy of its place isn't kept up in a song.)
static const char *node_of(const char *gem) {
  if (!gem || !RC_HAS_OFF(gem_entity) || !RC_HAS_OFF(entity_root_node) || !RC_HAS_OFF(ni_local_rotate)) return NULL;
  const char *entity = rc_mod_ptr(gem + RC_OFF(gem_entity));
  return entity && RC_LD(uint32_t, entity + RC_OFF(entity_flags)) & 1 ? rc_mod_ptr(entity + RC_OFF(entity_root_node)) : NULL;
}
static const char *shown(const char *gem) {
  const char *node = node_of(gem);
  return node && !(RC_LD(uint16_t, node + RC_OFF(ni_flags)) & 1) ? node : NULL;
}
static live *live_now(const char *at, int player) {
  live *e = live_of(at, player);
  if (!e) return NULL;
  e->l.now = time_of(player), e->l.at = how_far(&e->l);
  const char *gems, *node = NULL;
  size_t n = RC_HAS_OFF(live_note_gems) ? items(at + RC_OFF(live_note_gems), rc_guest_ptr_size, &gems) : 0;
  for (; n && !node; n--, gems += rc_guest_ptr_size) node = shown(rc_mod_ptr(gems));
  e->l.placed = node != NULL;
  if (node) memcpy(e->l.pos, node + RC_OFF(ni_local_rotate) + 9 * sizeof(float), sizeof e->l.pos);  // (its place follows)
  return e;
}

// Its gems' size and fade, once the game has placed them. The game sets either only while a gem comes into sight, so
// what the mods no longer change is put back
static uint64_t bits_of(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
// A gem has a size of its own (a chord's box is as wide as its frets), which the mods' is times of. The game's is what
// the node has, unless that is what was put there
#define SIZED 4096
static float sized(const char *node, float times) {
  static struct { const char *node; float own, put; uint32_t frame; } *seen_;
  const float now = RC_LD(float, node + RC_OFF(ni_local_scale));
  if (!seen_ && !(seen_ = calloc(SIZED, sizeof *seen_))) return now;
  uint32_t h = slot_of(node), at = SIZED;
  for (uint32_t k = 0; k < 32; k++) {
    const uint32_t i = (h + k) & (SIZED - 1);
    if (seen_[i].node == node) { at = i; break; }
    if (at == SIZED && (!seen_[i].node || g_frame - seen_[i].frame > 600)) at = i;
  }
  if (at == SIZED) return now;  // (no room: it stays as it is)
  if (seen_[at].node != node || seen_[at].put != now) seen_[at].own = now;
  seen_[at].node = node, seen_[at].frame = g_frame, seen_[at].put = seen_[at].own * times;
  return seen_[at].put;
}
static void gems_look(const char *at, float scale, float alpha, int scaled, int faded) {
  static char *name;
  if (!name && (name = rc_guest_alloc(16))) strcpy(name, "g_alphaFade");
  const char *gems;
  for (size_t n = items(at + RC_OFF(live_note_gems), rc_guest_ptr_size, &gems); n--; gems += rc_guest_ptr_size) {
    const char *gem = rc_mod_ptr(gems);
    const char *node = node_of(gem);  // (one that is hidden now too: it may be shown again later)
    if (!node) continue;
    const uint64_t size = scaled ? bits_of(sized(node, scale)) : 0;
    const uint64_t e = (uint64_t)(uintptr_t)rc_mod_ptr(gem + RC_OFF(gem_entity));
    if (scaled && rc_guest_ptr_size == 8) rc_call_name_f("entity_set_scale", (uint64_t[]){e, 1, size}, 3, 1u << 2);
    else if (scaled) rc_call_name_f("entity_set_scale", (uint64_t[]){e, size}, 2, 1u << 1);
    if (!faded) continue;
    // (the game's own mark of which of the two a gem has is there only on one that it fades itself)
    if (name) rc_call_name_f("entity_set_float", (uint64_t[]){e, (uint64_t)(uintptr_t)name, bits_of(alpha)}, 3, 1u << 2);
    if (!RC_LD(uint8_t, gem + RC_OFF(gem_fades_by_name)))
      rc_call_name_f("entity_set_alpha", (uint64_t[]){e, bits_of(alpha)}, 2, 1u << 1);
  }
}
static __thread live *t_live;
static __thread float t_scale, t_alpha;
static int before_place_note(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *at = OV_PTR(a, const char), *game = OV_PTR(a, const char);
  int p = game ? player_of(game) : -1;
  live *e = at && p >= 0 ? live_now(at, p) : NULL;
  t_live = NULL;
  if (!e) return 0;
  t_player = p, t_note = e->l.id, t_live = e;
  rc_look look = {.size = sizeof look, .as_string = -1, .scale = 1, .alpha = 1, .row = -1};
  rc_live l = e->l;
  EACH(g_look, rc_look_fn, fn(&l, &look, user));
  t_hide = look.hide;
  e->as_string = look.as_string >= 0 && look.as_string < 6 ? look.as_string : -1;
  e->row = look.row >= 0 && look.row <= 1 ? look.row : -1;
  memcpy(t_move, look.move, sizeof t_move);
  t_scale = look.scale >= 0 && look.scale <= 100 ? look.scale : 1;
  t_alpha = look.alpha >= 0 && look.alpha <= 1 ? look.alpha : 1;
  return 0;
}
static void after_place_note(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (t_live && RC_HAS_OFF(gem_entity)) {
    const int scaled = t_scale != 1 || t_live->scale != 1, faded = t_alpha != 1 || t_live->alpha != 1;
    if (scaled || faded) gems_look(t_live->at, t_scale, t_alpha, scaled, faded);
    t_live->scale = t_scale, t_live->alpha = t_alpha;
  }
  t_live = NULL;
  t_note = 0, t_hide = 0;
  memset(t_move, 0, sizeof t_move);
}
// A gem's colour is worked out by its string, each frame: another string's is worked out by that
static __thread struct { char *string, *row; char was; float at; } t_coloured;
static int before_colour(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *colour = OV_PTR(a, const char), *of = colour ? rc_mod_ptr(colour + RC_OFF(note_colour_note)) : NULL;
  t_coloured.string = t_coloured.row = NULL;
  if (!of || !g_live) return 0;
  for (uint32_t k = 0, h = slot_of(of); k < 32; k++) {
    const live *e = &g_live[(h + k) & (LIVE - 1)];
    if (e->at != of) continue;
    if (g_frame - e->frame > 2) return 0;
    if (e->row >= 0 && RC_HAS_OFF(note_colour_row) && colour[RC_OFF(note_colour_by_row)])
      t_coloured.row = (char *)colour, t_coloured.at = e->row;
    if (e->as_string < 0) return 0;
    t_coloured.string = (char *)colour + RC_OFF(note_colour_string);
    t_coloured.was = *t_coloured.string;
    *t_coloured.string = (char)e->as_string;
    return 0;
  }
  return 0;
}
static void after_colour(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (t_coloured.string) *t_coloured.string = t_coloured.was;
  if (t_coloured.row) {  // the game has just worked out its own, to be given to the gem in the next frame
    const int32_t yet = 1;
    memcpy(t_coloured.row + RC_OFF(note_colour_row), &t_coloured.at, 4);
    memcpy(t_coloured.row + RC_OFF(note_colour_state), &yet, 4);
  }
  t_coloured.string = t_coloured.row = NULL;
}
static int placing(void) {
  static int state;
  if (points() || !RC_HAS_OFF(live_note_time) || !RC_HAS_OFF(judged_note_chart)) return -1;
  if (!state) state = rc_hook_add_order("highway_place_note", before_place_note, after_place_note, NULL, -100) ||
                         rc_hook_add_order("note_colour", before_colour, after_colour, NULL, -100) ? -1 : 1;
  if (state > 0) rs_chart_start();  // (a chord's frets)
  return state > 0 ? 0 : -1;
}
int rc_note_on_look(rc_look_fn fn, void *user) {
  return placing() || put(&g_look, (void *)fn, user, "looks of a note", RC_CALLER()) ? -1 : 0;
}

int rc_notes_live(int player, rc_live *out, int max) {
  const char *game = rs_player_game(player);
  if (!game || !RC_HAS_OFF(song_game_live) || !on_thread()) return 0;
  const char *v = game + RC_OFF(song_game_live);
  const char *at = rc_mod_ptr(v + RC_OFF(std_vector_begin)), *end = rc_mod_ptr(v + RC_OFF(std_vector_end));
  int n = 0;
  for (; at && at < end && n < max; at += rc_guest_ptr_size) {
    const char *one = rc_mod_ptr(at);
    live *e = one ? live_now(one, player) : NULL;
    if (e) out[n++] = e->l;
  }
  return n;
}

// --- as they appear -------------------------------------------------------------------------------------------------
// The game asks for a note left out again each frame until it is past: what the mods said of it holds until the game
// stops asking. A changed one is a copy in the game's memory, which its object keeps for as long as it is there.
#define ASKED 512
#define COPIES 1024
static struct { const char *note; int player, what; uint32_t frame; const char *use; } g_asked[ASKED];
static char *g_copies;
static const char *g_original[COPIES];
static uint32_t g_ncopies;

const char *rs_note_original(const char *note) {
  size_t size = g_copies ? (size_t)RC_OFF(sng_note_size) : 0;
  return size && note >= g_copies && note < g_copies + COPIES * size ? g_original[(size_t)(note - g_copies) / size] : note;
}

static const char *changed(const char *note, const rc_note *want, int chord) {
  size_t size = (size_t)RC_OFF(sng_note_size);
  if (!g_copies && !(g_copies = rc_guest_alloc(COPIES * size))) return note;
  uint32_t k = g_ncopies++ % COPIES;
  char *to = g_copies + k * size;
  memcpy(to, note, size);
  g_original[k] = note;
  uint32_t mask = (want->mask & ~2u) | (chord ? 2 : 0);  // (what makes it a chord stays)
  float sustain = want->sustain > 0 && want->sustain < 600 ? want->sustain : 0;
  if (!chord && want->string >= 0 && want->string < 6 && want->fret >= 0 && want->fret <= 24) {
    memcpy(to + RC_OFF(sng_note_string), &want->string, 1);
    memcpy(to + RC_OFF(sng_note_fret), &want->fret, 1);
  }
  memcpy(to + RC_OFF(sng_note_mask), &mask, 4);
  memcpy(to + RC_OFF(sng_note_sustain), &sustain, 4);
  return to;
}

static int before_make(rc_ctx *c, void *user) {
  int chord = user != NULL;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  const char *game = OV_PTR(a, const char), *note = OV_PTR(a, const char);
  int p = game && note ? player_of(game) : -1;
  if (p < 0) return 0;
  uint32_t h = (uint32_t)(((uintptr_t)note >> 3) * 2654435761u) + (uint32_t)p;
  int at = -1;
  for (int k = 0; k < 16 && at < 0; k++) {
    int i = (int)((h + (uint32_t)k) % ASKED);
    if (g_asked[i].note == note && g_asked[i].player == p && g_frame - g_asked[i].frame <= 2) at = i;
  }
  if (at < 0) {
    for (int k = 0; k < 16 && at < 0; k++)
      if (g_frame - g_asked[(h + (uint32_t)k) % ASKED].frame > 2) at = (int)((h + (uint32_t)k) % ASKED);
    if (at < 0) at = (int)(h % ASKED);
    rc_live l;
    fill(&l, p, note, 0);
    l.at = how_far(&l);
    int what = RC_NOTE_KEEP;
    for (int k = 0; k < g_spawn.n && what != RC_NOTE_LEAVE_OUT; k++) {
      int said = RC_NOTE_KEEP;
      RS_MOD_CALL(g_spawn.fn[k], said = ((rc_spawn_fn)g_spawn.fn[k])(&l, g_spawn.user[k]));
      if (said == RC_NOTE_LEAVE_OUT || said == RC_NOTE_CHANGED) what = said;
    }
    g_asked[at].note = note, g_asked[at].player = p, g_asked[at].what = what;
    g_asked[at].use = what == RC_NOTE_CHANGED ? changed(note, &l.note, chord) : note;
    if (what != RC_NOTE_KEEP) rc_play_alter();
  }
  g_asked[at].frame = g_frame;
  if (g_asked[at].what == RC_NOTE_LEAVE_OUT) {
    OV_RET_U64(c, 0);
    return 1;
  }
  if (g_asked[at].use != note) rc_mod_set_arg(c, 2, (uint64_t)(uintptr_t)g_asked[at].use);
  return 0;
}

// When it can be hit: the object has it from the game's settings once it is made
static __thread const char *t_made_for;
static int before_made(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  t_made_for = OV_PTR(a, const char);
  return 0;
}
static void put_float(char *at, float v) { memcpy(at, &v, 4); }
static void after_made(rc_ctx *c, void *user) {
  (void)user;
  char *at = c->r[0] ? RC_HOST(c->r[0]) : NULL;
  int p = at && t_made_for ? player_of(t_made_for) : -1;
  live *e = p >= 0 ? live_now(at, p) : NULL;
  if (!e || !g_window.n) return;
  rc_window w = {.size = sizeof w, .early = -RC_LD(float, at + RC_OFF(live_note_early)), .late = RC_LD(float, at + RC_OFF(live_note_late))};
  const rc_window was = w;
  rc_live l = e->l;
  EACH(g_window, rc_window_fn, fn(&l, &w, user));
  if ((w.early == was.early && w.late == was.late) || !(w.early >= 0 && w.early < 5) || !(w.late >= 0 && w.late < 5)) return;
  const float time = RC_LD(float, at + RC_OFF(live_note_time)), more = w.late - was.late;
  put_float(at + RC_OFF(live_note_early), -w.early), put_float(at + RC_OFF(live_note_late), w.late);
  put_float(at + RC_OFF(live_note_from), time - w.early), put_float(at + RC_OFF(live_note_test_from), time - w.early);
  put_float(at + RC_OFF(live_note_to), RC_LD(float, at + RC_OFF(live_note_to)) + more);
  put_float(at + RC_OFF(live_note_test_to), RC_LD(float, at + RC_OFF(live_note_test_to)) + more);
  put_float(at + RC_OFF(live_note_missed_at), RC_LD(float, at + RC_OFF(live_note_missed_at)) + more);
  rc_play_alter();
}

static int alters(void);
static int altering(void) {
  static int state;
  if (!state) state = alters() ? -1 : 1;
  return state > 0 ? 0 : -1;
}
int rc_note_on_spawn(rc_spawn_fn fn, void *user) {
  static int state;
  if (rs_highway_follow() || altering()) return -1;
  if (!state)
    state = rc_hook_add_order("highway_make_note", before_make, NULL, NULL, -100) ||
                    rc_hook_add_order("highway_make_chord", before_make, NULL, (void *)1, -100) ? -1 : 1;
  if (state > 0) rs_chart_start();
  return state < 0 || put(&g_spawn, (void *)fn, user, "new notes", RC_CALLER()) ? -1 : 0;
}

int rc_note_on_window(rc_window_fn fn, void *user) {
  static int state;
  if (rs_highway_follow() || altering() || !RC_HAS_OFF(live_note_early)) return -1;
  if (!state)
    state = rc_hook_add_order("highway_make_note", before_made, after_made, NULL, -90) ||
                    rc_hook_add_order("highway_make_chord", before_made, after_made, NULL, -90) ? -1 : 1;
  if (state > 0) rs_chart_start();
  return state < 0 || put(&g_window, (void *)fn, user, "windows", RC_CALLER()) ? -1 : 0;
}

// --- hit or not -----------------------------------------------------------------------------------------------------
static __thread const char *t_judged, *t_judge_game;
static int before_hit(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  t_judge_game = OV_PTR(a, const char), t_judged = OV_PTR(a, const char);
  return 0;
}
static void after_hit(rc_ctx *c, void *user) {
  (void)user;
  int hit = (c->r[0] & 0xff) != 0, said = hit, p = t_judge_game ? player_of(t_judge_game) : -1;
  live *e = t_judged && p >= 0 ? live_now(t_judged, p) : NULL;
  if (!e) return;
  rc_live l = e->l;
  EACH(g_judge, rc_judge_fn, said = fn(&l, said, user) != 0);
  if (said != hit) rc_play_alter();
  c->r[0] = (uint64_t)said;
}
int rc_note_on_judge(rc_judge_fn fn, void *user) {
  static int state;
  if (rs_highway_follow() || altering() || !RC_HAS_OFF(live_note_time)) return -1;
  if (!state) state = rc_hook_add_order("note_is_hit", before_hit, after_hit, NULL, -100) ? -1 : 1;
  if (state > 0) rs_chart_start();
  return state < 0 || put(&g_judge, (void *)fn, user, "judging", RC_CALLER()) ? -1 : 0;
}

// --- the levels -----------------------------------------------------------------------------------------------------
// The level of a phrase is in the song game's table, where the game's own learning of the player goes by it as well. So
// what the mods say is there only while the notes are made.

typedef struct { const char *its, *phrases, *rows; size_t n, np; int nl; } levels_of;
static int tables_of(int p, levels_of *t) {
  const char *song = g_p[p].song, *levels, *table = rc_mod_ptr(g_p[p].game + RC_OFF(song_game_levels));
  if (!song || !table) return -1;
  t->n = items(song + RC_OFF(sng_song_iterations), RC_OFF(sng_iteration_size), &t->its);
  t->np = items(song + RC_OFF(sng_song_phrases), RC_OFF(sng_phrase_size), &t->phrases);
  t->nl = (int)items(song + RC_OFF(sng_song_levels), RC_OFF(sng_level_size), &levels);
  size_t nr = items(table + RC_OFF(level_table_rows), RC_OFF(level_row_size), &t->rows);
  if (nr < t->n) t->n = nr;
  return 0;
}
// The hardest level of a phrase in turn, -1 when there is none; and where its level now is
static int most_of(const levels_of *t, size_t k, char **level) {
  int32_t phrase = RC_LD(int32_t, t->its + k * (size_t)RC_OFF(sng_iteration_size) + RC_OFF(sng_iteration_phrase));
  if (phrase < 0 || (size_t)phrase >= t->np) return -1;
  int most = RC_LD(int32_t, t->phrases + (size_t)phrase * (size_t)RC_OFF(sng_phrase_size) + RC_OFF(sng_phrase_most));
  *level = (char *)t->rows + k * (size_t)RC_OFF(level_row_size) + RC_OFF(level_row_level);
  return most >= t->nl ? t->nl - 1 : most;
}
static float iteration_time(const levels_of *t, size_t k) {
  return RC_LD(float, t->its + k * (size_t)RC_OFF(sng_iteration_size) + RC_OFF(sng_iteration_time));
}
int rs_player_phrase(int player, float time, int32_t *level, int32_t *most) {
  levels_of t;
  *level = *most = 0;
  if (!rs_player_game(player) || !RC_HAS_OFF(song_game_levels) || !RC_HAS_OFF(sng_song_iterations) || tables_of(player, &t)) return -1;
  int at = -1;
  for (size_t k = 0; k < t.n && iteration_time(&t, k) <= time; k++) at = (int)k;
  char *row;
  int m = at < 0 ? -1 : most_of(&t, (size_t)at, &row);
  if (m >= 0) *most = m, *level = RC_LD(int32_t, row);
  return at;
}

// What the mods make of the levels stays in the game's table for the whole song, so that the notes, the hand's light, the
// camera and the phrase bar all go by it. The game's own are kept here beside it, and are back in the table while the
// game works out the next or writes them to the profile: so it never learns of the others. One the game wrote anew is
// told by not being what was put there.
static struct {
  const char *rows;
  size_t n, room;
  int32_t *was, *put;
} g_levels[PLAYERS];
static uint64_t g_learned[PLAYERS];    // each player's keeper of what is learned (level_copy)

static void levels_forget(int p) { g_levels[p].rows = NULL, g_levels[p].n = 0, g_learned[p] = 0; }
static void levels_back(int p) {
  levels_of t;
  if (!g_levels[p].rows || !g_p[p].game || tables_of(p, &t) || t.rows != g_levels[p].rows) return;
  for (size_t k = 0; k < t.n && k < g_levels[p].n; k++) {
    char *at;
    if (most_of(&t, k, &at) >= 0 && g_levels[p].put[k] == RC_LD(int32_t, at)) memcpy(at, &g_levels[p].was[k], 4);
    g_levels[p].put[k] = INT32_MIN;
  }
}
static int levels_put(int p) {  // 1: something is another than before
  levels_of t;
  if (!g_p[p].game || tables_of(p, &t)) return 0;
  if (g_levels[p].rows != t.rows || g_levels[p].n != t.n) {
    if (t.n > g_levels[p].room) {
      free(g_levels[p].was), free(g_levels[p].put);
      g_levels[p].was = malloc(t.n * 4), g_levels[p].put = malloc(t.n * 4), g_levels[p].room = t.n;
      if (!g_levels[p].was || !g_levels[p].put) return free(g_levels[p].was), free(g_levels[p].put), memset(&g_levels[p], 0, sizeof *g_levels), 0;
    }
    g_levels[p].rows = t.rows, g_levels[p].n = t.n;
    for (size_t k = 0; k < t.n; k++) g_levels[p].put[k] = INT32_MIN;
  }
  int other = 0;
  for (size_t k = 0; k < t.n; k++) {
    char *at;
    int most = most_of(&t, k, &at);
    if (most < 0) continue;
    const int32_t now = RC_LD(int32_t, at);
    if (now != g_levels[p].put[k]) g_levels[p].was[k] = now;
    const int32_t was = g_levels[p].was[k];
    int32_t level = was;
    EACH(g_level, rc_level_fn, level = fn(p, (int)k, level, most, user));
    if (level > most) level = most;
    if (level < 0) level = 0;
    if (level != now) memcpy(at, &level, 4), other = 1;
    g_levels[p].put[k] = level;
    if (level != was) rc_play_alter();
  }
  return other;
}
static int g_copying;
static void levels_copy(int p) {  // the game's second copy of them
  if (!g_learned[p]) return;
  g_copying = 1;
  OV_GUEST(level_copy, g_learned[p]);
  g_copying = 0;
}

static int before_levels(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *game = OV_PTR(a, const char);
  int p = game ? player_of(game) : -1;
  if (p < 0 || !seen(p, game)) return 0;
  if (levels_put(p)) levels_copy(p);
  return 0;
}
static int before_core(rc_ctx *c, void *user) {
  (void)c, (void)user;
  for (int p = 0; p < PLAYERS; p++) levels_back(p);
  return 0;
}
static void after_core(rc_ctx *c, void *user) {
  (void)c, (void)user;
  for (int p = 0; p < PLAYERS; p++) levels_put(p);
}
static int before_copy(rc_ctx *c, void *user) {
  (void)user;
  if (g_copying) return 0;
  OV_ARGS(a, c);
  const char *learned = OV_PTR(a, const char), *game = learned ? rc_mod_ptr(learned + RC_OFF(learned_game)) : NULL;
  int p = game ? player_of(game) : -1;
  if (p >= 0) g_learned[p] = (uint64_t)(uintptr_t)RC_GUEST(learned);
  return 0;
}
int rc_play_on_level(rc_level_fn fn, void *user) {
  static int state;
  if (rs_highway_follow() || altering()) return -1;
  if (!state)
    state = !RC_HAS_OFF(song_game_levels) || !RC_HAS_OFF(sng_song_iterations) ||
                    rc_hook_add_order("highway_spawn", before_levels, NULL, NULL, -100) ||
                    rc_hook_add_order("level_core", before_core, after_core, NULL, -100) ? -1 : 1;
  static int copies;
  if (state > 0 && !copies++ && RC_HAS_OFF(learned_game)) rc_hook_add_order("level_copy", before_copy, NULL, NULL, -100);
  return state < 0 || put(&g_level, (void *)fn, user, "levels", RC_CALLER()) ? -1 : 0;
}

// --- an altered song ------------------------------------------------------------------------------------------------
void rc_play_alter(void) {
  if (!g_altered) fprintf(stderr, "[rc] play: this song is altered by a mod%s\n",
                          rs_mods_env_on("RS_MODS_SAVE_ALTERED", 0) ? "" : ": what is learned in it isn't saved");
  g_altered = 1;
  int on = 0;
  for (int p = 0; p < PLAYERS; p++) on |= g_p[p].game != NULL;
  if (!on) g_next = 1;
}
int rc_play_altered(void) {
  for (int p = 0; p < PLAYERS; p++) if (g_p[p].song && rs_chart_changed(g_p[p].song)) return 1;
  return g_altered;
}
void rs_play_changed(void) { altering(); }

// What goes to the profile from a song: its levels, those of its phrases that are played over, and its results
static int before_level_save(rc_ctx *c, void *user) {
  (void)user;
  for (int p = 0; p < PLAYERS; p++) levels_back(p);  // (the next frame has the mods' again)
  if (!rc_play_altered() || rs_mods_env_on("RS_MODS_SAVE_ALTERED", 0)) return 0;
  ov_ret_void(c);
  return 1;
}
static int alters(void) {
  return rc_hook_add_order("level_save", before_level_save, NULL, NULL, -100) ||
         rc_hook_add_order("level_save_phrases", before_level_save, NULL, NULL, -100) ||
         rc_hook_add_order("song_stats_save", before_level_save, NULL, NULL, -100) ||
         rc_hook_add_order("score_attack_save", before_level_save, NULL, NULL, -100);
}
