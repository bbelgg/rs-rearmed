// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the view of a highway beside another.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch at 2.
//
// What the game has for two. Each has a song camera, which the game moves along the neck and back from it: for every
// frame it works out the frets that are played now and in the seconds to come, from the first anchor to the last in
// that time, with the places of the lowest and the highest in the world (song_camera_range), and the camera eases to
// the middle of them. Its picture is the whole screen's, and a highway has the lower half of it. The frets of its
// neck are not of one width: they get narrower up the neck, as a guitar's do.
//
// Where two highways are side by side, each in half of the width, there are two views to choose from
// (RS_MODS_PLAYERS_VIEW). Normal is the game's own: its camera and the whole of its picture in a quarter of the
// screen, where the frets are half the size they have with two players and the picture's upper half is empty.
// Optimized, the default, is ours, and all of the rest here.
//
// The optimized view shows a piece of the neck of one width (SHOWN) round a place on it, and as much of the height
// as has the highway in it, a little taller than it is wide (TALL), so that the highway fills its part of the screen.
// The place is chosen so that the frets of the seconds to come are about its middle, and it stays, with nothing
// moving, while what is played is near enough to it (NEAR). Then it goes to the next such place in one even move
// (STIFF), with the frets still played kept in the picture until the next ones are due. A hand that goes to and fro
// between places, or far and straight back, is not followed: it has a larger piece with all of it in and nothing
// moving, until one place will do for the next SETTLED_S seconds. A larger piece scales both ways together after
// a little narrowing (SQUEEZE), so the notes keep their shape. A still picture comes before a close one.
//
// The upper two highways have the bar of the song's phrases over the top of their quarters, and the far end of the
// highway under it. The lower two have nothing there but the lyrics, at the left, so theirs is a smaller piece
// (CLOSER), and the highway is larger, up to under the lyrics (rs_players_scale). The places and the moves are the
// same as the upper two's, so that the lower two move as seldom: only what a piece has whole to either side is less.
//
// Places are counted along the neck in the world, in frets as wide as those by the nut (UNIT), from what the game
// says of each anchor: so the piece has more frets in it up the neck, where a hand goes further without a move.
//
// The game's camera is told to look at that place and not at its range, so it stays as close as it gets; and it is
// put straight in front of the place for each frame, since the game moves it there over many seconds, and a picture
// taken from the side has the highway slanting across it. So only the place's own move is seen.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

// The view's numbers, all of them. Along the neck they are in frets by the nut, from the middle of one to the middle
// of another: by the nut eight frets are 6.5 from the first's middle to the last's, and from the twelfth up eleven are
#define UNIT 5.8f       // a fret by the nut in the world, the game's own measure
#define SHOWN 9.5f      // how much of the neck is across the picture: the game's own has 13 at its closest
#define CLOSER .87f     // and, as much of it, where no bar is over the quarter: the far end of the highway is then
                        // under the lyrics, where above it is under the bar
#define TALL 4.85f      // and how much of the height, up from BELOW the line the frets' numbers are on
#define BELOW .6f
#define SQUEEZE 1.05f   // how many times narrower a larger piece gets before it gets lower too
#define NEAR 3.6f       // to either side of the place, what needs no move: a hand by the nut is 1.5
#define MARGIN 1.f      // room beyond the outer fret centres when opening out
#define SEEN 4.05f      // and what is in the picture, whole, which does for what is soon over: a smaller piece has
                        // as much less as it has to either side
#define SOON_S 3.f      // seconds of the song that are soon over
#define TOGETHER 7.2f   // from the lowest to the highest of what can have one place
#define LEAD_S 1.2f     // seconds before other frets are played for the move to begin
#define BACK_S 3.f      // a hand that is gone for less than this comes straight back
#define WIDE_MAX 7.5f   // the most to either side that a larger piece has for that
#define AGAIN_S 6.f     // seconds in which a third place, so a second move, means a part that goes to and fro
#define AGAIN_MAX 7.5f  // and the most to either side that a larger piece has for that
#define SETTLED_S 6.f   // how long one place has to do before the larger piece is let go
#define HAND 1.5f       // to either side, what the game's camera is told of
#define EDGE 2.f        // past the middle of the first fret and of the last, what the picture has at most: by the
                        // nut a chord's name is there
