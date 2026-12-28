// A song's chart read, changed and written (overrides/mods/chart_sng.c), and the edits of the mods as the game loads one
// (chart_edit.c) over a small stand-in for the mid points. The charts are made here; none is the game's.
//   test_chart [ROUNDS]   ROUNDS: broken charts to read (4000)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_chart.h"
#include "rc_mid.h"

#include "chart_sng.h"
#include "highway.h"
#include "rc_hook.h"
#include "rc_mod.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

// --- a chart file's body ---------------------------------------------------------------------------------------------
typedef struct {
  uint8_t d[1 << 18];
  size_t n;
} body;
static body *b;  // the one being made
static void raw(const void *p, size_t n) { CHECK(b->n + n <= sizeof b->d); memcpy(b->d + b->n, p, n), b->n += n; }
static void i4(int32_t v) { raw(&v, 4); }
static void i2(int v) { int16_t x = (int16_t)v; raw(&x, 2); }
static void i1(int v) { uint8_t x = (uint8_t)v; raw(&x, 1); }
static void f4(float v) { raw(&v, 4); }
static void f8(double v) { raw(&v, 8); }
static void text(const char *s, size_t n) { char t[256] = {0}; strcpy(t, s), raw(t, n); }
static void fill(int v, size_t n) { while (n--) i1(v); }

