// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h): what players.c has for the other built-in fixes.
#ifndef RS_PLAYERS_H
#define RS_PLAYERS_H
#include <stdint.h>

#define RS_PLAYERS_GAME 2  // the game's own players, 0 and 1
#define RS_PLAYERS_MORE 2  // players 2 and 3 here, "Player 3" and "Player 4" to a person

// The inputs of players 3 and 4 (RS_MODS_PLAYER3_INPUT, RS_MODS_PLAYER4_INPUT: each the name of an input as the game
// lists it, "<device> channel <n>" for a device with several, and with "mic:" in front of it a microphone): the hooks that give each a slot, a note detector and
// its sound. Called by rs_mods_start once the switches are read; does nothing with RS_MODS_PLAYERS=2.
void rs_players_start(void);

// The guitar input's id of a player counted from 0: 6 and 8 for players 2 and 3; -1 for the game's own two (whose
// are 0 and 2) and anyone else
int rs_players_input(int player);

// Whether the game finds a note detector for that input now: it has a slot
int rs_players_hears(int player);

// How many players the switch asks for beyond the game's two: 0, 1 or 2
int rs_players_more(void);

// The name of the saved profile read into a player's, counted from 0 (RS_MODS_PLAYER3_PROFILE,
// RS_MODS_PLAYER4_PROFILE); null for the game's own two, and until one is read
const char *rs_players_profile(int player);

// The saved profiles' names, in the game's order, up to `max` of them: how many, or -1 when the list can't be read
#define RS_PLAYERS_NAME 256  // a profile's name, at most
int rs_players_saved(char (*names)[RS_PLAYERS_NAME], int max);

// A saved profile chosen for a player of ours, counted from 0: read into the player's as the one of the switch
// is, over what the player had (the one it had is written first, if it changed). 1 when it was read. A null name:
// the player has none again.
int rs_players_choose(int player, const char *name);
// The profiles of players 3 and 4 that changed since they were read or last written, written back to their files by
// the game's code (players.c); `when` is for the log. The game's saves of its two call it, and a choice of another
// profile.
void rs_players_profiles_write(const char *when);

// How many play: the game's two, and each player of ours that has a profile, as far as they follow one another
// (a fourth with a profile and a third with none are two players). The switch is the most there can be.
int rs_players_playing(void);

// The names of the inputs the game has, in its order, into `names` (at most `max`): how many, -1 when they can't
// be listed. The input a player of ours has asked for (null: none). And that player given the input of a name
// in place of theirs, as a microphone with `mic`, or none for a null: 1 when they then have it, 0 when it is another player's or not there,
// which leaves the player with none.
int rs_players_inputs(char (*names)[RS_PLAYERS_NAME], int max);
// The name of the device of an input named as those are (into `out`, of RS_PLAYERS_NAME): itself, unless two have
// the device's name and it has its number after it ("<name> 2"). The name, for one that isn't there.
const char *rs_players_input_device(const char *name, char *out);
const char *rs_players_input_name(int player);
int rs_players_set_input(int player, const char *name, int mic);
// The slot is about to be Player 2's, whose profile names its input: a player of ours who has it lets go of it. 1 when
// one did. And whether the input a player of ours has asked for is there and another player's.
int rs_players_give_up(int slot);
int rs_players_input_taken(int player);

// A player of ours who is out (no profile) keeps no input from the others. Their page of the options is shown: they
// have the input they chose, for its meter, where nobody else has it. And it has gone: they let go of it.
void rs_players_inputs_shown(void);
void rs_players_inputs_out(void);
// Whether the input of a name can be a microphone (it is there, and no Real Tone Cable). And whether a player, any of
// them counted from 0, plays on a microphone: one of the game's by the profile's mode, one of ours by their input's
#define RS_PLAYERS_MIC "mic:"  // in front of an input's name, in the switch and in what is kept: as a microphone
int rs_players_can_mic(const char *name);
int rs_players_is_cable(const char *name);
int rs_players_is_mic(int player);
// A player of the game's (0 or 1) given the slot of the input of that name in place of the one their guitar had,
// or with a null none, for the game to find one by the profile's mode: 1 when done, 0 with nothing changed when
// the input is another player's or not there.
int rs_players_game_input(int player, const char *name);
// The input a player of the game's has, by the name it is listed under, into `name` (RS_PLAYERS_NAME bytes): 0 with
// none. Whether the input of a name is another player's. And whether a Real Tone Cable is left for the player: one no
// other has, or none is there at all, when the mode can be chosen as ever.
int rs_players_game_has(int player, char *name);
int rs_players_game_taken(int player, const char *name);
int rs_players_cable_free(int player);

// The Multiplayer options' page for players 3 and 4 (players_menu.c). Called by rs_players_start; does nothing
// with RS_MODS_PLAYERS=2.
void rs_players_menu_start(void);
// Whether Player 2 keeps an input mode the Multiplayer screens would make Real Tone Cable: with INPUT on the options,
// whatever that row can say. The Mac's hook asks it, and Learn & Play's input_p2_force_cable (win32_overrides.c)
int rs_players_keeps_mode(uint8_t mode);
// Each frame: the page's meters stop listening once it has gone
void rs_players_menu_frame(void);

// Player 2's profile by the game's own sign-in (players_signin.c), for the options' page: 1 when the names it needs
// are there; a saved profile, by its name, begun to be signed in on that page, 1 when it was; each frame of the page
// after that, 0 until it is done (1, the profile loaded) or has failed (-1, nobody signed in); the profile's name
// meanwhile, else null; and the page gone, with what was begun left to the game
int rs_players_sign_in_start(void);
int rs_players_sign_in(const char *name);
int rs_players_sign_in_frame(void);
const char *rs_players_signing_in(void);
void rs_players_sign_in_forget(void);

// Their volumes on the mixer (players_mixer.c). Called by rs_mods_start after rs_players_start; does nothing with
// RS_MODS_PLAYERS=2.
void rs_players_mixer_start(void);

// What they chose, kept from one run to the next in a file of our own (players_saved.c). With RS_MODS_PLAYERS=2
// none of these does anything. `start` reads the file, and after it a player's last profile and input have their
// names (null: none; a microphone's as the switch has it), for where no switch names one. `chose`: the menus gave a player an input or a profile, or none,
// to be kept; `moved`: a row of the options page is about to change a player's option; `options`: a profile was read
// into a player's, which gets what was kept over it; `frame`: twice a second, to write what is new. A volume goes by
// its profile's name and key; with none kept *volume stays. A song's statistics (players_results.c) go by the profile's
// name and the arrangement's identity as text: `song` is 1 with those kept in v, 0 with none and v as it was.
#define RS_PLAYERS_STATS 6  // the statistics of a song that are kept, the game's numbers 0 to 5
void rs_players_saved_start(void);
const char *rs_players_saved_profile(int player);
const char *rs_players_saved_input(int player);
void rs_players_saved_chose_input(int player);
void rs_players_saved_chose_profile(int player);
void rs_players_saved_moved(int player);
void rs_players_saved_options(int player);
void rs_players_saved_frame(void);
void rs_players_saved_volume(const char *profile, const char *key, float *volume);
void rs_players_saved_set_volume(const char *profile, const char *key, float volume);
int rs_players_saved_song(const char *profile, const char *id, double v[RS_PLAYERS_STATS]);
void rs_players_saved_set_song(const char *profile, const char *id, const double v[RS_PLAYERS_STATS]);
// The profile was written (players.c): what is kept here by it of the options and volumes is in it now, and goes
void rs_players_saved_written(const char *profile);

#endif
