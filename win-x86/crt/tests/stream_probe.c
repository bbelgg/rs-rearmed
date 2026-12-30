// pair_probe's part for msvcp100's native functions (win-x86/shims/win32_crtstream.c) against the translated exports
// they replace: every one of them by both sides, on streams made up here. The streams' buffer is this file's, as a
// program's is its own: each of its virtual functions says that it was called, with what, and then does one of the
// things that such a function may do: more room, no more, an error, an exception. So the sequence of the calls is
// compared, the answers, the registers, and after every step all memory of the objects and of their buffers.
//
// A round runs twice at the same addresses with the same random numbers, translated and native, and must say the same.
// Where Microsoft's and Wine's pair differ, the native functions do as Microsoft's (seen in what they say, not told
// here). STREAM_SEED=N: that round alone, and what it says.
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc32.h"
#include "win32_shims.h"

int crt_stream_probe(rc_ctx *c, int verbose, int bench);
rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c
int w32_guest_try(rc_ctx *c, void (*fn)(rc_ctx *c, void *arg), void *arg, uint32_t sb);  // win32_crtstream.c

#define C8 "?$char_traits@D@std@@@std@@"
#define SB "?$basic_streambuf@DU" C8
#define IOS "?$basic_ios@DU" C8
#define OS "?$basic_ostream@DU" C8
#define IS "?$basic_istream@DU" C8
#define ISOS "?$basic_iostream@DU" C8
#define A_SB "PAV?$basic_streambuf@DU?$char_traits@D@std@@@1@"
#define SENT 0xfffffff0u

// the functions: their words on the stack (-n: cdecl, the caller drops them), and what of the result counts: v nothing,
// b its low byte, h its low half, i eax, q edx:eax
enum { SB_CTOR, SB_DTOR, LOCK, UNLOCK, SPUTC, PNINC, XSPUTN, SPUTN, UFLOW, XSGETN, SETBUF, IOS_CTOR, IOS_DTOR, CLEAR,
       SETSTATE, OS_CTOR, IOS2_CTOR, IOS2_DTOR, FLUSH, OSFX, PUT_H, PUT_I, PUT_D, PUT, WRITE, READ, SEEKG, SEEKP, TELLG,
       MANIP, GET_H, GET_I, GET_Q, LOCKIT, LOCKIT_END, SETW, CONT, CONT_END, CODECVT, DENORM_H, DENORM_Q, UNCAUGHT,
       XLENGTH, XRANGE, NEW_HANDLER, NF };
static const struct { const char *name; int words; char result; } fns[NF] = {
    {"??0" SB "IAE@XZ", 0, 'i'}, {"??1" SB "UAE@XZ", 0, 'v'}, {"?_Lock@" SB "UAEXXZ", 0, 'v'},
    {"?_Unlock@" SB "UAEXXZ", 0, 'v'}, {"?sputc@" SB "QAEHD@Z", 1, 'i'}, {"?_Pninc@" SB "IAEPADXZ", 0, 'i'},
    {"?xsputn@" SB "MAE_JPBD_J@Z", 3, 'q'}, {"?sputn@" SB "QAE_JPBD_J@Z", 3, 'q'}, {"?uflow@" SB "MAEHXZ", 0, 'i'},
    {"?xsgetn@" SB "MAE_JPAD_J@Z", 3, 'q'}, {"?setbuf@" SB "MAEPAV12@PAD_J@Z", 3, 'i'}, {"??0" IOS "IAE@XZ", 0, 'i'},
    {"??1" IOS "UAE@XZ", 0, 'v'}, {"?clear@" IOS "QAEXH_N@Z", 2, 'v'}, {"?setstate@" IOS "QAEXH_N@Z", 2, 'v'},
    {"??0" OS "QAE@" A_SB "_N@Z", 3, 'i'}, {"??0" ISOS "QAE@" A_SB "@Z", 2, 'i'}, {"??1" ISOS "UAE@XZ", 0, 'v'},
    {"?flush@" OS "QAEAAV12@XZ", 0, 'i'}, {"?_Osfx@" OS "QAEXXZ", 0, 'v'}, {"??6" OS "QAEAAV01@G@Z", 1, 'i'},
    {"??6" OS "QAEAAV01@I@Z", 1, 'i'}, {"??6" OS "QAEAAV01@N@Z", 2, 'i'}, {"?put@" OS "QAEAAV12@D@Z", 1, 'i'},
    {"?write@" OS "QAEAAV12@PBD_J@Z", 3, 'i'}, {"?read@" IS "QAEAAV12@PAD_J@Z", 3, 'i'},
    {"?seekg@" IS "QAEAAV12@_JH@Z", 3, 'i'}, {"?seekp@" OS "QAEAAV12@_JH@Z", 3, 'i'},
    {"?tellg@" IS "QAE?AV?$fpos@H@2@XZ", 1, 'i'},
    {"??5" IS "QAEAAV01@P6AAAV?$basic_ios@DU?$char_traits@D@std@@@1@AAV21@@Z@Z", 1, 'i'},
    {"??5" IS "QAEAAV01@AAG@Z", 1, 'i'}, {"??5" IS "QAEAAV01@AAI@Z", 1, 'i'}, {"??5" IS "QAEAAV01@AA_K@Z", 1, 'i'},
    {"??0_Lockit@std@@QAE@H@Z", 1, 'i'}, {"??1_Lockit@std@@QAE@XZ", 0, 'v'},
    {"?setw@std@@YA?AU?$_Smanip@_J@1@_J@Z", -3, 'i'}, {"??0_Container_base12@std@@QAE@XZ", 0, 'i'},
    {"??1_Container_base12@std@@QAE@XZ", 0, 'v'}, {"?_Init@?$codecvt@DDH@std@@IAEXABV_Locinfo@2@@Z", 1, 'v'},
    {"?denorm_min@?$numeric_limits@F@std@@SAFXZ", 0, 'h'}, {"?denorm_min@?$numeric_limits@_J@std@@SA_JXZ", 0, 'q'},
    {"?uncaught_exception@std@@YA_NXZ", 0, 'b'}, {"?_Xlength_error@std@@YAXPBD@Z", -1, 'v'},
    {"?_Xout_of_range@std@@YAXPBD@Z", -1, 'v'}, {"?set_new_handler@std@@YAP6AXXZP6AXXZ@Z", -1, 'i'}};