static void note(float t, int string, int fret, int chord, int chord_notes, uint32_t mask, int nbends) {
  static uint32_t hash = 100;
  i4((int32_t)mask), i4(1), i4((int32_t)++hash), f4(t), i1(string), i1(fret), i1(0), i1(0), i4(chord), i4(chord_notes);
  i4(0), i4(0), i2(-1), i2(-1), i2(-1), i2(-1), i2(-1);          // what rebuilding makes
  i1(-1), i1(-1), i1(-1), i1(-1), i1(chord < 0 ? 0 : -1), i1(-1), i1(-1), i2(0), f4(0.25f), f4(nbends ? 1 : 0);
  i4(nbends);
  for (int k = 0; k < nbends; k++) f4(t + 0.1f * (float)k), f4((float)k), i4(0);
}
static void chord(const char *name, const int8_t f[6]) {
  static const int open[6] = {40, 45, 50, 55, 59, 64};
  i4(0), raw(f, 6);
  for (int s = 0; s < 6; s++) i1(f[s] > 0 ? 1 : -1);
  for (int s = 0; s < 6; s++) i4(f[s] < 0 ? -1 : open[s] + f[s]);
  text(name, 32);
}
static void vocals(int n) {
  i4(n);
  for (int k = 0; k < n; k++) f4((float)k), i4(254), f4(0.5f), text("la+", 48);
  if (!n) return;
  i4(1), fill(1, 32), i4(1), fill(2, 144), i4(2), fill(3, 88);
}
// Three levels, two phrases played three times over 0, 10 and 20 to 30 s; phrase 1 has two levels
static uint8_t *song(size_t *size, const char *after) {
  static body made;
  b = &made, b->n = 0;
  i4(40);
  for (int k = 0; k < 40; k++) f4((float)k), i2(k / 4), i2(k % 4), i4(0), i4(k % 4 ? 0 : 1);
  i4(2);
  for (int p = 0; p < 2; p++) fill(0, 4), i4(p ? 1 : 2), i4(0), text(p ? "verse" : "riff", 32);
  i4(2), chord("E5", (const int8_t[6]){0, 2, 2, -1, -1, -1}), chord("D", (const int8_t[6]){-1, -1, 0, 2, 3, 2});
  i4(1);
  uint32_t mask[6] = {RC_CHART_PALM_MUTE | RC_CHART_SLIDE};
  raw(mask, 24);
  for (int s = 0; s < 6; s++) fill(7, 32 * 12), i4(0);  // (what isn't used has to stay as well)
  i1(5), fill(-1, 11), fill(0, 12);
  vocals(0);
  i4(3);
  for (int k = 0; k < 3; k++) i4(k == 1), f4(10.f * (float)k), f4(10.f * (float)k + 10), i4(0), i4(1), i4(k == 1 ? 1 : 2);
  i4(1), i4(1), i4(1), i4(0), i1(3), i2(4), i1(5);
  i4(1), i4(1), i4(2), i4(0), i4(1);
  i4(1), f4(1), text("act", 256);
  i4(2), f4(0), text("B0", 256), f4(5), text("e1", 256);
  i4(2), f4(0), i4(0), f4(12), i4(1);
  i4(1), f4(0), i4(2);
  i4(2), text("riff", 32), i4(1), f4(0), f4(20), i4(0), i4(1), fill(0, 36);
  text("outro", 32), i4(1), f4(20), f4(30), i4(2), i4(2), fill(0, 36);
  i4(3);
  for (int l = 0; l < 3; l++) {
    i4(l);
    i4(2), f4(0), f4(15), f4(0), f4(0), i1(1), fill(9, 3), i4(4), i4(0), f4(15), f4(30), f4(0), f4(0), i1(5), fill(0, 3), i4(4), i4(0);
    i4(1), f4(3), i1(7), i4(1), i2(2), i1(3);
    i4(1), i4(0), f4(2), f4(4), f4(0), f4(0);
    i4(1), i4(1), f4(22), f4(24), f4(0), f4(0);
    int n = 0, count = 0;
    for (int pass = 0; pass < 2; pass++) {
      if (pass) i4(count);
      for (int k = 0; k < 30; k += 3 - l) {
        if (l == 2 && k >= 10 && k < 20) continue;  // phrase 1 has no third level
        if (!pass) { count++; continue; }
        float t = (float)k + 0.5f;
        if (n % 5 == 4) note(t, -1, -1, n % 2, n % 2 ? -1 : 0, RC_CHART_CHORD | RC_CHART_STRUM | (n == 4 ? RC_CHART_LINKED : 0), 0);
        else note(t, n % 6, n % 5 ? n % 13 : 0, -1, -1, n == 1 ? RC_CHART_LINKED : n == 7 ? RC_CHART_LINKED_FROM : n == 3 ? RC_CHART_IGNORE : 0, n == 6 ? 3 : 0);
        n++;
      }
    }
    i4(0), i4(0), i4(0);
  }
  f8(100000), f8(0), f8(0), f8(0), f4(0), f4(0), i1(-1), text("5-1-26 12:00", 32), i2(1), f4(0), i4(6), fill(0, 12);
  f4(0), f4(0), i4(0);
  size_t chart = b->n;
  // as the game's own are: with what follows from the notes
  rc_chart *c = rs_sng_read(b->d, b->n);
  char why[200];
  CHECK(c && !rs_sng_check(c, c, why, sizeof why) && !rs_sng_rebuild(c, NULL));
  uint8_t *w = rs_sng_write(c, size);
  CHECK(w && *size > chart);  // the counts' lists
  size_t more = after ? strlen(after) : 0;
  w = realloc(w, *size + more + 1);
  CHECK(w && rs_sng_length(c) == *size);
  if (more) memcpy(w + *size, after, more), *size += more;
  rs_sng_free(c);
  return w;
}
static uint8_t *lyrics(size_t *size) {
  static body made;
  b = &made, b->n = 0;
  i4(0), i4(0), i4(0), i4(0), vocals(5);
  for (int k = 0; k < 9; k++) i4(0);
  f8(0), f8(0), f8(0), f8(0), f4(0), f4(0), i1(0), fill(0, 32), i2(0), f4(0), i4(0), f4(0), f4(0), i4(0);
  *size = b->n;
  uint8_t *w = malloc(b->n);
  return memcpy(w, b->d, b->n);
}

static int same(const rc_chart *c, const uint8_t *d, size_t n) {
  size_t m;
  uint8_t *w = rs_sng_write(c, &m);
  int is = w && m == n && !memcmp(w, d, n);
  free(w);
  return is;
}
// Checks and rebuilds c, an edit of the chart in d, and gives it as it is read back
static rc_chart *through(rc_chart *c, const uint8_t *d, size_t n) {
  char why[200] = "";
  rc_chart *was = rs_sng_read(d, n);
  if (rs_sng_check(c, was, why, sizeof why)) fprintf(stderr, "refused: %s\n", why), exit(1);
  CHECK(!rs_sng_rebuild(c, was));
  size_t m;
  uint8_t *w = rs_sng_write(c, &m);
  rc_chart *r = rs_sng_read(w, m);
  CHECK(r && !rs_sng_check(r, r, why, sizeof why) && same(r, w, m));
  free(w), rs_sng_free(was), rs_sng_free(c);
  return r;
}

