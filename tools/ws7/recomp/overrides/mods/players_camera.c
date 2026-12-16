// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the closer view of a highway beside another.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. Each has a song camera, which the game moves along the neck and back from it: for every
// frame it works out the frets that are played now and in the seconds to come, from the first anchor to the last in
// that time, as the places in the world of the lowest and the highest (song_camera_range), and the camera eases to
// the middle of them, further off the more there are. Its picture is the whole screen's, and a highway has the
// lower half of it.
//
// What is added where two highways are side by side, each in half of the width: the whole of that picture in a
// quarter of the screen makes the frets half the size they have with two players. So a piece of it is taken, small
// enough to have the frets the size they have with two (CLOSER): it stays that size, and what it shows shifts. The
// camera stays the game's, and so do its easing and its way back from the neck for frets far apart, which makes them
// smaller with two players too. The piece is as high in the picture as the game's lower half.
//
// Its place along the neck is the anchor's that is played: the frets of that one on the strings, and as far as there
// is room where they come down the highway. The range has the anchors of the seconds to come one by one, with their
// times. As the next comes near (NEXT_S before it) the piece glides towards it, as far as it can with the frets that
// are played still whole in it; where the two don't fit together the rest of the way is made just before the change
// (OVER_S), so that the next frets are there when they are played. Only an anchor that is too wide by itself gets a
// larger piece, and not much (LEAST).
#include <math.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

// The view's numbers, all of them
#define CLOSER 2.f     // how many times as large as the whole picture: 2 has the frets as with two players
#define LEAST 1.7f     // and never less than this, however wide an anchor is
#define EDGE .12f      // what is left free beside the lowest and the highest fret, in parts of the piece: they are the
                       // middles of the two, so half a fret of it is theirs
#define AHEAD 3.f      // how far up the highway the notes are looked for, in distances from the camera to the strings
#define NEXT_S 1.3f    // seconds of the song before an anchor for the piece to begin to go to it
#define OVER_S .35f    // and for it to leave the frets still played, where the two don't fit
#define EASE_S .25     // seconds (a time constant) for what comes without notice: a jump in the song, an anchor that
                       // was not in the range till it was near
#define START_S .8     // from the whole picture to the piece, as a song begins
#define STEP_MAX_S .1  // a longer frame than this (loading, the pause menu) counts as this

typedef struct {
  uint8_t frets[2];       // the lowest and the highest
  float low[3], high[3];  // where they are in the world, along the neck on the second axis
} anchor;

static struct {
  int known;              // the game has said which frets
  anchor now, next;       // the one that is played, and the next with other frets, if it is in the range
  int has_next;
  float until;            // seconds of the song to it
  float near_;            // 0 the whole picture, 1 the piece
  double at;              // when that was
  uint8_t was[4];         // the frets of the two in the last frame
  int shown;              // there was one
  float left, width;      // where the piece was in it
  float off[2];           // what is left of a step in those two, on its way to nothing
  int said;
} g_c[RS_PLAYERS_MAX];

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

void rs_players_camera_song(void) { memset(g_c, 0, sizeof g_c); }

// The game's range is an object on its stack: the part of the song it is for, and the anchors' spans of time, one
// after another, whose frets' places are worked out here. One that begins before now is given as beginning about now.
// Among them are single notes outside an anchor, with no places: they are passed over.
static _Thread_local uint64_t g_range;
static int before_range(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_range = OV_U64(a);
  return 0;
}

static float span_start(uint64_t span) { return AT(float, span, RC_OFF(camera_span_start)); }

static void span_anchor(uint64_t span, anchor *out) {
  memcpy(out->frets, &AT(uint8_t, span, RC_OFF(camera_span_frets)), sizeof out->frets);
  memcpy(out->low, &AT(float, span, RC_OFF(camera_span_low)), sizeof out->low);
  memcpy(out->high, &AT(float, span, RC_OFF(camera_span_high)), sizeof out->high);
}

