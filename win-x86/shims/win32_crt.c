// The msvcr100 functions that stand alone, native: how a call reaches them, and the check beside the translated ones
// (docs/windows/DESIGN.md, "Libraries").
//
//   win32_crtstr.c   characters and strings, narrow and wide
//   win32_crtnum.c   numbers from text: atoi, strtol, strtod and their like, sscanf, swscanf_s
//   win32_crttime.c  the clock and the calendar
//   win32_crtmisc.c  sorting and searching, rand, paths, the floating point control word
//   win32_crtmath.c, win32_crtfmt.c  (before these) the math, memcpy and its like, printf into a string
//   win32_crtheap.c  malloc, new and their like, over the seam's heap, which the CRT's own code asks too
//   win32_crtstart.c the start-up: initializers, the environment, the "C" locale, locks, threads (its own switch)
//   win32_crtfile.c  FILE streams and files by name, over the seam's files (its own switch)
//   win32_crteh.c    exceptions, setjmp, dynamic_cast (its own switch); win32_crtstream.c is msvcp100's
//
// Exceptions, FILE streams and the start-up are in files and under switches of their own (win32_crteh.c, win32_crtfile.c,
// win32_crtstart.c). What shares state with the CRT stays the CRT's: a locale other than "C", the exit lists, signals,
// and what those files list. Where msvcr100.dll is translated that is its own code, which still calls its own functions.
// In a program without it (Linux's) it is win32_crtown.c's, and "the export" below is that file's: the native function
// again, or a word in the log and an end where no program is known to ask.
//
// The rules are msvcr100's, not C's: each function answers what the export answers, to the bit, and writes the same
// memory and the same errno (msvcr100's own, per thread, which both sides read). crt_probe checks that over made-up
// arguments, LP_NATIVE_CRT=check over a game's. A call that msvcr100 would take to its invalid parameter handler, and a
// form that is not written here, goes to the export as it came. So does every call once the program sets a locale other
// than "C": the game never does.
//
// LP_NATIVE_CRT=0: the export runs translated, every one of them; =check: both run, and what differs is logged. On
// Apple's systems they are off until somebody has run them there: LP_NATIVE_CRT=1 turns them on.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "rc32_x87.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

#define SPECIAL_LOCALE 1
#define SPECIAL_CHECK 2
int w32_crt_special;

// --- the translated exports ----------------------------------------------------------------------
static const rc32_module *crt_mod;

// The function translated from msvcr100's export `name`, looked up in its own table, past the overrides; or 0
static rc_fn translated(const char *name) {
  uint32_t g = rc32_image_export(rc32_image_base("msvcr100.dll"), name);
  if (!g || !crt_mod) return 0;
  int lo = 0, hi = *crt_mod->table_len - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (crt_mod->table[mid].addr == g) return crt_mod->table[mid].fn;
    if (crt_mod->table[mid].addr < g) lo = mid + 1;
    else hi = mid - 1;
  }
  return 0;
}

void w32_crt_translated(rc_ctx *c, w32_crt_fn *f) {
  rc_fn fn = __atomic_load_n(&f->crt, __ATOMIC_ACQUIRE);
  if (!fn) {
    fn = translated(f->name);
    if (!fn) rc_fail("w32: a translated msvcr100 export is missing", 0);
    __atomic_store_n(&f->crt, fn, __ATOMIC_RELEASE);
  }
  fn(c);
}

rc_fn (*w32_crt_left)(const char *name);
void w32_crt_leave(rc_ctx *c, w32_crt_fn *f) {
  rc_fn fn = w32_crt_left ? w32_crt_left(f->name) : 0;
  if (fn) fn(c);
  else w32_crt_translated(c, f);
}

// msvcr100's errno is in its per-thread data, which stays where it is as long as the thread runs: its address is asked
// of the CRT's own _errno once a thread
static uint32_t errno_at(rc_ctx *c) {
  static __thread uint32_t at;
  static uint32_t fn;
  if (!at) {
    uint32_t f = __atomic_load_n(&fn, __ATOMIC_RELAXED);
    if (!f) __atomic_store_n(&fn, f = rc32_image_export(rc32_image_base("msvcr100.dll"), "_errno"), __ATOMIC_RELAXED);
    if (f) at = rc32_call(c, f, 0, 0, 0, 0, 0);  // below the guest's esp; what it changes of c is set after
  }
  return at;
}
void w32_crt_errno(rc_ctx *c, int e) {
  uint32_t at = errno_at(c);
  if (at) w32_wr32(at, (uint32_t)e);
}