static void round_trip(void) {
  size_t n;
  uint8_t *d = song(&n, "after the chart");
  rc_chart *c = rs_sng_read(d, n), *was = rs_sng_read(d, n);
  CHECK(c && same(c, d, n) && c->size == sizeof *c && c->strings == 6 && c->capo == -1);
  CHECK(!rs_sng_rebuild(c, was) && same(c, d, n));
  CHECK(!rs_sng_rebuild(c, NULL) && same(c, d, n));
  CHECK(c->nlevels == 3 && c->nbeats == 40 && c->nphrases == 2 && c->niterations == 3 && c->nchords == 2 && c->nchord_notes == 1);
  CHECK(c->nevents == 2 && c->nactions == 1 && c->ntones == 2 && c->ndna == 1 && c->nlinked == 1 && c->nphrase_extras == 1);
  CHECK(!strcmp(c->chords[0].name, "E5") && c->chords[0].frets[1] == 2 && c->chords[0].frets[6] == -1);
  // what follows from the notes
  CHECK(c->phrases[0].iterations == 2 && c->phrases[1].iterations == 1 && c->max_difficulty == 2 && c->song_length == 30);
  const rc_chart_level *l = &c->levels[2];
  CHECK(l->nnotes == 20 && l->all[0] == 10 && l->all[1] == 0 && l->all[2] == 10 && l->scored[0] == 9 && l->averages[0] == 10);
  CHECK(c->max_notes == 25 && c->max_scored == 24 && c->first_note[0] == 0.5f && c->points_per_note == 4000);
  CHECK(l->notes[0].prev == -1 && l->notes[0].next == 1 && l->notes[9].next == -1 && l->notes[10].prev == -1);
  CHECK(l->notes[7].parent == 4 && l->notes[7].mask & RC_CHART_LINKED_FROM && l->notes[6].mask & RC_CHART_BEND);
  CHECK(l->notes[2].shape[0] == 0 && l->notes[1].shape[0] == -1 && l->notes[12].shape[1] == 0 && l->notes[12].mask & RC_CHART_ARPEGGIO);
  CHECK(l->notes[0].anchor_fret == 1 && l->notes[19].anchor_fret == 5 && l->notes[0].anchor_width == 4);
  CHECK(l->shapes[0].first_note == 2.5f && l->anchors[0].first_note == 0.5f && c->sections[1].first_iteration == 2);
  CHECK(rc_chart_in_full(c, 2, &l->notes[0]) && !rc_chart_in_full(c, 1, &c->levels[1].notes[0]));
  rs_sng_free(c), rs_sng_free(was), free(d);
  d = lyrics(&n);
  CHECK((c = rs_sng_read(d, n)) && same(c, d, n) && c->nlyrics == 5 && !c->nlevels && !strcmp(c->lyrics[0].text, "la+"));
  CHECK(rc_chart_shift(c, 2) == 1 && c->lyrics[1].time == 3);
  c = through(c, d, n);
  CHECK(c->lyrics[4].time == 6 && c->nlyrics == 5);
  rs_sng_free(c), free(d);
}

