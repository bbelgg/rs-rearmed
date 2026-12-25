// The names of the coming notes, beside them, for every player. The places are taken on the game's thread, once a frame,
// and the overlay writes there on its own.
#include <pthread.h>
#include <stdio.h>

#include "rc_highway.h"
#include "rc_mod.h"
#include "rc_notes.h"
#include "rc_player.h"
#include "rs_overlay.h"

RC_MOD_NEEDS(2, "1.25.0");

enum { PLAYERS = 4, MOST = 32 };
static struct { float pos[3]; int pitch; } g_at[PLAYERS][MOST];
static int g_n[PLAYERS];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static void look(rc_highway *h, void *user) {
  (void)user;
  static const int open[2][6] = {{40, 45, 50, 55, 59, 64}, {28, 33, 38, 43, 48, 53}};  // a guitar's strings, a bass's
  if (h->player >= PLAYERS) return;
  rc_player who = {.size = sizeof who};
  rc_live live[MOST];
  const int n = rc_notes_live(h->player, live, MOST), known = !rc_player_get(h->player, &who);
  pthread_mutex_lock(&g_lock);
  int k = 0;
  for (int i = 0; known && i < n; i++) {
    const rc_live *l = &live[i];
    if (l->kind != RC_LIVE_NOTE || !l->placed || l->at < 0 || l->note.string < 0 || l->note.string > 5) continue;
    for (int j = 0; j < 3; j++) g_at[h->player][k].pos[j] = l->pos[j];
    g_at[h->player][k++].pitch = open[who.instrument == 2][l->note.string] + who.tuning[l->note.string] + l->note.fret;
  }
  g_n[h->player] = k;
  pthread_mutex_unlock(&g_lock);
}

static void draw(rs_overlay_frame *f, void *user) {
  (void)user;
  static const char *const name[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  pthread_mutex_lock(&g_lock);
  for (int p = 0; p < PLAYERS; p++)
    for (int k = 0; k < g_n[p]; k++) {
      float x, y;
      if (rc_highway_project(p, g_at[p][k].pos, &x, &y)) continue;
      const float size = (float)f->height / 40;
      rs_overlay_draw_text(f, name[(g_at[p][k].pitch % 12 + 12) % 12], x * (float)f->width + size / 2, y * (float)f->height - size, size,
                           RS_OVERLAY_LEFT, 0xffffffff);
    }
  pthread_mutex_unlock(&g_lock);
}

static void over(const rc_game_event *e, void *user) {
  (void)e, (void)user;
  pthread_mutex_lock(&g_lock);
  for (int p = 0; p < PLAYERS; p++) g_n[p] = 0;
  pthread_mutex_unlock(&g_lock);
}

__attribute__((constructor)) static void init(void) {
  if (rc_player_follow() || rc_highway_on(look, NULL) || rc_game_on(RC_GAME_SONG_END, over, NULL)) return;
  rs_overlay_register(draw, NULL);
}
