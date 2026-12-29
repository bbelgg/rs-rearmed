// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): what its parts have for each other.
// players_song.c the games that play their arrangements, players_view.c where each highway is on the screen,
// players_camera.c how close it is seen, players_colours.c the colours of its strings,
// players_skyline.c the bar of the song's phrases, players_text.c the lyrics and the game's notices,
// players_tones.c each one's tone and detection, players_guitars.c the guitar each highway is drawn on,
// players_scene.c the scene it is all in, players_tuner.c the tuner before it, players_results.c the results after it,
// players_nonstop.c the page between the songs of Nonstop Play, players_arrangement.c which arrangement they play,
// players_pause.c the small tuners of its pause menu, players_names.c who plays which highway, named in it.
#ifndef RS_PLAYERS_SONG_H
#define RS_PLAYERS_SONG_H

#include <stdint.h>
#include <string.h>

#define RS_PLAYERS_MAX 4
#define RS_PLAYERS_ID 64  // room for an arrangement's identity: 32 letters and digits

// Called by rs_players_start, once; each does nothing but its own hooks and says in the log when it can't
void rs_players_song_start(void);
int rs_players_view_start(void);   // 1 when the hooks are in
int rs_players_tones_start(void);  // the same
int rs_players_guitars_start(void);
int rs_players_scene_start(void);
void rs_players_tuner_start(void);
void rs_players_results_start(void);
void rs_players_nonstop_start(void);
void rs_players_pause_start(void);
void rs_players_names_start(void);

// Whether the scene of a song has what players 3 and 4 need (players_scene.c); and the path of the archive that is
// opened in place of PATH, 0 for any other file
int rs_players_scene(void);
int rs_players_scene_path(const char *path, char *copy, size_t n);

// The number the game knows a player's part of a song by (1 and 2 for its own two, so 3 and 4) and back;
// 0 and -1 for none of ours
int rs_players_game_id(int player);
int rs_players_of_game_id(int id);

// The arrangement picked for a player of ours on the song's page, by its identity (32 letters and digits), when that
// page is the one the second player's, SECOND, is on; null: they play the second player's
const char *rs_players_arrangement(int player, const char *second);

// Their choice of it (players_arrangement.c). The start, with SONG 0 when there are no songs for them, which takes
// their buttons off the page; and whether it is the song's page that asks for the arrangements now.
void rs_players_arrangement_start(int song);
int rs_players_song_page(void);
// The place of a player's arrangement among those of the page, -1 for none; and the one at a place made theirs, for
// this song and for the run: 1 when there is one
int rs_players_on_page(int player);
int rs_players_pick(int player, int at);
// What was chosen, of the N arrangements of a page: the place of a player's, -1 for none; the one at a place kept, in
// place of another of these. And a button's words, from Player 2's and the arrangement's name.
int rs_players_choice_on(int player, const char (*page)[RS_PLAYERS_ID], int n);
void rs_players_choice_keep(int player, const char (*page)[RS_PLAYERS_ID], int n, int at);
void rs_players_choice_label(char *out, size_t room, const char *second, int player, const char *name);

// How many play the song that is on, 0 when it is the game's own business (two players, or no song)
int rs_players_in_song(void);

// The results after a song (players_results.c): a song for several has begun, with so many, 2 for the game's own. And
// what a statistic of theirs becomes: HAD and V put together as the game does it, 0 the new one, 1 the greater,
// 2 the less, 3 added, 4 taken away. And what a song's statistics begin a run with, into v[RS_PLAYERS_STATS]: those kept
// from an earlier run (null: none), with the best and the count the saved profile has when that is more, as its owner
// has played since
void rs_players_results_song(int players);
double rs_players_stat(double had, double v, int mode);
void rs_players_stats_begin(double *v, const double *kept, double peak, double count);
// What is kept of the song a player of ours has just played: the best mastery of its arrangement and its accuracy,
// each a part of 1. 0 when the song gave none.
int rs_players_results_last(int player, double *mastery, double *accuracy);

