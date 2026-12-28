// The chart of a song as it is loaded (rc_game.h's rc_chart_get), and a note of it. One source for both editions, built
// as a mod is.
//
// The game keeps an arrangement as its file has it: chord templates, and a list of levels (the difficulties), each with
// its notes. A phrase repeated in the song has a level of its own each time, so at full difficulty a phrase iteration's
// notes are those of the highest level that has any there. seven_pp1 is where the game has just read one in.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mid.h"
#include "rc_mod.h"
#include "highway.h"
#include "song_chart.h"

#define KEPT 8  // arrangements: as many as a song may have loaded for its players, and more
#define MAX_ITERATIONS 4096
typedef struct {
  const char *song;  // the game's object, while it is loaded: a player's song game has it too
  char (*frets)[6];
  char (*names)[32];
  int templates;
  rc_note *notes;
  int n;
  const char *from[64], *to[64];  // each level's notes in the game's memory: whose template numbers a note has
} chart;
static chart g_kept[KEPT];
static uint32_t g_loaded, g_told;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;  // loaded on the game's loader thread
static int g_value = -1;

static size_t vector_of(const char *at, const char **first) {
  const char *b = rc_mod_ptr(at + RC_OFF(std_vector_begin)), *e = rc_mod_ptr(at + RC_OFF(std_vector_end));
  *first = b;
  return b && e > b ? (size_t)(e - b) : 0;
}

static void read_note(const char *p, const chart *c, rc_note *out) {
  memset(out, 0, sizeof *out);
  out->time = RC_LD(float, p + RC_OFF(sng_note_time));
  out->sustain = RC_LD(float, p + RC_OFF(sng_note_sustain));
  out->mask = RC_LD(uint32_t, p + RC_OFF(sng_note_mask));
  out->string = out->fret = -1;
  memset(out->frets, -1, sizeof out->frets);
  int32_t chord = RC_LD(int32_t, p + RC_OFF(sng_note_chord));
  if (chord < 0) {
    out->string = RC_LD(int8_t, p + RC_OFF(sng_note_string));
    out->fret = RC_LD(int8_t, p + RC_OFF(sng_note_fret));
    if (out->string >= 0 && out->string < RC_NOTE_STRINGS) out->frets[out->string] = out->fret;
  } else if (c && chord < c->templates) {
    memcpy(out->frets, c->frets[chord], 6);
    memcpy(out->chord, c->names[chord], sizeof out->chord - 1);
  }
}

void rs_chart_note(const char *note, rc_note *out) {
  const char *own = rs_note_original(note);  // (a mod's note is a copy of the chart's)
  pthread_mutex_lock(&g_lock);
  const chart *of = NULL;
  for (uint32_t k = 0; k < KEPT && k < g_loaded && !of; k++) {  // the newest first: memory is used again
    const chart *c = &g_kept[(g_loaded - 1 - k) % KEPT];
    for (int l = 0; l < 64 && !of; l++) if (c->from[l] && own >= c->from[l] && own < c->to[l]) of = c;
  }
  read_note(note, of, out);
  pthread_mutex_unlock(&g_lock);
}

static int by_time(const void *a, const void *b) {
  float x = ((const rc_note *)a)->time, y = ((const rc_note *)b)->time;
  return x < y ? -1 : x > y;
}

