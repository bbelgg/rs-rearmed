// crt_probe's part for the native strings, characters, numbers from text, calendar, sorting and paths
// (win-x86/shims/win32_crt*.c) against the translated exports they replace.
//
// Each function runs on made-up arguments, the edges first and then pseudo-random ones, at least 100,000 calls of it
// that it makes itself. Each call is made both ways on the same memory (w32_crt_compare) and compared to the bit: the
// result, errno, every byte it writes and what is around that. A call the native one leaves to the CRT is counted, and
// a function that leaves too many of them fails, as nothing was checked.
// _time64 and _ftime64 answer with the present: they are compared within a second.
// -times N: N times as many calls. -bench: ns per call, translated and native.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "rc32.h"
#include "win32_crt.h"
#include "win32_shims.h"

int crt_api_probe(rc_ctx *c, int verbose, int bench, long times);

#define CASES 100000
#define SENT 0xfffffff0u  // the return address the calls below push

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(uint32_t n) {  // 0 to n - 1
  rng ^= rng << 13;
  rng ^= rng >> 7;
  rng ^= rng << 17;
  return (uint32_t)((rng >> 16) % n);
}

// --- arguments -----------------------------------------------------------------------------------------
// Guest buffers, one for each argument, with a marker around what is in them
#define BUF 1024
static uint32_t buf[8];
static uint8_t *h(int k) { return RC32_H(buf[k]); }
static void fresh(int k) { memset(h(k) - 16, 0xa5, BUF + 32); }

