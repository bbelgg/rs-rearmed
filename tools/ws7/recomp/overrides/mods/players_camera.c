// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the closer view of a highway beside another.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// What the game has for two. Each has a song camera, which the game moves along the neck and back from it: for every
// frame it works out the frets that are played now and in the seconds to come, from the first anchor to the last in
// that time, with the places of the lowest and the highest in the world (song_camera_range), and the camera eases to
// the middle of them. Its picture is the whole screen's, and a highway has the lower half of it.
//
// What is added where two highways are side by side, each in half of the width: the whole of that picture in a
// quarter of the screen makes the frets half the size they have with two players. So a piece of it is shown, of one
// size (CLOSER), round a place on the neck. The place is chosen so that the frets of the seconds to come are about its
// middle, and it stays, with nothing moving, while what is played is near enough to it (NEAR). Then it goes to the
// next such place in one even move (STIFF), with the frets still played kept in the picture until the next ones are
// due. The piece is wide enough that this is seldom. A hand that goes to and fro between places, or far and straight
// back, is not followed: it has a larger piece with all of it in, smaller frets and nothing moving, for as long as the
// part goes on so and a while after (SETTLED_S). A still picture comes before a close one.
//
// The game's camera is told to look at that place and not at its range, so it stays too; and the piece is put round
// it through the camera as it is in that frame, so whatever the camera does on its way, only the place's move is seen.
#include <math.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

// The view's numbers, all of them. Frets are counted from the middle of one to the middle of another
#define CLOSER 1.2f     // how many times as large as the whole picture: 2 would have the frets as with two players
#define NEAR 3.9f       // frets to either side of the place that need no move: a hand is 1.5
#define SEEN 4.6f       // and that are in the picture, whole, which does for what is soon over
#define SOON_S 3.f      // seconds of the song that are soon over
#define TOGETHER 7      // frets from the lowest to the highest that can have one place
#define LEAD_S 1.2f     // seconds before other frets are played for the move to begin
#define DUE_S .3f       // and for the ones still played to be let go
#define BACK_S 3.f      // a hand that is gone for less than this comes straight back
#define WIDE_MAX 9.f    // the most frets to either side that a larger piece has for that
#define AGAIN_S 12.f    // seconds in which a third place, so a second move, means a part that goes to and fro
#define AGAIN_MAX 9.f   // and the most frets to either side that a larger piece has for that
#define SETTLED_S 15.f  // how long one place has to do before the larger piece is let go
#define HAND 1.5f       // frets to either side that the game's camera is told of, or those of a larger piece
#define WHOLE_MAX 2.f   // the most of the picture's width a larger piece has: the camera is slow to go back
#define STIFF 4.f       // how fast a move is: most of the way in 3 / STIFF seconds
#define STEP_MAX_S .05  // a longer frame than this (loading, the pause menu) counts as this

static struct {
  int known;                // the game has said which frets, and the view is at some
  rs_players_place place;   // where it is to be
  float origin[3], fret;    // where fret 0 would be in the world, and the next one from it, along the second axis
  float at[2], speed[2];    // where it is on its way: the place, and how many frets to either side
  double time;              // when that was
  int said;
} g_c[RS_PLAYERS_MAX];

void rs_players_camera_song(void) { memset(g_c, 0, sizeof g_c); }

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static int holds(const rs_players_span *s, float middle, float half) {
  return s->low >= middle - half && s->high <= middle + half;
}

// The frets of those from FROM to before TO: how many to either side of the middle
static float around(const rs_players_span *s, int from, int to, float *middle) {
  int low = s[from].low, high = s[from].high;
  for (int i = from + 1; i < to; i++) {
    if (s[i].low < low) low = s[i].low;
    if (s[i].high > high) high = s[i].high;
  }
  *middle = (float)(low + high) / 2;
  return (float)(high - low) / 2;
}

// Those from FROM on that can have one place: the first that is not among them
static int together(const rs_players_span *s, int n, int from) {
  float middle;
  int i = from + 1;
  while (i < n && around(s, from, i + 1, &middle) <= TOGETHER / 2.f) i++;
  return i;
}

// Whether the place does for one: it is near enough, or in the picture and soon over
static int does(const rs_players_span *s, int n, int i, const rs_players_place *p) {
  if (p->half > 0) return holds(&s[i], p->middle, p->half);
  if (holds(&s[i], p->middle, NEAR)) return 1;
  if (!holds(&s[i], p->middle, SEEN)) return 0;
  int next = i + 1;
  while (next < n && !holds(&s[next], p->middle, NEAR) && holds(&s[next], p->middle, SEEN)) next++;
  return next < n && holds(&s[next], p->middle, NEAR) && s[next].start - s[i].start < SOON_S;
}

