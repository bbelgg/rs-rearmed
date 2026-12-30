// The guitar's delay in the sound engine: four numbers in the game's own sound settings that hold a player's guitar back,
// changed as the game loads them. One source for both games. Each has its own switch, off by default (a trial): the
// number is then the game's.
//
//   RS_AUDIO_GUITAR_START=1     the guitar starts 512 frames after its event, not 480 (10 ms). 480 is no whole number of
//                               the engine's blocks: the guitar starts inside one, and 96 frames of it (2 ms) wait in
//                               the engine for as long as it plays.
//   RS_AUDIO_GUITAR_LIMITERS=1  the guitar's two limiters, before its tone and after it, look 1 frame ahead, not 48
//                               (1 ms each). They still limit, but a peak is no longer seen coming.
//   RS_AUDIO_GUITAR_GATE=1      the noise gate opens in 0.1 ms, not 1: a note after silence is there 2 ms sooner.
//   RS_AUDIO_LAST_LIMITER=1     the last limiter, which the song goes through too, looks 1 frame ahead, not 48.
//
// A number is changed only where it is the one the game ships: another, a mod's or a changed sound file's, stays.
#ifndef RS_GUITAR_DELAY_H
#define RS_GUITAR_DELAY_H

#include <stdint.h>

#define RS_GUITAR_START_WAS 480u
#define RS_GUITAR_START 512u         // a whole number of blocks of 256, 128 and 64; the same event has the volume up from 528
#define RS_LIMITER_AHEAD 0.00003f    // s. One frame at 48 kHz. Under one (0.000021) the effect's own loop never ends
#define RS_GATE_ATTACK 0.0001f       // s

enum { RS_LIMITER_OTHER, RS_LIMITER_GUITAR, RS_LIMITER_LAST };
// Whose limiter it is, by its settings as a sound bank has them (threshold in dB, ratio, look-ahead in s): these three are
// theirs alone among the 20 limiters of the game's banks.
int rs_limiter_whose(const float settings[3]);
// The guitar's gate, by its settings (threshold, ratio, attack and release in s). The threshold is set in play.
int rs_gate_is_guitars(const float settings[4]);

// Adds the hooks, before the game runs, for the switches that are on: 1 when every one of them has its point.
int rs_guitar_delay_start(void);

#endif