static uint8_t pick(int kind) {
  static const char some[] = "abcXYZ019 \t\n\r\v\f._-/\\:;,()%\"'@[]{}`^~";
  switch (kind) {
    case 0: return (uint8_t)("abAB"[rnd(4)]);  // few letters: long parts that agree
    case 1: return (uint8_t)some[rnd(sizeof some - 1)];
    case 2: return (uint8_t)(1 + rnd(255));
    default: return (uint8_t)(32 + rnd(95));
  }
}
static uint32_t text(int k) {  // a string in buffer k, at any alignment
  fresh(k);
  uint32_t off = rnd(8), n = rnd(20) ? rnd(rnd(4) ? 12 : 100) : 0, kind = rnd(4);
  for (uint32_t i = 0; i < n; i++) h(k)[off + i] = pick((int)kind);
  h(k)[off + n] = 0;
  return buf[k] + off;
}
static uint32_t like(int k, uint32_t s) {  // another one, much like s: a part of it, some letters changed, or their case
  if (!rnd(4)) return text(k);
  fresh(k);
  uint32_t off = rnd(8), n = (uint32_t)strlen(w32_crt_s(s)), from = rnd(3) || !n ? 0 : rnd(n);
  uint8_t *d = h(k) + off;
  strcpy((char *)d, w32_crt_s(s + from));
  n -= from;
  if (n && !rnd(2)) d[rnd(n)] = pick((int)rnd(4));
  if (n && !rnd(2)) d[rnd(n + 1)] = 0;
  if (!rnd(3)) for (uint32_t i = 0; d[i]; i++) if (((d[i] | 32) >= 'a') && ((d[i] | 32) <= 'z') && rnd(2)) d[i] ^= 32;
  return buf[k] + off;
}
static uint32_t wide(int k, uint32_t s) {  // s in wide characters, now and then one that is no byte
  fresh(k);
  uint32_t off = 2 * rnd(4), n = 0;
  uint16_t *d = (uint16_t *)(h(k) + off);
  const uint8_t *p = RC32_H(s);
  for (; p[n]; n++) d[n] = rnd(50) ? p[n] : (uint16_t)rnd(0x10000);
  d[n] = 0;
  return buf[k] + off;
}
static uint32_t near_len(uint32_t s) {  // a count about as large as s is long
  uint32_t n = (uint32_t)strlen(w32_crt_s(s));
  switch (rnd(8)) {
    case 0: return 0;
    case 1: return n;
    case 2: return n + 1;
    case 3: return n ? n - 1 : 0;
    case 4: return rnd(3) ? n + 5 : 0xffffffffu;
    default: return rnd(n + 8);
  }
}
static uint32_t whole_text(int k) {  // an integer in text
  static const char *const edge[] = {"0", "-0", "2147483647", "2147483648", "-2147483648", "-2147483649", "4294967295",
      "4294967296", "-4294967295", "-4294967296", "9223372036854775807", "9223372036854775808", "-9223372036854775808",
      "-9223372036854775809", "18446744073709551615", "18446744073709551616", "-18446744073709551615",
      "-18446744073709551616", "0x", "0xg", "0x1", "-0x7fffffff", "0XfF", "08", "010", "+5", "+-5", "- 5", "", " ", "z",
      "0x80000000", "99999999999999999999999", "-99999999999999999999999", "zz", "\t\n\v\f\r 12", "7fffffff", "ffffffff"};
  fresh(k);
  char *d = (char *)h(k) + rnd(8), *s = d;
  if (!rnd(6)) strcpy(d, edge[rnd(sizeof edge / sizeof edge[0])]);
  else {
    while (!rnd(4)) *d++ = " \t\n\r"[rnd(4)];
    if (!rnd(3)) *d++ = "+-"[rnd(2)];
    if (!rnd(6)) *d++ = '0';
    if (!rnd(6)) *d++ = "xX"[rnd(2)];
    int n = (int)rnd(rnd(3) ? 11 : 24), kind = (int)rnd(3);
    while (n--)
      *d++ = kind == 0 ? (char)('0' + rnd(10)) : kind == 1 ? "0123456789abcdefABCDEF"[rnd(22)] : "01234567zZ9g"[rnd(12)];
    *d = 0;
    if (!rnd(3)) strcpy(d, &" ,x.8"[rnd(5)]);
  }
  return buf[k] + (uint32_t)(s - (char *)h(k));
}
static uint32_t real_text(int k) {  // a double in text
  static const char *const edge[] = {"0", "-0", "0.0", "-0.0", ".", "-.", ".5", "5.", "1e", "1e+", "1e-", "1d3", "1D-3", "e5",
      "1e5.5", "1.5e3x", "inf", "nan", "0x10", "", " ", "-", "+", "--1", "1e400", "-1e400", "1e-400", "4.9e-324",
      "2.2250738585072014e-308", "1.7976931348623157e308", "9007199254740993", "9007199254740995", "7e22", "1e22", "1e23",
      "0.500000000000000166533453693773481063544750213623046875", "3.518437208883201171875e13", "0e99999", "1e99999",
      "0.1", "0.2", "0.3", "1.1", "2.5", "1e5", "123456789012345678", "1234567890123456789012345", "00000000000000000000001",
      "0.000000000000000000000000000001", "100000000000000000000000000000", "8.5070591730234616e37", "1,5", "1e 5"};
  fresh(k);
  char *d = (char *)h(k) + rnd(8), *s = d;
  if (!rnd(8)) strcpy(d, edge[rnd(sizeof edge / sizeof edge[0])]);
  else {
    while (!rnd(5)) *d++ = " \t\n\r"[rnd(4)];
    if (!rnd(3)) *d++ = "+-"[rnd(2)];
    int n = 1 + (int)rnd(rnd(3) ? 9 : rnd(3) ? 20 : 45), dot = (int)rnd((uint32_t)n + 3);
    for (int i = 0; i < n; i++) {
      if (i == dot) *d++ = '.';
      *d++ = (char)('0' + (rnd(6) ? rnd(10) : 0));
    }
    if (!rnd(3)) d += sprintf(d, "%c%s%u", "eEdD"[rnd(4)], rnd(3) ? rnd(2) ? "-" : "" : "+", rnd(rnd(4) ? 30 : 340));
    *d = 0;
    if (!rnd(4)) strcpy(d, &" ,x.e"[rnd(5)]);
  }
  return buf[k] + (uint32_t)(s - (char *)h(k));
}
static uint32_t path_text(int k) {
  static const char *const edge[] = {"", "C:", "C:\\", "c:x", "\\", "/", ".", "..", "a.", ".a", "a.b.c", "C:\\a.b\\c", "C:\\a\\b.c",
      "a/b\\c.d", "//host/x", "C:.x", ":", "::", "a:b:c", "x\\.y\\"};
  fresh(k);
  char *d = (char *)h(k) + rnd(8), *s = d;
  if (!rnd(10)) strcpy(d, edge[rnd(sizeof edge / sizeof edge[0])]);
  else {
    if (!rnd(2)) d += sprintf(d, "%c:", 'A' + (int)rnd(26));
    int n = (int)rnd(rnd(50) ? 60 : 500);
    while (n--) *d++ = rnd(6) ? (char)pick(3) : "\\/.."[rnd(4)];
    *d = 0;
  }
  return buf[k] + (uint32_t)(s - (char *)h(k));
}
static const int64_t time_edge[] = {0, 1, -1, 59, 60, 3599, 86399, 86400, 172800, 259199, 259200, 259201, 951782399, 951782400,
    951868800, 978307199, 978307200, 1078012800, 2147483647, 2147483648ll, 4107542399ll, 4107542400ll, 32503679999ll,
    32535215999ll, 32535216000ll, 32535129599ll, 32535129600ll, 32535244799ll, 32536850399ll, 32536850400ll, -43200, -86400};