static void after_range(rc_ctx *c, void *user) {
  (void)c; (void)user;
  uint64_t part = g_range ? AT(uint64_t, g_range, RC_OFF(camera_range_part)) : 0;
  if (!part || !rs_players_in_song()) return;
  const uint32_t player = AT(uint32_t, part, RC_OFF(song_part_player));
  if (player >= RS_PLAYERS_MAX) return;
  const float time = AT(float, part, RC_OFF(song_part_time));
  const uint64_t end = AT(uint64_t, g_range, RC_OFF(camera_range_spans_end)), size = (uint64_t)RC_OFF(camera_span_size);
  const uint64_t begin = AT(uint64_t, g_range, RC_OFF(camera_range_spans));
  uint64_t now = 0, next = 0;
  for (uint64_t s = begin; s && s + size <= end; s += size) {  // the last that has begun, or the first of all
    if (!AT(uint8_t, s, RC_OFF(camera_span_placed))) continue;
    if (!now || span_start(s) <= time) now = s;
    else break;
  }
  if (!now) return;  // the last one stays
  for (uint64_t s = now + size; s + size <= end && !next; s += size)
    if (AT(uint8_t, s, RC_OFF(camera_span_placed)) &&
        memcmp(&AT(uint8_t, s, RC_OFF(camera_span_frets)), &AT(uint8_t, now, RC_OFF(camera_span_frets)), 2))
      next = s;
  span_anchor(now, &g_c[player].now);
  g_c[player].has_next = next != 0;
  if (next) {
    span_anchor(next, &g_c[player].next);
    g_c[player].until = span_start(next) - time;
  }
  g_c[player].known = 1;
}

// Where a place in the world is across the picture, as the frustum counts it (at distance 1), and `ahead` times as far
// up the highway. The camera's transform: nine floats whose columns are the way it looks, up and right, then its place.
// The highway goes the way the camera looks along the world's first axis. 0 for a place that isn't in front of it.
static int across(const float w[12], const float p[3], float ahead, float *out) {
  float d[3] = {p[0] - w[9], p[1] - w[10], p[2] - w[11]};
  float deep = d[0] * w[0] + d[1] * w[3] + d[2] * w[6];
  if (!(deep > 0)) return 0;
  d[0] += w[0] < 0 ? -ahead * deep : ahead * deep;
  deep = d[0] * w[0] + d[1] * w[3] + d[2] * w[6];
  if (!(deep > 0)) return 0;
  *out = (d[0] * w[2] + d[1] * w[5] + d[2] * w[8]) / deep;
  return isfinite(*out);
}

// The piece for an anchor alone, from where its frets are across the picture: `at` on the strings, the lowest and the
// highest, then up the highway
typedef struct {
  float first, last;    // its frets on the strings
  float left, width;    // the piece
  float from, to;       // where its left edge can be with them whole in it
} place;

static place place_of(const float own[4], const float at[4], float closer, float least) {
  const float whole = own[1] - own[0];
  place p;
  p.first = fminf(at[0], at[1]);
  p.last = fmaxf(at[0], at[1]);
  p.width = fminf(fmaxf(whole / closer, (p.last - p.first) / (1 - 2 * EDGE)), whole / least);
  p.from = p.last + EDGE * p.width - p.width;
  p.to = p.first - EDGE * p.width;
  if (p.from > p.to) p.from = p.to = (p.from + p.to) / 2;  // wider than that: as much beyond one side as the other
  const float middle = (fminf(p.first, fminf(at[2], at[3])) + fmaxf(p.last, fmaxf(at[2], at[3]))) / 2;
  p.left = fmaxf(fminf(middle - p.width / 2, p.to), p.from);
  return p;
}

static float even(float part) {  // 0 to 1 with no jerk at either end
  part = fmaxf(fminf(part, 1), 0);
  return part * part * (3 - 2 * part);
}

