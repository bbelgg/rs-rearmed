// crt_probe's part for the native div, ldiv and strchr (win-x86/shims/win32_crtmath.c) against the translated
// exports they replace: each one and the export run on the same inputs, and eax, edx, the return address and esp
// compared. div and ldiv over a grid of edges and pseudo-random values (no divisor of 0 and no INT_MIN / -1: those
// end the run either way); strchr over strings at each alignment, with every byte value in them and every c, high
// bits and all. -bench: ns per call, translated vs native.
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc32.h"
#include "win32_shims.h"

int crt_lib_probe(rc_ctx *c, const rc32_module *crt, int verbose, int bench);

#define SENT 0xfffffff0u  // the return address the calls below push

static rc_fn table_fn(const rc32_module *m, uint32_t g) {
  int lo = 0, hi = *m->table_len - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (m->table[mid].addr == g) return m->table[mid].fn;
    if (m->table[mid].addr < g) lo = mid + 1;
    else hi = mid - 1;
  }
  return 0;
}

typedef struct {
  uint32_t eax, edx;
  int abi_ok;
} result;

// f(a[0], ..., a[n - 1]), cdecl, with the return address at esp as the export is entered
static void run(rc_ctx *c, rc_fn f, const uint32_t *a, int n, result *o) {
  uint64_t esp0 = c->r[4];
  uint32_t sp = (uint32_t)esp0 - 128 - 4 * (uint32_t)n - 4, ra = SENT;
  memcpy(RC32_H(sp), &ra, 4);
  memcpy(RC32_H(sp + 4), a, 4 * (size_t)n);
  c->r[4] = sp;
  c->r[0] = c->r[2] = 0xdeadbeef;
  c->ret_to = 0;
  f(c);
  o->abi_ok = c->ret_to == SENT && (uint32_t)c->r[4] == sp + 4;
  o->eax = (uint32_t)c->r[0];
  o->edx = (uint32_t)c->r[2];
  c->r[4] = esp0;
}

static uint32_t rnd_state = 12345;
static uint32_t rnd(void) {
  rnd_state ^= rnd_state << 13;
  rnd_state ^= rnd_state >> 17;
  rnd_state ^= rnd_state << 5;
  return rnd_state;
}

static int fails, checked;
static void same(const char *what, const uint32_t *a, int n, const result *t, const result *v, int edx) {
  checked++;
  if (t->eax == v->eax && (!edx || t->edx == v->edx) && t->abi_ok && v->abi_ok) return;
  if (fails++ < 20) {
    fprintf(stderr, "FAIL lib: %s(", what);
    for (int k = 0; k < n; k++) fprintf(stderr, "%s0x%x", k ? ", " : "", a[k]);
    fprintf(stderr, "): translated eax 0x%x edx 0x%x abi %d, native eax 0x%x edx 0x%x abi %d\n", t->eax, t->edx,
            t->abi_ok, v->eax, v->edx, v->abi_ok);
  }
}

static double bench_ns(rc_ctx *c, rc_fn f, const uint32_t *a, int n) {
  result o;
  struct timespec t0, t1;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  for (int k = 0; k < 200000; k++) run(c, f, a, n, &o);
  clock_gettime(CLOCK_MONOTONIC, &t1);
  return ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / 200000;
}

int crt_lib_probe(rc_ctx *c, const rc32_module *crt, int verbose, int bench) {
  static const char *const names[] = {"div", "ldiv", "strchr"};
  rc_fn tr[3], nv[3];
  uint32_t base = rc32_image_base("msvcr100.dll");
  for (int e = 0; e < 3; e++) {
    uint32_t g = rc32_image_export(base, names[e]);
    tr[e] = table_fn(crt, g);
    nv[e] = rc32_lookup(g);
    if (!tr[e] || !nv[e] || tr[e] == nv[e]) {
      fprintf(stderr, "FAIL lib: %s is not overridden (LP_NATIVE_MATH=0 or LP_NATIVE_MEM=0?)\n", names[e]);
      return 1;
    }
  }
  result t, v;

  // div, ldiv
  static const int32_t edge[] = {0, 1, -1, 2, -2, 3, -3, 7, -7, 10, -10, 100, -100, 255, 256, -256, 1000003,
                                 INT_MAX, INT_MAX - 1, INT_MIN, INT_MIN + 1, 0x40000000, -0x40000000};
  int ne = (int)(sizeof edge / sizeof edge[0]);
  for (int e = 0; e < 2; e++)
    for (int k = 0; k < ne * ne + 20000; k++) {
      int32_t n = k < ne * ne ? edge[k / ne] : (int32_t)rnd() >> (rnd() & 31);
      int32_t d = k < ne * ne ? edge[k % ne] : (int32_t)rnd() >> (rnd() & 31);
      if (!d || (d == -1 && n == INT_MIN)) continue;
      uint32_t a[2] = {(uint32_t)n, (uint32_t)d};
      run(c, tr[e], a, 2, &t);
      run(c, nv[e], a, 2, &v);
      same(names[e], a, 2, &t, &v, 1);
    }

  // strchr: every alignment, length 0..40, the bytes 1..255 in them, every c (and with bits above the byte's)
  uint32_t buf = w32_galloc(64 + 16);
  uint8_t *h = RC32_H(buf);
  for (int al = 0; al < 8; al++)
    for (int len = 0; len <= 40; len++)
      for (int fill = 0; fill < 6; fill++) {
        memset(h, 0x5a, 64 + 16);
        for (int i = 0; i < len; i++) h[al + i] = (uint8_t)(fill == 0 ? 'a' + i % 26 : 1 + (rnd() % 255));
        h[al + len] = 0;
        for (uint32_t ch = 0; ch < 0x200; ch += (fill ? 1 : 3)) {
          uint32_t cv = fill == 5 ? ch | (rnd() & 0xffffff00u) : ch;
          uint32_t a[2] = {buf + (uint32_t)al, cv};
          run(c, tr[2], a, 2, &t);
          run(c, nv[2], a, 2, &v);
          same("strchr", a, 2, &t, &v, 0);
        }
      }

  if (bench) {
    uint32_t a[2] = {123456789, -77};
    fprintf(stderr, "bench lib: div %.1f ns translated, %.1f native\n", bench_ns(c, tr[0], a, 2), bench_ns(c, nv[0], a, 2));
    strcpy((char *)h, "Learn a Song, sorted by artist");
    uint32_t s[2] = {buf, 'y'};
    fprintf(stderr, "bench lib: strchr (30 characters) %.1f ns translated, %.1f native\n", bench_ns(c, tr[2], s, 2),
            bench_ns(c, nv[2], s, 2));
  }
  if (verbose || fails) fprintf(stderr, "lib: %d calls compared, %d differ\n", checked, fails);
  return fails != 0;
}
