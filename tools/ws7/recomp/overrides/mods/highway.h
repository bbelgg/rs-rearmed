// The highway's owner (highway.c), for the other built-in files
#ifndef RS_HIGHWAY_H
#define RS_HIGHWAY_H

#include <stdint.h>

int rs_highway_follow(void);            // from now on each player's song game is known: 0, or -1. In a constructor
const char *rs_player_song(int player); // the chart (the game's object) the player plays, NULL for none
const char *rs_player_game(int player); // their song game (song_part_*)
// Which of the song's phrases in turn `time` is in, -1 none, with the level the game has the player at and the hardest there is
int rs_player_phrase(int player, float time, int32_t *level, int32_t *most);
uint32_t rs_highway_frame(void);        // a number that is another in each frame
int rs_highway_on_thread(void);         // 1 on the game's thread
int rs_highway_view(void);              // highway_view.c: the cameras are known from now on
int rs_highway_of_camera(uint64_t camera);  // highway_view.c: whose highway that camera (a guest pointer) sees, -1 none's
void rs_highway_view_over(int player);
int rs_highway_parts_start(void);       // highway_parts.c: what a player's guitar is made of is known from now on
void rs_highway_parts(int player, uint32_t hide);  // RC_HIDE_ bits: those are off, the others on. On the game's thread
uint32_t rs_highway_hides(int player);  // RC_HIDE_ bits of the player's highway now
int rs_highway_whose(const char *game); // the player of a song game, -1 none
int rs_highway_whose_note(const char *note);  // and of a live note
void rs_play_changed(void);             // the song's level tables are kept from the profile while it is altered
int rs_chart_changed(const char *song); // chart_edit.c: a mod changed that song's chart as it was loaded
// The chart's own note, for the copy a mod's change of one made (rc_notes.h: RC_NOTE_CHANGED); any other as it is
const char *rs_note_original(const char *note);

#endif
