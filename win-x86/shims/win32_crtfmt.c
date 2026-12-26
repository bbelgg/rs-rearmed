// Native overrides of msvcr100's string formatting: _vsnprintf, _snprintf, vsprintf, sprintf, _vscprintf, _scprintf,
// the _s ones of them (_vsnprintf_s, _snprintf_s, sprintf_s) and two wide ones for numbers (_vswprintf, _snwprintf)
// (docs/windows/DESIGN.md "Libraries"), bound as the math ones are (win32_crtmath.c, rc32_override_add).
//
// The game writes its profile as JSON one token at a time through vsprintf and _vsnprintf: about 270,000 calls for a
// profile of 200 KB, "%f" for every number; and it builds the text of a menu's lists through _vscprintf and vsprintf,
// a few calls a song. Translated, each call goes through the CRT's locale update (four kernel32 calls), its output
// state machine (a lead-byte test for each character) and, for a number, its 80-bit decimal conversion: a third of the
// pause whenever the game saves, on the way back to the main menu, and a quarter of the pause into Learn a Song. Here
// the same output is made on the host, 3 to 50 times faster.
//
// What is made here is what msvcr100's _output_l makes, by its own rules (VC++ 2010's CRT source), not C99's:
//   - flags - + space # 0, a width and a precision (digits or *), sizes h, l, ll, I, I32, I64;
//   - c and s (narrow), d i u o x X, f, %%; "(null)" for a null string, cut to the precision;
//   - the '0' flag pads any conversion, a precision turns it off for an integer, and "0x" is left out for 0;
//   - f: msvcr100 takes 17 significant digits of the double ($I10_OUTPUT), zeros after them, and rounds them half up
//     at the precision (_fptostr): 999999.9999995 (999999.99999949999...) is 1000000.000000 there, and 0.0078125 is
//     0.007813, where C rounds the exact value, half to even (999999.999999, 0.007812). The 17 digits are rounded
//     from 96-bit arithmetic, not the exact value, so where what follows them is within about 1e-8 of half (an
//     exact tie among them: 12345678.0009765625 goes down there, 8368377975047.84375 up), the CRT makes the text.
// Anything else (wide strings and characters, e E g G a A p n, an infinity or a NaN, an odd size or a malformed
// specification, a null format) and every call while the locale is not "C" (setlocale, watched below: its decimal
// point would be another) runs the translated export, which is still there: the call is handed to it as it came.
// The outcome is the CRT's: at most count characters; the terminating 0 when the output is shorter than count; the
// length, or -1 when it did not fit; with no buffer and a count of 0, the length (the game sizes its buffers so).
// Without room for the 0, errno is ERANGE; else it is left as it was. crt_probe (win-x86/crt/tests) holds them to the CRT.
//
// Our own pair of DLLs (win32_crtown.c) has no translated export to leave the rest to: format() makes that too when it is
// asked to (`all`), by what msvcr100 answers, and the functions at the end of the file are those exports.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

static int native;  // set once the overrides are there (w32_crtfmt_register)

enum {  // from _vsnprintf_s on: where the strings and numbers are native (w32_crt_on)
  X_VSNPRINTF, X_SNPRINTF, X_VSPRINTF, X_SPRINTF, X_VSCPRINTF, X_SCPRINTF, X_VSNPRINTF_S, X_SNPRINTF_S, X_SPRINTF_S,
  X_VSWPRINTF, X_SNWPRINTF, X_N
};
static w32_crt_fn x_crt[X_N] = {{.name = "_vsnprintf"}, {.name = "_snprintf"},  {.name = "vsprintf"},
                                {.name = "sprintf"},    {.name = "_vscprintf"}, {.name = "_scprintf"},
                                {.name = "_vsnprintf_s"}, {.name = "_snprintf_s"}, {.name = "sprintf_s"},
                                {.name = "_vswprintf"}, {.name = "_snwprintf"}};

static void to_crt(rc_ctx *c, int x) { w32_crt_leave(c, &x_crt[x]); }

// --- the output ----------------------------------------------------------------------------------
typedef struct {
  char *p;
  size_t n, cap;
  int odd;  // a wide character without a narrow one was left out
  char small[1024];
} out;
static int put(out *o, const char *s, size_t n) {
  if (o->n + n > o->cap) {
    size_t cap = o->cap * 2 > o->n + n ? o->cap * 2 : o->n + n;
    if (cap > 0x7fffffff) return -1;
    char *p = o->p == o->small ? malloc(cap) : realloc(o->p, cap);
    if (!p) return -1;
    if (o->p == o->small) memcpy(p, o->small, o->n);
    o->p = p;
    o->cap = cap;
  }
  memcpy(o->p + o->n, s, n);
  o->n += n;
  return 0;
}
static int pad(out *o, char ch, int n) {
  char b[64];
  memset(b, ch, sizeof b);
  for (; n > 0; n -= (int)sizeof b)
    if (put(o, b, n < (int)sizeof b ? (size_t)n : sizeof b)) return -1;
  return 0;
}

