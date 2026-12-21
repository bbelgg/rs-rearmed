// crt_probe's formatting part: the native overrides of msvcr100's _vsnprintf, _snprintf, vsprintf, sprintf, _vscprintf
// and _scprintf (win-x86/shims/win32_crtfmt.c) against the translated exports they replace.
//
// - Binding: rc32_lookup of each export's address gives the override.
// - Differential: both run on the same formats and arguments, into a buffer filled with a marker first, with counts
//   that cut the output short, fit it exactly and leave room. Compared: every byte of the buffer, the result, the
//   return address and esp. The formats are the game's ("%f", "\"%s\" : ", ",\n") and every flag, width, precision
//   and size of the conversions the native one makes, on edge values (0, -0, ties such as 0.0078125, values that round
//   up to the next power of ten, the extremes of each size) and pseudo-random ones; and some it leaves to the CRT
//   (%e, %g, %p, wide strings), which must come out the same as well.
// - Benchmark (-bench): ns per call, translated vs native, for the game's formats.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc32.h"
#include "win32_shims.h"

int crt_fmt_probe(rc_ctx *c, const rc32_module *crt, int verbose, int bench);

#define SENT 0xfffffff0u  // the return address the calls below push
#define BUF 700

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

// a guest string of the probe's own (the arena never frees: each is made once per call site's text)
static uint32_t gstr(const char *s) { return w32_gstr(s); }

static uint32_t gbuf_all;  // the buffer the calls write to (filled with a marker before each)
typedef struct {
  uint32_t ret;
  int abi_ok;
  uint8_t buf[BUF];
} result;

// f([buf, [count,]] fmt, args...) for _snprintf / sprintf / _scprintf (va = 0), or with a va_list pointer for
// _vsnprintf / vsprintf / _vscprintf; has_buf 0: none (the _scprintf pair)
static void run(rc_ctx *c, rc_fn f, int has_buf, uint32_t buf, int has_count, uint32_t count, uint32_t fmt,
                const uint32_t *a, int n, int va, result *o) {
  uint64_t esp0 = c->r[4];
  uint32_t sp = (uint32_t)esp0 - 512, va_at = (uint32_t)esp0 - 256;  // the va_list's words above the call's frame
  memset(RC32_H(gbuf_all), 0xa5, BUF);
  uint32_t w[24], k = 0;
  if (has_buf) w[k++] = buf;
  if (has_count) w[k++] = count;
  w[k++] = fmt;
  if (va) {
    memcpy(RC32_H(va_at), a, 4 * (size_t)n);
    w[k++] = va_at;
  } else {
    for (int i = 0; i < n; i++) w[k++] = a[i];
  }
  sp -= 4 * k + 4;
  memcpy(RC32_H(sp + 4), w, 4 * k);
  uint32_t ra = SENT;
  memcpy(RC32_H(sp), &ra, 4);
  c->r[4] = sp;
  c->r[0] = 0xdeadbeef;
  c->ret_to = 0;
  f(c);
  o->abi_ok = c->ret_to == SENT && (uint32_t)c->r[4] == sp + 4;
  o->ret = (uint32_t)c->r[0];
  memcpy(o->buf, RC32_H(gbuf_all), BUF);
  c->r[4] = esp0;
}

enum { E_VSNPRINTF, E_SNPRINTF, E_VSPRINTF, E_SPRINTF, E_VSCPRINTF, E_SCPRINTF, E_N };
static const char *const ename[E_N] = {"_vsnprintf", "_snprintf", "vsprintf", "sprintf", "_vscprintf", "_scprintf"};
static rc_fn tr[E_N], nv[E_N];
static uint32_t gbuf;
static long ncase, nfail;
static int verb;

static void show(const char *what, const result *r, int len) {
  fprintf(stderr, "    %s: %d \"", what, (int)r->ret);
  for (int k = 0; k < len && k < 120; k++) fputc(r->buf[k] >= 32 && r->buf[k] < 127 ? r->buf[k] : '?', stderr);
  fprintf(stderr, "\"%s\n", r->abi_ok ? "" : " (return address or esp wrong)");
}

