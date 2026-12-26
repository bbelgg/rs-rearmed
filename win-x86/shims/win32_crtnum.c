// msvcr100's numbers from text, native (win32_crt.c says how, and by whose rules): atoi, strtol and their like, strtod
// and atof, _itoa_s, sscanf, sscanf_s and swscanf_s.
//
// Not C's:
//   - "0x" with no digit after it is no number: the end of what was read is the start;
//   - strtod takes d and D for an exponent as well as e, and neither hexadecimal nor "inf" nor "nan"; it keeps some 80
//     bits of a value and rounds a tie towards zero, where C rounds the exact value, a tie to even. So a value close to
//     a tie (1/512 of the last bit) is the CRT's to make, and one near the ends of a double's range;
//   - sscanf's integers wrap round, where strtol's stop at the largest.
#include <string.h>

#include "rc32_x87.h"
#include "win32_crt.h"
#include "win32_crtown.h"

// --- integers --------------------------------------------------------------------------------------
static inline int digit(int ch) {  // its value in any base, or 99
  if ((unsigned)(ch - '0') < 10) return ch - '0';
  ch = w32_crt_upper(ch);
  return (unsigned)(ch - 'A') < 26 ? ch - 'A' + 10 : 99;
}
// The number at s, up to `max` (its magnitude; one more for a negative one, when it is signed). *end: past its last
// digit, or s when it has none. *over: it is larger than that
static uint64_t whole(const uint8_t *s, int base, uint64_t max, int is_signed, const uint8_t **end, int *over) {
  const uint8_t *p = s;
  while (w32_crt_is(*p, CT_SPACE)) p++;
  int neg = *p == '-';
  if (*p == '-' || *p == '+') p++;
  if (!base) base = *p != '0' ? 10 : (p[1] | 32) == 'x' ? 16 : 8;
  if (base == 16 && *p == '0' && (p[1] | 32) == 'x') p += 2;
  const uint8_t *first = p;
  uint64_t v = 0, top = is_signed && neg ? max + 1 : max;
  *over = 0;
  for (int d; (d = digit(*p)) < base; p++) {
    if (v > (top - (uint64_t)d) / (uint64_t)base) *over = 1;
    if (!*over) v = v * (uint64_t)base + (uint64_t)d;
  }
  *end = p == first ? s : p;
  if (*over) v = top;  // (strtoul("-4294967296") is 1: the largest one, negated)
  return neg ? 0 - v : v;
}
static int w_end(rc_ctx *c, w32_crt_area *a) { a[0] = (w32_crt_area){A(1), A(1) ? 4 : 0}; return 1; }
static int number(rc_ctx *c, uint32_t end_at, uint32_t base, uint64_t max, int is_signed) {
  uint32_t s = A(0);
  const uint8_t *e;
  int over;
  if (!s || base == 1 || base > 36) return 0;
  uint64_t v = whole(RC32_H(s), (int)base, max, is_signed, &e, &over);
  if (over) w32_crt_errno(c, W32_ERANGE);
  if (end_at) w32_wr32(end_at, s + (uint32_t)(e - (const uint8_t *)RC32_H(s)));
  return w32_crt_q(c, v);
}
CRT_FN(strtol, 'i', w_end) { return number(c, A(1), A(2), 0x7fffffff, 1); }
CRT_FN(strtoul, 'i', w_end) { return number(c, A(1), A(2), 0xffffffff, 0); }
CRT_FN(_strtoi64, 'q', w_end) { return number(c, A(1), A(2), 0x7fffffffffffffffull, 1); }
CRT_FN(_strtoui64, 'q', w_end) { return number(c, A(1), A(2), 0xffffffffffffffffull, 0); }
CRT_FN(atoi, 'i', 0) { return number(c, 0, 10, 0x7fffffff, 1); }
CRT_FN(_atoi64, 'q', 0) { return number(c, 0, 10, 0x7fffffffffffffffull, 1); }

// _itoa_s(value, buffer, size, radix): signed in base 10 alone
static int w_itoa(rc_ctx *c, w32_crt_area *a) {
  a[0] = (w32_crt_area){A(1), !A(1) ? 0 : A(2) < 34 ? A(2) : 34};  // (32 digits, a sign and the 0)
  return 1;
}
CRT_FN(_itoa_s, 'i', w_itoa) {
  uint32_t v = A(0), radix = A(3), n = 0;
  if (!A(1) || !A(2) || A(2) > 0x7fffffff || radix < 2 || radix > 36) return 0;
  int neg = radix == 10 && (int32_t)v < 0;
  if (neg) v = 0 - v;
  char t[36];
  do t[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % radix];
  while (v /= radix);
  if (neg) t[n++] = '-';
  if (n + 1 > A(2)) return 0;
  char *d = w32_crt_s(A(1));
  for (uint32_t k = 0; k < n; k++) d[k] = t[n - 1 - k];
  d[n] = 0;
  return w32_crt_i(c, 0);
}