// --- %f, as msvcr100's _cftof makes it -------------------------------------------------------------
// The 17 significant digits of |x|, x not 0, and its decimal point: |x| = 0.<man> * 10^decpt. Two ways, and each 0 when
// it can't say: this one for an everyday size (1e-5 to 1e17), in whole numbers alone, ten times faster (a profile has
// tens of thousands of them). x is m / 2^s, and m * 10^k fits 128 bits, so what is left under the 17th digit is exact.
static int digits17(double x, char *man, int *decpt) {
  static const uint64_t p10[] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000,
                                 10000000000, 100000000000, 1000000000000, 10000000000000, 100000000000000,
                                 1000000000000000, 10000000000000000, 100000000000000000, 1000000000000000000};
  uint64_t bits, d;
  memcpy(&bits, &x, 8);
  int e = (int)(bits >> 52 & 0x7ff) - 1075;
  uint64_t m = (bits & 0xfffffffffffffull) | 1ull << 52;
  x = x < 0 ? -x : x;
  if (!(x >= 1e-5 && x < 1e17)) return 0;
  int dp = -4;  // x < 10^dp
  for (double p = 1e-4; x >= p; p *= 10) dp++;  // (a power that is not exact may be off by one: looked at below)
  for (int again = 0; again < 3; again++) {
    int k = 17 - dp;  // x * 10^k has 17 digits before the point
    if (k < 0 || k > 22) return 0;
    unsigned __int128 v = (unsigned __int128)m * p10[k > 18 ? 18 : k];
    if (k > 18) v *= p10[k - 18];  // m < 2^53, 10^22 < 2^74: 127 bits
    if (e >= 0) {
      v <<= e;  // x < 1e17 is under 2^57, so e < 5, and k is 1 at most there
      d = (uint64_t)v;
    } else {
      int s = -e;
      if (s > 100) return 0;
      unsigned __int128 rest = v & (((unsigned __int128)1 << s) - 1), half = (unsigned __int128)1 << (s - 1);
      unsigned __int128 off = rest > half ? rest - half : half - rest;
      if (v >> s >= p10[17]) { dp++; continue; }
      if (s > 26 ? off <= half >> 25 : !off) return 0;  // within 1.5e-8 of half
      d = (uint64_t)(v >> s) + (rest > half);
    }
    if (d < p10[16]) { dp--; continue; }
    if (d >= p10[17]) {
      if (d != p10[17]) { dp++; continue; }
      d = p10[16];
      dp++;
    }
    for (int i = 16; i >= 0; i--) man[i] = (char)('0' + d % 10), d /= 10;
    man[17] = 0;
    *decpt = dp;
    return 1;
  }
  return 0;
}

// Of any size, from 25 of the host's digits, correctly rounded; all: from more of them, and an exact half goes down, or
// up where there are 2, 5 or 7 digits before the point, which is what the CRT does with nine out of ten
static int digits17_any(double x, char *man, int *decpt, int all) {
  char e[72];
  int more = all ? 48 : 24;
  snprintf(e, sizeof e, "%.*e", more, x < 0 ? -x : x);  // d.<24 digits>e+XX
  *decpt = atoi(e + more + 3) + 1;  // x = 0.d1d2... * 10^decpt
  man[0] = e[0];
  memcpy(man + 1, e + 2, 16);
  man[17] = 0;
  // what follows the 17 digits within about 1e-8 of half, an exact tie among them: the CRT's own rounding decides
  // (above). (1122.69984235617584999999962... is a 5 and zeros in the 25.)
  if (!all && (!memcmp(e + 18, "50000000", 8) || !memcmp(e + 18, "49999999", 8))) return 0;
  int x10 = *decpt - 1, half = all && e[18] == '5' && strspn(e + 19, "0") == 31 && x10 != 1 && x10 != 4 && x10 != 6;
  if (e[18] >= '5' && !half) {  // the 18th digit and the rest: more than half
    int k = 16;
    while (k >= 0 && man[k] == '9') man[k--] = '0';
    if (k >= 0) {
      man[k]++;
    } else {  // 99999999999999999.5 and the like: 1 and a place more
      memmove(man + 1, man, 17);
      man[0] = '1';
      man[17] = 0;
      (*decpt)++;
    }
  }
  return 1;
}

// The digits man, 0.<man> * 10^decpt, rounded half up to `places` of them (_fptostr), with zeros past the last, into dig
// (places + 2 characters): the first of them, and the point moved when the rounding carried
static const char *rounded(const char *man, int places, int *decpt, char *dig) {
  int n = 0, m = 0;
  dig[n++] = '0';  // an overflow digit, the digits, half up on the next one
  for (int k = 0; k < places; k++) dig[n++] = man[m] ? man[m++] : '0';
  dig[n] = 0;
  if (places >= 0 && man[m] >= '5') {
    int k = n - 1;
    while (dig[k] == '9') dig[k--] = '0';
    dig[k]++;
  }
  if (dig[0] != '1') return dig + 1;
  ++*decpt;
  return dig;
}
// Digits with ndec decimals, laid out as _cftof2_l lays them out: the integral digits (or a 0), the point, zeros before
// the first digit of a fraction, the rest. The length
static int laid_out(const char *d, int decpt, int ndec, char *t) {
  int nd = (int)strlen(d), o = 0;
  if (decpt <= 0) {
    t[o++] = '0';
  } else {
    memcpy(t, d, (size_t)decpt);
    o = decpt;
    d += decpt;
    nd -= decpt;
  }
  if (ndec > 0) {
    t[o++] = '.';
    if (decpt < 0) {
      int z = ndec < -decpt ? ndec : -decpt;
      memset(t + o, '0', (size_t)z);
      o += z;
    }
    memcpy(t + o, d, (size_t)nd);
    o += nd;
  }
  return o;
}

