// The guitar inputs there are, and which player plays on which, for a mod to read and to change.
//
//   static void on_song(const rc_game_event *e, void *user) {
//     rc_input in = {.size = sizeof in};
//     if (!rc_input_of(1, &in)) fprintf(stderr, "[my mod] player 2 plays on %s\n", in.name);
//   }
//   __attribute__((constructor)) static void init(void) { rc_game_on(RC_GAME_SONG_START, on_song, NULL); rc_player_follow(); }
//
// Players count from 0. Players 2 and 3 are answered for while the app has them: not with that feature off, nor when a mod
// does it (rc_feature.h). All of this is for the game's thread (an event, or a hook), and a mod calls rc_player_follow in
// its constructor, or the app doesn't know which thread that is.
#ifndef RC_INPUT_H
#define RC_INPUT_H

#include <stdint.h>

#include "rc_player.h"  // RC_INPUT_CABLE, RC_INPUT_MICROPHONE, RC_INPUT_NONE, RC_INPUT_DIRECT

typedef struct rc_input {
  uint32_t size;       // set by the caller to sizeof(rc_input); what the app knows of it is filled in
  int32_t cable;       // 1 a Real Tone Cable
  int32_t microphone;  // 1 when it can be a player's microphone input: any that isn't a Real Tone Cable
  int32_t player;      // whose guitar it is, -1 nobody's
  char name[256];      // the device's. Two of one name have a number after it: "Real Tone Cable 1", "Real Tone Cable 2"
} rc_input;

// The inputs the game has open, ten at the most, in its order: how many, or -1 (not on this game, or another thread).
// One that is plugged in or out changes the places: keep the name
int rc_inputs(void);
int rc_input_get(int at, rc_input *out);     // the one at a place, from 0: 0, or -1
// The input a player has: 0, or -1 for none. How they play on it is rc_player.input (rc_player.h)
int rc_input_of(int player, rc_input *out);

// Gives a player an input, as the row INPUT of the multiplayer options does. `how` is RC_INPUT_:
//   RC_INPUT_CABLE        a Real Tone Cable: `name`, or with NULL one that is free
//   RC_INPUT_DIRECT       the input of that name, straight in
//   RC_INPUT_MICROPHONE   the same, as a microphone
//   RC_INPUT_NONE         none: Disconnected. `name` is NULL
// 0, or -1 with a log line and nothing changed: there is no such input, another player has it, or a song is on (the sound
// can't be moved then). An options page that is open shows the new one when it is opened again.
// For players 0 and 1 it goes into their profile, which the game writes when it next saves it. For 2 and 3 the app keeps it.
int rc_input_choose(int player, const char *name, int how);

#endif