// --- doubles ---------------------------------------------------------------------------------------
// 10^k, k from -P10 to P10, as m * 2^e with m's top bit (bit 127) set: 10^0 multiplied and divided by ten, step by
// step, so the last ones are off by some 2^-118 of themselves
#define P10 360
static struct { unsigned __int128 m; int e; } p10[2 * P10 + 1];
static void p10_make(void) {
  unsigned __int128 top = (unsigned __int128)1 << 127, m = top;
  int e = -127;
  p10[P10].m = m, p10[P10].e = e;
  for (int k = 1; k <= P10; k++) {  // m * 10 = (m + m/4) * 8
    unsigned __int128 q = m + (m >> 2);
    e += 3;
    if (q < m) q = q >> 1 | top, e++;  // (the carry)
    p10[P10 + k].m = m = q, p10[P10 + k].e = e;
  }
  m = top, e = -127;
  for (int k = 1; k <= P10; k++) {  // m / 10 = (m * 4/5) / 8, m * 4/5 with the quotient's next bits
    unsigned __int128 q = m / 5, r = m % 5;
    q = q * 4 + r * 4 / 5;
    e -= 3;
    while (!(q & top)) q <<= 1, e--;
    p10[P10 - k].m = m = q, p10[P10 - k].e = e;
  }
}

// digits * 10^e10, digits not 0, as v / 2^127 * 2^x with v's top bit set: x
static int scaled(uint64_t digits, int e10, unsigned __int128 *out) {
  static int made;
  if (!__atomic_load_n(&made, __ATOMIC_ACQUIRE)) {
    p10_make();  // (two threads make the same)
    __atomic_store_n(&made, 1, __ATOMIC_RELEASE);
  }
  int z = __builtin_clzll(digits);
  uint64_t d = digits << z;
  unsigned __int128 m = p10[P10 + e10].m;
  // d * m: 192 bits, the top 128 kept
  unsigned __int128 lo = (unsigned __int128)d * (uint64_t)m, v = (unsigned __int128)d * (uint64_t)(m >> 64) + (lo >> 64);
  int e = p10[P10 + e10].e - z + 64;
  if (!(v >> 127)) v <<= 1, e--;
  *out = v;
  return e + 127;
}

// digits * 10^e10 as msvcr100 rounds it to a double (53 bits) or a float (24: the scanf family makes one of the text
// itself), in *out; or 0 when the CRT is to say. `cut`: digits is not all of them (its 19 first), which leaves the
// value unsure by one in the last
static int to_real(uint64_t digits, int e10, int cut, int bits, double *out) {
  if (!digits) { *out = 0; return 1; }
  if (e10 < -330 || e10 > 330) return 0;
  unsigned __int128 v;
  int x = scaled(digits, e10, &v), low = 128 - bits;
  // v / 2^127 * 2^x: `bits` bits, and `low` below them
  uint64_t top = (uint64_t)(v >> low);
  unsigned __int128 rest = v & (((unsigned __int128)1 << low) - 1), half = (unsigned __int128)1 << (low - 1);
  unsigned __int128 off = rest > half ? rest - half : half - rest;
  if (off < (unsigned __int128)(cut ? 9 : 1) << 66) return 0;  // near a tie: 2^-62 of the value, or a 19th digit's one
  if (rest > half) top++;
  if (bits == 53 ? x < -1000 || x > 1000 : x < -120 || x > 120) return 0;
  uint64_t b = ((uint64_t)(x + 1023) << 52) + ((top - (1ull << (bits - 1))) << (53 - bits));
  memcpy(out, &b, 8);  // (a top of 2^bits carries into the exponent)
  return 1;
}