#define LAST 24         // the last fret of a neck
#define STIFF 5.f       // how fast a move is: most of the way in 3 / STIFF seconds
#define STEP_MAX_S .05  // a longer frame than this (loading, the pause menu) counts as this

static int g_normal;  // the game's own view is asked for
static struct {
  int known;                // the game has said which frets, and the view is at some
  rs_players_place place;   // where it is to be
  float pos[RS_PLAYERS_FRETS];  // where each fret is along the neck in the world, for those the game has said,
  uint32_t has;                 // a bit each
  float line[2];            // the other two of a place on the neck's line, where the frets' numbers are
  float zero, way;          // where the counting begins in the world, and which way it goes: 0 before it is known
  float scale;              // how large its usual piece is, against SHOWN
  float at[2], speed[2];    // where it is on its way: the place, and how much to either side
  double time;              // when that was
  float look[2];            // the way its camera looks, along the highway and down, where it was put straight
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

// The same of a place: at an end of the neck it has all there is to that side
static int has(const rs_players_span *s, const rs_players_place *p, float half) {
  const int ends = p->most > p->least;
  return (s->low >= p->middle - half || (ends && p->middle <= p->least)) &&
         (s->high <= p->middle + half || (ends && p->middle >= p->most));
}

// A place for the usual piece: not so near an end of the neck that the picture has what is past it
static float kept(const rs_players_place *p, float middle) {
  return p->most > p->least ? fminf(fmaxf(middle, p->least), p->most) : middle;
}

// The frets of those from FROM to before TO: how many to either side of the middle
static float around(const rs_players_span *s, int from, int to, float *middle) {
  float low = s[from].low, high = s[from].high;
  for (int i = from + 1; i < to; i++) {
    if (s[i].low < low) low = s[i].low;
    if (s[i].high > high) high = s[i].high;
  }
  *middle = (low + high) / 2;
  return (high - low) / 2;
}

// Those from FROM on that can have one place: the first that is not among them
static int together(const rs_players_span *s, int n, int from) {
  float middle;
  int i = from + 1;
  while (i < n && around(s, from, i + 1, &middle) <= TOGETHER / 2.f) i++;
  return i;
}

// What the usual piece round a place has whole to either side
static float seen(const rs_players_place *p) { return p->seen > 0 ? p->seen : SEEN; }

// Ease the two edges together. Starting the width at zero would leave the view at its usual
// width for the first part of the move, losing the frets we are leaving before it opens out.
static float usual(const rs_players_place *p) { return SHOWN / 2 + (seen(p) - SEEN) - MARGIN; }

// Whether the place does for one: it is near enough, or in the picture and soon over
static int does(const rs_players_span *s, int n, int i, const rs_players_place *p) {
  if (p->half > 0) return holds(&s[i], p->middle, p->half);
  if (has(&s[i], p, NEAR)) return 1;
  if (!has(&s[i], p, seen(p))) return 0;
  int next = i + 1;
  while (next < n && !has(&s[next], p, NEAR) && has(&s[next], p, seen(p))) next++;
  return next < n && has(&s[next], p, NEAR) && s[next].start - s[i].start < SOON_S;
}

// Another place, for the one at I and what comes after it, while NOW is played or is the first to come
static void choose(const rs_players_span *s, int n, float time, int now, int i, rs_players_place *p) {
  const int next = together(s, n, i);
  const float until = s[i].start + AGAIN_S;
  int places = 1 + (i > now), end = next;
  for (int from = next; from < n && s[from].start < until; from = end, places++) end = together(s, n, from);
  while (end > next && s[end - 1].start >= until) end--;
  float middle, half = around(s, now, end, &middle);
  if (places < 3 || half > AGAIN_MAX) {  // not to and fro; but there and straight away again?
    half = WIDE_MAX + 1;
    if (next < n && s[next].start - s[i].start < BACK_S)
      half = around(s, now, end = next + 1, &middle);
    else if (i > now && s[now].start > time && s[i].start - s[now].start < BACK_S)
      half = around(s, now, end = next, &middle);
    if (half > WIDE_MAX) around(s, i, end = next, &middle), half = 0;
  }
  p->half = half > TOGETHER / 2.f ? half : 0;
  p->middle = p->half > 0 ? middle : kept(p, middle);
  p->from = s[i].start;
  p->to = s[end - 1].start;
  p->goal = p->middle;
  p->reach = fmaxf(p->half, usual(p));
  if (!p->half && i > now && s[now].start <= time) {
    // Open just enough for the current hand through the first anchor of the new one.
    // Keep that target through intervening notes so the view makes one continuous move.
    float centre;
    const float span = around(s, now, i + 1, &centre);
    p->reach = fmaxf(p->reach, span);
    const float room = p->reach - span;
    p->goal = fmaxf(centre - room, fminf(p->middle, centre + room));
  }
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
      p->middle = kept(p, p->middle);
      p->half = 0;
      p->to = s[other - 1].start;
    }
  }
  if (time >= p->from) {
    p->goal = p->middle;
    p->reach = fmaxf(p->half, usual(p));
  }
}