static int64_t some_time(void) {
  if (!rnd(20)) return time_edge[rnd(sizeof time_edge / sizeof time_edge[0])];
  uint64_t r = (uint64_t)rnd(0x7fffffff) << 20 ^ rnd(0x7fffffff);
  return (int64_t)(r % (rnd(2) ? 32535215999ull : 4000000000ull));
}

static void some_date(int32_t *t) {  // a struct tm of 1970 to 2069, its days of the week and the year any
  static const uint32_t n[9] = {60, 60, 24, 31, 12, 100, 7, 366, 1};
  for (int k = 0; k < 9; k++) t[k] = (int32_t)rnd(n[k]) + (k == 3 ? 1 : k == 5 ? 70 : 0);
}

// --- sscanf: a format, and a text that mostly fits it ----------------------------------------------------------
static uint32_t scan_args(uint32_t *a, int sized) {
  fresh(0), fresh(1), fresh(2), fresh(3);
  char *t = (char *)h(0), *f = (char *)h(1);
  uint32_t n = 2, to = buf[2] + 2 * rnd(4);
  int many = 1 + (int)rnd(6);
  static const char *const known[] = {"%d-%d-%d %d:%d:%d", "%x", "%d.%d.%d.%d", "%f,%f,%f", "%d %d", "%s %s", "%u"};
  int k = (int)rnd(20);
  const char *fixed = k < 7 ? known[k] : 0;
  for (int i = 0; i < many || fixed; i++) {
    char conv;
    int starred = 0;
    if (fixed) {
      while (*fixed && *fixed != '%') *t++ = *f++ = *fixed++;
      if (!*fixed) break;
      fixed++;
      conv = *fixed++;
      f += sprintf(f, "%%%c", conv);
    } else {
      while (!rnd(3)) { char ch = " ,:;x-%"[rnd(7)]; if (ch == '%') *f++ = '%'; *f++ = ch; if (rnd(8)) *t++ = ch; }
      static const char convs[] = "dduxXiofgesc[";
      conv = convs[rnd(sizeof convs - 1)];
      *f++ = '%';
      int star = !rnd(8), wid = !rnd(5) ? 1 + (int)rnd(9) : 0;
      if (star) *f++ = '*';
      if (wid) f += sprintf(f, "%d", wid);
      if (strchr("duxXio", conv) && !rnd(4)) f += sprintf(f, "%s", (const char *const[]){"h", "l", "ll", "I64"}[rnd(4)]);
      if (strchr("fge", conv) && !rnd(3)) *f++ = 'l';
      *f++ = conv;
      static const char *const sets[] = {"a-z]", "^,]", "0-9.]", "^ \t]", "]x]", "-a]", "A-Za-z_]"};
      if (conv == '[') f += sprintf(f, "%s", sets[rnd(7)]);
      starred = star;
    }
    if (rnd(12)) while (!rnd(4)) *t++ = ' ';
    if (strchr("duio", conv))
      t += sprintf(t, "%s%u", rnd(4) ? "" : rnd(2) ? "-" : "+", rnd(3) ? rnd(3000) : rnd(0x7fffffff));
    else if (strchr("xX", conv)) t += sprintf(t, "%s%x", rnd(4) ? "" : "0x", rnd(0x7fffffff));
    else if (strchr("fge", conv))
      t += sprintf(t, "%s%u.%u%s", rnd(4) ? "" : "-", rnd(1000), rnd(1000000), rnd(4) ? "" : "e-3");
    else { int m = 1 + (int)rnd(8); while (m--) *t++ = (char)pick(rnd(3) ? 0 : 1); }
    if (!starred) {
      a[n++] = to;
      if (sized && strchr("sc[", conv)) a[n++] = rnd(4) ? 24 : rnd(9);
      to += 24;
    }
  }
  if (!rnd(6)) t -= rnd((uint32_t)(t - (char *)h(0)) + 1);
  *t = *f = 0;
  a[0] = buf[0];
  a[1] = buf[1];
  return n;
}

