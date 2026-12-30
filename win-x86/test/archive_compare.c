// A file looked up in the mounted archives natively (win-x86/shims/win32_archive.c) held to the game's own code,
// translated, in one process: made-up archives asked for the same paths by both. engine_compare.h has how it is
// started.
//
// The archives hold some of a few hundred paths each, by the MD5 the game's own table of paths gives them, in hash maps
// of every size. They are asked one after another for a path one of them has or none has, in small letters or not, with
// slashes of either kind, and now and then for another one in between. The answer has to be the same, and be the file
// where there is one, and nothing else of the memory may change.
//
// Then file systems, made and filled by the game's own code: archives and other things mounted at the top and at places
// below it, more with every round, of a few priorities or of many. They are asked whether files are there, and to open
// them. The answers have to be the same, and so have every question to what is no archive, in its order, and which of
// all is told to open the file.
#include <sys/mman.h>

#include "engine_compare.h"
#include "win32_native.h"

extern w32_native w32_native_archives;
void RC_WFN(archive_find)(rc_ctx *c);
void w32_archives_init(void);

#define ROOM (16u << 20)
#define PATHS 300
#define ARCHIVES 60
#define MOST_ARCHIVES 2000
static uint32_t memory, at;
static uint32_t block(uint32_t n) {
  const uint32_t g = at;
  at = (at + n + 15) & ~15u;
  if (at > memory + ROOM) fprintf(stderr, "too little memory\n"), exit(2);
  memset(RC32_H(g), 0, n);
  return g;
}
static uint32_t text[PATHS][2];  // as it is asked for, and folded all the way
static uint8_t md5[PATHS][2][16];  // by whether small letters are asked for
static uint32_t archive[MOST_ARCHIVES], entry[MOST_ARCHIVES][PATHS];
static uint32_t one_in = 5;  // how many of the archives have a file

static void md5_of(uint32_t path, uint32_t small, uint8_t *to) {
  const uint32_t buf = block(600);
  strcpy(RC32_H(buf), RC32_H(path));
  C->r[EAX] = buf;
  rc32_call(C, RC_ADDR(path_fold), &small, 1, 0, 0, 0);
  const uint32_t o = rc32_call(C, RC_ADDR(path_intern), &buf, 1, 0xffffffffu, 0, 0);
  memcpy(to, RC32_H(o + RC_OFF(path_obj_md5)), 16);
}
static uint32_t bucket_of(const uint8_t *m, uint32_t mask, uint32_t many) {
  uint32_t w[4];
  memcpy(w, m, 16);
  const int64_t h = (w[0] + w[1] + w[2] + w[3]) & 0x7fffffffu, x = h % 127773 * 16807 - h / 127773 * 2836;
  const uint32_t b = (uint32_t)(x < 0 ? x + 0x7fffffff : x) & mask;
  return b < many ? b : b - (mask >> 1) - 1;
}
static int by_md5(const void *x, const void *y) { return memcmp(x, y, 16); }
static void archive_made(int k) {
  const uint32_t a = archive[k] = block(0x120), contents = below(20) ? block(0x40) : 0, small = below(8) != 0;
  const uint32_t map = a + RC_OFF(archive_files), end = block(0x1c), many = 1 + below(64);
  uint32_t mask = 1;
  while (mask + 1 < many) mask = mask * 2 + 1;
  const uint32_t buckets = block(8 * many);
  wr(a + RC_OFF(archive_contents), contents);
  if (contents) wr(contents + RC_OFF(archive_flags), (rnd() & 0xfffffffeu) | small);
  wr(map + 4, end), wr(map + 0x10, buckets), wr(map + 0x20, mask), wr(map + 0x24, many);
  struct { uint8_t m[16]; int path; } in[PATHS];
  int n = 0;
  for (int p = 0; p < PATHS; p++) {
    entry[k][p] = 0;
    if (below(one_in)) continue;
    int twice = 0;  // two paths may fold to one
    for (int j = 0; j < n; j++) twice |= !memcmp(in[j].m, md5[p][small], 16);
    if (!twice) memcpy(in[n].m, md5[p][small], 16), in[n++].path = p;
  }
  qsort(in, (size_t)n, sizeof *in, by_md5);
  uint32_t tail = end;
  for (uint32_t b = 0; b < many; b++) {
    wr(buckets + 8 * b, end), wr(buckets + 8 * b + 4, end);
    for (int j = 0; j < n; j++) {
      if (bucket_of(in[j].m, mask, many) != b) continue;
      const uint32_t node = block(0x1c), file = block(16);
      memcpy(RC32_H(node + 8), in[j].m, 16), wr(node + 0x18, file);
      wr(node + 4, tail), wr(tail, node), tail = node;
      if (rd(buckets + 8 * b) == end) wr(buckets + 8 * b, node);
      wr(buckets + 8 * b + 4, node);
      if (contents)
        for (int p = 0; p < PATHS; p++)
          if (!memcmp(md5[p][small], in[j].m, 16)) entry[k][p] = file;
    }
  }
  wr(tail, end), wr(end + 4, tail);
}

