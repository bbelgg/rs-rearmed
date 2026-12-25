// Edits of the game's own data files, the same in both editions. A mod that changes a file inside the game's archives
// registers an edit of that file alone; the runtime puts every mod's edits into one file and has the game open that. So
// two mods may change the same archive, or the same file in it, and both changes are there. The game's archives are
// never written.
//
//   static int edit(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
//     size_t len;
//     char *text = with_my_line((const char *)in, n, &len);  // `in` has a NUL after its n bytes
//     if (!text) return -1;                                  // not as expected: skipped, with a log line
//     rc_asset_set(out, text, len);
//     free(text);
//     return 1;
//   }
//   __attribute__((constructor)) static void init(void) {
//     rc_asset_edit("manifests/tuning.database.json", edit, NULL);
//   }
//
// A name is the file's in the game's data, in any case, with '/' or '\'. The mod needn't know which archive has it. It
// can be:
//   - a file in one of cache.psarc's cacheN.7z archives: "manifests/tuning.database.json", "localization/maingame.csv";
//   - a movie, a name that ends in .gfx: "gfxassets/views/ge_game.gfx", "gfxassets/libs/commonlib.gfx". (Some movies are
//     in a .7z too. That copy is not edited.);
//   - a file in any other .psarc of the game (audio, songs, session, etudes, gears, guitars, video, base/, venues/,
//     guitarcade/): "audio/mac/init.bnk", "gfxassets/album_art/missions/mission_tone_64.dds";
//   - a file in a .7z in one of those, which is where the scenes are: "gamexblocks/games/game_split.xblock".
// Not the songs in dlc/: see rc_chart.h for a song's notes. The two games name some files apart: sound is in audio/mac
// in the Mac game and in audio/windows in Learn & Play (rc_target).
//
// An edit runs when the game first opens the file, or the archive it is in: on whichever thread of the game does, once
// in a run for each archive that has the file, and never two edits at the same time. Most of the archives are opened as
// the game starts, so an edit there should be quick. Edits of one file run in the order they were registered, which is
// the order the mods load in and so the libraries' names', each on what the one before it made; edits of different
// files run in no promised order. The first is given the file the game would have opened: one a mod serves
// (rc_file_provide), the menu overlay's where it has one (tools/play-native/cache_overlay.py; for three and four players
// its players/ copy), else the game's. (Of a sound bank the overlay has a players' copy of, both are edited: the edit
// runs for each.) An edit must not open a file through the game: that file is opened as if no edit of it were there.
//
// A file may grow or shrink. What is in it is the mod's to get right: a file the game can't read can stop the game.
// rc_asset_help.h has a few helpers for JSON and sound banks.
//
// What it did is in the log, a line for each edit with the library's name. One that fails is left out and the others
// stay. If the new file can't be made, the game opens the one it would have. A name the game's archives don't have
// gives no line and does nothing: the archives are read only as the game opens them, so there is no moment to say it.
//
// A mod that takes a whole archive over instead (a hook on frontend_open_file) is not seen here: see
// docs/recompiler/README.md, "Edits of the game's files".
#ifndef RC_ASSET_H
#define RC_ASSET_H

#include <stddef.h>
#include <stdint.h>

// Where an edit puts the file's new version. Its layout is the runtime's.
typedef struct rc_asset_out rc_asset_out;

// in: the file as it is so far, n bytes and a NUL after them, the runtime's: not to be kept, freed or written. 1 with a
// new version given by rc_asset_set, 0 to leave the file as it is, -1 when the edit can't be made.
typedef int (*rc_asset_fn)(void *user, const uint8_t *in, size_t n, rc_asset_out *out);

// Registers an edit of the file `name`, in a mod's constructor. 0, or -1 with a log line: no name or no function, a
// name too long to be a file of the game's, or the game has begun to open files with edits, when it is too late for
// another.
int rc_asset_edit(const char *name, rc_asset_fn fn, void *user);
// The file's new version, n bytes at data, copied. A second call takes the first one's place.
void rc_asset_set(rc_asset_out *out, const void *data, size_t n);

#endif