int rs_players_fret_place(const float *pos, uint32_t has, int fret, float *out) {
  if (fret < 0 || fret >= RS_PLAYERS_FRETS) return 0;
  int below[2] = {-1, -1}, above[2] = {-1, -1};  // the nearest two that are known, to either side
  for (int i = fret; i >= 0 && below[1] < 0; i--)
    if (has >> i & 1) below[below[0] >= 0] = i;
  for (int i = fret; i < RS_PLAYERS_FRETS && above[1] < 0; i++)
    if (has >> i & 1) above[above[0] >= 0] = i;
  const int a = below[0] >= 0 && above[0] >= 0 ? below[0] : below[1] >= 0 ? below[1] : above[0];
  const int b = below[0] >= 0 && above[0] >= 0 ? above[0] : below[1] >= 0 ? below[0] : above[1];
  if (a < 0 || b < 0) return 0;
  *out = a == b ? pos[a] : pos[a] + (pos[b] - pos[a]) * (float)(fret - a) / (float)(b - a);
  return 1;
}

// The game's range is an object on its stack: the part of the song it is for, the spans of time of its anchors and of
// single notes outside one, in a list by time, and what it makes of them here, which is where the camera goes. An
// anchor's span has the places of its two frets; a single note's has none, and gets its place from those.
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
  const float scale = g_c[player].scale = rs_players_scale(&cell);

  const uint64_t first = rs_g_at(range, RC_OFF(camera_range_spans)), end = rs_g_at(range, RC_OFF(camera_range_spans_end));
  const uint64_t size = (uint64_t)RC_OFF(camera_span_size);
  for (uint64_t at = first; at < end; at += size) {  // what it says of the neck
    if (!AT(uint8_t, at, RC_OFF(camera_span_placed))) continue;
    const uint8_t *frets = &AT(uint8_t, at, RC_OFF(camera_span_frets));
    const float *low = &AT(float, at, RC_OFF(camera_span_low)), *high = &AT(float, at, RC_OFF(camera_span_high));
    if (!isfinite(low[1]) || !isfinite(high[1])) continue;
    for (int i = 0; i < 2; i++)
      if (frets[i] < RS_PLAYERS_FRETS) {
        g_c[player].pos[frets[i]] = (i ? high : low)[1];
        g_c[player].has |= 1u << frets[i];
      }
    if (g_c[player].way != 0 || frets[0] == frets[1] || low[1] == high[1]) continue;
    g_c[player].way = (high[1] > low[1]) == (frets[1] > frets[0]) ? 1 : -1;
    g_c[player].zero = low[1] - g_c[player].way * (float)frets[0] * UNIT;
    g_c[player].line[0] = low[0];
    g_c[player].line[1] = low[2];
  }
  if (g_c[player].way == 0) return;
  rs_players_span s[SPANS];
  int n = 0;
  for (uint64_t at = first; at < end && n < SPANS; at += size) {
    const uint8_t *frets = &AT(uint8_t, at, RC_OFF(camera_span_frets));
    float a, b;
    if (!rs_players_fret_place(g_c[player].pos, g_c[player].has, frets[0], &a)) continue;
    b = a;
    if (AT(uint8_t, at, RC_OFF(camera_span_placed)) &&
        !rs_players_fret_place(g_c[player].pos, g_c[player].has, frets[1], &b))
      continue;
    a = (a - g_c[player].zero) * g_c[player].way / UNIT;
    b = (b - g_c[player].zero) * g_c[player].way / UNIT;
    s[n].start = AT(float, at, RC_OFF(camera_span_start));
    s[n].low = fminf(a, b);
    // Chords near the nut have their names to the left of the hand. Allow for them
    // when grouping anchors too, so a slide up the neck keeps the name in view.
    if (AT(uint8_t, at, RC_OFF(camera_span_placed)) && frets[0] <= 3 && frets[1] > frets[0])
      s[n].low -= EDGE - MARGIN;
    s[n++].high = fmaxf(a, b);
  }
  if (!n) return;
  float nut, last;
  if (rs_players_fret_place(g_c[player].pos, g_c[player].has, 1, &nut) &&
      rs_players_fret_place(g_c[player].pos, g_c[player].has, LAST, &last)) {
    g_c[player].place.least = (nut - g_c[player].zero) * g_c[player].way / UNIT - EDGE + SHOWN * scale / 2;
    g_c[player].place.most = (last - g_c[player].zero) * g_c[player].way / UNIT + EDGE - SHOWN * scale / 2;
  }
  g_c[player].place.seen = SEEN - SHOWN * (1 - scale) / 2;
  rs_players_place_for(s, n, AT(float, part, RC_OFF(song_part_time)), &g_c[player].place);
  if (!g_c[player].known) g_c[player].at[0] = g_c[player].place.goal, g_c[player].at[1] = g_c[player].place.reach;
  g_c[player].known = 1;
  for (int i = 0; i < 2; i++)  // the lowest place has the least of each
    AT(float, range, (i ? RC_OFF(camera_range_high) : RC_OFF(camera_range_low)) + 4) =
        g_c[player].zero + (g_c[player].place.middle * g_c[player].way + (i ? HAND : -HAND)) * UNIT;
}

