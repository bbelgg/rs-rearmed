// A chart file's body to rc_chart.h's arrays and back, what has to follow from the notes after an edit, and the edits
// a mod can ask for whole. No game and no runtime in it (chart_edit.c has those).
//
// One function a record reads it, counts it and writes it (io), so a chart nobody changed is written byte for byte as it
// was. What the fields mean, and what follows from what, was measured on the game's own charts and on custom songs.
//
// A chart's memory is blocks the chart owns, freed with it: a list that grows moves to a new one, and two lists may
// share one, so a mod can copy a level's record.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chart_sng.h"

#define MAX_BODY (64u << 20)
#define MAX_LEVELS 36     // a section has this many levels' strings
#define MAX_LINK 0x7fff   // the notes' links and shapes are 16 bits
#define MADE (RC_CHART_CHORD | RC_CHART_OPEN | RC_CHART_SLAP | RC_CHART_PLUCK | RC_CHART_SLIDE | RC_CHART_BEND | \
              RC_CHART_SUSTAIN | RC_CHART_TAP | RC_CHART_VIBRATO | RC_CHART_LEFT_HAND | RC_CHART_SLIDE_UNPITCHED | \
              RC_CHART_SINGLE | RC_CHART_CHORD_NOTES | RC_CHART_ARPEGGIO)

typedef struct {
  char *p;
  size_t n;
} block;
typedef struct {
  rc_chart c;  // first: the chart is the sng
  block *blocks;
  int nblocks, room;
  uint8_t *font[3];   // the lyrics' symbols: a header, a texture and definitions, as they are
  int32_t nfont[3];
  uint8_t *rest;      // what comes after the chart: a seven-string song's strings (RS7X)
  size_t nrest;
} sng;
static const size_t FONT[3] = {32, 144, 44};
static sng *of(const rc_chart *c) { return (sng *)(uintptr_t)c; }

// --- memory ----------------------------------------------------------------------------------------------------------
static void *take(sng *s, size_t n) {
  if (s->nblocks == s->room) {
    int room = s->room ? s->room * 2 : 256;
    block *b = realloc(s->blocks, (size_t)room * sizeof *b);
    if (!b) return NULL;
    s->blocks = b, s->room = room;
  }
  char *p = calloc(1, n ? n : 1);
  if (p) s->blocks[s->nblocks++] = (block){p, n};
  return p;
}
// The room from p to the end of its block; -1: not the chart's
static int64_t room_at(const sng *s, const void *p) {
  for (int k = s->nblocks; k--;)  // (not one that ends where the next begins)
    if ((const char *)p >= s->blocks[k].p && (const char *)p < s->blocks[k].p + s->blocks[k].n)
      return (int64_t)(s->blocks[k].p + s->blocks[k].n - (const char *)p);
  return -1;
}
static int has(const sng *s, const void *p, int32_t n, size_t each) {
  return !n || (n > 0 && p && room_at(s, p) >= (int64_t)n * (int64_t)each);
}

void rs_sng_free(rc_chart *c) {
  if (!c) return;
  sng *s = of(c);
  for (int k = 0; k < s->nblocks; k++) free(s->blocks[k].p);
  free(s->blocks), free(s);
}

void *rc_chart_insert(rc_chart *c, void *list, int32_t *count, size_t each, int at) {
  char *p;
  memcpy(&p, list, sizeof p);
  int32_t n = *count;
  if (at < 0) at = n;
  if (n < 0 || at > n || n >= INT32_MAX / 2 || !has(of(c), p, n, each)) return NULL;
  size_t used = (size_t)n * each, from = (size_t)at * each;
  if (!p || !n || room_at(of(c), p) < (int64_t)(used + each)) {
    char *to = take(of(c), (used / each * 2 + 8) * each);
    if (!to) return NULL;
    if (used) memcpy(to, p, used);
    p = to;
    memcpy(list, &p, sizeof p);
  }
  memmove(p + from + each, p + from, used - from);
  memset(p + from, 0, each);
  ++*count;
  return p + from;
}
int rc_chart_remove(void *list, int32_t *count, size_t each, int at) {
  char *p;
  memcpy(&p, list, sizeof p);
  if (at < 0 || at >= *count || !p) return -1;
  memmove(p + (size_t)at * each, p + ((size_t)at + 1) * each, (size_t)(*count - at - 1) * each);
  --*count;
  return 0;
}

// --- the file --------------------------------------------------------------------------------------------------------
typedef struct {
  sng *s;
  const uint8_t *in;  // reading, else NULL
  uint8_t *out;       // writing; neither: counting
  size_t at, size;
  int bad;
} file;

static void io(file *f, void *p, size_t n) {
  if (f->in) {
    if (f->bad || n > f->size - f->at) {
      f->bad = 1;
      memset(p, 0, n);
      return;
    }
    memcpy(p, f->in + f->at, n);
  } else if (f->out) {
    memcpy(f->out + f->at, p, n);
  }
  f->at += n;
}
#define IO(x) io(f, &(x), sizeof(x))
static void io8(file *f, int32_t *v) {  // a byte of the file, 0 to 255 as an int
  uint8_t b = (uint8_t)*v;
  IO(b);
  *v = b;
}

// A list: its count, then its records, `each` bytes in memory and at least `least` in the file
static void list(file *f, void *at, int32_t *n, size_t each, size_t least, void (*record)(file *, void *)) {
  io(f, n, 4);
  char *p = NULL;
  if (f->in) {
    if (f->bad || *n < 0 || (size_t)*n > (f->size - f->at) / least || (*n && !(p = take(f->s, (size_t)*n * each)))) {
      f->bad = 1, *n = 0;
    }
    memcpy(at, &p, sizeof p);
  } else {
    memcpy(&p, at, sizeof p);
  }
  for (int32_t k = 0; k < *n && !f->bad; k++) record(f, p + (size_t)k * each);
}
#define LIST(o, l, least, record) list(f, &(o)->l, &(o)->n##l, sizeof *(o)->l, least, record)