// Another place, for the one at I and what comes after it, while NOW is played or is the first to come
static void choose(const rs_players_span *s, int n, float time, int now, int i, rs_players_place *p) {
  const int next = together(s, n, i);
  int places = 1 + (i > now), end = next;
  for (int from = next; from < n && s[from].start < s[i].start + AGAIN_S; from = end, places++) end = together(s, n, from);
  while (end > next && s[end - 1].start >= s[i].start + AGAIN_S) end--;
  float middle, half = around(s, now, end, &middle);
  if (places < 3 || half > AGAIN_MAX) {  // not to and fro; but there and straight away again?
    half = WIDE_MAX + 1;
    if (next < n && s[next].start - s[i].start < BACK_S)
      half = around(s, now, end = next + 1, &middle);
    else if (i > now && s[now].start > time && s[i].start - s[now].start < BACK_S)
      half = around(s, now, end = next, &middle);
    if (half > WIDE_MAX) around(s, i, end = next, &middle), half = 0;
  }
  p->middle = middle;
  p->half = half > TOGETHER / 2.f ? half : 0;
  p->from = s[i].start;
  p->to = s[end - 1].start;
}

void rs_players_place_for(const rs_players_span *s, int n, float time, rs_players_place *p) {
  int now = 0;
  while (now + 1 < n && s[now + 1].start <= time) now++;
  if (!p->chosen || time < p->time - 1) choose(s, n, time, now, now, p);  // the first, or the song went back
  p->chosen = 1;
  p->time = time;
  // one thing at a time: what a place was chosen for has begun before another is, and is not asked about again
  int i = now;
  while (i < n && s[i].start <= p->to) i++;
  while (i < n && s[i].start <= time + LEAD_S && does(s, n, i, p)) i++;
  if (i < n && s[i].start <= time + LEAD_S) {
    if (time >= p->from) choose(s, n, time, now, i, p);
  } else if (p->half > 0 && time >= p->from) {  // the larger piece, until one place does for long
    const int other = together(s, n, now);
    if (other == n || s[other].start > time + SETTLED_S) {
      around(s, now, other, &p->middle);
      p->half = 0;
      p->to = s[other - 1].start;
    }
  }
  // the frets that are played stay in the picture till the next are due
  p->goal = p->middle;
  if (p->half > 0 || s[now].start > time || (now + 1 < n && s[now + 1].start <= time + DUE_S)) return;
  if (s[now].high - s[now].low > 2 * SEEN) return;
  p->goal = fmaxf(fminf(p->goal, (float)s[now].low + SEEN), (float)s[now].high - SEEN);
}

// The game's range is an object on its stack: the part of the song it is for, the spans of time of its anchors and of
// single notes outside one, in a list by time, and what it makes of them here, which is where the camera goes.
#define SPANS 128
static _Thread_local uint64_t g_range;
static int before_range(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_range = RS_G_ARG(a);
  return 0;
}

