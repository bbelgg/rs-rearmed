// pair_probe's part for what the native functions leave to the pair (win32_crt*.c): a text that is no text, a buffer that is
// too small, the odd number formats, a date before 1970, a name of a type. Our own pair (win32_crtown.c) has a function for
// each such call; here it lies beside a translated pair, under names of its own, and answers beside it.
//
//   pair_probe CRT -left [types.txt]
//
// First the probes of the strings, numbers and formats (api_probe.c, fmt_probe.c), which compare many made-up calls: with
// w32_crt_left set, what a native function leaves is ours to answer there too. Then the calls below, one by one. Compared are
// the result, errno, whether the invalid parameter handler was called, and every byte of the memory that they were given.
// types.txt: decorated names of types, one a line, for the names that people read; there are some here already.
//
// Against Microsoft's pair: Wine's answers some of these otherwise.
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "rc32_x87.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

int crt_left_probe(rc_ctx *c, const char *types, const rc32_module *pair);
int crt_api_probe(rc_ctx *c, int verbose, int bench, long times);
int crt_fmt_probe(rc_ctx *c, const rc32_module *crt, int verbose, int bench);
int crt_halfway(const char *t, int bits);  // api_probe.c

rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c

#define ROOM 4096
#define SENT 0xfffffff0u
typedef struct { uint32_t eax, edx, err, refused, fell, words[3]; double d; uint8_t mem[ROOM], tm[36]; } answer;
static rc_ctx *C;
static uint32_t mem, err_at, crt, refused;  // the memory that the calls are given: buffers of 512 bytes
static long asked, differ, crashed, ties;
static sigjmp_buf fell;
static volatile sig_atomic_t falls;  // a call is under way
static void on_fall(int sig) {
  if (falls) siglongjmp(fell, 1);
  signal(sig, SIG_DFL);
}
static int undo;  // what a call wrote is taken back after it, so that the next one's place shows whether that writes there
static int say;  // LEFT_SAY: each call before it is made
#define BUFFER(k) (mem + 512 * (uint32_t)(k))
#define T(g) ((char *)RC32_H(g))
static uint64_t on_refused(rc_ctx *c, uint32_t self, const uint32_t *a) { return refused++, 0; }

static uint64_t rng = 0x853c49e6748fea9bull;
static uint32_t rnd(uint32_t n) {
  rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
  return (uint32_t)((rng >> 16) % n);
}

static void ask(rc_fn fn, uint32_t ecx, const uint32_t *a, int n, char kind, answer *o) {
  uint32_t esp = (uint32_t)C->r[4], sp = esp - 4 * (uint32_t)n - 260;
  memcpy(T(sp + 4), a, 4 * (size_t)n);
  w32_wr32(sp, SENT);
  C->r[4] = sp, C->r[1] = ecx, C->r[0] = C->r[2] = 0xdeadbeef;
  C->fpu.top = 0, C->fpu.tag = 0xff;
  w32_wr32(err_at, 77);
  refused = 0;
  o->fell = 0, falls = 1;
  if (!sigsetjmp(fell, 1)) fn(C);
  else o->fell = 1;
  falls = 0;
  o->words[0] = C->fpu.cw, o->words[1] = C->fpu.sw & 0x3f, o->words[2] = C->mxcsr;
  o->eax = (uint32_t)C->r[0], o->edx = (uint32_t)C->r[2], o->refused = refused, o->err = w32_rd32(err_at);
  o->d = kind == 'd' ? C->fpu.st[C->fpu.top & 7] : 0;
  C->fpu.top = 0, C->fpu.tag = 0xff;
  if (kind == 't' && o->eax) memcpy(o->tm, T(o->eax), 36);
  memcpy(o->mem, T(mem), ROOM);
  C->r[4] = esp;
}
// kind: 'i' an int, 'q' of 64 bits, 'd' a double, 'v' nothing, 't' a struct tm, 'z' whether there is something, 'h' a block
// with a text, 'e' the sign, 'f' an int with a float in the fourth buffer, of the first one's text: where that lies halfway
// between two floats the pair takes one or the other, as its 80 bits come out, and so either is right
static answer both_of[2];
static int both(char kind, const char *what, const char *name, int n, const uint32_t *a) {
  static uint8_t before[ROOM];
  uint32_t g = rc32_image_export(crt, name);
  rc_fn fn[2] = {rc32_image_translated("msvcr100.dll", name), g ? rc32_lookup(g) : 0};
  if (!fn[0]) return fprintf(stderr, "left: no %s\n", name), differ++, 0;
  if (!fn[1] || fn[1] == fn[0]) fn[1] = w32_own_fn(name);  // (no native one: ours itself)
  memcpy(before, T(mem), ROOM);
  uint16_t cw = C->fpu.cw, sw = C->fpu.sw;
  uint32_t sse = C->mxcsr;
  for (int k = 0; k < 2; k++) {
    if (say) fprintf(stderr, "left: %s %s: %s\n", k ? "ours" : "the pair", name, what);
    memcpy(T(mem), before, ROOM);
    C->fpu.cw = cw, C->fpu.sw = sw, C->mxcsr = sse;
    ask(fn[k], 0, a, n, kind, &both_of[k]);
  }
  if (undo) memcpy(T(mem), before, ROOM);
  // (memcpy_s: the native one gives the error alone, where the handler ends a Windows process with the defaults)
  const answer *x = &both_of[0], *y = &both_of[1];
  int same = x->err == y->err && (!x->refused == !y->refused || !strcmp(name, "memcpy_s")) && !memcmp(x->mem, y->mem, ROOM) &&
             !memcmp(x->words, y->words, sizeof x->words);
  switch (kind) {
    case 'f': {
      float p, q;
      memcpy(&p, x->mem + 512 * 3, 4), memcpy(&q, y->mem + 512 * 3, 4);
      if (p != q && crt_halfway((const char *)x->mem, 24)) memcpy(both_of[1].mem + 512 * 3, &p, 4), ties++;
      same = x->eax == y->eax && x->err == y->err && !memcmp(x->mem, y->mem, ROOM);
      break;
    }
    case 'i': same &= x->eax == y->eax; break;
    case 'q': same &= x->eax == y->eax && x->edx == y->edx; break;
    case 'd':
      if (x->d != y->d && crt_halfway((const char *)x->mem, 53)) both_of[1].d = x->d, ties++;
      same &= !memcmp(&x->d, &y->d, 8);
      break;
    case 'D': {  // sscanf's double
      double p, q;
      memcpy(&p, x->mem + 512 * 3, 8), memcpy(&q, y->mem + 512 * 3, 8);
      if (p != q && crt_halfway((const char *)x->mem, 53)) memcpy(both_of[1].mem + 512 * 3, &p, 8), ties++;
      same = x->eax == y->eax && x->err == y->err && !memcmp(x->mem, y->mem, ROOM);
      break;
    }
    case 't': same &= !x->eax == !y->eax && (!x->eax || !memcmp(x->tm, y->tm, 36)); break;
    case 'z': same &= !x->eax == !y->eax; break;
    case 'h': same &= !x->eax == !y->eax && (!x->eax || !strcmp(T(x->eax), T(y->eax))); break;
    case 'e': same &= ((int)x->eax > 0) - ((int)x->eax < 0) == ((int)y->eax > 0) - ((int)y->eax < 0); break;
  }
  asked++;
  if (x->fell) return crashed++, 1;  // (the pair itself reads address 0: what ours does is as good)
  if (y->fell) same = 0;
  if (same) return 1;
  if (++differ > 4000) return 0;
  fprintf(stderr, "left: %s(", name);
  for (int k = 0; k < n; k++) fprintf(stderr, "%s0x%x", k ? ", " : "", a[k]);
  fprintf(stderr, ") %s: ", what);
  for (int k = 0; k < 2; k++) {
    const answer *o = &both_of[k];
    if (kind == 'd') fprintf(stderr, "%s%.17g", k ? ", the pair's " : "", both_of[!k].d);
    else fprintf(stderr, "%s0x%x", k ? ", the pair's " : "", both_of[!k].eax);
    o = &both_of[!k];
    if (o->fell) fprintf(stderr, " a crash");
    fprintf(stderr, " errno %d%s", o->err == 77 ? 0 : (int)o->err, o->refused ? " refused" : "");
  }
  if (memcmp(x->words, y->words, sizeof x->words))
    fprintf(stderr, "; the x87's words %x %x and SSE's %x, the pair's %x %x and %x", y->words[0], y->words[1], y->words[2], x->words[0], x->words[1], x->words[2]);
  for (uint32_t k = 0; k < ROOM; k++)
    if (x->mem[k] != y->mem[k]) {
      uint32_t at = k & ~511u;
      fprintf(stderr, "; buffer %u, byte %u: \"%.60s\"", k / 512, k % 512, (const char *)y->mem + at);
      for (uint32_t j = k; j < k + 8 && j < ROOM; j++) fprintf(stderr, " %02x", y->mem[j]);
      fprintf(stderr, ", the pair's \"%.60s\"", (const char *)x->mem + at);
      for (uint32_t j = k; j < k + 8 && j < ROOM; j++) fprintf(stderr, " %02x", x->mem[j]);
      break;
    }
  fprintf(stderr, "\n");
  return 0;
}
#define ASK(kind, what, name, ...) both(kind, what, name, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4), (uint32_t[]){__VA_ARGS__})
static void clean(void) { memset(T(mem), 0xa5, ROOM); }
static uint32_t put(int k, const char *s) { return strcpy(T(BUFFER(k)), s), BUFFER(k); }
static uint32_t put_wide(int k, const char *s) {
  uint16_t *d = RC32_H(BUFFER(k));
  do *d++ = (uint8_t)*s;
  while (*s++);
  return BUFFER(k);
}