// The number at s (past the blanks and the sign: strtod's form, or the scanf family's, whose exponent is e or E
// alone). Its end in *end, s when it is none; 0 when the CRT is to do the call: it is longer than any that is meant
typedef struct { uint64_t digits; int e10, cut; uint32_t more; int nmore; } decimal;  // (more: up to 6 past the 19)
static int decimal_at(const uint8_t *s, const uint8_t **end, decimal *r) {
  const uint8_t *p = s;
  uint64_t v = 0;
  uint32_t more = 0;
  int n = 0, e10 = 0, any = 0, cut = 0, m = 0;
#define PAST (m < 6 ? more = more * 10 + (uint32_t)(*p - '0'), m++ : 0)
  for (; (unsigned)(*p - '0') < 10; p++, any = 1) {
    if (n < 19) { v = v * 10 + (uint64_t)(*p - '0'); if (v) n++; }
    else { e10++; cut |= *p != '0'; PAST; }
  }
  if (*p == '.') {
    p++;
    for (; (unsigned)(*p - '0') < 10; p++, any = 1) {
      if (n < 19) { v = v * 10 + (uint64_t)(*p - '0'); e10--; if (v) n++; }
      else { cut |= *p != '0'; PAST; }
    }
  }
#undef PAST
  *end = s;
  *r = (decimal){0};
  if (!any) return 1;
  *end = p;
  if ((*p | 32) == 'e' || (*p | 32) == 'd') {
    const uint8_t *q = p + 1;
    int neg = *q == '-', x = 0;
    if (*q == '-' || *q == '+') q++;
    if ((unsigned)(*q - '0') < 10) {
      for (; (unsigned)(*q - '0') < 10; q++)
        if (x < 100000) x = x * 10 + (*q - '0');
      e10 += neg ? -x : x;
      *end = q;
    }
  }
  *r = (decimal){v, e10, cut, more, m};
  return p - s <= 2000;
}
static int number_at(const uint8_t *s, const uint8_t **end, int bits, double *out) {
  decimal d;
  return decimal_at(s, end, &d) && to_real(d.digits, d.e10, d.cut, bits, out);
}
static int strtod_at(rc_ctx *c, uint32_t end_at) {
  uint32_t g = A(0);
  if (!g) return 0;
  const uint8_t *s = RC32_H(g), *p = s, *e;
  while (w32_crt_is(*p, CT_SPACE)) p++;
  int neg = *p == '-';
  if (*p == '-' || *p == '+') p++;
  double d;
  if (!number_at(p, &e, 53, &d)) return 0;
  if (e == p) e = s;
  else if (neg) d = -d;
  if (end_at) w32_wr32(end_at, g + (uint32_t)(e - s));
  rc87_push(c, d);
  return 1;
}
CRT_FN(strtod, 'd', w_end) { return strtod_at(c, A(1)); }
CRT_FN(atof, 'd', 0) { return strtod_at(c, 0); }

// --- sscanf, sscanf_s --------------------------------------------------------------------------------
// The conversions d i u x X o f e E g G s c and [, with a star, a width and a size (h l ll I64 L); any other format
// is the CRT's. Its arguments' places are written as they are read; a call given up half way is made again by the CRT,
// which writes the same ones.
typedef struct {
  char conv;       // 'd' (i, u, o and x too), 'f', 's', 'c', '[', ' ' blanks, 'x' a character of the text
  char skip;       // *
  uint8_t base;    // d: 0 for i
  uint8_t bytes;   // the size of what an argument points to: 2, 4 or 8; 1 for characters
  uint8_t ch;      // x
  int width;       // 0: none given
  uint8_t set[32]; // [
} spec;

// The conversion at *f, which goes past it. 0: one for the CRT
static int spec_at(const uint8_t **f, spec *s) {
  const uint8_t *p = *f;
  memset(s, 0, sizeof *s);
  if (w32_crt_is(*p, CT_SPACE)) {
    while (w32_crt_is(*p, CT_SPACE)) p++;
    s->conv = ' ';
  } else if (*p != '%' || p[1] == '%') {
    s->conv = 'x';
    s->ch = *p;
    p += *p == '%' ? 2 : 1;
  } else {
    p++;
    if (*p == '*') s->skip = 1, p++;
    if (*p == '0') return 0;
    for (; (unsigned)(*p - '0') < 10; p++)
      if ((s->width = s->width * 10 + (*p - '0')) > 4000) return 0;
    int h = 0, l = 0;
    if (*p == 'h' && p[1] != 'h') h = 1, p++;
    else if (*p == 'l' && p[1] == 'l') l = 2, p += 2;
    else if (*p == 'l') l = 1, p++;
    else if (*p == 'L') l = 1, p++;
    else if (*p == 'I' && p[1] == '6' && p[2] == '4') l = 2, p += 3;
    s->bytes = h ? 2 : l == 2 ? 8 : 4;
    switch (*p) {
      case 'd': case 'u': s->conv = 'd'; s->base = 10; break;
      case 'i': s->conv = 'd'; break;
      case 'x': case 'X': s->conv = 'd'; s->base = 16; break;
      case 'o': s->conv = 'd'; s->base = 8; break;
      case 'f': case 'e': case 'E': case 'g': case 'G':
        if (h || l == 2) return 0;
        s->conv = 'f';
        s->bytes = l ? 8 : 4;
        break;
      case 's': case 'c': case '[':
        if (h || l) return 0;
        s->conv = (char)*p;
        s->bytes = 1;
        break;
      default: return 0;
    }
    if (*p++ == '[') {
      int not = *p == '^';
      p += not;
      if (*p == ']') s->set[']' >> 3] |= 1 << (']' & 7), p++;
      for (; *p != ']'; p++) {
        if (!*p) return 0;
        if (p[1] == '-' && p[2] && p[2] != ']') {
          if (p[2] < *p) return 0;
          for (int ch = *p; ch <= p[2]; ch++) s->set[ch >> 3] |= (uint8_t)(1 << (ch & 7));
          p += 2;
        } else {
          s->set[*p >> 3] |= (uint8_t)(1 << (*p & 7));
        }
      }
      p++;
      if (not) for (int k = 0; k < 32; k++) s->set[k] = (uint8_t)~s->set[k];
      s->set[0] &= 0xfe;
    }
  }
  *f = p;
  return 1;
}

