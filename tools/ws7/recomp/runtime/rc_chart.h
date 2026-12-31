// A song's chart, for a mod to read and to change: every level with its notes, and the phrases, chords, beats, tones,
// events and lyrics, as plain arrays. One source for both games.
//
//   static int no_chords(rc_chart *c, void *user) { return rc_chart_drop_chords(c) > 0; }   // 1: changed
//   __attribute__((constructor)) static void init(void) { rc_chart_on_load(no_chords, NULL, 0); }
//
// An edit runs while the game loads an arrangement, before the game has read any of it, on the thread that loads: it
// must not call the game. What a player is given is the chart as the last mod left it. Loading takes both players'
// arrangements in turn, and the lyrics' chart too, which has vocals and no levels.
//
// A list is a pointer and a count (c->beats, c->nbeats). Its records may be changed in place, and its count made
// smaller; it is made longer by RC_CHART_ADD or rc_chart_note_add only. Adding moves a list: take pointers into it again.
// Lists needn't be in time order when the edit returns (beats, phrases and iterations must be).
//
// After an edit the app puts right what follows from the notes, so a mod leaves it alone. Those fields are marked
// (made). Then it checks the chart. One the game couldn't read is refused with a log line that names the mod, and the
// chart is as it was before that mod.
#ifndef RC_CHART_H
#define RC_CHART_H

#include <stddef.h>
#include <stdint.h>

#define RC_CHART_STRINGS 8     // in a chord's arrays. The game's own have 6; 6 and 7 are a 7- or 8-string guitar's
#define RC_CHART_BENDS 32      // the most points of one bend
#define RC_CHART_FULL (-1)     // rc_chart_keep_level: each phrase at its highest level

// rc_chart_note.mask, and a string's in rc_chart_chord_notes. (made) from the note's fields for a single note
enum {
  RC_CHART_CHORD = 0x2,                 // (made)
  RC_CHART_OPEN = 0x4,                  // (made) fret 0
  RC_CHART_FRET_HAND_MUTE = 0x8,        // a chord's; a single note's is RC_CHART_MUTE
  RC_CHART_TREMOLO = 0x10,
  RC_CHART_HARMONIC = 0x20,
  RC_CHART_PALM_MUTE = 0x40,
  RC_CHART_SLAP = 0x80,                 // (made) slap 1
  RC_CHART_PLUCK = 0x100,               // (made) pluck 1
  RC_CHART_HAMMER_ON = 0x200,
  RC_CHART_PULL_OFF = 0x400,
  RC_CHART_SLIDE = 0x800,               // (made) slide_to
  RC_CHART_BEND = 0x1000,               // (made) bends
  RC_CHART_SUSTAIN = 0x2000,            // (made) sustain
  RC_CHART_TAP = 0x4000,                // (made) tap
  RC_CHART_PINCH_HARMONIC = 0x8000,
  RC_CHART_VIBRATO = 0x10000,           // (made) vibrato
  RC_CHART_MUTE = 0x20000,
  RC_CHART_IGNORE = 0x40000,            // shown, not judged
  RC_CHART_LEFT_HAND = 0x80000,         // (made) finger
  RC_CHART_RIGHT_HAND = 0x100000,
  RC_CHART_HIGH_DENSITY = 0x200000,     // a repeated chord, drawn small
  RC_CHART_SLIDE_UNPITCHED = 0x400000,  // (made) slide_unpitched_to
  RC_CHART_SINGLE = 0x800000,           // (made)
  RC_CHART_CHORD_NOTES = 0x1000000,     // (made) chord_notes
  RC_CHART_DOUBLE_STOP = 0x2000000,
  RC_CHART_ACCENT = 0x4000000,
  RC_CHART_LINKED = 0x8000000,          // the next note on the string goes on from this one, not picked again
  RC_CHART_LINKED_FROM = 0x10000000,    // it is that next note; cleared when no linked note is before it
  RC_CHART_ARPEGGIO = 0x20000000,       // (made) in an arpeggio's shape
  RC_CHART_STRUM = (int)0x80000000,     // a chord drawn with its notes, not as a box alone. With an open string it needs
                                        // chord_notes with RC_CHART_OPEN on that string, or the string is drawn on end
};
#define RC_CHART_NUMBERED 1u  // rc_chart_note.flags: its fret number is shown

