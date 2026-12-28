// The built-in fixes: what is one source for both editions (mods_shared.c). Each edition has its own fixes beside it,
// on its game's own functions: mods.c for the Mac, win-x86/shims/win32_overrides.c for Learn & Play. They take
// the switches, the log and the start from here, so a switch, a default and a log line are the same in both.
#ifndef RS_MODS_SHARED_H
#define RS_MODS_SHARED_H

#include <stdint.h>

#include "rc.h"

// Run-time switches (environment, read by rs_mods_start and rs_mods_reload_config):
//   RS_MODS_BYPASS=0   RSBypass off: the .sng signature check is enforced, and an archive's AppID is asked of the
//                      game's DLC list during a mount too (default on)
//   RS_MODS_FIXES=0    rsmacfixes off: the path-MD5 cache, batched DLC mounting, the number-table hash, the
//                      open-file limit, and the Mac's keyboard keys, thread priority and FFT setups (fftsetup.c,
//                      through the import thunks); every overridden function then behaves exactly like the original
//                      (default on)
//   RS_MODS_INTRO=0    the intro screens (logos, legal screens, intro video) play at start-up (default:
//                      skipped, the game goes straight to the title screen)
//   RS_MODS_BUDGET_MS  per-frame budget of the batched DLC mounting (default 50, on Linux 16; 0 = one per frame)
//   RS_MODS_AUTOSAVE=0 the Auto Save warning dialog is shown (default: skipped)
//   RS_MODS_MULTIPLAYER=0 Player 2 takes a Real Tone cable only, as in the original (default: any input)
//   RS_MODS_OVERLAY=0  the cache overlay off: the cacheN.7z archives come from cache.psarc only and the menu movies
//                      from static.psarc, without what the installer's overlay changes in them (Direct Connect, the
//                      lists' scroll bars) (default on)
//   RS_MODS_FRAME_RATE=0 what the game counts in frames (calibration, the tuner) is left to the frame rate, as in
//                      the original (default: as at 60 Hz at any rate; framerate.h)
//   RS_MODS_GUITARCADE_SKIP=0 a Guitarcade game's tuner has no Skip Tuner, as in the original (default: it has
//                      the one a song's tuner has)
//   RS_MODS_MENU_RETRY=0 a menu movie the game asked for before the file index had it is not asked for again, as in
//                      the original: the screen may stay white for good (default: asked again when the file is indexed)
//   RS_MODS_ARRANGEMENTS=0 Learn a Song's page fills a slot for every arrangement of a song, as in the original: a song
//                      with more than five arrangements crashes it (default: the page shows four alternates at a time, and the
//                      arrow keys and the mouse wheel scroll the rest)
//   RS_MODS_SOUND_LOCK=0 the menus change their list of sound parameters while the sound thread reads it, as in the
//                      original: a rare crash as a page opens or closes (default: a lock between the two)
//   RS_MODS_TONE_BANKS=0 a sound bank of a tone that is there before the game has noted that it asked for it is waited
//                      for as long as the game runs, as in the original: the main menu may stay empty after
//                      Multiplayer (default: the game hears of a bank on its own thread, once its notes are made)
//   RS_MODS_LONG_PLAY=0 the game has numbers for 100 archives in one sitting, as in the original, and crashes after
//                      about 110 songs or 35 sign-ins of a second player (default: numbers for 900)
//   RS_MODS_PLAYERS=3 or 4  a third and a fourth player (a beta; 4 by default, and any other value, as 2, is the game
//                      as it is, with nothing of this read or run; never on iPhone and iPad). Their sound's data: the
//                      sound banks and the tone manager's settings come from the overlay's players/ folder
//                      (rs_mods_players_name), so not with RS_MODS_OVERLAY=0, nor with RS_MODS_MULTIPLAYER=0, the
//                      original rule for two; and their inputs (players.c):
//                      RS_MODS_PLAYER3_INPUT and RS_MODS_PLAYER4_INPUT each name an input as the game lists it
//                      ("<device> channel <n>" for a device with several), which gets a slot, a note detector
//                      and the player's sound; and their profiles (four entries in the game's list), where
//                      RS_MODS_PLAYER3_PROFILE and RS_MODS_PLAYER4_PROFILE each name a saved profile, which is
//                      read into the player's, and written back to its file in the app's copy of the saves when
//                      the game saves its two (players.c); and in the menus the Multiplayer options have a page for
//                      them after the game's, where each chooses a saved profile (PROFILE, which is also whether
//                      they play) and an input (INPUT; players 1 and 2 theirs too, into their profile), and every
//                      player the row OVERRIDE TO MAX (players_menu.c, with the overlay's pages)
//   RS_MODS_PLAYERS_VIEW=normal  with RS_MODS_PLAYERS, highways side by side have the game's own view, whole and
//                      smaller (default: the optimized one, closer and steadier, players_camera.c)
//   RS_MODS_LOG=1      log what is applied, to stderr (the edition's log)
// The mounting's budget when RS_MODS_BUDGET_MS says none. Linux's is smaller: on a Steam Deck a frame of 50 ms of
// mounting holds the start's room to 15 frames a second, one of 16 ms to 33, for a second more in all (1,987
// archives: 8.0 s, 9.0 s; docs/linux/details/PERFORMANCE.md).
#ifdef __linux__
#define RS_MODS_BUDGET_DEFAULT_S 0.016
#else
#define RS_MODS_BUDGET_DEFAULT_S 0.050
#endif
// Players when RS_MODS_PLAYERS is unset or empty. rs_mods_start sets the variable to what the run has, 2 to 4, so a mod
// that reads it finds that number. The launchers and cache_overlay.py's players_wanted take it the same.
#define RS_MODS_PLAYERS_DEFAULT 4
typedef struct {
  int bypass;
  int fixes;
  int autosave;
  int multiplayer;
  double budget_s;
  int intro;  // skip the intro screens
  int overlay;
  int log;
  int guitarcade_skip;  // Skip Tuner in a Guitarcade game's tuner
  int menu_retry;       // a rejected menu movie request asked again
  int arrangements;     // four alternate arrangements at a time on Learn a Song's page, scrolled by the arrows and the wheel
  int sound_lock;       // a lock on the list of sound parameters the menus follow
  int tone_banks;       // the tones' sound banks that are there, told on the game's own thread
  int long_play;        // numbers for 900 archives in one sitting, in place of 100
  int players;          // 3 or 4: a third and a fourth player; 0: the game's two
} rs_mods_config;
// The switches as they were last read; the defaults until then.
extern rs_mods_config rs_mods_cfg;
const rs_mods_config *rs_mods_config_get(void);
void rs_mods_reload_config(void);
// A switch: off when its value starts with 0, n, N, f or F, on with any other, dflt when unset or empty.
int rs_mods_env_on(const char *name, int dflt);

