// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h): what players.c has for the other built-in fixes.
#ifndef RS_PLAYERS_H
#define RS_PLAYERS_H

#define RS_PLAYERS_GAME 2  // the game's own players, 0 and 1
#define RS_PLAYERS_MORE 2  // players 2 and 3 here, "Player 3" and "Player 4" to a person

// The inputs of players 3 and 4 (RS_MODS_PLAYER3_INPUT, RS_MODS_PLAYER4_INPUT: each the name of an input as the game
// lists it, "<device> channel <n>" for a device with several): the hooks that give each a slot, a note detector and
// its sound. Called by rs_mods_start once the switches are read; does nothing with RS_MODS_PLAYERS unset.
void rs_players_start(void);

// The guitar input's id of a player counted from 0: 6 and 8 for players 2 and 3; -1 for the game's own two (whose
// are 0 and 2) and anyone else
int rs_players_input(int player);

// How many players the switch asks for beyond the game's two: 0, 1 or 2
int rs_players_more(void);

// The name of the saved profile read into a player's, counted from 0 (RS_MODS_PLAYER3_PROFILE,
// RS_MODS_PLAYER4_PROFILE); null for the game's own two, and until one is read
const char *rs_players_profile(int player);

// The Multiplayer options' page for players 3 and 4 (players_menu.c). Called by rs_players_start; does nothing
// with RS_MODS_PLAYERS unset.
void rs_players_menu_start(void);

#endif
