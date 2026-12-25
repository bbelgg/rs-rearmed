// A mod's edits of a song's chart as the game loads it, and the charts players play (rc_chart.h). One source for both
// games, built as a mod is; chart_sng.c has the file's format.
//
// The game's loader (SNG_Song_Load) inflates a chart file into a memory stream of its own and reads its sections in
// order:
//   seven_native_sng   before the first section. The body is read here, edited, checked, and one of ours put in the
//                      stream. Last of the point's hooks: Seven-String Guitar makes its own charts the game's here
//   seven_xb1          all sections read, the stream still there. The game's body and size go back, as the stream's
//                      destructor, next, frees the body with the game's allocator. Last again: Seven-String Guitar reads
//                      what follows the chart, at the place the game has reached, which is right in our body alone
//   seven_sf1          the song object is destroyed: its chart is forgotten
// Between the first two the loader can't fail (0x1001eb6a0: only a version other than 0x4a, checked before, makes a
// section's reader answer 0), and one thread loads one chart at a time, so what is under way is kept by thread.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mid.h"
#include "rc_mod.h"
#include "rc_who.h"

#include "chart_sng.h"
#include "highway.h"

#define EDITS 64
#define KEPT 8      // charts: as many as a song has loaded for its players, and more
#define BLOCKS 16
#define LAST 1000   // after every other hook of the point
static struct {
  rc_chart_fn fn;
  void *user;
  int order;
} g_edits[EDITS];
static int g_nedits, g_keep;
static int g_body, g_size, g_end_song, g_end_body, g_end_position, g_end_size, g_gone_song;  // the points' values

static struct {
  const char *song;
  rc_chart *chart;
} g_kept[KEPT];              // the newest first
static rc_chart *g_old[KEPT];  // forgotten, but a mod may still be reading one this frame
static unsigned g_nold;
static const char *g_changed[KEPT];  // the songs with a chart of the mods', the newest first
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

// The game's memory, which can't be given back (rc_guest_alloc): used again
static struct {
  uint8_t *p;
  size_t n;
  int used;
} g_blocks[BLOCKS];

static __thread struct {
  uint8_t *theirs, *ours;
  uint32_t their_size, our_size, end;  // end: where the chart itself does
  rc_chart *chart;
} t_load;

// --- which arrangement: told as the game starts to load it ---
static __thread struct { const char *name; char id[36]; } t_which;
static const char *kept_name(const char *name) {  // for good: a chart that is kept has it for as long
  static struct one { struct one *next; char name[]; } *all;
  pthread_mutex_lock(&g_lock);
  struct one *o = all;
  while (o && strcmp(o->name, name)) o = o->next;
  if (!o && (o = malloc(sizeof *o + strlen(name) + 1))) strcpy(o->name, name), o->next = all, all = o;
  pthread_mutex_unlock(&g_lock);
  return o ? o->name : "";
}
static int before_load(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void), (void)OV_PTR(a, void), (void)OV_I32(a);
  const char *where = OV_PTR(a, const char);
  memset(&t_which, 0, sizeof t_which);
  if (!where) return 0;
  const char *entry = RC_HAS_OFF(sng_load_entry) ? rc_mod_ptr(where + RC_OFF(sng_load_entry)) : where - RC_OFF(song_entry_file);
  if (!entry) return 0;
  const char *s = entry + RC_OFF(song_entry_file);
  const char *text = rc_mod_ptr(s + RC_OFF(efd_str_inline)) == s + RC_OFF(efd_str_size) ? s : rc_mod_ptr(s);
  if (text) {
    for (const char *p = text; *p; p++) if (*p == '/' || *p == '\\' || *p == ':') text = p + 1;
    char name[128];
    snprintf(name, sizeof name, "%s", text);
    char *dot = strrchr(name, '.');
    if (dot) *dot = 0;
    t_which.name = kept_name(name);
  }
  // (as the game writes it in a profile: the first three fields are numbers)
  static const uint8_t at[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
  for (int k = 0; k < 16; k++) snprintf(t_which.id + 2 * k, 3, "%02X", (uint8_t)entry[RC_OFF(song_entry_id) + at[k]]);
  return 0;
}
static void named(rc_chart *c) {
  if (!c) return;
  c->name = t_which.name ? t_which.name : "";
  memcpy(c->id, t_which.id, sizeof c->id);
}

