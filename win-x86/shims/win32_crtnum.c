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
#define P10 330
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

// digits * 10^e10 as msvcr100 rounds it to a double (53 bits) or a float (24: the scanf family makes one of the text
// itself), in *out; or 0 when the CRT is to say. `cut`: digits is not all of them (its 19 first), which leaves the
// value unsure by one in the last
static int to_real(uint64_t digits, int e10, int cut, int bits, double *out) {
  if (!digits) { *out = 0; return 1; }
  if (e10 < -P10 || e10 > P10) return 0;
  static int made;
  if (!__atomic_load_n(&made, __ATOMIC_ACQUIRE)) {
    p10_make();  // (two threads make the same)
    __atomic_store_n(&made, 1, __ATOMIC_RELEASE);
  }
  int z = __builtin_clzll(digits), low = 128 - bits;
  uint64_t d = digits << z;
  unsigned __int128 m = p10[P10 + e10].m;
  // d * m: 192 bits, the top 128 kept
  unsigned __int128 lo = (unsigned __int128)d * (uint64_t)m, v = (unsigned __int128)d * (uint64_t)(m >> 64) + (lo >> 64);
  int e = p10[P10 + e10].e - z + 64;
  if (!(v >> 127)) v <<= 1, e--;
  // v * 2^e, v in [2^127, 2^128): `bits` bits, and `low` below them
  uint64_t top = (uint64_t)(v >> low);
  unsigned __int128 rest = v & (((unsigned __int128)1 << low) - 1), half = (unsigned __int128)1 << (low - 1);
  unsigned __int128 off = rest > half ? rest - half : half - rest;
  if (off < (unsigned __int128)(cut ? 9 : 1) << 66) return 0;  // near a tie: 2^-62 of the value, or a 19th digit's one
  if (rest > half) top++;
  int x = e + 127;  // the value is about 2^x
  if (bits == 53 ? x < -1000 || x > 1000 : x < -120 || x > 120) return 0;
  uint64_t b = ((uint64_t)(x + 1023) << 52) + ((top - (1ull << (bits - 1))) << (53 - bits));
  memcpy(out, &b, 8);  // (a top of 2^bits carries into the exponent)
  return 1;
}

// The number at s (past the blanks and the sign: strtod's form, or the scanf family's, whose exponent is e or E
// alone). Its end in *end, s when it is none; 0 when the CRT is to do the call
static int number_at(const uint8_t *s, const uint8_t **end, int bits, double *out) {
  const uint8_t *p = s;
  uint64_t v = 0;
  int n = 0, e10 = 0, any = 0, cut = 0;
  for (; (unsigned)(*p - '0') < 10; p++, any = 1) {
    if (n < 19) { v = v * 10 + (uint64_t)(*p - '0'); if (v) n++; }
    else { e10++; cut |= *p != '0'; }
  }
  if (*p == '.') {
    p++;
    for (; (unsigned)(*p - '0') < 10; p++, any = 1) {
      if (n < 19) { v = v * 10 + (uint64_t)(*p - '0'); e10--; if (v) n++; }
      else cut |= *p != '0';
    }
  }
  if (p - s > 2000) return 0;
  *end = s;
  *out = 0;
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
  return to_real(v, e10, cut, bits, out);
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
