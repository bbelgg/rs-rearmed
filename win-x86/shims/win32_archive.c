// A file looked up in a mounted archive, native on Linux (docs/windows/DESIGN.md "Libraries"). When the game looks for
// a file it asks every archive in turn, and there is one for each song. Each archive copies the path, folds its case,
// takes its MD5 from the table of paths, under that table's lock, and looks the MD5 up in its list. But they are all
// asked for the same path. Here a thread keeps the MD5 of the path it asked for last, made by the game's own code, and
// an archive that is asked for that path again only looks into its list.
//
// LP_NATIVE_ARCHIVES=0: the game's own. =check: both, compared.
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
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
} asked;
static __thread asked last[2];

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
    a->n = (uint32_t)n;
    c->r[7] = o;
    rc32_call(c, RC_ADDR(path_release), 0, 0, 0, 0, 0);
  }
  memcpy(c->r, r, sizeof r);
  return o != 0;
}

// The archive's files are a stdext::hash_map by that MD5: its nodes in one list, and for each bucket the first and the
// last of its own, in the MD5s' order. The hash is the sum of the MD5's four words, through ldiv's 127773
static uint32_t file_of(uint32_t map, const uint8_t *md5) {
  uint32_t w[4];
  memcpy(w, md5, 16);
  const int32_t h = (int32_t)((w[0] + w[1] + w[2] + w[3]) & 0x7fffffffu);
  int32_t x = h % 127773 * 16807 - h / 127773 * 2836;
  if (x < 0) x += 0x7fffffff;
  const uint32_t end = rd(map + 4), mask = rd(map + 0x20);
  uint32_t b = (uint32_t)x & mask;
  if (rd(map + 0x24) <= b) b += ~(mask >> 1);
  const uint32_t bucket = rd(map + 0x10) + 8 * b, first = rd(bucket), past = first == end ? end : rd(rd(bucket + 4));
  for (uint32_t node = first; node != past; node = rd(node)) {
    const int d = memcmp(RC32_H(node + 8), md5, 16);
    if (!d) return rd(node + 0x18);
    if (d > 0) break;
  }
  return 0;
}

// (path@ecx, archive), ret 4: the file's entry, or 0
void RC_WFN(archive_find)(rc_ctx *c);
void RC_FN(archive_find)(rc_ctx *c) {
  const int m = w32_native_mode(&w32_native_archives, 1);
  const uint32_t path = (uint32_t)c->r[1], archive = rd((uint32_t)c->r[4] + 4);
  const uint32_t contents = m == W32_GAMES_OWN ? 0 : rd(archive + RC_OFF(archive_contents));
  const uint32_t small = contents ? *(const uint8_t *)RC32_H(contents + RC_OFF(archive_flags)) & 1 : 0;
  if (!contents || !asked_for(c, &last[small], path, small)) {
    RC_WFN(archive_find)(c);
    return;
  }
  const uint32_t entry = file_of(archive + RC_OFF(archive_files), last[small].md5);
  w32_fence_read();
  if (m == W32_BOTH) {
    RC_WFN(archive_find)(c);
    w32_native_checked(&w32_native_archives, "a file", (uint32_t)c->r[0] == entry);
    return;
  }
  w32_guest_ret(c, entry, 4);
}
