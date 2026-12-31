// Who is playing, and what, for a mod: each player's instrument, input and arrangement, and how they do in the song.
//
//   static void on_players(const rc_game_event *e, void *user) {
//     rc_player p = {.size = sizeof p};
//     if (!rc_player_get(e->player, &p) && p.playing) fprintf(stderr, "[my mod] player %d has %d strings\n", p.player + 1, p.strings);
//   }
//   __attribute__((constructor)) static void init(void) { rc_game_on(RC_GAME_PLAYERS, on_players, NULL); }
//
// A player's highway is in rc_highway.h, their notes in rc_notes.h, their chart in rc_chart.h.
#ifndef RC_PLAYER_H
#define RC_PLAYER_H

#include <stdint.h>

#include "rc_game.h"

#define RC_PLAYERS 4  // the most there can be
enum { RC_INPUT_CABLE = 0, RC_INPUT_MICROPHONE = 1, RC_INPUT_NONE = 2, RC_INPUT_DIRECT = 3 };  // Real Tone Cable, Direct Connect

typedef struct rc_player {
  uint32_t size;         // set by the caller to sizeof(rc_player); what the app knows of it is filled in
  int32_t player;        // from 0
  int32_t playing;       // 1 while they have a highway in a song
  int32_t instrument;    // 1 a guitar, 2 a bass; 0 not known
  int32_t input;         // RC_INPUT_; -1 not known
  // of the song they play, and 0 without one:
  int32_t strings;       // as many as the chart's tuning has: 6, for a bass too
  int32_t capo;          // its fret, 0 none
  int32_t phrase, level; // the song's phrase now, from 0 as rc_play_on_level counts them, and the level the game has them at
  int32_t most;          // the hardest level of that phrase
  int32_t hits, misses;  // so far, counted from when the song started: what the game leaves out of its counts isn't in them
  int32_t streak, best;  // hits in a row, now and at most
  int16_t tuning[RC_NOTE_STRINGS];  // semitones from standard, by string
  float time;            // where they are in the song, in seconds
} rc_player;

// 0, or -1 (no such player, or not on this game). On the game's thread (an event, or a hook). A mod asks for
// RC_GAME_PLAYERS or rc_player_follow in its constructor, or nothing is known of a song
int rc_player_get(int player, rc_player *out);
int rc_player_follow(void);
int rc_players_playing(void);  // how many have a highway now
// The single note the game hears a player play now, in a song or not: a MIDI number, 0 when it hears none, -1 when that
// isn't known. As the tuner hears it, so a chord is any of its notes, or none. On the game's thread; each frame for all of them
int rc_player_heard(int player);

#endif
