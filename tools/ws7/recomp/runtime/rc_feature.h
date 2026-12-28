// The app's own features, for a mod that does what one of them does: the mod says so, and the app's doesn't start.
//
//   __attribute__((constructor)) static void init(void) { if (!rc_feature_replace("players")) start_mine(); }
//
// The features, by name:
//   players          a third and a fourth player (tools/mods/players is that feature as a mod)
//   intro            the intro screens are skipped
//   arrangements     a song's page scrolls through more than five arrangements
//   guitarcade_skip  Skip Tuner in the Guitarcade
//   menu_retry       a menu movie the game was too early for is asked for again
#ifndef RC_FEATURE_H
#define RC_FEATURE_H

// In a mod's constructor. 0: the app leaves it to this mod. -1 with a log line: no such feature, or another mod has it.
// Also 0 when the player has the feature off, which the mod then has to go by: rc_feature_on. The files the installer
// made for a feature are the game's while it is on, whoever does it
int rc_feature_replace(const char *name);
int rc_feature_on(const char *name);  // 1 while the player's settings have it on, whoever does it; 0 off, -1 none of that name


// A mod in the place of "players" answers for the app what other mods ask of it by name, at any time:
// "rs_players_colour_for" and "rs_players_guitar_for", each the player from 0 whose string colour the game reads, or whose
// guitar it makes, as one of its own two, else -1. 0, or -1 (no such question)
int rc_feature_answer(const char *question, int (*fn)(void));

#endif