// --- the functions: what each is given ----------------------------------------------------------------------------
// s a text, l one like the last, W L the same in wide characters; b a buffer, d one or none, B one with a text in it,
// V one with a wide text; z its size (now and then too small), Z the same in wide characters; n a count about the last
// text's length, N a small one; i an integer in text, f a double in text; e a place for the end, or none; r a base;
// c a character (C any int), w a wide one; p a path, q a path's four buffers, Q with their sizes; t a time by pointer,
// T by value; m a struct tm; v any word; ~ a case of its own in arguments(); 0 the present time
static const struct { const char *name, *args; } fns[] = {
    {"isalpha", "c"}, {"isalnum", "c"}, {"isupper", "c"}, {"islower", "c"}, {"isdigit", "c"}, {"isxdigit", "c"},
    {"isspace", "c"}, {"ispunct", "c"}, {"iscntrl", "c"}, {"tolower", "C"}, {"toupper", "C"}, {"_ismbblead", "c"},
    {"iswctype", "wv"}, {"strcmp", "sl"}, {"strrchr", "sc"}, {"strstr", "sl"}, {"strpbrk", "sl"}, {"strspn", "sl"},
    {"strcspn", "sl"}, {"memchr", "scN"}, {"strncmp", "sln"}, {"_stricmp", "sl"}, {"_strnicmp", "sln"}, {"strcoll", "sl"},
    {"strncpy", "bsn"}, {"strncat", "Bsn"}, {"strcpy_s", "dzs"}, {"strcat_s", "Bzs"}, {"strncpy_s", "dzsn"},
    {"memmove_s", "dzsn"}, {"_strlwr_s", "Bz"}, {"_strupr_s", "Bz"}, {"strtok_s", "~"}, {"_mbscmp", "sl"},
    {"_mbsicmp", "sl"}, {"_mbscspn", "sl"}, {"_mbsstr", "sl"}, {"_mbsnbcpy", "bsn"}, {"_wcsicmp", "WL"},
    {"_wcsnicmp", "WLn"}, {"_wcsicoll", "WL"}, {"wcscoll", "WL"}, {"wcsstr", "WL"}, {"wcsncpy", "bWn"},
    {"wcsncpy_s", "dZWn"}, {"wcsncat_s", "VZWn"}, {"wcstombs", "dWn"}, {"wcstombs_s", "edzWn"}, {"mbtowc", "esn"},
    {"wctomb", "bw"}, {"atoi", "i"}, {"_atoi64", "i"}, {"strtol", "ier"}, {"strtoul", "ier"}, {"_strtoi64", "ier"},
    {"_strtoui64", "ier"}, {"_itoa_s", "vdzr"}, {"strtod", "fe"}, {"atof", "f"}, {"sscanf", "~"}, {"sscanf_s", "~"},
    {"swscanf_s", "~"},
    {"_gmtime64", "t"}, {"_gmtime64_s", "dt"}, {"_localtime64", "t"}, {"_localtime64_s", "dt"}, {"_mktime64", "m"},
    {"_mkgmtime64", "m"}, {"_difftime64", "TT"}, {"_time64", 0}, {"_ftime64", 0}, {"_ftime64_s", 0},
    {"strftime", "~"}, {"qsort", "~"}, {"bsearch", "~"},
    {"srand", "v"}, {"rand", ""}, {"_splitpath", "pq"}, {"_splitpath_s", "pQ"}, {"_controlfp_s", "~"},
};
#define NFNS ((int)(sizeof fns / sizeof fns[0]))