// --- the locale ----------------------------------------------------------------------------------
// setlocale and _wsetlocale are the CRT's; a locale other than "C" (a query is a null locale) sends every call to the
// CRT from then on, the formatting's too (win32_crtfmt.c)
int w32_crt_c_locale(void) { return !(__atomic_load_n(&w32_crt_special, __ATOMIC_RELAXED) & SPECIAL_LOCALE); }
static void locale_set(int category, const char *name) {
  if (w32_crt_own) return;  // (which has "C" alone, and says so: setlocale of another answers 0)
  if (!(__atomic_fetch_or(&w32_crt_special, SPECIAL_LOCALE, __ATOMIC_RELAXED) & SPECIAL_LOCALE))
    fprintf(stderr, "lp: setlocale(%d, \"%s\"): msvcr100 works with text in its own code from now on\n", category, name);
}
static w32_crt_fn f_setlocale = {.name = "setlocale"}, f_wsetlocale = {.name = "_wsetlocale"};
void w32_crt_locale_call(rc_ctx *c) {
  uint32_t l = A(1);
  if (l && strcmp(w32_crt_s(l), "C")) locale_set((int)A(0), w32_crt_s(l));
}
static void x_setlocale(rc_ctx *c) {
  w32_crt_locale_call(c);
  w32_crt_translated(c, &f_setlocale);
}
static void x_wsetlocale(rc_ctx *c) {
  uint32_t l = A(1);
  if (l && w32_rd32(l) != 'C') locale_set((int)A(0), "(wide)");  // L"C": 'C', then a 0
  w32_crt_translated(c, &f_wsetlocale);
}
void w32_crt_watch(const rc32_module *msvcr100) {
  if (crt_mod) return;
  crt_mod = msvcr100;
  rc32_override_add("msvcr100.dll", "setlocale", x_setlocale);
  rc32_override_add("msvcr100.dll", "_wsetlocale", x_wsetlocale);
}

// --- the functions ---------------------------------------------------------------------------------
static w32_crt_fn *const *const tables[] = {w32_crt_str, w32_crt_num, w32_crt_time, w32_crt_misc};
w32_crt_fn *w32_crt_nth(int k) {
  for (size_t t = 0; t < sizeof tables / sizeof tables[0]; t++)
    for (w32_crt_fn *const *f = tables[t]; *f; f++)
      if (!k--) return *f;
  return 0;
}
w32_crt_fn *w32_crt_named(const char *name) {
  w32_crt_fn *f;
  for (int k = 0; (f = w32_crt_nth(k)); k++)
    if (!strcmp(f->name, name)) return f;
  return 0;
}

int w32_crt_on(void) {
  const char *e = getenv("LP_NATIVE_CRT");
#ifdef __APPLE__
  if (!e || !*e) return 0;  // not run on a Mac yet
#else
  if (!e || !*e) return 1;
#endif
  return !strcmp(e, "check") ? 2 : strcmp(e, "0") != 0;
}
int w32_crt_register(const rc32_module *msvcr100) {
  int on = w32_crt_on();
  if (!on) {
    fprintf(stderr, "lp: msvcr100's strings, numbers and calendar run translated (LP_NATIVE_CRT)\n");
    return 0;
  }
  w32_crt_watch(msvcr100);
  if (on == 2) {
    __atomic_fetch_or(&w32_crt_special, SPECIAL_CHECK, __ATOMIC_RELAXED);
    fprintf(stderr, "lp: LP_NATIVE_CRT=check: each native msvcr100 function runs beside the translated one\n");
  }
  int n = 0;
  w32_crt_fn *f;
  for (int k = 0; (f = w32_crt_nth(k)); k++) n += !rc32_override_add("msvcr100.dll", f->name, f->entry);
  return n;
}