// A line of what a fix did, `[rs-mods] ...`, with RS_MODS_LOG=1; nothing without.
void rs_mods_logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// The game's small string as a place for one of its functions to write a text (mods_shared.c): rs_mods_text_begin
// makes `s`, RS_MODS_TEXT bytes of the game's memory, an empty one; rs_mods_text_end copies the text into `text`
// (`room` bytes, cut to fit) and destroys the string
#define RS_MODS_TEXT 64  // room for the string in either game
void rs_mods_text_begin(uint8_t *s);
void rs_mods_text_end(uint8_t *s, char *text, size_t room);

// A pre hook of input_bind (mods_common.c): Player 2's saved input found before the game looks for a free slot
int rs_mods_before_input_bind(rc_ctx *c, void *user);

// The cache overlay (tools/play-native/cache_overlay.py: <game>/Update/patcharchives.psarc, which the engine mounts at
// PatchUpdate/): the name a file the game opens through FrontEnd_OpenFile has there, into alt (n bytes), for each
// edition's hook to open first. A cacheN.7z of cache.psarc is patchupdate/<path> as it is; a menu movie of
// static.psarc, ...gfxassets\views\<name>.gfx with '\' or '/' in any case (the game opens them as
// data\gfxassets\views\<name>.gfx), is patchupdate/gfxassets/views/<name>.gfx in lower case. 0 for any other file
// (the game opens it as it is) and for a patchupdate/ path, which is the overlay's already.
int rs_mods_overlay_name(const char *path, char *alt, size_t n);