// --- numbers from text -------------------------------------------------------------------------------------------------
static void numbers(void) {
  static const char *const f[] = {"strtol", "strtoul", "_strtoi64", "_strtoui64"};
  for (int k = 0; k < 4; k++) {
    clean();
    uint32_t t = put(0, " 12z"), e = BUFFER(1);
    ASK('q' - 8 * (k < 2), "no text", f[k], 0, e, 10), ASK('q' - 8 * (k < 2), "no text", f[k], 0, 0, 10);
    for (uint32_t base = 0; base < 40; base += base < 3 || base > 34 ? 1 : 8) ASK('q' - 8 * (k < 2), "a base", f[k], t, e, base);
    ASK('q' - 8 * (k < 2), "a base", f[k], t, 0, 0xffffffffu);
  }
  ASK('i', "no text", "atoi", 0), ASK('q', "no text", "_atoi64", 0), ASK('d', "no text", "atof", 0);
  ASK('d', "no text", "strtod", 0, BUFFER(1)), ASK('d', "no text", "strtod", 0, 0);
  static const uint32_t v[] = {0, 1, 12345, 0xffffffffu, 0x80000000u, 0xfffffff6u};
  for (int k = 0; k < 6; k++)
    for (uint32_t size = 0; size < 14; size++)
      for (uint32_t radix = 0; radix < 38; radix += radix < 2 || radix > 35 ? 1 : 4) {
        clean();
        ASK('i', "a small buffer, a base", "_itoa_s", v[k], BUFFER(0), size, radix);
        if (!k) ASK('i', "no buffer", "_itoa_s", v[k], 0, size, radix);
      }
}
static void real(const char *t, const char *what) {
  clean();
  uint32_t g = put(0, t);
  ASK('d', t, "strtod", g, BUFFER(3)), ASK('d', t, "atof", g);
  for (int l = 0; l < 2; l++) {
    put(1, l ? "%lf" : "%f");
    ASK(l ? 'D' : 'f', t, "sscanf", g, BUFFER(1), BUFFER(3));
  }
}
static void reals(void) {
  static const char *const t[] = {"-0", "-0.0", "-0e5", "-0e-999", "1e400", "-1e400", "1e-400", "-1e-400", "4.9e-324", "2.4e-324", "2.5e-324", "1e-323", "2.2250738585072014e-308",
      "2.2250738585072011e-308", "2.2250738585072e-308", "1.7976931348623157e308", "1.7976931348623158e308", "1.7976931348623159e308",
      "1.8e308", "1e308", "1e309", "3.4028234e38", "3.4028235e38", "3.4028236e38", "3.5e38", "1e39", "1.17549435e-38", "1.1e-38", "1e-40", "1e-45", "7e-46",
      "1e-46", "1e99999", "1e-99999", "1e5000", "0e5000", "0e-99999", "9007199254740993", "9007199254740995", "0.1e-400", "1e", "1e+",
      "1.5e+", "-", "+", ".", "-.", ".e5", "1e 5", "1d5", "1D5", "1d", "inf", "nan", "0x10", "00000000000000000000000000001",
      "123456789012345678901234567890", "1234567890123456789012345678901234567890e-20", "0.00000000000000000000000000000000001234567890123456789012",
      "1.00000000000000011102230246251565404236316680908203125", "1.00000000000000011102230246251565404236316680908203124",
      "1.00000000000000011102230246251565404236316680908203126", "1.00000000000000033306690738754696212708950042724609375", "0.500000059604644775390625",
      "0.50000005960464477", "16777217", "16777219", "16777217.0000001", "8388608.5", "8388609.5", "33554434", "33554435", "33554437", "33554438"};
  for (size_t k = 0; k < sizeof t / sizeof t[0]; k++) real(t[k], "");
  char s[1200];
  long before = differ, asked0 = asked;
  for (int k = 0; k < 6000; k++) {  // halfway between two doubles, or two floats, and next to that
    uint64_t b = (uint64_t)(1023 - 60 + (int)rnd(120)) << 52 | ((uint64_t)rnd(1u << 26) << 26 | rnd(1u << 26));
    double d;
    if (k & 1) b &= ~((1ull << 29) - 1), b |= 1ull << 28;
    memcpy(&d, &b, 8);
    if (k & 1) {
      snprintf(s, sizeof s, "%.*e", 40, d);
    } else {
      uint64_t up = b + 1;
      double e;
      memcpy(&e, &up, 8);
      long double m = ((long double)d + (long double)e) / 2;
      snprintf(s, sizeof s, "%.*Le", 55, m);
    }
    char *x = strchr(s, 'e');
    switch (rnd(6)) {
      case 0: x[-1] = (char)('0' + rnd(10)); break;
      case 1: memmove(x - 20, x, strlen(x) + 1); break;  // (cut short: a little less)
      case 2: memmove(x - 30, x, strlen(x) + 1); break;
      case 3: x[-1 - (int)rnd(20)] = (char)('0' + rnd(10)); break;
      default: break;
    }
    real(s, "near a tie");
  }
  for (int k = 0; k < 12000; k++) {  // a little above or below halfway, by 1 to 2^-32 of the gap
    uint64_t odd = k & 1 ? 1ull << 24 | rnd(1u << 24) | 1 : 1ull << 53 | (uint64_t)rnd(1u << 27) << 26 | rnd(1u << 26) | 1;
    uint64_t f = (1000000000000000000ull >> rnd(32)) / 1000 * rnd(1000);
    if (rnd(2) && f) odd--, f = 1000000000000000000ull - f;
    char t[64];
    int n = snprintf(t, sizeof t, "%llu%018llu", (unsigned long long)odd, (unsigned long long)f), by = (int)rnd(12) - 4;
    int point = n - 18 - by;
    if (point < 1) continue;
    snprintf(s, sizeof s, "%.*s.%se%d", point, t, t + point, by);
    real(s, "beside a tie");
  }
  for (int k = 0; k < 3000; k++) {  // the ends of the range
    snprintf(s, sizeof s, "%u.%ue%s%u", rnd(10), rnd(1000000000), rnd(2) ? "-" : "", rnd(3) ? 300 + rnd(30) : 36 + rnd(12));
    real(s, "far out");
  }
  fprintf(stderr, "left: numbers with a point: %ld asked, %ld differ\n", asked - asked0, differ - before);
}