// one format with its arguments through each export, with counts around the output's length
static void check(rc_ctx *c, const char *fmt, const uint32_t *a, int n) {
  uint32_t g = gstr(fmt);
  result t, v;
  // the length, from sprintf (translated)
  run(c, tr[E_SPRINTF], 1, gbuf, 0, 0, g, a, n, 0, &t);
  int len = (int)t.ret;
  if (len < 0 || len > BUF - 8) return;
  const uint32_t counts[] = {0, 1, (uint32_t)(len > 0 ? len - 1 : 0), (uint32_t)len, (uint32_t)len + 1, BUF - 8, 0};
  for (int e = 0; e < E_N; e++) {
    int has_count = e == E_VSNPRINTF || e == E_SNPRINTF, va = e == E_VSNPRINTF || e == E_VSPRINTF || e == E_VSCPRINTF;
    int has_buf = e != E_VSCPRINTF && e != E_SCPRINTF;
    for (int ci = 0; ci < (has_count ? 7 : 1); ci++) {
      // the last: no buffer and a count of 0, which asks for the length (the game's JSON writer does, to size its own)
      uint32_t b = ci == 6 ? 0 : gbuf;
      run(c, tr[e], has_buf, b, has_count, counts[ci], g, a, n, va, &t);
      run(c, nv[e], has_buf, b, has_count, counts[ci], g, a, n, va, &v);
      ncase++;
      if (t.ret != v.ret || !v.abi_ok || memcmp(t.buf, v.buf, BUF)) {
        if (nfail++ < 60) {
          fprintf(stderr, "FAIL fmt: %s(\"%s\") count %u\n", ename[e], fmt, has_count ? counts[ci] : 0);
          show("translated", &t, len + 2);
          show("native    ", &v, len + 2);
        }
      } else if (verb && e == E_SNPRINTF && ci == 5) {
        show(fmt, &v, len);
      }
    }
  }
}
static void d2(double d, uint32_t *a) { memcpy(a, &d, 8); }

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint64_t next(void) {
  rng = rng * 6364136223846793005ull + 1442695040888963407ull;
  return rng;
}

static double bench_fn(rc_ctx *c, rc_fn f, const char *fmt, const uint32_t *a, int n, long iters) {
  uint32_t g = gstr(fmt);
  result r;
  struct timespec t0, t1;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  for (long k = 0; k < iters; k++) run(c, f, 1, gbuf, 1, 64, g, a, n, 1, &r);
  clock_gettime(CLOCK_MONOTONIC, &t1);
  return ((double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec)) / (double)iters;
}

