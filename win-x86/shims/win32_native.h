// The switch of a library's native part that stands in front of the game's own code, translated (win32_crypto.c,
// win32_zlib.c), read once from the environment: 0 the game's own; "check" both, compared, with each difference and
// now and then the counts in the log; anything else the native one. Without the switch the native one runs on Linux;
// on the Mac and iOS the game's own does, until somebody has run the native one there (docs/windows/details/PLAN.md).
//
// The game's own is the function's W_ (win32.list `wrap`), and a build may leave a whole library out of its translation:
// W32_OWN declares it weak, and where it isn't there the native one is all there is. (On Linux. A Mac's linker takes no
// missing name for a weak one: there it has to be in the translation.)
#ifndef WIN32_NATIVE_H
#define WIN32_NATIVE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"

// What is native rounds each product and each sum, as the game's code does: no product and sum in one instruction. (On
// Linux the whole host part is built so, lp.mk; gcc knows no such pragma.)
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

enum { W32_GAMES_OWN, W32_NATIVE, W32_BOTH };
typedef struct {
  const char *name, *what;  // the switch, and what the log calls the part
  int mode;                 // -1: not read yet
  int alone;                // the log has said that the build has no other
  uint64_t calls, bad;
  void (*original)(rc_ctx *);  // one of the game's own functions: NULL in a build without them
} w32_native;
// (natives_compare.c and pictures_compare.c set them as they go; the last four are in Linux's build alone)
extern w32_native w32_native_inflate, w32_native_crypto, w32_native_png, w32_native_jpeg, w32_native_vorbis, w32_native_kissfft;

// (the name pasted here, not handed on: with zlib-ng's zlib.h a name of zlib's is a macro too)
#define W32_OWN(name) void RC_WFN_##name(rc_ctx *c) __attribute__((weak))

static __attribute__((noinline, unused)) int w32_native_read(w32_native *n) {
#ifdef __linux__
  int m = W32_NATIVE;
#else
  int m = W32_GAMES_OWN;
#endif
  const char *e = getenv(n->name);
  if (e && *e) m = !strcmp(e, "0") ? W32_GAMES_OWN : !strcmp(e, "check") ? W32_BOTH : W32_NATIVE;
  if (n->mode < 0 && e && *e)
    fprintf(stderr, "lp: the game's %s: %s (%s=%s)\n", n->what,
            m == W32_BOTH ? "native and translated, compared" : m ? "native" : "translated", n->name, e);
  __atomic_store_n(&n->mode, m, __ATOMIC_RELAXED);
  return m;
}
static __attribute__((noinline, unused)) int w32_native_alone(w32_native *n) {
  if (!__atomic_exchange_n(&n->alone, 1, __ATOMIC_RELAXED) && getenv(n->name))
    fprintf(stderr, "lp: the game's %s: this build has the native one alone\n", n->what);
  return W32_NATIVE;
}
// The mode for one function of the part: own, whether the build has the game's (RC_WFN_<name> != 0)
static inline int w32_native_mode(w32_native *n, int own) {
  int m = __atomic_load_n(&n->mode, __ATOMIC_RELAXED);
  if (__builtin_expect(m < 0, 0)) m = w32_native_read(n);
  return own || m == W32_NATIVE ? m : w32_native_alone(n);
}
static inline void w32_native_checked(w32_native *n, const char *which, int same) {
  uint64_t calls = __atomic_add_fetch(&n->calls, 1, __ATOMIC_RELAXED);
  if (!same && __atomic_fetch_add(&n->bad, 1, __ATOMIC_RELAXED) < 20)
    fprintf(stderr, "lp: native %s: %s: a difference\n", n->what, which);
  if (!(calls & (calls - 1)) && calls >= 64)
    fprintf(stderr, "lp: native %s: %llu calls compared, %llu different\n", n->what, (unsigned long long)calls,
            (unsigned long long)n->bad);
}

#endif