static uint8_t *take(size_t n) {
  uint8_t *p = NULL;
  pthread_mutex_lock(&g_lock);
  int at = -1, empty = -1;
  for (int k = 0; k < BLOCKS; k++) {
    if (!g_blocks[k].p) empty = empty < 0 ? k : empty;
    else if (!g_blocks[k].used && g_blocks[k].n >= n && (at < 0 || g_blocks[k].n < g_blocks[at].n)) at = k;
  }
  if (at < 0 && empty >= 0) {
    size_t room = (n + (n >> 2) + 0xfffff) & ~(size_t)0xfffff;
    if ((g_blocks[empty].p = rc_guest_alloc(room))) g_blocks[at = empty].n = room;
  }
  if (at >= 0) g_blocks[at].used = 1, p = g_blocks[at].p;
  pthread_mutex_unlock(&g_lock);
  return p;
}
static void give(const uint8_t *p) {
  pthread_mutex_lock(&g_lock);
  for (int k = 0; k < BLOCKS; k++) if (g_blocks[k].p == p) g_blocks[k].used = 0;
  pthread_mutex_unlock(&g_lock);
}

// Under g_lock
static void forget(int k) {
  rs_sng_free(g_old[g_nold % KEPT]);
  g_old[g_nold++ % KEPT] = g_kept[k].chart;
  memmove(&g_kept[k], &g_kept[k + 1], (size_t)(KEPT - 1 - k) * sizeof *g_kept);
  g_kept[KEPT - 1].song = NULL, g_kept[KEPT - 1].chart = NULL;
}
static void unchanged(const char *song) {
  for (int k = 0; k < KEPT; k++) if (g_changed[k] == song) g_changed[k] = NULL;
}
int rs_chart_changed(const char *song) {
  int found = 0;
  pthread_mutex_lock(&g_lock);
  for (int k = 0; k < KEPT; k++) found |= song && g_changed[k] == song;
  pthread_mutex_unlock(&g_lock);
  return found;
}
static void forget_song(const char *song) {
  for (int k = KEPT; k--;) if (g_kept[k].chart && g_kept[k].song == song) forget(k);
}

// The edits, in turn: the body as they leave it, malloc'ed, with its chart in *chart; NULL when none changed anything
static uint8_t *edited(rc_chart **chart, size_t *size) {
  uint8_t *body = NULL;
  rc_chart *was = *chart;
  for (int k = 0; k < g_nedits; k++) {
    size_t n = 0, now_n = 0;
    uint8_t *before = body, *copy = before ? NULL : rs_sng_write(was, &n);
    if (before) n = *size;
    rc_chart *c = before || copy ? rs_sng_read(before ? before : copy, n) : NULL;
    free(copy);
    if (!c) break;  // no memory
    named(c);
    char why[200] = "no memory";
    uint8_t *now = NULL;
    rc_chart *made = NULL;
    if (g_edits[k].fn(c, g_edits[k].user)) {
      if (rs_sng_check(c, was, why, sizeof why) || rs_sng_rebuild(c, was) || !(now = rs_sng_write(c, &now_n)) ||
          !(made = rs_sng_read(now, now_n))) {
        fprintf(stderr, "[rc] chart: the change %s made is refused: %s\n", rc_who((const void *)g_edits[k].fn), why);
        free(now);
      } else {
        rs_sng_free(was), free(body);
        was = made, body = now, *size = now_n;
      }
    }
    rs_sng_free(c);
  }
  *chart = was;
  return body;
}

static void on_body(rc_mid_frame *f, void *user) {
  (void)user;
  // a load that never got to its end: the game has freed what was in its stream, ours with it, so it isn't used again
  rs_sng_free(t_load.chart);
  memset(&t_load, 0, sizeof t_load);
  uint8_t *body = (uint8_t *)(uintptr_t)rc_mid_get(f, g_body);
  uint32_t size = (uint32_t)rc_mid_get(f, g_size);
  if (f->go || !body || !size) return;  // refused by a hook before
  rc_chart *c = rs_sng_read(body, size);
  if (!c) {
    fprintf(stderr, "[rc] chart: one of %u bytes can't be read: the mods' changes are left out of it\n", size);
    return;
  }
  size_t n = 0;
  uint8_t *now = edited(&c, &n);
  if (now && (n != size || memcmp(now, body, n))) {
    uint8_t *ours = take(n);
    if (ours) {
      memcpy(ours, now, n);
      t_load.theirs = body, t_load.their_size = size, t_load.ours = ours, t_load.our_size = (uint32_t)n;
      rc_mid_set(f, g_body, (uint64_t)(uintptr_t)ours);
      rc_mid_set(f, g_size, n);
    } else {
      fprintf(stderr, "[rc] chart: no memory for the mods' changes, the song's own chart is used\n");
      rs_sng_free(c);
      c = rs_sng_read(body, size);
    }
  }
  free(now);
  named(c);
  t_load.end = c ? (uint32_t)rs_sng_length(c) : 0;
  if (g_keep) t_load.chart = c;
  else rs_sng_free(c);
}

