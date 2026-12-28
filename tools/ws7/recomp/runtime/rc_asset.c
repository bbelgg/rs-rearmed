// Edits of the game's own data files (rc_asset.h): the edits, and the files made with them. The game gets them by two
// routes.
//
// By name: the game opens the archives inside cache.psarc (cache0.7z ... cache8.7z) and static.psarc's movies by name through
// FrontEnd_OpenFile. At the first open of one an edit is for, the version the game would have had is read from its
// archive (rc_psarc.c), the edits are run on it, or on the files in it (rc_7z.c), and the result is written in the
// game's folder, where the game opens files from disk by the two routes rearmed-mods found:
//   - the Mac game (Linux too): a path from the game's folder, mod-edits/<name>;
//   - Learn & Play: its update folder, as the game itself names the overlay's archive there, Update/mod-edits-<name>,
//     which is c:\rocksmith2014\update\mod-edits-<name> to the game.
// A movie's folders are part of its name there, with '-' for '/'. A file is written as <name>.part and renamed, so one
// that is there is whole. Those of an earlier run are removed before the first is made. Nothing else reads them, and
// the installs' copy of the game files (gamefiles.py) leaves files it didn't copy alone.
//
// In the archive: the game opens every .psarc as a file (rc_file.h) and finds what is in it by its table of contents.
// At the first open of one, or the first question of its size, the edits of the files in it are run, and what the game
// then reads is the archive with a new table and those files (rc_psarc_edit): made in memory, the rest read from the
// archive as the game asks for it, nothing written. This is asked before the mods' own files (rc_file_provide_first), so
// an archive a mod serves, or the players' scene, is edited as it is served. A scene is a file of a .7z in an archive
// (base/game_split.psarc has gamexblocks/games/game_split.xblock.7z), and those are looked into too.
#include "rc_asset_int.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_7z.h"
#include "rc_file.h"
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
  int movie;            // a name that ends in .gfx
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

// An archive the game opens as a file, once asked for: with its edits, or as the game has it (new NULL)
typedef struct archive {
  struct archive *next;
  rc_psarc_new *new;
  rc_file_info was, info;  // the size and date of the one under it, and of this
  char name[MAX_NAME];     // from the game's folder, in lower case: audio.psarc, base/game_split.psarc
} archive;

int rc_asset_nedits;
static edit *g_edits, **g_edits_end = &g_edits;
static target *g_targets;
static archive *g_archives;
static int g_begun;   // the game has asked for a file: no edit more
static int g_loaded;  // the mods have loaded: archives are served from the first edit on
static int g_serving;
// This thread is making a file: what it opens is as if there were no edits
static __thread int g_making;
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

static int is_cache_7z(const char *name) {  // cacheN.7z, in lower case
  const char *p = name + 5;
  if (strncmp(name, "cache", 5) || *p < '0' || *p > '9') return 0;
  while (*p >= '0' && *p <= '9') p++;
  return !strcmp(p, ".7z");
}

static int ends_with(const char *s, const char *end) {
  size_t n = strlen(s), k = strlen(end);
  return n >= k && !strcmp(s + n - k, end);
}

static void serve(void);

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
      serve();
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

