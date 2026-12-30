// Override module `archive`: a file looked for in all that is mounted, natively, in the Mac game on Linux.
//
// The game's files are one tree of file systems: the game's folder and an archive for each song, all of them at its
// root. For each file it opens the game asks every one of them in turn, and while a library of songs is mounted it opens
// several for each song: the work grows with the square of their number.
//   - An archive copies the path, puts it in small letters, turns its backslashes, takes its MD5 from the table of paths,
//     under that table's lock, and looks for the MD5 in its table of contents. But all of them are asked for the same
//     path. Here the MD5 is made once, by the game's own functions, and an archive only looks into its table.
//   - Before it asks the first one, the game copies the set of all of them, a block of memory and a reference for each,
//     puts them in a list and sorts that by priority. Here the set is read where it is, under the lock the game holds
//     meanwhile, and the highest priority is asked first, then the next. Where two of one priority have the file, the
//     game takes the last one of its sorted list, whose order no rule gives: then the list is sorted by the game's sort.
// (Learn & Play's are another table and other functions.)
//
// RS_NATIVE_ARCHIVES=0: on x86-64 the game's own code (linux/src/patch.c leaves it as it is). On arm64, where that isn't
// in the program beside these, the MD5 is made for every archive and every list is sorted, as the game does.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "rc_ov.h"

#define LONGEST 512  // a path kept; a longer one is made anew each time
typedef struct {
  size_t size;  // with its 0; 0: none kept
  char path[LONGEST];
  uint8_t md5[16];
} asked;
static __thread asked t_last[2];  // as an archive wants it: as it is, and in small letters

static int keeps(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_NATIVE_ARCHIVES");
    on = !(e && *e == '0');
  }
  return on;
}

// The MD5 an archive has a path under, by the game's own functions
static int path_md5_of(const char *path, size_t size, int small, uint8_t *md5) {
  char room[LONGEST], *s = size <= sizeof room ? room : malloc(size);
  if (!s) return 0;
  memcpy(s, path, size);
  if (small) OV_GUEST(path_fold, (uint64_t)(uintptr_t)s);
  for (char *p = s; *p; p++)
    if (*p == '\\') *p = '/';
  uint8_t *object = NULL;
  OV_GUEST(path_md5, (uint64_t)(uintptr_t)&object, (uint64_t)(uintptr_t)s);
  if (object) {
    memcpy(md5, object + RC_OFF(path_obj_md5), 16);
    OV_GUEST(path_release, (uint64_t)(uintptr_t)object);
  }
  if (s != room) free(s);
  return object != NULL;
}

// An archive's table of contents, 0 until it is read, which another thread may do meanwhile
static const uint8_t *contents_of(const uint8_t *archive) {
  return __atomic_load_n((const uint8_t *const *)(archive + RC_OFF(archive_contents)), __ATOMIC_ACQUIRE);
}
// The archive's files: buckets by the sum of the MD5's four words, each a list of {next, MD5, the file's entry}
static uint64_t entry_of(const uint8_t *files, const uint8_t *md5) {
  const uint64_t *first = *(const uint64_t *const *)files, *end = *(const uint64_t *const *)(files + 8);
  uint32_t w[4];
  memcpy(w, md5, 16);
  uint64_t sum = (uint64_t)w[0] + w[1] + w[2] + w[3];
  for (const uint8_t *node = (const uint8_t *)(uintptr_t)first[sum % (uint64_t)(end - first)]; node;
       node = *(const uint8_t *const *)node)
    if (!memcmp(node + 8, md5, 16)) return *(const uint64_t *)(node + 0x18);
  return 0;
}

// The MD5 an archive has the path under, in md5. A thread keeps the ones of the path it asked for last
static int path_md5_kept(const char *path, int small, uint8_t *md5) {
  asked *last = &t_last[small];
  size_t size = strlen(path) + 1;
  if (size > LONGEST || !keeps()) return path_md5_of(path, size, small, md5);
  if (last->size != size || memcmp(last->path, path, size)) {
    last->size = 0;
    if (!path_md5_of(path, size, small, last->md5)) return 0;
    memcpy(last->path, path, size);
    last->size = size;
  }
  memcpy(md5, last->md5, 16);
  return 1;
}

