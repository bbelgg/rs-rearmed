// Learn & Play's sound on Linux (lp_audio.c): its audio layer's host (win-x86/shims/audio/wa_host.h) on the Linux
// edition's sound, the Darwin layer's Core Audio and its backends (linux/darwin/dw_audio.c, linux/src/rsl_audio.h).
#ifndef LP_AUDIO_H
#define LP_AUDIO_H

// The sound started, once, before the game's image runs (after the network guard's filter, as the Mac game's
// program does it): the guitar input's settings file (RS_AUDIO_INPUT_FILE, default the rs-rearmed home's
// guitar-input.ini, the one both editions read), exclusive mode read from Learn & Play's own Rocksmith.ini
// (USER_DIR/game/Rocksmith.ini, the game's writes, else GAME_DIR's), the sound system chosen (rsl_audio_choose; none
// with RS_AUDIO=silent: the game's sound on a clock, and dropped), then lp_audio_use.
void lp_audio_init(const char *user_dir, const char *game_dir);
// What follows from the sound system chosen: the output's buffer kept within the game's rings, and the watch of the
// inputs (a capture whose device went and came back started again). A test that sets a backend of its own
// (dw_audio_set_backend) calls it after.
void lp_audio_use(void);
// For the notes (rs_notes_sound_early, overrides/mods/note_timing.h): the seconds a piece of the game's sound leaves
// sooner after its mixing than the Mac game's would on this sound system, with the same settings and REFILLS pieces kept
// ready; NAN while no sound plays.
double lp_audio_notes_early(unsigned refills);

// Whether a piece of the game's sound is kept ready for now though RS_AUDIO_LAST_MOMENT=1 (a computer too busy for it).
int lp_audio_keeps_one(void);

#endif
