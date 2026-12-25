// msvcr100's characters and strings, native (win32_crt.c says how, and by whose rules). The game sets no locale but
// "C", and its code page is 1252 (win32_kernel32.c), one byte a character: the _mbs functions are the str ones, and
// only ASCII letters have a case.
//
// Not C's: strcmp answers -1, 0 or 1, and the functions that compare a number of characters or without case the
// difference of the two characters; the _s functions leave what doesn't fit, a null and a bad size to the CRT, whose
// invalid parameter handler ends the program.
#include <string.h>

#include "win32_crt.h"

// --- characters ----------------------------------------------------------------------------------
#define X4(v) v, v, v, v
#define X8(v) X4(v), X4(v)
#define X16(v) X8(v), X8(v)
#define X6(v) X4(v), v, v
#define X20(v) X16(v), X4(v)
const uint8_t w32_crt_ctype[384] = {
    X16(0), X16(0), X16(0), X16(0), X16(0), X16(0), X16(0), X16(0),  // -128 to -1
    X8(CT_CNTRL), CT_CNTRL, CT_SPACE | CT_CNTRL, X4(CT_SPACE | CT_CNTRL), CT_CNTRL, CT_CNTRL, X16(CT_CNTRL),
    CT_SPACE | CT_BLANK, X8(CT_PUNCT), X6(CT_PUNCT), CT_PUNCT,
    X8(CT_DIGIT | CT_HEX), CT_DIGIT | CT_HEX, CT_DIGIT | CT_HEX, X6(CT_PUNCT),
    CT_PUNCT, X6(CT_UPPER | CT_HEX), X20(CT_UPPER), X6(CT_PUNCT), X6(CT_LOWER | CT_HEX), X20(CT_LOWER),
    X4(CT_PUNCT), CT_CNTRL,
};

// isalpha and the like: the flags the character has of the mask. Past the table (an int that is no character), the CRT
#define IS(name, mask)                              \
  CRT_FN(name, 'i', 0) {                            \
    int ch = (int)A(0);                             \
    if (ch < -128 || ch > 255) return 0;            \
    return w32_crt_i(c, (uint32_t)w32_crt_is(ch, mask)); \
  }
IS(isalpha, CT_UPPER | CT_LOWER)
IS(isalnum, CT_UPPER | CT_LOWER | CT_DIGIT)
IS(isupper, CT_UPPER)
IS(islower, CT_LOWER)
IS(isdigit, CT_DIGIT)
IS(isxdigit, CT_HEX)
IS(isspace, CT_SPACE)
IS(ispunct, CT_PUNCT)
IS(iscntrl, CT_CNTRL)
CRT_FN(tolower, 'i', 0) { return w32_crt_i(c, (uint32_t)w32_crt_lower((int)A(0))); }
CRT_FN(toupper, 'i', 0) { return w32_crt_i(c, (uint32_t)w32_crt_upper((int)A(0))); }
// no character of code page 1252 is the first of two
CRT_FN(_ismbblead, 'i', 0) { return w32_crt_i(c, 0); }
// iswctype(ch, mask): Latin-1 by its table, the rest of Unicode by Windows' (GetStringTypeW, the seam's)
static uint32_t wtype(uint32_t ch) {
  if (ch < 128) {
    uint32_t t = (uint32_t)w32_crt_is((int)ch, 0xff);
    return t | (t & (CT_UPPER | CT_LOWER) ? 0x100 : 0) | (ch == 9 ? CT_BLANK : 0);  // (_ALPHA is of the wide table alone)
  }
  if (ch < 0xa0) return CT_CNTRL;
  if (ch == 0xa0) return CT_SPACE | CT_BLANK;
  if (ch == 0xb2 || ch == 0xb3 || ch == 0xb9) return CT_PUNCT | CT_DIGIT;  // the raised 2, 3 and 1
  if (ch < 0xc0 || ch == 0xd7 || ch == 0xf7) return CT_PUNCT;
  return 0x100 | (ch < 0xdf ? CT_UPPER : CT_LOWER);
}
CRT_FN(iswctype, 'i', 0) {
  uint32_t ch = A(0) & 0xffff;
  if (ch >= 256) return 0;
  return w32_crt_i(c, wtype(ch) & A(1));
}

