// The game's archives (cache.psarc, static.psarc, the menu overlay's patcharchives.psarc), read by name, for the edits
// of the game's files (rc_asset.c). A PSARC is a table of contents, AES-256-CFB with the game's key when the archive's
// flags say so, then the files in zlib blocks; the first file is the list of the other files' names. Read through
// rc_file.h, so an archive a mod serves is read as the game would read it.
//
// From rearmed-mods (github.com/glebb/rearmed-mods, MIT; its src/rsmods_tuning.c), under the runtime's names. Hidden: a
// mod may have a copy of its own, and the mods' libraries and the program share their names.
#ifndef RC_PSARC_H
#define RC_PSARC_H

#include <stddef.h>
#include <stdint.h>

#pragma GCC visibility push(hidden)

typedef struct rc_psarc rc_psarc;
// NULL if it isn't one or can't be read. key: NULL reads an archive whose table is not encrypted, and no other.
rc_psarc *rc_psarc_open(const char *path, const uint8_t key[32]);
int rc_psarc_find(const rc_psarc *a, const char *name);  // the file of that name (any case), or -1
// The file, malloc'ed with a NUL after it; NULL if it can't be read whole
uint8_t *rc_psarc_read(const rc_psarc *a, int file, size_t *len);
void rc_psarc_close(rc_psarc *a);
// The game's key, as it has it: 64 hex digits. 1, or 0 when they aren't.
int rc_psarc_key_from_hex(const char *hex, uint8_t key[32]);

#pragma GCC visibility pop

#endif