// (text, format, ...), the two at p and format; sized: a buffer's size after its pointer
static int scan_at(rc_ctx *c, const uint8_t *p, const uint8_t *format, int sized) {
  const uint8_t *f = format;
  uint32_t at = (uint32_t)c->r[4] + 12;  // the arguments' words
  spec s;
  while (*f)
    if (!spec_at(&f, &s)) return 0;
  f = format;
  int count = 0, matched = 0, ended = 0;
  while (*f) {
    spec_at(&f, &s);
    if (s.conv == ' ') {
      while (w32_crt_is(*p, CT_SPACE)) p++;
      continue;
    }
    if (s.conv == 'x') {
      if (*p != s.ch) { ended = !*p; break; }
      p++;
      continue;
    }
    uint32_t to = 0, room = 0xffffffffu;
    if (!s.skip) {
      to = w32_rd32(at);
      at += 4;
      if (!to) return 0;
      if (sized && (s.conv == 's' || s.conv == 'c' || s.conv == '[')) {
        room = w32_rd32(at);
        at += 4;
        if (!room) return 0;
      }
    }
    if (s.conv != 'c' && s.conv != '[')
      while (w32_crt_is(*p, CT_SPACE)) p++;
    if (!*p) { ended = 1; break; }
    int width = s.width ? s.width : 0x7fffffff;
    if (s.conv == 'd') {
      uint64_t v = 0;
      int neg = *p == '-', base = s.base, n = 0;
      if (*p == '-' || *p == '+') {
        p++;
        if (!--width) return 0;
      }
      if (*p == '0' && base != 10 && base != 8 && width < 3) return 0;  // (the CRT may lose a character there)
      if (*p == '0' && base != 10 && base != 8 && (p[1] | 32) == 'x') {
        p += 2, width -= 2, base = 16;
        if (digit(*p) >= 16) return 0;
      } else if (!base) {
        base = *p == '0' ? 8 : 10;
      }
      for (int d; width && (d = digit(*p)) < base; p++, width--, n++) v = v * (uint64_t)base + (uint64_t)d;
      if (!n) { ended = !*p; break; }
      if (neg) v = 0 - v;
      if (to) memcpy(RC32_H(to), &v, s.bytes);
    } else if (s.conv == 'f') {
      int neg = *p == '-';
      if (*p == '-' || *p == '+') p++;
      const uint8_t *e;
      double d;
      if (s.width || !number_at(p, &e, s.bytes == 8 ? 53 : 24, &d)) return 0;
      if (e == p) { if (!*p || *p == '.') return 0; break; }
      if (((*e | 32) == 'e') || memchr(p, 'd', (size_t)(e - p)) || memchr(p, 'D', (size_t)(e - p))) return 0;
      p = e;
      if (neg) d = -d;
      float r = (float)d;
      if (to) memcpy(RC32_H(to), s.bytes == 8 ? (void *)&d : (void *)&r, s.bytes);
    } else {
      uint32_t n = 0, most = s.conv == 'c' && !s.width ? 1 : (uint32_t)width;
      while (n < most && p[n] && (s.conv == 'c' || (s.conv == 's' ? !w32_crt_is(p[n], CT_SPACE)
                                                                 : (s.set[p[n] >> 3] >> (p[n] & 7)) & 1))) n++;
      if (!n) break;
      if (s.conv == 'c' && n < most) return 0;  // the text ends inside it
      if (to) {
        if (n + (s.conv != 'c') > room) return 0;
        memcpy(RC32_H(to), p, n);
        if (s.conv != 'c') *(uint8_t *)RC32_H(to + n) = 0;
      }
      p += n;
    }
    matched++;
    if (!s.skip) count++;
  }
  return w32_crt_i(c, ended && !matched ? 0xffffffffu : (uint32_t)count);
}
static int scan(rc_ctx *c, int sized) { return A(0) && A(1) && scan_at(c, RC32_H(A(0)), RC32_H(A(1)), sized); }
// What it writes: every argument's place, by the format (a buffer: its size, or as much as the text could fill)
static int w_scan_at(rc_ctx *c, w32_crt_area *a, const uint8_t *f, int sized) {
  uint32_t at = (uint32_t)c->r[4] + 12;
  int n = 0;
  spec s;
  while (*f && n < W32_CRT_AREAS && spec_at(&f, &s)) {
    if (s.conv == ' ' || s.conv == 'x' || s.skip) continue;
    a[n].at = w32_rd32(at);
    at += 4;
    a[n].n = s.bytes;
    if (s.bytes == 1) {
      uint32_t most = s.width ? (uint32_t)s.width + 1 : (uint32_t)strlen(w32_crt_s(A(0))) + 1;
      if (sized) {
        uint32_t room = w32_rd32(at);
        at += 4;
        if (most > room) most = room;
      }
      a[n].n = s.conv == 'c' ? (s.width ? (uint32_t)s.width : 1) : most;
    }
    n += a[n].at != 0;
  }
  return n;
}
static int w_scan(rc_ctx *c, w32_crt_area *a, int sized) { return A(0) && A(1) ? w_scan_at(c, a, RC32_H(A(1)), sized) : 0; }
static int w_sscanf(rc_ctx *c, w32_crt_area *a) { return w_scan(c, a, 0); }
static int w_sscanf_s(rc_ctx *c, w32_crt_area *a) { return w_scan(c, a, 1); }
CRT_FN(sscanf, 'i', w_sscanf) { return scan(c, 0); }
CRT_FN(sscanf_s, 'i', w_sscanf_s) { return scan(c, 1); }