// The text of |x| with ndec decimals into t (no sign; up to 1000 characters): its 17 significant digits ($I10_OUTPUT's,
// rounded on what follows them), rounded half up at the precision (_fptostr), with zeros past the 17th, laid out as
// _cftof2_l lays them out. The 17 digits are taken from 25 of the host's, correctly rounded. Returns the length, or -1
// when the CRT is to do it.
static int f_text(double x, int ndec, char *t) {
  char man[19], dig[1024];
  int decpt = 0;
  man[0] = 0;  // $I10_OUTPUT's zero: no digits
  if (x != 0 && !digits17(x, man, &decpt) && !digits17_any(x, man, &decpt, 0)) return -1;
  int places = ndec + decpt;
  if (places > (int)sizeof dig - 2 || (decpt > 0 ? decpt : 1) + ndec + 2 > 1000) return -1;
  const char *d = rounded(man, places, &decpt, dig);
  return laid_out(d, decpt, ndec, t);
}

// --- the other forms of a double, for our own pair -------------------------------------------------------------------
#define REAL_TEXT 1024  // (308 digits before the point, 512 after it)
// $I10_OUTPUT of any |x|: an infinity's and a NaN's digits are a text, which the rounding then takes for digits
static void digits_all(double x, char *man, int *decpt) {
  uint64_t b;
  memcpy(&b, &x, 8);
  uint64_t frac = b & 0xfffffffffffffull;
  *decpt = 0;
  man[0] = 0;
  if ((b >> 52 & 0x7ff) == 0x7ff) {
    strcpy(man, !frac ? "1#INF" : !(frac >> 51) ? "1#SNAN" : b >> 63 && frac == 1ull << 51 ? "1#IND" : "1#QNAN");
    *decpt = 1;
  } else if (x != 0 && !digits17(x, man, decpt)) {
    digits17_any(x, man, decpt, 1);
  }
}
// d.ddde+XXX: ndec digits after the first one, three of the exponent
static int e_text(const char *man, int decpt, int ndec, int alternate, char e, char *t) {
  char dig[REAL_TEXT];
  int zero = !*man, o = 0;
  const char *d = rounded(man, ndec + 1, &decpt, dig);
  t[o++] = d[0];
  if (ndec > 0 || alternate) t[o++] = '.';
  memcpy(t + o, d + 1, (size_t)ndec);
  o += ndec;
  int x = zero ? 0 : decpt - 1;
  return o + sprintf(t + o, "%c%c%03d", e, x < 0 ? '-' : '+', x < 0 ? -x : x);
}
// The zeros at the end of a fraction dropped, and the point after them; what follows the digits (an exponent) moves up
static int cropped(char *t, int n) {
  char *p = memchr(t, '.', (size_t)n);
  if (!p) return n;
  char *e = p + 1, *end = t + n;
  while (e < end && (*e | 32) != 'e') e++;
  char *q = e;
  while (q[-1] == '0') q--;
  if (q[-1] == '.') q--;
  memmove(q, e, (size_t)(end - e));
  return n - (int)(e - q);
}
static int g_text(const char *man, int decpt, int digits, int alternate, char e, char *t) {
  char dig[REAL_TEXT];
  int x = decpt;
  rounded(man, digits, &x, dig);  // (where the point is once it is rounded says which form it is)
  int n;
  if (x - 1 < -4 || x - 1 >= digits) {
    n = e_text(man, decpt, digits - 1, alternate, e, t);
  } else {
    const char *d = rounded(man, digits, &decpt, dig);
    char keep[REAL_TEXT];  // (`digits` of them, without the carry's)
    snprintf(keep, sizeof keep, "%.*s", digits, d);
    n = laid_out(keep, decpt, digits - decpt, t);
    if (alternate && !memchr(t, '.', (size_t)n)) t[n++] = '.';
  }
  return alternate ? n : cropped(t, n);
}
// h.hhhhp+d, without its 0x
static int a_text(double x, int ndec, int alternate, int upper, char *t) {
  uint64_t b;
  memcpy(&b, &x, 8);
  int e = (int)(b >> 52 & 0x7ff), o = 0;
  uint64_t m = (b & 0xfffffffffffffull) | (uint64_t)(e != 0) << 52;
  if (ndec < 13) {
    m += 7ull << (48 - 4 * ndec);  // (by the next digit alone: from 9 on up)
    m &= ~0ull << (52 - 4 * ndec);
  }
  const char *dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  t[o++] = dg[m >> 52];
  if (ndec > 0 || alternate) t[o++] = '.';
  for (int k = 0; k < ndec; k++) t[o++] = k < 13 ? dg[m >> (48 - 4 * k) & 15] : '0';
  int p = !(b << 1) ? 0 : e ? e - 1023 : -1022;
  return o + sprintf(t + o, "%c%+d", upper ? 'P' : 'p', p);
}

// --- _output_l -------------------------------------------------------------------------------------
enum { FL_SIGN = 1, FL_SIGNSP = 2, FL_LEFT = 4, FL_LEADZERO = 8, FL_ALTERNATE = 16, FL_SHORT = 32, FL_I64 = 64,
       FL_LONG = 128 };
#define MAXPRECISION 512

