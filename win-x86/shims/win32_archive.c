// A file looked up in a mounted archive, native on Linux (docs/windows/DESIGN.md "Libraries"). When the game looks for
// a file it asks every archive in turn, and there is one for each song. Each archive copies the path, folds its case,
// takes its MD5 from the table of paths, under that table's lock, and looks the MD5 up in its list. But they are all
// asked for the same path. Here a thread keeps the MD5 of the path it asked for last, made by the game's own code, and
// an archive that is asked for that path again only looks into its list. And of the archives only those are asked that
// have the file (below).
//
// LP_NATIVE_ARCHIVES=0: the game's own. =check: both, compared.
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "rc_mid.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_archives = {"LP_NATIVE_ARCHIVES", "look-ups in archives", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }

// The path asked for last, as it was given, and what an archive finds its file by: the MD5 of the path with its
// backslashes turned and, where the archive says so, in small letters. One of each kind
#define MOST 512u  // a longer path is the game's own code's
typedef struct {
  uint32_t n;  // the path's length and its 0; 0: none yet
  char path[MOST];
  uint8_t md5[16];
  uint32_t hash;  // the MD5's
} asked;
static __thread asked last[2];

// The archive's files are a stdext::hash_map by that MD5: its nodes in one list, and for each bucket the first and the
// last of its own, in the MD5s' order. The hash is the sum of the MD5's four words, through ldiv's 127773
static uint32_t hash_of(const uint8_t *md5) {
  uint32_t w[4];
  memcpy(w, md5, 16);
  const int32_t h = (int32_t)((w[0] + w[1] + w[2] + w[3]) & 0x7fffffffu);
  const int32_t x = h % 127773 * 16807 - h / 127773 * 2836;
  return (uint32_t)(x < 0 ? x + 0x7fffffff : x);
}

// As archive_find makes it, by the same calls: the path copied to the stack, path_fold, path_intern, path_release
static int asked_for(rc_ctx *c, asked *a, uint32_t path, uint32_t small) {
  const char *s = (const char *)RC32_H(path);
  const size_t n = strnlen(s, MOST) + 1;
  if (n > MOST) return 0;
  if (a->n == n && !memcmp(a->path, s, n)) return 1;
  uint64_t r[8];
  memcpy(r, c->r, sizeof r);
  const uint32_t buf = ((uint32_t)c->r[4] - (uint32_t)n) & ~15u;
  a->n = 0;
  memcpy(a->path, s, n);
  memcpy(RC32_H(buf), s, n);
  c->r[4] = buf, c->r[0] = buf;
  rc32_call(c, RC_ADDR(path_fold), &small, 1, 0, 0, 0);
  const uint32_t o = rc32_call(c, RC_ADDR(path_intern), &buf, 1, 0xffffffffu, 0, 0);
  if (o) {
    memcpy(a->md5, RC32_H(o + RC_OFF(path_obj_md5)), 16);
    a->hash = hash_of(a->md5);
    a->n = (uint32_t)n;
    c->r[7] = o;
    rc32_call(c, RC_ADDR(path_release), 0, 0, 0, 0, 0);
  }
  memcpy(c->r, r, sizeof r);
  return o != 0;
}

// The bucket of an archive's map that the file is in, if the archive has it
static inline uint32_t bucket_of(uint32_t map, uint32_t hash) {
  const uint32_t mask = rd(map + 0x20);
  uint32_t b = hash & mask;
  if (rd(map + 0x24) <= b) b += ~(mask >> 1);
  return rd(map + 0x10) + 8 * b;
}
static uint32_t file_of(uint32_t map, const asked *a) {
  const uint32_t end = rd(map + 4), bucket = bucket_of(map, a->hash), first = rd(bucket);
  const uint32_t past = first == end ? end : rd(rd(bucket + 4));
  for (uint32_t node = first; node != past; node = rd(node)) {
    const int d = memcmp(RC32_H(node + 8), a->md5, 16);
    if (!d) return rd(node + 0x18);
    if (d > 0) break;
  }
  return 0;
}

// The archive's entry for the file, or 0; -1: not known here, the game's own finds out
#define UNKNOWN 0xffffffffu
static uint32_t entry_in(rc_ctx *c, uint32_t archive, uint32_t path) {
  const uint32_t contents = rd(archive + RC_OFF(archive_contents));
  if (!contents) return 0;
  const uint32_t small = *(const uint8_t *)RC32_H(contents + RC_OFF(archive_flags)) & 1;
  if (!asked_for(c, &last[small], path, small)) return UNKNOWN;
  return file_of(archive + RC_OFF(archive_files), &last[small]);
}