static void io_word(file *f, void *p) { io(f, p, 4); }
static void io_beat(file *f, void *p) {
  rc_chart_beat *b = p;
  IO(b->time), IO(b->bar), IO(b->beat), IO(b->iteration), IO(b->mask);
}
static void io_phrase(file *f, void *p) {
  rc_chart_phrase *x = p;
  IO(x->solo), IO(x->disparity), IO(x->ignore), IO(x->raw), IO(x->max_difficulty), IO(x->iterations), io(f, x->name, 32);
}
static void io_chord(file *f, void *p) {
  rc_chart_chord *x = p;
  IO(x->mask), io(f, x->frets, 6), io(f, x->fingers, 6), IO(x->midi), io(f, x->name, 32);
  if (f->in) x->frets[6] = x->frets[7] = x->fingers[6] = x->fingers[7] = -1;
}
static void io_chord_notes(file *f, void *p) {
  rc_chart_chord_notes *x = p;
  io(f, x->mask, 24);
  for (int s = 0; s < 6; s++) IO(x->bends[s]), IO(x->nbends[s]);
  io(f, x->slide_to, 6), io(f, x->slide_unpitched_to, 6), io(f, x->vibrato, 12);
  if (f->in) x->slide_to[6] = x->slide_to[7] = x->slide_unpitched_to[6] = x->slide_unpitched_to[7] = -1;
}
static void io_lyric(file *f, void *p) {
  rc_chart_lyric *x = p;
  IO(x->time), IO(x->note), IO(x->length), io(f, x->text, 48);
}
static void io_iteration(file *f, void *p) {
  rc_chart_iteration *x = p;
  IO(x->phrase), IO(x->start), IO(x->end), IO(x->difficulty);
}
static void io_extra(file *f, void *p) {
  rc_chart_phrase_extra *x = p;
  IO(x->phrase), IO(x->difficulty), IO(x->raw0), IO(x->level_jump), IO(x->redundant), IO(x->raw2);
}
static void io_linked(file *f, void *p) {
  rc_chart_linked *x = p;
  IO(x->level_break), LIST(x, phrases, 4, io_word);
}
static void io_event(file *f, void *p) {
  rc_chart_event *x = p;
  IO(x->time), io(f, x->name, 256);
}
static void io_mark(file *f, void *p) {
  rc_chart_mark *x = p;
  IO(x->time), IO(x->id);
}
static void io_section(file *f, void *p) {
  rc_chart_section *x = p;
  io(f, x->name, 32), IO(x->number), IO(x->start), IO(x->end), IO(x->first_iteration), IO(x->last_iteration), IO(x->strings);
}
static void io_anchor(file *f, void *p) {
  rc_chart_anchor *x = p;
  IO(x->start), IO(x->end), IO(x->first_note), IO(x->last_note), io8(f, &x->fret), IO(x->raw), IO(x->width), IO(x->iteration);
}
static void io_extension(file *f, void *p) {
  rc_chart_extension *x = p;
  IO(x->time), io8(f, &x->fret), IO(x->raw0), IO(x->raw1), IO(x->raw2);
}
static void io_shape(file *f, void *p) {
  rc_chart_shape *x = p;
  IO(x->chord), IO(x->start), IO(x->end), IO(x->first_note), IO(x->last_note);
}
static void io_bend(file *f, void *p) { io(f, p, 12); }
static void io_note(file *f, void *p) {
  rc_chart_note *x = p;
  IO(x->mask), IO(x->flags), IO(x->hash), IO(x->time), IO(x->string), IO(x->fret), IO(x->anchor_fret), IO(x->anchor_width);
  IO(x->chord), IO(x->chord_notes), IO(x->phrase), IO(x->iteration), IO(x->shape), IO(x->next), IO(x->prev), IO(x->parent);
  IO(x->slide_to), IO(x->slide_unpitched_to), IO(x->finger), IO(x->tap), IO(x->pick), IO(x->slap), IO(x->pluck);
  IO(x->vibrato), IO(x->sustain), IO(x->max_bend), LIST(x, bends, 12, io_bend);
}
static void io_level(file *f, void *p) {
  rc_chart_level *l = p;
  IO(l->difficulty), LIST(l, anchors, 28, io_anchor), LIST(l, extensions, 12, io_extension);
  LIST(l, shapes, 20, io_shape), LIST(l, arpeggios, 20, io_shape), LIST(l, notes, 67, io_note);
  LIST(l, averages, 4, io_word), LIST(l, scored, 4, io_word), LIST(l, all, 4, io_word);
}

static void io_chart(file *f) {
  sng *s = f->s;
  rc_chart *c = &s->c;
  LIST(c, beats, 16, io_beat), LIST(c, phrases, 44, io_phrase), LIST(c, chords, 72, io_chord);
  LIST(c, chord_notes, 2376, io_chord_notes), LIST(c, lyrics, 60, io_lyric);
  for (int k = 0; k < 3 && c->nlyrics; k++) {  // only where there are words to draw
    io(f, &s->nfont[k], 4);
    if (f->in && (f->bad || s->nfont[k] < 0 || (size_t)s->nfont[k] > (f->size - f->at) / FONT[k] ||
                  !(s->font[k] = take(s, (size_t)s->nfont[k] * FONT[k])))) {
      f->bad = 1;
      return;
    }
    io(f, s->font[k], (size_t)s->nfont[k] * FONT[k]);
  }
  LIST(c, iterations, 24, io_iteration), LIST(c, phrase_extras, 16, io_extra), LIST(c, linked, 8, io_linked);
  LIST(c, actions, 260, io_event), LIST(c, events, 260, io_event), LIST(c, tones, 8, io_mark), LIST(c, dna, 8, io_mark);
  LIST(c, sections, 88, io_section), LIST(c, levels, 36, io_level);
  IO(c->max_score), IO(c->max_notes), IO(c->max_scored), IO(c->points_per_note), IO(c->first_beat_length), IO(c->start_time);
  IO(c->capo), io(f, c->converted, 32), IO(c->part), IO(c->song_length), IO(c->strings);
  if (c->strings < 0 || c->strings > 16) {
    f->bad = 1;
    return;
  }
  io(f, c->tuning, (size_t)c->strings * 2), IO(c->first_note), IO(c->max_difficulty);
}

// The 7th and 8th strings' frets, for reading: from the block Seven-String Guitar reads after the chart ("RS7X": a
// 16-byte header, then sections of an ID, version, flags and size; CHDT has {fret, finger} by chord and string), or from
// the last byte of a chord's name, as its older songs have them
static void read_extended(sng *s) {
  rc_chart *c = &s->c;
  const uint8_t *p = s->rest;
  int columns = 0;
  uint16_t header;
  if (s->nrest >= 16 && !memcmp(p, "RS7X", 4)) {
    memcpy(&header, p + 6, 2);
    uint32_t len;
    for (size_t at = header; at >= 16 && at <= s->nrest && s->nrest - at >= 12; at += len) {
      const uint8_t *id = p + at;
      memcpy(&len, id + 8, 4);
      at += 12;
      if (len > s->nrest - at) return;
      if (!memcmp(id, "STRS", 4) && len >= 4) columns = p[at] ? 0 : p[at + 2];
      uint32_t rows = 0;
      if (memcmp(id, "CHDT", 4) || len < 4 || !columns) continue;
      memcpy(&rows, p + at, 4);
      if (rows != (uint32_t)c->nchords || (uint64_t)rows * (uint64_t)columns * 2 != len - 4) return;
      for (uint32_t t = 0; t < rows; t++)
        for (int k = 0; k < columns && k < 2; k++) {
          c->chords[t].frets[6 + k] = (int8_t)p[at + 4 + (t * (size_t)columns + (size_t)k) * 2];
          c->chords[t].fingers[6 + k] = (int8_t)p[at + 5 + (t * (size_t)columns + (size_t)k) * 2];
        }
    }
  } else if (c->strings == 7) {
    for (int t = 0; t < c->nchords; t++) {
      uint8_t b = (uint8_t)c->chords[t].name[31];
      if (!(b & 31) || !memchr(c->chords[t].name, 0, 31)) continue;
      c->chords[t].frets[6] = (int8_t)((b & 31) - 1), c->chords[t].fingers[6] = (int8_t)((b >> 5) - 1);
    }
  }
}