// swscanf_s of numbers, in ASCII: as sscanf_s of the same text. Characters, whose places are wide, are the CRT's
static int narrow(uint32_t g, uint8_t *t, int n) {
  const uint16_t *w = w32_crt_w(g);
  for (int k = 0; k < n; k++) {
    if (w[k] > 0x7f) return 0;
    if (!(t[k] = (uint8_t)w[k])) return 1;
  }
  return 0;
}
static int wide(uint32_t text, uint32_t format, uint8_t *t, uint8_t *f, int n) {
  if (!text || !format || !narrow(text, t, n) || !narrow(format, f, n)) return 0;
  spec s;
  for (const uint8_t *p = f; *p;)
    if (!spec_at(&p, &s) || s.bytes == 1) return 0;
  return 1;
}
static int w_swscanf_s(rc_ctx *c, w32_crt_area *a) {
  uint8_t t[512], f[512];
  return wide(A(0), A(1), t, f, 512) ? w_scan_at(c, a, f, 1) : 0;
}
CRT_FN(swscanf_s, 'i', w_swscanf_s) {
  uint8_t t[512], f[512];
  return wide(A(0), A(1), t, f, 512) && scan_at(c, t, f, 1);
}

w32_crt_fn *const w32_crt_num[] = {CRT_ROW(atoi), CRT_ROW(_atoi64), CRT_ROW(strtol), CRT_ROW(strtoul), CRT_ROW(_strtoi64),
                                   CRT_ROW(_strtoui64), CRT_ROW(_itoa_s), CRT_ROW(strtod), CRT_ROW(atof), CRT_ROW(sscanf),
                                   CRT_ROW(sscanf_s), CRT_ROW(swscanf_s), 0};