static void helpers(void) {
  size_t n;
  uint8_t *d = song(&n, NULL);
#define START rc_chart *c = rs_sng_read(d, n); CHECK(c)
#define THROUGH c = through(c, d, n)
  { START;
    CHECK(rc_chart_drop_chords(c) == 2 + 3 + 4);
    THROUGH;
    const rc_chart_note *x = &c->levels[2].notes[4];
    CHECK(x->chord == -1 && x->string == 0 && x->fret == 0 && x->slide_to == 5 && x->chord_notes == -1);
    CHECK(x->mask == (RC_CHART_SINGLE | RC_CHART_OPEN | RC_CHART_PALM_MUTE | RC_CHART_SLIDE | RC_CHART_SUSTAIN | RC_CHART_LINKED));
    CHECK(c->levels[2].notes[7].parent == 1);
    CHECK(c->levels[2].notes[9].string == 2 && !rc_chart_drop_chords(c));
    rs_sng_free(c); }
  { START;
    CHECK(rc_chart_keep_level(c, RC_CHART_FULL) == 1);
    THROUGH;
    CHECK(c->nlevels == 1 && c->levels[0].nnotes == 25 && c->max_notes == 25 && !c->phrases[0].max_difficulty && !c->nlinked);
    CHECK(c->levels[0].nanchors == 2 && c->levels[0].anchors[0].end == 15 && c->iterations[0].difficulty[2] == 0);
    CHECK(c->levels[0].nshapes == 1 && c->levels[0].narpeggios == 1 && c->max_difficulty == 0);
    CHECK(rc_chart_keep_level(c, -2) == -1);
    rs_sng_free(c); }
  { START;
    CHECK(rc_chart_transpose(c, 2) > 0);
    THROUGH;
    CHECK(c->chords[0].frets[0] == 2 && c->chords[0].frets[1] == 4 && c->chords[0].midi[0] == 42 && c->chords[0].fingers[0] == 1);
    CHECK(c->levels[2].notes[0].fret == 2 && !(c->levels[2].notes[0].mask & RC_CHART_OPEN) && !*c->chords[0].name);
    CHECK(c->chord_notes[0].slide_to[0] == 7 && c->levels[2].anchors[0].fret == 3);
    CHECK(rc_chart_transpose(c, 13) == -1 && rc_chart_transpose(c, 0) == 0);
    rs_sng_free(c); }
  { START;
    CHECK(rc_chart_transpose(c, -1) > 0);  // open strings go an octave up
    THROUGH;
    CHECK(c->levels[2].notes[0].fret == 11 && c->chords[0].frets[0] == 11 && c->levels[2].notes[1].fret == 0);
    rs_sng_free(c); }
  { START;
    CHECK(rc_chart_mirror(c) > 0);
    THROUGH;
    CHECK(c->levels[2].notes[0].string == 5 && c->chords[0].frets[5] == 0 && c->chords[0].midi[5] == 64 && c->chords[0].frets[0] == -1);
    CHECK(c->chord_notes[0].slide_to[5] == 5 && c->chord_notes[0].mask[5] & RC_CHART_PALM_MUTE);
    rs_sng_free(c); }
  { START;
    CHECK(rc_chart_shift(c, 1.5f) == 1);
    THROUGH;
    CHECK(c->levels[0].notes[0].time == 2 && c->iterations[2].end == 31.5f && c->song_length == 31.5f && c->start_time == 1.5f);
    CHECK(c->first_note[0] == 2 && c->levels[2].notes[6].bends[0].time == c->levels[2].notes[6].time);
    CHECK(rc_chart_shift(c, NAN) == -1 && !rc_chart_shift(c, 0));
    rs_sng_free(c); }
  { START;
    CHECK(rc_chart_cut(c, 5, 12) > 0);
    THROUGH;
    CHECK(c->levels[2].nnotes == 5 && c->levels[2].notes[0].time == 5.5f && c->song_length == 30 && c->levels[2].nshapes == 0);
    CHECK(c->levels[2].anchors[1].first_note > 1e38f && c->max_notes == 6);
    rs_sng_free(c); }
  { START;  // thousands more, out of order, and the numbers with them
    rc_chart_note x;
    for (int k = 0; k < 6000; k++) {
      rc_chart_note_init(&x, (float)((k * 7919) % 6000) * 0.0049f, k % 6, k % 25);
      x.slide_to = k % 10 ? -1 : 3;
      CHECK(rc_chart_note_add(c, &c->levels[2], &x) >= 0);
    }
    rc_chart_bend bend[2] = {{.time = 1, .step = 0}, {.time = 1.5f, .step = 2}};
    CHECK(!rc_chart_note_bend(c, &c->levels[2].notes[0], bend, 2) && rc_chart_note_bend(c, &x, bend, 33) == -1);
    CHECK(RC_CHART_ADD(c, c, tones, 1) && RC_CHART_ADD(c, c, chords, -1) && !RC_CHART_ADD(c, c, chords, 9));
    memset(c->chords[2].frets, -1, 8), memset(c->chords[2].fingers, -1, 8), memset(c->chords[2].midi, -1, 24);
    c->tones[1].time = 7, c->tones[1].id = 3;
    CHECK(!rc_chart_note_remove(&c->levels[0], 0) && rc_chart_note_remove(&c->levels[0], 500) == -1);
    THROUGH;
    const rc_chart_level *l = &c->levels[2];
    CHECK(l->nnotes == 6020 && c->ntones == 3 && c->nchords == 3 && c->levels[0].nnotes == 9 && c->levels[1].nnotes == 15);
    CHECK(l->notes[0].nbends == 2 && l->notes[0].max_bend == 2 && l->notes[0].mask & RC_CHART_BEND);
    int all = 0;
    for (int k = 0; k < l->nnotes; k++) {
      CHECK(!k || (l->notes[k].time >= l->notes[k - 1].time && (l->notes[k].prev == -1 || l->notes[k].prev == k - 1)));
      CHECK(l->notes[k].hash);
      for (int j = k - 40 > 0 ? k - 40 : 0; j < k; j++) CHECK(l->notes[j].hash != l->notes[k].hash);
    }
    for (int k = 0; k < 3; k++) all += l->all[k];
    CHECK(all == 6020 && c->max_notes < 6020 && c->points_per_note == (float)(100000 / c->max_notes));
    rs_sng_free(c); }
  { START;  // only what changed is touched: a level nobody changed keeps what the rules would make otherwise
    c->levels[0].anchors[0].last_note = 123;
    size_t m;
    uint8_t *odd = rs_sng_write(c, &m);
    c->levels[1].notes[0].fret = 7;
    c = through(c, odd, m);
    CHECK(c->levels[0].anchors[0].last_note == 123 && c->levels[1].notes[0].fret == 7);
    rs_sng_free(c), free(odd); }
  free(d);
}