// (path@ecx, archive), ret 4: the file's entry, or 0
void RC_WFN(archive_find)(rc_ctx *c);
void RC_FN(archive_find)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_archives, 1);
  const uint32_t path = (uint32_t)c->r[1], archive = rd((uint32_t)c->r[4] + 4);
  const uint32_t entry = m == W32_GAMES_OWN ? UNKNOWN : entry_in(c, archive, path);
  if (entry == UNKNOWN) {
    RC_WFN(archive_find)(c);
    return;
  }
  w32_fence_read();
  if (m == W32_BOTH) {
    RC_WFN(archive_find)(c);
    w32_native_checked(&w32_native_archives, "a file", (uint32_t)c->r[0] == entry);
    return;
  }
  w32_guest_ret(c, entry, 4);
}

// --- which of them are asked --------------------------------------------------------------------------------------
// The songs' archives are all mounted at one place of the game's file system. For each question it copies the set of
// what is mounted at each place of the path, adds the copies to a list, sorts the list by priority, and asks one after
// another: whether a file is there (0x141c980, up to the first that has it), or which one opens it (0x141d060, the last
// that has it among those of the highest priority where one does). Here the list is made and sorted natively, and what
// goes into the game's is only what the game has to ask: an archive that hasn't the file would say no, and is left out.
//
// Of two with the same priority the one that comes first is asked first, and which that is depends on the whole list,
// as the sort isn't stable. So it is the game's own sort that is done here, step by step: MSVC's std::sort.
typedef struct {
  uint32_t priority, mount, path, no;  // no: an archive without the file
} entry;
static __thread struct {
  int ours;       // the question's list is made here, not by the game
  uint32_t n, room;
  entry *all;     // of twice the room: the second half is sorted
} list;
static pthread_key_t list_key;
static void list_key_made(void) { pthread_key_create(&list_key, free); }  // (freed when the thread ends)
static int room_for_one(void) {
  if (list.n < list.room) return 1;
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  const uint32_t room = list.room ? 2 * list.room : 1024;
  entry *all = malloc(2 * (size_t)room * sizeof *all);
  if (!all) return 0;
  if (list.n) memcpy(all, list.all, list.n * sizeof *all);
  pthread_once(&once, list_key_made);
  free(list.all);
  list.all = all, list.room = room;
  pthread_setspecific(list_key, all);
  return 1;
}

// The sort: the higher priority first
static inline int before(const entry *a, const entry *b) { return a->priority > b->priority; }
static inline void swap(entry *a, entry *b) {
  const entry e = *a;
  *a = *b, *b = e;
}
static void middle_of_three(entry *a, entry *b, entry *c) {
  if (before(b, a)) swap(b, a);
  if (before(c, b)) swap(c, b);
  if (before(b, a)) swap(b, a);
}
static void middle_put(entry *first, entry *mid, entry *last) {
  if (last - first > 40) {  // the middle of three middles
    const ptrdiff_t step = (last - first + 1) / 8;
    middle_of_three(first, first + step, first + 2 * step);
    middle_of_three(mid - step, mid, mid + step);
    middle_of_three(last - 2 * step, last - step, last);
    middle_of_three(first + step, mid, last - step);
  } else {
    middle_of_three(first, mid, last);
  }
}
// Those before the middle one, those as high (from *same to *after), those after it
static void parted(entry *first, entry *last, entry **same, entry **after) {
  entry *m = first + (last - first) / 2, *e = m + 1;
  middle_put(first, m, last - 1);
  while (first < m && m[-1].priority == m->priority) m--;
  while (e < last && e->priority == m->priority) e++;
  for (entry *up = e, *down = m;;) {
    for (; up < last && !before(up, m); up++)
      if (!before(m, up)) swap(e++, up);
    for (; first < down && !before(m, down - 1); down--)
      if (!before(down - 1, m)) swap(--m, down - 1);
    if (down == first) {
      if (up == last) break;
      if (e != up) swap(m, e);
      e++, swap(m++, up++);
    } else if (up == last) {
      if (--down != --m) swap(down, m);
      swap(m, --e);
    } else {
      swap(up++, --down);
    }
  }
  *same = m, *after = e;
}
static int sorted(entry *first, entry *last, ptrdiff_t ideal) {  // 0: it would sort the rest another way, by a heap
  while (last - first > 32) {
    if (ideal <= 0) return 0;
    entry *same, *after;
    parted(first, last, &same, &after);
    ideal /= 2, ideal += ideal / 2;
    if (same - first < last - after) {
      if (!sorted(first, same, ideal)) return 0;
      first = after;
    } else {
      if (!sorted(after, last, ideal)) return 0;
      last = same;
    }
  }
  for (entry *next = first + 1; next < last; next++) {
    const entry e = *next;
    entry *to = next;
    for (; to > first && before(&e, to - 1); to--) *to = to[-1];
    *to = e;
  }
  return 1;
}