// --- the scanf family ---------------------------------------------------------------------------------------------------
static void scans(void) {
  static const char *const f[] = {"%d", "%0d", "%1d", "%2d", "%3x", "%2x", "%1x", "%i", "%2i", "%o", "%p", "%n", "%d%n", "%hd", "%hhd", "%lld",
      "%I64d", "%I32d", "%Id", "%wd", "%Ld", "%y", "%d%y", "%5f", "%3f", "%1f", "%2f", "%f%f", "%e%c", "%lf%s", "%Lf", "%hf", "%f%n", "%c", "%3c", "%5c",
      "%s", "%2s", "%S", "%ls", "%hs", "%C", "%lc", "%3C", "%[a-z]", "%[z-a]", "%[^,]", "%[]a]", "%[^]a]", "%[a-]", "%l[a-z]", "%*[a-z]%d",
      "%*d%d", "%d %%", "%d%%%d", "a%db", " %d , %d ", "%s%s%s", "%", "%5", "%*", "%d,", "%u%u", "%ld%hu", "%X", "%G", "%E", "%*n%d", "%*f%d", "%2c%2c%s", "%n%d", "%0s",
      "%0c", "%0f", "%0x", "%0i", "%1i", "%5%", "%*y%d", "%hhf", "%2e", "%4f%s", "%5e%s", "%3i%s", "%c%c%c", "%*c%c", "%5[0-9]%s", "%5s%s", "a%n", " %n", "%*5", "%h", "%l", "%d%"};
  static const char *const t[] = {"", " ", "12", "12 34", "-12", "+7", "0x1f", "0x", "0xg", "0", "010", "08", "1.5", "1.5e3", "1.5e", "1e+", "-.5", ".", "-", "1.2.3",
      "abc", "abc def ghi", "a12b", "12,34", " 12 , 34 ", "12%34", "99999999999999999999", "4294967297", "inf", "zz", "]a", "a-z", "1d5", "  0x7F xyz", "1e400", "-0", "-0.0", "3e-46", "y12", "%", "ab", "0x1p3", "+-1", "1.5e+", "1.5e+7x", "-0x12"};
  for (int sized = 0; sized < 2; sized++)
    for (size_t k = 0; k < sizeof f / sizeof f[0]; k++)
      for (size_t j = 0; j < sizeof t / sizeof t[0]; j++) {
        clean();
        char what[200];
        snprintf(what, sizeof what, "\"%s\" by \"%s\"", t[j], f[k]);
        uint32_t a[12] = {put(0, t[j]), put(1, f[k])}, w[12], n = 2;
        for (const char *p = f[k]; (p = strchr(p, '%')) && p[1]; p += 1 + (p[1] == '%')) {  // the places, with their sizes
          const char *q = p + 1 + strspn(p + 1, "0123456789hlwLI");
          if (p[1] == '*' || p[1] == '%' || n > 8) continue;
          a[n] = BUFFER(1 + n / 2) + 8 * (n & 1), n++;
          if (sized && strchr("csCS[", *q)) a[n++] = j % 3 ? 100 : 3;
        }
        for (int extra = 0; extra < 3 && n < 12; extra++) a[n++] = BUFFER(7);
        both('i', what, sized ? "sscanf_s" : "sscanf", (int)n, a);
        if (!sized) continue;
        memcpy(w, a, sizeof w);
        put_wide(0, t[j]), put_wide(1, f[k]);
        both('i', what, "swscanf_s", (int)n, w);
      }
  clean();
  put(0, "1"), put(1, "%d");
  ASK('i', "no text", "sscanf", 0, BUFFER(1), BUFFER(2)), ASK('i', "no format", "sscanf", BUFFER(0), 0, BUFFER(2));
  ASK('i', "no text", "sscanf_s", 0, BUFFER(1), BUFFER(2)), ASK('i', "no text", "swscanf_s", 0, BUFFER(1), BUFFER(2));
}