static void refusals(void) {
  size_t n;
  char why[200];
  uint8_t *d = song(&n, NULL);
  rc_chart *was = rs_sng_read(d, n);
  static rc_chart_mark mine[1];
#define REFUSED(...) do {                                                     \
    rc_chart *c = rs_sng_read(d, n);                                          \
    rc_chart_note *x = &c->levels[1].notes[0];                                \
    (void)x;                                                                  \
    __VA_ARGS__;                                                              \
    *why = 0;                                                                 \
    CHECK(rs_sng_check(c, was, why, sizeof why) == -1 && *why);               \
    rs_sng_free(c);                                                           \
  } while (0)
  REFUSED(x->chord = 2);
  REFUSED(x->chord_notes = 0);
  REFUSED(x->string = 6);
  REFUSED(x->string = -1);
  REFUSED(x->fret = 25);
  REFUSED(x->time = NAN);
  REFUSED(x->time = -1);
  REFUSED(x->sustain = INFINITY);
  REFUSED(x->slide_to = 30);
  REFUSED(x->nbends = 33);
  REFUSED(x->nbends = 1);
  REFUSED(c->iterations[1].phrase = 2);
  REFUSED(c->iterations[1].start = 25);
  REFUSED(c->phrases[0].max_difficulty = -1);
  REFUSED(c->beats[3].time = 9);
  REFUSED(c->beats[3].time = NAN);
  REFUSED(c->nbeats = 100000);
  REFUSED(c->nbeats = -1);
  REFUSED(c->tones = mine, c->ntones = 1);
  REFUSED(c->tones[0].id = 4);
  REFUSED(c->strings = 7);
  REFUSED(c->nlevels = 0);
  REFUSED(c->nphrases = 0);
  REFUSED(c->chords[0].frets[6] = 2);
  REFUSED(c->chords[0].frets[2] = 25);
  REFUSED(c->chords[0].midi[2] = 200);
  REFUSED(c->chord_notes[0].mask[7] = 1);
  REFUSED(c->levels[0].shapes[0].chord = -1);
  REFUSED(c->levels[0].anchors[0].width = 0);
  REFUSED(CHECK(RC_CHART_ADD(c, c, lyrics, 0)));
  REFUSED(for (int k = 0; k < 40; k++) CHECK(RC_CHART_ADD(c, c, levels, -1)));
  REFUSED(for (int k = 0; k < 32768; k++) CHECK(RC_CHART_ADD(c, &c->levels[1], notes, -1)));
  rs_sng_free(was), free(d);
}

// A song of seven strings: its block after the chart gives the 7th string's frets, and stays as it is
static void seventh(void) {
  size_t n;
  uint8_t block[16 + 12 + 5 + 12 + 8] = "RS7X\1\0\20";
  block[8] = sizeof block, block[12] = 2;
  memcpy(block + 16, "STRS\1\0\1\0\5\0\0\0\0\7\1\6", 16);
  block[32] = 0;
  memcpy(block + 33, "CHDT\1\0\0\0\10\0\0\0\2\0\0\0\3\1\377\377", 20);
  uint8_t *d = song(&n, NULL);
  d = realloc(d, n + sizeof block);
  memcpy(d + n, block, sizeof block), n += sizeof block;
  char why[200];
  rc_chart *c = rs_sng_read(d, n), *was = rs_sng_read(d, n);
  CHECK(c && c->chords[0].frets[6] == 3 && c->chords[0].fingers[6] == 1 && c->chords[1].frets[6] == -1 && same(c, d, n));
  CHECK(rc_chart_transpose(c, 1) == -1 && rc_chart_mirror(c) == -1);
  c->levels[0].notes[0].fret = 9;
  CHECK(!rs_sng_check(c, was, why, sizeof why) && !rs_sng_rebuild(c, was));
  size_t m;
  uint8_t *w = rs_sng_write(c, &m);
  CHECK(w && !memcmp(w + m - sizeof block, block, sizeof block) && m == rs_sng_length(c) + sizeof block);
  CHECK(RC_CHART_ADD(c, c, chords, -1) && rs_sng_check(c, was, why, sizeof why) == -1);
  rs_sng_free(c), rs_sng_free(was), free(w), free(d);
}