static void after_range(rc_ctx *c, void *user) {
  (void)c; (void)user;
  const uint64_t range = g_range, part = range ? rs_g_at(range, RC_OFF(camera_range_part)) : 0;
  g_range = 0;
  if (!part || !rs_players_in_song()) return;
  const uint32_t player = AT(uint32_t, part, RC_OFF(song_part_player));
  rs_players_cell cell;
  if (player >= RS_PLAYERS_MAX || !rs_players_layout(rs_players_in_song(), (int)player, &cell)) return;
  if (cell.view[1] - cell.view[0] == 1) return;

  const uint64_t end = rs_g_at(range, RC_OFF(camera_range_spans_end)), size = (uint64_t)RC_OFF(camera_span_size);
  rs_players_span s[SPANS];
  int n = 0;
  for (uint64_t at = rs_g_at(range, RC_OFF(camera_range_spans)); at < end && n < SPANS; at += size, n++) {
    const uint8_t *frets = &AT(uint8_t, at, RC_OFF(camera_span_frets));
    s[n].start = AT(float, at, RC_OFF(camera_span_start));
    s[n].low = s[n].high = frets[0];
    if (!AT(uint8_t, at, RC_OFF(camera_span_placed))) continue;  // a single note
    s[n].low = frets[0] < frets[1] ? frets[0] : frets[1];
    s[n].high = frets[0] < frets[1] ? frets[1] : frets[0];
    if (frets[0] == frets[1]) continue;
    float a[3], b[3];
    memcpy(a, &AT(float, at, RC_OFF(camera_span_low)), sizeof a);
    memcpy(b, &AT(float, at, RC_OFF(camera_span_high)), sizeof b);
    g_c[player].fret = (b[1] - a[1]) / (float)(frets[1] - frets[0]);
    memcpy(g_c[player].origin, a, sizeof a);
    g_c[player].origin[1] -= (float)frets[0] * g_c[player].fret;
  }
  if (!n || g_c[player].fret == 0 || !isfinite(g_c[player].fret)) return;
  rs_players_place_for(s, n, AT(float, part, RC_OFF(song_part_time)), &g_c[player].place);
  if (!g_c[player].known) g_c[player].at[0] = g_c[player].place.goal;
  g_c[player].known = 1;
  const float hand = fmaxf(HAND, g_c[player].place.half);
  for (int i = 0; i < 2; i++) {
    const float fret = g_c[player].place.middle + ((g_c[player].fret < 0) == i ? -hand : hand);
    AT(float, range, (i ? RC_OFF(camera_range_high) : RC_OFF(camera_range_low)) + 4) =
        g_c[player].origin[1] + fret * g_c[player].fret;
  }
}

void rs_players_follow(float want, float dt, float *at, float *speed) {  // a critically damped spring, solved
  const float off = *at - want, push = (*speed + STIFF * off) * dt, left = expf(-STIFF * dt);
  *at = want + (off + push) * left;
  *speed = (*speed - STIFF * push) * left;
}

// Where a place in the world is across the picture, as the frustum counts it (at distance 1). The camera's transform:
// nine floats whose columns are the way it looks, up and right, then its place. 0 for a place not in front of it.
static int across(const float w[12], const float p[3], float *out) {
  const float d[3] = {p[0] - w[9], p[1] - w[10], p[2] - w[11]};
  const float deep = d[0] * w[0] + d[1] * w[3] + d[2] * w[6];
  if (!(deep > 0)) return 0;
  *out = (d[0] * w[2] + d[1] * w[5] + d[2] * w[8]) / deep;
  return isfinite(*out);
}

void rs_players_closer(int player, uint64_t camera, const rs_players_cell *cell, float own[4]) {
  if (player < 0 || player >= RS_PLAYERS_MAX || !camera || cell->view[1] - cell->view[0] == 1) return;
  if (!g_c[player].known) return;
  const double t = now_s(), dt = g_c[player].time ? fmin(fmax(t - g_c[player].time, 0), STEP_MAX_S) : 0;
  g_c[player].time = t;
  float *at = g_c[player].at, *speed = g_c[player].speed, w[12], x[3];
  rs_players_follow(g_c[player].place.goal, (float)dt, &at[0], &speed[0]);
  rs_players_follow(g_c[player].place.half, (float)dt, &at[1], &speed[1]);
  memcpy(w, (const uint8_t *)RC_HOST(camera) + RC_OFF(ni_world_scale) - sizeof w, sizeof w);
  for (int i = 0; i < 3; i++) {  // the place, and the two ends of a larger piece
    const float *o = g_c[player].origin, fret = at[0] + (float)(i == 2 ? -1 : i) * (at[1] + 1);
    if (!across(w, (const float[3]){o[0], o[1] + fret * g_c[player].fret, o[2]}, &x[i])) return;
  }
  const float whole = own[1] - own[0], middle = fmaxf(fminf(x[0], own[1]), own[0]);
  if (!(whole > 0)) return;
  const float width = fminf(fmaxf(whole / CLOSER, 2 * fmaxf(fabsf(x[1] - x[0]), fabsf(x[2] - x[0]))), whole * WHOLE_MAX);
  if (!g_c[player].said) {
    g_c[player].said = 1;
    rs_mods_logf("player %d view: about fret %.1f, %.2f times as close", player + 1, at[0], whole / width);
  }
  own[0] = middle - width / 2;  // past the picture's own edge there is only more of the same
  own[1] = middle + width / 2;
  own[2] = own[3] + (own[2] - own[3]) * (width / whole);  // at the bottom, as the game's lower half
}

void rs_players_camera_start(void) {
  if (rc_hook_add_name("song_camera_range", before_range, after_range, NULL))
    rs_mods_logf("players: highways side by side are small (a hook point is missing)");
}