// n characters, narrow or wide ones, into the output, which is of the other kind or the same. -1 also for a wide one
// that has no narrow one in the "C" locale (those before it are out by then), -3 for a wide 0xffff, which is written and
// ends the output, as it means the end of a file too
static int put_as(out *o, const void *s, size_t n, int from_wide, int wide) {
  if (from_wide && wide)
    for (size_t k = 0; k < n; k++)
      if (((const uint16_t *)s)[k] == 0xffff) return put(o, s, (k + 1) * 2), -3;
  if (from_wide == wide) return put(o, s, n << wide);
  uint16_t w[128];
  char b[128];
  int none = 0;
  for (size_t k, at = 0; at < n && !none; at += k) {
    for (k = 0; k < 128 && at + k < n; k++) {
      if (wide) w[k] = ((const uint8_t *)s)[at + k];
      else if ((none = ((const uint16_t *)s)[at + k] > 255)) break;
      else b[k] = (char)((const uint16_t *)s)[at + k];
    }
    if (put(o, wide ? (const char *)w : b, k << wide)) return -1;
  }
  return -none;
}
static int pad_as(out *o, char ch, int n, int wide) {
  if (!wide) return pad(o, ch, n);
  uint16_t w = (uint8_t)ch;
  for (; n > 0; n--)
    if (put(o, (const char *)&w, 2)) return -1;
  return 0;
}

