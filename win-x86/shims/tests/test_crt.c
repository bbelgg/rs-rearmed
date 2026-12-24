// The native msvcr100 functions (win32_crt*.c) without the DLL: each one on a few made-up calls whose answers are
// msvcr100's own, taken down from the translated export. It is msvcr100's rules, where they aren't C's, that this holds
// on a machine that has no copy of the DLL; crt_probe (win-x86/crt/tests) compares each function with the export over
// 100,000 calls and more.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "rc32.h"
#include "rc32_x87.h"
#include "win32_crt.h"

int w32_log;
static rc_ctx *C;
static int fails, checks;
static uint32_t eax, edx, buf;
static double st;

static uint32_t g(const char *s) { return w32_gstr(s); }
static uint32_t gw(const char *s) {  // the same in wide characters
  uint32_t n = (uint32_t)strlen(s), at = w32_galloc(2 * n + 2);
  for (uint32_t k = 0; k <= n; k++) w32_crt_w(at)[k] = (uint8_t)s[k];
  return at;
}
// The call: 1 when it is made natively, its answer in eax, edx and st
static int call(const char *name, int n, ...) {
  uint32_t sp = (uint32_t)C->r[4] - 256;
  uint64_t esp = C->r[4];
  va_list ap;
  va_start(ap, n);
  for (int k = 0; k < n; k++) w32_wr32(sp + 4 + 4 * (uint32_t)k, va_arg(ap, uint32_t));
  va_end(ap);
  C->r[4] = sp;
  C->fpu.top = 0;
  C->fpu.tag = 0xff;
  w32_crt_fn *f = w32_crt_named(name);
  int r = f && f->native(C);
  eax = (uint32_t)C->r[0];
  edx = (uint32_t)C->r[2];
  st = C->fpu.st[C->fpu.top & 7];
  C->r[4] = esp;
  if (!f) fprintf(stderr, "no %s\n", name);
  return r;
}
#define CHECK(x)                                                                                              \
  do {                                                                                                        \
    checks++;                                                                                                 \
    if (x) break;                                                                                             \
    fails++;                                                                                                  \
    fprintf(stderr, "FAIL %s:%d: %s (eax 0x%x, st %.17g)\n", __FILE__, __LINE__, #x, eax, st);                \
  } while (0)
#define IS(v, ...) CHECK(call(__VA_ARGS__) && eax == (uint32_t)(v))
#define CRTS(...) CHECK(!call(__VA_ARGS__))  // left to the CRT
static const char *text(void) { return w32_crt_s(buf); }
static void put(const char *s) { memset(RC32_H(buf), 0x7e, 256); strcpy(w32_crt_s(buf), s); }

static void strings(void) {
  IS(2, "isalpha", 1, 'q');       // the flag the letter has, not 1
  IS(1, "isalnum", 1, 'Q');
  IS(0x80, "isxdigit", 1, 'b');
  IS(8, "isspace", 1, 11);
  IS(0, "isalpha", 1, 0xe9);      // no letter in the "C" locale
  IS(0, "isalpha", 1, -23);
  CRTS("isalpha", 1, 256);
  IS('q', "tolower", 1, 'Q');
  IS(0x141, "tolower", 1, 0x141);
  IS(0x100, "iswctype", 2, 0xe9, 0x100);
  IS(0x14, "iswctype", 2, 0xb2, 0xffff);
  IS(0, "_ismbblead", 1, 0x81);
  IS(1, "strcmp", 2, g("b"), g("a"));
  IS(1, "strcmp", 2, g("\xe9"), g("e"));
  IS(5, "strncmp", 3, g("abf"), g("aba"), 3);   // a difference, where strcmp has 1
  IS(0, "strncmp", 3, g("abf"), g("aba"), 2);
  IS(23, "_stricmp", 2, g("aX"), g("Aa"));
  IS(-(int)'x', "_stricmp", 2, g("a"), g("AX"));
  IS(1, "_strnicmp", 3, g("aX"), g("Aa"), 5);   // and this one again 1
  CRTS("_stricmp", 2, 0, g("a"));
  uint32_t s = g("data/audio/data");
  IS(s + 11, "strrchr", 2, s, 'd');
  IS(s + 5, "strstr", 2, s, g("audio"));
  IS(s, "strstr", 2, s, g(""));
  IS(4, "strcspn", 2, s, g("/\\"));
  IS(0, "strpbrk", 2, s, g("xyz"));
  put("");
  IS(buf, "strncpy", 3, buf, g("abc"), 6);
  CHECK(!memcmp(text(), "abc\0\0\0~", 7));
  IS(buf, "strncat", 3, buf, g("defg"), 2);
  CHECK(!strcmp(text(), "abcde"));
  IS(0, "strcat_s", 3, buf, 9, g("fgh"));
  CHECK(!strcmp(text(), "abcdefgh"));
  CRTS("strcat_s", 3, buf, 9, g("i"));
  IS(0, "strncpy_s", 4, buf, 4, g("abcdef"), 3);
  CHECK(!strcmp(text(), "abc"));
  IS(80, "strncpy_s", 4, buf, 4, g("abcdef"), -1);  // _TRUNCATE: STRUNCATE
  CRTS("strncpy_s", 4, buf, 4, g("abcdef"), 4);
  put("Mot\xcbrhead 9");
  IS(0, "_strupr_s", 2, buf, 20);
  CHECK(!strcmp(text(), "MOT\xcbRHEAD 9"));
  IS(0, "_strlwr_s", 2, buf, 20);
  CHECK(!strcmp(text(), "mot\xcbrhead 9"));
  CRTS("_strlwr_s", 2, buf, 11);
  put(", 0.5,,(1)");
  uint32_t ctx = w32_galloc(8), del = g(" ,()");
  IS(buf + 2, "strtok_s", 3, buf, del, ctx);
  CHECK(!strcmp(w32_crt_s(buf + 2), "0.5"));
  IS(buf + 8, "strtok_s", 3, 0, del, ctx);
  IS(0, "strtok_s", 3, 0, del, ctx);
  IS(0, "wcscoll", 2, gw("ab"), gw("ab"));
  IS(-1, "_wcsicmp", 2, gw("AB"), gw("ac"));
  put("");
  IS(0, "wcsncpy_s", 4, buf, 5, gw("data/audio"), 4);
  IS(0, "wcsncat_s", 4, buf, 8, gw(".xy"), 3);
  IS(7, "wcstombs", 3, buf + 100, buf, 100);
  CHECK(!strcmp(w32_crt_s(buf + 100), "data.xy"));
  IS(1, "mbtowc", 3, buf, g("x"), 1);
}

static int number(const char *name, const char *s, uint32_t base, uint32_t value, uint32_t used) {
  uint32_t at = g(s), end = w32_galloc(4);
  return call(name, 3, at, end, base) && eax == value && w32_rd32(end) == at + used;
}
static int real(const char *s, double value, uint32_t used) {
  uint32_t at = g(s), end = w32_galloc(4);
  return call("strtod", 2, at, end) && !memcmp(&st, &value, 8) && w32_rd32(end) == at + used;
}
static void numbers(void) {
  CHECK(number("strtol", " \t-12x", 10, (uint32_t)-12, 5));
  CHECK(number("strtol", "0x1F", 0, 31, 4));
  CHECK(number("strtol", "0xg", 16, 0, 0));      // C takes the 0
  CHECK(number("strtol", "09", 0, 0, 1));
  CHECK(number("strtol", "99999999999", 10, 0x7fffffff, 11));
  CHECK(number("strtol", "-99999999999", 10, 0x80000000u, 12));
  CHECK(number("strtoul", "-1", 10, 0xffffffffu, 2));
  CHECK(number("strtoul", "-4294967296", 10, 1, 11));  // the largest one, negated
  IS(7630, "atoi", 1, g("7630,friend"));
  CHECK(call("_strtoui64", 3, g("18446744073709551615"), 0, 10) && eax == 0xffffffffu && edx == 0xffffffffu);
  IS(0, "_itoa_s", 4, -1, buf, 12, 10);
  CHECK(!strcmp(text(), "-1"));
  IS(0, "_itoa_s", 4, -1, buf, 12, 16);
  CHECK(!strcmp(text(), "ffffffff"));
  CRTS("_itoa_s", 4, 12345, buf, 5, 10);
  CHECK(real("59.75577", 59.75577, 8));
  CHECK(real("-0.03529412 ", -0.03529412, 11));
  CHECK(real("1d3", 1000, 3));                   // a Fortran exponent
  CHECK(real("1e+", 1, 1));
  CHECK(real("0x10", 0, 1));
  CHECK(real("nan", 0, 0));
  CHECK(real("-0", -0.0, 2));
  CHECK(real("3.14159265358979323846264338327950288", 3.14159265358979323846, 37));
  CRTS("strtod", 2, g("9007199254740993"), 0);   // a tie, which the CRT rounds down and C to even
  CRTS("strtod", 2, g("1e400"), 0);
  uint32_t a = w32_galloc(64);
  IS(6, "sscanf", 8, g("2024-08-15 23:48:34"), g("%d-%d-%d %d:%d:%d"), a, a + 4, a + 8, a + 12, a + 16, a + 20);
  CHECK(w32_rd32(a) == 2024 && w32_rd32(a + 4) == 8 && w32_rd32(a + 20) == 34);
  IS(-1, "sscanf", 3, g(""), g("%d"), a);
  IS(0, "sscanf", 3, g("x"), g("%d"), a);
  IS(1, "sscanf", 3, g("4294967297"), g("%d"), a);  // round the end, where strtol stops
  CHECK(w32_rd32(a) == 1);
  IS(3, "sscanf_s", 6, g("ab 0x1f 2.5"), g("%s %x %f"), a, 8, a + 8, a + 12);
  CHECK(!strcmp(w32_crt_s(a), "ab") && w32_rd32(a + 8) == 31 && w32_rd32(a + 12) == 0x40200000);
  CRTS("sscanf_s", 4, g("abcdefgh"), g("%s"), a, 8);
  CRTS("sscanf_s", 4, g("82"), g("%[a-z]"), a, 0);  // no room at all, which it refuses before it reads a character
  CRTS("sscanf", 3, g("1"), g("%p"), a);
}

static void calendar(void) {
  uint32_t t = w32_galloc(8), at = w32_galloc(36);
  w32_wr64(t, 951827696);  // 2000-02-29 12:34:56, a Tuesday
  IS(0, "_gmtime64_s", 2, at, t);
  static const int32_t leap[9] = {56, 34, 12, 29, 1, 100, 2, 59, 0};
  CHECK(!memcmp(RC32_H(at), leap, 36));
  CHECK(call("_mkgmtime64", 1, at) && eax == 951827696 && !edx);
  static const int32_t odd[9] = {406468800, 0, 0, 1, 1, 100, 2, 31, 0};  // the fields out of range, as the game has them
  memcpy(RC32_H(at), odd, 36);
  CHECK(call("_mkgmtime64", 1, at) && eax == 1355832000);
  CHECK(w32_rd32(at + 20) == 112 && w32_rd32(at + 16) == 11 && w32_rd32(at + 12) == 18 && w32_rd32(at + 28) == 352);
  w32_wr64(t, 32535215999ull);
  CHECK(call("_gmtime64", 1, t) && w32_rd32(eax + 20) == 1100 && w32_rd32(eax + 12) == 31 && w32_rd32(eax + 16) == 11);
  w32_wr64(t, (uint64_t)-1);
  CRTS("_gmtime64", 1, t);
  CHECK(call("_difftime64", 4, 100, 0, 40, 0) && st == 60);
}

static void rest(void) {
  IS(41, "rand", 0);  // a thread that has not called srand has 1
  IS(18467, "rand", 0);
  CHECK(call("srand", 1, 2026));
  IS(6654, "rand", 0);
  uint32_t p = g("C:\\Rocksmith2014\\dlc\\a.b_p.psarc");
  IS(0, "_splitpath_s", 9, p, buf, 3, buf + 8, 60, buf + 80, 60, buf + 160, 60);
  CHECK(!strcmp(text(), "C:") && !strcmp(w32_crt_s(buf + 8), "\\Rocksmith2014\\dlc\\") &&
        !strcmp(w32_crt_s(buf + 80), "a.b_p") && !strcmp(w32_crt_s(buf + 160), ".psarc"));
  CRTS("_splitpath_s", 9, p, buf, 3, buf + 8, 4, 0, 0, 0, 0);
  C->fpu.cw = 0x27f;
  C->mxcsr = 0x1f80;
  IS(0, "_controlfp_s", 3, buf, 0, 0);
  CHECK(w32_rd32(buf) == 0x9001f);
  CRTS("_controlfp_s", 3, buf, 0x300, 0x300);
}

int main(void) {
  if (rc32_mem_init()) return 1;
  C = rc32_thread_ctx();
  buf = w32_galloc(256);
  strings();
  numbers();
  calendar();
  rest();
  printf("test_crt: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