rc_chart *rs_sng_read(const uint8_t *body, size_t size) {
  if (!body || size > MAX_BODY) return NULL;
  sng *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->c.size = sizeof s->c;
  s->c.name = "";
  file f = {.s = s, .in = body, .size = size};
  io_chart(&f);
  s->nrest = f.bad ? 0 : size - f.at;
  if (f.bad || !(s->rest = take(s, s->nrest))) {
    rs_sng_free(&s->c);
    return NULL;
  }
  memcpy(s->rest, body + f.at, s->nrest);
  read_extended(s);
  return &s->c;
}

size_t rs_sng_length(const rc_chart *c) {
  file f = {.s = of(c)};
  io_chart(&f);
  return f.at;
}
uint8_t *rs_sng_write(const rc_chart *c, size_t *size) {
  sng *s = of(c);
  file f = {.s = s};
  io_chart(&f);
  if (f.bad || f.at + s->nrest > MAX_BODY || !(f.out = malloc(f.at + s->nrest + 1))) return NULL;
  *size = f.at + s->nrest;
  f.at = 0;
  io_chart(&f);
  memcpy(f.out + f.at, s->rest, s->nrest);
  return f.out;
}

// --- the check -------------------------------------------------------------------------------------------------------
static int time_ok(float t) { return isfinite(t) && t >= 0 && t < 1e6f; }
static int fret_ok(int f) { return f >= -1 && f <= 24; }
static int id_ok(int32_t id, int32_t n) { return id >= -1 && id < n; }

#define BAD(...) return snprintf(why, n, __VA_ARGS__), -1
#define HAS(o, l) has(of(c), (o)->l, (o)->n##l, sizeof *(o)->l)

static int check_bends(const rc_chart_bend *b, int32_t k) {
  if (k < 0 || k > RC_CHART_BENDS) return -1;
  while (k--) if (!time_ok(b[k].time) || !isfinite(b[k].step)) return -1;
  return 0;
}

static int check_level(const rc_chart *c, int l, char *why, size_t n) {
  const rc_chart_level *v = &c->levels[l];
  if (!HAS(v, notes) || !HAS(v, anchors) || !HAS(v, extensions) || !HAS(v, shapes) || !HAS(v, arpeggios))
    BAD("level %d has a list the chart doesn't own", l);
  if (v->nnotes > MAX_LINK || v->nshapes > MAX_LINK || v->narpeggios > MAX_LINK)
    BAD("level %d has more than %d notes or shapes", l, MAX_LINK);
  int strings = c->strings > 6 ? c->strings : 6;
  if (strings > RC_CHART_STRINGS) strings = RC_CHART_STRINGS;
  for (int k = 0; k < v->nnotes; k++) {
    const rc_chart_note *x = &v->notes[k];
    if (!time_ok(x->time) || !time_ok(x->sustain)) BAD("level %d, note %d: no time (%g for %g)", l, k, x->time, x->sustain);
    if (!c->niterations || x->time < c->iterations[0].start) BAD("level %d, note %d: at %g, before the first phrase", l, k, x->time);
    if (!id_ok(x->chord, c->nchords)) BAD("level %d, note %d: no chord %d", l, k, x->chord);
    if (!id_ok(x->chord_notes, c->nchord_notes) || (x->chord < 0 && x->chord_notes >= 0))
      BAD("level %d, note %d: no chord notes %d", l, k, x->chord_notes);
    if (x->chord < 0 && (x->string < 0 || x->string >= strings)) BAD("level %d, note %d: no string %d", l, k, x->string);
    if (x->chord < 0 && (x->fret < 0 || x->fret > 24)) BAD("level %d, note %d: no fret %d", l, k, x->fret);
    if (!fret_ok(x->slide_to) || !fret_ok(x->slide_unpitched_to)) BAD("level %d, note %d: a slide off the neck", l, k);
    if (!isfinite(x->max_bend) || x->nbends < 0 || x->nbends > RC_CHART_BENDS || !HAS(x, bends) || check_bends(x->bends, x->nbends))
      BAD("level %d, note %d: a bad bend", l, k);
  }
  for (int k = 0; k < v->nanchors; k++) {
    const rc_chart_anchor *a = &v->anchors[k];
    if (!time_ok(a->start) || !time_ok(a->end) || a->end < a->start) BAD("level %d, anchor %d: no time", l, k);
    if (a->fret < 0 || a->fret > 24 || a->width < 1 || a->width > 24) BAD("level %d, anchor %d: fret %d, width %d", l, k, a->fret, a->width);
  }
  for (int k = 0; k < v->nextensions; k++)
    if (!time_ok(v->extensions[k].time) || v->extensions[k].fret < 0 || v->extensions[k].fret > 24)
      BAD("level %d, extension %d: bad", l, k);
  for (int w = 0; w < 2; w++)
    for (int k = 0; k < (w ? v->narpeggios : v->nshapes); k++) {
      const rc_chart_shape *h = w ? &v->arpeggios[k] : &v->shapes[k];
      if (h->chord < 0 || h->chord >= c->nchords) BAD("level %d, shape %d: no chord %d", l, k, h->chord);
      if (!time_ok(h->start) || !time_ok(h->end) || h->end < h->start) BAD("level %d, shape %d: no time", l, k);
    }
  return 0;
}