void RC_FN(archive_find)(rc_ctx *c) {
  OV_ARGS_OF(archive_find, a, c);
  const uint8_t *archive = OV_PTR(a, uint8_t), *contents = contents_of(archive);
  const char *path = OV_PTR(a, const char);
  uint8_t md5[16];
  uint64_t entry = 0;
  if (contents && path_md5_kept(path, contents[RC_OFF(archive_flags)] & 1, md5))
    entry = entry_of(archive + RC_OFF(archive_files), md5);
  __atomic_thread_fence(__ATOMIC_ACQUIRE);  // (what the game reads next is read after this, as on x86)
  OV_RET_U64(c, entry);
}

// --- all that is mounted ---------------------------------------------------------------------------------------------
// One of them and the path from where it is mounted: as the game's list has it
typedef struct {
  const uint8_t *fs;
  const char *path;
} place;
typedef struct {
  size_t n, room;
  place *at;
  uint32_t *priority;
} places;
static __thread places t_spare;  // the room of the question before, for the next one

static int is_archive(const uint8_t *fs) { return *(const uint64_t *)fs == RC_GA(archive_vtable); }
static uint32_t priority_of(const uint8_t *fs) {
  if (is_archive(fs)) return *(const uint32_t *)(fs + RC_OFF(archive_priority));
  return (uint32_t)OV_VCALL(fs, RC_OFF(fs_priority_slot));
}

static void put(places *p, const uint8_t *fs, const char *path) {
  if (p->n == p->room) {
    p->room = p->room ? 2 * p->room : 256;
    p->at = realloc(p->at, p->room * sizeof *p->at);
    p->priority = realloc(p->priority, p->room * sizeof *p->priority);
    if (!p->at || !p->priority) abort();
  }
  p->at[p->n] = (place){fs, path};
  p->priority[p->n++] = priority_of(fs);
}

// All that is mounted at the tree's root and at each folder of the path, in the order the game puts them in its list
static places all_for(const uint8_t *files, const char *path) {
  places p = t_spare;
  t_spare = (places){0};  // (one of them may be such a tree itself, and ask for a list of its own)
  p.n = 0;
  uint64_t part = 0;  // a folder's name, as the game's reference to it
  const uint8_t *folder = files + RC_OFF(files_root);
  do {
    if (*path) {
      const uint8_t *here = folder + RC_OFF(files_here);
      uint64_t *const *slot = *(uint64_t *const *const *)here, *const *end = *(uint64_t *const *const *)(here + 8);
      for (; slot < end; slot++)
        for (const uint64_t *node = *slot; node; node = (const uint64_t *)(uintptr_t)*node)
          put(&p, (const uint8_t *)(uintptr_t)node[1], path);
    }
    if (!(uint8_t)OV_GUEST(files_next_part, (uint64_t)(uintptr_t)&path, (uint64_t)(uintptr_t)&part)) break;
    folder = (const uint8_t *)(uintptr_t)OV_GUEST(files_child, (uint64_t)(uintptr_t)folder, (uint64_t)(uintptr_t)&part);
  } while (folder);
  if (part) OV_GUEST(path_release, part);
  return p;
}
static void done_with(places *p) {
  if (t_spare.at) {
    free(p->at);
    free(p->priority);
  } else {
    t_spare = *p;
  }
}

// Has it the file? For one question: the MD5s of its path
typedef struct {
  const char *path;
  uint8_t made[2], md5[2][16];
} wanted;
static int has(const place *p, wanted *w) {
  if (!is_archive(p->fs))
    return (uint8_t)OV_VCALL(p->fs, RC_OFF(fs_exists_slot), (uint64_t)(uintptr_t)p->path) != 0;
  const uint8_t *contents = contents_of(p->fs);
  if (!contents) return 0;
  int small = contents[RC_OFF(archive_flags)] & 1;
  if (w->path != p->path) *w = (wanted){.path = p->path};
  if (!w->made[small]) {
    if (!path_md5_kept(p->path, small, w->md5[small])) return 0;
    w->made[small] = (uint8_t)keeps();
  }
  return entry_of(p->fs + RC_OFF(archive_files), w->md5[small]) != 0;
}

