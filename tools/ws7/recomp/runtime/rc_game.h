// What the game is doing, for a mod: the menu, the song and where in it, the player's notes; and events when that
// changes. The app finds it out once (overrides/mods/game_state.c), for every mod and every game alike, so a mod
// needs no hook point or offset for it.
//
//   static void on_song(const rc_game_event *e, void *user) {
//     if (e->kind == RC_GAME_SONG_START) fprintf(stderr, "[my mod] %s\n", e->song);
//   }
//   RC_MOD_NEEDS(2, "1.25.0");
//   __attribute__((constructor)) static void init(void) { rc_game_on(RC_GAME_SONG_ANY, on_song, NULL); }
//
// Events come on the game's thread, after its frame: a mod may call the game from one (OV_GUEST), and must not wait in
// one. rc_game_get may be asked on any thread. Nothing here runs until a mod asks for the first of it, which it does in
// its constructor: what the game did before that isn't known.
#ifndef RC_GAME_H
#define RC_GAME_H

#include <stddef.h>
#include <stdint.h>

// The kinds of event, a bit each
enum {
  RC_GAME_MENU = 1 << 0,          // another menu or screen
  RC_GAME_SONG_SELECTED = 1 << 1, // a song's preview plays: the player is on it in a list
  RC_GAME_SONG_START = 1 << 2,    // a song's sound starts, from a restart too
  RC_GAME_SONG_PAUSE = 1 << 3,
  RC_GAME_SONG_RESUME = 1 << 4,
  RC_GAME_SONG_END = 1 << 5,      // played to its end, or left
  RC_GAME_FRAME = 1 << 6,         // every frame
  RC_GAME_NOTES = 1 << 7,         // the counts of notes hit or missed went up (hits, misses)
  RC_GAME_TONE = 1 << 8,          // the game asks for a player's tone (player, tone)
  RC_GAME_NOTE = 1 << 9,          // a note or chord was hit or missed (note)
  RC_GAME_CHART = 1 << 10,        // an arrangement was loaded (rc_chart_get has it)
  RC_GAME_PLAYERS = 1 << 11,      // a player (player) has a highway in a song now, has none any more, or plays another
                                  // arrangement (rc_player.h's rc_player_get has what)
};
#define RC_GAME_SONG_ANY (RC_GAME_SONG_START | RC_GAME_SONG_PAUSE | RC_GAME_SONG_RESUME | RC_GAME_SONG_END)

// One note or chord of the chart, played with all its difficulty on
#define RC_NOTE_STRINGS 8
typedef struct rc_note {
  float time, sustain;  // seconds
  uint32_t mask;        // the chart's flags, as the game has them (a SNG note's NoteMask)
  int8_t string, fret;  // string 0 is the lowest of the six, 6 and 7 a mod's seventh and eighth; of a chord -1
  int8_t frets[RC_NOTE_STRINGS];  // a chord's, by string: -1 not played; of a single note all -1 but its own
  char chord[32];       // a chord's name ("Em7"), "" for none
  uint8_t later[74];    // 0: room for what a later release tells, so the size stays as it is
} rc_note;
_Static_assert(sizeof(rc_note) == 128, "the mods have this size built in");

// What the game judged. A chord is judged once, as a whole. A hit is told at the note's time, or at once when it is
// played late, and a miss when it is too late for a hit. The game itself calls a note missed when the player pauses over it.
typedef struct rc_judged {
  int32_t player;    // from 0
  int32_t hit;
  int32_t counted;   // 0: the game leaves it out of its counts
  float hit_time;    // when it was played, in the song's seconds; the note's time for a miss
  rc_note note;
} rc_judged;

typedef struct rc_game_event {
  uint32_t size;       // of this struct in the app: a later one has more at its end
  uint32_t kind;       // one RC_GAME_ bit
  const char *menu;    // the menu now ("LearnASong_Game"), "" before there is one; the strings hold until the return
  const char *song;    // the song it is about: its key ("CherubRock"), "" for none
  double time;         // the position in the playing song, in seconds; -1 without one
  int32_t hits, misses;  // the player's counts in this song so far; -1 where the game keeps none
  int32_t player, tone;  // RC_GAME_TONE: whose, from 0, and its slot as the game counts them; else -1. RC_GAME_NOTE and
                         // RC_GAME_PLAYERS have the player too
  int32_t finished;      // RC_GAME_SONG_END: 1 played to its end, 0 left, or started over
  const rc_judged *note; // RC_GAME_NOTE; else NULL
} rc_game_event;
typedef void (*rc_game_fn)(const rc_game_event *e, void *user);

typedef struct rc_game_state {
  uint32_t size;       // set by the caller to sizeof(rc_game_state)
  int32_t playing;     // 1 while a song is on, paused or not
  int32_t paused;
  int32_t hits, misses;  // as in rc_game_event
  double time;
  char menu[64];
  char song[128];      // the playing song's key, "" without one
  char selected[128];  // the last song whose preview played
} rc_game_state;

// Adds fn for the events of `kinds`; 0, or -1 with a log line (this game or build can't tell, or no room: 64)
int rc_game_on(uint32_t kinds, rc_game_fn fn, void *user);
// The state as of the last frame: 0, or -1 when it isn't known
int rc_game_get(rc_game_state *out);
// Moves the playing song to `seconds`, on the game's thread (an event, or a hook of game_frame); 0, or -1
int rc_game_seek(double seconds);

// What the player does with a song, done for them: for a pedal, a remote control or a voice. A mod that uses these asks
// in its constructor whether it can: 0, or -1 with a log line (not in this game or build).
int rc_game_can_control(void);
// Each is asked for on any thread and done over the next frames, so 0 means it is on its way, or so already. -1: not from
// here. The events say when it has happened (RC_GAME_SONG_PAUSE, …_RESUME, …_END, …_START, RC_GAME_MENU), and a log line
// when it couldn't. A new one takes the last one's place.
int rc_game_pause(void);   // the song that plays
int rc_game_resume(void);  // from the pause menu. The window comes to the front first
// From the song or its pause menu to the song's page, as EXIT does. In Learn a Song
int rc_game_leave_song(void);
// On a song's page in Learn a Song: Select, which is Play Song unless the player moved to another entry. The window comes
// to the front first, the tuner before the song. Asked right after rc_game_leave_song it waits for the page: the same song
// again, its arrangement loaded anew.
int rc_game_play_song(void);
// Whether the game's window is in front. When it isn't, the game pauses the song and is silent, unless a mod keeps it on
int rc_game_in_front(void);
int rc_game_to_front(void);  // 0 when it was asked for; the system may refuse. -1: it can't be

// A chart at full difficulty and in time order: how many notes and chords, the first at *notes; 0 without one. On the
// game's thread; they hold until the event or hook returns. Only for a mod that asks for RC_GAME_CHART in its
// constructor. `player`, from 0, has theirs from when the song's first frame is drawn. RC_CHART_LOADED is the arrangement
// loaded last, which is the one RC_GAME_CHART tells of: whose it is isn't known yet, and with more players than one each
// one's is loaded and told in turn.
#define RC_CHART_LOADED (-1)
int rc_chart_get(int player, const rc_note **notes);

#endif