// --- what these leave to the pair, for our own (win32_crtown.c) -----------------------------------------------------------
static void left_number(rc_ctx *c, const char *name, uint32_t end_at) {
  c->r[2] = 0;
  if (end_at) w32_wr32(end_at, A(0));
  w32_own_back(c, w32_own_refuse(c, name, W32_EINVAL, 0));  // no text, or a base that is none
}
W32_LEFT(strtol) { left_number(c, "strtol", A(1)); }
W32_LEFT(strtoul) { left_number(c, "strtoul", A(1)); }
W32_LEFT(_strtoi64) { left_number(c, "_strtoi64", A(1)); }
W32_LEFT(_strtoui64) { left_number(c, "_strtoui64", A(1)); }
W32_LEFT(atoi) { left_number(c, "atoi", 0); }
W32_LEFT(_atoi64) { left_number(c, "_atoi64", 0); }
W32_LEFT(_itoa_s) {
  uint32_t v = A(0), to = A(1), size = A(2), radix = A(3), n = 0;
  int none = !to || !size || size > 0x7fffffff, neg = radix == 10 && (int32_t)v < 0;
  int e = none || (size > 1u + neg && (radix < 2 || radix > 36)) ? W32_EINVAL : W32_ERANGE;
  if (!none) {  // (what had room of the digits, the last ones first, is behind the 0)
    char *d = w32_crt_s(to);
    if (neg) v = 0 - v, d[n++] = '-';
    if (e == W32_ERANGE && size > 1u + neg)
      for (; v && n < size; v /= radix) d[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % radix];
    *d = 0;
  }
  w32_own_back(c, w32_own_refuse(c, "_itoa_s", e, (uint32_t)e));
}

// d as msvcr100 rounds it to a double or a float, a tie in 80 bits towards zero, a number of fewer bits than a normal one
// has from three quarters on up, and one past either end of the range: *over 1 (an infinity) or -1 (0)
static double real_of(const decimal *d, int bits, int *over) {
  *over = 0;
  if (!d->digits) return 0;
  int least = bits == 53 ? -1022 : -126;
  if (d->e10 > P10) return *over = 1, __builtin_inf();
  if (d->e10 < -P10) return *over = -1, 0;
  unsigned __int128 v;
  int x = scaled(d->digits, d->e10, &v);
  if (d->more && d->e10 - d->nmore >= -P10) {
    unsigned __int128 w, was = v;
    int y = scaled(d->more, d->e10 - d->nmore, &w);
    v += w >> (x - y);  // (59 bits further down, or more)
    if (v < was) v = v >> 1 | (unsigned __int128)1 << 127, x++;
  }
  v += (unsigned __int128)1 << 47;  // 80 bits of them
  if (!(v >> 127)) v = (unsigned __int128)1 << 127, x++;
  v &= ~(unsigned __int128)0 << 48;
  int keep = x < least ? bits - (least - x) : bits;
  if (keep < 0) return *over = -1, 0;
  int more = x < least;  // (rounded to a bit more, which is then cut off)
  uint64_t top = (uint64_t)(v >> (128 - keep - more));
  unsigned __int128 rest = v << (keep + more);
  if (rest > (unsigned __int128)1 << 127) top++;
  top >>= more;
  if (!top) return *over = -1, 0;
  if (x + (int)(!more && top >> keep) > (bits == 53 ? 1023 : 127)) return *over = 1, __builtin_inf();
  return __builtin_ldexp((double)top, x + 1 - keep);  // (exact)
}
#define NO_END 1  // atof, which says nothing of the range either
static void left_real(rc_ctx *c, const char *name, uint32_t end_at) {
  uint32_t g = A(0);
  double r = 0;
  if (end_at > NO_END) w32_wr32(end_at, g);
  if (!g) {
    w32_own_refuse(c, name, W32_EINVAL, 0);
  } else {
    const uint8_t *s = RC32_H(g), *p = s, *e;
    while (w32_crt_is(*p, CT_SPACE)) p++;
    int neg = *p == '-', over;
    if (*p == '-' || *p == '+') p++;
    decimal d;
    decimal_at(p, &e, &d);
    r = real_of(&d, 53, &over);
    if (e == p) e = s;
    else if (neg && (over >= 0 || end_at == NO_END)) r = -r;
    if (over && end_at != NO_END) w32_crt_errno(c, W32_ERANGE);
    if (end_at > NO_END) w32_wr32(end_at, g + (uint32_t)(e - s));
  }
  rc87_push(c, r);
  w32_crt_ret(c);
}
W32_LEFT(strtod) { left_real(c, "strtod", A(1)); }
W32_LEFT(atof) { left_real(c, "atof", NO_END); }