// The output of fmt with the arguments at ap (a guest address) into o: 0, or -1 for what the CRT is to do. wide: the
// format and the output are; all: nothing is left to the CRT, -1 is a character that can't be made, -2 a refused %n, -3 the
// end that a wide 0xffff is
static inline __attribute__((always_inline)) int format_any(out *o, const void *fmt, uint32_t ap, const int wide,
                                                            const int all) {
  const uint8_t *f = fmt;
#define AT(k) (wide ? ((const uint16_t *)(const void *)f)[k] : f[k])
#define GO(n) (f += (n) << wide)
  for (;;) {
    const uint8_t *lit = f;
    while (AT(0) && AT(0) != '%') GO(1);
    if (f > lit && put(o, (const char *)lit, (size_t)(f - lit))) return -1;  // (an 0xffff in a format: not looked for)
    if (!AT(0)) return 0;
    GO(1);
    int flags = 0, width = 0, precision = -1;
    for (;; GO(1)) {
      if (AT(0) == '-') flags |= FL_LEFT;
      else if (AT(0) == '+') flags |= FL_SIGN;
      else if (AT(0) == ' ') flags |= FL_SIGNSP;
      else if (AT(0) == '#') flags |= FL_ALTERNATE;
      else if (AT(0) == '0') flags |= FL_LEADZERO;
      else break;
    }
    if (AT(0) == '*') {
      width = (int)w32_rd32(ap);
      ap += 4;
      GO(1);
      if (width > 0x100000 || width < -0x100000) return -1;  // (as the digits: INT_MIN and the like to the CRT)
      if (width < 0) {
        flags |= FL_LEFT;
        width = -width;
      }
    } else {
      while (AT(0) >= '0' && AT(0) <= '9') {
        width = width * 10 + (AT(0) - '0');
        GO(1);
        if (width > 0x100000) return -1;
      }
    }
    if (AT(0) == '.') {
      GO(1);
      precision = 0;
      if (AT(0) == '*') {
        precision = (int)w32_rd32(ap);
        ap += 4;
        GO(1);
        if (precision < 0) precision = -1;
      } else {
        while (AT(0) >= '0' && AT(0) <= '9') {
          precision = precision * 10 + (AT(0) - '0');
          GO(1);
          if (precision > 0x100000) return -1;
        }
      }
    }
    do {
      if (AT(0) == 'h') flags |= FL_SHORT, GO(1);
      else if (AT(0) == 'l' && AT(1) == 'l') flags |= FL_I64, GO(2);
      else if (AT(0) == 'l') flags |= FL_LONG, GO(1);
      else if (AT(0) == 'I' && AT(1) == '6' && AT(2) == '4') flags |= FL_I64, GO(3);
      else if (AT(0) == 'I' && AT(1) == '3' && AT(2) == '2') GO(3);
      else if (AT(0) == 'I' && AT(1) && AT(1) < 128 && strchr("diouxX", AT(1))) GO(1);
      else if (all && AT(0) == 'w') flags |= FL_LONG, GO(1);
      else if (all && (AT(0) == 'L' || AT(0) == 'F' || AT(0) == 'N')) GO(1);
      else break;
    } while (all);
    unsigned ch = AT(0);
    if (ch) GO(1);
    else if (all) return 0;
    char text[1024];
    const void *tx = text;
    const char *prefix = "";
    int len = 0, neg = 0, signed_ = 0, tx_wide = 0;
    switch (ch) {
      case '%':
        if (!all && (flags || width || precision >= 0)) return -1;
        if (put_as(o, "%", 1, 0, wide)) return -1;
        continue;
      case 'C': case 'S':
        if (!all) return -1;
        // fall through
      case 'c': case 's': {
        if (!all && flags & (FL_LONG | FL_I64)) return -1;
        // the argument's characters: by the size, or this function's own, and the other kind for a capital
        tx_wide = flags & FL_SHORT ? 0 : flags & FL_LONG ? 1 : wide ^ (ch < 'a');
        uint32_t s = w32_rd32(ap);
        ap += 4;
        if ((ch | 32) == 'c') {
          memcpy(text, &s, 4);
          len = 1;
          if (all && tx_wide && !wide && (uint16_t)s > 255) {  // nothing of it, not its blanks either
            o->odd = 1;
            continue;
          }
          break;
        }
        int max = precision < 0 ? 0x7fffffff : precision;
        tx = s ? RC32_H(s) : (const void *)"(null)";
        if (!s) tx_wide = 0;
        if (tx_wide) while (len < max && ((const uint16_t *)tx)[len]) len++;
        else while (len < max && ((const char *)tx)[len]) len++;
        break;
      }
      case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': case 'p': {
        if (!all && ((flags & FL_LONG && flags & FL_SHORT) || ch == 'p')) return -1;
        if (ch == 'p') precision = 8;
        uint64_t v;
        int is_signed = ch == 'd' || ch == 'i';
        if (flags & FL_I64) {
          uint32_t lo = w32_rd32(ap), hi = w32_rd32(ap + 4);
          v = (uint64_t)hi << 32 | lo;
          ap += 8;
        } else {
          uint32_t w = w32_rd32(ap);
          ap += 4;
          if (flags & FL_SHORT) v = is_signed ? (uint64_t)(int64_t)(int16_t)w : (uint16_t)w;
          else v = is_signed ? (uint64_t)(int64_t)(int32_t)w : w;
        }
        signed_ = is_signed;
        if (is_signed && (int64_t)v < 0) {
          v = -v;
          neg = 1;
        }
        unsigned radix = ch == 'o' ? 8 : ch == 'x' || ch == 'X' || ch == 'p' ? 16 : 10;
        if (radix == 16 && flags & FL_ALTERNATE) prefix = ch == 'x' ? "0x" : "0X";
        if (precision < 0) precision = 1;
        else {
          flags &= ~FL_LEADZERO;
          if (precision > MAXPRECISION) precision = MAXPRECISION;
        }
        if (!v) prefix = "";
        const char *dg = ch == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
        char *e = text + sizeof text, *p = e;
        while (precision-- > 0 || v) {
          *--p = dg[v % radix];
          v /= radix;
        }
        if (ch == 'o' && flags & FL_ALTERNATE && (p == e || *p != '0')) *--p = '0';
        tx = p;
        len = (int)(e - p);
        break;
      }
      case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
        if (!all) return -1;
        // fall through
      case 'f': {
        if (!all && flags & (FL_SHORT | FL_I64)) return -1;
        double x;
        memcpy(&x, RC32_H(ap), 8);
        ap += 8;
        if (!all && (x != x || x - x != 0)) return -1;  // NaN, infinity: 1.#QNAN0 and the like
        if (precision < 0) precision = 6;
        if (precision > MAXPRECISION) precision = MAXPRECISION;
        if (!all) {
          len = f_text(x, precision, text);
          if (len < 0) return -1;
          if (flags & FL_ALTERNATE && !precision) text[len++] = '.';
        } else {
          char man[24];
          int decpt, alt = (flags & FL_ALTERNATE) != 0, finite = x - x == 0;
          digits_all(x, man, &decpt);
          if (ch == 'f') {
            char dig[REAL_TEXT];
            const char *d = rounded(man, precision + decpt, &decpt, dig);
            len = laid_out(d, decpt, precision, text);
            if (alt && !precision) text[len++] = '.';
          } else if ((ch | 32) == 'g') {
            len = g_text(man, decpt, precision ? precision : 1, alt, (char)(ch - 2), text);
          } else if ((ch | 32) == 'e') {
            len = e_text(man, decpt, precision, alt, ch < 'a' ? 'E' : 'e', text);
          } else {
            text[0] = '0', text[1] = ch < 'a' ? 'X' : 'x';
            len = finite ? 2 + a_text(x, precision, alt, ch < 'a', text + 2)
                         : 2 + e_text(man, decpt, precision, alt, 'e', text + 2) - 5;
            if (!finite) len += sprintf(text + len, "%c+0", ch < 'a' ? 'P' : 'p');
          }
        }
        uint64_t bits;
        memcpy(&bits, &x, 8);
        neg = bits >> 63;  // the sign of the double, -0 included ("-0.000000", as the CRT)
        signed_ = 1;
        break;
      }
      case 'Z': {  // {the length in bytes, the room, the text}: a counted text
        if (!all) return -1;
        uint32_t s = w32_rd32(ap), t = s ? w32_rd32(s + 4) : 0;
        ap += 4;
        tx = t ? RC32_H(t) : (const void *)"(null)";
        tx_wide = t && flags & FL_LONG;
        len = t ? *(const int16_t *)RC32_H(s) >> tx_wide : 6;
        break;
      }
      case 'n':
        return all ? -2 : -1;
      default:
        if (!all) return -1;
        memcpy(text, &ch, 4);  // a character that is no conversion stands for itself, without its blanks
        if (put(o, text, (size_t)1 << wide)) return -1;
        continue;
    }
    // the sign or a space; blanks, the prefix, zeros, the text, blanks
    char sign[2] = {0};
    if (signed_) sign[0] = neg ? '-' : flags & FL_SIGN ? '+' : flags & FL_SIGNSP ? ' ' : 0;
    if (sign[0]) prefix = sign;
    int plen = (int)strlen(prefix), padding = width - len - plen;
    if (!(flags & (FL_LEFT | FL_LEADZERO)) && pad_as(o, ' ', padding, wide)) return -1;
    if (put_as(o, prefix, (size_t)plen, 0, wide)) return -1;
    if ((flags & FL_LEADZERO) && !(flags & FL_LEFT) && pad_as(o, '0', padding, wide)) return -1;
    int r = put_as(o, tx, (size_t)len, tx_wide, wide);
    if (r) return r;
    if ((flags & FL_LEFT) && pad_as(o, ' ', padding, wide)) return -1;
  }