typedef struct rc_chart_bend {
  float time;     // in the song, not from the note's start
  float step;     // semitones
  uint8_t raw[4];
} rc_chart_bend;
_Static_assert(sizeof(rc_chart_bend) == 12, "the mods have this size built in");

// A note, or a chord as one record
typedef struct rc_chart_note {
  float time, sustain;           // seconds
  uint32_t mask, flags;          // RC_CHART_...
  uint32_t hash;                 // tells a level's notes apart: 0 for a new one; (made) unique
  int8_t string, fret;           // string 0 is the thickest of the six; both -1 for a chord
  int8_t slide_to, slide_unpitched_to;  // a fret, -1 none
  int8_t finger, tap, pick, slap, pluck;  // -1 none; finger 0 thumb to 4 little; pick 0
  int8_t anchor_fret, anchor_width;     // (made) the hand's place
  int8_t pad;
  int32_t chord, chord_notes;    // in c->chords, and in c->chord_notes when its strings have techniques; -1 none
  int32_t phrase, iteration;     // (made)
  int16_t shape[2];              // (made) in the level's shapes and arpeggios, -1 none
  int16_t next, prev, parent;    // (made) in the level's notes, -1 none
  int16_t vibrato;               // its speed (40, 80, 120), 0 none
  float max_bend;                // semitones; rc_chart_note_bend sets it
  int32_t nbends;
  rc_chart_bend *bends;          // rc_chart_note_bend sets them
  uint8_t later[48];
} rc_chart_note;
_Static_assert(sizeof(rc_chart_note) == 128, "the mods have this size built in");

// Where the hand is: the lit lane, `width` frets from `fret`
typedef struct rc_chart_anchor {
  float start, end, first_note, last_note;  // the last two (made)
  int32_t fret, width, iteration;           // iteration (made)
  uint8_t raw[3], later[33];
} rc_chart_anchor;
_Static_assert(sizeof(rc_chart_anchor) == 64, "the mods have this size built in");

typedef struct rc_chart_extension {
  float time;
  int32_t fret, raw0;
  int16_t raw1;
  uint8_t raw2, later[17];
} rc_chart_extension;
_Static_assert(sizeof(rc_chart_extension) == 32, "the mods have this size built in");

typedef struct rc_chart_shape {  // a hand shape: a chord held
  int32_t chord;
  float start, end, first_note, last_note;  // the last two (made)
  uint8_t later[12];
} rc_chart_shape;
_Static_assert(sizeof(rc_chart_shape) == 32, "the mods have this size built in");

// One difficulty. A phrase's levels go from 0 to its max_difficulty; the notes of the last are the whole of it
typedef struct rc_chart_level {
  int32_t difficulty;  // (made) its place in the list
  int32_t nnotes, nanchors, nextensions, nshapes, narpeggios;
  rc_chart_note *notes;
  rc_chart_anchor *anchors;
  rc_chart_extension *extensions;
  rc_chart_shape *shapes, *arpeggios;
  int32_t naverages, nscored, nall;  // (made), these and their lists
  float *averages;                   // notes in each phrase
  int32_t *scored, *all;             // notes in each iteration: those not ignored, and all
  uint8_t later[32];
} rc_chart_level;
_Static_assert(sizeof(rc_chart_level) == 136, "the mods have this size built in");

typedef struct rc_chart_beat {
  float time;
  int16_t bar, beat;   // beat 0 is the bar's first
  int32_t iteration;   // (made)
  uint32_t mask;       // 1 a bar's first beat, 2 an even bar
  uint8_t later[16];
} rc_chart_beat;
_Static_assert(sizeof(rc_chart_beat) == 32, "the mods have this size built in");

typedef struct rc_chart_phrase {
  uint8_t solo, disparity, ignore, raw;
  int32_t max_difficulty;  // its highest level
  int32_t iterations;      // (made)
  char name[36];           // 32 are kept
  uint8_t later[16];
} rc_chart_phrase;
_Static_assert(sizeof(rc_chart_phrase) == 64, "the mods have this size built in");

