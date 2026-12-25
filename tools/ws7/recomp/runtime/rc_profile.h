// The saved profiles, which one each player is on, and the options in a player's, for a mod to read and to change.
//
//   double v;
//   if (!rc_profile_number(0, "GuitarVolume", &v) && v < 50) rc_profile_set_number(0, "GuitarVolume", 50);
//
// The keys are the game's own names in the "Options" of a profile. What is kept, and when:
//   - a value that is set is in the player's profile in memory at once, by the game's own setters, and the game's screens
//     and sound hear of it as when a row of its options is moved;
//   - it is in the profile's file when the game next saves that profile. The app never writes the file for a mod, and
//     doesn't ask the game to: a run that ends before that leaves the old value;
//   - it is the player's own profile: the value is there without the mod too, also in the original game with that profile.
// So a mod that wants something for one song puts the old value back after it, and has its own settings in rc_settings.h.
//
// Players count from 0. Players 2 and 3 are answered for while the app has them: not with that feature off, nor when a mod
// does it (rc_feature.h). All of this is for the game's thread (an event, or a hook), and a mod calls rc_player_follow
// (rc_player.h) in its constructor, or the app doesn't know which thread that is.
#ifndef RC_PROFILE_H
#define RC_PROFILE_H

#include <stddef.h>

#define RC_PROFILE_NAME 256  // a profile's name, at most

// The names of the saved profiles, in the game's order, up to `max`: how many, or -1. It reads the list from the disk: not
// for every frame
int rc_profiles(char (*names)[RC_PROFILE_NAME], int max);
int rc_profile_of(int player, char *name, size_t room);  // the player's profile: 0, or -1 for none

// An option of the player's profile: 0, or -1 when they have none, or it has nothing of that name and kind.
// A number is a float in the game. A text longer than `room` is cut
int rc_profile_number(int player, const char *key, double *out);
int rc_profile_text(int player, const char *key, char *out, size_t room);
int rc_profile_bool(int player, const char *key, int *out);

// Sets one the profile has already, of the same kind: 0, or -1 with a log line. A new key is refused, as it would stay in
// the player's profile for good. An input is chosen with rc_input_choose (rc_input.h), not here: the three keys that say
// which are refused
int rc_profile_set_number(int player, const char *key, double value);
int rc_profile_set_text(int player, const char *key, const char *value);
int rc_profile_set_bool(int player, const char *key, int value);

#endif
