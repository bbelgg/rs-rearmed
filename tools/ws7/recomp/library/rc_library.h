// A library of the game's own, translated beside the game's image (gen_library.py) and run by the same runtime:
// RAD's Bink library on arm64 Linux. Its table of functions, with what the runtime needs to put the library's file in
// its place, is one constant that the library's archive defines; rc_image.c, on Linux alone, does the rest.
//
// This header is not in runtime/ on purpose: a change to a header there is a new build of every translated game.
#ifndef RC_LIBRARY_H
#define RC_LIBRARY_H
#include "../runtime/rc.h"

typedef struct {
  uint64_t vmaddr;
  rc_fn fn;
} rc_library_entry;  // as the image's own rc_table

typedef struct {
  const char *name;  // the Mach-O name, "_BinkOpen"
  uint64_t vmaddr;
} rc_library_export;

typedef struct {
  uint64_t base, size;            // where it goes, in the image's numbering (after the image's end), and its room
  uint64_t file_size, file_hash;  // the file it was translated from: its length, and FNV-1a of its bytes
  const rc_library_entry *entries;  // its functions, by address
  int nentries;
  const rc_library_export *exports;
  int nexports;
} rc_library;

// The library's archive has it (linked with -u, as nothing but this weak reference asks for it); a program without the
// library has none.
extern const rc_library rc_library_bink __attribute__((weak));

// Before rc_image_load: the library's file. The library is mapped, moved and bound first, then the image, whose
// imports it answers.
extern const char *rc_library_path;
enum { RC_LIBRARY_NONE, RC_LIBRARY_NO_FILE, RC_LIBRARY_OTHER_FILE, RC_LIBRARY_LOADED };
extern int rc_library_state;    // after it: none in the program, no file at the path, another file than it was made from
extern int rc_library_binding;  // 1 while the library's own imports are asked for (rc_image_bind)

// The host address of a function the library exports, or 0
uint64_t rc_library_symbol(const char *name);

// The thunk of an image's import that the library answers (gen_thunks.py --host linux): its slot holds the library's
// function, or a native one where the library is not loaded.
void rc_slot_call(rc_ctx *c, uint64_t slot);
#endif
