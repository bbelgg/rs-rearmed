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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_crt.h"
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

static void to_crt(rc_ctx *c, int x) { w32_crt_translated(c, &x_crt[x]); }

// --- the output ----------------------------------------------------------------------------------
typedef struct {
  char *p;
  size_t n, cap;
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

// Of any size, from 25 of the host's digits, correctly rounded
static int digits17_any(double x, char *man, int *decpt) {
  char e[48];
  snprintf(e, sizeof e, "%.24e", x < 0 ? -x : x);  // d.<24 digits>e+XX
  *decpt = atoi(e + 27) + 1;  // x = 0.d1d2... * 10^decpt
  man[0] = e[0];
  memcpy(man + 1, e + 2, 16);
  man[17] = 0;
  // what follows the 17 digits within about 1e-8 of half, an exact tie among them: the CRT's own rounding decides
  // (above). (1122.69984235617584999999962... is a 5 and zeros in the 25.)
  if (!memcmp(e + 18, "50000000", 8) || !memcmp(e + 18, "49999999", 8)) return 0;
  if (e[18] >= '5') {  // the 18th digit and the rest: more than half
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

// The text of |x| with ndec decimals into t (no sign; up to 1000 characters): its 17 significant digits ($I10_OUTPUT's,
// rounded on what follows them), rounded half up at the precision (_fptostr), with zeros past the 17th, laid out as
// _cftof2_l lays them out. The 17 digits are taken from 25 of the host's, correctly rounded. Returns the length, or -1
// when the CRT is to do it.
static int f_text(double x, int ndec, char *t) {
  char man[19], dig[1024];
  int decpt = 0;
  man[0] = 0;  // $I10_OUTPUT's zero: no digits
  if (x != 0 && !digits17(x, man, &decpt) && !digits17_any(x, man, &decpt)) return -1;
  int places = ndec + decpt;
  if (places > (int)sizeof dig - 2 || (decpt > 0 ? decpt : 1) + ndec + 2 > 1000) return -1;
  // _fptostr: an overflow digit, the digits (zeros past the mantissa), half up on the next one
  int n = 0, m = 0;
  dig[n++] = '0';
  for (int k = 0; k < places; k++) dig[n++] = man[m] ? man[m++] : '0';
  if (places >= 0 && man[m] >= '5') {
    int k = n - 1;
    while (dig[k] == '9') dig[k--] = '0';
    dig[k]++;
  }
  const char *d = dig + 1;
  if (dig[0] == '1') d = dig, decpt++;
  int nd = (int)(dig + n - d), o = 0;
  // _cftof2_l: the integral digits (or a 0), the point, zeros before the first digit of a fraction, the rest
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

// --- _output_l -------------------------------------------------------------------------------------
enum { FL_SIGN = 1, FL_SIGNSP = 2, FL_LEFT = 4, FL_LEADZERO = 8, FL_ALTERNATE = 16, FL_SHORT = 32, FL_I64 = 64,
       FL_LONG = 128 };
#define MAXPRECISION 512

// The output of fmt with the arguments at ap (a guest address) into o: 0, or -1 for what the CRT is to do
static int format(out *o, const char *f, uint32_t ap) {
  for (;;) {
    const char *lit = f;
    while (*f && *f != '%') f++;
    if (f > lit && put(o, lit, (size_t)(f - lit))) return -1;
    if (!*f) return 0;
    f++;
    int flags = 0, width = 0, precision = -1;
    for (;; f++) {
      if (*f == '-') flags |= FL_LEFT;
      else if (*f == '+') flags |= FL_SIGN;
      else if (*f == ' ') flags |= FL_SIGNSP;
      else if (*f == '#') flags |= FL_ALTERNATE;
      else if (*f == '0') flags |= FL_LEADZERO;
      else break;
    }
    if (*f == '*') {
      width = (int)w32_rd32(ap);
      ap += 4;
      f++;
      if (width > 0x100000 || width < -0x100000) return -1;  // (as the digits: INT_MIN and the like to the CRT)
      if (width < 0) {
        flags |= FL_LEFT;
        width = -width;
      }
    } else {
      while (*f >= '0' && *f <= '9') {
        width = width * 10 + (*f++ - '0');
        if (width > 0x100000) return -1;
      }
    }
    if (*f == '.') {
      f++;
      precision = 0;
      if (*f == '*') {
        precision = (int)w32_rd32(ap);
        ap += 4;
        f++;
        if (precision < 0) precision = -1;
      } else {
        while (*f >= '0' && *f <= '9') {
          precision = precision * 10 + (*f++ - '0');
          if (precision > 0x100000) return -1;
        }
      }
    }
    if (*f == 'h') flags |= FL_SHORT, f++;
    else if (f[0] == 'l' && f[1] == 'l') flags |= FL_I64, f += 2;
    else if (*f == 'l') flags |= FL_LONG, f++;
    else if (f[0] == 'I' && f[1] == '6' && f[2] == '4') flags |= FL_I64, f += 3;
    else if (f[0] == 'I' && f[1] == '3' && f[2] == '2') f += 3;
    else if (f[0] == 'I' && f[1] && strchr("diouxX", f[1])) f++;
    char ch = *f++, text[1024];
    const char *tx = text, *prefix = "";
    int len = 0, neg = 0, signed_ = 0;
    switch (ch) {
      case '%':
        if (flags || width || precision >= 0) return -1;
        if (put(o, "%", 1)) return -1;
        continue;
      case 'c':
        if (flags & (FL_LONG | FL_I64)) return -1;
        text[0] = (char)w32_rd32(ap);
        ap += 4;
        len = 1;
        break;
      case 's': {
        if (flags & (FL_LONG | FL_I64)) return -1;
        uint32_t s = w32_rd32(ap);
        ap += 4;
        int max = precision < 0 ? 0x7fffffff : precision;
        tx = s ? (const char *)RC32_H(s) : "(null)";
        while (len < max && tx[len]) len++;
        break;
      }
      case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': {
        if (flags & FL_LONG && flags & FL_SHORT) return -1;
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
        unsigned radix = ch == 'o' ? 8 : ch == 'x' || ch == 'X' ? 16 : 10;
        if ((ch == 'x' || ch == 'X') && flags & FL_ALTERNATE) prefix = ch == 'x' ? "0x" : "0X";
        if (precision < 0) precision = 1;
        else {
          flags &= ~FL_LEADZERO;
          if (precision > MAXPRECISION) precision = MAXPRECISION;
        }
        if (!v) prefix = "";
        const char *dg = ch == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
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
      case 'f': {
        if (flags & (FL_SHORT | FL_I64)) return -1;
        double x;
        memcpy(&x, RC32_H(ap), 8);
        ap += 8;
        if (x != x || x - x != 0) return -1;  // NaN, infinity: 1.#QNAN0 and the like
        if (precision < 0) precision = 6;
        if (precision > MAXPRECISION) precision = MAXPRECISION;
        len = f_text(x, precision, text);
        if (len < 0) return -1;
        if (flags & FL_ALTERNATE && !precision) text[len++] = '.';
        neg = 1 / x < 0;  // the sign of the double, -0 included ("-0.000000", as the CRT)
        signed_ = 1;
        break;
      }
      default:
        return -1;
    }
    // the sign or a space; blanks, the prefix, zeros, the text, blanks
    char sign[2] = {0};
    if (signed_) sign[0] = neg ? '-' : flags & FL_SIGN ? '+' : flags & FL_SIGNSP ? ' ' : 0;
    if (sign[0]) prefix = sign;
    int plen = (int)strlen(prefix), padding = width - len - plen;
    if (!(flags & (FL_LEFT | FL_LEADZERO)) && pad(o, ' ', padding)) return -1;
    if (put(o, prefix, (size_t)plen)) return -1;
    if ((flags & FL_LEADZERO) && !(flags & FL_LEFT) && pad(o, '0', padding)) return -1;
    if (put(o, tx, (size_t)len)) return -1;
    if ((flags & FL_LEFT) && pad(o, ' ', padding)) return -1;
  }
}

// At most count characters of the output into buf, the 0 after them when there is room: the length, or -1 when it
// didn't fit (msvcr100's _vsnprintf; vsprintf has no count). With no buf (and a count of 0), or count_only, the length
// alone (_vscprintf). 0 when the CRT is to do the call.
static int run(rc_ctx *c, uint32_t buf, uint32_t count, uint32_t fmt, uint32_t ap, int count_only) {
  if (!w32_crt_c_locale() || !fmt || (!buf && count)) return 0;
  if (!buf) count_only = 1;  // _vsnprintf(0, 0, ...): the length, as the CRT's (the game sizes its buffers so)
  if (count > 0x7fffffff) count = 0x7fffffff;
  out o;
  o.p = o.small;
  o.n = 0;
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
  o.n = 0;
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
  o.n = 0;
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
  o.n = 0;
  o.cap = sizeof o.small;
  int r = format(&o, w32_crt_s(fmt), ap);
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
