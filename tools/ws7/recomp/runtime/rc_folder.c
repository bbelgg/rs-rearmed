// A name in a folder whatever its letter case (rc_folder.h). Both games ask for files under names in other capitals
// than the disk's, and for files that aren't there: thousands of times while a library of songs is mounted. On Linux,
// whose file systems tell case apart, each of these questions takes all the names of the folder. The Mac game's layer
// (linux/darwin/dw_file.c) and Learn & Play's (win-x86/shims/win32_kfile.c) ask it here.
//
// The names of the last folders asked about are kept, in a table by their hash. An answer from it is the one that
// reading the folder again would give:
//   - Every question first asks for the folder's times. A name added, removed or renamed in it, by anyone, sets them,
//     and the folder is read again.
//   - A folder that changed less than SETTLED_S ago is read and not kept: two changes in a row can leave the same
//     time (FAT's are 2 s apart), and the second one would not be seen.
//   - Nothing is kept for longer than KEEP_S, as not every file system sets a folder's times (some in a program: FUSE),
//     and over a network a system may give out old times for a second or more.
//   - What the game itself does to a folder counts at once, wherever the folder is: rc_folder_forget.
// The file system is asked with no lock held: a slow folder holds up the thread that asks for it, and no other.
//
// RS_FOLDER_CACHE=0 reads the folder for every question, as before. RS_FILE_LOG=1 logs each folder whose names are
// kept ([rc] file:).
#include "rc_folder.h"

#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#define SETTLED_S 3
#define KEEP_S 2
#define FOLDERS 16

typedef struct folder {
  struct stat st;  // as it was before its names were read
  time_t read;     // when that was, on the monotonic clock
  unsigned era;    // and in which era
  unsigned used;   // the question that asked for it last
  char *names;     // one after the other, each with its 0
  uint32_t *slot;  // where in names each begins, plus 1 (0: free), by its hash
  uint32_t mask;
} folder;
static folder kept[FOLDERS];  // names 0: free
static unsigned questions;
static atomic_uint era;  // a new one begins with each rc_folder_forget
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static int env_is(const char *name, int dflt) {
  const char *e = getenv(name);
  return e && *e ? *e != '0' : dflt;
}

static uint32_t hash(const char *s) {
  uint32_t h = 2166136261u;  // FNV-1a
  for (; *s; s++) h = (h ^ (uint32_t)tolower((unsigned char)*s)) * 16777619u;
  return h;
}

// The slot of a name: the one that has it, or the free one where it belongs
static uint32_t *slot_of(const folder *f, const char *name) {
  uint32_t i = hash(name) & f->mask;
  while (f->slot[i] && strcasecmp(f->names + f->slot[i] - 1, name)) i = (i + 1) & f->mask;
  return &f->slot[i];
}

static int find_kept(const folder *f, char *name) {
  uint32_t at = *slot_of(f, name);
  if (at) strcpy(name, f->names + at - 1);
  return at != 0;
}

// The folder's names into f. 0 when it can't be read, or there is no memory for them
static int read_names(const char *dir, folder *f) {
  DIR *d = opendir(dir);
  if (!d) return 0;
  size_t len = 0, cap = 0;
  uint32_t n = 0;
  int ok = 1;
  for (const struct dirent *e; (e = readdir(d));) {
    size_t k = strlen(e->d_name) + 1;
    if (len + k > cap) {
      cap = cap ? 2 * cap : 4096;
      char *p = cap < UINT32_MAX ? realloc(f->names, cap) : 0;
      if (!p) {
        ok = 0;
        break;
      }
      f->names = p;
    }
    memcpy(f->names + len, e->d_name, k);
    len += k;
    n++;
  }
  closedir(d);
  uint32_t slots = 16;
  while (slots < 2 * n) slots *= 2;
  f->mask = slots - 1;
  if (!ok || !f->names || !(f->slot = calloc(slots, sizeof *f->slot))) return 0;
  for (size_t at = 0; at < len; at += strlen(f->names + at) + 1) {
    uint32_t *s = slot_of(f, f->names + at);
    if (!*s || strcmp(f->names + at, f->names + *s - 1) < 0) *s = (uint32_t)at + 1;
  }
  if (env_is("RS_FILE_LOG", 0)) fprintf(stderr, "[rc] file: the %u names of \"%s\" kept\n", n, dir);
  return 1;
}

static void drop(folder *f) {
  free(f->names);
  free(f->slot);
  *f = (folder){0};
}

// The question asked of the folder itself
static int find_there(const char *dir, char *name) {
  DIR *d = opendir(dir);
  if (!d) return 0;
  char best[NAME_MAX + 1];
  int found = 0;
  for (const struct dirent *e; (e = readdir(d));)
    if (!strcasecmp(e->d_name, name) && (!found || strcmp(e->d_name, best) < 0)) strcpy(best, e->d_name), found = 1;
  closedir(d);
  if (found) strcpy(name, best);
  return found;
}

static int same_folder(const struct stat *a, const struct stat *b) {
  return a->st_ino == b->st_ino && a->st_dev == b->st_dev;
}

void rc_folder_forget(void) { atomic_fetch_add(&era, 1); }

int rc_folder_find(const char *dir, char *name) {
  static int on = -1;
  if (on < 0) on = env_is("RS_FOLDER_CACHE", 1);
  unsigned asked_in = atomic_load(&era);
  struct stat st;
  if (!on || stat(dir, &st)) return find_there(dir, name);
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  pthread_mutex_lock(&mu);
  folder *f = 0;
  for (int i = 0; i < FOLDERS && !f; i++)
    if (kept[i].names && same_folder(&kept[i].st, &st)) f = &kept[i];
  int fresh = f && f->st.st_mtime == st.st_mtime && f->st.st_ctime == st.st_ctime && t.tv_sec - f->read < KEEP_S &&
              f->era == asked_in;
  int found = fresh && find_kept(f, name);
  if (fresh) f->used = ++questions;
  pthread_mutex_unlock(&mu);
  if (fresh) return found;

  // (a time still to come, by another system's clock, is not settled either)
  time_t now = time(0);
  folder new = {.st = st, .read = t.tv_sec, .era = asked_in};
  if (now - st.st_mtime < SETTLED_S || now - st.st_ctime < SETTLED_S || !read_names(dir, &new)) {
    drop(&new);
    return find_there(dir, name);
  }
  found = find_kept(&new, name);
  pthread_mutex_lock(&mu);
  f = &kept[0];
  for (int i = 0; i < FOLDERS; i++) {
    if (kept[i].names && same_folder(&kept[i].st, &st)) {
      f = &kept[i];
      break;
    }
    if (kept[i].used < f->used) f = &kept[i];
  }
  folder old = *f;
  new.used = ++questions;
  *f = new;
  pthread_mutex_unlock(&mu);
  drop(&old);
  return found;
}