static int check_chords(const rc_chart *c, const rc_chart *was, char *why, size_t n) {
  int block = of(c)->nrest > 0;
  if (block && (c->nchords != was->nchords || c->nchord_notes != was->nchord_notes))
    BAD("chords added or removed in a song for more than six strings");
  for (int k = 0; k < c->nchords; k++) {
    const rc_chart_chord *x = &c->chords[k];
    for (int s = 0; s < RC_CHART_STRINGS; s++) {
      int old = s < 6 || k >= was->nchords ? -1 : was->chords[k].frets[s], finger = s < 6 || k >= was->nchords ? -1 : was->chords[k].fingers[s];
      if (s < 6 ? !fret_ok(x->frets[s]) || x->fingers[s] < -1 || x->fingers[s] > 5 : x->frets[s] != old || x->fingers[s] != finger)
        BAD("chord %d: string %d can't have fret %d, finger %d", k, s, x->frets[s], x->fingers[s]);
      if (s < 6 && (x->midi[s] < -1 || x->midi[s] > 127)) BAD("chord %d: no note %d", k, x->midi[s]);
    }
  }
  for (int k = 0; k < c->nchord_notes; k++) {
    const rc_chart_chord_notes *x = &c->chord_notes[k];
    for (int s = 0; s < RC_CHART_STRINGS; s++) {
      if (s > 5 && (x->mask[s] || x->slide_to[s] != -1 || x->slide_unpitched_to[s] != -1 || x->vibrato[s] || x->nbends[s]))
        BAD("chord notes %d: string %d is set", k, s);
      if (!fret_ok(x->slide_to[s]) || !fret_ok(x->slide_unpitched_to[s])) BAD("chord notes %d: a slide off the neck", k);
      if (check_bends(x->bends[s], x->nbends[s])) BAD("chord notes %d: a bad bend", k);
    }
  }
  return 0;
}

int rs_sng_check(const rc_chart *c, const rc_chart *was, char *why, size_t n) {
  if (!HAS(c, beats) || !HAS(c, phrases) || !HAS(c, iterations) || !HAS(c, sections) || !HAS(c, chords) || !HAS(c, chord_notes) ||
      !HAS(c, tones) || !HAS(c, events) || !HAS(c, actions) || !HAS(c, dna) || !HAS(c, lyrics) || !HAS(c, phrase_extras) ||
      !HAS(c, linked) || !HAS(c, levels))
    BAD("a list the chart doesn't own");
  if (c->strings != was->strings) BAD("%d strings, not %d", c->strings, was->strings);
  if (!c->nlevels != !was->nlevels) BAD(c->nlevels ? "levels in a chart that has none" : "no level left");
  if (c->nlevels > MAX_LEVELS && c->nlevels > was->nlevels) BAD("%d levels, over %d", c->nlevels, MAX_LEVELS);
  if (c->nlevels && (!c->nphrases || !c->niterations)) BAD("no phrases");
  if (c->nlyrics && !was->nlyrics) BAD("lyrics in a chart without their letters");
  if (c->nphrases > MAX_LINK || c->niterations > MAX_LINK || c->nchords > MAX_LINK || c->nchord_notes > MAX_LINK) BAD("too many phrases or chords");
  for (int k = 0; k < c->nbeats; k++)
    if (!time_ok(c->beats[k].time) || (k && c->beats[k].time < c->beats[k - 1].time)) BAD("beat %d: not in time order", k);
  for (int k = 0; k < c->nphrases; k++)
    if (c->phrases[k].max_difficulty < 0) BAD("phrase %d: level %d", k, c->phrases[k].max_difficulty);
  for (int k = 0; k < c->niterations; k++) {
    const rc_chart_iteration *x = &c->iterations[k];
    if (x->phrase < 0 || x->phrase >= c->nphrases) BAD("phrase iteration %d: no phrase %d", k, x->phrase);
    if (!time_ok(x->start) || !time_ok(x->end) || (k && x->start < x[-1].start)) BAD("phrase iteration %d: not in time order", k);
  }
  for (int k = 0; k < c->nsections; k++)
    if (!time_ok(c->sections[k].start) || !time_ok(c->sections[k].end) || !c->niterations) BAD("section %d: no time", k);
  int tones = 3;  // A to D; some custom songs have more
  for (int k = 0; k < was->ntones; k++) if (was->tones[k].id > tones) tones = was->tones[k].id;
  for (int k = 0; k < c->ntones; k++)
    if (!time_ok(c->tones[k].time) || c->tones[k].id < 0 || c->tones[k].id > tones)
      BAD("tone change %d: tone %d at %g", k, c->tones[k].id, c->tones[k].time);
  for (int k = 0; k < c->ndna; k++) if (!time_ok(c->dna[k].time)) BAD("DNA %d: no time", k);
  for (int k = 0; k < c->nevents; k++) if (!time_ok(c->events[k].time)) BAD("event %d: no time", k);
  for (int k = 0; k < c->nactions; k++) if (!time_ok(c->actions[k].time)) BAD("action %d: no time", k);
  for (int k = 0; k < c->nlyrics; k++)
    if (!time_ok(c->lyrics[k].time) || !time_ok(c->lyrics[k].length)) BAD("lyric %d: no time", k);
  for (int k = 0; k < c->nlinked; k++) {
    if (!HAS(&c->linked[k], phrases)) BAD("a list the chart doesn't own");
    for (int j = 0; j < c->linked[k].nphrases; j++)
      if (!id_ok(c->linked[k].phrases[j], c->nphrases)) BAD("linked phrases %d: no phrase %d", k, c->linked[k].phrases[j]);
  }
  if (check_chords(c, was, why, n)) return -1;
  for (int l = 0; l < c->nlevels; l++) if (check_level(c, l, why, n)) return -1;
  return 0;
}

// --- what follows from an edit ---------------------------------------------------------------------------------------
// Sorts a list by the float at `key` of its records, equal ones as they were
static int by_time(void *at, int32_t n, size_t each, size_t key) {
  char *p = at, *tmp = NULL;
  for (int32_t k = 1; k < n; k++) {
    float t, u;
    memcpy(&t, p + (size_t)k * each + key, 4);
    memcpy(&u, p + ((size_t)k - 1) * each + key, 4);
    if (t >= u) continue;
    if (!tmp && !(tmp = malloc(each))) return -1;
    int32_t lo = 0, hi = k;  // the first later than it
    while (lo < hi) {
      int32_t mid = lo + (hi - lo) / 2;
      memcpy(&u, p + (size_t)mid * each + key, 4);
      if (u <= t) lo = mid + 1; else hi = mid;
    }
    memcpy(tmp, p + (size_t)k * each, each);
    memmove(p + ((size_t)lo + 1) * each, p + (size_t)lo * each, (size_t)(k - lo) * each);
    memcpy(p + (size_t)lo * each, tmp, each);
  }
  free(tmp);
  return 0;
}
#define BY_TIME(o, l, key) by_time((o)->l, (o)->n##l, sizeof *(o)->l, offsetof(__typeof__(*(o)->l), key))

static int iteration_at(const rc_chart *c, float t) {  // the last that has started, 0 before the first
  int lo = 0, hi = c->niterations;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (c->iterations[mid].start <= t) lo = mid + 1; else hi = mid;
  }
  return lo ? lo - 1 : 0;
}

