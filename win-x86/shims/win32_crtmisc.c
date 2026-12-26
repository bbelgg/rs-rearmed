// msvcr100's sorting and searching, rand, paths and floating point control word, native (win32_crt.c says how, and by
// whose rules).
#include <stdlib.h>
#include <string.h>

#include "win32_crt.h"

// --- qsort, bsearch ----------------------------------------------------------------------------------
// Where no two elements are equal there is one sorted order, whatever the way to it. Where two are, their order is what
// msvcr100's own algorithm leaves: the array, not touched yet, then goes to it. So a merge sort of the elements'
// addresses, which compares each element with its neighbour in the end and so finds any two that are equal.
static int compare(rc_ctx *c, uint32_t fn, uint32_t a, uint32_t b) {
  uint32_t v[2] = {a, b};
  return (int)rc32_call(c, fn, v, 2, 0, 0, 0);
}
static int merge(rc_ctx *c, uint32_t fn, uint32_t *at, uint32_t *tmp, uint32_t n) {  // 0: two are equal
  if (n < 2) return 1;
  uint32_t h = n / 2, i = 0, j = h, k = 0;
  if (!merge(c, fn, at, tmp, h) || !merge(c, fn, at + h, tmp, n - h)) return 0;
  while (i < h && j < n) {
    int d = compare(c, fn, at[i], at[j]);
    if (!d) return 0;
    tmp[k++] = d < 0 ? at[i++] : at[j++];
  }
  while (i < h) tmp[k++] = at[i++];
  memcpy(at, tmp, 4 * (size_t)k);  // (what is left of the right half is in its place)
  return 1;
}
static int w_sort(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){A(0), A(0) ? A(1) * A(2) : 0}; return 1; }
CRT_FN(qsort, 'v', w_sort) {  // (base, count, width, compare)
  uint32_t base = A(0), n = A(1), w = A(2), fn = A(3);
  if (!base || !w || !fn || n > 1u << 24 || (uint64_t)n * w > 1u << 30) return 0;
  if (n < 2) return 1;
  uint32_t small[128], *at = n <= 64 ? small : malloc(8 * (size_t)n);
  if (!at) return 0;
  for (uint32_t k = 0; k < n; k++) at[k] = base + k * w;
  int r = merge(c, fn, at, at + n, n);
  uint8_t *copy = r ? malloc((size_t)n * w) : 0;
  if (copy) {
    memcpy(copy, RC32_H(base), (size_t)n * w);
    for (uint32_t k = 0; k < n; k++) memcpy(RC32_H(base + k * w), copy + (at[k] - base), w);
    free(copy);
  }
  if (at != small) free(at);
  return copy != 0;
}
CRT_FN(bsearch, 'i', 0) {  // (key, base, count, width, compare): one of several equal to the key is the CRT's to pick
  uint32_t base = A(1), lo = 0, hi = A(2), w = A(3), fn = A(4), found = 0;
  if (!base || !w || !fn) return 0;
  while (lo < hi && !found) {
    uint32_t mid = lo + (hi - lo) / 2;
    int d = compare(c, fn, A(0), base + mid * w);
    if (d < 0) hi = mid;
    else if (d > 0) lo = mid + 1;
    else if ((mid && !compare(c, fn, A(0), base + (mid - 1) * w)) ||
             (mid + 1 < A(2) && !compare(c, fn, A(0), base + (mid + 1) * w))) return 0;
    else found = base + mid * w;
  }
  return w32_crt_i(c, found);
}

// --- rand ----------------------------------------------------------------------------------------------
// A generator for each thread, from 1 on: the congruential one of Microsoft's C, of which rand gives 15 bits
static __thread uint32_t seed;
static __thread int seeded;
CRT_FN(srand, 'v', 0) {
  seed = A(0);
  seeded = 1;
  return 1;
}
CRT_FN(rand, 'i', 0) {
  if (!seeded) seed = seeded = 1;
  seed = seed * 214013 + 2531011;
  return w32_crt_i(c, seed >> 16 & 0x7fff);
}