// --- the printf family: what fmt_probe.c hasn't ---------------------------------------------------------------------------
static uint32_t two(double d, int hi) { uint32_t w[2]; memcpy(w, &d, 8); return w[hi]; }
static void prints(void) {
  static const char *const f[] = {"%e", "%.0e", "%#.0e", "%.3E", "%15.2e|", "%-15.2e|", "%015.2e|", "%+e", "% e", "%.20e", "%g", "%.0g", "%.1g", "%.3g", "%.10g", "%.17g",
      "%.25g", "%#g", "%#.3g", "%G", "%12g|", "%-12g|", "%012g|", "%+g", "%.4G", "%a", "%A", "%.0a", "%.1a", "%.3a", "%.13a", "%.20a", "%#.0a", "%20a|", "%-20a|", "%020a|", "%+a",
      "%f", "%.0f", "%#.0f", "%.2f", "%.1f", "%.3f", "%.4f", "%.5f", "%.8f", "%.30f", "%12.2f|", "%-12.2f|", "%012.2f|", "%+.2f", "%hf", "%lf", "%Lf", "%llf", "%I64f",
      "%.600f", "%.512f", "%.513e", "%.160f", "%.170f", "%.400g", "%F"};
  static const double v[] = {0, -0.0, 1, -1, 0.1, 0.5, 1.5, 2.5, 9.5, 9.96, 99.5, 0.00001, 0.0001, 0.00012345, 123456, 1234567, 999999.5, 9999995, 1e10, 1e15, 1e16, 1e17, 1e18, 1e22, 1e100,
      1e300, 1.7976931348623157e308, 2.2250738585072014e-308, 4.9406564584124654e-324, 1e-10, 1e-100, 3.14159265358979, 12345678.0009765625, 0.0078125,
      1122.69984235617584999999962, 65536.03125, 1.0000000000000002, 15.96875, 0.99999999999999989, __builtin_inf(), -__builtin_inf()};
  for (size_t k = 0; k < sizeof f / sizeof f[0]; k++)
    for (size_t j = 0; j < sizeof v / sizeof v[0] + 4; j++) {
      static const uint64_t odd[4] = {0x7ff8000000000000ull, 0xfff8000000000000ull, 0x7ff0000000000001ull, 0xfff8000000000001ull};
      double d;
      if (j < sizeof v / sizeof v[0]) d = v[j];
      else memcpy(&d, &odd[j - sizeof v / sizeof v[0]], 8);
      char what[100];
      snprintf(what, sizeof what, "\"%s\" of %.17g", f[k], d);
      clean();
      ASK('i', what, "_snprintf", BUFFER(0), 1024, put(4, f[k]), two(d, 0), two(d, 1));
    }
  static const char *const w[] = {"%p", "%#p", "%20p|", "%-20p|", "%020p|", "%.3p", "%hp", "%lp", "%llp", "%I64p", "%n", "%hn", "%y", "%5y|", "%-5y|", "%5%|", "%-5%|", "%05%", "%?", "%",
      "%5", "%-", "%.", "%l", "%h", "%hhd", "%hld", "%lhd", "%I", "%Id", "%I32d", "%I64d", "%I3d", "%I6d", "%Iy", "%wd", "%Ld", "%qd", "%zd", "%jd", "%td", "%.0d", "%+.0d", "%#.0o",
      "%#o", "%.600d", "%600d", "%#x", "%#X", "%#.3x", "%#08x", "%08.3d|", "%+u", "% u", "%+x", "% d", "%+ d", "%B", "%b", "%v", "%m", "%k", "%U", "%D", "%O", "%P", "%Z", "%wZ"};
  static const uint32_t x[] = {0, 1, 0xffffffffu, 0x1234abcd};
  for (size_t k = 0; k < sizeof w / sizeof w[0]; k++)
    for (int j = 0; j < 4; j++) {
      if (strchr(w[k], 'Z') && x[j]) continue;
      clean();
      ASK('i', w[k], "_snprintf", BUFFER(0), 1024, put(4, w[k]), x[j], 0, x[j], 0);
      if (!strchr(w[k], 'Z')) ASK('i', w[k], "_vscprintf", BUFFER(4), BUFFER(6));
    }
  static const char *const s[] = {"%s", "%S", "%ls", "%hs", "%hS", "%lS", "%ws", "%10S|", "%-10S|", "%.2S|", "%.0S|", "%05S|", "%c", "%C", "%lc", "%hc", "%hC", "%lC", "%5C|", "%-5C|", "%I64s"};
  static const char *const texts[] = {"", "abcdef", "a\xe9z"};
  for (int wide = 0; wide < 2; wide++)
    for (size_t k = 0; k < sizeof s / sizeof s[0]; k++)
      for (int j = 0; j < 9; j++) {
        clean();
        uint32_t t, ch = 0;
        int is16 = strpbrk(s[k], "lw") ? 1 : strchr(s[k], 'h') ? 0 : wide ^ (strpbrk(s[k], "SC") != 0);
        if (strpbrk(s[k], "cC")) t = (uint32_t[]){0, 'a', 0xe9, 0x141, 0x4e2d, 0xffff, 0x10041, 0x80, 0xff}[j], ch = 1;
        else if (j < 3) t = is16 ? put_wide(5, texts[j]) : put(5, texts[j]);
        else if (j == 3) t = 0;
        else if (j == 4 && is16) t = put_wide(5, "ab?d"), *(uint16_t *)RC32_H(t + 4) = 0x4e2d;
        else break;
        char what[100];
        snprintf(what, sizeof what, "%s\"%s\" of %s%x", wide ? "L" : "", s[k], ch ? "character 0x" : "text ", ch ? t : (uint32_t)j);
        if (wide) ASK('i', what, "_snwprintf", BUFFER(0), 200, put_wide(4, s[k]), t), ASK('i', what, "_vswprintf", BUFFER(0), BUFFER(4), (w32_wr32(BUFFER(7), t), BUFFER(7)));
        else ASK('i', what, "_snprintf", BUFFER(0), 200, put(4, s[k]), t), ASK('i', what, "sprintf_s", BUFFER(0), 200, BUFFER(4), t);
      }
  for (int k = 0; k < 4; k++) {  // a counted text
    clean();
    uint32_t t = k & 1 ? put_wide(5, "abcdef") : put(5, "abcdef");
    w32_wr32(BUFFER(6), 0x00080004), w32_wr32(BUFFER(6) + 4, k & 2 ? 0 : t);
    ASK('i', "a counted text", "_snprintf", BUFFER(0), 200, put(4, k & 1 ? "%9wZ|" : "%-9Z|"), BUFFER(6));
  }
  clean();
  uint32_t d = put(4, "%d"), b = BUFFER(0), va = BUFFER(6);
  static const char *const two_[] = {"_vsnprintf", "_snprintf"};
  for (int k = 0; k < 2; k++) {
    ASK('i', "no format", two_[k], b, 10, 0, va), ASK('i', "no buffer", two_[k], 0, 10, d, va), ASK('i', "no buffer, no room", two_[k], 0, 0, d, va);
    ASK('i', "no room", two_[k], b, 0, d, va), ASK('i', "any room", two_[k], b, 0xffffffffu, d, va);
  }
  ASK('i', "no format", "vsprintf", b, 0, va), ASK('i', "no buffer", "vsprintf", 0, d, va), ASK('i', "no buffer", "sprintf", 0, d, 1);
  ASK('i', "no format", "sprintf", b, 0, 1), ASK('i', "no format", "_vscprintf", 0, va), ASK('i', "no format", "_scprintf", 0, va);
  ASK('i', "no format", "_vswprintf", b, 0, va), ASK('i', "no buffer", "_vswprintf", 0, d, va), ASK('i', "no buffer", "_snwprintf", 0, 5, d, va);
  put_wide(4, "%d"), w32_wr32(va, 12345);
  for (uint32_t n = 0; n < 8; n++) ASK('i', "little room", "_snwprintf", b, n, d, 12345);
  put(4, "%d");
  for (uint32_t size = 0; size < 8; size++)
    for (uint32_t count = 0; count < 9; count++) {
      clean();
      put(4, "%d"), w32_wr32(va, 12345);
      uint32_t m = count == 8 ? 0xffffffffu : count;
      ASK('i', "little room", "_vsnprintf_s", b, size, m, d, va), ASK('i', "little room", "_snprintf_s", b, size, m, d, 12345);
      ASK('i', "no buffer", "_vsnprintf_s", 0, size, m, d, va), ASK('i', "no format", "_snprintf_s", b, size, m, 0, 12345);
      if (!count) ASK('i', "little room", "sprintf_s", b, size, d, 12345), ASK('i', "no buffer", "sprintf_s", 0, size, d, 12345), ASK('i', "no format", "sprintf_s", b, size, 0, 12345);
    }
}