static int plays(const rc_chart *c, const rc_chart_note *x, int string) {
  return x->chord < 0 ? x->string == string : string < RC_CHART_STRINGS && c->chords[x->chord].frets[string] != -1;
}

static uint32_t made_mask(const rc_chart_note *x) {
  uint32_t m = x->mask & ~(uint32_t)MADE;
  if (x->sustain > 0) m |= RC_CHART_SUSTAIN;
  if (x->chord >= 0) return m | RC_CHART_CHORD | (x->chord_notes >= 0 ? RC_CHART_CHORD_NOTES : 0);
  return m | RC_CHART_SINGLE | (x->fret == 0 ? RC_CHART_OPEN : 0) | (x->slap != -1 ? RC_CHART_SLAP : 0) |
         (x->pluck != -1 ? RC_CHART_PLUCK : 0) | (x->slide_to != -1 ? RC_CHART_SLIDE : 0) |
         (x->slide_unpitched_to != -1 ? RC_CHART_SLIDE_UNPITCHED : 0) | (x->nbends ? RC_CHART_BEND : 0) |
         (x->tap != -1 ? RC_CHART_TAP : 0) | (x->vibrato ? RC_CHART_VIBRATO : 0) | (x->finger != -1 ? RC_CHART_LEFT_HAND : 0) |
         (x->shape[1] != -1 ? RC_CHART_ARPEGGIO : 0);
}

static int by_hash(const void *a, const void *b) {
  const rc_chart_note *x = *(rc_chart_note *const *)a, *y = *(rc_chart_note *const *)b;
  return x->hash != y->hash ? (x->hash < y->hash ? -1 : 1) : x < y ? -1 : x > y;
}
static int unique_hashes(rc_chart_level *v) {
  rc_chart_note **p = malloc(((size_t)v->nnotes + 1) * sizeof *p);
  if (!p) return -1;
  for (int again = 1, round = 0; again && round < 32; round++) {
    again = 0;
    for (int k = 0; k < v->nnotes; k++) p[k] = &v->notes[k];
    qsort(p, (size_t)v->nnotes, sizeof *p, by_hash);
    uint32_t last = 0;  // 0 is a new note's: none keeps it
    for (int k = 0; k < v->nnotes; k++) {
      uint32_t h = p[k]->hash;
      if (h == last) {
        uint32_t t;
        memcpy(&t, &p[k]->time, 4);
        h ^= t * 0x9e3779b1u + (uint32_t)(p[k] - v->notes) * 0x85ebca77u + (uint32_t)round + 1;
        h = (h ^ h >> 15) * 0xc2b2ae3du;
        p[k]->hash = h ^ h >> 13;
        again = 1;
      } else {
        last = h;
      }
    }
  }
  free(p);
  return 0;
}

// The shape or anchor's first and last note: among the notes from `start` up to `end`
static int notes_within(const rc_chart_level *v, float start, float end, float *first, float *last) {
  int lo = 0, hi = v->nnotes, any = 0;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (v->notes[mid].time < start) lo = mid + 1; else hi = mid;
  }
  for (int k = lo; k < v->nnotes && v->notes[k].time < end; k++) {
    const rc_chart_note *x = &v->notes[k];
    if (!any++) *first = x->time;
    *last = x->time + (x->time + x->sustain < end ? x->sustain : 0);
  }
  return any;
}

static int shape_at(const rc_chart_shape *s, int n, float t) {
  for (int k = 0; k < n && s[k].start <= t; k++) if (t < s[k].end) return k;
  return -1;
}

static int rebuild_level(rc_chart *c, int l) {
  rc_chart_level *v = &c->levels[l];
  if (BY_TIME(v, notes, time) || BY_TIME(v, anchors, start) || BY_TIME(v, extensions, time) || BY_TIME(v, shapes, start) ||
      BY_TIME(v, arpeggios, start))
    return -1;
  sng *s = of(c);
  float *averages = take(s, (size_t)c->nphrases * 4);
  int32_t *scored = take(s, (size_t)c->niterations * 4), *all = take(s, (size_t)c->niterations * 4);
  if (!averages || !scored || !all || unique_hashes(v)) return -1;
  v->averages = averages, v->scored = scored, v->all = all;
  v->naverages = c->nphrases, v->nscored = v->nall = c->niterations;
  for (int k = 0, a = 0; k < v->nnotes; k++) {
    rc_chart_note *x = &v->notes[k];
    x->iteration = iteration_at(c, x->time);
    x->phrase = c->iterations[x->iteration].phrase;
    all[x->iteration]++;
    scored[x->iteration] += !(x->mask & RC_CHART_IGNORE);
    x->shape[0] = (int16_t)shape_at(v->shapes, v->nshapes, x->time);
    x->shape[1] = (int16_t)shape_at(v->arpeggios, v->narpeggios, x->time);
    while (a + 1 < v->nanchors && v->anchors[a + 1].start <= x->time) a++;
    if (a < v->nanchors && v->anchors[a].start <= x->time)
      x->anchor_fret = (int8_t)v->anchors[a].fret, x->anchor_width = (int8_t)v->anchors[a].width;
    if (x->chord >= 0) x->string = x->fret = -1;
    x->prev = x->next = x->parent = -1;
    if (k && x[-1].iteration == x->iteration) x->prev = (int16_t)(k - 1), x[-1].next = (int16_t)k;
    if (!(x->mask & RC_CHART_LINKED_FROM)) continue;
    // the nearest note before it on a string of its own, when that one is linked on
    for (int j = k - 1; j >= 0 && x->parent < 0; j--) {
      int same = 0;
      for (int q = 0; q < RC_CHART_STRINGS && !same; q++) same = plays(c, x, q) && plays(c, &v->notes[j], q);
      if (same && !(v->notes[j].mask & RC_CHART_LINKED)) break;
      if (same) x->parent = (int16_t)j;
    }
    if (x->parent < 0) x->mask &= ~(uint32_t)RC_CHART_LINKED_FROM;
  }
  for (int k = 0; k < v->nnotes; k++) v->notes[k].mask = made_mask(&v->notes[k]);
  for (int p = 0; p < c->nphrases; p++) {
    int times = 0, notes = 0;
    for (int i = 0; i < c->niterations; i++) if (c->iterations[i].phrase == p) times++, notes += all[i];
    averages[p] = times ? (float)notes / (float)times : 0;
  }
  for (int k = 0; k < v->nanchors; k++) {
    rc_chart_anchor *a = &v->anchors[k];
    a->iteration = iteration_at(c, a->start);
    if (!notes_within(v, a->start, a->end, &a->first_note, &a->last_note))
      a->first_note = 3.40282347e+38f, a->last_note = 1.17549435e-38f;  // as the game's own have it
  }
  for (int w = 0; w < 2; w++)
    for (int k = 0; k < (w ? v->narpeggios : v->nshapes); k++) {
      rc_chart_shape *h = w ? &v->arpeggios[k] : &v->shapes[k];
      if (!notes_within(v, h->start, h->end, &h->first_note, &h->last_note)) h->first_note = h->last_note = -1;
    }
  return 0;
}

