// Note timing: where a song's highway is drawn against its sound, one source for both games.
//
// The highway goes by the place in the song the sound engine is mixing (GetSourcePlayPosition), not by what is heard:
// that comes later, by the time a piece waits between its mixing and its playing. The game has one correction of its
// own, in the profile: Display Lag Correction (Visual Settings: 0 to 300 ms, 50 in a new profile). Each frame
// it adds that, and up to 80 ms less for a song slowed down, to the song's time for everything it draws on the highway,
// and for nothing else: what a player's notes are judged by is the time itself. What is here goes into the same sum, and
// into the lyrics' time, so it moves what is drawn alone.
//
//   RS_NOTE_TIMING=N       N milliseconds (-300 to 300) on top of the game's own correction: above 0 the notes come
//                          sooner against the music, for a slow screen; below 0 later, for speakers a little slow,
//                          which the game's own can't do. 0, the default: nothing.
#ifndef RS_NOTE_TIMING_H
#define RS_NOTE_TIMING_H

#include <stdint.h>

#define RS_NOTE_TIMING_MOST 300  // ms either way

// A method of the game's to put in a vtable of its own, set by a program whose game is 32-bit (win32_overrides.c): it
// calls OWN, the game's, on its object and then AFTER on the same. 0 when there is none to be had.
extern uint32_t (*rs_note_timing_method)(uint32_t own, void (*after)(uint64_t object));

int rs_note_timing_value(const char *text);  // RS_NOTE_TIMING's milliseconds: a whole number, kept in its range; else 0

// Adds the hooks, before the game runs, where there is something to do: 1 when it did.
int rs_note_timing_start(void);

#endif