static int read_chart(const char *song, chart *c) {
  const char *levels, *tpl;
  size_t lsz = (size_t)RC_OFF(sng_level_size), nsz = (size_t)RC_OFF(sng_note_size), tsz = (size_t)RC_OFF(sng_template_size);
  int nl = (int)(vector_of(song + RC_OFF(sng_song_levels), &levels) / lsz);
  if (!nl) return -1;  // the vocals
  if (nl > 64) nl = 64;
  memset(c, 0, sizeof *c);
  c->song = song;
  c->templates = (int)(vector_of(song + RC_OFF(sng_song_templates), &tpl) / tsz);
  c->frets = calloc((size_t)c->templates + 1, 6);
  c->names = calloc((size_t)c->templates + 1, 32);
  static int8_t top[MAX_ITERATIONS];  // under g_lock: an iteration's highest level
  memset(top, -1, sizeof top);
  if (!c->frets || !c->names) return -1;
  for (int t = 0; t < c->templates; t++) {
    memcpy(c->frets[t], tpl + (size_t)t * tsz + RC_OFF(sng_template_frets), 6);
    memcpy(c->names[t], tpl + (size_t)t * tsz + RC_OFF(sng_template_name), 31);
  }
  size_t all = 0;
  for (int pass = 0; pass < 2; pass++) {
    for (int l = 0; l < nl; l++) {
      const char *notes;
      size_t n = vector_of(levels + (size_t)l * lsz + RC_OFF(sng_level_notes), &notes) / nsz;
      c->from[l] = notes, c->to[l] = notes ? notes + n * nsz : NULL;
      for (size_t k = 0; k < n; k++) {
        const char *p = notes + k * nsz;
        int32_t it = RC_LD(int32_t, p + RC_OFF(sng_note_iteration));
        if (it < 0 || it >= MAX_ITERATIONS) continue;
        if (!pass) top[it] = (int8_t)l, all++;
        else if (top[it] == l) read_note(p, c, &c->notes[c->n++]);
      }
    }
    if (!pass && !(c->notes = malloc((all + 1) * sizeof *c->notes))) return -1;
  }
  qsort(c->notes, (size_t)c->n, sizeof *c->notes, by_time);
  return 0;
}

static void loaded(rc_mid_frame *f, void *user) {
  (void)user;
  const char *song = (const char *)(uintptr_t)rc_mid_get(f, g_value);
  if (!song) return;
  chart c = {0};
  pthread_mutex_lock(&g_lock);
  if (read_chart(song, &c)) {
    free(c.frets), free(c.names), free(c.notes);
  } else {
    chart *to = &g_kept[g_loaded++ % KEPT];
    free(to->frets), free(to->names), free(to->notes);
    *to = c;
  }
  pthread_mutex_unlock(&g_lock);
}

int rs_chart_start(void) {
  static int state;
  if (state) return state > 0 ? 0 : -1;
  int point = RC_HAS_OFF(sng_song_levels) && RC_HAS_OFF(sng_song_templates) && RC_HAS_OFF(sng_note_iteration) &&
                      RC_HAS_OFF(sng_note_fret) ? rc_mid_add_name("seven_pp1", loaded, NULL) : -1;
  rs_highway_follow();  // (whose each is; without it, every chart is there by RC_CHART_LOADED alone)
  state = point >= 0 && !rc_mid_is_none(point) && (g_value = rc_mid_value(point, "song")) >= 0 ? 1 : -1;
  return state > 0 ? 0 : -1;
}

int rs_chart_frame(void) {
  pthread_mutex_lock(&g_lock);
  int more = g_told != g_loaded;
  if (more) g_told = g_loaded - g_told > KEPT ? g_loaded - KEPT + 1 : g_told + 1;
  pthread_mutex_unlock(&g_lock);
  return more;
}

int rc_chart_get(int player, const rc_note **notes) {
  if (notes) *notes = NULL;
  const char *song = player == RC_CHART_LOADED ? NULL : rs_player_song(player);
  if (player != RC_CHART_LOADED && !song) return 0;
  pthread_mutex_lock(&g_lock);
  const chart *c = !song && g_told ? &g_kept[(g_told - 1) % KEPT] : NULL;
  for (uint32_t k = 0; song && k < KEPT && k < g_loaded && !c; k++)  // the newest first: memory is used again
    if (g_kept[(g_loaded - 1 - k) % KEPT].song == song) c = &g_kept[(g_loaded - 1 - k) % KEPT];
  int n = c ? c->n : 0;
  if (n && notes) *notes = c->notes;
  pthread_mutex_unlock(&g_lock);
  return n;
}