// Whether two records or lists are written the same
static int same(const rc_chart *a, const void *x, const rc_chart *b, const void *y, void (*record)(file *, void *)) {
  file f = {.s = of(a)}, g = {.s = of(b)};
  record(&f, (void *)(uintptr_t)x), record(&g, (void *)(uintptr_t)y);
  if (f.at != g.at) return 0;
  f.out = malloc(f.at + 1), g.out = malloc(g.at + 1);
  f.at = g.at = 0;
  int is = 0;
  if (f.out && g.out) {
    record(&f, (void *)(uintptr_t)x), record(&g, (void *)(uintptr_t)y);
    is = !memcmp(f.out, g.out, f.at);
  }
  free(f.out), free(g.out);
  return is;
}
static void io_beats(file *f, void *p) { rc_chart *c = p; LIST(c, beats, 16, io_beat); }
static void io_grid(file *f, void *p) { rc_chart *c = p; LIST(c, phrases, 44, io_phrase), LIST(c, iterations, 24, io_iteration); }
static void io_sections(file *f, void *p) { rc_chart *c = p; LIST(c, sections, 88, io_section); }
static void io_chords(file *f, void *p) { rc_chart *c = p; LIST(c, chords, 72, io_chord); }

static void totals(rc_chart *c) {
  int all = 0, scored = 0;
  float first = 0;
  for (int l = 0; l < c->nlevels; l++)
    for (int k = 0; k < c->levels[l].nnotes; k++) {
      const rc_chart_note *x = &c->levels[l].notes[k];
      if (!rc_chart_in_full(c, l, x)) continue;
      if (!all++ || x->time < first) first = x->time;
      scored += !(x->mask & RC_CHART_IGNORE);
    }
  c->max_notes = all, c->max_scored = scored;
  c->points_per_note = all ? (float)(c->max_score / all) : 0;
  c->first_note[0] = c->first_note[1] = first;
  c->max_difficulty = c->nlevels - 1;
}

static void sections(rc_chart *c, int moved) {
  for (int k = 0; k < c->nsections; k++) {
    rc_chart_section *x = &c->sections[k];
    if (moved) {
      x->first_iteration = x->last_iteration = iteration_at(c, x->start);
      while (x->last_iteration + 1 < c->niterations && c->iterations[x->last_iteration + 1].start < x->end) x->last_iteration++;
    }
    for (int l = 0; l < c->nlevels && l < MAX_LEVELS; l++)
      for (int j = 0; j < c->levels[l].nnotes; j++) {
        const rc_chart_note *n = &c->levels[l].notes[j];
        if (n->time < x->start) continue;
        if (n->time >= x->end) break;
        for (int q = 0; q < RC_CHART_STRINGS; q++) if (plays(c, n, q)) x->strings[l] |= (uint8_t)(1u << q);
      }
  }
}

int rs_sng_rebuild(rc_chart *c, const rc_chart *was) {
  if (BY_TIME(c, tones, time) || BY_TIME(c, events, time) || BY_TIME(c, actions, time) || BY_TIME(c, dna, time) ||
      BY_TIME(c, lyrics, time) || BY_TIME(c, sections, start))
    return -1;
  int beats = !was || !same(c, c, was, was, io_beats);
  for (int p = 0; p < c->nphrases; p++) {
    c->phrases[p].iterations = 0;
    if (c->nlevels && c->phrases[p].max_difficulty >= c->nlevels) c->phrases[p].max_difficulty = c->nlevels - 1;
  }
  for (int k = 0; k < c->niterations; k++) {
    rc_chart_iteration *x = &c->iterations[k];
    c->phrases[x->phrase].iterations++;
    if (k) x[-1].end = x->start;
    for (int d = 0; d < 3; d++) if (x->difficulty[d] > c->phrases[x->phrase].max_difficulty) x->difficulty[d] = c->phrases[x->phrase].max_difficulty;
  }
  int grid = !was || !same(c, c, was, was, io_grid), chords = !was || !same(c, c, was, was, io_chords), notes = 0;
  for (int l = 0; l < c->nlevels; l++) {
    c->levels[l].difficulty = l;
    if (!grid && !chords && l < was->nlevels && same(c, &c->levels[l], was, &was->levels[l], io_level)) continue;
    notes = 1;
    if (rebuild_level(c, l)) return -1;
  }
  if (c->nlevels && (!was || notes || grid || c->nlevels != was->nlevels)) totals(c);
  if (beats || grid)
    for (int k = 0; k < c->nbeats; k++) {  // one at a phrase's start is still the phrase's before it
      int i = iteration_at(c, c->beats[k].time);
      while (i && c->iterations[i].start >= c->beats[k].time) i--;
      if (c->niterations) c->beats[k].iteration = i;
    }
  if (was && beats && c->nbeats) {
    c->start_time = c->beats[0].time;
    if (c->nbeats > 1) c->first_beat_length = c->beats[1].time - c->beats[0].time;
  }
  int moved = !was || grid || !same(c, c, was, was, io_sections);
  if (notes || moved) sections(c, moved);
  if (grid && c->niterations) c->song_length = c->iterations[c->niterations - 1].end;
  return 0;
}

// --- a mod's edits ---------------------------------------------------------------------------------------------------
void rc_chart_note_init(rc_chart_note *n, float time, int string, int fret) {
  memset(n, 0, sizeof *n);
  n->time = time, n->string = (int8_t)string, n->fret = (int8_t)fret;
  n->flags = RC_CHART_NUMBERED;
  n->mask = RC_CHART_SINGLE;
  n->slide_to = n->slide_unpitched_to = n->finger = n->tap = n->slap = n->pluck = -1;
  n->chord = n->chord_notes = -1;
  n->shape[0] = n->shape[1] = n->next = n->prev = n->parent = -1;
}

int rc_chart_note_add(rc_chart *c, rc_chart_level *l, const rc_chart_note *n) {
  rc_chart_note copy = *n;  // it may be in this list, which can move
  int at = l->nnotes;
  while (at > 0 && l->notes[at - 1].time > copy.time) at--;
  rc_chart_note *to = RC_CHART_ADD(c, l, notes, at);
  if (!to) return -1;
  const rc_chart_bend *bends = copy.bends;
  int nbends = copy.nbends;
  copy.bends = NULL, copy.nbends = 0;
  *to = copy;
  if (nbends && rc_chart_note_bend(c, to, bends, nbends)) return RC_CHART_REMOVE(l, notes, at), -1;
  to->max_bend = copy.max_bend;
  return at;
}
int rc_chart_note_remove(rc_chart_level *l, int at) { return RC_CHART_REMOVE(l, notes, at); }