static uint32_t size_for(void) { return rnd(4) ? 200 + rnd(500) : rnd(16); }
static uint32_t arguments(rc_ctx *c, const char *name, const char *spec, uint32_t *a, long k) {
  uint32_t n = 0, last = 0;
  if (!strcmp(name, "strtok_s")) {
    a[0] = rnd(4) ? text(0) : 0;
    static const char *const del[] = {" ", " \t,<>(){}[]", ",", "", "ab"};
    a[1] = rnd(3) ? w32_gstr(del[rnd(5)]) : like(1, a[0] ? a[0] : text(0));
    fresh(2);
    a[2] = buf[2];
    w32_wr32(a[2], a[0] ? rnd(0xffffffffu) : rnd(20) ? text(3) : 0);
    return 3;
  }
  if (!strncmp(name, "sscanf", 6)) return scan_args(a, name[6] != 0);
  if (!strcmp(name, "swscanf_s")) {  // the same, the text and the format wide
    n = scan_args(a, 1);
    for (int j = 0; j < 2; j++) {
      uint8_t *s = h(j);
      for (int i = (int)strlen((char *)s); i >= 0; i--) s[2 * i] = s[i], s[2 * i + 1] = 0;
    }
    return n;
  }
  if (!strcmp(name, "qsort") || !strcmp(name, "bsearch")) {
    // elements that are texts, in order by the CRT's strcmp or _stricmp (which finds more of them equal)
    int sort = *name == 'q';
    uint32_t count = rnd(rnd(4) ? 12 : 60), width = 2 + rnd(12), cmp = rnd(5) == 0;
    fresh(0);
    fresh(1);
    int few = !rnd(4);
    for (uint32_t i = 0; i < count; i++) {
      uint8_t *e = h(0) + i * width;
      for (uint32_t j = 0; j < width; j++) e[j] = few ? pick(0) : pick(3);
      e[rnd(8) ? width - 1 : rnd(width)] = 0;
      e[width - 1] = 0;
    }
    if (!sort) {
      for (uint32_t i = 1; i < count; i++)  // sorted, for the search
        for (uint32_t j = i; j; j--) {
          uint8_t t[16], *x = h(0) + (j - 1) * width, *y = x + width;
          if ((cmp ? strcasecmp((char *)x, (char *)y) : strcmp((char *)x, (char *)y)) <= 0) break;
          memcpy(t, y, width);
          memcpy(y, x, width);
          memcpy(x, t, width);
        }
      if (count && rnd(4)) memcpy(h(1), h(0) + rnd(count) * width, width);
      else h(1)[0] = pick(3), h(1)[1] = 0;
      a[n++] = buf[1];
    }
    a[n++] = buf[0];
    a[n++] = count;
    a[n++] = width;
    a[n++] = rc32_image_export(rc32_image_base("msvcr100.dll"), cmp ? "_stricmp" : "strcmp");
    return n;
  }
  if (!strcmp(name, "strftime")) {
    static const char *const known[] = {"%Y-%m-%d %H:%M:%S", "%a %b %d %H:%M:%S %Y", "%d/%m/%y", "%c", "%x %X", "%%", ""};
    fresh(0);
    fresh(1);
    fresh(2);
    a[0] = buf[0];
    a[1] = size_for();
    char *f = (char *)h(1);
    if (!rnd(3)) strcpy(f, known[rnd(7)]);
    else {
      for (int m = (int)rnd(8); m--;) f += sprintf(f, "%s%%%c", &"  -:"[rnd(5)], "aAbBpdHIjmMSwyY%"[rnd(16)]);
      *f = 0;
    }
    a[2] = buf[1];
    int32_t t[9];
    some_date(t);
    t[5] = (int32_t)rnd(1101);
    if (!rnd(20)) t[rnd(8)] = (int32_t)rnd(100) - 20;
    memcpy(h(2), t, sizeof t);
    a[3] = buf[2];
    return 4;
  }
  if (!strcmp(name, "_controlfp_s")) {
    static const uint16_t rc[4] = {0, 0x400, 0x800, 0xc00};
    static const uint16_t pc[3] = {0, 0x200, 0x300};
    uint32_t r = rnd(4), m = rnd(3) ? 0x3f : rnd(64), u = rnd(6) ? r : rnd(4), w = rnd(6) ? m : rnd(64);
    c->fpu.cw = (uint16_t)(m | 0x40 | pc[rnd(3)] | rc[r] | (rnd(8) ? 0 : 0x1000));
    c->mxcsr = w << 7 | u << 13 | (rnd(16) ? 0 : 0x8000) | (rnd(16) ? 0 : 0x40) | (w32_crt_left ? 0x20 : 0);  // (0: not set)
    fresh(0);
    a[0] = rnd(4) ? buf[0] : 0;
    a[1] = (const uint32_t[]){0, 0x10000, 0x20000, 0x9001f, 0x30000}[rnd(5)];
    a[2] = (const uint32_t[]){0, 0x30000, 0x30000, 0x30000, 0x10000, 0x300, 0x8001f}[rnd(rnd(4) ? 4 : 7)];
    return 3;
  }
  for (int b = 0; *spec; spec++, b++) {
    switch (*spec) {
      case 's': a[n++] = last = text(b); break;
      case 'l': a[n++] = like(b, last); break;
      case 'W': last = text(6); a[n++] = wide(b, last); break;
      case 'L': a[n++] = wide(b, like(7, last)); break;
      case 'b': case 'd': fresh(b); a[n++] = *spec == 'b' || rnd(60) ? buf[b] + rnd(4) * 2 : 0; break;
      case 'B': a[n++] = text(b); break;
      case 'V': a[n++] = wide(b, text(6)); break;
      case 'z': a[n++] = size_for(); break;
      case 'Z': a[n++] = size_for() / 2; break;
      case 'n': a[n++] = near_len(last); if (spec[-2] == 'b' && a[n - 1] > 400) a[n - 1] = 7; break;
      case 'N': a[n++] = near_len(last) & 0xff; break;
      case 'i': a[n++] = whole_text(b); break;
      case 'f': a[n++] = real_text(b); break;
      case 'e': fresh(b); a[n++] = rnd(3) ? buf[b] : 0; break;
      case 'r': a[n++] = (const uint32_t[]){0, 10, 10, 16, 8, 2, 36, 3}[rnd(8)]; break;
      case 'c': 
        a[n++] = k < 512 ? (uint32_t)(k - 192) : rnd(384) - 128;
        if (w32_crt_left && a[n - 1] + 128 > 383) a[n - 1] = 0;  // (no character: what the CRT says is by chance)
        break;
      case 'C': a[n++] = k < 1024 ? (uint32_t)(k - 512) : rnd(0xffffffffu); break;
      case 'w': a[n++] = k < 512 ? (uint32_t)k : rnd(16) ? rnd(256) | rnd(8) << 29 : rnd(0xffffffffu); break;
      case 'v': a[n++] = rnd(3) ? rnd(0xffffffffu) : rnd(1000) - 500; break;
      case 'p': a[n++] = path_text(b); break;
      case 'q': for (int j = 0; j < 4; j++) { fresh(b + j); a[n++] = rnd(3) ? buf[b + j] : 0; } break;
      case 'Q':
        for (int j = 0; j < 4; j++) {
          fresh(b + j);
          a[n++] = rnd(3) ? buf[b + j] : 0;
          a[n] = a[n - 1] ? j ? rnd(6) ? 256 : rnd(20) : 3 : 0;
          n++;
        }
        break;
      case 't': fresh(b); w32_wr64(buf[b], (uint64_t)some_time()); a[n++] = buf[b]; break;
      case 'T': { int64_t t = some_time(); a[n++] = (uint32_t)t; a[n++] = (uint32_t)((uint64_t)t >> 32); break; }
      case 'm': {
        fresh(b);
        int32_t t[9];
        some_date(t);
        if (!rnd(4)) t[5] = 70 + (int32_t)rnd(1100);
        if (!rnd(4)) t[rnd(5)] = (int32_t)rnd(4000) - 2000;
        if (!rnd(6)) t[0] = (int32_t)rnd(800000000);
        if (!rnd(10)) t[8] = (int32_t)rnd(3) - 1;
        memcpy(h(b), t, sizeof t);
        a[n++] = buf[b];
        break;
      }
    }
  }
  return n;
}