static inline int is_archive(uint32_t mount) { return rd(mount) == RC_ADDR(archive_vtable); }
#define BACK 0xfffffff0u  // the return address of a call from native code (rc32_teb.c), where no code is
static uint32_t priority_of(rc_ctx *c, uint32_t mount) {
  if (is_archive(mount)) return rd(mount + RC_OFF(archive_priority));
  const uint64_t esp = c->r[4];
  const uint32_t ret_to = c->ret_to;
  w32_wr32((uint32_t)esp - 4, BACK);
  c->r[4] = (uint32_t)esp - 4, c->r[1] = mount;
  rc32_icall(c, rd(rd(mount) + RC_OFF(mount_priority)));
  if (c->ret_to != BACK) rc_fail("the mounts: a method returned to another address", c->ret_to);
  c->r[4] = esp, c->ret_to = ret_to;
  return (uint32_t)c->r[0];
}
// What is read of an archive to say no, fetched ahead in three steps, as each says where the next one is: with a large
// library most of the time was waiting for these
#define TOGETHER 32u  // how many archives are fetched at a time
static inline void fetch(uint32_t g) { __builtin_prefetch(RC32_H(g)); }
static void fetch_all(const uint32_t *mount, uint32_t n) {
  for (uint32_t i = 0; i < n; i++)
    if (is_archive(mount[i])) fetch(rd(mount[i] + RC_OFF(archive_contents)) + RC_OFF(archive_flags));
  uint32_t bucket[TOGETHER];
  for (uint32_t i = 0; i < n; i++) {
    bucket[i] = 0;
    if (!is_archive(mount[i])) continue;
    const uint32_t contents = rd(mount[i] + RC_OFF(archive_contents));
    if (!contents) continue;
    const asked *a = &last[*(const uint8_t *)RC32_H(contents + RC_OFF(archive_flags)) & 1];
    fetch(bucket[i] = bucket_of(mount[i] + RC_OFF(archive_files), a->hash));  // (maybe another path's: no harm)
  }
  for (uint32_t i = 0; i < n; i++)
    if (bucket[i]) fetch(rd(bucket[i]) + 8), fetch(rd(bucket[i] + 4));
}
// What is mounted at a place, put into the list: a stdext::hash_set, whose copy has the same order. (Putting them into
// the copy one by one, the game would make it larger if it were too full; then the order would be another one. But the
// set itself has been through that.)
static int gathered(rc_ctx *c, uint32_t place, uint32_t path) {
  const uint32_t set = place + RC_OFF(place_mounts), end = rd(set + 4);
  if ((float)rd(set + 8) / (float)rd(set + 0x24) > *(const float *)RC32_H(set + 0x28)) return 0;
  for (uint32_t at = rd(end); at != end;) {
    uint32_t mount[TOGETHER], n = 0;
    for (; at != end && n < TOGETHER; at = rd(at)) {
      const uint32_t m = mount[n++] = rd(at + 8);
      fetch(m), fetch(m + RC_OFF(archive_contents)), fetch(m + RC_OFF(archive_files) + 0x24);
    }
    fetch_all(mount, n);
    for (uint32_t i = 0; i < n; i++) {
      if (!room_for_one()) return 0;
      const uint32_t no = is_archive(mount[i]) && !entry_in(c, mount[i], path);
      list.all[list.n++] = (entry){priority_of(c, mount[i]), mount[i], path, no};
    }
  }
  return 1;
}
// {mount, path} put at the end of the game's list
static void pushed(rc_ctx *c, uint32_t to, const entry *e) {
  const uint32_t at = rd(to + 4);
  if (at != rd(to + 8)) {
    w32_wr32(at, e->mount), w32_wr32(at + 4, e->path), w32_wr32(to + 4, at + 8);
    return;
  }
  const uint64_t esp = c->r[4];
  const uint32_t pair = (uint32_t)esp - 8;
  w32_wr32(pair, e->mount), w32_wr32(pair + 4, e->path);
  c->r[4] = pair, c->r[7] = to, c->r[0] = at;
  rc32_call(c, RC_ADDR(mounts_list_grow), &pair, 1, 0, 0, 0);
  c->r[4] = esp;
}
static int same_as(uint32_t from, const entry *e, uint32_t n) {
  const uint32_t at = rd(from);
  int same = (rd(from + 4) - at) / 8 == n;
  for (uint32_t k = 0; same && k < n; k++) same = rd(at + 8 * k) == e[k].mount && rd(at + 8 * k + 4) == e[k].path;
  return same;
}

