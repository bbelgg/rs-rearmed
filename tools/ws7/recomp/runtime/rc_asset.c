// Edits of the game's own data files (rc_asset.h): the edits, and the files made with them.
//
// The game opens the archives inside cache.psarc (cache0.7z ... cache8.7z) and static.psarc's movies by name through
// FrontEnd_OpenFile. At the first open of one an edit is for, the version the game would have had is read from its
// archive (rc_psarc.c), the edits are run on it, or on the files in it (rc_7z.c), and the result is written in the
// game's folder, where the game opens files from disk by the two routes rearmed-mods found:
//   - the Mac game (Linux too): a path from the game's folder, mod-edits/<name>;
//   - Learn & Play: its update folder, as the game itself names the overlay's archive there, Update/mod-edits-<name>,
//     which is c:\rocksmith2014\update\mod-edits-<name> to the game.
// A movie's folders are part of its name there, with '-' for '/'. A file is written as <name>.part and renamed, so one
// that is there is whole. Those of an earlier run are removed before the first is made. Nothing else reads them, and
// the installs' copy of the game files (gamefiles.py) leaves files it didn't copy alone.
#include "rc_asset_int.h"

#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_7z.h"
#include "rc_hook.h"
#include "rc_psarc.h"

#ifdef RC_GUEST32
#define FOLDER "Update"
#define PREFIX "mod-edits-"
#define GAME_FOLDER "c:\\rocksmith2014\\update\\"
#else
#define FOLDER "mod-edits"
#define PREFIX ""
#define GAME_FOLDER FOLDER "/"
#endif
#define MAX_NAME 160  // the longest name of a file in the game's archives is under 100

struct rc_asset_out {
  uint8_t *data;  // with a NUL after it
  size_t n;
};

typedef struct edit {
  struct edit *next;
  rc_asset_fn fn;
  void *user;
  int movie;            // a movie of static.psarc, else a file in a cacheN.7z
  char name[MAX_NAME];  // in lower case, with '/'
  char mod[64];         // the library's file name
} edit;

// A file the game opens that an edit may be for: an archive cacheN.7z, or a movie by its edits' name
typedef struct target {
  struct target *next;
  char name[MAX_NAME];
  char file[MAX_NAME + 32];  // where the game opens it
  int made;                  // written, and the game's to open
} target;

int rc_asset_nedits;
static edit *g_edits, **g_edits_end = &g_edits;
static target *g_targets;
static int g_begun;  // the game has asked for a file: no edit more
// Held while a file is made, so another thread that opens it waits for it, and one edit runs at a time. The thread that
// makes it may come back (an edit that opens a file through the game): it finds the target, not made.
static pthread_mutex_t g_lock;
static pthread_once_t g_lock_once = PTHREAD_ONCE_INIT;

static void lock_init(void) {
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&g_lock, &a);
  pthread_mutexattr_destroy(&a);
}
static void lock(void) {
  pthread_once(&g_lock_once, lock_init);
  pthread_mutex_lock(&g_lock);
}

// `name` in lower case with '/', into out (n bytes). 0 when it doesn't fit.
static int plain_name(const char *name, char *out, size_t n) {
  size_t k = strlen(name);
  if (k >= n) return 0;
  for (size_t i = 0; i <= k; i++)
    out[i] = name[i] == '\\' ? '/' : name[i] >= 'A' && name[i] <= 'Z' ? (char)(name[i] + 'a' - 'A') : name[i];
  return 1;
}

static int ends_with(const char *s, const char *end) {
  size_t n = strlen(s), k = strlen(end);
  return n >= k && !strcmp(s + n - k, end);
}

// ------------------------------------------------------------------------------------------------
// The mods' side
// ------------------------------------------------------------------------------------------------
int rc_asset_edit(const char *name, rc_asset_fn fn, void *user) {
  Dl_info lib = {0};
  const char *mod = fn && dladdr((const void *)(uintptr_t)fn, &lib) && lib.dli_fname ? lib.dli_fname : "a mod";
  if (strrchr(mod, '/')) mod = strrchr(mod, '/') + 1;
  edit *e = calloc(1, sizeof *e);
  const char *why = NULL;
  if (!name || !*name || !fn) why = "no name or no function";
  else if (!e) why = "no memory";
  else if (!plain_name(name, e->name, sizeof e->name)) why = "too long a name";
  if (!why) {
    e->fn = fn;
    e->user = user;
    e->movie = ends_with(e->name, ".gfx");
    snprintf(e->mod, sizeof e->mod, "%s", mod);
    lock();
    if (g_begun) {
      why = "too late: the game has begun to open files (an edit is registered in a mod's constructor)";
    } else {
      *g_edits_end = e;
      g_edits_end = &e->next;
      rc_asset_nedits++;
    }
    pthread_mutex_unlock(&g_lock);
  }
  if (!why) return 0;
  fprintf(stderr, "[rc] file edit refused: %s: %.*s: %s\n", mod, MAX_NAME, name ? name : "", why);
  free(e);
  return -1;
}