// --- narrow strings --------------------------------------------------------------------------------
// p, in the string at g, as a guest address
static inline uint32_t in(uint32_t g, const char *p) { return p ? g + (uint32_t)(p - w32_crt_s(g)) : 0; }

static inline int sign(int d) { return d < 0 ? -1 : d > 0; }
CRT_FN(strcmp, 'i', 0) { return w32_crt_i(c, (uint32_t)sign(strcmp(w32_crt_s(A(0)), w32_crt_s(A(1))))); }
CRT_FN(strrchr, 'i', 0) { return w32_crt_i(c, in(A(0), strrchr(w32_crt_s(A(0)), (char)A(1)))); }
CRT_FN(strstr, 'i', 0) { return w32_crt_i(c, in(A(0), strstr(w32_crt_s(A(0)), w32_crt_s(A(1))))); }
CRT_FN(strpbrk, 'i', 0) { return w32_crt_i(c, in(A(0), strpbrk(w32_crt_s(A(0)), w32_crt_s(A(1))))); }
CRT_FN(strspn, 'i', 0) { return w32_crt_i(c, (uint32_t)strspn(w32_crt_s(A(0)), w32_crt_s(A(1)))); }
CRT_FN(strcspn, 'i', 0) { return w32_crt_i(c, (uint32_t)strcspn(w32_crt_s(A(0)), w32_crt_s(A(1)))); }
CRT_FN(memchr, 'i', 0) { return w32_crt_i(c, in(A(0), memchr(w32_crt_s(A(0)), (int)A(1), A(2)))); }
// the difference of the first characters that differ in the first n
CRT_FN(strncmp, 'i', 0) {
  const uint8_t *a = RC32_H(A(0)), *b = RC32_H(A(1));
  uint32_t n = A(2), k = 0;
  if (!n) return w32_crt_i(c, 0);
  while (k < n - 1 && a[k] && a[k] == b[k]) k++;
  return w32_crt_i(c, (uint32_t)(a[k] - b[k]));
}
static inline uint32_t icmp(const uint8_t *a, const uint8_t *b, uint32_t n) {
  for (uint32_t k = 0; k < n; k++) {
    int x = w32_crt_lower(a[k]), y = w32_crt_lower(b[k]);
    if (x != y || !x) return (uint32_t)(x - y);
  }
  return 0;
}
CRT_FN(_stricmp, 'i', 0) {
  if (!A(0) || !A(1)) return 0;
  return w32_crt_i(c, icmp(RC32_H(A(0)), RC32_H(A(1)), 0xffffffffu));
}
CRT_FN(_strnicmp, 'o', 0) {
  if (!A(2)) return w32_crt_i(c, 0);
  if (!A(0) || !A(1) || A(2) > 0x7fffffff) return 0;
  return w32_crt_i(c, (uint32_t)sign((int)icmp(RC32_H(A(0)), RC32_H(A(1)), A(2))));  // (this one: -1, 0 or 1)
}
CRT_FN(strcoll, 'i', 0) {  // the "C" locale's order is the characters'
  if (!A(0) || !A(1)) return 0;
  return n_strcmp(c);
}

// What each writes, for a check: the `units` of w bytes at arg(0). (Not the size a caller gives for its buffer: that may
// be more than the buffer has, and another thread may be writing what is behind it.)
static uint32_t wlen(const uint16_t *s, uint32_t n) {  // up to n
  uint32_t k = 0;
  while (k < n && s[k]) k++;
  return k;
}
static uint32_t len(uint32_t g, uint32_t n) { return g ? (uint32_t)strnlen(w32_crt_s(g), n) : 0; }
static uint32_t wide_len(uint32_t g, uint32_t n) { return g ? wlen(w32_crt_w(g), n) : 0; }
static uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }
#define WRITES(fn, w, units)                          \
  static int fn(rc_ctx *c, w32_crt_area *a) {         \
    a[0] = (w32_crt_area){A(0), A(0) ? (units) * (w) : 0}; \
    return 1;                                         \
  }