// A text of 20 digits or more within 2^-63 of halfway between two doubles (bits 53) or two floats (24), which the CRT's own
// error decides; ties of fewer digits are the same in both
int crt_halfway(const char *t, int bits) {
  char s[1200];
  int digits = 0;
  snprintf(s, sizeof s, "%s", t + strspn(t, " \t\r\n\v\f"));
  for (char *p = s; *p; p++) {
    if ((*p | 32) == 'd') *p = 'e';
    if ((*p | 32) == 'e') break;
    digits += digits ? *p >= '0' && *p <= '9' : *p >= '1' && *p <= '9';
  }
  int e;
  long double v = roundl(ldexpl(fabsl(frexpl(strtold(s, 0), &e)), 64));  // (64 bits, as the CRT's own; arm64's has 113)
  uint64_t m = v < 0x1p64L ? (uint64_t)v : 0, half = 1ull << (63 - bits);
  m &= 2 * half - 1;
  if (bits == 24 && m == half) return 1;  // (and a float's any)
  return digits > 19 && m + 1 >= half && m <= half + 1;
}
// A qsort that our own pair did (w32_crt_left): equal elements are in an order of its own, which C leaves open. In order, and
// the same elements as before?
static int sorted(const uint8_t *before, const uint32_t *a) {
  uint32_t w = a[2], n = a[1];
  int stricmp_ = a[3] == rc32_image_export(rc32_image_base("msvcr100.dll"), "_stricmp");
  const uint8_t *now = RC32_H(a[0]), *was = before + (a[0] - buf[0] + 16);
  for (uint32_t k = 0; k < n; k++) {
    const char *e = (const char *)now + k * w;
    if (k && (stricmp_ ? strcasecmp(e - w, e) : strcmp(e - w, e)) > 0) return 0;
    int more = 0;
    for (uint32_t j = 0; j < n; j++) more += !memcmp(e, now + j * w, w) - !memcmp(e, was + j * w, w);
    if (more) return 0;
  }
  return 1;
}