// --- the calendar ---------------------------------------------------------------------------------------------------------
static uint32_t date(int k, const int32_t *t) { return memcpy(T(BUFFER(k)), t, 36), BUFFER(k); }
static void times(void) {
  static const int64_t t[] = {-1, -2, -43199, -43200, -43201, -86400, -1000000, 32535215999ll, 32535216000ll, 32535244799ll, 32535259199ll, 32535259200ll, 32535259201ll, 32536850399ll, 32536850400ll, 0x7fffffffffffffffll,
                              (int64_t)0x8000000000000000ull, 0, 1};
  static const char *const f[] = {"_gmtime64", "_localtime64"}, *const fs[] = {"_gmtime64_s", "_localtime64_s"};
  char what[100];
  for (int k = 0; k < 2; k++) {
    clean();
    ASK('t', "no time", f[k], 0), ASK('i', "no time", fs[k], BUFFER(0), 0), ASK('i', "no place", fs[k], 0, BUFFER(1)), ASK('i', "nothing", fs[k], 0, 0);
    for (size_t j = 0; j < sizeof t / sizeof t[0]; j++) {
      clean();
      w32_wr64(BUFFER(1), (uint64_t)t[j]);
      snprintf(what, sizeof what, "%lld", (long long)t[j]);
      ASK('t', what, f[k], BUFFER(1)), ASK('i', what, fs[k], BUFFER(0), BUFFER(1));
      for (size_t i = 0; k && i < sizeof t / sizeof t[0]; i++)
        ASK('d', "from negative times", "_difftime64", (uint32_t)t[j], (uint32_t)((uint64_t)t[j] >> 32), (uint32_t)t[i], (uint32_t)((uint64_t)t[i] >> 32));
    }
  }
  ASK('v', "no place", "_ftime64", 0), ASK('i', "no place", "_ftime64_s", 0);
  ASK('q', "no date", "_mktime64", 0), ASK('q', "no date", "_mkgmtime64", 0);
  static const int32_t d[][9] = {{0, 0, 0, 1, 0, 69, 0, 0, 0}, {59, 59, 23, 31, 11, 69, 0, 0, 0}, {-1, 0, 0, 1, 0, 70, 0, 0, 0}, {0, 0, 0, 0, 0, 70, 0, 0, 0}, {0, 0, 0, 1, 0, 68, 0, 0, 0},
      {0, 0, 0, 1, 0, 1100, 0, 0, 0}, {0, 0, 0, 1, 0, 1101, 0, 0, 0}, {0, 0, 0, 1, 0, 1102, 0, 0, 0}, {0, 0, 0, 1, 12, 1100, 0, 0, 0}, {0, 0, 0, 1, -1, 70, 0, 0, 0}, {0, 0, 0, 1, 2147483647, 70, 0, 0, 0},
      {0, 0, 0, 1, (int32_t)0x80000000, 70, 0, 0, 0}, {0, 0, 0, 2147483647, 0, 70, 0, 0, 0}, {2147483647, 2147483647, 2147483647, 1, 0, 70, 0, 0, 0}, {0, 0, 0, 1, 6, 112, 0, 0, 1}, {0, 0, 0, 1, 0, 112, 0, 0, 1},
      {0, 0, 0, 1, 6, 112, 0, 0, -1}, {0, 0, 0, 1, 0, 112, 0, 0, 2}, {0, 0, 0, 1, 24, 68, 0, 0, 0}, {0, 0, 0, 1, 0, -1, 0, 0, 0}, {0, 0, 0, 1, 0, 0, 0, 0, 0}, {0, 0, 0, 1, 0, 0, 0, 0, 1}, {0, 0, 1, 1, 0, 70, 0, 0, 1}, {0, 0, 0, 1, 0, 70, 0, 0, 1}};
  for (size_t k = 0; k < sizeof d / sizeof d[0]; k++)
    for (int j = 0; j < 2; j++) {
      clean();
      snprintf(what, sizeof what, "%d %d %d, %d.%d.%d, %d", d[k][0], d[k][1], d[k][2], d[k][3], d[k][4], d[k][5], d[k][8]);
      uint32_t g = date(0, d[k]);
      ASK('q', what, j ? "_mkgmtime64" : "_mktime64", g);
    }
  for (int k = 0; k < 20000; k++) {
    int32_t r[9];
    static const int32_t lo[9] = {-100, -100, -50, -400, -30, 66, 0, 0, -1}, n[9] = {300, 300, 100, 1000, 60, 1040, 7, 366, 3};
    for (int j = 0; j < 9; j++) r[j] = lo[j] + (int32_t)rnd((uint32_t)n[j]);
    if (k & 1) r[5] = 67 + (int32_t)rnd(5);
    clean();
    snprintf(what, sizeof what, "%d %d %d, %d.%d.%d, %d", r[0], r[1], r[2], r[3], r[4], r[5], r[8]);
    ASK('q', what, k & 2 ? "_mkgmtime64" : "_mktime64", date(0, r));
  }
  static const char *const s[] = {"%c", "%x", "%X", "%#c", "%#x", "%#X", "%U", "%W", "%#U", "%z", "%Z", "%#d", "%#H", "%#j", "%#Y", "%#y", "%#m", "%#a", "%#%", "%", "%q", "a%", "%E", "%Ey", "%w", "%I %p", "%h", "%e", "%D", "%T", "%n", "%G", "%y", "%Y", "%A %B %a %b", "%j", "%S", "%d", "%p", "%H", "%M", "%m"};
  static const int32_t days[][9] = {{5, 4, 3, 2, 0, 112, 1, 1, 0}, {59, 59, 23, 31, 11, 99, 5, 364, 0}, {0, 0, 0, 1, 0, 0, 0, 0, 0}, {0, 0, 12, 29, 1, 100, 2, 59, 0}, {60, 60, 24, 32, 12, 112, 7, 366, 0}, {-1, -1, -1, 0, -1, -1, -1, -1, 0},
      {0, 0, 0, 1, 0, 8099, 3, 5, 0}, {0, 0, 0, 1, 0, 8100, 4, 6, 0}, {0, 0, 0, 1, 0, -1900, 6, 7, 1}, {0, 0, 0, 1, 0, 112, 0, 0, 0}, {0, 0, 0, 8, 0, 112, 0, 7, 0}, {0, 0, 0, 7, 0, 112, 6, 6, 0},
      {0, 0, 0, 7, 0, 112, 6, 6, -1}, {0, 0, 0, 7, 0, 112, 6, 6, 2}};
  for (size_t k = 0; k < sizeof s / sizeof s[0]; k++)
    for (size_t j = 0; j < sizeof days / sizeof days[0]; j++)
      for (uint32_t size = 0; size < 200; size += size < 6 ? 1 : size < 40 ? 17 : 100) {
        clean();
        snprintf(what, sizeof what, "\"%s\" of day %d into %u", s[k], (int)j, size);
        ASK('i', what, "strftime", BUFFER(0), size, put(1, s[k]), date(2, days[j]));
      }
  clean();
  ASK('i', "no buffer", "strftime", 0, 10, put(1, "%Y"), date(2, days[0])), ASK('i', "no format", "strftime", BUFFER(0), 10, 0, BUFFER(2));
  ASK('i', "no date", "strftime", BUFFER(0), 10, BUFFER(1), 0), ASK('i', "no date asked", "strftime", BUFFER(0), 10, put(1, "a%%b"), 0), ASK('i', "no date asked", "strftime", BUFFER(0), 10, put(1, "ab"), 0);
  ASK('i', "no place", "_get_timezone", 0), ASK('i', "the zone", "_get_timezone", BUFFER(0)), ASK('i', "no place", "_get_daylight", 0), ASK('i', "summer", "_get_daylight", BUFFER(0));
  ASK('i', "the zone", "_get_timezone", BUFFER(0));
  int32_t west;
  fprintf(stderr, "left: the zone is %d s west of UTC\n", (memcpy(&west, both_of[0].mem, 4), (int)west));
}