static uint32_t seed = 1;
static uint32_t any(uint32_t n) { return seed = seed * 1664525u + 1013904223u, (seed >> 8) % n; }
static void broken(int rounds) {
  size_t n, v;
  uint8_t *d = song(&n, "tail"), *l = lyrics(&v);
  int read = 0, good = 0;
  for (size_t k = 0; k < n - 4; k += k < 3000 ? 1 : 37) CHECK(!rs_sng_read(d, k) || k >= n - 4);
  for (int r = 0; r < rounds; r++) {
    const uint8_t *from = r % 8 ? d : l;
    size_t size = r % 8 ? n : v;
    if (!any(6)) size = any((uint32_t)size);
    uint8_t *x = malloc(size + 1);  // exactly as long: a read past it is caught
    x = realloc(x, size ? size : 1);
    memcpy(x, from, size);
    for (uint32_t k = any(8) + 1; k-- && size;) {
      uint32_t at = any((uint32_t)size), w = any(5);
      if (w == 0) x[at] = (uint8_t)any(256);
      if (w == 1) x[at] ^= (uint8_t)(1u << any(8));
      if (w == 2 && at + 4 <= size) memset(x + at, any(2) ? 0xff : 0, 4);
      if (w == 3 && at + 4 <= size) { uint32_t big = any(2) ? 0x7fffffff : any(100000); memcpy(x + at, &big, 4); }
      if (w == 4 && at + 4 <= size) { float nan = any(2) ? NAN : -INFINITY; memcpy(x + at, &nan, 4); }
    }
    rc_chart *c = rs_sng_read(x, size), *was = c ? rs_sng_read(x, size) : NULL;
    if (c) {
      char why[200];
      read++;
      CHECK(same(c, x, size));
      switch (any(8)) {  // on what no check has seen
        case 0: rc_chart_drop_chords(c); break;
        case 1: rc_chart_keep_level(c, RC_CHART_FULL); break;
        case 2: rc_chart_transpose(c, (int)any(25) - 12); break;
        case 3: rc_chart_mirror(c); break;
        case 4: rc_chart_shift(c, 1); break;
        case 5: rc_chart_cut(c, 3, 9); break;
        case 6: if (c->nlevels) { rc_chart_note a; rc_chart_note_init(&a, 3, 1, 2); rc_chart_note_add(c, c->levels, &a); } break;
      }
      if (!rs_sng_check(c, was, why, sizeof why)) {
        good++;
        CHECK(!rs_sng_rebuild(c, was));
        size_t m;
        uint8_t *w = rs_sng_write(c, &m);
        rc_chart *again = rs_sng_read(w, m);
        CHECK(again && same(again, w, m));
        rs_sng_free(again), free(w);
      }
    }
    rs_sng_free(c), rs_sng_free(was), free(x);
  }
  printf("broken charts: %d, %d of them read, %d usable\n", rounds, read, good);
  CHECK(read > rounds / 20 && good > rounds / 50);
  free(d), free(l);
}

