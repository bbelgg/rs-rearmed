// The camera of each player's highway, and where a place of it is on the screen, for the mods (runtime/rc_highway.h).
// One source for both editions, built as a mod is. No hook is added before a mod asks.
//
// The game tells each part of a split screen its camera once, by an entity's id (song_camera), and keeps the camera of a
// player alone in the scene's pipeline (scene_camera_one). It gives every camera its
// frustum each frame, when the camera is where it will be drawn from (camera_set_frustum). What a mod changes is
// written then: the frustum in the call, the place and the turn in the camera. The game may begin the next frame with
// either as it was left here, so both are kept as the game had them.
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "highway.h"
#include "rc_highway.h"
#include "rc_mod.h"
#include "rc_who.h"
#include "rs_mod_time.h"

#define PLAYERS 4
#define MAX_FN 32

static struct { rc_camera_fn fn; void *user; } g_on[MAX_FN];
static int g_non;

static struct {
  uint64_t id;               // the camera's entity, by the last song that had one
  uint64_t camera;           // the camera (a guest pointer) in the frame `frame`
  uint32_t frame;
  float own[12], set[12];    // the turn, nine floats whose columns are the way it looks, up and right, then the place:
  float flat[5], put[5];     // as the game had it and as it was made; the frustum's sides, and how far up, the same
} g_c[PLAYERS];

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { int on; float at[12], sides[4], port[4], move[2]; } g_seen[PLAYERS];  // what is drawn, under g_lock

// The parts of a song are counted from 1, and 0 is that of a song with one player
static int player_of_part(int part) { return part <= 1 ? 0 : part <= PLAYERS ? part - 1 : -1; }

static int before_song_camera(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  uint64_t id = 0;
  if (rc_guest_ptr_size == 8) {
    const void *at = OV_PTR(a, const void);
    if (at) memcpy(&id, at, 8);
  } else {
    id = OV_U32(a);
    id |= (uint64_t)OV_U32(a) << 32;
  }
  int p = player_of_part((int)(OV_U32(a) & 0xffff));
  if (p < 0) return 0;
  memset(&g_c[p], 0, sizeof g_c[p]);
  g_c[p].id = id;
  return 0;
}

static uint64_t guest_at(const void *host) {
  uint64_t g = 0;
  memcpy(&g, host, (size_t)rc_guest_ptr_size);
  return g;
}
#define AT(g, off) ((char *)RC_HOST(g) + (off))
static uint64_t find(uint64_t id) {
  static char *room;  // the id, and an answer
  if (!id || (!room && !(room = rc_guest_alloc(32)))) return 0;
  const uint64_t kind = (uint64_t)RC_OFF(camera_service_id), out = (uint64_t)(uintptr_t)(room + 16);
  uint64_t services = OV_GUESTV(service_manager, NULL, 0);
  uint64_t at = services ? OV_VCALL(services, RC_SLOT(service_find), kind) : 0;
  if (!at) return 0;
  memset(room, 0, 32);
  if (!(uint8_t)OV_VCALL(at, RC_SLOT(object_query), kind, out)) return 0;
  uint64_t service = guest_at(room + 16);
  if (!service) return 0;
  memset(room + 16, 0, 8);
  memcpy(room, &id, 8);
  if (rc_guest_ptr_size == 8) OV_GUEST(camera_find, out, service, (uint64_t)(uintptr_t)room);
  else OV_GUEST(camera_find, out, (uint32_t)id, id >> 32, service);
  uint64_t record = guest_at(room + 16);  // counted, and kept by the service too
  if (!record) return 0;
  int32_t refs;
  memcpy(&refs, AT(record, RC_OFF(camera_record_refs)), 4), refs--;
  memcpy(AT(record, RC_OFF(camera_record_refs)), &refs, 4);
  return guest_at(AT(record, RC_OFF(camera_record_camera)));
}