int crt_fmt_probe(rc_ctx *c, const rc32_module *crt, int verbose, int bench) {
  uint32_t base = rc32_image_base("msvcr100.dll");
  verb = verbose;
  for (int e = 0; e < E_N; e++) {
    uint32_t g = rc32_image_export(base, ename[e]);
    tr[e] = table_fn(crt, g);
    nv[e] = rc32_lookup(g);
    if (!tr[e] || !nv[e] || tr[e] == nv[e]) {
      fprintf(stderr, "FAIL fmt: %s is not overridden (LP_NATIVE_FMT=0?)\n", ename[e]);
      return 1;
    }
  }
  gbuf = gbuf_all = w32_galloc(BUF);
  uint32_t a[8];

  // the game's JSON writer's
  const char *lits[] = {",\n", "{\n", "}", "[\n", "]", "\n", "null", "", "100%%", "%%d", "a%%b%%"};
  for (size_t k = 0; k < sizeof lits / sizeof lits[0]; k++) check(c, lits[k], a, 0);
  const char *strs[] = {"", "x", "Rocksmith", "PlayNextLevel", "a string longer than the widths below, to be cut"};
  const char *sfmts[] = {"\"%s\" : ", "\"%s\"", "%s", "%10s|", "%-10s|", "%.3s|", "%.0s|", "%05s|", "%-05s|",
                         "%*s|", "%-*s|", "%.*s|", "%hs|", "%Ls|", "%ls|", "%S|"};
  for (size_t f = 0; f < sizeof sfmts / sizeof sfmts[0]; f++)
    for (size_t s = 0; s <= sizeof strs / sizeof strs[0]; s++) {
      uint32_t p = s < sizeof strs / sizeof strs[0] ? gstr(strs[s]) : 0;  // and a null pointer
      int star = strchr(sfmts[f], '*') != 0;
      if (strchr(sfmts[f], 'l') || strchr(sfmts[f], 'S')) {  // wide: a wide string, left to the CRT
        uint32_t wsz = w32_galloc(16);
        memcpy(RC32_H(wsz), "a\0b\0c\0\0\0", 8);
        p = s ? wsz : 0;
      }
      if (star) {
        for (int w = -12; w <= 12; w += 6) {
          a[0] = (uint32_t)w;
          a[1] = p;
          check(c, sfmts[f], a, 2);
        }
      } else {
        a[0] = p;
        check(c, sfmts[f], a, 1);
      }
    }
  const char *cfmts[] = {"%c", "%5c|", "%-3c|", "%05c|", "[%c]", "%hc", "%lc", "%C"};
  const uint32_t chars[] = {'A', ' ', 0, 0xe9, 0x141};
  for (size_t f = 0; f < sizeof cfmts / sizeof cfmts[0]; f++)
    for (size_t k = 0; k < sizeof chars / sizeof chars[0]; k++) {
      a[0] = chars[k];
      check(c, cfmts[f], a, 1);
    }

  // integers: every flag, width, precision and size
  const char *ifmts[] = {"%d", "%i", "%u", "%x", "%X", "%o", "%5d|", "%-5d|", "%05d|", "%+d", "% d", "%+ d", "%.3d",
                         "%.0d|", "%.0x|", "%8.3d|", "%-8.3x|", "%08.3d|", "%#x", "%#X", "%#o", "%#08x|", "%#.0o|",
                         "%#5o|", "%ld", "%lu", "%lx", "%hd", "%hu", "%hx", "%Id", "%I32d", "%I32x", "%+05d|", "%- 6d|",
                         "%0-6d|", "%*d|", "%-*d|", "%.*d|", "%d%%", "%3.d|", "%600d", "%.600d", "%hhd", "%n", "%p",
                         "%Iq"};
  const uint32_t ints[] = {0, 1, (uint32_t)-1, 7, 42, 255, 0x7fffffff, 0x80000000u, 0xffff8000u, 0x8000, 0x12345678,
                           (uint32_t)-12345, 1000000};
  for (size_t f = 0; f < sizeof ifmts / sizeof ifmts[0]; f++)
    for (size_t k = 0; k < sizeof ints / sizeof ints[0]; k++) {
      if (!strcmp(ifmts[f], "%n")) {  // a pointer to an int: left to the CRT (it refuses it, as %n is off)
        continue;
      }
      if (strchr(ifmts[f], '*')) {
        for (int w = -9; w <= 9; w += 3) {
          a[0] = (uint32_t)w;
          a[1] = ints[k];
          check(c, ifmts[f], a, 2);
        }
      } else {
        a[0] = ints[k];
        check(c, ifmts[f], a, 1);
      }
    }
  const char *lfmts[] = {"%I64d", "%I64u", "%I64x", "%I64X", "%lld", "%llu", "%llx", "%#I64x", "%+I64d", "%20I64d|",
                         "%-20lld|", "%.25I64d"};
  const uint64_t longs[] = {0, 1, (uint64_t)-1, 0x7fffffffffffffffull, 0x8000000000000000ull, 0x123456789abcdefull,
                            (uint64_t)-1234567890123ll, 4294967296ull};
  for (size_t f = 0; f < sizeof lfmts / sizeof lfmts[0]; f++)
    for (size_t k = 0; k < sizeof longs / sizeof longs[0]; k++) {
      memcpy(a, &longs[k], 8);
      check(c, lfmts[f], a, 2);
    }
  // several conversions in one call, the arguments one after another
  a[0] = 5;
  a[1] = gstr("five");
  d2(5.5, a + 2);
  a[4] = 'z';
  check(c, "%d %s %f %c|%5.1f|%-4d|", a, 7);

  // %f: the game's, and every flag, precision and width, on edge and random values
  const char *ffmts[] = {"%f", "%lf", "%.0f", "%.1f", "%.2f", "%.3f", "%.4f", "%.6f", "%.9f", "%.10f", "%.12f",
                         "%.15f", "%.17f", "%.20f", "%.40f", "%10.4f|", "%-12.5f|", "%+f", "% f", "%#.0f", "%08.3f|",
                         "%+012.2f|", "%-+9.1f|", "%*.*f|", "%Lf", "%e", "%E", "%g", "%G", "%.3e", "%10.3g|", "%a"};
  double vals[512];
  int nv_ = 0;
  const double edge[] = {0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 0.25, 0.125, 0.0625, 0.0078125, -0.0078125, 0.5078125,
                         1.0 / 3, 2.0 / 3, -2.0 / 3, 0.1, 0.2, 0.3, 0.7, 1.005, 2.675, 1.15, 1.25, 1.35, 9.5, 10.5,
                         0.05, 0.005, 0.0005, 0.00005, 0.000005, 0.0000005, 0.00000049999999999999999, 9.9999995e-7,
                         0.9999995, 0.99999949999, 999999.9999995, 9.999999999, 99.99999999, 123456.789,
                         3.14159265358979,
                         1e-7, 1e-10, 1e-300, 4.9e-324, 1e5, 1e9, 1e10, 1e11, 1e12, 1e15, 1e16, 1e17, 1e20, 1e22,
                         1.7976931348623157e308, 4294967296.0, 2147483647.5, 0.1f, 0.3f, 1.1f, 3.4028235e38f,
                         1.17549435e-38f, 100.0f / 3, 12345678.0009765625, 98765432.9990234375, 0.0001220703125,
                         0x1.18acca3798086p+10,  // 1122.6998423561758 4999999962...: 25 digits round to a 5 and zeros
                         8368377975047.84375,    // an exact tie after 17 digits that the CRT rounds up
                         INFINITY, -INFINITY, NAN};
  for (size_t k = 0; k < sizeof edge / sizeof edge[0]; k++) vals[nv_++] = edge[k];
  for (int k = 0; k < 128; k++)  // ties
    vals[nv_++] = (double)((next() >> 41) & 0x7fffff) / 128.0 * (k & 1 ? 1 : -1) / 64.0;
  for (int k = 0; k < 40; k++)  // exact ties at the 18th digit: an integer of 8 digits and a fraction of 10
    vals[nv_++] = (double)(next() % 100000000) + (double)(2 * (next() % 512) + 1) / 1024.0;
  for (int k = 0; k < 120; k++) {  // random magnitudes, and float32 values as the game's are
    double m = (double)(next() >> 11) / 9007199254740992.0, e = (double)((int)(next() % 26) - 12);
    double x = m * pow(10.0, e) * (next() & 1 ? -1 : 1);
    vals[nv_++] = k & 1 ? (double)(float)x : x;
  }
  for (size_t f = 0; f < sizeof ffmts / sizeof ffmts[0]; f++)
    for (int k = 0; k < nv_; k++) {
      if (strchr(ffmts[f], '*')) {
        a[0] = 14;
        a[1] = 3;
        d2(vals[k], a + 2);
        check(c, ffmts[f], a, 4);
      } else {
        d2(vals[k], a);
        check(c, ffmts[f], a, 2);
      }
    }
  fprintf(stderr, "fmt: %ld cases, %ld differ from the translated CRT\n", ncase, nfail);

  if (bench) {
    const struct { const char *fmt; int n; double d; uint32_t s; } b[] = {
        {",\n", 0, 0, 0}, {"\"%s\" : ", 1, 0, 1}, {"%f", 2, 0.30000001192092896, 0}, {"%f", 2, 12345.678, 0}};
    for (size_t k = 0; k < sizeof b / sizeof b[0]; k++) {
      if (b[k].s) a[0] = gstr("ProfileKey");
      else d2(b[k].d, a);
      double tt = bench_fn(c, tr[E_VSNPRINTF], b[k].fmt, a, b[k].n, 100000);
      double tn = bench_fn(c, nv[E_VSNPRINTF], b[k].fmt, a, b[k].n, 1000000);
      fprintf(stderr, "bench _vsnprintf(\"%s\"): translated %.0f ns, native %.0f ns\n", b[k].fmt, tt, tn);
    }
  }
  return nfail != 0;
}