// The page between the songs of Nonstop Play (players_nonstop.c): a song has begun, with so many, 2 for the game's
// own. A statistic as that page writes it, in hundredths: the whole ("91") and the rest (".1%"), 8 bytes each. And
// whose numbers the page has when it has been seen for T seconds, of N who played, each in turn.
void rs_players_nonstop_song(int players);
void rs_players_percent(double v, char whole[8], char rest[8]);
int rs_players_turn(double t, int n);

// An arrangement's identity as text, 32 letters and digits, from its bytes as a GUID's are in memory
void rs_players_id_text(const uint64_t id[2], char text[33]);

// The small tuners of a song's pause menu (players_pause.c): the name of the data and of the component of a player of
// ours, counted from 0, which the overlay's movie has a bar for; null for anyone else
const char *rs_players_pause_tuner(int player);

// Their names in it (players_names.c): how far, in the movie's 1280 by 720 down from the top, `player`'s icon and name
// go from where the game has the first or second player's, to the top right of their own part of the screen; 0 for
// anyone who doesn't play
int rs_players_name_move(int players, int player, float out[2]);

// How many players a split game's definition has parts for (its guest address)
int rs_players_of_def(uint64_t def);

// The picture: a song with `players` begins (3 or 4), or has ended (0)
void rs_players_view_song(int players);

// The tuner of that song's pause menu has the picture, which is the game's for two meanwhile, or has been left
void rs_players_view_tuner(int on);
int rs_players_view_at_tuner(void);  // 1 while it has
void rs_players_view_empty(int half);  // at the tuner, the half (0 upper, 1 lower) has nobody in it; -1: all have
// The glow of the strings of a player of ours is made again for the song, with their part at work, after a tuner
void rs_players_view_glow(int player);

// The bar of the song's phrases, one for them all (players_skyline.c): its hook, 1 when it is in
int rs_players_skyline_start(void);

// Where a highway goes: rectangles as the game has them, the left, right, top and bottom edges in parts of the
// screen, up from its bottom. `view` is what the player's whole picture fills, `cut` what is seen of it. (The
// game's own two players each have the whole screen for a picture and see the half of it the highway is in.)
typedef struct {
  float view[4], cut[4];
} rs_players_cell;
// Four players: a quarter each. Three: the lower half for the first, as the game gives it to its second player,
// and the upper quarters for the other two. 0, with nothing written, for any other number, whose places are the game's own.
int rs_players_layout(int players, int player, rs_players_cell *out);
// What a camera sees (left, right, top, bottom at distance 1) for its picture to be in the cell's view of a screen
// that is drawn whole, from what it sees for a picture of its own
void rs_players_see(const float own[4], const rs_players_cell *cell, float out[4]);

// The game's words over the highways (players_text.c): its hooks; and what becomes of a notice of a kind (the game's
// own numbers) for a player. Placed: `out` has its corner, in a screen of 1280 by 720 down from its top, and its
// size in percent.
enum { RS_PLAYERS_NOTICE_TITLE = 1, RS_PLAYERS_NOTICE_TONE = 7, RS_PLAYERS_NOTICE_DIFFICULTY = 23 };
enum { RS_PLAYERS_NOTICE_OWN, RS_PLAYERS_NOTICE_NONE, RS_PLAYERS_NOTICE_PLACED };  // the game's, not shown
typedef struct {
  float x, y, scale;
} rs_players_place_of;
int rs_players_notice(int players, int player, int kind, rs_players_place_of *out);
void rs_players_text_start(void);