// the call set up on c as the export is entered: the arguments, the return address below them
static void enter(rc_ctx *c, uint32_t esp0, const uint32_t *a, uint32_t n) {
  uint32_t sp = esp0 - 4 * n - 260, ra = SENT;
  memcpy(RC32_H(sp + 4), a, 4 * (size_t)n);
  memcpy(RC32_H(sp), &ra, 4);
  c->r[4] = sp;
  c->ret_to = 0;
  c->r[0] = c->r[2] = 0xdeadbeef;
}
static uint8_t *all_bytes(void) { return RC32_H(buf[0] - 16); }
#define ALL (8 * (BUF + 64))

static double ns_of(rc_ctx *c, w32_crt_fn *f, rc_fn fn, uint32_t esp0) {  // 64 calls' arguments, over and over
  struct timespec t0, t1;
  double ns = 0;
  long calls = 0;
  const char *spec = 0;
  for (int k = 0; k < NFNS; k++) if (!strcmp(fns[k].name, f->name)) spec = fns[k].args;
  rng = 12345;
  for (int set = 0; set < 64; set++) {
    uint32_t a[24] = {0}, n = spec ? arguments(c, f->name, spec, a, 2000 + set) : 1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int k = 0; k < 500; k++) {
      enter(c, esp0, a, n);
      fn(c);
      c->fpu.top = 0;
      c->fpu.tag = 0xff;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ns += (double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec);
    calls += 500;
  }
  return ns / (double)calls;
}

static void show(const char *name, const uint32_t *a, uint32_t n, const uint8_t *before, const char *why) {
  fprintf(stderr, "FAIL api: %s(", name);
  for (uint32_t w = 0; w < n; w++) {
    uint32_t at = a[w] - buf[0] + 16;  // in the buffers as they were
    fprintf(stderr, "%s0x%x", w ? ", " : "", a[w]);
    if (at >= ALL || before[at] == 0xa5) continue;
    fprintf(stderr, "=\"");
    for (uint32_t k = at; k < at + 60 && k < ALL && before[k]; k++)
      fprintf(stderr, before[k] >= 32 && before[k] < 127 ? "%c" : "\\x%02x", before[k]);
    fprintf(stderr, "\"");
  }
  fprintf(stderr, "): %s\n", why);
}

// A check (w32_crt_compare) of a call that writes more than the texts above are long: what the call was given has to be
// put back whole before the export runs on it. So a text of 5,000 grows by three characters, once, and 6,000 bytes move
// 16 on, over themselves, from what was there.
static int large(rc_ctx *c, uint32_t esp0) {
  uint32_t g = w32_galloc(16384), add = w32_gstr("abc");
  uint8_t *p = RC32_H(g);
  char why[200] = "";
  memset(p, 'x', 5000);
  p[5000] = 0;
  enter(c, esp0, (const uint32_t[]){g, 16384, add}, 3);
  int bad = w32_crt_compare(c, w32_crt_named("strcat_s"), why, sizeof why) != 1 || strlen((char *)p) != 5003;
  for (int k = 0; k < 16384; k++) p[k] = (uint8_t)(k * 7 >> 3);
  enter(c, esp0, (const uint32_t[]){g + 16, 16000, g, 6000}, 4);
  bad |= w32_crt_compare(c, w32_crt_named("memmove_s"), why, sizeof why) != 1;
  for (int k = 0; k < 16384; k++) bad |= p[k] != (uint8_t)((k >= 16 && k < 6016 ? k - 16 : k) * 7 >> 3);
  if (bad) fprintf(stderr, "FAIL api: a call that writes over 4 KB, checked: %s\n", *why ? why : "not what it writes once");
  w32_gfree(g, 16384);
  return bad;
}

