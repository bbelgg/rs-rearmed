// The native msvcr100 functions (win32_crt*.c): what they share. How a call reaches one, and how the translated export
// is checked beside it: win32_crt.c; the design: docs/windows/DESIGN.md, "Libraries".
#ifndef WIN32_CRT_H
#define WIN32_CRT_H

#include <stdint.h>
#include <string.h>

#include "rc32.h"
#include "win32_shims.h"

// Guest memory a call writes: what a check saves, restores and compares
typedef struct { uint32_t at, n; } w32_crt_area;
#define W32_CRT_AREAS 16

typedef struct w32_crt_fn {
  const char *name;  // the export
  // The call as the export is entered: the return address at the guest's esp, the arguments above it. 1: done, the
  // result in the guest's registers (the return address still there). 0: a call the CRT is to make; nothing is changed.
  int (*native)(rc_ctx *c);
  // What it writes, by its arguments (into a[], the number of them), or 0 for nothing
  int (*writes)(rc_ctx *c, w32_crt_area *a);
  // The result: 'i' eax, 'q' edx:eax, 'd' st(0), 'v' none, 't' a pointer to 36 bytes of the CRT's own (a struct tm),
  // 'o' an order in eax: a check compares its sign, as Wine's msvcr100 answers a difference where Microsoft's answers 1
  char result;
  rc_fn entry;    // what the export runs
  rc_fn crt;      // the translated export, once looked up
  long calls, passed, differ;  // by a check (LP_NATIVE_CRT=check): calls compared, left to the CRT, that differed
} w32_crt_fn;

void w32_crt_watch(const rc32_module *msvcr100);  // before any of the rest: the translated CRT, and its locale watched
int w32_crt_on(void);                             // LP_NATIVE_CRT: 0 off, 1 on, 2 a check
int w32_crt_c_locale(void);                       // 1 while no locale but "C" was set
void w32_crt_locale_call(rc_ctx *c);              // a call of setlocale that the CRT is to make: watched

// 0: a call goes to the native function. Else each one goes through w32_crt_slow: a locale other than "C" (all go to
// the CRT from then on) or a check.
extern int w32_crt_special;
void w32_crt_slow(rc_ctx *c, w32_crt_fn *f);
void w32_crt_translated(rc_ctx *c, w32_crt_fn *f);  // the call as it came, to the translated export
// What a native function leaves: the same, but in the tests, where our own pair's functions (win32_crtown.c) are asked
// beside another pair's (left_probe.c)
void w32_crt_leave(rc_ctx *c, w32_crt_fn *f);
extern rc_fn (*w32_crt_left)(const char *name);

// The fences of a native call, once around it: win32_crtmath.c, "memory"
#if defined(__aarch64__)
#define W32_CRT_IN() __asm__ volatile("dmb ishst" ::: "memory")
#define W32_CRT_OUT() __asm__ volatile("dmb ishld" ::: "memory")
#else
#define W32_CRT_IN() __atomic_thread_fence(__ATOMIC_RELEASE)
#define W32_CRT_OUT() __atomic_thread_fence(__ATOMIC_ACQUIRE)
#endif

// The return address taken, as the export's `ret` does (cdecl: the caller drops the arguments)
static inline void w32_crt_ret(rc_ctx *c) {
  memcpy(&c->ret_to, RC32_H((uint32_t)c->r[4]), 4);
  c->r[4] = (uint32_t)(c->r[4] + 4);
}

// CRT_FN(name, result, writes) { body of int native(rc_ctx *c) }: the function and its entry x_name, and CRT_ROW(name)
// its row in a file's table
#define CRT_FN(name_, result_, writes_)                                                                 \
  static int n_##name_(rc_ctx *c);                                                                      \
  static void x_##name_(rc_ctx *c);                                                                     \
  static w32_crt_fn f_##name_ = {#name_, n_##name_, writes_, result_, x_##name_, 0, 0, 0, 0};           \
  static void x_##name_(rc_ctx *c) {                                                                    \
    if (__builtin_expect(__atomic_load_n(&w32_crt_special, __ATOMIC_RELAXED), 0)) {                     \
      w32_crt_slow(c, &f_##name_);                                                                      \
      return;                                                                                           \
    }                                                                                                   \
    W32_CRT_IN();                                                                                       \
    if (n_##name_(c)) {                                                                                 \
      W32_CRT_OUT();                                                                                    \
      w32_crt_ret(c);                                                                                   \
    } else {                                                                                            \
      w32_crt_leave(c, &f_##name_);                                                                     \
    }                                                                                                   \
  }                                                                                                     \
  static int n_##name_(rc_ctx *c)
#define CRT_ROW(name_) &f_##name_

// --- arguments and results
static inline uint32_t w32_crt_arg(rc_ctx *c, int k) { return w32_rd32((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }
#define A(k) w32_crt_arg(c, k)
static inline int w32_crt_i(rc_ctx *c, uint32_t v) { c->r[0] = v; return 1; }           // the result v, done
static inline int w32_crt_q(rc_ctx *c, uint64_t v) { c->r[0] = (uint32_t)v; c->r[2] = (uint32_t)(v >> 32); return 1; }
// a guest text, narrow and wide (a null pointer faults, as in the CRT)
static inline char *w32_crt_s(uint32_t g) { return (char *)RC32_H(g); }
static inline uint16_t *w32_crt_w(uint32_t g) { return (uint16_t *)RC32_H(g); }
void w32_crt_errno(rc_ctx *c, int e);  // errno = e, msvcr100's own (per thread)
#define W32_EINVAL 22
#define W32_EDOM 33
#define W32_ERANGE 34
#define W32_EILSEQ 42

// "C" locale: the CRT's flags of a character (-128 to 255), and its lower case (any int)
extern const uint8_t w32_crt_ctype[384];
#define CT_UPPER 1
#define CT_LOWER 2
#define CT_DIGIT 4
#define CT_SPACE 8
#define CT_PUNCT 0x10
#define CT_CNTRL 0x20
#define CT_BLANK 0x40
#define CT_HEX 0x80
static inline int w32_crt_is(int ch, int mask) { return w32_crt_ctype[ch + 128] & mask; }
static inline int w32_crt_lower(int ch) { return (unsigned)(ch - 'A') < 26 ? ch + 32 : ch; }
static inline int w32_crt_upper(int ch) { return (unsigned)(ch - 'a') < 26 ? ch - 32 : ch; }

// --- the files' tables, each ended by a 0
extern w32_crt_fn *const w32_crt_str[], *const w32_crt_num[], *const w32_crt_time[], *const w32_crt_misc[];

// All of them, for the tests: the k-th, 0 past the end; and one by its export's name
w32_crt_fn *w32_crt_nth(int k);
w32_crt_fn *w32_crt_named(const char *name);
w32_crt_fn *w32_crtstart_nth(int k);  // the same of win32_crtstart.c, which has a table and a switch of its own
// The call at c made both ways: 1 when they agree, 0 when not (why says what), -1 when it is the CRT's to make. The
// translated export's answer stands
int w32_crt_compare(rc_ctx *c, w32_crt_fn *f, char *why, size_t whyn);

#endif