// The view of a highway with another beside it (players_camera.c), unless the game's own is asked for
// (RS_MODS_PLAYERS_VIEW=normal). What the player's camera sees, `own`, is made the piece of the neck with the frets
// being played in its middle, and the camera is put in front of it; `own` stays for a cell of the whole width, and
// until the game has said which frets. Then its choice of a place on the neck, from the N spans of time known, the one
// that is played first, each with its frets; `p` is kept from one time to the next, all 0 before the first. A step
// of DT seconds towards a place. How much of the neck and of the height a piece has that holds HALF to either side
// of its place (0: the usual one). And where a fret is along the neck, from where the game has said those of `has`
// (a bit each) are: between two of them, or on from the nearest two; 0 when they don't say.
// Along the neck everything is counted in frets as wide as those by the nut, which the frets up the neck are not.
#define RS_PLAYERS_FRETS 32
typedef struct {
  float low, high;  // its lowest and its highest fret, along the neck
  float start;      // seconds of the song
} rs_players_span;
typedef struct {
  int chosen;
  float middle;  // the place
  float half;    // how much to either side a larger piece has to have, 0 for the usual one
  float time;    // the song's when it was last asked about
  float from, to;  // and when the first and the last of what the place was chosen for begin
  float goal;    // where the view goes now: the place, or as near it as the frets still played let it
  float reach;   // how much to either side the moving view needs, including a jump between two places
  float least, most;  // the caller's: the places nearest the ends of the neck that a usual piece has (both 0: any)
  float seen;    // and how much to either side the usual piece has whole (0: SEEN, the upper quarters')
} rs_players_place;
void rs_players_closer(int player, uint64_t camera, const rs_players_cell *cell, float own[4]);
void rs_players_place_for(const rs_players_span *spans, int n, float time, rs_players_place *p);
void rs_players_follow(float want, float dt, float *at, float *speed);
void rs_players_piece(float half, float scale, float size[2]);
float rs_players_scale(const rs_players_cell *cell);  // how large a highway's usual piece is: smaller with no bar over it
int rs_players_fret_place(const float *pos, uint32_t has, int fret, float *out);
void rs_players_camera_song(void);   // a song begins or has ended
void rs_players_camera_start(void);  // its hook; without it, and with the game's own view, the highways are as small as their places

// The colours of their strings and notes (players_colours.c): which of the game's two sets a profile's
// ColorBlindMode means, 0 the usual; each one's set read from their profile; and the hooks
int rs_players_colour_set(const char *mode);
void rs_players_colours_read(void);
int rs_players_colour_for(void);  // whose colour is read now as one of the game's two: 2, 3, or -1
uint32_t rs_players_colours_number(uint32_t colours, uint32_t offset, uint32_t set);  // Learn & Play: a set of ours
void rs_players_colours_start(void);

// The tuner before a song has their guitars made, of N who play, and with 0 emptied again, before the song asks for
// them; and a player's guitar (its guest address, borrowed), 0 until it is made
void rs_players_guitars_ask(int n);
// Players 3 and 4's instruments are asked of their profiles, as the game's two are
void rs_players_instruments(void);
uint64_t rs_players_guitar(int player);
extern int (*rs_players_colour_by)(void), (*rs_players_guitar_by)(void);  // the library's, in the app (mods_common.c)
int rs_players_guitar_for(void);  // the player whose guitar is made now: 2, 3, or -1 (players_guitars.c)

// Whose neck a tuner at work has that asks for that of player 0 or 1: the player of ours it is for, when their
// guitar is made, else the same
int rs_players_tuner_neck(int player);

// A song for them has ended: their tones go, and nothing listens to them until the next
void rs_players_tones_end(void);

// A player of ours has the sound of their input started when the game starts Player 1's (players.c): asked again
// at the next frame. 1 when their input has a slot.
int rs_players_sound(int player);

// A field of one of the game's objects, by the guest address and the table's offset
#define AT(T, object, off) (*(T *)((uint8_t *)RC_HOST(object) + (off)))

// The game's small string with its text outside: where the text is, its end, and the end of its room
typedef struct {
  uint64_t text, unused, end, room;
} rs_game_string;
static inline void rs_game_string_over(rs_game_string *s, char *text, size_t room) {
  s->text = (uint64_t)(uintptr_t)text;
  s->unused = 0;
  s->end = s->text + strlen(text);
  s->room = s->text + room;
}

#endif