// The scanf family, all of it: (text, format, ...), narrow or wide ones
static inline __attribute__((always_inline)) uint32_t scan_all(rc_ctx *c, const char *name, const int wide, const int sized) {
#define FROM(p, k) (wide ? ((const uint16_t *)(p))[k] : ((const uint8_t *)(p))[k])
#define T(k) FROM(p, k)
#define F(k) FROM(f, k)
#define PASS(q, n) ((q) += (n) << wide)
#define BLANK(ch) ((ch) < 128 && w32_crt_is((int)(ch), CT_SPACE))
#define NEXT (at += 4, w32_rd32(at - 4))
  if (!A(0) || !A(1)) return w32_own_refuse(c, name, W32_EINVAL, 0xffffffffu);
  const uint8_t *p = RC32_H(A(0)), *f = RC32_H(A(1)), *start = p;
  uint32_t at = (uint32_t)c->r[4] + 12, count = 0;
  int matched = 0, end = 0;  // end: the last look at the text was at its end
  while (F(0)) {
    if (BLANK(F(0))) {
      while (BLANK(F(0))) PASS(f, 1);
      while (BLANK(T(0))) PASS(p, 1);
      continue;
    }
    if (F(0) != '%' || F(1) == '%') {
      if (F(0) == '%') PASS(f, 1);
      if (T(0) != F(0)) {
        end = !T(0);
        break;
      }
      PASS(f, 1), PASS(p, 1);
      continue;
    }
    PASS(f, 1);
    int skip = 0, h = 0, l = 0, ll = 0;
    uint32_t width = 0;
    if (F(0) == '*') skip = 1, PASS(f, 1);
    int given = (unsigned)(F(0) - '0') < 10;
    for (; (unsigned)(F(0) - '0') < 10; PASS(f, 1)) width = width * 10 + (F(0) - '0');
    if (!given) width = 0xffffffffu;
    for (;;) {
      if (F(0) == 'h') h++, PASS(f, 1);
      else if (F(0) == 'l' && F(1) == 'l') ll = 1, PASS(f, 2);
      else if (F(0) == 'l' || F(0) == 'w' || F(0) == 'L') l = 1, PASS(f, 1);
      else if (F(0) == 'I' && F(1) == '6' && F(2) == '4') ll = 1, PASS(f, 3);
      else if (F(0) == 'I' && F(1) == '3' && F(2) == '2') PASS(f, 3);
      else if (F(0) == 'I') PASS(f, 1);
      else break;
    }
    unsigned ch = F(0);
    if (ch) PASS(f, 1);
    if (ch == 'n') {
      if (!skip) {
        uint32_t to = NEXT, n = (uint32_t)((p - start) >> wide);
        memcpy(RC32_H(to), &n, h == 1 ? 2 : 4);
      }
      matched++;
      continue;
    }
    unsigned kind = ch == 'C' || ch == 'S' ? ch + 32 : ch;
    if (kind != 'c' && kind != '[')
      while (BLANK(T(0))) PASS(p, 1);
    if ((end = !T(0)) || !width) break;
    if (!ch) {
      if (sized) w32_own_refuse(c, name, W32_EINVAL, 0);
      break;
    }
    if (kind == 'c' || kind == 's' || kind == '[') {
      int to_wide = h ? 0 : l ? 1 : wide ^ (ch == 'C' || ch == 'S');
      uint32_t to = 0, room = 0xffffffffu, n = 0, most = kind == 'c' && !given ? 1 : width;
      uint8_t set[32] = {0};
      const uint8_t *more = 0;  // a wide set: its text
      int not = 0;
      if (kind == '[') {
        if (F(0) == '^') not = 1, PASS(f, 1);
        more = f;
        if (F(0) == ']') PASS(f, 1);
        while (F(0) && F(0) != ']') PASS(f, 1);
        if (!F(0)) break;
        for (const uint8_t *q = more; q < f; PASS(q, 1)) {
          unsigned lo = FROM(q, 0), hi = lo;
          if (q + (2 << wide) < f && FROM(q, 1) == '-') hi = FROM(q, 2), PASS(q, 2);
          if (hi < lo) { unsigned k = lo; lo = hi, hi = k; }
          for (; lo <= hi && lo < 256; lo++) set[lo >> 3] |= (uint8_t)(1 << (lo & 7));
        }
        PASS(f, 1);
      }
      if (!skip) {
        to = NEXT;
        if (sized) room = NEXT;
        if (!room || !to) {
          if (to) memset(RC32_H(to), 0, (size_t)1 << to_wide);
          w32_own_refuse(c, name, room ? W32_EINVAL : 12, 0);
          break;
        }
      }
      const uint8_t *from = p;
      for (; n < most && T(0); n++, PASS(p, 1)) {
        unsigned x = T(0);
        if (kind == 's' && BLANK(x)) break;
        if (kind == '[' && (x < 256 && set[x >> 3] >> (x & 7) & 1) == not) break;
        if (!to) continue;
        if (n + (kind != 'c') >= room) {  // it doesn't fit: nothing of it
          memset(RC32_H(to), 0, (size_t)1 << to_wide);
          w32_crt_errno(c, 12);
          return count;
        }
        if (to_wide) *(uint16_t *)RC32_H(to + 2 * n) = (uint16_t)x;
        else *(uint8_t *)RC32_H(to + n) = (uint8_t)x;
      }
      if (p == from) break;  // (a set that has none of the text)
      if (to && kind != 'c') memset(RC32_H(to + (n << to_wide)), 0, (size_t)1 << to_wide);
    } else if (strchr("eEfgG", (int)ch) && ch < 128) {
      uint8_t t[1100];
      uint32_t n = 0, dot = 0, digits = 0;
      int neg = T(0) == '-', over;
      if (T(0) == '-' || T(0) == '+') PASS(p, 1), width--;
      while (width && ((unsigned)(T(0) - '0') < 10 || (T(0) == '.' && !dot))) {
        if (T(0) == '.') dot = 1;
        else digits++;
        if (n < 1080) t[n++] = (uint8_t)T(0);
        PASS(p, 1), width--;
      }
      if (digits && width && (T(0) | 32) == 'e') {
        t[n++] = 'e';
        PASS(p, 1), width--;
        if (width && (T(0) == '-' || T(0) == '+')) t[n++] = (uint8_t)T(0), PASS(p, 1), width--;
        for (; width && (unsigned)(T(0) - '0') < 10; PASS(p, 1), width--)
          if (n < 1099) t[n++] = (uint8_t)T(0);
      }
      t[n] = 0;
      if (!digits) {
        end = !T(0);
        break;
      }
      const uint8_t *e;
      decimal d;
      decimal_at(t, &e, &d);
      l |= h > 0;
      double r = real_of(&d, l ? 53 : 24, &over);
      if (neg) r = -r;
      float r4 = (float)r;
      if (!skip) memcpy(RC32_H(NEXT), l ? (void *)&r : (void *)&r4, l ? 8 : 4);
    } else {
      uint32_t base = ch == 'd' || ch == 'u' ? 10 : ch == 'i' ? 0 : ch == 'x' || ch == 'X' || ch == 'p' ? 16 : ch == 'o' ? 8 : 99;
      if (base == 99) {  // no conversion: the character itself
        if (T(0) == ch) { PASS(p, 1); continue; }
        if (sized) w32_own_refuse(c, name, W32_EINVAL, 0);
        break;
      }
      int neg = T(0) == '-', n = 0, looked = 0, one = 0;
      if (T(0) == '-' || T(0) == '+') PASS(p, 1), width--;
      if ((base == 16 || !base) && ch != 'p' && width && T(0) == '0') {
        if ((T(1) | 32) == 'x') PASS(p, 2), width -= width > 1 ? 2 : 1, base = 16, looked = 1;  // (whole, wide enough or not)
        else if (!base) base = 8, one = width == 1;
      }
      if (!base) base = 10;
      uint64_t v = 0;
      for (unsigned d; width && T(0) < 128 && (d = (unsigned)digit((int)T(0))) < base; PASS(p, 1), width--, n++) v = v * base + d;
      if (one && T(0)) PASS(p, 1);  // (a 0 that is all the width there is takes what follows it along)
      if (!n) {
        end = (width || looked) && !T(0);
        break;
      }
      if (neg) v = 0 - v;
      if (!skip) memcpy(RC32_H(NEXT), &v, ll && ch != 'p' ? 8 : h == 1 ? 2 : 4);
    }
    matched++;
    if (!skip) count++;
  }
  return end && !matched ? 0xffffffffu : count;
#undef FROM
#undef T
#undef F
#undef PASS
#undef BLANK
#undef NEXT
}
W32_LEFT(sscanf) { w32_own_back(c, scan_all(c, "sscanf", 0, 0)); }
W32_LEFT(sscanf_s) { w32_own_back(c, scan_all(c, "sscanf_s", 0, 1)); }
W32_LEFT(swscanf_s) { w32_own_back(c, scan_all(c, "swscanf_s", 1, 1)); }
const w32_own_row w32_own_num[] = {
    W32_LEFT_ROW(strtol) W32_LEFT_ROW(strtoul) W32_LEFT_ROW(_strtoi64) W32_LEFT_ROW(_strtoui64) W32_LEFT_ROW(atoi)
    W32_LEFT_ROW(_atoi64) W32_LEFT_ROW(_itoa_s) W32_LEFT_ROW(strtod) W32_LEFT_ROW(atof) W32_LEFT_ROW(sscanf)
    W32_LEFT_ROW(sscanf_s) W32_LEFT_ROW(swscanf_s) {0, 0, 0}};