// The camera's entity: with one picture the pipeline has it
static uint64_t id_of(int p) {
  if (p || !RC_HAS_OFF(scene_camera_one) || !RC_HAS_OFF(scene_pipeline) || !RC_HAS_OFF(scene_split)) return g_c[p].id;
  const uint64_t holder = rc_guest_ptr_size == 8 ? OV_GUESTV(service_manager_holder, NULL, 0) : guest_at((const void *)(uintptr_t)RC_GA(service_holder));
  const uint64_t pipe = holder ? guest_at(AT(holder, RC_OFF(scene_pipeline))) : 0;
  int32_t split = 1;
  uint64_t id = 0;
  if (pipe) memcpy(&split, AT(pipe, RC_OFF(scene_split)), 4), memcpy(&id, AT(pipe, RC_OFF(scene_camera_one)), 8);
  if (!split && id != g_c[0].id) memset(&g_c[0], 0, sizeof g_c[0]), g_c[0].id = id;
  return g_c[0].id;
}

// The camera's turn and place, as twelve floats
#define TURN (9 * (int64_t)sizeof(float))
static char *place_of(uint64_t camera) { return AT(camera, RC_OFF(ni_world_translate) - TURN); }

static int before_frustum(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint64_t camera = RC_GUEST(OV_PTR(a, const void));
  char *frustum = OV_PTR(a, char);
  if (!camera || !frustum || !rs_highway_on_thread()) return 0;
  int p = 0;
  for (; p < PLAYERS; p++) {
    if (!rs_player_game(p)) continue;
    if (g_c[p].frame != rs_highway_frame()) {
      const uint64_t id = id_of(p);
      g_c[p].frame = rs_highway_frame(), g_c[p].camera = find(id);
    }
    if (g_c[p].camera == camera) break;
  }
  if (p == PLAYERS) return 0;
  float at[12], sides[5] = {0}, now[5];
  char *up = RC_HAS_OFF(frustum_offset) ? frustum + RC_OFF(frustum_offset) : NULL;
  memcpy(at, place_of(camera), sizeof at), memcpy(sides, frustum, 16);
  if (up) memcpy(&sides[4], up, 4);
  memcpy(now, sides, sizeof now);
  if (memcmp(at, g_c[p].set, sizeof at)) memcpy(g_c[p].own, at, sizeof at);
  if (memcmp(sides, g_c[p].put, sizeof sides)) memcpy(g_c[p].flat, sides, sizeof sides);
  memcpy(at, g_c[p].own, sizeof at), memcpy(sides, g_c[p].flat, sizeof sides);
  rc_camera v = {.size = sizeof v, .player = p, .zoom = 1, .area = {0, 0, 1, 1}};
  memcpy(v.turn, at, sizeof v.turn), memcpy(v.pos, at + 9, sizeof v.pos);
  for (int k = 0; k < g_non; k++) RS_MOD_CALL(g_on[k].fn, g_on[k].fn(&v, g_on[k].user));
  int fine = v.zoom >= 0.05f && v.zoom <= 50;
  for (int k = 0; k < 9; k++) fine &= isfinite(v.turn[k]) != 0;
  for (int k = 0; k < 3; k++) fine &= isfinite(v.pos[k]) != 0;
  const float wide = v.area[2] - v.area[0], high = v.area[3] - v.area[1];
  for (int k = 0; k < 4; k++) fine &= v.area[k] >= -4 && v.area[k] <= 5;
  fine &= wide >= 0.02f && high >= 0.02f;
  if (fine) {
    memcpy(at, v.turn, sizeof v.turn), memcpy(at + 9, v.pos, sizeof v.pos);
    for (int k = 0; k < 4 && v.zoom != 1; k++) sides[k] /= v.zoom;
    if (v.area[0] || v.area[1] || wide != 1 || high != 1) {  // it sees as much more as the area is smaller
      const float w = (sides[1] - sides[0]) / wide, h = (sides[2] - sides[3]) / high;
      sides[0] -= v.area[0] * w, sides[1] = sides[0] + w;
      sides[3] -= (1 - v.area[3]) * h, sides[2] = sides[3] + h;
      sides[4] *= high;
    }
  }
  if (memcmp(at, place_of(camera), sizeof at)) memcpy(place_of(camera), at, sizeof at);
  if (memcmp(sides, now, 16)) memcpy(frustum, sides, 16);
  if (up && sides[4] != now[4]) memcpy(up, &sides[4], 4);
  memcpy(g_c[p].set, at, sizeof at), memcpy(g_c[p].put, sides, sizeof sides);
  pthread_mutex_lock(&g_lock);
  g_seen[p].on = 1;
  memcpy(g_seen[p].at, at, sizeof at), memcpy(g_seen[p].sides, sides, sizeof g_seen[p].sides);
  memcpy(g_seen[p].port, AT(camera, RC_OFF(camera_port)), sizeof g_seen[p].port);
  // (how far the picture is moved, in halves of it: the game has its upper half of a split screen so)
  if (RC_HAS_OFF(frustum_offset)) memcpy(g_seen[p].move, frustum + RC_OFF(frustum_offset) - 4, sizeof g_seen[p].move);
  pthread_mutex_unlock(&g_lock);
  return 0;
}