void rc_asset_set(rc_asset_out *out, const void *data, size_t n) {
  uint8_t *p = out && (data || !n) && n < SIZE_MAX ? malloc(n + 1) : NULL;
  if (!out) return;
  if (p) {
    if (n) memcpy(p, data, n);
    p[n] = 0;
  }
  free(out->data);
  out->data = p;
  out->n = p ? n : 0;
}

// The edits of `name`, each on the last one's result: the new version, malloc'ed, or NULL when none made one. in has a
// NUL after its n bytes.
static uint8_t *run_edits(const char *name, int movie, const char *where, const uint8_t *in, size_t n, size_t *out_n) {
  uint8_t *cur = NULL;
  for (const edit *e = g_edits; e; e = e->next) {
    if (e->movie != movie || strcmp(e->name, name)) continue;
    rc_asset_out out = {0};
    int r = e->fn(e->user, cur ? cur : in, n, &out);
    if (r == 1 && out.data && out.n) {
      fprintf(stderr, "[rc] file edit: %s: %s in %s, %zu -> %zu bytes\n", e->mod, name, where, n, out.n);
      free(cur);
      cur = out.data;
      n = out.n;
      continue;
    }
    free(out.data);
    if (!r) fprintf(stderr, "[rc] file edit: %s: %s in %s left as it is\n", e->mod, name, where);
    else
      fprintf(stderr, "[rc] file edit skipped: %s: %s in %s: %s\n", e->mod, name, where,
              r == 1 ? "it gave no new version" : "it failed");
  }
  *out_n = n;
  return cur;
}

// ------------------------------------------------------------------------------------------------
// The files
// ------------------------------------------------------------------------------------------------
// The game's own key of its archives' tables, by its name in the image: NULL when it isn't known
static const uint8_t *game_key(void) {
  static uint8_t key[32];
  static int have;
  if (!have) {
    uint64_t a = rc_addr("key_psarc_hex");
    have = a && rc_psarc_key_from_hex((const char *)(uintptr_t)RC_A(a), key) ? 1 : -1;
  }
  return have > 0 ? key : NULL;
}

// The file as the game would have opened it, from the first place that has it, malloc'ed with a NUL after it. NULL when
// none has it (the games ask for a cache2.7z that isn't there), and, with a log line, when it can't be read.
static uint8_t *game_file(const target *t, const rc_asset_source *before, int n, const char *own, size_t *len,
                          const char **from) {
  int opened = 0;
  for (int i = 0; i <= n; i++) {
    const rc_asset_source s = i < n ? before[i] : (rc_asset_source){own, t->name};
    rc_psarc *a = rc_psarc_open(s.archive, game_key());
    if (i == n) opened = a != NULL;
    int f = a ? rc_psarc_find(a, s.name) : -1;
    uint8_t *d = f >= 0 ? rc_psarc_read(a, f, len) : NULL;
    rc_psarc_close(a);
    *from = s.archive;
    if (d) return d;
    if (f >= 0) {
      fprintf(stderr, "[rc] file edits: %s can't be read from %s: the game's own, without edits\n", t->name, s.archive);
      return NULL;
    }
  }
  if (!opened) fprintf(stderr, "[rc] file edits: no %s to be read from %s: the game's own, without edits\n", t->name, own);
  return NULL;
}

// The archive with the edits of the files in it made; NULL when it has none of them, none changed or it can't be made
static uint8_t *edit_archive(const char *name, const uint8_t *in, size_t n, size_t *out_n) {
  char why[128] = "";
  uint8_t *out = NULL, **data = calloc((size_t)rc_asset_nedits, sizeof *data);
  size_t *lens = calloc((size_t)rc_asset_nedits, sizeof *lens);
  int *files = calloc((size_t)rc_asset_nedits, sizeof *files), nc = 0;
  rc_7z *z = rc_7z_open(in, n, why, sizeof why);
  if (!z) fprintf(stderr, "[rc] file edits: %s: %s: the game's own, without edits\n", name, why);
  if (!z || !data || !lens || !files) goto done;
  for (const edit *e = g_edits; e; e = e->next) {
    const edit *first = g_edits;  // each file once, with all of its edits
    while (first->movie || strcmp(first->name, e->name)) {
      if (first == e) break;
      first = first->next;
    }
    int f = e->movie || first != e ? -1 : rc_7z_find(z, e->name);
    if (f < 0) continue;
    size_t len = 0;
    uint8_t *d = rc_7z_read(z, f, &len);
    if (d && len) {
      if ((data[nc] = run_edits(e->name, 0, name, d, len, &lens[nc]))) files[nc++] = f;
    } else {
      fprintf(stderr, "[rc] file edits: %s in %s %s: its edits are skipped\n", e->name, name,
              d ? "is empty" : "can't be read");
    }
    free(d);
  }
  if (nc && !(out = rc_7z_rewrite(z, nc, files, (const uint8_t *const *)data, lens, out_n)))
    fprintf(stderr, "[rc] file edits: %s can't be packed again: the game's own, without edits\n", name);
done:
  for (int i = 0; i < nc; i++) free(data[i]);
  rc_7z_close(z);
  free(data);
  free(lens);
  free(files);
  return out;
}