void rs_players_follow(float want, float dt, float *at, float *speed) {  // a critically damped spring, solved
  const float off = *at - want, push = (*speed + STIFF * off) * dt, left = expf(-STIFF * dt);
  *at = want + (off + push) * left;
  *speed = (*speed - STIFF * push) * left;
}

// Where a place in the world is in a camera's picture, across it and up it, as the frustum counts them (at distance
// 1), and how deep. The camera's transform: nine floats whose columns are the way it looks, up and right, then its
// place. 0 for a place not in front of it.
static int pictured(const float w[12], const float p[3], float out[3]) {
  const float d[3] = {p[0] - w[9], p[1] - w[10], p[2] - w[11]};
  const float deep = d[0] * w[0] + d[1] * w[3] + d[2] * w[6];
  if (!(deep > 0)) return 0;
  out[0] = (d[0] * w[2] + d[1] * w[5] + d[2] * w[8]) / deep;
  out[1] = (d[0] * w[1] + d[1] * w[4] + d[2] * w[7]) / deep;
  out[2] = deep;
  return isfinite(out[0]) && isfinite(out[1]);
}

float rs_players_scale(const rs_players_cell *cell) {
  return cell->view[2] < 1 ? CLOSER : 1;  // its top is not the screen's: the bar is not over it
}

void rs_players_piece(float half, float scale, float size[2]) {
  size[0] = 2 * fmaxf(SHOWN * scale / 2, half > 0 ? half + MARGIN : 0);
  size[1] = TALL * scale * fmaxf(1, size[0] / (SHOWN * scale * SQUEEZE));
}