int rc_chart_note_bend(rc_chart *c, rc_chart_note *note, const rc_chart_bend *bends, int n) {
  if (n < 0 || n > RC_CHART_BENDS || (n && !bends)) return -1;
  rc_chart_bend *to = n ? take(of(c), (size_t)n * sizeof *to) : NULL;
  if (n && !to) return -1;
  if (n) memcpy(to, bends, (size_t)n * sizeof *to);
  note->bends = to, note->nbends = n, note->max_bend = 0;
  for (int k = 0; k < n; k++) if (to[k].step > note->max_bend) note->max_bend = to[k].step;
  return 0;
}

int rc_chart_lowest(rc_chart *c, rc_chart_note *n) {
  if (n->chord < 0 || n->chord >= c->nchords) return 0;
  static const int from[RC_CHART_STRINGS] = {7, 6, 0, 1, 2, 3, 4, 5};
  const rc_chart_chord *x = &c->chords[n->chord];
  int s = -1;
  for (int k = 0; k < RC_CHART_STRINGS && s < 0; k++) if (x->frets[from[k]] != -1) s = from[k];
  if (s < 0) return 0;
  uint32_t mute = n->mask & RC_CHART_FRET_HAND_MUTE ? RC_CHART_MUTE : 0;
  n->mask &= RC_CHART_PALM_MUTE | RC_CHART_ACCENT | RC_CHART_IGNORE | RC_CHART_LINKED | RC_CHART_LINKED_FROM;
  n->mask |= mute;
  n->string = (int8_t)s, n->fret = x->frets[s];
  if (n->chord_notes >= 0 && n->chord_notes < c->nchord_notes && s < 6) {
    const rc_chart_chord_notes *t = &c->chord_notes[n->chord_notes];
    n->mask |= t->mask[s] & (RC_CHART_TREMOLO | RC_CHART_HARMONIC | RC_CHART_PALM_MUTE | RC_CHART_HAMMER_ON | RC_CHART_PULL_OFF |
                             RC_CHART_PINCH_HARMONIC | RC_CHART_MUTE | RC_CHART_ACCENT);
    n->slide_to = t->slide_to[s], n->slide_unpitched_to = t->slide_unpitched_to[s], n->vibrato = t->vibrato[s];
    if (t->nbends[s] > 0) rc_chart_note_bend(c, n, t->bends[s], t->nbends[s]);
  }
  n->chord = n->chord_notes = -1;
  return 1;
}

int rc_chart_drop_chords(rc_chart *c) {
  int done = 0;
  for (int l = 0; l < c->nlevels; l++)
    for (int k = 0; k < c->levels[l].nnotes; k++) done += rc_chart_lowest(c, &c->levels[l].notes[k]);
  return done;
}

int rc_chart_keep_level(rc_chart *c, int level) {
  if (level < RC_CHART_FULL || c->nlevels < 1) return -1;
  rc_chart_level to = {0};
  for (int i = 0; i < c->niterations; i++) {
    const rc_chart_iteration *it = &c->iterations[i];
    if (it->phrase < 0 || it->phrase >= c->nphrases) return -1;
    int most = c->phrases[it->phrase].max_difficulty, l = level == RC_CHART_FULL || level > most ? most : level;
    if (l < 0 || l >= c->nlevels) return -1;
    const rc_chart_level *from = &c->levels[l];
    float end = i + 1 < c->niterations ? it[1].start : INFINITY;
#define TAKE(list, key)                                              \
  for (int k = 0; k < from->n##list; k++) {                          \
    if (from->list[k].key < it->start || from->list[k].key >= end) continue; \
    __typeof__(from->list) x = RC_CHART_ADD(c, &to, list, -1);       \
    if (!x) return -1;                                               \
    *x = from->list[k];                                              \
  }
    TAKE(notes, time)
    TAKE(extensions, time)
    TAKE(shapes, start)
    TAKE(arpeggios, start)
    for (int k = 0; k < from->nanchors; k++) {  // what of them is in this iteration
      rc_chart_anchor a = from->anchors[k];
      if (a.start >= end || a.end <= it->start) continue;
      if (a.start < it->start) a.start = it->start;
      if (a.end > end) a.end = end;
      rc_chart_anchor *last = to.nanchors ? &to.anchors[to.nanchors - 1] : NULL;
      if (last && last->end == a.start && last->fret == a.fret && last->width == a.width) {
        last->end = a.end;
        continue;
      }
      if (!(last = RC_CHART_ADD(c, &to, anchors, -1))) return -1;
      *last = a;
    }
  }
  c->levels[0] = to;
  c->nlevels = 1;
  for (int p = 0; p < c->nphrases; p++) c->phrases[p].max_difficulty = 0;
  c->nlinked = c->nphrase_extras = 0;
  return 1;
}