// What an earlier run left, so that nothing looks current that isn't
static void remove_old(void) {
  DIR *d = opendir(FOLDER);
  if (!d) return;
  for (struct dirent *e; (e = readdir(d));) {
    char p[sizeof FOLDER + 1 + sizeof e->d_name];
    if (strncmp(e->d_name, PREFIX, sizeof PREFIX - 1) ||
        !(ends_with(e->d_name, ".7z") || ends_with(e->d_name, ".gfx") || ends_with(e->d_name, ".part")))
      continue;
    snprintf(p, sizeof p, "%s/%s", FOLDER, e->d_name);
    unlink(p);
  }
  closedir(d);
}

static int write_file(const char *path, const uint8_t *data, size_t n) {
  char part[MAX_NAME + 40];
  mkdir(FOLDER, 0755);
  snprintf(part, sizeof part, "%s.part", path);
  FILE *f = fopen(part, "wb");
  int ok = f && fwrite(data, 1, n, f) == n;
  if (f && fclose(f)) ok = 0;
  if (ok && !rename(part, path)) return 1;
  unlink(part);
  return 0;
}

static void make(target *t, int movie, const rc_asset_source *before, int nbefore) {
  size_t n = 0, out_n = 0;
  const char *from;
  uint8_t *in = game_file(t, before, nbefore, movie ? "static.psarc" : "cache.psarc", &n, &from), *out = NULL;
  if (in) out = movie ? run_edits(t->name, 1, from, in, n, &out_n) : edit_archive(t->name, in, n, &out_n);
  if (out) {
    char file[MAX_NAME], path[MAX_NAME + 32];
    snprintf(file, sizeof file, "%s", t->name);
    for (char *p = file; *p; p++)
      if (*p == '/') *p = '-';
    snprintf(path, sizeof path, "%s/%s%s", FOLDER, PREFIX, file);
    snprintf(t->file, sizeof t->file, "%s%s%s", GAME_FOLDER, PREFIX, file);
    t->made = write_file(path, out, out_n);
    fprintf(stderr, "[rc] file edits: %s, from %s: %s %s\n", t->name, from, path,
            t->made ? "written for the game" : "can't be written: the game's own, without edits");
  }
  free(out);
  free(in);
}

// The name of the target `path` is: an archive while there is an edit of a file in one, or a movie with an edit, by its
// name at the path's end (the game opens data\gfxassets\views\<name>.gfx). NULL for any other file, and for the
// overlay's own names (patchupdate/) and the names of what is made here, which the Mac's hook opens through the hook
// point again.
static const char *target_of(const char *path, char *buf, size_t n, int *movie) {
  if (!plain_name(path, buf, n) || !strncmp(buf, "patchupdate/", 12) || strstr(buf, "mod-edits"))
    return NULL;
  *movie = ends_with(buf, ".gfx");
  if (!*movie) {
    const char *p = buf + 5;
    if (strncmp(buf, "cache", 5) || *p < '0' || *p > '9') return NULL;
    while (*p >= '0' && *p <= '9') p++;
    if (strcmp(p, ".7z")) return NULL;
  }
  for (const edit *e = g_edits; e; e = e->next) {
    if (e->movie != *movie) continue;
    if (!*movie) return buf;
    if (!ends_with(buf, e->name)) continue;
    size_t at = strlen(buf) - strlen(e->name);
    if (!at || buf[at - 1] == '/') return e->name;
  }
  return NULL;
}

const char *rc_asset_file(const char *path, const rc_asset_source *before, int n) {
  char buf[512];
  int movie = 0;
  const char *name = rc_asset_nedits && path ? target_of(path, buf, sizeof buf, &movie) : NULL;
  if (!name || strlen(name) >= MAX_NAME) return NULL;
  lock();
  if (!g_begun) {
    g_begun = 1;
    remove_old();
  }
  target *t = g_targets;
  while (t && strcmp(t->name, name)) t = t->next;
  if (!t && (t = calloc(1, sizeof *t))) {
    snprintf(t->name, sizeof t->name, "%s", name);
    t->next = g_targets;
    g_targets = t;
    make(t, movie, before, n);
  }
  const char *file = t && t->made ? t->file : NULL;  // (a target is never freed)
  pthread_mutex_unlock(&g_lock);
  return file;
}

void rc_asset_unopened(const char *file) {
  lock();
  for (target *t = g_targets; t; t = t->next)
    if (t->file == file && t->made) {
      t->made = 0;
      fprintf(stderr, "[rc] file edits: the game can't open %s: its own %s, without edits\n", file, t->name);
    }
  pthread_mutex_unlock(&g_lock);
}