void rs_players_closer(int player, uint64_t camera, const rs_players_cell *cell, float own[4]) {
  if (g_normal || player < 0 || player >= RS_PLAYERS_MAX || !camera || cell->view[1] - cell->view[0] == 1) return;
  if (!g_c[player].known) return;
  const double t = now_s(), dt = g_c[player].time ? fmin(fmax(t - g_c[player].time, 0), STEP_MAX_S) : 0;
  g_c[player].time = t;
  float *at = g_c[player].at, *speed = g_c[player].speed, w[12], in[3], side[2][3], size[2];
  rs_players_follow(g_c[player].place.goal, (float)dt, &at[0], &speed[0]);
  rs_players_follow(g_c[player].place.reach, (float)dt, &at[1], &speed[1]);
  float *world = (float *)((uint8_t *)RC_HOST(camera) + RC_OFF(ni_world_scale) - sizeof w);
  memcpy(w, world, sizeof w);
  const float place[3] = {g_c[player].line[0], g_c[player].zero + at[0] * g_c[player].way * UNIT, g_c[player].line[1]};
  // the camera straight in front of the place: along the neck, to where the place is in the middle of its picture
  if (fabsf(w[5]) > .5f) {
    // Keep the pitch but put the right axis along the strings. The game can turn the
    // camera even when its centre is steady, tilting the strings and foreshortening one end.
    const float length = hypotf(w[0], w[6]);
    if (!(length > .5f) || !isfinite(place[1])) return;
    w[0] /= length;
    w[6] /= length;
    w[5] = copysignf(1, w[5]);
    w[1] = w[5] * w[6];
    w[7] = -w[5] * w[0];
    w[2] = w[3] = w[4] = w[8] = 0;
    w[10] = place[1];
    memcpy(world, w, sizeof w);
    g_c[player].look[0] = w[0];
    g_c[player].look[1] = w[6];
  }
  rs_players_piece(at[1], g_c[player].scale, size);
  if (!pictured(w, place, in)) return;
  for (int i = 0; i < 2; i++) {  // the two ends of the piece
    const float end[3] = {place[0], place[1] + (i ? .5f : -.5f) * size[0] * UNIT, place[2]};
    if (!pictured(w, end, side[i])) return;
  }
  const float width = fabsf(side[1][0] - side[0][0]), unit = width / size[0];
  if (!(width > 0)) return;
  if (!g_c[player].said) {
    g_c[player].said = 1;
    int fret = 0;
    for (int i = 0; i < RS_PLAYERS_FRETS; i++)
      if (g_c[player].has >> i & 1 && (!fret || fabsf(g_c[player].pos[i] - place[1]) < fabsf(g_c[player].pos[fret] - place[1])))
        fret = i;
    rs_mods_logf("player %d view: optimized, about fret %d, %.1f frets by the nut across", player + 1, fret, size[0]);
  }
  own[0] = fminf(side[0][0], side[1][0]);  // past the camera's own picture there is only more of the same
  own[1] = fmaxf(side[0][0], side[1][0]);
  // Share the spare height above and below the highway when the view opens out.
  own[3] = in[1] - unit * (BELOW * g_c[player].scale + (size[1] - TALL * g_c[player].scale) / 2);
  own[2] = own[3] + unit * size[1];
}

// What is see-through is drawn in the order of how deep it is, and the Mac game has that wrong. Its renderer keeps the
// inverse of the view with rows and columns exchanged, and returns a row of it as the way the camera looks: the third
// number of its right axis, of its up axis and of its look. Along the highway the game's own camera has a little of the
// first, as it is never quite level, and so an order. One put straight (rs_players_closer) has none of it: all the
// boxes of a highway's chords are as deep as each other, and change places from frame to frame. For those cameras the
// sorter gets the way they look. (Learn & Play's renderer returns the camera it was given.)
static uint64_t g_renderer;
static float *g_look;

static int before_camera(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  g_renderer = RS_G_ARG(a);
  (void)OV_PTR(a, float);
  g_look = OV_PTR(a, float);
  return 0;
}

static void after_camera(rc_ctx *c, void *user) {
  (void)c; (void)user;
  if (!g_renderer || !g_look || !rs_players_in_song()) return;
  const float *view = &AT(float, g_renderer, RC_OFF(renderer_view));
  const float look[3] = {view[2], view[6], view[10]};
  for (int i = 0; i < RS_PLAYERS_MAX; i++) {
    const float *is = g_c[i].look;
    if ((is[0] || is[1]) && fabsf(look[0] - is[0]) < 1e-3f && fabsf(look[1]) < 1e-3f && fabsf(look[2] - is[1]) < 1e-3f) {
      memcpy(g_look, look, sizeof look);
      return;
    }
  }
}

void rs_players_camera_start(void) {
  const char *view = getenv("RS_MODS_PLAYERS_VIEW");
  g_normal = view && !strcmp(view, "normal");
  if (g_normal) {
    rs_mods_logf("players: highways side by side have the game's own view (RS_MODS_PLAYERS_VIEW=normal)");
    return;
  }
  if (rc_hook_add_name("song_camera_range", before_range, after_range, NULL))
    rs_mods_logf("players: highways side by side are small (a hook point is missing)");
  if (RC_HAS_OFF(renderer_view) && rc_hook_add_name("renderer_camera", before_camera, after_camera, NULL))
    rs_mods_logf("players: chord boxes may change places (a hook point is missing)");
}
