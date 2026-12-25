// The notes on their way to the player, for a mod: each one as it appears, while it is there, and when it is judged.
//
//   static int no_misses(const rc_live *n, int hit, void *user) { return 1; }                  // every note is a hit
//   static void late(const rc_live *n, rc_look *l, void *user) { l->hide = n->at > 0.3f; }     // seen only when near
//   __attribute__((constructor)) static void init(void) {
//     rc_note_on_judge(no_misses, NULL);
//     rc_note_on_look(late, NULL);
//   }
//
// Everything here comes on the game's thread, for every player. Each function gets what the mod before it made of the
// note, in the order they asked. It must not wait. Ask in the constructor. What changes how a song is played (leaving
// notes out, changing or judging them) makes it an altered song, which isn't saved (rc_play.h).
#ifndef RC_NOTES_H
#define RC_NOTES_H

#include <stdint.h>

#include "rc_game.h"

enum { RC_LIVE_NOTE = 0, RC_LIVE_CHORD = 1, RC_LIVE_BEAT = 2 };  // a beat is a line across the highway, not a note
typedef struct rc_live {
  uint32_t size;    // of this struct in the app: a later one has more at its end
  uint32_t id;      // this one's number: not used again for another
  int32_t player;   // from 0
  int32_t kind;     // RC_LIVE_
  int32_t phrase;   // which of the song's phrases in turn it is in, from 0; -1 for none
  float now;        // where the player is in the song, in seconds
  float at;         // how far away it is: 0 at the strings, 1 at the far end, less than 0 when it is past them
  rc_note note;     // of a beat only its time
  int32_t placed;   // 1 once it is drawn, and then where (of a chord its first note), in the game's world:
  float pos[3];     // rc_highway_project says where that is in the window
  uint8_t later[20];
} rc_live;
_Static_assert(sizeof(rc_live) == 192, "the mods have this size built in");

// As one is about to appear: what to do with it. Its at is where it appears, and the id is 0 until it is there
enum {
  RC_NOTE_KEEP = 0,
  RC_NOTE_LEAVE_OUT = 1,  // it isn't there and isn't judged, but the song's count of notes has it still
  RC_NOTE_CHANGED = 2,    // n->note was changed: the string, fret, sustain or mask of a note, the sustain or mask of a chord
};
typedef int (*rc_spawn_fn)(rc_live *n, void *user);
int rc_note_on_spawn(rc_spawn_fn fn, void *user);  // 0, or -1 with a log line (not on this game, or no room: 32)

// Each frame it is there: how it is drawn. It is judged as ever
typedef struct rc_look {
  uint32_t size;
  int32_t hide;     // 1: not to be seen
  float move[3];    // added to its place, in the game's world
  int32_t as_string;  // its colour is this string's, 0 to 5; -1 its own
  float scale;      // times the size the game gives it
  float alpha;      // 0 can't be seen, 1 as the game has it
  // The game paints notes from a picture with a row for each colour. Which one, as a place down it from 0 to 1; -1: its
  // string's. A mod that replaces the picture (rs_render.h) has rows of its own there: any note can have any colour
  float row;
} rc_look;
typedef void (*rc_look_fn)(const rc_live *n, rc_look *look, void *user);
int rc_note_on_look(rc_look_fn fn, void *user);

// Each frame while it can be hit: 1 when the player plays it now. `hit` is what the game heard, or the mod before said
typedef int (*rc_judge_fn)(const rc_live *n, int hit, void *user);
int rc_note_on_judge(rc_judge_fn fn, void *user);

// As one appears: when it can be hit. Change either: the seconds before its time, and after it (a tail's end)
typedef struct rc_window {
  uint32_t size;
  float early, late;
} rc_window;
typedef void (*rc_window_fn)(const rc_live *n, rc_window *w, void *user);
int rc_note_on_window(rc_window_fn fn, void *user);

// The notes there are now, at most max of them: how many. On the game's thread, in a mod that asked one of the calls
// above, rc_highway_on or rc_highway_follow in its constructor
int rc_notes_live(int player, rc_live *out, int max);

#endif