// --- strings, the heap, sorting, paths ------------------------------------------------------------------------------------
static void strings(void) {
  static const char *const pairs[] = {"_stricmp", "strcoll", "_mbscmp", "_mbsicmp", "_wcsicmp", "_wcsicoll", "wcscoll", "_mbscspn", "_mbsstr"};
  for (int k = 0; k < 9; k++) {
    clean();
    uint32_t t = put_wide(0, "ab");
    ASK('i', "nothing first", pairs[k], 0, t), ASK('i', "nothing second", pairs[k], t, 0), ASK('i', "nothing", pairs[k], 0, 0);
  }
  static const char *const counted[] = {"_strnicmp", "_wcsnicmp", "_mbsnbcpy"};
  for (int k = 0; k < 3; k++)
    for (uint32_t n = 0; n < 2; n++) {
      clean();
      uint32_t t = put_wide(0, "ab");
      ASK('i', "nothing first", counted[k], 0, t, n), ASK('i', "nothing second", counted[k], t, 0, n), ASK('i', "nothing", counted[k], 0, 0, n);
    }
  static const char *const into[] = {"strcpy_s", "strcat_s", "strncpy_s", "wcsncpy_s", "wcsncat_s", "memmove_s", "memcpy_s"};
  for (int k = 0; k < 7; k++)
    for (uint32_t size = 0; size < 12; size++)
      for (uint32_t n = 0; n < 8; n++) {
        clean();
        int w = strchr(into[k], 'w') != 0, cat = strstr(into[k], "cat") != 0, m = *into[k] == 'm';
        uint32_t d = w ? put_wide(0, cat ? "xyz" : "") : put(0, cat ? "xyz" : ""), s = w ? put_wide(1, "abcdef") : put(1, "abcdef");
        uint32_t count = n == 7 ? 0xffffffffu : n;
        if (m && n == 7) count = 20;
        ASK('i', "a small buffer", into[k], d, size, s, count), ASK('i', "no buffer", into[k], 0, size, s, count), ASK('i', "no text", into[k], d, size, 0, count);
      }
  for (int k = 0; k < 2; k++)
    for (uint32_t size = 0; size < 6; size++) {
      clean();
      const char *f = k ? "_strupr_s" : "_strlwr_s";
      ASK('i', "a small buffer", f, put(0, "aBcD"), size), ASK('i', "no buffer", f, 0, size);
    }
  clean();
  put(0, "a b"), put(1, " "), w32_wr32(BUFFER(2), 0);
  ASK('z', "no text", "strtok_s", 0, BUFFER(1), BUFFER(2)), ASK('z', "no ends", "strtok_s", BUFFER(0), 0, BUFFER(2)), ASK('z', "no place", "strtok_s", BUFFER(0), BUFFER(1), 0);
  for (uint32_t n = 0; n < 8; n++)
    for (uint32_t size = 0; size < 520; size += size < 8 ? 1 : 128)
      for (int odd = 0; odd < 2; odd++) {
        clean();
        uint32_t s = put_wide(0, "abcd"), count = n == 7 ? 0xffffffffu : n;
        if (odd) *(uint16_t *)RC32_H(s + 4) = 0x4e2d;
        ASK('i', "wide text", "wcstombs", BUFFER(1), s, size), ASK('i', "wide text's length", "wcstombs", 0, s, size), ASK('i', "no text", "wcstombs", BUFFER(1), 0, size);
        ASK('i', "wide text", "wcstombs_s", BUFFER(2), BUFFER(1), size, s, count), ASK('i', "no place", "wcstombs_s", 0, BUFFER(1), size, s, count);
        ASK('i', "no buffer", "wcstombs_s", BUFFER(3), 0, size, s, count), ASK('i', "no text", "wcstombs_s", BUFFER(4), BUFFER(1), size, 0, count);
      }
  for (uint32_t ch = 0; ch < 0x400; ch += 7) ASK('i', "a character", "wctomb", BUFFER(0), ch), ASK('i', "a character's length", "wctomb", 0, ch);
  for (uint32_t ch = 250; ch < 0x10000; ch += ch < 0x500 ? 1 : 97)
    for (uint32_t m = 1; m < 0x200; m <<= 1) ASK('i', "a kind of character", "iswctype", ch, m);
  static const char *const is[] = {"isalpha", "isalnum", "isupper", "islower", "isdigit", "isxdigit", "isspace", "ispunct", "iscntrl"};
  for (int k = 0; k < 9; k++) ASK('i', "no character", is[k], 0xffffffffu);  // (past 255 there is nothing defined)

  ASK('h', "no text", "_strdup", 0);
  ASK('z', "too much", "malloc", 0xfffffff0u), ASK('z', "too much", "malloc", 0xf0000000u), ASK('z', "too much", "calloc", 0x10000, 0x10000), ASK('z', "too much", "calloc", 0xfffffff0u, 1);
  ASK('z', "too much", "realloc", 0, 0xfffffff0u), ASK('i', "no block", "_msize", 0);
  for (uint32_t a = 0; a < 9; a++) ASK('z', "an alignment", "_aligned_malloc", 0xfffffff0u, a), ASK('z', "an alignment", "_aligned_realloc", 0, 0xfffffff0u, a);
  ASK('z', "an alignment", "_aligned_malloc", 10, 0), ASK('z', "an alignment", "_aligned_malloc", 10, 3), ASK('z', "an alignment", "_aligned_malloc", 10, 24);

  uint32_t cmp = rc32_image_export(crt, "strcmp");
  clean();
  ASK('v', "nothing", "qsort", 0, 0, 4, cmp), ASK('v', "nothing of some", "qsort", 0, 3, 4, cmp), ASK('v', "no width", "qsort", BUFFER(0), 3, 0, cmp), ASK('v', "no function", "qsort", BUFFER(0), 3, 4, 0);
  ASK('i', "nothing", "bsearch", BUFFER(1), 0, 0, 4, cmp), ASK('i', "nothing of some", "bsearch", BUFFER(1), 0, 3, 4, cmp), ASK('i', "no width", "bsearch", BUFFER(1), BUFFER(0), 3, 0, cmp);
  ASK('i', "no function", "bsearch", BUFFER(1), BUFFER(0), 3, 4, 0), ASK('i', "no key", "bsearch", 0, BUFFER(0), 0, 4, cmp);
  static const char *const p[] = {"C:\\dir\\name.ext", "", "name", "C:x", "\\a\\b.c.d", "verylongnamewithoutend.extension"};
  for (int k = 0; k < 7; k++)
    for (uint32_t size = 0; size < 12; size++)
      for (int out = 0; out < 5; out++) {
        clean();
        uint32_t a[9] = {k < 6 ? put(0, p[k]) : 0};
        for (int j = 0; j < 4; j++) a[1 + 2 * j] = j == out ? 0 : BUFFER(1 + j), a[2 + 2 * j] = j == out && (size & 1) ? 0 : size;
        both('i', "small parts", "_splitpath_s", 9, a);
      }
  ASK('v', "no path", "_splitpath", 0, BUFFER(1), BUFFER(2), BUFFER(3), BUFFER(4));
  static const uint32_t bits[] = {0, 1, 0x10, 0x1f, 0x100, 0x300, 0x10000, 0x20000, 0x30000, 0x40000, 0x80000, 0x1000000, 0x2000000, 0x3000000, 0x9001f, 0x8001f, 0xffffffffu, 0x4, 0x400, 0x80000000u};
  for (int k = 0; k < 4000; k++) {
    C->fpu.cw = (uint16_t)((uint32_t[]){0x27f, 0x37f, 0x7f, 0x67f, 0xe3f, 0x1240}[rnd(6)]), C->mxcsr = (uint32_t[]){0x1f80, 0x9fc0, 0x1f00, 0x3f80, 0x7000, 0x9f80, 0x1fc0}[rnd(7)] | 0x20;  // (0 would be: not set, rc_stmxcsr)
    uint32_t v = bits[rnd(20)] | bits[rnd(20)], m = bits[rnd(20)] | bits[rnd(20)];
    clean();
    ASK('i', "a control word", "_controlfp_s", rnd(5) ? BUFFER(0) : 0, v, m);
  }
  C->fpu.cw = 0x27f, C->mxcsr = 0x1f80;
  for (uint32_t k = 0; k < 64; k++)
    for (uint32_t j = 0; j < 64; j += 7) {
      char what[40];
      sprintf(what, "x87 %02x, SSE %02x", k, j);
      C->fpu.sw = (uint16_t)k, C->mxcsr = 0x1f80 | j;
      ASK('i', what, "_clearfp", 0);
    }
  C->fpu.sw = 0, C->mxcsr = 0x1f80;
}