#undef AT
#undef GO
}
static int format(out *o, const char *f, uint32_t ap) { return format_any(o, f, ap, 0, 0); }
static int format_all(out *o, const char *f, uint32_t ap) { return format_any(o, f, ap, 0, 1); }
static int format_wide(out *o, const uint16_t *f, uint32_t ap) { return format_any(o, f, ap, 1, 1); }

// At most count characters of the output into buf, the 0 after them when there is room: the length, or -1 when it
// didn't fit (msvcr100's _vsnprintf; vsprintf has no count). With no buf (and a count of 0), or count_only, the length
// alone (_vscprintf). 0 when the CRT is to do the call.
static int run(rc_ctx *c, uint32_t buf, uint32_t count, uint32_t fmt, uint32_t ap, int count_only) {
  if (!w32_crt_c_locale() || !fmt || (!buf && count)) return 0;
  if (!buf) count_only = 1;  // _vsnprintf(0, 0, ...): the length, as the CRT's (the game sizes its buffers so)
  if (count > 0x7fffffff) count = 0x7fffffff;
  out o;
  o.p = o.small;
  o.n = 0, o.odd = 0;
  o.cap = sizeof o.small;
  W32_CRT_IN();
  int r = format(&o, w32_crt_s(fmt), ap);
  if (!r && count_only) {
    c->r[0] = (uint32_t)o.n;
  } else if (!r) {
    size_t n = o.n < count ? o.n : count;
    memcpy(RC32_H(buf), o.p, n);
    if (o.n < count) *(char *)RC32_H(buf + (uint32_t)n) = 0;
    else w32_crt_errno(c, W32_ERANGE);
    c->r[0] = o.n <= count ? (uint32_t)o.n : 0xffffffffu;
  }
  if (!r) {
    W32_CRT_OUT();
    w32_crt_ret(c);
  }
  if (o.p != o.small) free(o.p);
  return !r;
}
// The _s functions: a buffer of `size`, and at most `count` characters (0xffffffff: _TRUNCATE, as many as fit). What
// fits, with its 0; anything else is the CRT's, whose invalid parameter handler may end the program
static int run_s(rc_ctx *c, uint32_t buf, uint32_t size, uint32_t count, int count_given, uint32_t fmt,
                 uint32_t ap) {
  if (!w32_crt_c_locale() || !buf || !size || size > 0x7fffffff || !fmt) return 0;
  out o;
  o.p = o.small;
  o.n = 0, o.odd = 0;
  o.cap = sizeof o.small;
  W32_CRT_IN();
  int r = !format(&o, w32_crt_s(fmt), ap) && o.n < size && o.n <= count;
  if (r) {
    memcpy(RC32_H(buf), o.p, o.n);
    *w32_crt_s(buf + (uint32_t)o.n) = 0;
    if (count >= size && count_given) *w32_crt_s(buf + size - 1) = 0;  // (the CRT ends the whole buffer too)
    W32_CRT_OUT();
    c->r[0] = (uint32_t)o.n;
    w32_crt_ret(c);
  }
  if (o.p != o.small) free(o.p);
  return r;
}
// The wide ones: a format of ASCII with whole numbers and %f alone (the game's are "%u.wem"), made narrow and widened.
// More than count characters is the CRT's
static int run_wide(rc_ctx *c, uint32_t buf, uint32_t count, uint32_t fmt, uint32_t ap) {
  char f[256];
  if (!w32_crt_c_locale() || !buf || !fmt) return 0;
  const uint16_t *w = w32_crt_w(fmt);
  int k = 0, in = 0;  // in: a conversion, up to its letter
  for (; w[k]; k++) {
    if (k == sizeof f - 1 || w[k] > 127) return 0;
    char ch = f[k] = (char)w[k];
    if (!in) in = ch == '%';
    else if (strchr("diouxXf%", ch)) in = 0;
    else if (!strchr("-+ #0123456789.*hlI", ch)) return 0;
  }
  f[k] = 0;
  out o;
  o.p = o.small;
  o.n = 0, o.odd = 0;
  o.cap = sizeof o.small;
  W32_CRT_IN();
  int r = !format(&o, f, ap) && o.n < count;
  if (r) {
    uint16_t *d = w32_crt_w(buf);
    for (size_t j = 0; j < o.n; j++) d[j] = (uint8_t)o.p[j];
    d[o.n] = 0;
    W32_CRT_OUT();
    c->r[0] = (uint32_t)o.n;
    w32_crt_ret(c);
  }
  if (o.p != o.small) free(o.p);
  return r;
}
static uint32_t arg(rc_ctx *c, int k) { return w32_crt_arg(c, k); }
// _vsnprintf(buf, count, fmt, ap), _snprintf(buf, count, fmt, ...), vsprintf(buf, fmt, ap), sprintf(buf, fmt, ...),
// _vscprintf(fmt, ap), _scprintf(fmt, ...)
static void x_vsnprintf(rc_ctx *c) {
  if (!run(c, arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), 0)) to_crt(c, X_VSNPRINTF);
}
static void x_snprintf(rc_ctx *c) {
  if (!run(c, arg(c, 0), arg(c, 1), arg(c, 2), (uint32_t)c->r[4] + 16, 0)) to_crt(c, X_SNPRINTF);
}
static void x_vsprintf(rc_ctx *c) {
  if (!arg(c, 0) || !run(c, arg(c, 0), 0x7fffffff, arg(c, 1), arg(c, 2), 0)) to_crt(c, X_VSPRINTF);
}
static void x_sprintf(rc_ctx *c) {
  if (!arg(c, 0) || !run(c, arg(c, 0), 0x7fffffff, arg(c, 1), (uint32_t)c->r[4] + 12, 0)) to_crt(c, X_SPRINTF);
}
static void x_vscprintf(rc_ctx *c) {
  if (!run(c, 0, 0, arg(c, 0), arg(c, 1), 1)) to_crt(c, X_VSCPRINTF);
}
static void x_scprintf(rc_ctx *c) {
  if (!run(c, 0, 0, arg(c, 0), (uint32_t)c->r[4] + 8, 1)) to_crt(c, X_SCPRINTF);
}
// _vsnprintf_s(buf, size, count, fmt, ap), _snprintf_s(buf, size, count, fmt, ...), sprintf_s(buf, size, fmt, ...)
static void x_vsnprintf_s(rc_ctx *c) {
  if (!run_s(c, arg(c, 0), arg(c, 1), arg(c, 2), 1, arg(c, 3), arg(c, 4))) to_crt(c, X_VSNPRINTF_S);
}
static void x_snprintf_s(rc_ctx *c) {
  if (!run_s(c, arg(c, 0), arg(c, 1), arg(c, 2), 1, arg(c, 3), (uint32_t)c->r[4] + 20)) to_crt(c, X_SNPRINTF_S);
}
static void x_sprintf_s(rc_ctx *c) {
  if (!run_s(c, arg(c, 0), arg(c, 1), 0xffffffffu, 0, arg(c, 2), (uint32_t)c->r[4] + 16)) to_crt(c, X_SPRINTF_S);
}
// _vswprintf(buf, fmt, ap), which has no count; _snwprintf(buf, count, fmt, ...)
static void x_vswprintf(rc_ctx *c) {
  if (!run_wide(c, arg(c, 0), 0x3fffffff, arg(c, 1), arg(c, 2))) to_crt(c, X_VSWPRINTF);
}
static void x_snwprintf(rc_ctx *c) {
  if (!run_wide(c, arg(c, 0), arg(c, 1), arg(c, 2), (uint32_t)c->r[4] + 16)) to_crt(c, X_SNWPRINTF);
}