int crt_api_probe(rc_ctx *c, int verbose, int bench, long times) {
  long cases = CASES * times;  // of each function
  uint32_t base = rc32_image_base("msvcr100.dll"), esp0 = (uint32_t)c->r[4];
  uint32_t block = w32_galloc(ALL);
  for (int k = 0; k < 8; k++) buf[k] = block + 16 + (uint32_t)k * (BUF + 64);
  int fails = 0, nf = 0;
  long total = 0;
  w32_crt_fn *f;
  for (int k = 0; (f = w32_crt_nth(k)); k++, nf++) {
    int j = 0;
    while (j < NFNS && strcmp(fns[j].name, f->name)) j++;
    if (j == NFNS) { fprintf(stderr, "FAIL api: nothing here for %s\n", f->name); fails++; continue; }
    if (rc32_lookup(rc32_image_export(base, f->name)) != f->entry) {
      fprintf(stderr, "FAIL api: %s is not overridden (LP_NATIVE_CRT=0?)\n", f->name);
      return 1;
    }
    long native = 0, passed = 0, bad = 0;
    static uint8_t before[ALL], after[ALL];
    for (long i = 0; fns[j].args && native < cases && i < 4 * cases; i++) {
      uint32_t a[24] = {0}, n = arguments(c, f->name, fns[j].args, a, i);
      uint16_t cw = c->fpu.cw;
      uint32_t sse = c->mxcsr;
      memcpy(before, all_bytes(), ALL);
      enter(c, esp0, a, n);
      c->fpu.top = 0;
      c->fpu.tag = 0xff;
      char why[200] = "";
      int r = w32_crt_compare(c, f, why, sizeof why), open = 0;
      if (r < 0) { passed++; continue; }
      if (!r && w32_crt_left && !strcmp(f->name, "qsort") && sorted(before, a)) r = open = 1;
      if (!r && w32_crt_left && *fns[j].args == 'f' && crt_halfway((const char *)before + (a[0] - buf[0] + 16), 53)) r = open = 1;
      native++;
      // once more through the export's entry: the return, and every byte of every buffer
      double st = c->fpu.st[c->fpu.top & 7];
      uint32_t eax = (uint32_t)c->r[0];
      memcpy(after, all_bytes(), ALL);
      if (r && !open && strcmp(f->name, "rand")) {
        memcpy(all_bytes(), before, ALL);
        c->fpu.cw = cw;
        c->mxcsr = sse;
        enter(c, esp0, a, n);
        c->fpu.top = 0;
        c->fpu.tag = 0xff;
        f->entry(c);
        const char *bad_at = 0;
        if (c->ret_to != SENT || (uint32_t)c->r[4] != esp0 - 4 * n - 256) bad_at = "it returned elsewhere";
        else if (strchr("iqo", f->result) && (uint32_t)c->r[0] != eax) bad_at = "another result through its entry";
        else if (f->result == 'd' && memcmp(&st, &c->fpu.st[c->fpu.top & 7], 8)) bad_at = "another double there";
        else if (memcmp(after, all_bytes(), ALL)) bad_at = "other memory than the CRT's";
        if (bad_at) snprintf(why, sizeof why, "%s", bad_at), r = 0;
      }
      if (!r && bad++ < 6) show(f->name, a, n, before, why);
    }
    c->fpu.cw = 0x27f;
    c->mxcsr = 0x1f80;
    if (!fns[j].args) {  // the present, both ways: the same but for the time between
      uint8_t v[2][16];
      for (int way = 0; way < 2; way++) {
        uint32_t a[1] = {buf[0]};
        fresh(0);
        enter(c, esp0, a, 1);
        if (way) f->entry(c); else w32_crt_translated(c, f);
        memcpy(v[way], h(0), 16);
        if (c->ret_to != SENT) bad++;
      }
      int64_t t0, t1;
      memcpy(&t0, v[0], 8);
      memcpy(&t1, v[1], 8);
      if (t1 < t0 || t1 > t0 + 1 || memcmp(v[0] + 10, v[1] + 10, 6)) bad++, fprintf(stderr, "FAIL api: %s\n", f->name);
      native = 1;
    }
    if (bad || (fns[j].args && native < cases)) fails++;
    if (verbose || bad || (fns[j].args && native < cases))
      fprintf(stderr, "  %-16s %ld calls the same, %ld differ, %ld left to the CRT%s\n", f->name, native - bad, bad, passed,
              native < cases && fns[j].args ? "  <-- too few" : "");
    total += native;
    // (not one that changes what the next call would be given)
    if (bench && !strstr("strncat strcat_s wcsncat_s strtok_s", f->name))
      fprintf(stderr, "bench %s: %.0f ns translated, %.0f native\n", f->name, ns_of(c, f, f->crt, esp0),
              ns_of(c, f, f->entry, esp0));
  }
  fails += large(c, esp0);
  c->r[4] = esp0;
  fprintf(stderr, "api: %d functions, %ld calls compared, %d functions with differences\n", nf, total, fails);
  return fails != 0;
}
