// What was hit leaves a line across the highway that fades in two seconds: green for a note hit in time, red for one
// hit early or late.
#include <math.h>
#include <pthread.h>

#include "rc_game.h"
#include "rc_highway.h"
#include "rc_mod.h"
#include "rs_render.h"

RC_MOD_NEEDS(2, "1.25.0");

enum { MOST = 16 };
static struct { int player; float age, off, from[3], to[3]; } g_hit[MOST];
static unsigned g_next;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static void hit(const rc_game_event *e, void *user) {
  (void)user;
  if (!e->note->hit) return;
  pthread_mutex_lock(&g_lock);
  g_hit[g_next % MOST].player = e->player, g_hit[g_next % MOST].age = 0;
  g_hit[g_next % MOST].off = (float)fabs(e->note->hit_time - e->note->note.time);
  if (!rc_highway_spot(e->player, 1, 0, g_hit[g_next % MOST].from) && !rc_highway_spot(e->player, 24, 0, g_hit[g_next % MOST].to)) g_next++;
  else g_hit[g_next % MOST].player = -1;
  pthread_mutex_unlock(&g_lock);
}
static void age(rc_highway *h, void *user) {  // once a frame for each player, at the song's own pace
  (void)user;
  static float was[4];
  if (h->player >= 4) return;
  const float step = h->time - was[h->player];
  was[h->player] = h->time;
  pthread_mutex_lock(&g_lock);
  for (int k = 0; k < MOST; k++) if (g_hit[k].player == h->player) g_hit[k].age += step > 0 && step < 1 ? step : 0;
  pthread_mutex_unlock(&g_lock);
}
static void draw(rs_scene_frame *f, void *user) {
  (void)user;
  pthread_mutex_lock(&g_lock);
  for (int k = 0; k < MOST; k++) {
    if (g_hit[k].player != f->player || g_hit[k].age >= 2 || g_hit[k].from[0] == g_hit[k].to[0]) continue;
    const uint32_t alpha = (uint32_t)(200 * (1 - g_hit[k].age / 2));
    rs_scene_line(f, g_hit[k].from, g_hit[k].to, 0.6f, (g_hit[k].off < 0.05f ? 0x30ff6000u : 0xff304000u) | alpha, RS_SCENE_ADD);
  }
  pthread_mutex_unlock(&g_lock);
}
__attribute__((constructor)) static void init(void) {
  if (rc_highway_on(age, NULL) || rc_game_on(RC_GAME_NOTE, hit, NULL)) return;
  rs_scene_on_draw(draw, NULL);
}