// --- the same texts for the game's own functions (win32_json.c) --------------------------------------
// 1 while a text made here is the one msvcr100 would make: the formatting is native, in the "C" locale
int w32_crt_plain(void) { return native && w32_crt_c_locale(); }
// The output of fmt with the arguments at ap, without a terminating 0, into t: its length, or -1 when the CRT is to
// make it or it is longer than n
int w32_crt_format(char *t, size_t n, uint32_t fmt, uint32_t ap) {
  if (!w32_crt_plain()) return -1;
  out o;
  o.p = o.small;
  o.n = 0, o.odd = 0;
  o.cap = sizeof o.small;
  int r = format(&o, w32_crt_s(fmt), ap);
  if (r && w32_crt_own) o.n = 0, r = format_all(&o, w32_crt_s(fmt), ap);
  if (!r && o.n <= n) memcpy(t, o.p, o.n);
  else r = -1;
  if (o.p != o.small) free(o.p);
  return r ? -1 : (int)o.n;
}
// "%f" of x into t (up to 1001 characters): its length, or -1
int w32_crt_fixed6(double x, char *t) {
  if (x != x || x - x != 0) return -1;
  int neg = 1 / x < 0, n = f_text(x, 6, t + neg);
  if (n < 0) return -1;
  if (neg) t[0] = '-';
  return n + neg;
}

int w32_crtfmt_register(const rc32_module *msvcr100) {
  const char *off = getenv("LP_NATIVE_FMT");
  if (off && off[0] == '0') {
    fprintf(stderr, "lp: msvcr100 formatting runs translated (LP_NATIVE_FMT=0)\n");
    return 0;
  }
  w32_crt_watch(msvcr100);
  native = 1;
  static const rc_fn fn[X_N] = {x_vsnprintf, x_snprintf, x_vsprintf, x_sprintf, x_vscprintf, x_scprintf, x_vsnprintf_s,
                                x_snprintf_s, x_sprintf_s, x_vswprintf, x_snwprintf};
  int n = 0;
  int all = w32_crt_on() ? X_N : X_VSNPRINTF_S;
  for (int k = 0; k < all; k++) n += !rc32_override_add("msvcr100.dll", x_crt[k].name, fn[k]);
  return n;
}

