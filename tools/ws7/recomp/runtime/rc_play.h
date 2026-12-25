// How a song is played, for a mod: the difficulty level of its phrases, and whether what was played is kept.
//
//   static int easy(int player, int phrase, int level, int most, void *user) { return level / 2; }
//   __attribute__((constructor)) static void init(void) { rc_play_on_level(easy, NULL); }
#ifndef RC_PLAY_H
#define RC_PLAY_H

#include <stdint.h>

// The level the notes of a phrase are taken from, asked each frame for each phrase on the highway, on the game's thread.
// `phrase` counts the song's phrases in turn from 0, `level` is the game's choice or what the mod before made of it, and
// `most` the hardest there is. A phrase whose level changes while it can be seen has its notes changed at once.
typedef int (*rc_level_fn)(int player, int phrase, int level, int most, void *user);
int rc_play_on_level(rc_level_fn fn, void *user);  // 0, or -1 with a log line (not on this game, or no room: 32)

// An altered song: one that mods made easier, harder or other than the game's. What the player learned in it isn't kept.
// The calls that alter one say so on their own; a mod that does it in another way says it here, for this song.
void rc_play_alter(void);
int rc_play_altered(void);  // 1 when the song now is one

// The speed of the song that plays, in percent, 25 to 400, its sound at the same pitch. Until the song is over. 0, or -1.
// On the game's thread, while a song plays. A speed under 100 makes it an altered song. Riff Repeater sets the same
// speed: leave it alone there.
int rc_play_speed(float percent);
float rc_play_speed_now(void);  // what a mod asked for, 100 without one

// Plays the part between two times (seconds, at least one apart) over and over, until the song is over or this is
// called with 0, 0. It makes the song an altered one. rc_game_seek (rc_game.h) goes to a place once. 0, or -1.
int rc_play_loop(double from, double to);
// 0 when this game can do both. A mod that uses them asks in its constructor
int rc_play_can_time(void);

#endif