static rc_fn sides[2][NF];  // 0 translated, 1 native
static __thread int side;
static long fails, checks;
static uint32_t base;

static uint32_t seed;
static uint32_t rnd(void) { return seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5, seed; }

// --- what a round says ---
static char *said[2];
static size_t nsaid;
enum { MOST = 1 << 20 };
#define said_by_buffer(...) (strict ? say(__VA_ARGS__) : (void)0)
static void say(const char *f, ...) {
  va_list ap;
  va_start(ap, f);
  nsaid += (size_t)vsnprintf(said[side] + nsaid, MOST - nsaid, f, ap);
  va_end(ap);
  if (nsaid >= MOST) abort();
}

// --- a round's memory ---
enum { S1 = 0, S2 = 0x100, B1 = 0x200, B2 = 0x280, OUT = 0x300, TEXT = 0x400, AREA1 = 0x800, AREA2 = 0xa00,
       ALL = 0xc00 };
enum { IO1 = 0x18, IO2 = S2 + 8 };
static uint32_t at;  // a guest block of ALL bytes
static int wild;     // how much the buffers misbehave
static int strict;   // the pair is Microsoft's, or does as it does: the calls of the virtual functions count too
#define ld w32_rd32
#define st w32_wr32
static int owned(uint32_t k) {  // a pointer to a block of the heap, which is another each time
  return k == B1 + 4 || k == B1 + 0x38 || k == B2 + 4 || k == B2 + 0x38 || k == IO1 + 0x30 || k == IO2 + 0x30;
}
static uint32_t was[ALL / 4];
static void fresh(void) {
  memset(RC32_H(at), 0xcc, ALL);
  for (uint32_t k = 0; k < 0x200; k++) *(uint8_t *)RC32_H(at + TEXT + k) = (uint8_t)(k * 7 + 32);
  memcpy(was, RC32_H(at), ALL);
}
static void memory(void) {
  for (uint32_t k = 0; k < ALL; k += 4) {
    uint32_t v = ld(at + k);
    if (owned(k)) v = v && v != 0xcccccccc ? 1 : v;
    if (v != was[k / 4]) say(" [%x]=%x", k, v), was[k / 4] = v;
    checks++;
  }
}