// --- what these leave to the pair, for our own (win32_crtown.c) -----------------------------------------------------------
static int begin(rc_ctx *c, out *o, uint32_t fmt, uint32_t ap, int wide) {
  o->p = o->small;
  o->n = 0, o->odd = 0;
  o->cap = sizeof o->small;
  int r = wide ? format_wide(o, w32_crt_w(fmt), ap) : format_all(o, w32_crt_s(fmt), ap);
  o->n >>= wide;
  if (!r && o->odd) w32_crt_errno(c, W32_EILSEQ);
  return r;
}
static void end(out *o) { if (o->p != o->small) free(o->p); }
// What format() couldn't make: refused, or a character that is none here
static uint32_t failed(rc_ctx *c, const char *name, int r) {
  if (r == -2) return w32_own_refuse(c, name, W32_EINVAL, 0xffffffffu);
  if (r == -1) w32_crt_errno(c, W32_EILSEQ);
  return 0xffffffffu;
}
// The functions without a buffer's size: `count` characters at most, and a 0 where one still fits
static void left(rc_ctx *c, const char *name, uint32_t buf, uint32_t count, uint32_t fmt, uint32_t ap, int count_only, int wide) {
  if (!fmt || (!buf && !count_only && count)) return w32_own_back(c, w32_own_refuse(c, name, W32_EINVAL, 0xffffffffu));
  out o;
  int r = begin(c, &o, fmt, ap, wide);
  uint32_t v = r ? failed(c, name, r) : (uint32_t)o.n;
  if (buf && !count_only) {
    if (count > 0x7fffffff) count = 0x7fffffff;
    size_t n = o.n < count ? o.n : count;
    memcpy(RC32_H(buf), o.p, n << wide);
    if (o.n < count) memset(RC32_H(buf + (uint32_t)(n << wide)), 0, (size_t)1 << wide);
    else if (w32_crt_errno(c, W32_ERANGE), o.n > count) v = 0xffffffffu;
  }
  end(&o);
  w32_own_back(c, v);
}
// The _s functions: a buffer of `size`, of which 0xffffffff characters (_TRUNCATE) are as many as fit
static void left_s(rc_ctx *c, const char *name, uint32_t buf, uint32_t size, uint32_t count, int count_given, uint32_t fmt,
                   uint32_t ap) {
  if (fmt && count_given && !count && !buf && !size) return w32_own_back(c, 0);
  if (!fmt || !buf || !size || size > 0x7fffffff) return w32_own_back(c, w32_own_refuse(c, name, W32_EINVAL, 0xffffffffu));
  out o;
  int r = begin(c, &o, fmt, ap, 0);
  uint32_t v = r ? 0xffffffffu : (uint32_t)o.n;
  char *b = w32_crt_s(buf);
  uint32_t most = count_given && count < size ? count : size - 1, n = o.n < most ? (uint32_t)o.n : most;
  memcpy(b, o.p, n);
  if (!r) b[n] = 0;
  if (r) {
    *b = b[size - 1] = 0;
    failed(c, name, r);
  } else if (o.n <= most) {
    if (count_given && count >= size) b[size - 1] = 0;  // (the CRT ends the whole buffer too)
  } else {
    v = 0xffffffffu;
    if (!count_given || (count >= size && count != 0xffffffffu)) {
      *b = 0;
      w32_own_refuse(c, name, W32_ERANGE, 0);
    }
  }
  end(&o);
  w32_own_back(c, v);
}
#define ESP(n) ((uint32_t)c->r[4] + (n))
W32_LEFT(_vsnprintf) { left(c, "_vsnprintf", A(0), A(1), A(2), A(3), !A(0) && !A(1), 0); }
W32_LEFT(_snprintf) { left(c, "_snprintf", A(0), A(1), A(2), ESP(16), !A(0) && !A(1), 0); }
W32_LEFT(vsprintf) { left(c, "vsprintf", A(0), 0x7fffffff, A(1), A(2), 0, 0); }
W32_LEFT(sprintf) { left(c, "sprintf", A(0), 0x7fffffff, A(1), ESP(12), 0, 0); }
W32_LEFT(_vscprintf) { left(c, "_vscprintf", 0, 0, A(0), A(1), 1, 0); }
W32_LEFT(_scprintf) { left(c, "_scprintf", 0, 0, A(0), ESP(8), 1, 0); }
W32_LEFT(_vsnprintf_s) { left_s(c, "_vsnprintf_s", A(0), A(1), A(2), 1, A(3), A(4)); }
W32_LEFT(_snprintf_s) { left_s(c, "_snprintf_s", A(0), A(1), A(2), 1, A(3), ESP(20)); }
W32_LEFT(sprintf_s) { left_s(c, "sprintf_s", A(0), A(1), 0, 0, A(2), ESP(16)); }
W32_LEFT(_vswprintf) { left(c, "_vswprintf", A(0), 0x3fffffff, A(1), A(2), 0, 1); }
W32_LEFT(_snwprintf) { left(c, "_snwprintf", A(0), A(1), A(2), ESP(16), !A(0) && !A(1), 1); }
const w32_own_row w32_own_fmt[] = {
    W32_LEFT_ROW(_vsnprintf) W32_LEFT_ROW(_snprintf) W32_LEFT_ROW(vsprintf) W32_LEFT_ROW(sprintf) W32_LEFT_ROW(_vscprintf)
    W32_LEFT_ROW(_scprintf) W32_LEFT_ROW(_vsnprintf_s) W32_LEFT_ROW(_snprintf_s) W32_LEFT_ROW(sprintf_s)
    W32_LEFT_ROW(_vswprintf) W32_LEFT_ROW(_snwprintf) {0, 0, 0}};
