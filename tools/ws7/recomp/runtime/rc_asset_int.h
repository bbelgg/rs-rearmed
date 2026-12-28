// What the built-in fixes and the mod loader ask of the edits of the game's files (rc_asset.h, rc_asset.c), where they choose the file
// that FrontEnd_OpenFile opens (overrides/mods/mods_shared.c, rs_mods_open_file). Not for mods, and not exported to
// them.
#ifndef RC_ASSET_INT_H
#define RC_ASSET_INT_H

#include "rc_asset.h"

#pragma GCC visibility push(hidden)

// How many edits are registered. With none there is nothing to ask here.
extern int rc_asset_nedits;

// A place the game may have a file: `name` in the archive `archive`, a path from the game's folder
typedef struct {
  const char *archive, *name;
} rc_asset_source;

// The file for the game to open in place of `path` (as FrontEnd_OpenFile is given it), by the name the game opens it
// by, with the edits of it, or of the files in it, made: written the first time it is asked for. NULL when there is
// none: no edit is for it, none changed anything, or it couldn't be made (logged). before[0..n): where the game would
// look before its own cache.psarc or static.psarc, in that order.
const char *rc_asset_file(const char *path, const rc_asset_source *before, int n);
// The mods have loaded (rc_mods.c): from now on the game's archives are served with the edits of the files in them. Not
// before, so that a mod that reads an archive as it loads doesn't end the registrations of those after it.
void rc_asset_mods_loaded(void);
// The game couldn't open what rc_asset_file gave: a log line, and it isn't given again
void rc_asset_unopened(const char *file);

#pragma GCC visibility pop

#endif