// --- calls ---
static uint32_t enter(rc_ctx *c, int f, uint32_t self, const uint32_t *a, uint32_t *hi) {
  int n = fns[f].words < 0 ? -fns[f].words : fns[f].words;
  uint32_t esp = (uint32_t)c->r[4], sp = esp - 4 * (uint32_t)n - 4;
  memcpy(RC32_H(sp + 4), a, 4 * (size_t)n);
  st(sp, SENT);
  c->r[4] = sp;
  c->r[1] = self;
  static const uint32_t mark[4] = {0x11111111, 0x22222222, 0x33333333, 0x44444444};
  static const int reg[4] = {3, 5, 6, 7};
  uint64_t keep[4];
  for (int k = 0; k < 4; k++) keep[k] = c->r[reg[k]], c->r[reg[k]] = mark[k];
  uint32_t top = c->fpu.top;
  sides[side][f](c);
  for (int k = 0; k < 4; k++) {
    if ((uint32_t)c->r[reg[k]] != mark[k]) say(" register %d is another", reg[k]);
    c->r[reg[k]] = keep[k];
  }
  if (c->ret_to != SENT || (uint32_t)c->r[4] != sp + 4 + (fns[f].words > 0 ? 4 * (uint32_t)n : 0)) say(" not returned");
  if (c->fpu.top != top) say(" st");
  c->r[4] = esp;
  if (hi) *hi = (uint32_t)c->r[2];
  return (uint32_t)c->r[0];
}
typedef struct { int f; uint32_t self, a[3], lo, hi; } request;
static void go(rc_ctx *c, void *arg) {
  request *q = arg;
  q->lo = enter(c, q->f, q->self, q->a, &q->hi);
}
static uint32_t step(rc_ctx *c, int f, uint32_t self, uint32_t a0, uint32_t a1, uint32_t a2) {
  request q = {f, self, {a0, a1, a2}, 0, 0};
  uint32_t esp = (uint32_t)c->r[4], seh = ld(c->fs);
  const char *n = fns[f].name;
  uint32_t no = rc32_call(c, rc32_image_export(rc32_image_base("msvcr100.dll"), "_errno"), 0, 0, 0, 0, 0);
  st(no, 0);
  say("\n%.*s %x(%x, %x, %x):", (int)strcspn(n + 1, "@") + 1, n, self - at, a0, a1, a2);
  uint32_t counts = fns[f].result == 'b' ? 0xff : fns[f].result == 'h' ? 0xffff : ~0u;
  if (w32_guest_try(c, go, &q, 0)) say(" threw");
  else if (fns[f].result == 'q') say(" = %x %x", q.hi, q.lo);
  else if (fns[f].result != 'v') say(" = %x", q.lo & counts);
  if ((uint32_t)c->r[4] != esp || ld(c->fs) != seh) say(" stack");
  if (ld(no) && strict) say(" errno %u", ld(no));
  memory();
  return q.lo;
}

// --- the buffer's virtual functions ---
static void throws(rc_ctx *c) {
  uint32_t a = w32_gstr("what a buffer throws");
  said_by_buffer(" throws");
  rc32_call(c, rc32_image_export(base, "?_Xout_of_range@std@@YAXPBD@Z"), &a, 1, 0, 0, 0);
}
static int mood(void) { return wild ? (int)(rnd() % (unsigned)wild) : 9; }  // 0 throws, 1 fails
static uint32_t area(uint32_t o) { return at + (o == at + B1 ? AREA1 : AREA2); }
static uint64_t v_lock(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" lock");
  return enter(c, LOCK, o, a, 0);
}
static uint64_t v_unlock(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" unlock");
  return enter(c, UNLOCK, o, a, 0);
}
static uint64_t v_overflow(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" overflow(%x)", a[0]);
  int m = mood();
  if (m == 0) throws(c);
  if (m == 1) return 0xffffffffu;
  if (m == 2) return a[0];  // swallowed
  uint32_t left = area(o) + 0x200 - ld(o + 0x1c), n = rnd() % 9 + 1;
  if (!ld(o + 0x1c)) st(o + 0xc, area(o)), st(o + 0x1c, area(o)), left = 0x200;
  if (left <= n) return 0xffffffffu;
  st(o + 0x2c, n);
  *(uint8_t *)RC32_H(enter(c, PNINC, o, a, 0)) = (uint8_t)a[0];
  return a[0] & 0xff;
}
static uint64_t v_underflow(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" underflow");
  if (ld(o + 0x18) && (int)ld(o + 0x28) > 0) return *(uint8_t *)RC32_H(ld(o + 0x18));
  int m = mood();
  if (m == 0) throws(c);
  if (m == 1 || (wild ? rnd() % 3 == 0 : 1)) return 0xffffffffu;
  static const char *const more[] = {"12 ", " ", "0x", "-7", "99999", "\t\n4", "abc", "8 9 10 11 12 13"};
  const char *t = more[rnd() % 8];
  strcpy(RC32_H(area(o) + 0x180), t);
  st(o + 8, area(o) + 0x180), st(o + 0x18, area(o) + 0x180), st(o + 0x28, (uint32_t)strlen(t));
  return (uint8_t)*t;
}
static uint64_t v_uflow(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" uflow");
  return enter(c, UFLOW, o, a, 0);
}
static uint64_t v_xsgetn(rc_ctx *c, uint32_t o, const uint32_t *a) {
  uint32_t hi, lo = (said_by_buffer(" xsgetn(%x, %x, %x)", a[0], a[1], a[2]), enter(c, XSGETN, o, a, &hi));
  return (uint64_t)hi << 32 | lo;
}
static uint64_t v_xsputn(rc_ctx *c, uint32_t o, const uint32_t *a) {
  uint32_t hi, lo = (said_by_buffer(" xsputn(%x, %x, %x)", a[0], a[1], a[2]), enter(c, XSPUTN, o, a, &hi));
  return (uint64_t)hi << 32 | lo;
}
static uint64_t v_seekoff(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" seekoff(%x %x, %d, %x)", a[2], a[1], (int)a[3], a[4]);
  int m = mood();
  if (m == 0) throws(c);
  memset(RC32_H(a[0]), 0, 24);
  w32_wr64(a[0], m == 1 ? ~0ull : rnd() % 3000), w32_wr64(a[0] + 8, m == 1 ? 0 : rnd() % 2);
  return a[0];
}
static uint64_t v_setbuf(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" setbuf");
  return enter(c, SETBUF, o, a, 0);
}
static uint64_t v_sync(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" sync");
  int m = mood();
  if (m == 0) throws(c);
  return m == 1 ? 0xffffffffu : 0;
}
static uint64_t v_other(rc_ctx *c, uint32_t o, const uint32_t *a) {
  said_by_buffer(" another virtual");
  return 0;
}
static const w32_slot slots[15] = {
    {"dtor", 1, 0, v_other}, {"_Lock", 0, 0, v_lock}, {"_Unlock", 0, 0, v_unlock}, {"overflow", 1, 0, v_overflow},
    {"pbackfail", 1, 0, v_other}, {"showmanyc", 0, 0, v_other}, {"underflow", 0, 0, v_underflow},
    {"uflow", 0, 0, v_uflow}, {"xsgetn", 3, 0, v_xsgetn}, {"xsputn", 3, 0, v_xsputn},
    {"seekoff", 5, 0, v_seekoff}, {"seekpos", 8, 0, v_other},
    {"setbuf", 3, 0, v_setbuf}, {"sync", 0, 0, v_sync}, {"imbue", 1, 0, v_other}};