// Players 3 and 4 (RS_MODS_PLAYERS). What RS_MODS_PLAYERS asks for, 3 or 4 (4 when unset), or 0 for the game's two: for
// an edition's own reading of the switch, and the tests.
int rs_mods_players_asked(void);
// Their sound's files, which the overlay holds under players/ when it was made with the same switch
// (cache_overlay.py's plan_players): the name there of a file the game opens through FrontEnd_OpenFile, into alt (n
// bytes), for the hook to open in place of the overlay's or the game's own when the switch is on. A cacheN.7z (one
// of them has the tone manager's settings) is patchupdate/players/<path>; the two sound banks with a player's own
// objects, data/audio/<platform>/init.bnk and core.bnk, are patchupdate/players/audio/<platform>/<name> in lower
// case. 0 for any other file, a bank in a language's folder and a patchupdate/ path.
int rs_mods_players_name(const char *path, char *alt, size_t n);

// The file FrontEnd_OpenFile opens for `path`, the one choice of both editions' hooks: the one made of the mods' edits
// when there is one (runtime/rc_asset.h), else the players' and then the overlay's, as the switches say. Each is tried
// with open(ctx, name), which opens it by that name and says whether it is there. 1 when one opened, 0 when the path
// itself is to be opened.
int rs_mods_open_file(const char *path, int (*open)(void *ctx, const char *name), void *ctx);

