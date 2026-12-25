// The mods folder, the same in both editions (app/rc_main.c, win-x86/app/lp_main.c): every .dylib of
// <home>/mods, in name order, or RS_MODS_PATH (a folder or one library); RS_LOAD_MODS=0 loads none. A mod's
// constructor registers its hooks (rc_hook.h). A library that fails to load is logged and skipped. So is one that is
// known to be too old for this RS Re-ARMed (rc_mods_known.inc), before any of it runs: the game starts without it, and
// the player is told (app/rc_mods_tell.h; on Linux by the start, linux/install/rs_mods.py). On Linux (linux/src/main.c) a
// mod is a .so.
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_hook.h"
#include "rc_mid.h"

const char *rc_mods_where(const char *dflt) {
  const char *e = getenv("RS_LOAD_MODS");
  if (e && *e == '0') return 0;
  e = getenv("RS_MODS_PATH");
  return e && *e ? e : dflt && *dflt ? dflt : 0;
}

#ifdef __linux__
#define MOD_SUFFIX ".so"
#else
#define MOD_SUFFIX ".dylib"
#endif

static int dylib_name(const struct dirent *d) {
  size_t n = strlen(d->d_name), s = sizeof MOD_SUFFIX - 1;
  return d->d_name[0] != '.' && n > s && !strcmp(d->d_name + n - s, MOD_SUFFIX);
}

int rc_mods_count(const char *where) {
  struct dirent **names;
  int n = scandir(where, &names, dylib_name, alphasort);
  if (n < 0) return access(where, R_OK) == 0;
  for (int i = 0; i < n; i++) free(names[i]);
  free(names);
  return n;
}

// What the library at path has after mark's n bytes: up to size - 1 bytes and a NUL in out (which may be NULL). 1 when
// the mark is there.
static int after_mark(const char *path, const char *mark, size_t n, char *out, size_t size) {
  int fd = open(path, O_RDONLY), found = 0;
  struct stat st;
  if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 0) {
    const char *m = mmap(0, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (m != MAP_FAILED) {
      const char *at = memmem(m, (size_t)st.st_size, mark, n);
      found = at != 0;
      if (at && out) {
        size_t left = (size_t)(m + st.st_size - (at + n)), k = left < size - 1 ? left : size - 1;
        memcpy(out, at + n, k);
        out[k] = 0;
      }
      munmap((void *)m, (size_t)st.st_size);
    }
  }
  if (fd >= 0) close(fd);
  return found;
}

typedef struct {
  const char *library, *name, *tag, *oldest;
} rc_known_mod;
#ifndef RC_MODS_KNOWN  // (the test has a list of its own)
#define RC_MODS_KNOWN "rc_mods_known.inc"
#endif
#include RC_MODS_KNOWN

// A version is numbers with dots between, two to four of them, as the installers read it (rs_mods.py: VERSION)
static int is_version(const char *v) {
  int parts = 0;
  for (;; v++) {
    if (!isdigit((unsigned char)*v)) return 0;
    while (isdigit((unsigned char)*v)) v++;
    parts++;
    if (*v != '.') return !*v && parts >= 2 && parts <= 4;
  }
}
static int older(const char *a, const char *b) {
  while (*a || *b) {
    char *ea = (char *)a, *eb = (char *)b;
    unsigned long x = *a ? strtoul(a, &ea, 10) : 0, y = *b ? strtoul(b, &eb, 10) : 0;
    if (x != y) return x < y;
    a = *ea ? ea + 1 : ea, b = *eb ? eb + 1 : eb;
  }
  return 0;
}

static char too_old[512];  // the mods left out, "NAME VERSION" each, for the player
static int ntoo_old;

// How many rc_mods_load left out as too old, and in names which: "NAME VERSION, ...". For the app's word to the player
// (app/rc_mods_tell.h), and declared there.
int rc_mods_too_old(char *names, size_t n);
int rc_mods_too_old(char *names, size_t n) {
  if (names && n) snprintf(names, n, "%s", too_old);
  return ntoo_old;
}

// The library at path is a mod that this RS Re-ARMed breaks: noted, and 1. It is known by its file's name or by the
// version text in it. One that doesn't say its version is older than any that does.
static int is_too_old(const char *path, const char *shown) {
  const char *file = strrchr(path, '/');
  file = file ? file + 1 : path;
  for (size_t i = 0; i < sizeof rc_known_mods / sizeof *rc_known_mods; i++) {
    const rc_known_mod *k = &rc_known_mods[i];
    if (!*k->oldest) continue;
    size_t n = strlen(k->library);
    char version[33] = "";
    if (!after_mark(path, k->tag, strlen(k->tag), version, sizeof version) &&
        (strncmp(file, k->library, n) || strcmp(file + n, MOD_SUFFIX)))
      continue;
    if (!is_version(version)) version[0] = 0;
    if (*version && !older(version, k->oldest)) return 0;
    fprintf(stderr, "[rc] mod not loaded: %s: %s %s doesn't work with this RS Re-ARMed, which needs %s or newer of it\n",
            shown, k->name, *version ? version : "(an unknown version)", k->oldest);
    size_t len = strlen(too_old);
    snprintf(too_old + len, sizeof too_old - len, "%s%s%s%s", ntoo_old ? ", " : "", k->name, *version ? " " : "", version);
    ntoo_old++;
    return 1;
  }
  return 0;
}

#ifdef RC_GUEST32
// A library built without rc_mod.h has the Mac's addresses and offsets compiled in and reads a pointer as 8
// bytes: on this game it would misread memory without a word, so nothing of it runs (its constructor would).
// rc_mod.h defines rc_mod_abi; a symbol's name is in the library's string table, however many slices it has.
// (On Linux an ELF name, which has no underscore before it: the NUL that ends the name before it is the mark's start.)
static int built_for_every_target(const char *path) {
#ifdef __linux__
  static const char mark[] = "\0rc_mod_abi";
#else
  static const char mark[] = "_rc_mod_abi";
#endif
  return after_mark(path, mark, sizeof mark, 0, 0);
}
#endif

static void load_one(const char *path, const char *shown) {
  if (is_too_old(path, shown)) return;
#ifdef RC_GUEST32
  if (!built_for_every_target(path)) {
    fprintf(stderr, "[rc] mod not loaded: %s: built for the Mac alone (rebuild it with rc_mod.h for %s)\n", shown,
            rc_target());
    return;
  }
#endif
  if (dlopen(path, RTLD_NOW | RTLD_GLOBAL)) fprintf(stderr, "[rc] mod loaded: %s\n", shown);
  else fprintf(stderr, "[rc] dlopen %s: %s\n", path, dlerror());
}

void rc_mods_load(const char *where) {
  struct dirent **names;
  int n = scandir(where, &names, dylib_name, alphasort);
  if (n < 0) {
    if (access(where, R_OK) == 0) load_one(where, where);
    rc_edits_fix();
    return;
  }
  for (int i = 0; i < n; i++) {
    char p[1280];
    snprintf(p, sizeof p, "%s/%s", where, names[i]->d_name);
    load_one(p, names[i]->d_name);
    free(names[i]);
  }
  free(names);
  // the mods' constructors have run: the edit groups they switched on are the game's for this run (rc_mid.h)
  rc_edits_fix();
}