static uint64_t in_hex(rc_ctx *c, uint32_t self, const uint32_t *a) {
  st(a[0] + 0x14, (ld(a[0] + 0x14) & ~0xe00u) | 0x800);
  return a[0];
}

// --- a round ---
static uint32_t vtable, plain, manip;  // plain: with the pair's own _Lock, _Unlock, uflow, xsgetn, xsputn and setbuf
static uint32_t some_flags(void) {
  static const uint32_t fl[] = {
      0x201, 0x201, 0x200, 0x241, 0x301, 0x281, 0x801, 0x80d, 0x401, 0x409, 0x909, 0x509, 0x2201, 0x1201, 0x1205,
      0x221, 0x211, 0x2321, 0x203, 0x2205, 0x1, 0x0, 0x3201, 0xa01, 0xe09, 0x2211, 0x1231, 0x205};
  if (rnd() % 8) return fl[rnd() % 28];
  uint32_t f = rnd() & 0x3fff;
  return strict ? f : (f & ~0x1c0u) | 0x40u << f % 3;  // (two of left, right and internal at once: another idea too)
}
static uint64_t some_double(void) {
  uint32_t x = rnd(), y = rnd() % 14;
  double d = y == 0 ? x % 1000 : y == 1 ? x * 1e-12 : y == 2 ? x * 1e30 : y == 3 ? -(double)x / 7
             : y == 4 ? 0.1 * (x % 100)
             : y == 5 ? 0 : y == 6 ? 1e-300 * x : y == 7 ? (double)(int)x / 65536 : y == 8 ? x % 2000001 + 0.5
             : y == 9 ? (x % 200000) / 100000.0 + 5e-7 : y == 10 ? -0.0
             : y == 11 ? (x % 2 ? 1e35 : 1e29) * (x % 97) : x / 16.0;
  uint64_t v;
  memcpy(&v, &d, 8);
  if (y == 12) {
    static const uint64_t odd[] = {0x7ff0000000000000, 0xfff0000000000000, 0x7ff8000000000000,
                                   0xfff8000000000000, 1,                  0x7fefffffffffffff};
    v = odd[x % 6];
  }
  return y == 13 ? (uint64_t)rnd() << 32 | x : v;
}
static void some_input(uint32_t o, int which) {  // a text to read, in the get area
  static const char *const t[] = {
      "12 34 56", "  7,8", "abc", "65536 1", "65535 1", "4294967296 5", "4294967295 5", "18446744073709551615",
      "18446744073709551616", "0x1f 0X2G", "-1 -5 -9", "", "+3 077 08", "99999999999999999999999 1", "1,234,567 8",
      "12abc", "0x", "0xg", "-", "+ 5", "--5", "00000000000000000000000000000000000000000000000012 1", "-65535 1",
      "-65536 2", "-4294967295", "-4294967296", "0", "00x5", "0X", "  \t\r\n\v\f 9", "0777777 7", "1e5", "1.5",
      "7fffffff", "-0x10", "000", "-0", "FFFFfffg", "3777777777777777777777 1",
      "11111111111111111111111111111111111111111111111111111111111111111111111", "5\xa0" "6", "\xa0" "6", "2 "};
  const char *s = t[which % (int)(sizeof t / sizeof t[0])];
  uint32_t n = (uint32_t)strlen(s), a = area(o) + 0x100;
  strcpy(RC32_H(a), s);
  st(o + 8, a), st(o + 0x18, a), st(o + 0x28, n);
}
static uint32_t users(void) { return ld(ld(ld(at + B1 + 0x38)) + 4); }  // of the locale that new streams share
static void round_of(rc_ctx *c, uint32_t n) {
  uint32_t b = at + B1, s = at + S1, io = at + IO1, s2 = at + S2, b2 = at + B2;
  seed = n * 2654435761u + 12345;
  for (int k = 0; k < 5; k++) rnd();
  nsaid = 0;
  wild = n % 3 == 0 || !strict ? 0 : n % 3 == 1 ? 40 : 6;
  fresh();
  step(c, SB_CTOR, b, 0, 0, 0), step(c, SB_CTOR, b2, 0, 0, 0);
  uint32_t table = rnd() % 3 ? vtable : plain;
  if (rnd() % 4 || !strict) st(b, table), st(b2, table);
  uint32_t before = users();
  int none = rnd() % 16 == 0 && strict;
  step(c, IOS2_CTOR, s, none ? 0 : b, 1, 0);
  step(c, OS_CTOR, s2, b2, 0, 1);
  int bare = ld(b) != table;
  if (!bare) some_input(b, (int)rnd() % 64 & 63);
  for (int k = (int)(rnd() % 24); k >= 0; k--) {
    uint32_t x = rnd(), y = rnd(), os = x % 5 ? s + 0x10 : s2, to = at + OUT, fp = at + OUT + 32;
    int what = (int)(rnd() % 36);
    // (at the end of the text a seek is another thing for Wine's: its clears that state first)
    if (!strict && what >= 12 && what <= 14) st(io + 0xc, 0), st(at + IO2 + 0xc, 0);
    switch (what) {
      case 0: step(c, PUT_H, os, y >> x % 32, 0, 0); break;
      case 1: case 2: step(c, PUT_I, os, y >> x % 32, 0, 0); break;
      case 3: case 4: case 5: {
        uint64_t d = some_double();
        step(c, PUT_D, os, (uint32_t)d, (uint32_t)(d >> 32), 0);
        break;
      }
      case 6:
        st(io + 0x14, some_flags()), st(at + IO2 + 0x14, some_flags());
        if (y % 2) w32_wr64(io + 0x20, x % 20);
        step(c, x % 3 ? PUT_I : PUT_H, s + 0x10, y >> x % 32, 0, 0);
        break;
      case 7: w32_wr64(io + 0x20, x % 9 ? x % 30 : -(uint64_t)(x % 5)); break;
      case 8: {
        uint64_t d = some_double();
        w32_wr64(io + 0x18, x % 9 ? x % 18 : x % 5 ? 0 : x % 50);
        step(c, PUT_D, s + 0x10, (uint32_t)d, (uint32_t)(d >> 32), 0);
        break;
      }
      case 9: *(uint8_t *)RC32_H(io + 0x40) = (uint8_t)"* 0"[x % 3]; break;
      case 10: step(c, WRITE, os, at + TEXT, x % 40, 0); break;
      case 11: step(c, PUT, os, x, 0, 0); break;
      case 12: step(c, READ, s, to + 64, x % 30, 0); break;
      case 13: step(c, SEEKG, s, x % 300 - 100, x % 300 < 100 ? ~0u : 0, y % 3); break;
      case 14: step(c, SEEKP, os, x % 300 - 100, x % 300 < 100 ? ~0u : 0, y % 3); break;
      case 15: step(c, TELLG, s, fp, 0, 0); break;
      case 16: case 17: step(c, CLEAR, io, x % 4 ? 0 : x % 40, x >> 8 & 1, 0); break;
      case 18: step(c, SETSTATE, io, x % 6 ? 0 : 1u << y % 5, x >> 8 & 1, 0); break;
      case 19: step(c, FLUSH, os, 0, 0, 0); break;
      case 20: step(c, OSFX, os, 0, 0, 0); break;
      case 21: st(io + 0x3c, x % 3 ? s2 : 0); break;
      case 22: if (!bare) some_input(b, (int)(x % 64)); break;
      case 23: case 24: step(c, GET_H, s, to, 0, 0); break;
      case 25: case 26: step(c, GET_I, s, to, 0, 0); break;
      case 27: case 28: step(c, GET_Q, s, to, 0, 0); break;
      case 29: step(c, MANIP, s, manip, 0, 0); break;
      case 30: step(c, SPUTC, b, x, 0, 0); break;
      case 31: step(c, SPUTN, b, at + TEXT + 9, x % 50, 0); break;
      case 32: step(c, UFLOW, b, 0, 0, 0); break;
      case 33: step(c, XSGETN, b, to + 64, x % 40, 0); break;
      case 34: step(c, SETBUF, b, to, x, 0), step(c, UNCAUGHT, 0, 0, 0, 0); break;
      case 35: st(io + 0x10, x % 3 ? 0 : x >> 8 & 7), st(at + IO2 + 0x10, x % 7 ? 0 : 4); break;
    }
    if (ld(io + 0xc) && x % 2) step(c, CLEAR, io, 0, 0, 0);
  }
  step(c, IOS2_DTOR, io, 0, 0, 0), step(c, IOS_DTOR, io, 0, 0, 0), step(c, IOS_DTOR, at + IO2, 0, 0, 0);
  say("\nusers %d", (int)(users() - before));
  step(c, SB_DTOR, b, 0, 0, 0), step(c, SB_DTOR, b2, 0, 0, 0);
}
// The constructors and the destructor as a program's class calls them that has these for bases: its tables say where
// the ios is, further on than in an object of msvcp100's own, and what lies between is the program's
static void as_bases(rc_ctx *c) {
  static const uint32_t tables[] = {0, 0x70, 0, 0x60, 0, 0x50};
  uint32_t t = at + OUT + 128, s = at + S1, b = at + B2;
  memcpy(RC32_H(t), tables, sizeof tables);
  step(c, SB_CTOR, b, 0, 0, 0);
  st(b + 0xc, at + AREA2), st(b + 0x1c, at + AREA2), st(b + 0x2c, 9);
  st(s, t), st(s + 0x10, t + 8);
  step(c, IOS2_CTOR, s, b, 0, 0);
  step(c, PUT_I, s + 0x10, 5, 0, 0);
  step(c, IOS2_DTOR, s + 0x18, 0, 0, 0), step(c, IOS_DTOR, s + 0x70, 0, 0, 0);
  st(s, t + 16);
  step(c, OS_CTOR, s, b, 0, 0);
  step(c, FLUSH, s, 0, 0, 0);
  step(c, IOS_DTOR, s + 0x50, 0, 0, 0);
  step(c, SB_DTOR, b, 0, 0, 0);
}
// The pair's own cerr: a stream over a file, whose buffer has its next characters in the FILE; it writes out each time,
// and cout is tied to it
static void own_stream(rc_ctx *c) {
  uint32_t o = rc32_image_export(base, "?cerr@std@@3V?$basic_ostream@DU?$char_traits@D@std@@@1@A"), io, sb;
  if (!o) return;
  io = o + ld(ld(o) + 4), sb = ld(io + 0x38);
  strcpy(RC32_H(at + TEXT), "(cerr)\n");
  for (int k = 0; k < 6; k++) {
    if (k == 1) w32_wr64(io + 0x20, 6);
    step(c, k < 2 ? PUT_I : k == 2 ? PUT_D : k == 3 ? PUT : k == 4 ? WRITE : FLUSH, o, k < 2 ? 1234 : k == 3 ? ' ' :
         k == 4 ? at + TEXT : 0, k == 4 ? 7 : k == 2 ? 0x40040000 : 0, 0);
    for (uint32_t j = 0; j < 0x44; j += 4) say(" %x", ld(io + j));
    for (uint32_t j = 0; j < 0x3c; j += 4) say(" %x", ld(sb + j));
  }
}
static void small(rc_ctx *c) {  // the others, once a side
  nsaid = 0;
  fresh();
  for (uint32_t id = 0; id < 4; id++) {
    step(c, LOCKIT, at, id, 0, 0), step(c, LOCKIT, at + 4, id, 0, 0);
    step(c, LOCKIT_END, at + 4, 0, 0, 0), step(c, LOCKIT_END, at, 0, 0, 0);
  }
  step(c, SETW, 0, at + 16, 77, 5);
  step(c, CONT, at + 64, 0, 0, 0), step(c, CONT_END, at + 64, 0, 0, 0);
  step(c, IOS_CTOR, at + 128, 0, 0, 0);
  step(c, CODECVT, at + 192, at + 256, 0, 0), step(c, DENORM_H, 0, 0, 0, 0), step(c, DENORM_Q, 0, 0, 0, 0);
  step(c, UNCAUGHT, 0, 0, 0, 0);
  as_bases(c), own_stream(c);
  step(c, XLENGTH, 0, at + TEXT, 0, 0), step(c, XRANGE, 0, at + TEXT, 0, 0);
  step(c, NEW_HANDLER, 0, manip, 0, 0), step(c, NEW_HANDLER, 0, manip + 4, 0, 0), step(c, NEW_HANDLER, 0, 0, 0, 0);
  step(c, NEW_HANDLER, 0, 0, 0, 0);
}