// --- the check -------------------------------------------------------------------------------------
// The call made natively, what it wrote and answered kept, the memory put back, and the export run on it, whose answer
// stands. 1: they agree; 0: they differ (*why); -1: a call the CRT is to make (made).
int w32_crt_compare(rc_ctx *c, w32_crt_fn *f, char *why, size_t whyn) {
  w32_crt_area a[W32_CRT_AREAS];
  uint32_t ea = errno_at(c);
  rc_ctx before = *c;
  int na = f->writes ? f->writes(c, a) : 0;
  size_t total = 0;
  for (int k = 0; k < na; k++) total += a[k].n;
  uint8_t small[4096], *keep = 2 * total <= sizeof small ? small : malloc(2 * total), *got = keep ? keep + total : 0;
  if (!keep) {
    w32_crt_translated(c, f);
    return -1;
  }
  uint8_t *p = keep;
  for (int k = 0; k < na; p += a[k++].n) memcpy(p, RC32_H(a[k].at), a[k].n);
  uint32_t e0 = ea ? w32_rd32(ea) : 0;
  int r = f->native(c) ? 1 : -1;
  rc_fn left = r < 0 && w32_crt_left ? w32_crt_left(f->name) : 0;
  if (left) left(c), r = 1;
  if (r < 0) {
    w32_crt_translated(c, f);
  } else {
    rc_ctx nat = *c;
    uint32_t ne = ea ? w32_rd32(ea) : 0, te;
    uint8_t ntm[36], ttm[36];
    if (f->result == 't' && nat.r[0]) memcpy(ntm, RC32_H((uint32_t)nat.r[0]), 36);
    p = got;
    for (int k = 0; k < na; p += a[k++].n) memcpy(p, RC32_H(a[k].at), a[k].n);
    p = keep;
    for (int k = 0; k < na; p += a[k++].n) memcpy(RC32_H(a[k].at), p, a[k].n);
    if (ea) w32_wr32(ea, e0);
    *c = before;
    w32_crt_translated(c, f);
    te = ea ? w32_rd32(ea) : 0;
    uint32_t nv = (uint32_t)nat.r[0], tv = (uint32_t)c->r[0];
    if (te != ne) {
      snprintf(why, whyn, "errno %d, the CRT's %d", (int)ne, (int)te);
      r = 0;
    }
    switch (f->result) {
      case 'q':
      case 'i':
        if (nv != tv || (f->result == 'q' && (uint32_t)nat.r[2] != (uint32_t)c->r[2])) {
          snprintf(why, whyn, "result 0x%x, the CRT's 0x%x", nv, tv);
          r = 0;
        }
        break;
      case 'o':
        if (((int)nv > 0) - ((int)nv < 0) != ((int)tv > 0) - ((int)tv < 0)) {
          snprintf(why, whyn, "order %d, the CRT's %d", (int)nv, (int)tv);
          r = 0;
        }
        break;
      case 'd': {
        double nd = nat.fpu.st[nat.fpu.top & 7], td = ST(0);
        if (memcmp(&nd, &td, 8) || nat.fpu.top != c->fpu.top || nat.fpu.tag != c->fpu.tag) {
          snprintf(why, whyn, "result %.17g, the CRT's %.17g", nd, td);
          r = 0;
        }
        break;
      }
      case 't':
        if (!nv != !tv) r = 0;
        else if (tv) memcpy(ttm, RC32_H(tv), 36), r = memcmp(ntm, ttm, 36) ? 0 : r;
        if (!r) snprintf(why, whyn, "another date than the CRT's");
        break;
    }
    p = got;
    for (int k = 0; k < na; p += a[k++].n)
      if (memcmp(p, RC32_H(a[k].at), a[k].n)) {
        uint32_t at = 0;
        while (p[at] == *(uint8_t *)RC32_H(a[k].at + at)) at++;
        snprintf(why, whyn, "what it writes, area %d of %u bytes, byte %u: 0x%x, the CRT's 0x%x", k, a[k].n, at, p[at],
                 *(uint8_t *)RC32_H(a[k].at + at));
        r = 0;
        break;
      }
    if (c->ret_to != w32_rd32((uint32_t)before.r[4]) || (uint32_t)c->r[4] != (uint32_t)before.r[4] + 4)
      rc_fail("w32: a translated msvcr100 export returned elsewhere", c->ret_to);
  }
  if (keep != small) free(keep);
  return r;
}

void w32_crt_slow(rc_ctx *c, w32_crt_fn *f) {
  if (!w32_crt_c_locale()) {
    w32_crt_translated(c, f);
    return;
  }
  static long total, bad;
  uint32_t a[4] = {A(0), A(1), A(2), A(3)};
  char why[200] = "";
  int r = w32_crt_compare(c, f, why, sizeof why);
  __atomic_fetch_add(r < 0 ? &f->passed : &f->calls, 1, __ATOMIC_RELAXED);
  long n = __atomic_add_fetch(&total, 1, __ATOMIC_RELAXED);
  // (the first ten of each function: one that often differs doesn't hide another)
  if (!r && __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED) && __atomic_add_fetch(&f->differ, 1, __ATOMIC_RELAXED) <= 10)
    fprintf(stderr, "lp: LP_NATIVE_CRT=check: %s(0x%x, 0x%x, 0x%x, 0x%x): %s\n", f->name, a[0], a[1], a[2], a[3], why);
  if (n % 1000000 && n != 1000 && n != 250000) return;
  fprintf(stderr, "lp: LP_NATIVE_CRT=check: %ld calls, %ld differ; by function (left to the CRT):", n, bad);
  w32_crt_fn *g;
  for (int k = 0; (g = w32_crt_nth(k)); k++)
    if (g->calls + g->passed) {
      fprintf(stderr, " %s %ld (%ld)", g->name, g->calls + g->passed, g->passed);
      if (g->differ) fprintf(stderr, " [%ld differ]", g->differ);
    }
  fprintf(stderr, "\n");
}