typedef struct rc_chart_iteration {  // a phrase, one time it is played
  int32_t phrase;
  float start, end;
  int32_t difficulty[3];  // easy, medium and hard; no more than the phrase's max_difficulty (made)
  uint8_t later[8];
} rc_chart_iteration;
_Static_assert(sizeof(rc_chart_iteration) == 32, "the mods have this size built in");

typedef struct rc_chart_section {
  char name[36];           // 32 are kept: "chorus", "riff"
  int32_t number;
  float start, end;
  int32_t first_iteration, last_iteration;  // (made)
  uint8_t strings[36];     // by level, the strings in use, a bit each; what the notes need is added
  uint8_t later[36];
} rc_chart_section;
_Static_assert(sizeof(rc_chart_section) == 128, "the mods have this size built in");

typedef struct rc_chart_chord {  // a chord template: every time the chord is played shares it
  uint32_t mask;                 // 1 an arpeggio
  int8_t frets[RC_CHART_STRINGS], fingers[RC_CHART_STRINGS];  // -1 none. 6 and 7 can be read, not changed
  int32_t midi[6];               // the note each string sounds, -1 none: what the game listens for
  char name[36];                 // 32 are kept
  uint8_t later[48];
} rc_chart_chord;
_Static_assert(sizeof(rc_chart_chord) == 128, "the mods have this size built in");

typedef struct rc_chart_chord_notes {  // the techniques of a chord's strings. 6 and 7 must stay as they are
  uint32_t mask[RC_CHART_STRINGS];
  int8_t slide_to[RC_CHART_STRINGS], slide_unpitched_to[RC_CHART_STRINGS];
  int16_t vibrato[RC_CHART_STRINGS];
  int32_t nbends[RC_CHART_STRINGS];
  rc_chart_bend bends[RC_CHART_STRINGS][RC_CHART_BENDS];
  uint8_t later[160];
} rc_chart_chord_notes;
_Static_assert(sizeof(rc_chart_chord_notes) == 3328, "the mods have this size built in");

typedef struct rc_chart_event {  // an event ("B0", "e1") or an action
  float time;
  char name[260];                // 256 are kept
  uint8_t later[24];
} rc_chart_event;
_Static_assert(sizeof(rc_chart_event) == 288, "the mods have this size built in");

typedef struct rc_chart_mark {  // a tone change (id 0 to 3), or the DNA's (0 none, 1 solo, 2 riff, 3 chord)
  float time;
  int32_t id;
  uint8_t later[8];
} rc_chart_mark;
_Static_assert(sizeof(rc_chart_mark) == 16, "the mods have this size built in");

typedef struct rc_chart_lyric {
  float time, length;
  int32_t note;
  char text[52];  // 48 are kept
} rc_chart_lyric;
_Static_assert(sizeof(rc_chart_lyric) == 64, "the mods have this size built in");

typedef struct rc_chart_phrase_extra {
  int32_t phrase, difficulty, raw0;
  uint8_t level_jump, raw2;
  int16_t redundant;
  uint8_t later[16];
} rc_chart_phrase_extra;
_Static_assert(sizeof(rc_chart_phrase_extra) == 32, "the mods have this size built in");

typedef struct rc_chart_linked {  // phrases whose difficulty goes up together
  int32_t level_break, nphrases;
  int32_t *phrases;
  uint8_t later[16];
} rc_chart_linked;
_Static_assert(sizeof(rc_chart_linked) == 32, "the mods have this size built in");

typedef struct rc_chart {
  uint32_t size;        // of this struct in the app: a later one has more at its end
  int32_t strings;      // entries of `tuning`; can't be changed
  const char *name;     // the arrangement's file ("cherubrock_lead"), "" when it isn't known; can't be changed
  int32_t nlevels, nbeats, nphrases, niterations, nsections, nchords, nchord_notes, ntones, nevents, nactions, ndna,
      nlyrics, nphrase_extras, nlinked;
  rc_chart_level *levels;  // none: the lyrics' chart
  rc_chart_beat *beats;
  rc_chart_phrase *phrases;
  rc_chart_iteration *iterations;
  rc_chart_section *sections;
  rc_chart_chord *chords;
  rc_chart_chord_notes *chord_notes;
  rc_chart_mark *tones;
  rc_chart_event *events, *actions;
  rc_chart_mark *dna;
  rc_chart_lyric *lyrics;
  rc_chart_phrase_extra *phrase_extras;
  rc_chart_linked *linked;
  double max_score;               // 100000
  double max_notes, max_scored;   // (made) notes at full difficulty: all, and those not ignored
  double points_per_note;         // (made)
  float first_beat_length, start_time;  // (made) when the beats change
  float song_length;              // (made) when the iterations change
  float first_note[2];            // (made) seconds
  int32_t max_difficulty;         // (made)
  int16_t part;
  int16_t tuning[16];             // semitones from standard, by string
  int8_t capo;                    // its fret, -1 none
  char converted[36];             // when the chart was made; 32 are kept
  char id[36];                    // the arrangement's PersistentID as text, "" when it isn't known; can't be changed
  uint8_t later[228];
} rc_chart;
_Static_assert(sizeof(rc_chart) == 576, "the mods have this size built in");