// --- paths ---------------------------------------------------------------------------------------------
// _splitpath and _splitpath_s: "C:", the folders with their last slash, the name, and the extension from its last dot.
// Parts that fit their buffers; the rest is the CRT's
static int part(int put, uint32_t to, uint32_t room, const char *s, size_t n) {
  if (!to) return !room;
  if (n >= room) return 0;
  if (put) {
    memcpy(RC32_H(to), s, n);
    *w32_crt_s(to + (uint32_t)n) = 0;
  }
  return 1;
}
static int split_at(const char *s, const uint32_t to[4], const uint32_t room[4], int fits) {
  const char *dir = s, *name, *dot = 0, *p;
  if (*s && s[1] == ':') dir += 2;
  for (p = name = dir; *p; p++) {
    if (*p == '/' || *p == '\\') name = p + 1, dot = 0;
    else if (*p == '.') dot = p;
  }
  if (!dot) dot = p;
  const char *const at[5] = {s, dir, name, dot, p};
  for (int put = !fits; put < 2; put++)
    for (int k = 0; k < 4; k++)
      if (!part(put, to[k], room[k], at[k], (size_t)(at[k + 1] - at[k]))) return 0;
  return 1;
}
static int split(rc_ctx *c, const uint32_t to[4], const uint32_t room[4]) {
  return A(0) && split_at(w32_crt_s(A(0)), to, room, 1) && w32_crt_i(c, 0);
}
// For our own pair: the parts up to the first that doesn't fit
void w32_own_split(const char *s, const uint32_t to[4], const uint32_t room[4]) { split_at(s, to, room, 0); }
static void parts(rc_ctx *c, int sized, uint32_t to[4], uint32_t room[4]) {
  static const uint32_t max[4] = {3, 256, 256, 256};
  for (int k = 0; k < 4; k++) {
    to[k] = A(sized ? 1 + 2 * k : 1 + k);
    room[k] = sized ? A(2 + 2 * k) : to[k] ? max[k] : 0;
  }
}
static int w_parts(rc_ctx *c, w32_crt_area *a, int sized) {
  uint32_t to[4], room[4];
  parts(c, sized, to, room);
  uint32_t most = A(0) ? (uint32_t)strlen(w32_crt_s(A(0))) + 1 : 1;  // (no part is longer)
  for (int k = 0; k < 4; k++) a[k] = (w32_crt_area){to[k], !to[k] ? 0 : room[k] < most ? room[k] : most};
  return 4;
}
static int w_split(rc_ctx *c, w32_crt_area *a) { return w_parts(c, a, 0); }
static int w_split_s(rc_ctx *c, w32_crt_area *a) { return w_parts(c, a, 1); }
CRT_FN(_splitpath, 'v', w_split) {
  uint32_t to[4], room[4];
  parts(c, 0, to, room);
  return split(c, to, room);
}
CRT_FN(_splitpath_s, 'i', w_split_s) {
  uint32_t to[4], room[4];
  parts(c, 1, to, room);
  return split(c, to, room);
}

// --- the floating point control word ----------------------------------------------------------------------
// _controlfp_s(where, new, mask) as the game calls it: to ask, or to set the x87's precision. The word is Microsoft's
// abstract one, of the x87's and SSE's together
static uint32_t rounding(uint32_t two) { return two << 8; }  // near, down, up, chop: the same order in both
static int w_word(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){A(0), A(0) ? 4 : 0}; return 1; }
CRT_FN(_controlfp_s, 'i', w_word) {
  uint32_t mask = A(2), cw = c->fpu.cw, sse = c->mxcsr;
  if (mask & ~0x30000u) return 0;
  if (mask) {  // _PC_64 0, _PC_53 0x10000, _PC_24 0x20000
    if (mask != 0x30000 || (A(1) & mask) == 0x30000) return 0;
    static const uint16_t pc[3] = {0x300, 0x200, 0};
    uint32_t to = pc[(A(1) & mask) >> 16];
    if ((cw & 0x300) != to) cw = (cw & ~0x340u) | to;  // (0x40 is nothing, and what the CRT writes hasn't it)
  }
  // the exceptions masked: inexact 1, underflow 2, overflow 4, zero divide 8, invalid 0x10, denormal 0x80000
  uint32_t x = (cw >> 5 & 1) | (cw >> 3 & 2) | (cw >> 1 & 4) | (cw << 1 & 8) | (cw << 4 & 0x10) | (cw << 18 & 0x80000);
  uint32_t m = sse >> 7;
  uint32_t y = (m >> 5 & 1) | (m >> 3 & 2) | (m >> 1 & 4) | (m << 1 & 8) | (m << 4 & 0x10) | (m << 18 & 0x80000);
  x |= rounding(cw >> 10 & 3);
  y |= rounding(sse >> 13 & 3);
  // they differ, none is masked, or SSE flushes denormals: the CRT's to say
  if (x != y || !(x & 0x1f) || (sse & 0x8040)) return 0;
  x |= (cw >> 8 & 3) == 0 ? 0x20000 : (cw >> 8 & 3) == 2 ? 0x10000 : 0;
  if (cw & 0x1000) x |= 0x40000;  // infinity control
  c->fpu.cw = (uint16_t)cw;
  if (A(0)) w32_wr32(A(0), x);
  return w32_crt_i(c, 0);
}

w32_crt_fn *const w32_crt_misc[] = {CRT_ROW(qsort), CRT_ROW(bsearch), CRT_ROW(srand), CRT_ROW(rand), CRT_ROW(_splitpath),
                                    CRT_ROW(_splitpath_s), CRT_ROW(_controlfp_s), 0};