// Whether the pair notices that a buffer is full: Microsoft's sets badbit, and has a way through each failure that
// Wine's hasn't. With Wine's the buffers behave
static int notices(rc_ctx *c) {
  nsaid = 0;
  step(c, SB_CTOR, at + B1, 0, 0, 0), step(c, IOS2_CTOR, at, at + B1, 1, 0), step(c, PUT_I, at + 0x10, 5, 0, 0);
  int r = ld(at + IO1 + 0xc) == 4;
  step(c, IOS2_DTOR, at + IO1, 0, 0, 0), step(c, IOS_DTOR, at + IO1, 0, 0, 0), step(c, SB_DTOR, at + B1, 0, 0, 0);
  return r;
}
static uint32_t quick(rc_ctx *c, int f, uint32_t self, uint32_t a0, uint32_t a1, uint32_t a2) {
  uint32_t a[3] = {a0, a1, a2}, hi;
  return enter(c, f, self, a, &hi);
}

// _Lockit's four locks and a buffer's own, taken by either side on several threads: each keeps the others out
enum { THREADS = 4, TURNS = 20000 };
static uint32_t inside[5];
static void *takes_turns(void *arg) {
  rc_ctx *c = rc32_thread_ctx();
  uint32_t x = 777 + (uint32_t)(uintptr_t)arg, o = w32_heap_alloc(16), none = 0, id;
  for (int k = 0; k < TURNS; k++) {
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    int by = side = x >> 8 & 1;
    id = (x >> 10) % 5;
    enter(c, id < 4 ? LOCKIT : LOCK, id < 4 ? o : at + B1, id < 4 ? &id : &none, 0);
    volatile uint32_t *n = &inside[id];
    *n = *n + 1;
    side = !by;  // (and given back by the other)
    enter(c, id < 4 ? LOCKIT_END : UNLOCK, id < 4 ? o : at + B1, &none, 0);
  }
  rc32_thread_end();
  return 0;
}
static void locks(rc_ctx *c) {
  pthread_t t[THREADS];
  uint32_t sum = 0;
  side = 0;
  memset(inside, 0, sizeof inside);
  quick(c, SB_CTOR, at + B1, 0, 0, 0);
  for (uintptr_t k = 0; k < THREADS; k++) pthread_create(&t[k], 0, takes_turns, (void *)k);
  for (int k = 0; k < THREADS; k++) pthread_join(t[k], 0);
  quick(c, SB_DTOR, at + B1, 0, 0, 0);
  for (int k = 0; k < 5; k++) sum += inside[k];
  if (sum == THREADS * TURNS) return;
  fails++;
  fprintf(stderr, "FAIL streams: %u turns of %d under a lock\n", sum, THREADS * TURNS);
}
// set_new_handler on two threads at once, over and over: what msvcr100 is left with is what the last one set
static int turn, turned;
static void *sets(void *arg) {
  rc_ctx *c = rc32_thread_ctx();
  uint32_t h = (uintptr_t)arg & 1 ? manip : 0;
  side = (uintptr_t)arg >> 1;
  for (int k = 1; k <= TURNS; k++) {
    while (__atomic_load_n(&turn, __ATOMIC_ACQUIRE) < k) sched_yield();
    enter(c, NEW_HANDLER, 0, &h, 0);
    __atomic_add_fetch(&turned, 1, __ATOMIC_ACQ_REL);
  }
  rc32_thread_end();
  return 0;
}
static void new_handlers(rc_ctx *c, int by) {
  pthread_t t[2];
  uint32_t asks = rc32_image_export(rc32_image_base("msvcr100.dll"), "?_query_new_handler@@YAP6AHI@ZXZ"), bad = 0;
  if (!asks) return;
  turn = turned = 0;
  for (uintptr_t k = 0; k < 2; k++) pthread_create(&t[k], 0, sets, (void *)(k + 2 * (uintptr_t)by));
  side = by;
  for (int k = 1; k <= TURNS; k++) {
    __atomic_store_n(&turn, k, __ATOMIC_RELEASE);
    while (__atomic_load_n(&turned, __ATOMIC_ACQUIRE) < 2 * k) sched_yield();
    uint32_t set = rc32_call(c, asks, 0, 0, 0, 0, 0);
    bad += !set != !quick(c, NEW_HANDLER, 0, 0, 0, 0);
  }
  for (int k = 0; k < 2; k++) pthread_join(t[k], 0);
  if (!bad) return;
  fails++;
  fprintf(stderr, "FAIL streams: set_new_handler (%s): %u times of %d the two runtimes had another handler\n",
          by ? "native" : "the pair's", bad, TURNS);
}
static void differ(uint32_t n) {
  if (!strcmp(said[0], said[1])) return;
  if (fails++ >= 12) return;
  const char *a = said[0], *b = said[1], *la = a, *lb = b;
  while (*a == *b) {
    if (*a == '\n') la = a, lb = b;
    a++, b++;
  }
  fprintf(stderr, "FAIL streams, round %u:\n  the pair's%.*s\n  native   %.*s\n", n, (int)strcspn(la + 1, "\n") + 1, la,
          (int)strcspn(lb + 1, "\n") + 1, lb);
}