static int six_strings(const rc_chart *c) { return c->nlevels && c->strings <= 6 && !of(c)->nrest; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
// By how much frets from lo to hi may move: by, or an octave the other way; 0: neither
static int octave(int lo, int hi, int by) {
  for (int k = 0; k < 3; k++, by += by > 0 ? -12 : 12) if (lo + by >= 0 && hi + by <= 24) return by;
  return 0;
}

int rc_chart_transpose(rc_chart *c, int semitones) {
  if (!six_strings(c) || semitones < -12 || semitones > 12) return -1;
  if (!semitones) return 0;
  int8_t *moved = calloc((size_t)c->nchords + 1, 1), *slid = calloc((size_t)c->nchord_notes + 1, 1);
  if (!moved || !slid) return free(moved), free(slid), -1;
  int done = 0;
  for (int k = 0; k < c->nchords; k++) {
    rc_chart_chord *x = &c->chords[k];
    int lo = 24, hi = 0;
    for (int s = 0; s < 6; s++) if (x->frets[s] != -1) lo = x->frets[s] < lo ? x->frets[s] : lo, hi = x->frets[s] > hi ? x->frets[s] : hi;
    int by = moved[k] = (int8_t)(lo <= hi ? octave(lo, hi, semitones) : 0);
    if (!by) continue;
    for (int s = 0; s < 6; s++) {
      if (x->frets[s] == -1) continue;
      x->fingers[s] = x->frets[s] + by == 0 ? -1 : x->frets[s] == 0 ? 1 : x->fingers[s];
      x->frets[s] = (int8_t)(x->frets[s] + by);
      if (x->midi[s] != -1) x->midi[s] = clamp(x->midi[s] + by, 0, 127);
    }
    memset(x->name, 0, sizeof x->name);  // it is another chord now
    done++;
  }
  for (int l = 0; l < c->nlevels; l++) {
    rc_chart_level *v = &c->levels[l];
    for (int k = 0; k < v->nnotes; k++) {
      rc_chart_note *x = &v->notes[k];
      int by;
      if (x->chord >= 0) {
        if (x->chord >= c->nchords) continue;
        by = moved[x->chord];
        if (x->chord_notes >= 0 && x->chord_notes < c->nchord_notes && !slid[x->chord_notes]) {
          slid[x->chord_notes] = 1;
          for (int s = 0; s < 6; s++) {
            rc_chart_chord_notes *t = &c->chord_notes[x->chord_notes];
            if (t->slide_to[s] != -1) t->slide_to[s] = (int8_t)clamp(t->slide_to[s] + by, 1, 24);
            if (t->slide_unpitched_to[s] != -1) t->slide_unpitched_to[s] = (int8_t)clamp(t->slide_unpitched_to[s] + by, 1, 24);
          }
        }
      } else {
        by = octave(x->fret, x->fret, semitones);
        x->fret = (int8_t)(x->fret + by);
      }
      if (x->slide_to != -1) x->slide_to = (int8_t)clamp(x->slide_to + by, 1, 24);
      if (x->slide_unpitched_to != -1) x->slide_unpitched_to = (int8_t)clamp(x->slide_unpitched_to + by, 1, 24);
      done += by != 0;
    }
    for (int k = 0; k < v->nanchors; k++) v->anchors[k].fret = clamp(v->anchors[k].fret + semitones, 1, 24 - clamp(v->anchors[k].width, 1, 23) + 1);
    for (int k = 0; k < v->nextensions; k++) v->extensions[k].fret = clamp(v->extensions[k].fret + semitones, 1, 24);
  }
  free(moved), free(slid);
  return done;
}

#define SWAP(a, b) ({ __typeof__(a) t_ = (a); (a) = (b); (b) = t_; })
int rc_chart_mirror(rc_chart *c) {
  static const int GUITAR[6] = {40, 45, 50, 55, 59, 64}, BASS[4] = {28, 33, 38, 43};
  if (!six_strings(c)) return -1;
  int top = 3, done = 0, bass = 0;
  for (int k = 0; k < c->nchords; k++)
    for (int s = 0; s < 6; s++) if (c->chords[k].frets[s] != -1) {
      if (s > 3) top = 5;
      if (c->chords[k].midi[s] != -1 && c->chords[k].midi[s] < GUITAR[s] + c->tuning[s]) bass = 1;
    }
  for (int l = 0; l < c->nlevels; l++)
    for (int k = 0; k < c->levels[l].nnotes; k++) if (c->levels[l].notes[k].chord < 0 && c->levels[l].notes[k].string > 3) top = 5;
  if (top == 5) bass = 0;
  for (int k = 0; k < c->nchords; k++) {
    rc_chart_chord *x = &c->chords[k];
    for (int s = 0; s < top - s; s++) SWAP(x->frets[s], x->frets[top - s]), SWAP(x->fingers[s], x->fingers[top - s]);
    for (int s = 0; s <= top; s++) {
      int fret = x->frets[s] == 0 && c->capo > 0 ? c->capo : x->frets[s];
      x->midi[s] = fret < 0 ? -1 : clamp((bass ? BASS[s] : GUITAR[s]) + c->tuning[s] + fret, 0, 127);
    }
    memset(x->name, 0, sizeof x->name);
  }
  for (int k = 0; k < c->nchord_notes; k++) {
    rc_chart_chord_notes *x = &c->chord_notes[k];
    for (int s = 0; s < top - s; s++) {
      int o = top - s;
      SWAP(x->mask[s], x->mask[o]), SWAP(x->slide_to[s], x->slide_to[o]), SWAP(x->slide_unpitched_to[s], x->slide_unpitched_to[o]);
      SWAP(x->vibrato[s], x->vibrato[o]), SWAP(x->nbends[s], x->nbends[o]);
      for (int b = 0; b < RC_CHART_BENDS; b++) SWAP(x->bends[s][b], x->bends[o][b]);
    }
  }
  for (int l = 0; l < c->nlevels; l++)
    for (int k = 0; k < c->levels[l].nnotes; k++, done++) {
      rc_chart_note *x = &c->levels[l].notes[k];
      if (x->chord < 0) x->string = (int8_t)(top - x->string);
    }
  return done;
}

int rc_chart_shift(rc_chart *c, float seconds) {
  if (!isfinite(seconds)) return -1;
  if (seconds == 0) return 0;
#define SHIFT(o, list, key) for (int k = 0; k < (o)->n##list; k++) (o)->list[k].key += seconds
  SHIFT(c, beats, time);
  SHIFT(c, iterations, start);
  SHIFT(c, iterations, end);
  SHIFT(c, sections, start);
  SHIFT(c, sections, end);
  SHIFT(c, tones, time);
  SHIFT(c, events, time);
  SHIFT(c, actions, time);
  SHIFT(c, dna, time);
  SHIFT(c, lyrics, time);
  for (int j = 0; j < c->nchord_notes; j++)
    for (int s = 0; s < 6; s++)
      for (int k = 0; k < c->chord_notes[j].nbends[s] && k < RC_CHART_BENDS; k++) c->chord_notes[j].bends[s][k].time += seconds;
  for (int l = 0; l < c->nlevels; l++) {
    rc_chart_level *v = &c->levels[l];
    SHIFT(v, anchors, start);
    SHIFT(v, anchors, end);
    SHIFT(v, extensions, time);
    SHIFT(v, shapes, start);
    SHIFT(v, shapes, end);
    SHIFT(v, arpeggios, start);
    SHIFT(v, arpeggios, end);
    for (int j = 0; j < v->nnotes; j++) {
      v->notes[j].time += seconds;
      SHIFT(&v->notes[j], bends, time);
    }
  }
  return 1;
}

int rc_chart_cut(rc_chart *c, float from, float to) {
  int done = 0;
#define CUT(o, list, key)                                                              \
  do {                                                                                 \
    int left = 0;                                                                      \
    for (int k = 0; k < (o)->n##list; k++)                                             \
      if ((o)->list[k].key >= from && (o)->list[k].key < to) (o)->list[left++] = (o)->list[k]; \
    done += (o)->n##list - left, (o)->n##list = left;                                  \
  } while (0)
  if (!(from <= to)) return -1;
  if (c->nlyrics) CUT(c, lyrics, time);
  for (int l = 0; l < c->nlevels; l++) {
    CUT(&c->levels[l], notes, time);
    CUT(&c->levels[l], shapes, start);
    CUT(&c->levels[l], arpeggios, start);
  }
  return done;
}
