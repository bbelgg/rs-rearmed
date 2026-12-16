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
// quarter of the screen makes the frets half the size they have with two players. So a part of it is taken, the one
// the hands are in, large enough to have the frets the size they have with two (CLOSER). The camera stays the
// game's, and so does its easing: what is taken is a piece of what it sees, so nothing is turned or bent by it. The
// piece is as high in the picture as the game's lower half, and its place along the neck follows the same frets the
// camera does, on the strings and some way up the highway. Frets too far apart for it, as with a wide jump, get a
// larger piece, up to the whole picture: they are never left out for the size.
#include <math.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

// The view's numbers, all of them
#define CLOSER 2.f        // how many times as large as the whole picture: 2 has the frets as with two players
#define EDGE .12f         // what is left free beside the lowest and the highest fret, in parts of the piece: they are
                          // the middles of the two, so half a fret of it is theirs
#define AHEAD 3.f         // how far up the highway the notes are looked for, in distances from the camera to the strings
#define OPEN_S .25        // seconds (a time constant) for a fret outside to come into the piece
#define CLOSE_S .9        // and for one that isn't played any more to leave it
#define START_S .8        // from the whole picture to the piece, as a song begins
#define STEP_MAX_S .1     // a longer frame than this (loading, the pause menu) counts as this

static struct {
  int known;              // the game has said which frets
  float low[3], high[3];  // where they are in the world, along the neck on the second axis
  float from, to;         // the two on that axis, as they are followed
  float near_;            // 0 the whole picture, 1 the piece
  double at;              // when that was
  int said;
} g_c[RS_PLAYERS_MAX];

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

void rs_players_camera_song(void) { memset(g_c, 0, sizeof g_c); }

// The game's range is an object on its stack: the part of the song it is for, and the two places, worked out here
static _Thread_local uint64_t g_range;
static int before_range(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_range = OV_U64(a);
  return 0;
}

static void after_range(rc_ctx *c, void *user) {
  (void)c; (void)user;
  uint64_t part = g_range ? AT(uint64_t, g_range, RC_OFF(camera_range_part)) : 0;
  if (!part || !rs_players_in_song()) return;
  const uint32_t player = AT(uint32_t, part, RC_OFF(song_part_player));
  if (player >= RS_PLAYERS_MAX) return;
  float low[3], high[3];
  memcpy(low, &AT(float, g_range, RC_OFF(camera_range_low)), sizeof low);
  memcpy(high, &AT(float, g_range, RC_OFF(camera_range_high)), sizeof high);
  // a range with no fret in it is inside out: the last one stays
  for (int i = 0; i < 3; i++)
    if (!(low[i] <= high[i])) return;
  memcpy(g_c[player].low, low, sizeof low);
  memcpy(g_c[player].high, high, sizeof high);
  if (!g_c[player].known) {
    g_c[player].from = low[1];
    g_c[player].to = high[1];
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

void rs_players_piece(const float own[4], const float hand[2], const float far[2], float closer, float out[4]) {
  const float whole = own[1] - own[0];
  const float first = fminf(hand[0], hand[1]), last = fmaxf(hand[0], hand[1]);
  float w = fminf(fmaxf(whole / closer, (last - first) / (1 - 2 * EDGE)), whole);
  float left = (fminf(first, fminf(far[0], far[1])) + fmaxf(last, fmaxf(far[0], far[1])) - w) / 2;
  // the frets on the strings come before what is up the highway, and the picture's own edge before both
  left = fminf(left, first - EDGE * w);
  left = fmaxf(left, last + EDGE * w - w);
  left = fmaxf(fminf(left, own[1] - w), own[0]);
  out[0] = left;
  out[1] = left + w;
  out[3] = own[3];
  out[2] = own[3] + (own[2] - own[3]) * (w / whole);
}

static float eased(float is, float to, double dt, double constant) {
  return to + (is - to) * (float)exp(-dt / constant);
}

void rs_players_closer(int player, uint64_t camera, const rs_players_cell *cell, float own[4]) {
  if (player < 0 || player >= RS_PLAYERS_MAX || !camera || cell->view[1] - cell->view[0] == 1) return;
  if (!g_c[player].known) return;
  const double t = now_s();
  const double dt = g_c[player].at ? fmin(fmax(t - g_c[player].at, 0), STEP_MAX_S) : 0;
  g_c[player].at = t;
  float *from = &g_c[player].from, *to = &g_c[player].to, *near_ = &g_c[player].near_;
  *from = eased(*from, g_c[player].low[1], dt, g_c[player].low[1] < *from ? OPEN_S : CLOSE_S);
  *to = eased(*to, g_c[player].high[1], dt, g_c[player].high[1] > *to ? OPEN_S : CLOSE_S);
  *near_ = eased(*near_, 1, dt, START_S);

  float w[12], hand[2], far[2], piece[4];
  memcpy(w, (const uint8_t *)RC_HOST(camera) + RC_OFF(ni_world_scale) - sizeof w, sizeof w);
  const float a[3] = {g_c[player].low[0], *from, g_c[player].low[2]};
  const float b[3] = {g_c[player].high[0], *to, g_c[player].high[2]};
  if (!across(w, a, 0, &hand[0]) || !across(w, b, 0, &hand[1]) || !across(w, a, AHEAD, &far[0]) ||
      !across(w, b, AHEAD, &far[1]))
    return;
  rs_players_piece(own, hand, far, 1 + (CLOSER - 1) * *near_, piece);
  if (!g_c[player].said && *near_ > .95f) {
    const float whole = own[1] - own[0];
    g_c[player].said = 1;
    rs_mods_logf("player %d view: %.2f times as close, %.2f to %.2f of the picture, the frets at %.2f and %.2f, "
                 "up the highway at %.2f and %.2f", player + 1, whole / (piece[1] - piece[0]),
                 (piece[0] - own[0]) / whole, (piece[1] - own[0]) / whole, (hand[0] - own[0]) / whole,
                 (hand[1] - own[0]) / whole, (far[0] - own[0]) / whole, (far[1] - own[0]) / whole);
  }
  memcpy(own, piece, sizeof piece);
}

void rs_players_camera_start(void) {
  if (rc_hook_add_name("song_camera_range", before_range, after_range, NULL))
    rs_mods_logf("players: highways side by side stay small (a hook point is missing)");
}