static double now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
// ns a call, by both sides, on a buffer with room (whose virtual functions are the ones the pair has, or ours, on
// either side)
static void timed(rc_ctx *c) {
  static const char *const what[] = {
      "a stream made and taken apart", "<< unsigned", "<< double", "write", ">> unsigned", "sputc"};
  uint32_t io = at + IO1, b = at + B1, big = w32_heap_alloc(1 << 16);
  double d = 1234.5678, ns[2];
  uint32_t w[2];
  memcpy(w, &d, 8);
  strcpy(RC32_H(at + TEXT), "1234567 ");
  for (int k = 0; k < 6; k++) {
    for (side = 0; side < 2; side++) {
      enum { N = 100000 };
      quick(c, SB_CTOR, b, 0, 0, 0), quick(c, IOS2_CTOR, at, b, 1, 0);
      double t0 = now_ns();
      for (int j = 0; j < N; j++) {
        st(b + 0xc, big), st(b + 0x1c, big), st(b + 0x2c, 1 << 16);
        st(b + 8, at + TEXT), st(b + 0x18, at + TEXT), st(b + 0x28, 8);
        if (k == 0) quick(c, SB_CTOR, at + B2, 0, 0, 0), quick(c, OS_CTOR, at + S2, at + B2, 0, 1),
                    quick(c, IOS_DTOR, at + IO2, 0, 0, 0), quick(c, SB_DTOR, at + B2, 0, 0, 0);
        else if (k == 1) quick(c, PUT_I, at + 0x10, 1234567, 0, 0);
        else if (k == 2) quick(c, PUT_D, at + 0x10, w[0], w[1], 0);
        else if (k == 3) quick(c, WRITE, at + 0x10, at + TEXT, 16, 0);
        else if (k == 4) quick(c, GET_I, at, at + OUT, 0, 0);
        else quick(c, SPUTC, b, 'x', 0, 0);
      }
      ns[side] = (now_ns() - t0) / N;
      quick(c, IOS2_DTOR, io, 0, 0, 0), quick(c, IOS_DTOR, io, 0, 0, 0), quick(c, SB_DTOR, b, 0, 0, 0);
    }
    fprintf(stderr, "bench streams: %s: %.0f ns translated, %.0f native\n", what[k], ns[0], ns[1]);
  }
  w32_heap_free(big);
}