#define FITS(units) least(units, A(1))  // the _s functions' (dst, size, ...)
WRITES(w_2n, 1, A(2))                   // (dst, src, n)
WRITES(w_2w, 2, A(2))
WRITES(w_cpy, 1, FITS(len(A(2), A(1)) + 1))
WRITES(w_ncpy, 1, FITS(len(A(2), least(A(1), A(3))) + 1))
WRITES(w_cat, 1, FITS(len(A(0), A(1)) + len(A(2), A(1)) + 1))
WRITES(w_move, 1, FITS(A(3)))
WRITES(w_case, 1, FITS(len(A(0), A(1)) + 1))
WRITES(w_wncpy, 2, FITS(wide_len(A(2), least(A(1), A(3))) + 1))
WRITES(w_wncat, 2, FITS(wide_len(A(0), A(1)) + wide_len(A(2), least(A(1), A(3))) + 1))

CRT_FN(strncpy, 'i', w_2n) {  // the rest of the n filled with 0
  uint32_t n = A(2);
  if (n) {
    char *d = w32_crt_s(A(0));
    const char *s = w32_crt_s(A(1));
    uint32_t k = (uint32_t)strnlen(s, n);
    memmove(d, s, k);
    memset(d + k, 0, n - k);
  }
  return w32_crt_i(c, A(0));
}
static int w_ncat(rc_ctx *c, w32_crt_area *a) {
  uint32_t have = (uint32_t)strlen(w32_crt_s(A(0)));
  a[0] = (w32_crt_area){A(0), have + (uint32_t)(A(2) ? strnlen(w32_crt_s(A(1)), A(2)) : 0) + 1};
  return 1;
}
CRT_FN(strncat, 'i', w_ncat) {
  if (A(2)) {
    char *d = w32_crt_s(A(0));
    const char *s = w32_crt_s(A(1));
    uint32_t k = (uint32_t)strnlen(s, A(2));
    d += strlen(d);
    memmove(d, s, k);
    d[k] = 0;
  }
  return w32_crt_i(c, A(0));
}

// the _s functions (dst, size, src[, n]): what fits, with its 0; else the CRT's
#define TRUNCATE 0xffffffffu  // _TRUNCATE: as much as fits, and STRUNCATE
#define STRUNCATE 80
static int put_s(rc_ctx *c, uint32_t at, uint32_t src, uint32_t n) {  // at: where the text goes in dst
  uint32_t dst = A(0), size = A(1);
  if (!dst || !size || !src || size > 0x7fffffff || at >= size) return 0;
  uint32_t room = size - at, k = (uint32_t)strnlen(w32_crt_s(src), n < room ? n : room);
  if (k >= room) {
    if (n != TRUNCATE) return 0;
    k = room - 1;
    memmove(w32_crt_s(dst + at), w32_crt_s(src), k);
    *w32_crt_s(dst + at + k) = 0;
    return w32_crt_i(c, STRUNCATE);
  }
  memmove(w32_crt_s(dst + at), w32_crt_s(src), k);
  *w32_crt_s(dst + at + k) = 0;
  return w32_crt_i(c, 0);
}
static uint32_t at_end(rc_ctx *c) {  // where dst's 0 is, or its size when it has none
  return A(0) && A(1) <= 0x7fffffff ? (uint32_t)strnlen(w32_crt_s(A(0)), A(1)) : A(1);
}
CRT_FN(strcpy_s, 'i', w_cpy) { return put_s(c, 0, A(2), 0x7fffffff); }
CRT_FN(strcat_s, 'i', w_cat) { return put_s(c, at_end(c), A(2), 0x7fffffff); }
CRT_FN(strncpy_s, 'i', w_ncpy) {
  if (!A(0) && !A(1) && !A(3)) return w32_crt_i(c, 0);
  if (A(0) && A(1) && A(1) <= 0x7fffffff && !A(3)) {  // none asked for: the empty string, whatever src is
    *w32_crt_s(A(0)) = 0;
    return w32_crt_i(c, 0);
  }
  return put_s(c, 0, A(2), A(3));
}
CRT_FN(memmove_s, 'i', w_move) {
  if (!A(3)) return w32_crt_i(c, 0);
  if (!A(0) || !A(2) || A(1) < A(3)) return 0;
  memmove(RC32_H(A(0)), RC32_H(A(2)), A(3));
  return w32_crt_i(c, 0);
}
static int recase(rc_ctx *c, int (*to)(int)) {  // (string, size)
  if (!A(0) || !A(1) || A(1) > 0x7fffffff) return 0;
  uint8_t *s = RC32_H(A(0));
  if (strnlen((char *)s, A(1)) == A(1)) return 0;
  for (; *s; s++) *s = (uint8_t)to(*s);
  return w32_crt_i(c, 0);
}
CRT_FN(_strlwr_s, 'i', w_case) { return recase(c, w32_crt_lower); }
CRT_FN(_strupr_s, 'i', w_case) { return recase(c, w32_crt_upper); }

