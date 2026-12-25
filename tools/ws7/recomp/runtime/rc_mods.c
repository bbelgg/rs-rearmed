// The mods folder, the same in both editions (app/rc_main.c, win-x86/app/lp_main.c): every .dylib of
// <home>/mods, in name order, or RS_MODS_PATH (a folder or one library); RS_LOAD_MODS=0 loads none. A mod's
// constructor registers its hooks (rc_hook.h). A library that fails to load is logged and skipped, one that
// RS_MODS_OFF names (NAME,NAME: the file's name, with its suffix or without) isn't loaded, and one that needs a newer
// RS Re-ARMed (rc_mod.h: RC_MOD_NEEDS) is refused with a line that says so. On Linux (linux/src/main.c) a mod is a .so.
#include <dirent.h>
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_hook.h"
#include "rc_mid.h"
#include "rc_who.h"

const int rc_mod_api = RC_MOD_API;
static char g_from[2][PATH_MAX];  // the folder the mods were loaded from, as given and as it is on the disk
static char g_home[PATH_MAX];  // the folder the mods folder is in, whichever folder the mods come from

const char *rc_mods_where(const char *dflt) {
  const char *slash = dflt ? strrchr(dflt, '/') : 0;
  if (slash && slash > dflt) snprintf(g_home, sizeof g_home, "%.*s", (int)(slash - dflt), dflt);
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

// How much of a library's file name its name is: all but the suffix
static int bare(const char *file) {
  size_t n = strlen(file), s = sizeof MOD_SUFFIX - 1;
  return (int)(n > s && !strcmp(file + n - s, MOD_SUFFIX) ? n - s : n);
}

// Named in RS_MODS_OFF: letter case doesn't matter, nor space beside a name
static int turned_off(const char *file) {
  const char *p = getenv("RS_MODS_OFF");
  while (p && *p) {
    while (*p == ',' || isspace((unsigned char)*p)) p++;
    size_t n = strcspn(p, ",");
    size_t len = n;
    while (len && isspace((unsigned char)p[len - 1])) len--;
    if (len && ((len == strlen(file) && !strncasecmp(p, file, len)) ||
                (len == (size_t)bare(file) && !strncasecmp(p, file, len))))
      return 1;
    p += n;
  }
  return 0;
}
static int wanted(const struct dirent *d) { return dylib_name(d) && !turned_off(d->d_name); }

int rc_mods_count(const char *where) {
  struct dirent **names;
  int n = scandir(where, &names, wanted, alphasort);
  if (n < 0) return access(where, R_OK) == 0;
  for (int i = 0; i < n; i++) free(names[i]);
  free(names);
  return n;
}

// What the library at path says of itself, read from its file: its constructor would run with dlopen, before anything
// could be asked of it.
typedef struct {
  int abi;           // it was built with rc_mod.h
  int needs;         // the RC_MOD_API it needs, 0 when it doesn't say
  char release[24];  // and the RS Re-ARMed that has it
} about;
// A symbol's name is in the library's string table, however many slices it has. (On Linux an ELF name, which has no
// underscore before it: the NUL that ends the name before it is the mark's start.)
static about read_about(const char *path) {
#ifdef __linux__
  static const char abi[] = "\0rc_mod_abi";
#else
  static const char abi[] = "_rc_mod_abi";
#endif
  static const char needs[] = RC_MOD_NEEDS_MARK;
  about a = {0};
  int fd = open(path, O_RDONLY);
  struct stat st;
  if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 0) {
    size_t size = (size_t)st.st_size;
    char *m = mmap(0, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (m != MAP_FAILED) {
      a.abi = memmem(m, size, abi, sizeof abi) != 0;
      const char *at = memmem(m, size, needs, sizeof needs - 1);
      if (at) {
        at += sizeof needs - 1;
        char text[40] = "";
        size_t left = size - (size_t)(at - m);
        memcpy(text, at, left < sizeof text - 1 ? left : sizeof text - 1);
        text[strcspn(text, "\n")] = 0;
        if (sscanf(text, "%d %23[0-9A-Za-z.-]", &a.needs, a.release) < 1) a.needs = 0;
      }
      munmap(m, size);
    }
  }
  if (fd >= 0) close(fd);
  return a;
}

static void load_one(const char *path, const char *shown) {
  about a = read_about(path);
#ifdef RC_GUEST32
  // A library built without rc_mod.h has the Mac's addresses and offsets compiled in and reads a pointer as 8
  // bytes: on this game it would misread memory without a word, so nothing of it runs.
  if (!a.abi) {
    fprintf(stderr, "[rc] mod not loaded: %s: built for the Mac alone (rebuild it with rc_mod.h for %s)\n", shown,
            rc_target());
    return;
  }
#endif
  if (a.needs > RC_MOD_API) {
    fprintf(stderr, "[rc] mod not loaded: %s: it needs RS Re-ARMed %s or newer (mod interface %d, this one has %d)\n",
            shown, a.release[0] ? a.release : "of a later version", a.needs, RC_MOD_API);
    return;
  }
  if (dlopen(path, RTLD_NOW | RTLD_GLOBAL)) fprintf(stderr, "[rc] mod loaded: %s\n", shown);
  else fprintf(stderr, "[rc] mod not loaded: %s: %s\n", shown, dlerror());
}

const char *rc_mods_home(void) { return g_home; }

int rc_mod_dir(char *out, size_t n) { return rc_mod_dir_for(__builtin_return_address(0), out, n); }

int rc_mod_dir_for(const void *caller, char *out, size_t n) {
  const char *who = rc_who(caller);
  char dir[PATH_MAX];
  if (!g_home[0] || !out || !n) return -1;
  int len = snprintf(dir, sizeof dir, "%s/mods-data", g_home);
  if (len < 0 || (size_t)len >= sizeof dir || (mkdir(dir, 0755) && errno != EEXIST)) return -1;
  len = snprintf(out, n, "%s/%.*s", dir, bare(who), who);
  if (len < 0 || (size_t)len >= n || (mkdir(out, 0755) && errno != EEXIST)) {
    out[0] = 0;
    return -1;
  }
  return 0;
}

void rc_mods_in_stack(void *const *pcs, int n) {
  const char *shown[8];
  int k = 0;
  for (int i = 0; i < n && k < 8; i++) {
    Dl_info d = {0};
    if (!pcs[i] || !dladdr(pcs[i], &d) || !d.dli_fname) continue;
    const char *slash = strrchr(d.dli_fname, '/'), *name = slash ? slash + 1 : d.dli_fname;
    // a mod is a library in a folder the mods were loaded from
    size_t dir = slash ? (size_t)(slash - d.dli_fname) : 0;
    int seen = 1;
    for (int j = 0; j < 2; j++)
      if (dir && !strncmp(d.dli_fname, g_from[j], dir) && !g_from[j][dir]) seen = 0;
    for (int j = 0; j < k; j++) seen |= !strcmp(shown[j], name);
    if (seen) continue;
    shown[k++] = name;
    static const char text[] = "[rc] a mod is in the stack: ";
    if (write(2, text, sizeof text - 1) < 0 || write(2, name, strlen(name)) < 0 || write(2, "\n", 1) < 0) return;
  }
}

// The mods' constructors have run: the built-in features that a mod may stand in for start now, unless one does
// (rc_feature.h), and then the edit groups that are on are the game's for this run (rc_mid.h)
__attribute__((weak)) void rs_mods_rest(void) {}  // overrides/mods/mods_shared.c
__attribute__((weak)) int rc_hook_of_mod;  // (rc_hook.c)
__attribute__((weak)) void rc_asset_mods_loaded(void) {}  // (rc_asset.c)
static void loaded(void) {
  rs_mods_rest();
  rc_edits_fix();
  rc_asset_mods_loaded();
}

void rc_mods_load(const char *where) {
  rc_hook_of_mod = 1;
  struct dirent **names;
  int n = scandir(where, &names, dylib_name, alphasort);
  snprintf(g_from[0], sizeof g_from[0], "%s", where);
  if (!realpath(where, g_from[1])) g_from[1][0] = 0;
  if (n < 0) {
    for (int k = 0; k < 2; k++) {
      char *slash = strrchr(g_from[k], '/');
      if (slash) *slash = 0;
    }
    if (access(where, R_OK) == 0) load_one(where, where);
    loaded();
    return;
  }
  for (int i = 0; i < n; i++) {
    char p[1280];
    snprintf(p, sizeof p, "%s/%s", where, names[i]->d_name);
    if (turned_off(names[i]->d_name)) fprintf(stderr, "[rc] mod off (RS_MODS_OFF): %s\n", names[i]->d_name);
    else load_one(p, names[i]->d_name);
    free(names[i]);
  }
  free(names);
  loaded();
}