int crt_stream_probe(rc_ctx *c, int verbose, int bench) {
  base = rc32_image_base("msvcp100.dll");
  for (int k = 0; k < NF; k++) {
    sides[0][k] = rc32_image_translated("msvcp100.dll", fns[k].name);
    sides[1][k] = rc32_lookup(rc32_image_export(base, fns[k].name));
    if (!sides[0][k] || !sides[1][k] || sides[0][k] == sides[1][k]) {
      fprintf(stderr, "FAIL streams: %s is not overridden (LP_NATIVE_STREAMS)\n", fns[k].name);
      return 1;
    }
  }
  at = w32_heap_alloc(ALL);
  said[0] = malloc(MOST), said[1] = malloc(MOST);
  vtable = w32_vtable(slots, 15, W32_THISCALL, 0);
  plain = w32_heap_alloc(60);
  memcpy(RC32_H(plain), RC32_H(vtable), 60);
  static const int pairs[][2] = {{1, LOCK}, {2, UNLOCK}, {7, UFLOW}, {8, XSGETN}, {9, XSPUTN}, {12, SETBUF}};
  for (int k = 0; k < 6; k++) st(plain + 4 * (uint32_t)pairs[k][0], rc32_image_export(base, fns[pairs[k][1]].name));
  manip = w32_hostfn_new("a manipulator", W32_CDECL, 1, in_hex, 0);
  const char *one = getenv("STREAM_SEED"), *many = getenv("STREAM_ROUNDS");
  if (one && !*one) one = 0;
  if (many && !*many) many = 0;
  uint32_t from = one ? (uint32_t)atoi(one) : 0, to = one ? from + 1 : many ? (uint32_t)atoi(many) : 6000;
  double t0 = now_ns();
  side = 0;
  strict = notices(c);
  for (side = 0; side < 2; side++) small(c);
  differ(0xffffffffu);
  for (uint32_t n = from; n < to; n++) {
    for (side = 0; side < 2; side++) round_of(c, n);
    differ(n);
    if (one) printf("%s\n----\n%s\n", said[0], said[1]);
  }
  locks(c);
  new_handlers(c, 0), new_handlers(c, 1);
  if (bench) timed(c);
  if (verbose || fails)
    fprintf(stderr, "streams: %d functions by both sides, %u rounds (%s), %ld words compared in %.0f ms: "
            "%ld rounds differ\n", NF, to - from,
            strict ? "with every failure" : "no failures: Wine's has its own way with them", checks / 2,
            (now_ns() - t0) / 1e6, fails);
  return fails != 0;
}
