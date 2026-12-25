// The game's archives (*.psarc), read by name, and one with some of its files changed, for the edits of the game's files
// (rc_asset.c). A PSARC is a table of contents, AES-256-CFB with the game's key when the archive's
// flags say so, then the files in zlib blocks; the first file is the list of the other files' names. Read through
// rc_file.h, so an archive a mod serves is read as the game would read it. Nothing here writes a file.
//
// From rearmed-mods (github.com/glebb/rearmed-mods, MIT; its src/rsmods_tuning.c), the reader, under the runtime's names. Hidden: a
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
int rc_psarc_files(const rc_psarc *a);
const char *rc_psarc_name(const rc_psarc *a, int file);
// The file, malloc'ed with a NUL after it; NULL if it can't be read whole
uint8_t *rc_psarc_read(const rc_psarc *a, int file, size_t *len);
void rc_psarc_close(rc_psarc *a);

// The archive a with files[i] holding data[i] (lens[i] bytes) for i < n: a new table of contents and the changed files
// in memory, every other byte read from the archive as it is asked for. The files keep their names and their order, in
// the table and in the data, laid out as the game's packer does it: with nothing changed it is the game's, byte for byte.
// a and data are not kept. NULL without memory, or when the table doesn't fit the file.
typedef struct rc_psarc_new rc_psarc_new;
rc_psarc_new *rc_psarc_edit(const rc_psarc *a, int n, const int *files, const uint8_t *const *data, const size_t *lens,
                            const uint8_t key[32]);
int64_t rc_psarc_new_size(const rc_psarc_new *w);
// n bytes at off, from any thread; fd is the archive's file, from rc_file_open. The bytes read, 0 at or past the end,
// -1 when the archive can't be read.
int64_t rc_psarc_new_read(const rc_psarc_new *w, int fd, void *buf, uint64_t n, int64_t off);
void rc_psarc_new_free(rc_psarc_new *w);
// The game's key, as it has it: 64 hex digits. 1, or 0 when they aren't.
int rc_psarc_key_from_hex(const char *hex, uint8_t key[32]);

#pragma GCC visibility pop

#endif