int rs_highway_of_camera(uint64_t camera) {
  for (int p = 0; p < PLAYERS; p++)
    if (camera && g_c[p].camera == camera && rs_player_game(p)) return p;
  return -1;
}

int rc_highway_project(int player, const float pos[3], float *x, float *y) {
  if (player < 0 || player >= PLAYERS) return -1;
  float w[12], s[4], port[4], move[2];
  pthread_mutex_lock(&g_lock);
  int on = g_seen[player].on;
  memcpy(w, g_seen[player].at, sizeof w), memcpy(s, g_seen[player].sides, sizeof s), memcpy(port, g_seen[player].port, sizeof port);
  memcpy(move, g_seen[player].move, sizeof move);
  pthread_mutex_unlock(&g_lock);
  const float d[3] = {pos[0] - w[9], pos[1] - w[10], pos[2] - w[11]};
  const float deep = d[0] * w[0] + d[1] * w[3] + d[2] * w[6];
  if (!on || !(deep > 0) || s[1] == s[0] || s[2] == s[3]) return -1;
  const float right = (d[0] * w[2] + d[1] * w[5] + d[2] * w[8]) / deep, up = (d[0] * w[1] + d[1] * w[4] + d[2] * w[7]) / deep;
  *x = port[0] + ((right - s[0]) / (s[1] - s[0]) + move[0] / 2) * (port[1] - port[0]);
  *y = 1 - (port[3] + ((up - s[3]) / (s[2] - s[3]) + move[1] / 2) * (port[2] - port[3]));
  return isfinite(*x) && isfinite(*y) ? 0 : -1;
}

void rs_highway_view_over(int player) {
  pthread_mutex_lock(&g_lock);
  g_seen[player].on = 0;
  pthread_mutex_unlock(&g_lock);
}

int rs_highway_view(void) {
  static int state;
  if (state) return state > 0 ? 0 : -1;
  state = !RC_HAS_OFF(camera_port) || !RC_HAS_OFF(ni_world_translate) || !RC_HAS_OFF(camera_service_id) ||
                  rc_hook_add_order(rc_guest_ptr_size == 8 ? "song_camera" : "song_camera_id", before_song_camera, NULL, NULL, -100) ||
                  rc_hook_add_order("camera_set_frustum", before_frustum, NULL, NULL, 100) ? -1 : 1;
  return state > 0 ? 0 : -1;
}
int rc_highway_on_camera(rc_camera_fn fn, void *user) {
  if (!fn || rs_highway_follow() || rs_highway_view()) return -1;
  if (g_non == MAX_FN) {
    fprintf(stderr, "[rc] highway: the %d places for cameras are taken, none left for %s\n", MAX_FN, RC_CALLER());
    return -1;
  }
  g_on[g_non].user = user;
  g_on[g_non++].fn = fn;
  return 0;
}