// The 7z with the edits of the files in it made; NULL when it has none of them, none changed or it can't be made
static uint8_t *edit_7z(const char *name, const uint8_t *in, size_t n, size_t *out_n) {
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

// The game asks for its first file: the edits are what they are
static void begin(void) {
  if (g_begun) return;
  g_begun = 1;
  remove_old();
}

static void make(target *t, int movie, const rc_asset_source *before, int nbefore) {
  size_t n = 0, out_n = 0;
  const char *from;
  uint8_t *in = game_file(t, before, nbefore, movie ? "static.psarc" : "cache.psarc", &n, &from), *out = NULL;
  if (in) out = movie ? run_edits(t->name, 1, from, in, n, &out_n) : edit_7z(t->name, in, n, &out_n);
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
  if (!*movie && !is_cache_7z(buf)) return NULL;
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
  const char *name = rc_asset_nedits && path && !g_making ? target_of(path, buf, sizeof buf, &movie) : NULL;
  if (!name || strlen(name) >= MAX_NAME) return NULL;
  lock();
  begin();
  target *t = g_targets;
  while (t && strcmp(t->name, name)) t = t->next;
  if (!t && (t = calloc(1, sizeof *t))) {
    snprintf(t->name, sizeof t->name, "%s", name);
    t->next = g_targets;
    g_targets = t;
    g_making = 1;
    make(t, movie, before, n);
    g_making = 0;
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

// ------------------------------------------------------------------------------------------------
// The archives
// ------------------------------------------------------------------------------------------------
#define OVERLAY "update/patcharchives.psarc"
#define OVERLAY_PLAYERS "players/"  // the overlay's files for players 3 and 4 (tools/play-native/cache_overlay.py)

static int is_here(const char *dir) {  // the game's folder, where the game runs
  struct stat a, b;
  return !stat(dir, &a) && !stat(".", &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

// The name of the archive `path` is (absolute, as rc_file.h has them): a .psarc in the game's folder or in a folder
// there, but the DLC, whose files belong to songs and may be thousands, and cache.psarc, which has the cacheN.7z alone,
// edited by name. 0 for any other file.
static int own_archive(const char *path, char *name, size_t n) {
  char dir[1024];
  const size_t len = strlen(path);
  if (len < 7 || len >= sizeof dir || strcasecmp(path + len - 6, ".psarc")) return 0;
  memcpy(dir, path, len + 1);
  char *file = strrchr(dir, '/');
  if (!file || file == dir) return 0;
  *file++ = 0;
  if (is_here(dir)) return plain_name(file, name, n) && strcmp(name, "cache.psarc");
  char *folder = strrchr(dir, '/');
  if (!folder || folder == dir || !strcasecmp(folder, "/dlc")) return 0;
  *folder++ = 0;
  return is_here(dir) && plain_name(path + (folder - dir), name, n);
}

// The files of an archive that changed
typedef struct {
  int n, cap, *files;
  uint8_t **data;
  size_t *lens;
} changes;

// data, the changes' from here on, is the file's new version. (Without memory the file stays as it is.)
static void change(changes *c, int file, uint8_t *data, size_t len) {
  int i = 0;
  while (i < c->n && c->files[i] != file) i++;
  if (i == c->cap) {
    const int cap = c->cap ? c->cap * 2 : 8;
    int *f = realloc(c->files, (size_t)cap * sizeof *f);
    if (f) c->files = f;
    uint8_t **d = realloc(c->data, (size_t)cap * sizeof *d);
    if (d) c->data = d;
    size_t *l = realloc(c->lens, (size_t)cap * sizeof *l);
    if (l) c->lens = l;
    if (!f || !d || !l) {
      free(data);
      return;
    }
    c->cap = cap;
  }
  if (i == c->n) c->n++;
  else free(c->data[i]);
  c->files[i] = file;
  c->data[i] = data;
  c->lens[i] = len;
}

// The edits of the file `file` of the archive, whose edits' name is `name`
static void edit_file(const rc_psarc *a, const char *where, int file, const char *name, int movie, changes *c) {
  size_t n = 0, out_n = 0;
  uint8_t *in = file < 0 ? NULL : rc_psarc_read(a, file, &n), *out = in ? run_edits(name, movie, where, in, n, &out_n) : NULL;
  if (file >= 0 && !in) fprintf(stderr, "[rc] file edits: %s in %s can't be read: its edits are skipped\n", name, where);
  free(in);
  if (out) change(c, file, out, out_n);
}

static void edit_files(const rc_psarc *a, const char *where, changes *c) {
  const int overlay = !strcmp(where, OVERLAY);
  int others = 0;  // edits of anything but a movie
  for (const edit *e = g_edits; e; e = e->next) {
    const edit *first = g_edits;  // each file once, with all of its edits
    while (strcmp(first->name, e->name)) first = first->next;
    others |= !e->movie;
    // (the movies of these two and the cacheN.7z are opened by name, with their edits: rc_asset_file)
    if (first != e || is_cache_7z(e->name) || (e->movie && (overlay || !strcmp(where, "static.psarc")))) continue;
    edit_file(a, where, rc_psarc_find(a, e->name), e->name, e->movie, c);
    if (overlay) {
      char players[sizeof OVERLAY_PLAYERS + MAX_NAME];
      snprintf(players, sizeof players, OVERLAY_PLAYERS "%s", e->name);
      edit_file(a, where, rc_psarc_find(a, players), e->name, e->movie, c);
    }
  }
  for (int f = 0; others && f < rc_psarc_files(a); f++) {
    char name[MAX_NAME], in[2 * MAX_NAME + 1];
    if (!plain_name(rc_psarc_name(a, f), name, sizeof name) || !ends_with(name, ".7z")) continue;
    const char *base = strrchr(name, '/') ? strrchr(name, '/') + 1 : name;
    if (is_cache_7z(base)) continue;
    size_t n = 0, out_n = 0;
    int was = 0;
    while (was < c->n && c->files[was] != f) was++;
    uint8_t *own = was < c->n ? NULL : rc_psarc_read(a, f, &n), *data = was < c->n ? c->data[was] : own;
    if (was < c->n) n = c->lens[was];
    snprintf(in, sizeof in, "%s/%s", where, base);
    if (!data) fprintf(stderr, "[rc] file edits: %s can't be read: the game's own, without edits\n", in);
    uint8_t *out = data ? edit_7z(in, data, n, &out_n) : NULL;
    free(own);
    if (out) change(c, f, out, out_n);
  }
}

// `path` as it is without edits: a mod's that serves it, else the file. Its size and date in *info.
static int open_under(const char *path, rc_file_info *info) {
  struct stat st;
  g_making = 1;
  int fd = rc_file_open(path, O_RDONLY | O_CLOEXEC);
  g_making = 0;
  if (fd < 0) return -1;
  if (rc_file_fstat(fd, &st) || !S_ISREG(st.st_mode)) {
    rc_file_close(fd);
    return -1;
  }
  *info = (rc_file_info){st.st_size, st.st_mtime};
  return fd;
}

static void make_archive(archive *v, const char *path) {
  changes c = {0};
  rc_psarc *a = rc_psarc_open(path, game_key());
  if (a) edit_files(a, v->name, &c);
  else fprintf(stderr, "[rc] file edits: %s can't be read: the game's own, without edits\n", v->name);
  if (c.n) {
    v->new = rc_psarc_edit(a, c.n, c.files, (const uint8_t *const *)c.data, c.lens, game_key());
    if (v->new) {
      v->info = (rc_file_info){rc_psarc_new_size(v->new), v->was.mtime};
      fprintf(stderr, "[rc] file edits: %s: served to the game with %d file%s changed, %lld -> %lld bytes\n", v->name,
              c.n, c.n == 1 ? "" : "s", (long long)v->was.size, (long long)v->info.size);
    } else {
      fprintf(stderr, "[rc] file edits: %s can't be made again: the game's own, without edits\n", v->name);
    }
  }
  for (int i = 0; i < c.n; i++) free(c.data[i]);
  free(c.files);
  free(c.data);
  free(c.lens);
  rc_psarc_close(a);
}

// The archive `path` is, when it has edits: made the first time it is asked for, and kept for the run
static const archive *archive_of(const char *path) {
  char name[MAX_NAME];
  if (g_making || !own_archive(path, name, sizeof name)) return NULL;
  lock();
  archive *v = g_archives;
  while (v && strcmp(v->name, name)) v = v->next;
  rc_file_info was;
  int fd = v ? -1 : open_under(path, &was);
  if (fd >= 0) {  // (one that isn't there is asked for again)
    rc_file_close(fd);
    begin();
    if ((v = calloc(1, sizeof *v))) {
      snprintf(v->name, sizeof v->name, "%s", name);
      v->was = was;
      g_making = 1;
      make_archive(v, path);
      g_making = 0;
      v->next = g_archives;
      g_archives = v;
    }
  }
  pthread_mutex_unlock(&g_lock);
  return v && v->new ? v : NULL;
}

// --- the file provider (rc_file.h)
typedef struct {
  const archive *v;
  int fd;  // the archive under it
} opened;

// The archive under v, open; -1 when it isn't there or has changed since v was made (*changed)
static int open_unchanged(const archive *v, const char *path, int *changed) {
  rc_file_info now;
  int fd = open_under(path, &now);
  *changed = fd >= 0 && (now.size != v->was.size || now.mtime != v->was.mtime);
  if (!*changed) return fd;
  rc_file_close(fd);
  return -1;
}

static void *a_open(void *user, const char *path, rc_file_info *info) {
  (void)user;
  const int errno_was = errno;
  const archive *v = archive_of(path);
  opened *o = v ? malloc(sizeof *o) : NULL;
  if (o) {
    int changed;
    *o = (opened){v, open_unchanged(v, path, &changed)};
    if (o->fd >= 0) {
      *info = v->info;
      return o;
    }
    if (changed) fprintf(stderr, "[rc] file edits: %s has changed: as it is now, without edits\n", v->name);
    free(o);
  }
  errno = errno_was;
  return NULL;
}

static int64_t a_read(void *user, void *file, void *buf, uint64_t n, int64_t off) {
  (void)user;
  const opened *o = file;
  return rc_psarc_new_read(o->v->new, o->fd, buf, n, off);
}

static void a_close(void *user, void *file) {
  (void)user;
  rc_file_close(((opened *)file)->fd);
  free(file);
}

static int a_stat(void *user, const char *path, rc_file_info *info) {
  (void)user;
  const int errno_was = errno;
  const archive *v = archive_of(path);
  int changed, fd = v ? open_unchanged(v, path, &changed) : -1;  // (as a_open has it: the size is that of what opens)
  if (fd >= 0) {
    rc_file_close(fd);
    *info = v->info;
  }
  errno = errno_was;
  return fd >= 0;
}

// Under the lock (rc_asset_edit) or before the game runs
static void serve(void) {
  static const rc_file_provider p = {.open = a_open, .read = a_read, .close = a_close, .stat = a_stat};
  if (!g_loaded || g_serving || !rc_asset_nedits) return;
  g_serving = 1;
  rc_file_provide_first(&p);
}

void rc_asset_mods_loaded(void) {
  lock();
  g_loaded = 1;
  serve();
  pthread_mutex_unlock(&g_lock);
}
