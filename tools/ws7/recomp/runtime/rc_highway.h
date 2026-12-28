// The note highway, for a mod: how fast it goes, how long it is, and where everything on it is drawn. Notes on their own
// are in rc_notes.h, the level they are played at in rc_play.h.
//
//   static void wave(rc_spot *s, void *user) { s->pos[2] += 6 * sinf(s->time * 3 + s->at * 9) * s->at; }
//   __attribute__((constructor)) static void init(void) { rc_highway_on_spot(wave, NULL); }
//
// Everything here comes on the game's thread. A function is asked again and again, each time from what the game has, and
// changes that: so what a mod did is gone when it stops doing it, and two mods' changes add up, in the order they asked.
// It must not wait, and one that runs for every note (rc_highway_on_spot) should be short. Ask in the constructor.
#ifndef RC_HIGHWAY_H
#define RC_HIGHWAY_H

#include <stdint.h>

// One player's highway, once a frame
typedef struct rc_highway {
  uint32_t size;    // of this struct in the app: a later one has more at its end
  int32_t player;   // from 0
  float time;       // where the player is in the song, in seconds; -1 before it starts
  float seconds;    // change it: the seconds of the song to be seen. Half of it is twice as fast, and notes come half as early
  float length;     // change it: how far away the far end is, 1 as the game has it. It doesn't change when notes come
  uint32_t hide;    // change it: RC_HIDE_ bits, what isn't there
} rc_highway;
enum {
  RC_HIDE_BEATS = 1,       // the lines of the beats, with the frets' numbers on them: none is made while it is set
  RC_HIDE_LANE_LIGHT = 2,  // the light under the hand's place: it doesn't move while it is set, and set from the start it isn't there
  // Of the player's guitar. Each comes back when it is no longer set
  RC_HIDE_STRINGS = 4,
  RC_HIDE_PEGS = 8,
  RC_HIDE_HEADSTOCK = 16,
  RC_HIDE_FRETS = 32,        // the bars between the frets
  RC_HIDE_INLAYS = 64,
  RC_HIDE_NECK = 128,        // the wood under the strings
  // Of the notes, each from the next one on
  RC_HIDE_FRET_NUMBERS = 256,
  RC_HIDE_CHORD_NAMES = 512,
  RC_HIDE_CHORD_BOXES = 1024,
  RC_HIDE_FINGERS = 2048,    // the fingers of the chord to come, on the neck
  RC_HIDE_NEXT_NOTES = 4096, // the frets of the notes to come, lit on the neck
  RC_HIDE_HITS = 8192,       // what is seen of a note that was hit
};
typedef void (*rc_highway_fn)(rc_highway *h, void *user);
// 0, or -1 with a log line (not on this game, or no room: 32)
int rc_highway_on(rc_highway_fn fn, void *user);

// A place on a highway that something is about to be drawn at: a note's, an end of its tail, a beat's line
typedef struct rc_spot {
  uint32_t size;
  int32_t player;
  uint32_t note;    // whose (rc_notes.h: rc_live.id), 0 when it isn't known
  int32_t fret;     // the lane it is in
  float time;       // the song's, now
  float at;         // how far away: 0 at the strings, 1 at the far end
  float pos[3];     // change it: the place, in the game's world
} rc_spot;
typedef void (*rc_spot_fn)(rc_spot *s, void *user);
int rc_highway_on_spot(rc_spot_fn fn, void *user);

// The camera a player's highway is seen by, each frame, when the game has put it in its place. Change it: pos and turn
// in the game's world, and the zoom
typedef struct rc_camera {
  uint32_t size;
  int32_t player;
  float pos[3];
  float turn[9];    // rows of a turn whose columns are the way it looks, up and right
  float zoom;       // 1 as the game has it; 2 is twice as large
  // Where in the window the picture goes: left, top, right and bottom, 0, 0, 1, 1 as the game has it (its place in a split
  // screen is a part of that). 0.5, 0, 1, 1 is the right half. It isn't cut off there: the scene goes on beside it
  float area[4];
} rc_camera;
typedef void (*rc_camera_fn)(rc_camera *c, void *user);
int rc_highway_on_camera(rc_camera_fn fn, void *user);

// The colours of a player's strings, each from 0 to 1. Asked when a song's colours are first needed, when the game's own
// change, and after rc_highway_colours_changed: not each frame. What is made for a song (a string, a peg) may show a
// change only when it is made again. The colours of the notes are rc_notes.h's (rc_look: as_string, row)
enum {
  RC_COLOUR_STRING = 1,       // a string that is played
  RC_COLOUR_DIM = 2,          // one that isn't in this part of the song
  RC_COLOUR_GLOW = 3,
  RC_COLOUR_PEG = 4,          // the pegs at the tuner, the next two when it is in tune and out of it
  RC_COLOUR_PEG_IN = 7,
  RC_COLOUR_PEG_OUT = 8,
  RC_COLOUR_TEXT = 13,
  RC_COLOUR_BODY = 15,
  RC_COLOUR_BODY_ACCENT = 16,
  RC_COLOUR_KINDS = 28,       // the rest have no name yet
};
typedef struct rc_colours {
  uint32_t size;
  int32_t player;
  int32_t colour_blind;       // 1: these are the ones the game shows a player with its colour-blind mode on
  float rgb[RC_COLOUR_KINDS][8][3];  // change them: by the kind and the string, 0 to 5 (a seventh string's are its mod's)
} rc_colours;
typedef void (*rc_colours_fn)(rc_colours *c, void *user);
int rc_highway_on_colours(rc_colours_fn fn, void *user);
void rc_highway_colours_changed(void);  // ask again from the next frame on; on any thread

// Where a place in the game's world is in the window, as that player's highway is drawn: x from 0 at the left to 1, y from
// 0 at the top to 1. 0, or -1 when it is behind the camera or no highway is drawn. On any thread, so the overlay's
// drawing may ask. A mod that uses it asks rc_highway_follow in its constructor, if it has no rc_highway_on_camera
int rc_highway_project(int player, const float pos[3], float *x, float *y);
int rc_highway_follow(void);

// The place of a fret, 1 to 24, `at` along a player's highway, as the mods have it: 0 at the strings, 1 at the far end,
// midway between the fret's two wires. 0, or -1 for another fret (an open string has no place of its own), when that
// player isn't playing or nothing is on their highway yet. On the game's thread, in a mod that asked rc_highway_on,
// rc_highway_on_spot or rc_highway_follow in its constructor. Asked from a function of rc_highway_on_spot it is the
// place without what those functions make of it
int rc_highway_spot(int player, int fret, float at, float pos[3]);

#endif