// The next priority below `above`; 0: there is none
static int next_priority(const places *p, uint64_t above, uint64_t *next) {
  int any = 0;
  uint32_t most = 0;
  for (size_t i = 0; i < p->n; i++)
    if (p->priority[i] < above && (!any || p->priority[i] > most)) most = p->priority[i], any = 1;
  *next = most;
  return any;
}

// The list sorted by priority as the game sorts it: its std::sort's first half, which leaves every one no more than 16
// places from its own, then the insertion that ends it
static void sorted(places *p) {
  uint64_t deep = 0;
  for (size_t n = p->n; n > 1; n >>= 1) deep += 2;
  OV_GUEST(files_sort, (uint64_t)(uintptr_t)p->at, (uint64_t)(uintptr_t)(p->at + p->n), deep, RC_GA(files_before));
  for (size_t i = 0; i < p->n; i++) p->priority[i] = priority_of(p->at[i].fs);
  for (size_t i = 1; i < p->n; i++) {
    place one = p->at[i];
    uint32_t its = p->priority[i];
    size_t k = i;
    for (; k && its > p->priority[k - 1]; k--) p->at[k] = p->at[k - 1], p->priority[k] = p->priority[k - 1];
    p->at[k] = one, p->priority[k] = its;
  }
}

// The one the game takes the file from: of the highest priority that has it; NULL: none has it
static const place *first_with(places *p, int which) {
  wanted w = {0};
  if (!keeps()) sorted(p);
  uint64_t level = 1ull << 32;
  while (next_priority(p, level, &level)) {
    for (int in_order = !keeps();; in_order = 1) {
      const place *found = NULL;
      int n = 0;
      for (size_t i = 0; i < p->n; i++) {
        if (p->priority[i] != level || !has(&p->at[i], &w)) continue;
        found = &p->at[i], n++;
        if (!which) return found;  // (that there is one is all that was asked)
      }
      if (!n) break;
      if (n == 1 || in_order) return found;
      sorted(p);
    }
  }
  return NULL;
}

static pthread_mutex_t *files_locked(const uint8_t *files) {  // by the game's protocol, as path_lock (mods/mods.c)
  uint8_t *m = *(uint8_t *const *)(files + RC_OFF(files_lock));
  pthread_mutex_lock((pthread_mutex_t *)m);
  *(pthread_t *)(m + RC_OFF(rmutex_owner)) = pthread_self();
  (*(int *)(m + RC_OFF(rmutex_depth)))++;
  return (pthread_mutex_t *)m;
}
static void files_unlocked(pthread_mutex_t *m) {
  (*(int *)((uint8_t *)m + RC_OFF(rmutex_depth)))--;
  pthread_mutex_unlock(m);
}

void RC_FN(files_exists)(rc_ctx *c) {
  OV_ARGS_OF(files_exists, a, c);
  const uint8_t *files = OV_PTR(a, const uint8_t);
  const char *path = OV_PTR(a, const char);
  pthread_mutex_t *m = files_locked(files);
  places p = all_for(files, path);
  int found = first_with(&p, 0) != NULL;
  done_with(&p);
  files_unlocked(m);
  OV_RET_I32(c, found);
}

void RC_FN(files_open)(rc_ctx *c) {
  OV_ARGS_OF(files_open, a, c);
  const uint8_t *files = OV_PTR(a, const uint8_t);
  const char *path = OV_PTR(a, const char);
  uint64_t out = OV_U64(a);
  pthread_mutex_t *m = files_locked(files);
  places p = all_for(files, path);
  const place *found = first_with(&p, 1);
  place one = found ? *found : (place){0};
  if (found) OV_VCALL(one.fs, RC_OFF(fs_add_ref_slot));
  done_with(&p);
  files_unlocked(m);
  int ok = 0;
  if (found) {
    ok = (uint8_t)OV_VCALL(one.fs, RC_OFF(fs_open_slot), (uint64_t)(uintptr_t)one.path, out) != 0;
    OV_VCALL(one.fs, RC_OFF(fs_release_slot));
  }
  OV_RET_I32(c, ok);
}