// strtok_s(string or null, delimiters, context): the context is where the next call goes on
static int w_tok(rc_ctx *c, w32_crt_area *a) {
  if (!A(2)) return 0;
  uint32_t s = A(0) ? A(0) : w32_rd32(A(2));
  a[0] = (w32_crt_area){A(2), 4};
  a[1] = (w32_crt_area){s, s ? (uint32_t)strlen(w32_crt_s(s)) + 1 : 0};
  return 2;
}
CRT_FN(strtok_s, 'i', w_tok) {
  if (!A(1) || !A(2)) return 0;
  uint32_t s = A(0) ? A(0) : w32_rd32(A(2));
  if (!s) return 0;
  const char *del = w32_crt_s(A(1));
  s += (uint32_t)strspn(w32_crt_s(s), del);
  uint32_t n = (uint32_t)strcspn(w32_crt_s(s), del), end = s + n;
  if (*w32_crt_s(end)) *w32_crt_s(end++) = 0;
  w32_wr32(A(2), end);
  return w32_crt_i(c, n ? s : 0);
}

// the multibyte ones, one byte a character here: the same but for nulls, which are the CRT's
CRT_FN(_mbscmp, 'i', 0) { return A(0) && A(1) ? n_strcmp(c) : 0; }
CRT_FN(_mbsicmp, 'i', 0) { return n__stricmp(c); }
CRT_FN(_mbscspn, 'i', 0) { return A(0) && A(1) ? n_strcspn(c) : 0; }
CRT_FN(_mbsstr, 'i', 0) { return A(0) && A(1) ? n_strstr(c) : 0; }
CRT_FN(_mbsnbcpy, 'i', w_2n) { return A(0) && A(1) ? n_strncpy(c) : 0; }

