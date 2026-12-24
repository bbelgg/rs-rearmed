// A file looked up in the mounted archives natively (win-x86/shims/win32_archive.c) held to the game's own code,
// translated, in one process: made-up archives asked for the same paths by both. engine_compare.h has how it is
// started.
//
// The archives hold some of a few hundred paths each, by the MD5 the game's own table of paths gives them, in hash maps
// of every size. They are asked one after another for a path one of them has or none has, in small letters or not, with
// slashes of either kind, and now and then for another one in between. The answer has to be the same, and be the file
// where there is one, and nothing else of the memory may change.
#include "engine_compare.h"
#include "win32_native.h"

extern w32_native w32_native_archives;
void RC_WFN(archive_find)(rc_ctx *c);

#define ROOM (4u << 20)
#define PATHS 300
#define ARCHIVES 60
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
static uint32_t archive[ARCHIVES], entry[ARCHIVES][PATHS];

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
    if (below(5)) continue;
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
    r[s] = run(rc32_lookup(0x1423d10), (uint32_t[8]){[ECX] = text[p][0]}, &archive[k], 1, 1, KEPT, "the registers", no);
  }
  if (r[0] != r[1] || r[0] != entry[k][p]) differ("a file", no);
  if (memcmp(was, RC32_H(memory), all)) differ("the archives", no);
  w32_native_archives.mode = W32_BOTH;
  run(rc32_lookup(0x1423d10), (uint32_t[8]){[ECX] = text[p][0]}, &archive[k], 1, 1, KEPT, "the check's registers", no);
  if (w32_native_archives.bad) differ("the game's check finds something", no), w32_native_archives.bad = 0;
  found += r[0] != 0, checks++;
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM + 4096), was = malloc(ROOM);
  if (!memory || !was) fprintf(stderr, "no memory\n"), exit(2);
  rc32_call(C, 0x141bfb0, 0, 0, 0, 0, 0);  // the game's table of paths, as its start makes it
  uint64_t asked = 0;
  for (int r = 0; r < rounds / 20 + 1; r++) {
    at = memory;
    for (int p = 0; p < PATHS; p++) {
      static const char *const part[] = {"songs", "Manifests", "gfxassets", "AUDIO", "bin", "generic", "Windows", "x"};
      char s[600];
      int n = 0;
      for (int k = (int)below(4) + 1; k--;) n += sprintf(s + n, "%s%c", part[below(8)], below(4) ? '/' : '\\');
      n += sprintf(s + n, "%c%u.%s", (int)("aAbZ"[below(4)]), below(1000), below(2) ? "sng" : "JSON");
      if (!below(60)) while (n < 560) s[n++] = 'q';  // longer than the native one takes
      if (!below(100)) n = 0;
      s[n] = 0;
      text[p][0] = block(600), strcpy(RC32_H(text[p][0]), s);
      md5_of(text[p][0], 0, md5[p][0]), md5_of(text[p][0], 1, md5[p][1]);
    }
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
        run(rc32_lookup(0x1423d10), (uint32_t[8]){[ECX] = text[p][0]}, &archive[k], 1, 1, KEPT, "the registers", 0);
    spent[s] = now() - t;
  }
  printf("%llu look-ups, %llu found; the game's own %.0f ns, native %.0f ns each\n", (unsigned long long)asked,
         (unsigned long long)found, spent[0] * 1e9 / PATHS / ARCHIVES, spent[1] * 1e9 / PATHS / ARCHIVES);
}