// The three points of each of the two functions: at each place of the path, before its mounts are copied; before the
// sort; after it (for =check alone)
typedef struct {
  int system, place, path, sp, listed;     // the first's values, and where it goes on
  int sp_listed, first, end, none, to_sorted;  // the second's
  int sp_sorted;                           // the third's
} question;
static question on_there, on_opened;
static inline uint32_t guest(const rc_mid_frame *f, int value) {
  void *p = (void *)(uintptr_t)rc_mid_get(f, value);
  return p ? RC32_G(p) : 0;
}
static inline uint32_t games_list(const rc_mid_frame *f, int sp) {
  return (uint32_t)rc_mid_get(f, sp) + RC_OFF(mounts_listed);
}
static void at_place(rc_mid_frame *f, void *user) {
  const question *q = user;
  const int m = w32_native_mode(&w32_native_archives, 1);
  const uint32_t place = guest(f, q->place);
  if (place == guest(f, q->system) + RC_OFF(file_system_top)) list.ours = m != W32_GAMES_OWN, list.n = 0;
  if (!list.ours) return;
  w32_fence_read();
  const uint32_t so_far = list.n;
  if (!gathered(f->c, place, guest(f, q->path))) {  // the game goes on from here, with what there is
    w32_fence_write();
    for (uint32_t k = 0; m == W32_NATIVE && k < so_far; k++) pushed(f->c, games_list(f, q->sp), &list.all[k]);
    list.ours = 0;
    return;
  }
  if (m == W32_NATIVE) f->go = q->listed;
}
static void before_sort(rc_mid_frame *f, void *user) {
  const question *q = user;
  const int m = w32_native_mode(&w32_native_archives, 1);
  const uint32_t to = games_list(f, q->sp_listed), n = list.n;
  if (!list.ours) return;
  entry *copy = list.all + list.room;
  if (n) memcpy(copy, list.all, n * sizeof *copy);
  if (m == W32_BOTH && !same_as(to, list.all, n)) {
    w32_native_checked(&w32_native_archives, "what is mounted", 0);
    list.ours = 0;
    return;
  }
  const int made = sorted(copy, copy + n, (ptrdiff_t)n);
  if (m == W32_BOTH || !made) {
    w32_fence_write();
    for (uint32_t k = 0; m == W32_NATIVE && k < n; k++) pushed(f->c, to, &list.all[k]);
    list.ours = made;
    return;
  }
  w32_fence_write();
  for (uint32_t k = 0; k < n; k++)
    if (!copy[k].no) pushed(f->c, to, &copy[k]);
  w32_fence_read();
  list.ours = 0;
  rc_mid_set(f, q->first, rd(to));
  if (q->end >= 0) rc_mid_set(f, q->end, rd(to + 4)), rc_mid_set(f, q->none, 0);
  f->go = q->to_sorted;
}
static void after_sort(rc_mid_frame *f, void *user) {
  if (!list.ours) return;
  list.ours = 0;
  w32_native_checked(&w32_native_archives, "the order they are asked in",
                     same_as(games_list(f, ((const question *)user)->sp_sorted), list.all + list.room, list.n));
}

static int points(question *q, const char *place, const char *listed, const char *after) {
  int p = rc_mid_add_name(place, at_place, q);
  if (p < 0) return 0;
  q->system = rc_mid_value(p, "system"), q->place = rc_mid_value(p, "place"), q->path = rc_mid_value(p, "path");
  q->sp = rc_mid_value(p, "sp"), q->listed = rc_mid_cont(p, "listed");
  if ((p = rc_mid_add_name(listed, before_sort, q)) < 0) return 0;
  q->sp_listed = rc_mid_value(p, "sp"), q->first = rc_mid_value(p, "first"), q->to_sorted = rc_mid_cont(p, "sorted");
  q->end = q == &on_opened ? rc_mid_value(p, "end") : -1, q->none = q == &on_opened ? rc_mid_value(p, "none") : -1;
  if ((p = rc_mid_add_name(after, after_sort, q)) < 0) return 0;
  q->sp_sorted = rc_mid_value(p, "sp");
  return 1;
}
void w32_archives_init(void) {
  if (w32_native_mode(&w32_native_archives, 1) == W32_GAMES_OWN) return;
  if (points(&on_there, "mounts_asked", "mounts_asked_listed", "mounts_asked_sorted"))
    points(&on_opened, "mounts_opened", "mounts_opened_listed", "mounts_opened_sorted");
}