static uint64_t found;
static uint8_t *was;
static void ask(int k, int p, uint64_t no) {
  const uint32_t all = at - memory;
  memcpy(was, RC32_H(memory), all);
  const int own_first = (int)below(2);
  uint32_t r[2];
  for (int j = 0; j < 2; j++) {
    const int s = j ^ own_first;
    w32_native_archives.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    r[s] = run(rc32_lookup(RC_ADDR(archive_find)), (uint32_t[8]){[ECX] = text[p][0]}, &archive[k], 1, 1, KEPT, "the registers", no);
  }
  if (r[0] != r[1] || r[0] != entry[k][p]) differ("a file", no);
  if (memcmp(was, RC32_H(memory), all)) differ("the archives", no);
  w32_native_archives.mode = W32_BOTH;
  run(rc32_lookup(RC_ADDR(archive_find)), (uint32_t[8]){[ECX] = text[p][0]}, &archive[k], 1, 1, KEPT, "the check's registers", no);
  if (w32_native_archives.bad) differ("the game's check finds something", no), w32_native_archives.bad = 0;
  found += r[0] != 0, checks++;
}

// --- file systems ---
#define FILE_THERE ((uint32_t)RC_ADDR(files_exists))
#define FILE_OPENED ((uint32_t)RC_ADDR(files_open))
#define MOUNT ((uint32_t)RC_ADDR(files_mount))
static uint32_t file_system, others;       // others: the vtable of what is no archive
static uint32_t salt;                      // which files those have
static struct { uint32_t n, what[4096][2]; uint64_t paths; } told[2], *tell = told;
static uint32_t of_path(const char *p) {
  uint32_t h = 2166136261u;
  while (*p) h = (h ^ (uint8_t)*p++) * 16777619u;
  return h ^ h >> 15;
}
static uint64_t asked_of(uint32_t what, uint32_t self, uint32_t path) {
  const uint32_t h = of_path(RC32_H(path));
  if (tell->n < 4096) tell->what[tell->n][0] = what, tell->what[tell->n][1] = self;
  tell->n++, tell->paths = tell->paths * 31 + h;
  return ((h ^ self * 2654435761u ^ salt) >> 7) % 5 == 0;
}
static uint64_t m_there(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, asked_of(1, self, a[0]); }
static uint64_t m_opened(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, asked_of(2, self, a[0]); }
static uint64_t m_priority(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)a, rd(self + 0x20); }
static void vtables(void) {
  const uint32_t opened = w32_hostfn_new("opened", W32_THISCALL, 2, m_opened, 0);
  others = w32_galloc(4 * 16);
  for (uint32_t k = 0; k < 16; k++) wr(others + 4 * k, 0);
  wr(others + 4, 0xf914d0), wr(others + 8, 0x1424d90);  // the game's own counting of references
  wr(others + 4 * RC_OFF(fs_priority_slot), w32_hostfn_new("priority", W32_THISCALL, 0, m_priority, 0));
  wr(others + 0x10, opened);
  wr(others + 0x18, w32_hostfn_new("there", W32_THISCALL, 1, m_there, 0));
  char *page = (char *)((uintptr_t)RC32_H(RC_ADDR(archive_vtable)) & ~(uintptr_t)0xffff);
  if (mprotect(page, 0x20000, PROT_READ | PROT_WRITE)) fprintf(stderr, "the vtables can't be written\n"), exit(2);
  wr(RC_ADDR(archive_vtable) + 0x10, opened);  // (there is no file behind these archives)
}
static void system_made(void) {
  file_system = block(0xc0);
  const uint32_t priority = 0;
  run(rc32_lookup(RC_ADDR(files_make)), (uint32_t[8]){[ESI] = file_system}, &priority, 1, 1, 1u << EBP | 1u << ESI, "made", 0);
}
static const char *const place[] = {"", "", "", "", "songs", "songs/bin", "x"};
static void mounted(uint32_t mount, uint32_t at_place, uint32_t priority) {
  const uint32_t path = block(32);
  strcpy(RC32_H(path), place[at_place]);
  wr(mount + 4, 1000);  // references: more than are let go
  wr(mount + (rd(mount) == RC_ADDR(archive_vtable) ? RC_OFF(archive_priority) : 0x20), priority);
  run(rc32_lookup(MOUNT), (uint32_t[8]){[ECX] = file_system}, (uint32_t[]){path, mount}, 2, 2, KEPT, "mounted", 0);
}
static uint64_t questions, answered[2];
static void question(uint32_t which, uint32_t path, uint64_t no) {
  const uint32_t all = at - memory, a[2] = {path, 0};
  const int own_first = (int)below(2), n = which == FILE_OPENED ? 2 : 1;
  uint32_t r[2];
  memcpy(was, RC32_H(memory), all);
  for (int j = 0; j < 2; j++) {
    const int s = j ^ own_first;
    w32_native_archives.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    tell = &told[s], tell->n = 0, tell->paths = 0;
    r[s] = run(rc32_lookup(which), (uint32_t[8]){[ECX] = file_system}, a, n, n, KEPT, "a question's registers", no);
    r[s] &= 255;
  }
  if (r[0] != r[1]) differ(which == FILE_THERE ? "whether a file is there" : "whether one is opened", no);
  if (told[0].n != told[1].n || told[0].paths != told[1].paths || memcmp(told[0].what, told[1].what, 8ull * told[0].n))
    differ(which == FILE_THERE ? "who is asked for a file" : "who opens a file", no);
  if (memcmp(was, RC32_H(memory), all)) differ("the file system", no);
  w32_native_archives.mode = W32_BOTH, tell->n = 0;
  run(rc32_lookup(which), (uint32_t[8]){[ECX] = file_system}, a, n, n, KEPT, "the check's registers", no);
  if (w32_native_archives.bad) differ("the game's check finds something", no), w32_native_archives.bad = 0;
  questions++, answered[which == FILE_OPENED] += r[0], checks++;
}
static void paths_made(void) {
  for (int p = 0; p < PATHS; p++) {
    static const char *const part[] = {"songs", "Manifests", "gfxassets", "AUDIO", "bin", "generic", "Windows", "x"};
    char s[600];
    int n = 0;
    for (int k = (int)below(4) + 1; k--;) n += sprintf(s + n, "%s%c", part[below(8)], below(4) ? '/' : '\\');
    n += sprintf(s + n, "%c%u.%s", (int)("aAbZ"[below(4)]), below(1000), below(2) ? "sng" : "JSON");
    if (!below(20)) while (n < 560) s[n++] = 'q';  // longer than the native one takes
    if (!below(100)) n = 0;
    s[n] = 0;
    text[p][0] = block(600), strcpy(RC32_H(text[p][0]), s);
    md5_of(text[p][0], 0, md5[p][0]), md5_of(text[p][0], 1, md5[p][1]);
  }
}
static uint32_t path_asked(void) {  // one of the paths, as it is or below one of the places
  const uint32_t path = text[below(PATHS)][0], under = below(7), g = block(640);
  sprintf(RC32_H(g), "%s%s%s", place[under], *place[under] ? "/" : "", (const char *)RC32_H(path));
  return g;
}
static void systems(int rounds) {
  for (int r = 0; r < rounds; r++) {
    at = memory, salt = rnd();
    paths_made(), system_made();
    one_in = (uint32_t[]){5, 40, 200, 1000}[below(4)];
    // of how many priorities they are, and which part of them is no archive
    const uint32_t priorities = (uint32_t[]){1, 3, 40, 100000}[below(4)], every = below(3) ? 2 + below(12) : ~0u;
    for (int k = 0; k < ARCHIVES; k++) {
      if (below(every)) {
        archive_made(k);
        wr(archive[k], RC_ADDR(archive_vtable));
      } else {
        archive[k] = block(0x40), wr(archive[k], others);
      }
      mounted(archive[k], below(sizeof place / sizeof *place), below(priorities));
      for (int q = (int)below(6); q--;) question(below(2) ? FILE_THERE : FILE_OPENED, path_asked(), questions);
    }
  }
  // a large library's: an archive a song, and each file in one of them or, mostly, in none
  at = memory, one_in = 10 * MOST_ARCHIVES;
  paths_made(), system_made();
  for (int k = 0; k < MOST_ARCHIVES; k++) {
    if (k % 250) archive_made(k), wr(archive[k], RC_ADDR(archive_vtable));
    else archive[k] = block(0x40), wr(archive[k], others);
    mounted(archive[k], 0, k % 97 ? 1 : below(3));
    if (k > 100 && !below(8)) question(below(2) ? FILE_THERE : FILE_OPENED, path_asked(), questions);
  }
  double spent[2];
  for (int s = 0; s < 2; s++) {
    w32_native_archives.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const double t = now();
    for (int p = 0; p < PATHS; p++)
      if (strlen(RC32_H(text[p][0])) < 500)
        run(rc32_lookup(FILE_THERE), (uint32_t[8]){[ECX] = file_system}, &text[p][0], 1, 1, KEPT, "the registers", 0);
    spent[s] = now() - t;
  }
  printf("%llu questions, %llu there, %llu opened; with %d archives the game's own %.0f us, native %.0f us each\n",
         (unsigned long long)questions, (unsigned long long)answered[0], (unsigned long long)answered[1], MOST_ARCHIVES,
         spent[0] * 1e6 / PATHS, spent[1] * 1e6 / PATHS);
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM + 4096), was = malloc(ROOM);
  if (!memory || !was) fprintf(stderr, "no memory\n"), exit(2);
  rc32_call(C, RC_ADDR(path_table_make), 0, 0, 0, 0, 0);  // the game's table of paths, as its start makes it
  w32_native_archives.mode = W32_BOTH;
  w32_archives_init(), vtables();
  uint64_t asked = 0;
  for (int r = 0; r < rounds / 20 + 1; r++) {
    at = memory;
    paths_made();
    for (int k = 0; k < ARCHIVES; k++) archive_made(k);
    for (int q = 0; q < 20; q++) {
      const int p = (int)below(PATHS);
      for (int k = 0; k < ARCHIVES; k++) ask(k, below(30) ? p : (int)below(PATHS), asked++);
    }
  }
  double spent[2];
  for (int s = 0; s < 2; s++) {  // each path asked of every archive in turn, as the game does it
    w32_native_archives.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const double t = now();
    for (int p = 0; p < PATHS; p++)
      for (int k = 0; k < ARCHIVES; k++)
        run(rc32_lookup(RC_ADDR(archive_find)), (uint32_t[8]){[ECX] = text[p][0]}, &archive[k], 1, 1, KEPT, "the registers", 0);
    spent[s] = now() - t;
  }
  printf("%llu look-ups, %llu found; the game's own %.0f ns, native %.0f ns each\n", (unsigned long long)asked,
         (unsigned long long)found, spent[0] * 1e9 / PATHS / ARCHIVES, spent[1] * 1e9 / PATHS / ARCHIVES);
  systems(rounds / 10 + 1);
}