// --- wide strings ----------------------------------------------------------------------------------
static inline uint32_t wicmp(const uint16_t *a, const uint16_t *b, uint32_t n) {
  for (uint32_t k = 0; k < n; k++) {
    int x = w32_crt_lower(a[k]), y = w32_crt_lower(b[k]);
    if (x != y || !x) return (uint32_t)(x - y);
  }
  return 0;
}
CRT_FN(_wcsicmp, 'i', 0) {
  if (!A(0) || !A(1)) return 0;
  return w32_crt_i(c, wicmp(w32_crt_w(A(0)), w32_crt_w(A(1)), 0xffffffffu));
}
CRT_FN(_wcsnicmp, 'i', 0) {
  if (!A(2)) return w32_crt_i(c, 0);
  if (!A(0) || !A(1)) return 0;
  return w32_crt_i(c, wicmp(w32_crt_w(A(0)), w32_crt_w(A(1)), A(2)));
}
CRT_FN(_wcsicoll, 'i', 0) { return n__wcsicmp(c); }
CRT_FN(wcscoll, 'i', 0) {
  if (!A(0) || !A(1)) return 0;
  const uint16_t *a = w32_crt_w(A(0)), *b = w32_crt_w(A(1));
  while (*a && *a == *b) a++, b++;
  return w32_crt_i(c, (uint32_t)sign(*a - *b));
}
CRT_FN(wcsstr, 'i', 0) {
  const uint16_t *s = w32_crt_w(A(0)), *t = w32_crt_w(A(1));
  uint32_t n = wlen(t, 0xffffffffu);
  if (!n) return w32_crt_i(c, A(0));
  for (uint32_t k = 0; s[k]; k++) {
    uint32_t j = 0;
    while (j < n && s[k + j] == t[j]) j++;
    if (j == n) return w32_crt_i(c, A(0) + 2 * k);
  }
  return w32_crt_i(c, 0);
}
CRT_FN(wcsncpy, 'i', w_2w) {
  uint32_t n = A(2);
  if (n) {
    uint16_t *d = w32_crt_w(A(0));
    const uint16_t *s = w32_crt_w(A(1));
    uint32_t k = wlen(s, n);
    memmove(d, s, 2 * (size_t)k);
    memset(d + k, 0, 2 * (size_t)(n - k));
  }
  return w32_crt_i(c, A(0));
}
static int wput_s(rc_ctx *c, uint32_t at, uint32_t src, uint32_t n) {
  uint32_t dst = A(0), size = A(1);
  if (!dst || !size || !src || size > 0x3fffffff || at >= size) return 0;
  uint32_t room = size - at, k = wlen(w32_crt_w(src), n < room ? n : room);
  uint16_t *d = w32_crt_w(dst) + at;
  uint32_t r = 0;
  if (k >= room) {
    if (n != TRUNCATE) return 0;
    k = room - 1;
    r = STRUNCATE;
  }
  memmove(d, w32_crt_w(src), 2 * (size_t)k);
  d[k] = 0;
  return w32_crt_i(c, r);
}
CRT_FN(wcsncpy_s, 'i', w_wncpy) {
  if (!A(0) && !A(1) && !A(3)) return w32_crt_i(c, 0);
  if (A(0) && A(1) && A(1) <= 0x3fffffff && !A(3)) {
    *w32_crt_w(A(0)) = 0;
    return w32_crt_i(c, 0);
  }
  return wput_s(c, 0, A(2), A(3));
}
CRT_FN(wcsncat_s, 'i', w_wncat) {
  if (!A(0) && !A(1) && !A(3)) return w32_crt_i(c, 0);
  if (!A(0) || !A(1) || A(1) > 0x3fffffff || !A(2)) return 0;
  return wput_s(c, wlen(w32_crt_w(A(0)), A(1)), A(2), A(3));
}