// --- the program, files -------------------------------------------------------------------------------------------------------
static void program(void) {
  static const uint32_t sig[] = {0, 1, 2, 4, 6, 8, 11, 15, 21, 22, 23, 100, 0xffffffffu}, fn[] = {0, 1, 0x1234, 2, 3, 4, 5, 0};
  for (int k = 0; k < 13; k++)
    for (int j = 0; j < 8; j++) ASK('i', "a signal", "signal", sig[k], fn[j]);
  for (uint32_t k = 0; k < 8; k++) ASK('i', "a mode", "_configthreadlocale", k - 3);
  ASK('i', "no name", "getenv", 0);
  ASK('i', "no function", "_beginthreadex", 0, 0, 0, 0, 0, 0);
  ASK('h', "a category", "setlocale", 0, 0), ASK('h', "a category", "setlocale", 6, 0), ASK('h', "a category", "setlocale", 0xffffffffu, 0), ASK('h', "the same", "setlocale", 0, put(0, "C"));
}
static const char *const modes[] = {"r", "rb", "rt", "r+", "rb+", "r+b", "rT", "r T", "  r", "r  ", "rbb", "r++", "rtb", "rbt", "rS", "rR", "rSR", "rc", "rn", "rcn", "rx", "", "x", "+r", "rN",
    "r,ccs=nothing", "ra", "rw", "r+c", "rcS", "r\tb"};
static void opened(const char *what, const char *name, const uint32_t *a, int n, uint32_t into) {
  if (both('z', what, name, n, a), into) return;
  for (int k = 0; k < 2; k++)
    if (both_of[k].eax) {
      answer o;
      rc_fn f = k ? rc32_lookup(rc32_image_export(crt, "fclose")) : rc32_image_translated("msvcr100.dll", "fclose");
      ask(f, 0, &both_of[k].eax, 1, 'i', &o);
    }
}
static void files(void) {
  uint32_t name = w32_gstr("left.txt");
  uint32_t f = rc32_call(C, rc32_image_export(crt, "fopen"), (uint32_t[]){name, w32_gstr("w")}, 2, 0, 0, 0);
  if (f) rc32_call(C, rc32_image_export(crt, "fclose"), &f, 1, 0, 0, 0);
  for (size_t k = 0; k < sizeof modes / sizeof modes[0]; k++) {
    clean();
    uint32_t a[3] = {put(0, "left.txt"), put(1, modes[k]), 0x40};
    opened(modes[k], "fopen", a, 2, 0), opened(modes[k], "_fsopen", a, 3, 0);
    a[0] = put_wide(0, "left.txt"), a[1] = put_wide(1, modes[k]);
    opened(modes[k], "_wfopen", a, 2, 0), opened(modes[k], "_wfsopen", a, 3, 0);
  }
  clean();
  uint32_t n = put(0, "left.txt"), m = put(1, "r"), none = put(2, ""), z = 0;
  opened("no name", "fopen", (uint32_t[]){0, m}, 2, 0), opened("no mode", "fopen", (uint32_t[]){n, 0}, 2, 0), opened("an empty name", "fopen", (uint32_t[]){none, m}, 2, 0);
  uint32_t empty = put_wide(4, ""), wide = put_wide(5, "r");
  opened("an empty name", "_wfopen", (uint32_t[]){empty, wide}, 2, 0);
  ASK('i', "an empty name", "fopen_s", BUFFER(3), none, m), ASK('i', "an empty name", "_wfopen_s", BUFFER(3), empty, wide);
  opened("no name", "_wfopen", (uint32_t[]){0, m}, 2, 0), opened("no mode", "_wfopen", (uint32_t[]){n, 0}, 2, 0);
  for (uint32_t k = 0; k < 0x90; k += 8) opened("sharing", "_fsopen", (uint32_t[]){n, m, k}, 3, 0);
  ASK('i', "no place", "fopen_s", 0, n, m), ASK('i', "no name", "fopen_s", BUFFER(3), 0, m), ASK('i', "no mode", "fopen_s", BUFFER(3), n, 0);
  ASK('i', "no place", "_wfopen_s", 0, n, m), ASK('i', "no name", "_wfopen_s", BUFFER(3), 0, m), ASK('i', "no mode", "_wfopen_s", BUFFER(3), n, 0);
  static const char *const one[] = {"fclose", "fgetc", "fflush", "ftell", "feof", "ferror", "_fileno", "_ftelli64", "rewind", "fgetwc", "puts"};
  for (int k = 0; k < 11; k++)
    if (strcmp(one[k], "fflush")) ASK(k == 7 ? 'q' : k == 8 ? 'v' : 'i', "no file", one[k], z);
  ASK('i', "all files", "fflush", 0);
  static const char *const last[] = {"fputc", "ungetc", "fputs", "fputwc", "ungetwc"};
  for (int k = 0; k < 5; k++) ASK('i', "no file", last[k], k == 2 ? n : 'a', 0);
  ASK('i', "no file", "fread", BUFFER(3), 1, 4, 0), ASK('i', "no file", "fread", BUFFER(3), 0, 4, 0), ASK('i', "no file", "fwrite", BUFFER(3), 1, 4, 0), ASK('i', "no file", "fwrite", BUFFER(3), 0, 4, 0);
  ASK('i', "no file", "fgets", BUFFER(3), 10, 0), ASK('i', "no file", "fseek", 0, 0, 0), ASK('i', "no file", "_fseeki64", 0, 0, 0, 0), ASK('i', "no file", "fgetpos", 0, BUFFER(3)), ASK('i', "no file", "fsetpos", 0, BUFFER(3));
  ASK('i', "no file", "setvbuf", 0, 0, 4, 0), ASK('i', "no file", "fprintf", 0, n), ASK('i', "no file", "vfprintf", 0, n, 0), ASK('i', "no format", "printf", 0);
  for (uint32_t k = 0; k < 3; k++) {
    ASK('i', "a number", "_setmode", k, 0x8000), ASK('i', "a number", "_setmode", k, 0x4000), ASK('i', "a mode", "_setmode", k, 5);
    ASK('i', "no place", "_fstat64i32", k, 0);
  }
  ASK('i', "no such number", "_setmode", 0xffffffffu, 0x8000), ASK('i', "no such number", "_setmode", 5000, 0x8000), ASK('i', "no such number", "_fstat64i32", 5000, BUFFER(3)), ASK('i', "no such number", "_fstat64i32", 0xffffffffu, BUFFER(3));
  static const char *const st[] = {"_stat64i32", "_stat64", "_wstat64"};
  for (int k = 0; k < 3; k++) ASK('i', "no name", st[k], 0, BUFFER(3)), ASK('i', "no place", st[k], n, 0);
  ASK('i', "no name", "remove", 0), ASK('i', "no name", "_mkdir", 0), ASK('i', "no name", "rename", 0, n), ASK('i', "no name", "rename", n, 0);
  ASK('h', "a buffer of its own", "_getcwd", 0, 0), ASK('h', "a buffer of its own", "_getcwd", 0, 400), ASK('h', "a buffer of its own", "_getcwd", 0, 3), ASK('h', "a buffer of its own", "_getcwd", 0, 0xffffffffu);
  ASK('z', "little room", "_getcwd", BUFFER(3), 0), ASK('z', "little room", "_getcwd", BUFFER(3), 3), ASK('z', "little room", "_getcwd", BUFFER(3), 0xffffffffu);
}