// --- the game's loader: its points, in the order they come --------------------------------------------------------------
enum { AT_BODY, AT_END, AT_GONE, POINTS };
static const char *const names[POINTS] = {"seven_native_sng", "seven_xb1", "seven_sf1"};
static const char *const values[POINTS][5] = {{"body", "size"}, {"song", "body", "position", "size"}, {"song"}};
static struct { rc_mid_fn fn; int order; } hooked[POINTS];
static uint64_t now[POINTS][4];
static int guest;
int rc_mid_add_order(const char *name, rc_mid_fn fn, void *user, int order) {
  (void)user;
  for (int k = 0; k < POINTS; k++) if (!strcmp(names[k], name)) { CHECK(!hooked[k].fn); hooked[k].fn = fn, hooked[k].order = order; return k; }
  return -1;
}
int rc_mid_add_name(const char *name, rc_mid_fn fn, void *user) { return rc_mid_add_order(name, fn, user, 0); }
int rc_mid_is_none(int point) { (void)point; return 0; }
int rc_mid_value(int point, const char *v) {
  for (int k = 0; k < 4 && values[point][k]; k++) if (!strcmp(values[point][k], v)) return k;
  return -1;
}
uint64_t rc_mid_get(const rc_mid_frame *f, int v) { return now[f->point][v]; }
void rc_mid_set(rc_mid_frame *f, int v, uint64_t x) { now[f->point][v] = x; }
static void *guests[64];
void *rc_guest_alloc(size_t n) { CHECK(guest < 64); return guests[guest++] = malloc(n); }
static const char *plays[4];
const char *rs_player_song(int p) { return p >= 0 && p < 4 ? plays[p] : NULL; }
int rs_highway_follow(void) { return 0; }
static int told;
uint64_t rc_slide;
const int rc_guest_ptr_size = 8;
int64_t rc_off(const char *n) {
  return !strcmp(n, "song_entry_file") ? 0x38 : !strcmp(n, "song_entry_id") ? 0x7c : !strcmp(n, "efd_str_size") ? 8 : !strcmp(n, "efd_str_inline") ? 0x20 : RC_NO_OFF;
}
static rc_hook_pre_fn loads;
int rc_hook_add_order(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int o) {
  CHECK(!strcmp(name, "sng_song_load") && !post && !user && o);
  loads = pre;
  return 0;
}
void rs_play_changed(void) { told++; }

static void at(int point, int go) {
  rc_mid_frame f = {.point = point, .go = go};
  hooked[point].fn(&f, NULL);
}
// Loads a body as the game does: what it read, malloc'ed
static uint8_t *load(const char *object, const uint8_t *d, size_t n, size_t *read) {
  uint8_t *own = malloc(n);  // the game's, freed by it below
  memcpy(own, d, n);
  now[AT_BODY][0] = (uint64_t)(uintptr_t)own, now[AT_BODY][1] = n;
  at(AT_BODY, 0);
  const uint8_t *body = (const uint8_t *)(uintptr_t)now[AT_BODY][0];
  *read = (size_t)now[AT_BODY][1];
  uint8_t *seen = malloc(*read + 1);
  memcpy(seen, body, *read);
  rc_chart *c = rs_sng_read(body, *read);
  now[AT_END][0] = (uint64_t)(uintptr_t)object, now[AT_END][1] = now[AT_BODY][0], now[AT_END][3] = *read;
  now[AT_END][2] = c ? rs_sng_length(c) : 0;
  rs_sng_free(c);
  at(AT_END, 0);
  CHECK(now[AT_END][1] == (uint64_t)(uintptr_t)own && now[AT_END][3] == n);
  free(own);
  return seen;
}
static int mode, order[8], ran;
static int first(rc_chart *c, void *user) {
  order[ran++ & 7] = (int)(intptr_t)user;
  if (!mode || !c->nlevels) return 0;
  c->levels[0].notes[0].fret = 11;
  return 1;
}
static int second(rc_chart *c, void *user) {
  order[ran++ & 7] = (int)(intptr_t)user;
  if (!mode || !c->nlevels) return 0;
  CHECK(c->levels[0].notes[0].fret == 11 && c->levels[0].notes[0].mask & RC_CHART_SINGLE);
  if (mode == 2) return c->levels[0].notes[0].fret = 99, 1;
  rc_chart_note x;
  rc_chart_note_init(&x, 1.25f, 2, 2);
  return rc_chart_note_add(c, &c->levels[2], &x) >= 0;
}