// The start of the built-in fixes, once the edition's environment is final and before the game runs: the Mac's
// from a constructor (the launcher has set it), Learn & Play's from lp_mods_init (after settings.env). Reads the
// switches, raises the open-file limit, adds the hooks of the fixes that are here and of the frame rate fixes
// (framerate.c), and logs what is on. The fixes that are here: no intro screens (RS_MODS_INTRO), an archive
// of dlc/ owned while it is mounted (RS_MODS_BYPASS), the batched mounting's song manifests and file questions
// (RS_MODS_FIXES), Player 2's saved input (RS_MODS_MULTIPLAYER), Skip Tuner in a Guitarcade game's tuner
// (RS_MODS_GUITARCADE_SKIP), the menu movie request asked again (RS_MODS_MENU_RETRY), the lock on the menus' sound
// parameters (RS_MODS_SOUND_LOCK), the tones' sound banks told on the game's thread (RS_MODS_TONE_BANKS) and Learn a
// Song's alternate arrangements, four at a time and scrolled (RS_MODS_ARRANGEMENTS).
void rs_mods_start(void);
// And the features a mod may do in the app's place (runtime/rc_feature.h), once the mods have loaded; each edition's main calls it
// when it loads none. A second call does nothing.
void rs_mods_rest(void);
// The window arithmetic of the scrollable "Other arrangements" list (the points of mods_shared.c use it). Learn a Song's
// list has four slots: whether record `index` (not `selected`) is among the four alternates shown from `offset`; the offset
// after a step (down only while alternates remain below the window, up while some are above); the tag of slot 1..4
// (" (-N)" with N alternates above, " (+N)" with N below, else empty). The co-op list shows RS_MODS_COOP_ROWS records:
// the offset that shows `selected` (moved just far enough), and the record number of a focused button named
// "...arrangement<N>" (-1 if it isn't one).
#define RS_MODS_COOP_ROWS 8
int rs_mods_alt_in_window(uint32_t index, uint32_t selected, uint32_t offset);
uint32_t rs_mods_alt_scroll(uint32_t offset, uint32_t alternates, int down, int up);
void rs_mods_alt_label_tag(uint32_t slot, uint32_t offset, uint32_t alternates, char *out, size_t n);
uint32_t rs_mods_coop_window_for(uint32_t offset, uint32_t count, uint32_t selected);
int rs_mods_coop_focus_index(const char *focus);
int rs_mods_coop_in_window(uint32_t index, uint32_t count, uint32_t offset);  // 1: record `index` is shown from `offset`
uint32_t rs_mods_coop_step(uint32_t index, uint32_t count, int steps);        // the record a focus step moves to (stops at the ends)
// Batched DLC mounting (RS_MODS_FIXES, RS_MODS_BUDGET_MS): what is one source of it (mods_shared.c says what it is
// for). Each edition's dlc_update runs the install steps and waits for a mount in its game's own way; all of these
// are the game thread's, called from there:
//   rs_mods_mount_frame(installing)  first in every update, with the coordinator's installing flag. 1: this update's
//                                    steps run in the loop with the budget. A mounting's first frame starts its
//                                    counts, and the loader thread's pause follows the answer.
//   rs_mods_mounting(1), (0)         around each install step: an archive counts as owned between the two
//                                    (RS_MODS_BYPASS), and the step's file questions are the ones answered here.
//   rs_mods_mount_took()             after a step that took an archive (the flag is still set).
//   rs_mods_mount_loading(left)      1 while the steps have to wait for what the last one left to load. `left` is the
//                                    edition's number for it: 0 when nothing is left, otherwise one that changes
//                                    whenever something is done. No change for 5 s ends the waiting for this
//                                    mounting, with a line in the log.
//   rs_mods_mount_listed()           when a step of the loop has found the list empty and cleared the flag: the file
//                                    questions' check. 1: song manifests asked for are not in yet; the update sets
//                                    the flag again, and from the next one on
//   rs_mods_mount_holding()          is 1: the update takes no step, and clears the flag once
//   rs_mods_mount_waiting()          is 0: the manifests are in, or none has come for 5 s.
//   rs_mods_mount_end()              last, in the update that found the flag set and leaves it clear: the log's
//                                    lines, and the mounting's state is gone.
//   rs_mods_mount_restarted()        when the game started an enumeration in this update (its check said so): one
//                                    that comes while the flag is held ends the hold, and its archives are stepped
//                                    from the next update on, as a mounting of their own.
// rs_mods_mount_loading is the Mac loop's; Learn & Play's waits on the archives its Win32 seam counts open.
int rs_mods_mount_frame(int installing);
void rs_mods_mounting(int on);
void rs_mods_mount_took(void);
int rs_mods_mount_loading(uint64_t left);
int rs_mods_mount_listed(void);
int rs_mods_mount_holding(void);
int rs_mods_mount_waiting(void);
void rs_mods_mount_end(void);
void rs_mods_mount_restarted(void);
// The asset loader thread's pause between two passes, in microseconds: short while archives are mounted in the loop,
// the game's 10 ms at any other time. For each edition's replacement of the thread's loop (asset_loader_thread).
unsigned rs_mods_loader_pause_us(void);

// Two players on any input (RS_MODS_MULTIPLAYER), the game's numbers: players count from 0, and a player's input
// mode (input_mode) is 0 Real Tone cable, 1 microphone, 2 disconnected, 3 Direct Connect, 4 not set. The fix takes a
// profile on the microphone or Direct Connect as it is. Its first half, the Multiplayer screens' rule that Player 2
// is on a cable, is each edition's own (the games have it in different functions: mods.c, win32_overrides.c); the
// second, Player 2's saved input, is here.
#define RS_MODS_PLAYER_2 1
#define RS_MODS_MODE_CABLE 0
#define RS_MODS_MODE_MIC 1
#define RS_MODS_MODE_DISCONNECTED 2
#define RS_MODS_MODE_DIRECT 3
static inline int rs_mods_any_input(uint8_t mode) { return mode == RS_MODS_MODE_MIC || mode == RS_MODS_MODE_DIRECT; }

// Raises RLIMIT_NOFILE (rsmacfixes' fix 4, rc_nofile.h); returns the new soft limit.
uint64_t rs_mods_raise_nofile(void);

#endif