static void on_read(rc_mid_frame *f, void *user) {
  (void)user;
  const char *song = (const char *)(uintptr_t)rc_mid_get(f, g_end_song);
  if (song) {
    pthread_mutex_lock(&g_lock);
    unchanged(song);
    if (t_load.ours) memmove(&g_changed[1], &g_changed[0], (KEPT - 1) * sizeof *g_changed), g_changed[0] = song;
    pthread_mutex_unlock(&g_lock);
  }
  if (t_load.ours && rc_mid_get(f, g_end_body) == (uint64_t)(uintptr_t)t_load.ours) {
    uint32_t at = (uint32_t)rc_mid_get(f, g_end_position);
    if (at != t_load.end) fprintf(stderr, "[rc] chart: the game read %u bytes of a changed chart of %u\n", at, t_load.end);
    rc_mid_set(f, g_end_body, (uint64_t)(uintptr_t)t_load.theirs);
    rc_mid_set(f, g_end_size, t_load.their_size);
    give(t_load.ours);
  }
  if (t_load.chart && song) {
    pthread_mutex_lock(&g_lock);
    forget_song(song);
    if (g_kept[KEPT - 1].chart) forget(KEPT - 1);
    memmove(&g_kept[1], &g_kept[0], (KEPT - 1) * sizeof *g_kept);
    g_kept[0].song = song, g_kept[0].chart = t_load.chart;
    pthread_mutex_unlock(&g_lock);
    t_load.chart = NULL;
  }
  rs_sng_free(t_load.chart);
  memset(&t_load, 0, sizeof t_load);
}

static void on_gone(rc_mid_frame *f, void *user) {
  (void)user;
  const char *song = (const char *)(uintptr_t)rc_mid_get(f, g_gone_song);
  pthread_mutex_lock(&g_lock);
  if (song) forget_song(song), unchanged(song);
  pthread_mutex_unlock(&g_lock);
}

// All three points or none: a body of ours must not stay in the game's stream. The end is hooked first
static int start(void) {
  static int state;
  if (state) return state > 0 ? 0 : -1;
  state = -1;
  int end = rc_mid_add_order("seven_xb1", on_read, NULL, LAST), gone = rc_mid_add_name("seven_sf1", on_gone, NULL);
  if (end < 0 || gone < 0 || rc_mid_is_none(end) || rc_mid_is_none(gone)) return -1;
  g_end_song = rc_mid_value(end, "song"), g_end_body = rc_mid_value(end, "body");
  g_end_position = rc_mid_value(end, "position"), g_end_size = rc_mid_value(end, "size");
  g_gone_song = rc_mid_value(gone, "song");
  if (g_end_song < 0 || g_end_body < 0 || g_end_position < 0 || g_end_size < 0 || g_gone_song < 0) return -1;
  if (RC_HAS_OFF(song_entry_id) && RC_HAS_OFF(song_entry_file) && RC_HAS_OFF(efd_str_inline))
    rc_hook_add_order("sng_song_load", before_load, NULL, NULL, -100);
  int body = rc_mid_add_order("seven_native_sng", on_body, NULL, LAST);
  if (body < 0 || rc_mid_is_none(body)) return -1;
  g_body = rc_mid_value(body, "body"), g_size = rc_mid_value(body, "size");
  if (g_body < 0 || g_size < 0) return -1;
  state = 1;
  return 0;
}

int rc_chart_on_load(rc_chart_fn fn, void *user, int order) {
  if (!fn || g_nedits == EDITS || start()) {
    fprintf(stderr, "[rc] chart: no edit for %s: %s\n", RC_CALLER(),
            !fn ? "no function given" : g_nedits == EDITS ? "all are taken" : "charts can't be changed here");
    return -1;
  }
  if (!rs_highway_follow()) rs_play_changed();  // (what is learned in a song that is another isn't kept)
  int at = g_nedits++;
  for (; at > 0 && g_edits[at - 1].order > order; at--) g_edits[at] = g_edits[at - 1];
  g_edits[at].fn = fn, g_edits[at].user = user, g_edits[at].order = order;
  return 0;
}

int rc_chart_keep(void) {
  if (!g_keep && (start() || rs_highway_follow())) {
    fprintf(stderr, "[rc] chart: none can be read here, asked for by %s\n", RC_CALLER());
    return -1;
  }
  g_keep = 1;
  return 0;
}

const rc_chart *rc_chart_of(int player) {
  const char *song = g_keep ? rs_player_song(player) : NULL;
  const rc_chart *c = NULL;
  if (!song) return NULL;
  pthread_mutex_lock(&g_lock);
  for (int k = 0; k < KEPT && !c; k++) if (g_kept[k].chart && g_kept[k].song == song) c = g_kept[k].chart;
  pthread_mutex_unlock(&g_lock);
  return c;
}