// --- while the game loads a chart, and after ------------------------------------------------------------------------
typedef int (*rc_chart_fn)(rc_chart *c, void *user);  // 1 when it changed something, else 0
// Adds an edit, in a mod's constructor. A song with a chart that one changed is an altered one (rc_play.h). Lower orders run first. 0, or -1 with a log line
int rc_chart_on_load(rc_chart_fn fn, void *user, int order);
// Has charts kept to be read with rc_chart_of, in a mod's constructor. 0, or -1 with a log line
int rc_chart_keep(void);
// The chart a player (from 0) plays, as it was loaded, edits and all; NULL without one. On the game's thread: it holds
// until the event or hook returns
const rc_chart *rc_chart_of(int player);

// Whether a level's note is of the whole chart: its phrase has no higher level
static inline int rc_chart_in_full(const rc_chart *c, int level, const rc_chart_note *n) {
  return n->phrase >= 0 && n->phrase < c->nphrases && c->phrases[n->phrase].max_difficulty == level;
}

// --- in an edit -----------------------------------------------------------------------------------------------------
// Room for a record at `at` of a list (from 0; -1 at its end), all 0: a pointer to it, or NULL.
//   rc_chart_mark *t = RC_CHART_ADD(c, c, tones, -1);          the chart's own
//   rc_chart_anchor *a = RC_CHART_ADD(c, level, anchors, 0);   a level's
#define RC_CHART_ADD(c, of, list, at) \
  ((__typeof__((of)->list))rc_chart_insert((c), &(of)->list, &(of)->n##list, sizeof *(of)->list, (at)))
#define RC_CHART_REMOVE(of, list, at) rc_chart_remove(&(of)->list, &(of)->n##list, sizeof *(of)->list, (at))
void *rc_chart_insert(rc_chart *c, void *list, int32_t *count, size_t each, int at);
int rc_chart_remove(void *list, int32_t *count, size_t each, int at);  // 0, or -1 (no such record)

// A single note with nothing special to it, to fill in and add
void rc_chart_note_init(rc_chart_note *n, float time, int string, int fret);
// Adds a copy of `n`, in its place by time: where, or -1
int rc_chart_note_add(rc_chart *c, rc_chart_level *l, const rc_chart_note *n);
int rc_chart_note_remove(rc_chart_level *l, int at);
// Gives a note a bend of n points (0: none), copied; 0, or -1
int rc_chart_note_bend(rc_chart *c, rc_chart_note *note, const rc_chart_bend *bends, int n);
// Makes a chord its lowest note, with that string's techniques: 1, or 0 when it is none
int rc_chart_lowest(rc_chart *c, rc_chart_note *n);

// The whole chart at once: how much changed (0 nothing), or -1 when it can't be done to this chart
int rc_chart_drop_chords(rc_chart *c);           // every chord its lowest note
int rc_chart_keep_level(rc_chart *c, int level); // that level alone (a phrase with fewer: its highest), or RC_CHART_FULL
// Moves frets by semitones; what would leave the neck goes an octave the other way. Not for more than six strings
int rc_chart_transpose(rc_chart *c, int semitones);
int rc_chart_mirror(rc_chart *c);                // the thickest string becomes the thinnest. Not for more than six strings
int rc_chart_shift(rc_chart *c, float seconds);  // everything later (or earlier)
int rc_chart_cut(rc_chart *c, float from, float to);  // only the notes and lyrics from `from` up to `to`; the song stays as long

#endif