void rs_players_piece(const float own[4], const float now[4], const float *next, float until, float near_,
                      float *left, float *width) {
  const float closer = 1 + (CLOSER - 1) * near_, least = 1 + (LEAST - 1) * near_;
  const place a = place_of(own, now, closer, least);
  *left = a.left;
  *width = a.width;
  if (!next || until >= NEXT_S) return;
  const place b = place_of(own, next, closer, least);
  // as far as the frets that are played let it, then the rest; which is nothing when it can be there already
  const float stop = fmaxf(fminf(b.left, a.to), a.from), over = even(1 - until / OVER_S);
  const float go = even((NEXT_S - until) / (NEXT_S - OVER_S));
  *left = a.left + (stop - a.left) * go + (b.left - stop) * over;
  *width = a.width + (b.width - a.width) * over;
}

// An anchor across the picture: 0 when some of it isn't in front of the camera
static int across_all(const float w[12], const anchor *a, float out[4]) {
  return across(w, a->low, 0, &out[0]) && across(w, a->high, 0, &out[1]) && across(w, a->low, AHEAD, &out[2]) &&
         across(w, a->high, AHEAD, &out[3]);
}

void rs_players_closer(int player, uint64_t camera, const rs_players_cell *cell, float own[4]) {
  if (player < 0 || player >= RS_PLAYERS_MAX || !camera || cell->view[1] - cell->view[0] == 1) return;
  if (!g_c[player].known) return;
  const double t = now_s();
  const double dt = g_c[player].at ? fmin(fmax(t - g_c[player].at, 0), STEP_MAX_S) : 0;
  g_c[player].at = t;
  float *near_ = &g_c[player].near_, *off = g_c[player].off;
  *near_ = 1 - (1 - *near_) * (float)exp(-dt / START_S);

  float w[12], now[4], next[4], left, width;
  memcpy(w, (const uint8_t *)RC_HOST(camera) + RC_OFF(ni_world_scale) - sizeof w, sizeof w);
  if (!across_all(w, &g_c[player].now, now)) return;
  const int has = g_c[player].has_next && across_all(w, &g_c[player].next, next);
  rs_players_piece(own, now, has ? next : NULL, g_c[player].until, *near_, &left, &width);

  // Other anchors than in the last frame: the piece is at the next already when that one is simply played now. What
  // it isn't, goes slowly
  uint8_t is[4] = {g_c[player].now.frets[0], g_c[player].now.frets[1], 0, 0};
  if (has) memcpy(is + 2, g_c[player].next.frets, 2);
  if (g_c[player].shown && memcmp(is, g_c[player].was, sizeof is)) {
    off[0] = g_c[player].left - left;
    off[1] = g_c[player].width - width;
  } else {
    for (int i = 0; i < 2; i++) off[i] *= (float)exp(-dt / EASE_S);
  }
  memcpy(g_c[player].was, is, sizeof is);
  g_c[player].shown = 1;
  const float whole = own[1] - own[0];
  width = fminf(width + off[1], whole);
  left = fmaxf(fminf(left + off[0], own[1] - width), own[0]);  // never past the picture's own edge
  g_c[player].left = left;
  g_c[player].width = width;

  if (!g_c[player].said && *near_ > .95f) {
    g_c[player].said = 1;
    rs_mods_logf("player %d view: %.2f times as close, %.2f to %.2f of the picture, the frets at %.2f and %.2f, "
                 "up the highway at %.2f and %.2f", player + 1, whole / width, (left - own[0]) / whole,
                 (left + width - own[0]) / whole, (now[0] - own[0]) / whole, (now[1] - own[0]) / whole,
                 (now[2] - own[0]) / whole, (now[3] - own[0]) / whole);
  }
  own[0] = left;
  own[1] = left + width;
  own[2] = own[3] + (own[2] - own[3]) * (width / whole);
}

void rs_players_camera_start(void) {
  if (rc_hook_add_name("song_camera_range", before_range, after_range, NULL))
    rs_mods_logf("players: highways side by side are small (a hook point is missing)");
}