// --- the names of types ---------------------------------------------------------------------------------------------------
static void one_type(const char *t) {
  static const char name[] = "?_name_internal_method@type_info@@QBEPBDPAU__type_info_node@@@Z";
  if (strlen(t) > 3000) return;
  uint32_t o = w32_galloc(4096), node = w32_galloc(16);
  char out[2][3000];
  rc_fn fn[2] = {rc32_image_translated("msvcr100.dll", name), w32_own_fn(name)};
  for (int k = 0; k < 2; k++) {
    answer a;
    memset(T(node), 0, 16);
    w32_wr32(o, 0), w32_wr32(o + 4, 0), strcpy(T(o + 8), t);
    ask(fn[k], o, &node, 1, 'i', &a);
    snprintf(out[k], sizeof out[k], "%s", a.eax ? T(a.eax) : "(none)");
  }
  asked++;
  if (strcmp(out[0], out[1]) && ++differ < 4000) fprintf(stderr, "left: the name of %s: \"%s\", the pair's \"%s\"\n", t, out[1], out[0]);
}
static void type_names(const char *path) {
  static const char *const t[] = {".?AVexception@std@@", ".?AUplain@@", ".?ATu@@", ".?AW4colour@paint@@", ".H", ".I", ".D", ".E", ".C", ".F", ".G", ".J", ".K", ".M", ".N", ".O", ".X", "._N", "._J", "._K", "._W",
      ".PAH", ".PBH", ".PBD", ".PAD", ".QAH", ".QBD", ".PAPAH", ".PBQBD", ".PAVexception@std@@", ".PBVexception@std@@", ".PAX", ".PBX", ".PCH", ".PDH", ".P6AXXZ", ".P6AHH@Z", ".P6AHHH@Z", ".P6GXPAX@Z",
      ".P6AXHZZ", ".P6AP6AXXZH@Z", ".PAP6AXXZ", ".?AV?$vector@HV?$allocator@H@std@@@std@@", ".?AV?$map@HNU?$less@H@std@@V?$allocator@U?$pair@$$CBHN@std@@@2@@std@@",
      ".?AV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@", ".?AV?$a@$0A@@@", ".?AV?$a@$00@@", ".?AV?$a@$0BAA@@@", ".?AV?$a@$0?0@@", ".?AV?$a@$0?BA@@@", ".?AV?$a@_N@@", ".?AV?$a@PAH@@", ".?AV?$a@PBVb@@@@",
      ".?AV?$a@V?$b@V?$c@H@@@@@@", ".?AVx@?A0x12345678@@", ".?AV?$a@Vb@@V1@@@", ".?AV?$a@Vb@c@@V12@@@", ".?AV?$a@P6AXXZ@@", ".?AV?$a@P6AXH@Z@@", ".?AVinner@outer@space@@", ".?AV?$a@W4e@@$01@@", ".PAPBD", ".PAY01H", ".AAH", ".ABH",
      ".?BH"};  // (one within a function, ".?AVx@?1??f@@YAXXZ@", keeps its decorated name in ours)
  for (size_t k = 0; k < sizeof t / sizeof t[0]; k++) one_type(t[k]);
  FILE *f = path ? fopen(path, "r") : 0;
  static char line[4096];
  while (f && fgets(line, sizeof line, f)) {
    line[strcspn(line, "\n")] = 0;
    if (!strncmp(line, ".?A", 3) && strlen(line) > 6) one_type(line);
  }
  if (f) fclose(f);
}

int crt_left_probe(rc_ctx *c, const char *types, const rc32_module *pair) {
  C = c, say = getenv("LEFT_SAY") != 0;
  crt = rc32_image_base("msvcr100.dll");
  w32_crt_left = w32_own_fn;
  signal(SIGSEGV, on_fall), signal(SIGBUS, on_fall);
  mem = w32_galloc(ROOM);
  err_at = rc32_call(c, rc32_image_export(crt, "_errno"), 0, 0, 0, 0, 0);
  uint32_t h = w32_hostfn_new("the invalid parameter handler, counted", W32_CDECL, 5, on_refused, 0), was[2];
  rc_fn set[2] = {rc32_image_translated("msvcr100.dll", "_set_invalid_parameter_handler"), w32_own_fn("_set_invalid_parameter_handler")};
  answer o;
  for (int k = 0; k < 2; k++) ask(set[k], 0, &h, 1, 'i', &o), was[k] = o.eax;
  int bad = getenv("LEFT_ONLY") ? 0 : crt_fmt_probe(c, pair, 0, 0) + crt_api_probe(c, 1, 0, 1);
  ask(set[0], 0, &h, 1, 'i', &o);  // (they have had their own)
  static const struct { const char *what; void (*run)(void); } parts[] = {{"numbers", numbers}, {"reals", reals}, {"scans", scans}, {"prints", prints}, {"times", times}, {"strings", strings}, {"program", program}, {"files", files}};
  for (int k = 0; k < 8; k++) {
    long a = asked, d = differ;
    undo = k < 6;  // (not the program's own calls and the files', which are in sequence)
    parts[k].run();
    fprintf(stderr, "left: %s: %ld calls, %ld differ\n", parts[k].what, asked - a, differ - d);
  }
  long a = asked, d = differ;
  type_names(types);
  fprintf(stderr, "left: names of types: %ld, %ld differ\n", asked - a, differ - d);
  for (int k = 0; k < 2; k++) ask(set[k], 0, &was[k], 1, 'i', &o);
  w32_crt_left = 0;
  fprintf(stderr, "left: %ld calls that a native function leaves or refuses, %ld differ (%ld that crash in the pair left out, %ld that lie halfway between two numbers)\n", asked, differ, crashed, ties);
  return bad + (differ != 0);
}