// --- between them: in the "C" locale a wide character below 256 is the byte, and any other none ---------
static int w_wcstombs(rc_ctx *c, w32_crt_area *a) {
  a[0] = (w32_crt_area){A(0), A(0) ? least(wide_len(A(1), A(2)) + 1, A(2)) : 0};
  return 1;
}
CRT_FN(wcstombs, 'i', w_wcstombs) {  // (dst or null for the length, src, n)
  if (!A(1) || (A(0) && A(2) > 0x7fffffff)) return 0;
  const uint16_t *s = w32_crt_w(A(1));
  uint8_t *d = A(0) ? RC32_H(A(0)) : 0;
  uint32_t n = d ? A(2) : 0xffffffffu, k = 0;
  for (; k < n && s[k]; k++) {
    if (s[k] > 255) {
      w32_crt_errno(c, W32_EILSEQ);
      return w32_crt_i(c, 0xffffffffu);
    }
    if (d) d[k] = (uint8_t)s[k];
  }
  if (d && k < n) d[k] = 0;
  return w32_crt_i(c, k);
}
static int w_wcstombs_s(rc_ctx *c, w32_crt_area *a) {
  a[0] = (w32_crt_area){A(0), A(0) ? 4 : 0};
  a[1] = (w32_crt_area){A(1), A(1) ? least(wide_len(A(3), least(A(2), A(4))) + 1, A(2)) : 0};
  return 2;
}
CRT_FN(wcstombs_s, 'i', w_wcstombs_s) {  // (length with the 0 or null, dst, size, src, n)
  uint32_t dst = A(1), size = A(2), n = A(4);
  if (!dst || !size || size > 0x7fffffff || !A(3)) return 0;
  const uint16_t *s = w32_crt_w(A(3));
  uint32_t k = wlen(s, n < size ? n : size);
  if (k >= size) return 0;  // no room for the 0
  for (uint32_t j = 0; j < k; j++)
    if (s[j] > 255) return 0;
  uint8_t *d = RC32_H(dst);
  for (uint32_t j = 0; j < k; j++) d[j] = (uint8_t)s[j];
  d[k] = 0;
  if (A(0)) w32_wr32(A(0), k + 1);
  return w32_crt_i(c, 0);
}
static int w_mbtowc(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){A(0), A(0) ? 2 : 0}; return 1; }
CRT_FN(mbtowc, 'i', w_mbtowc) {  // (dst or null, src, n)
  if (!A(1) || !A(2)) return w32_crt_i(c, 0);
  uint8_t b = *(uint8_t *)RC32_H(A(1));
  if (A(0)) *w32_crt_w(A(0)) = b;
  return w32_crt_i(c, b != 0);
}
static int w_wctomb(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){A(0), A(0) ? 1 : 0}; return 1; }
CRT_FN(wctomb, 'i', w_wctomb) {
  if (!A(0) || (A(1) & 0xffff) > 255) return 0;
  *(uint8_t *)RC32_H(A(0)) = (uint8_t)A(1);
  return w32_crt_i(c, 1);
}

w32_crt_fn *const w32_crt_str[] = {
    CRT_ROW(isalpha), CRT_ROW(isalnum), CRT_ROW(isupper), CRT_ROW(islower), CRT_ROW(isdigit), CRT_ROW(isxdigit),
    CRT_ROW(isspace), CRT_ROW(ispunct), CRT_ROW(iscntrl), CRT_ROW(tolower), CRT_ROW(toupper), CRT_ROW(_ismbblead),
    CRT_ROW(iswctype), CRT_ROW(strcmp), CRT_ROW(strrchr), CRT_ROW(strstr), CRT_ROW(strpbrk),
    CRT_ROW(strspn), CRT_ROW(strcspn), CRT_ROW(memchr), CRT_ROW(strncmp), CRT_ROW(_stricmp),
    CRT_ROW(_strnicmp), CRT_ROW(strcoll), CRT_ROW(strncpy), CRT_ROW(strncat), CRT_ROW(strcpy_s), CRT_ROW(strcat_s),
    CRT_ROW(strncpy_s), CRT_ROW(memmove_s), CRT_ROW(_strlwr_s), CRT_ROW(_strupr_s), CRT_ROW(strtok_s),
    CRT_ROW(_mbscmp), CRT_ROW(_mbsicmp), CRT_ROW(_mbscspn), CRT_ROW(_mbsstr), CRT_ROW(_mbsnbcpy),
    CRT_ROW(_wcsicmp), CRT_ROW(_wcsnicmp), CRT_ROW(_wcsicoll), CRT_ROW(wcscoll), CRT_ROW(wcsstr), CRT_ROW(wcsncpy),
    CRT_ROW(wcsncpy_s), CRT_ROW(wcsncat_s), CRT_ROW(wcstombs), CRT_ROW(wcstombs_s), CRT_ROW(mbtowc), CRT_ROW(wctomb),
    0};