static void loader(void) {
  static char object[12][8];
  size_t n, got;
  uint8_t *d = song(&n, "its strings");
  CHECK(!rc_chart_keep() && !rc_chart_on_load(second, (void *)2, 5) && !rc_chart_on_load(first, (void *)1, -5));
  CHECK(rc_chart_on_load(NULL, NULL, 0) == -1);
  CHECK(hooked[AT_BODY].order > 0 && hooked[AT_END].order > 0);
  uint8_t *seen = load(object[0], d, n, &got);  // nobody changes it: the game's own body
  CHECK(got == n && !memcmp(seen, d, n) && ran == 2 && order[0] == 1 && order[1] == 2 && !guest);
  free(seen);
  plays[0] = object[0], plays[1] = object[1];
  CHECK(rc_chart_of(0) && rc_chart_of(0)->levels[2].nnotes == 20 && !rc_chart_of(1) && !rc_chart_of(2) && !rc_chart_of(9));
  static char entry[0x90];
  static const char path[] = "songs/bin/macos/some_song_lead.sng";
  uint64_t frame[2] = {0};
  *(const char **)(entry + 0x38) = path, *(const char **)(entry + 0x40) = path + sizeof path - 1, *(const char **)(entry + 0x58) = path + 64;
  for (int k = 0; k < 16; k++) entry[0x7c + k] = (char)(0xa0 + k);
  rc_ctx in = {0};
  in.r[4] = (uint64_t)(uintptr_t)frame, in.r[1] = (uint64_t)(uintptr_t)(entry + 0x38);
  CHECK(loads && !loads(&in, NULL));
  mode = 1;
  seen = load(object[1], d, n, &got);
  CHECK(!strcmp(rc_chart_of(1)->name, "some_song_lead") && !strcmp(rc_chart_of(1)->id, "A3A2A1A0A5A4A7A6A8A9AAABACADAEAF"));
  CHECK(told == 2 && rs_chart_changed(object[1]) && !rs_chart_changed(object[0]));
  CHECK(got > n && !memcmp(seen + got - 11, "its strings", 11) && guest == 1);
  rc_chart *c = rs_sng_read(seen, got);
  CHECK(c && c->levels[2].nnotes == 21 && c->levels[0].notes[0].fret == 11 && c->max_notes == 26);
  rs_sng_free(c), free(seen);
  CHECK(rc_chart_of(1)->levels[2].nnotes == 21 && rc_chart_of(0)->levels[2].nnotes == 20);
  mode = 2;  // the second's change is refused, the first's stays
  seen = load(object[1], d, n, &got);
  c = rs_sng_read(seen, got);
  CHECK(got == n && c->levels[2].nnotes == 20 && c->levels[0].notes[0].fret == 11 && guest == 1);
  rs_sng_free(c), free(seen);
  CHECK(rc_chart_of(1)->levels[2].nnotes == 20);  // the object used again: the newer chart
  now[AT_GONE][0] = (uint64_t)(uintptr_t)object[1];
  at(AT_GONE, 0);
  CHECK(!rc_chart_of(1) && rc_chart_of(0));
  mode = 1;
  for (int k = 2; k < 10; k++) free(load(object[k], d, n, &got));
  plays[1] = object[9];
  CHECK(!rc_chart_of(0) && rc_chart_of(1) && guest == 1);  // the ninth is forgotten; one block served them all
  // one a hook before refused, one that isn't a chart, one that never got to its end
  uint8_t *own = malloc(n);
  memcpy(own, d, n);
  now[AT_BODY][0] = (uint64_t)(uintptr_t)own, now[AT_BODY][1] = n, ran = 0;
  at(AT_BODY, 1);
  CHECK(!ran && now[AT_BODY][0] == (uint64_t)(uintptr_t)own);
  seen = load(object[10], (const uint8_t *)"SNXR, a chart of another kind", 29, &got);
  CHECK(got == 29 && !ran);
  free(seen);
  now[AT_BODY][0] = (uint64_t)(uintptr_t)own, now[AT_BODY][1] = n;
  at(AT_BODY, 0);
  CHECK(now[AT_BODY][0] != (uint64_t)(uintptr_t)own && guest == 1);
  free(load(object[11], d, n, &got));
  CHECK(guest == 2);
  uint8_t *v = lyrics(&got);
  size_t vn = got;
  seen = load(object[10], v, vn, &got);
  CHECK(got == vn && !memcmp(seen, v, vn));
  free(seen), free(v), free(own), free(d);
  for (int k = 0; k < 12; k++) now[AT_GONE][0] = (uint64_t)(uintptr_t)object[k], at(AT_GONE, 0);
  CHECK(!rc_chart_of(1));
  for (int k = 0; k < guest; k++) free(guests[k]);
}

int main(int argc, char **argv) {
  round_trip();
  helpers();
  refusals();
  seventh();
  broken(argc > 1 ? atoi(argv[1]) : 4000);
  loader();
  puts("test_chart: ok");
}
