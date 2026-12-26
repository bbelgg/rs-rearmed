// msvcr100.dll and msvcp100.dll of this project's own: two images with no code in them, for a program that carries no
// translated pair (docs/windows/DESIGN.md, "Libraries").
//
// The game asks both DLLs for functions and for a few words of data by name. The functions are the native ones
// (win32_crt*.c), which answer nearly every call themselves and hand the rest to "the translated export". Here that export is
// a function of this file (or of win32_crtcpp.c, C++'s part): its module has a table of functions as a translated DLL's has,
// so the runtime binds it, finds it and calls it in the same way, and a native function needs not know which pair it has.
//
// What there is of an image: a PE header, the list of exports, a cell of 16 bytes for each function, which nothing runs,
// and the data. The names are those the game imports (win-x86/imports), and what the native functions and the tests ask for.
//
// The rules are msvcr100's, by Microsoft's documentation and by what its functions answer (win-x86/crt/tests: pair.py --own,
// and left_probe.c, which asks both). A parameter that a function refuses goes to the handler that
// _set_invalid_parameter_handler has, and without one it ends the program, as it does with Microsoft's.
//
// The state that belongs to nobody else is here: errno (a word of the thread's TEB), the locks behind _lock, the exit list,
// signal's functions, the new handler, the command line.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc32.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

#define IMAGE 0x10000u
#define MAXROWS 420

typedef struct {
  const char *dll, *beside;
  uint32_t base;
  const w32_own_row *const *rows;  // lists, each ended by a row without a name; a 0 ends them
  rc32_module *mod;
  rc32_entry table[MAXROWS];
  const char *names[MAXROWS];
  int len;
  uint32_t at[MAXROWS + 40], n;  // every row's address, in the order of the lists
  uint32_t free, end;            // what is left of the image's data
} own_dll;

int w32_crt_own;
static int beside;  // for the tests: under other names, next to a pair

// --- answers ----------------------------------------------------------------------------------------------------------
void w32_own_back(rc_ctx *c, uint32_t v) {  // `ret`, cdecl
  c->r[0] = v;
  w32_crt_ret(c);
}
#define back w32_own_back
#define LEFT W32_LEFT

// A function of the Windows layer, stdcall
uint32_t w32_own_api(rc_ctx *c, const char *name, int n, ...) {
  uint32_t esp = (uint32_t)c->r[4], sp = (esp - 4 * (uint32_t)n) & ~3u;
  va_list ap;
  va_start(ap, n);
  for (int k = 0; k < n; k++) w32_wr32(sp + 4 * (uint32_t)k, va_arg(ap, uint32_t));
  va_end(ap);
  rc_fn f = w32_import(name);
  if (!f) rc_fail("w32: the Windows layer has not what our C runtime asks for", 0);
  c->r[4] = sp;
  f(c);
  c->r[4] = esp;
  return (uint32_t)c->r[0];
}
#define api w32_own_api

// UnhandledExceptionFilter told of an exception of this code, which nothing raised: how the runtime's own ends are reported
static void report(rc_ctx *c, uint32_t code) {
  uint32_t esp = (uint32_t)c->r[4], ep = (esp - 16) & ~15u, rec = ep - 80, ctx = rec - 720;
  memset(RC32_H(ctx), 0, 800);
  w32_wr32(rec, code), w32_wr32(rec + 4, 1), w32_wr32(rec + 12, c->ret_to);
  w32_wr32(ep, rec), w32_wr32(ep + 4, ctx);
  c->r[4] = ctx - 16;
  api(c, "kernel32.dll!SetUnhandledExceptionFilter", 1, 0);
  api(c, "kernel32.dll!UnhandledExceptionFilter", 1, ep);
  c->r[4] = esp;
}
static uint32_t refuse_handler;
void w32_own_refused(rc_ctx *c, const char *what) {  // the invalid parameter handler, called with nothing in it
  uint32_t a[5] = {0}, h = __atomic_load_n(&refuse_handler, __ATOMIC_RELAXED);
  if (h) {
    w32_guest_call(c, h, W32_CDECL, 0, a, 5, 0);
    return;
  }
  fprintf(stderr, "lp: %s refuses a parameter, which ends the program (invalid parameter)\n", what);
  report(c, 0xc0000417u);
  api(c, "kernel32.dll!TerminateProcess", 2, 0xffffffffu, 0xc0000417u);
}
uint32_t w32_own_refuse(rc_ctx *c, const char *what, int e, uint32_t v) {
  w32_crt_errno(c, e);
  w32_own_refused(c, what);
  return v;
}
#define refuse w32_own_refuse
#define REFUSES W32_LEFT_REFUSES
// A native function that answers every call: nothing comes here
static void none(rc_ctx *c, const char *name) {
  fprintf(stderr, "lp: %s of our C runtime has no answer for this call\n", name);
  rc_fail("w32: a call our C runtime has no answer for", (uint32_t)c->r[4]);
}
#define NONE(name) LEFT(name) { none(c, #name); }

// --- errno, locks -----------------------------------------------------------------------------------------------------
// Microsoft keeps errno in a block of the thread's that its TLS leads to. Here it is a word of the TEB itself that Windows
// leaves to users ("UserReserved"), 0 as the thread starts
#define TEB_ERRNO 0x114
LEFT(_errno) { back(c, c->fs + TEB_ERRNO); }

#define LOCKS 64
static uint32_t locks[LOCKS];
static uint32_t lock_of(uint32_t n) {
  uint32_t g = __atomic_load_n(&locks[n], __ATOMIC_ACQUIRE), was = 0;
  if (g) return g;
  g = w32_galloc(24);
  w32_cs_init(g);
  if (__atomic_compare_exchange_n(&locks[n], &was, g, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return g;
  w32_cs_delete(g);
  return was;
}
LEFT(_lock) {
  if (A(0) >= LOCKS) none(c, "_lock");
  w32_cs_enter(c, lock_of(A(0)));
  w32_crt_ret(c);
}
LEFT(_unlock) {
  if (A(0) < LOCKS) w32_cs_leave(lock_of(A(0)));
  w32_crt_ret(c);
}
#define LOCK_EXIT 8

// --- the end of the program -------------------------------------------------------------------------------------------
// The functions for the exit, last in, first out. One that is added while they run comes next
static uint32_t *exits;
static int nexits, exits_room, ended;
static int exit_add(rc_ctx *c, uint32_t fn) {
  w32_cs_enter(c, lock_of(LOCK_EXIT));
  if (nexits == exits_room) {
    uint32_t *more = realloc(exits, sizeof *exits * (size_t)(exits_room ? 2 * exits_room : 256));
    if (more) exits = more, exits_room = exits_room ? 2 * exits_room : 256;
  }
  int good = nexits < exits_room;
  if (good) exits[nexits++] = fn;
  w32_cs_leave(lock_of(LOCK_EXIT));
  return good;
}
static void exits_run(rc_ctx *c) {
  w32_cs_enter(c, lock_of(LOCK_EXIT));
  while (nexits) {
    uint32_t fn = exits[--nexits];
    if (fn) w32_guest_call(c, fn, W32_CDECL, 0, 0, 0, 0);
  }
  w32_cs_leave(lock_of(LOCK_EXIT));
}
LEFT(_onexit) { back(c, exit_add(c, A(0)) ? A(0) : 0); }
LEFT(_cexit) {
  exits_run(c);
  w32_crtfile_flush();
  ended = 1;
  w32_crt_ret(c);
}
static void leaves(rc_ctx *c, uint32_t code) {  // _exit
  ended = 1;
  api(c, "kernel32.dll!ExitProcess", 1, code);
  rc_fail("w32: ExitProcess came back", code);
}
LEFT(exit) {
  exits_run(c);
  w32_crtfile_flush();
  leaves(c, A(0));
}
LEFT(_exit) { leaves(c, A(0)); }

// A runtime error: a message box, as in a program with a window (the game is one, whatever it says of itself)
static uint32_t app_type;
static void message(rc_ctx *c, uint32_t n) {
  static const struct { uint32_t n; const char *text; } texts[] = {
      {2, "floating point support is not there"}, {8, "no memory for the arguments"}, {9, "no memory for the environment"},
      {10, "the program has called abort()"}, {16, "no memory for a thread's data"}, {17, "a lock can't be taken"},
      {18, "the heap is not in order"}, {19, "the console can't be opened"}, {24, "no memory for the exit list"},
      {25, "a pure virtual function was called"}, {26, "no memory for the files"}, {27, "no memory for the file numbers"},
      {28, "the heap can't be made"}, {30, "the C runtime was not started"}, {31, "the C runtime was started twice"}};
  char t[400], path[300];
  const char *text = "the C runtime can't go on";
  for (size_t k = 0; k < sizeof texts / sizeof texts[0]; k++)
    if (texts[k].n == n) text = texts[k].text;
  snprintf(path, sizeof path, "%s", w32_game_dir_win());
  snprintf(t, sizeof t, "Program: %s\\Rocksmith2014.exe\n\nR60%02u\n- %s\n", path, n % 100, text);
  api(c, "user32.dll!MessageBoxA", 4, 0, w32_gstr(t), w32_gstr("Runtime error"), 0x12010);
}
LEFT(_amsg_exit) {
  message(c, A(0));
  leaves(c, 255);
}

// signal's functions: those for what a thread does itself (an illegal instruction, arithmetic, an access violation) are the
// thread's own. 0 is the system's way, 1 to ignore it
enum { SIGINT_ = 2, SIGILL_ = 4, SIGABRT2_ = 6, SIGFPE_ = 8, SIGSEGV_ = 11, SIGTERM_ = 15, SIGBREAK_ = 21, SIGABRT_ = 22 };
static uint32_t signals[23];
static __thread uint32_t own_signals[23];
static uint32_t *signal_of(uint32_t n) {
  switch (n) {
    case SIGILL_: case SIGFPE_: case SIGSEGV_: return &own_signals[n];
    case SIGABRT2_: return &signals[SIGABRT_];
    case SIGINT_: case SIGTERM_: case SIGBREAK_: case SIGABRT_: return &signals[n];
  }
  return 0;
}
LEFT(signal) {
  uint32_t *at = signal_of(A(0)), fn = A(1);
  if (A(0) == 1) return back(c, 0xffffffffu);  // (SIGHUP: known, and never comes)
  if (!at || fn == 3 || fn == 4)  // (SIG_SGE and SIG_ACK are nobody's)
    return back(c, refuse(c, "signal", W32_EINVAL, 0xffffffffu));
  back(c, fn == 2 ? *at : __atomic_exchange_n(at, fn, __ATOMIC_ACQ_REL));  // (SIG_GET: only asked)
}
static void aborts(rc_ctx *c) {
  uint32_t n = SIGABRT_, fn = __atomic_exchange_n(&signals[SIGABRT_], 0, __ATOMIC_ACQ_REL);
  if (fn > 1) w32_guest_call(c, fn, W32_CDECL, 0, &n, 1, 0);
  fprintf(stderr, "lp: the program has called abort()\n");
  report(c, 0x40000015u);
  leaves(c, 3);
}
LEFT(abort) { aborts(c); }
static void l_terminate(rc_ctx *c) { aborts(c); }
LEFT(_purecall) {
  message(c, 25);
  aborts(c);
}
LEFT(_invoke_watson) {
  report(c, 0xc0000417u);
  api(c, "kernel32.dll!TerminateProcess", 2, 0xffffffffu, 0xc0000417u);
  w32_crt_ret(c);
}
// What main's __except and a thread's frame ask about an exception: signal's function for it, once, or the system
LEFT(_XcptFilter) {
  static const struct { uint32_t code; uint8_t sig, fpe; } of[] = {
      {0xc0000005u, SIGSEGV_, 0}, {0xc000001du, SIGILL_, 0}, {0xc0000096u, SIGILL_, 0}, {0xc000008du, SIGFPE_, 0x82},
      {0xc000008eu, SIGFPE_, 0x83}, {0xc000008fu, SIGFPE_, 0x86}, {0xc0000090u, SIGFPE_, 0x81}, {0xc0000091u, SIGFPE_, 0x84},
      {0xc0000092u, SIGFPE_, 0x8a}, {0xc0000093u, SIGFPE_, 0x85}, {0xc00002b4u, SIGFPE_, 0x8e}, {0xc00002b5u, SIGFPE_, 0x8d}};
  for (size_t k = 0; k < sizeof of / sizeof of[0]; k++) {
    if (of[k].code != A(0)) continue;
    uint32_t *at = &own_signals[of[k].sig], fn = *at, a[2] = {of[k].sig, of[k].fpe};
    if (!fn) break;
    if (fn > 1) {
      *at = 0;
      w32_guest_call(c, fn, W32_CDECL, 0, a, of[k].fpe ? 2 : 1, 0);
    }
    back(c, 0xffffffffu);
    return;
  }
  back(c, api(c, "kernel32.dll!UnhandledExceptionFilter", 1, A(1)));
}
LEFT(_endthreadex) {
  api(c, "kernel32.dll!ExitThread", 1, A(0));
  rc_fail("w32: ExitThread came back", A(0));
}
LEFT(_set_invalid_parameter_handler) { back(c, __atomic_exchange_n(&refuse_handler, A(0), __ATOMIC_ACQ_REL)); }

// --- the start --------------------------------------------------------------------------------------------------------
static int64_t started;
static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
LEFT(clock) { back(c, (uint32_t)(now_ms() - started)); }
LEFT(__set_app_type) { app_type = A(0), w32_crt_ret(c); }
LEFT(__setusermatherr) { w32_crt_ret(c); }  // (its function is asked for nothing: the math functions say errno alone)
LEFT(_configthreadlocale) {  // 1: the thread has a locale of its own, 2: not. There is one locale, so it is as good as either
  static __thread uint32_t is;
  if (A(0) == 0xffffffffu) is = 1;  // (every thread from now on, and this one)
  uint32_t was = is ? is : 2;
  if ((int32_t)A(0) > 2 || (int32_t)A(0) < -1) back(c, refuse(c, "_configthreadlocale", W32_EINVAL, 0xffffffffu));
  else {
    if ((int32_t)A(0) > 0) is = A(0);
    back(c, was);
  }
}
// setlocale of another locale than "C": there is none, and the answer is as for a name that means nothing
static void no_locale(rc_ctx *c, uint32_t name, int wide) {
  static int said;
  char t[100];
  if (A(0) > 5) {
    back(c, refuse(c, "setlocale", W32_EINVAL, 0));
    return;
  }
  int is_c = !name || (wide ? w32_rd32(name) == 'C' : !strcmp(w32_crt_s(name), "C"));
  if (is_c) {
    static uint32_t c_wide;
    if (wide && !c_wide) c_wide = w32_galloc(4), w32_wr32(c_wide, 'C');
    back(c, wide ? c_wide : w32_gstr("C"));
    return;
  }
  if (!said++) fprintf(stderr, "lp: setlocale(%u, \"%.60s\"): our C runtime has \"C\" alone\n", A(0), wide ? w32_wstr(name, t, sizeof t) : w32_crt_s(name));
  back(c, 0);
}
LEFT(setlocale) { no_locale(c, A(1), 0); }
LEFT(_wsetlocale) { no_locale(c, A(1), 1); }
LEFT(getenv) { back(c, A(0) ? 0 : refuse(c, "getenv", W32_EINVAL, 0)); }  // (a name of more than 1000 characters is none's)
LEFT(__getmainargs) {
  fprintf(stderr, "lp: __getmainargs: a command line our C runtime can't take apart\n");
  back(c, 0xffffffffu);
}
LEFT(_beginthreadex) {  // no function, or the native one had no memory or no thread
  if (!A(2)) back(c, refuse(c, "_beginthreadex", W32_EINVAL, 0));
  else w32_crt_errno(c, 11), back(c, 0);  // EAGAIN
}
// A DLL's exit list, when the lock was not there yet, or the list has no room
LEFT(__dllonexit) {  // (function, &begin, &end)
  uint32_t r = 0;
  w32_cs_enter(c, lock_of(LOCK_EXIT));
  uint32_t begin = A(1) ? w32_rd32(A(1)) : 0, end = A(2) ? w32_rd32(A(2)) : 0, used = end - begin;
  uint32_t room = begin && end >= begin ? w32_heap_size(begin) : 0xffffffffu, more = room < 2048 ? room : 2048;
  if (room != 0xffffffffu && used <= room) {
    if (more < 4) more = 16;
    uint32_t at = used + 4 <= room ? begin : w32_heap_realloc(begin, room + more, 0, 0);
    if (at) w32_wr32(at + used, A(0)), w32_wr32(A(1), at), w32_wr32(A(2), at + used + 4), r = A(0);
  }
  w32_cs_leave(lock_of(LOCK_EXIT));
  back(c, r);
}
LEFT(_clearfp) {  // the exceptions that were, the x87's in Microsoft's bits; and they are gone, SSE's too
  uint32_t f = c->fpu.sw & 0x3f;
  c->fpu.sw &= (uint16_t)~0x80ffu, c->mxcsr &= ~0x3fu;
  back(c, (f >> 5 & 1) | (f >> 3 & 2) | (f >> 1 & 4) | (f << 1 & 8) | (f << 4 & 0x10) | (f << 18 & 0x80000));
}
LEFT(_getch) { back(c, 0xffffffffu); }  // there is no console with keys
LEFT(tmpnam) {  // a name that no file at the drive's root has
  static __thread uint32_t own;
  static uint32_t n;
  if (!own) own = w32_galloc(24);
  uint32_t to = A(0) ? A(0) : own;
  for (int tries = 0; tries < 32767; tries++) {
    snprintf(w32_crt_s(to), 20, "\\s%x.%x", api(c, "kernel32.dll!GetCurrentProcessId", 0) & 0xffff, __atomic_add_fetch(&n, 1, __ATOMIC_RELAXED) & 0x7fff);
    if (api(c, "kernel32.dll!GetFileAttributesA", 1, to) == 0xffffffffu) {
      back(c, to);
      return;
    }
  }
  back(c, 0);
}

// --- the heap ---------------------------------------------------------------------------------------------------------
#define ENOMEM_ 12
#define MAXREQ 0xffffffe0u
static uint32_t new_handler;  // asked when there is no memory, by new, and by malloc in the new mode 1
static uint32_t new_mode;
static int asks_handler(rc_ctx *c, uint32_t n) {
  uint32_t h = __atomic_load_n(&new_handler, __ATOMIC_ACQUIRE);
  return h && w32_guest_call(c, h, W32_CDECL, 0, &n, 1, 0);
}
static void no_block(rc_ctx *c, uint32_t n) {  // malloc's, realloc's: not one more try is made here but with the handler
  if (n > MAXREQ) asks_handler(c, n);
  else while (new_mode && asks_handler(c, n)) {
    uint32_t p = w32_heap_get(n ? n : 1, 0);
    if (p) { back(c, p); return; }
  }
  w32_crt_errno(c, ENOMEM_);
  back(c, 0);
}
LEFT(malloc) { no_block(c, A(0)); }
LEFT(realloc) { no_block(c, A(1)); }
LEFT(_strdup) { w32_crt_errno(c, ENOMEM_), back(c, 0); }
LEFT(calloc) { w32_crt_errno(c, ENOMEM_), back(c, 0); }
static void l_new(rc_ctx *c) {  // new: the handler as long as it says to go on, then std::bad_alloc
  uint32_t n = A(0), p = 0;
  while (!p) {
    if (!asks_handler(c, n)) {
      w32_crt_errno(c, ENOMEM_);
      w32_own_throw(c, W32_OWN_BAD_ALLOC, "bad allocation");
    }
    p = n > MAXREQ ? 0 : w32_heap_get(n ? n : 1, 0);
  }
  back(c, p);
}
LEFT(_aligned_malloc) {
  uint32_t a = A(1);
  if (!a || a & (a - 1)) back(c, refuse(c, "_aligned_malloc", W32_EINVAL, 0));
  else w32_crt_errno(c, ENOMEM_), back(c, 0);
}
LEFT(_aligned_realloc) {
  uint32_t a = A(2);
  if (!a || a & (a - 1)) back(c, refuse(c, "_aligned_realloc", W32_EINVAL, 0));
  else w32_crt_errno(c, ENOMEM_), back(c, 0);
}
LEFT(_msize) { back(c, A(0) ? w32_heap_size(A(0)) : refuse(c, "_msize", W32_EINVAL, 0xffffffffu)); }
static void l_set_new_handler(rc_ctx *c) { back(c, __atomic_exchange_n(&new_handler, A(0), __ATOMIC_ACQ_REL)); }
LEFT(_set_new_mode) { back(c, __atomic_exchange_n(&new_mode, A(0) & 1, __ATOMIC_ACQ_REL)); }

// --- characters and strings -------------------------------------------------------------------------------------------
#define ANY_INT 0x7fffffffu  // _NLSCMPERROR: what a comparison of nothing says
#define ZERO(name) LEFT(name) { back(c, 0); }  // an int that is no character is of no kind
ZERO(isalpha) ZERO(isalnum) ZERO(isupper) ZERO(islower) ZERO(isdigit) ZERO(isxdigit) ZERO(isspace) ZERO(ispunct) ZERO(iscntrl)
LEFT(iswctype) {  // the characters past Latin-1, by Windows
  uint32_t at = ((uint32_t)c->r[4] - 16) & ~15u, esp = (uint32_t)c->r[4], ch = A(0) & 0xffff, mask = A(1);
  if (ch == 0xffff) return back(c, 0);
  w32_wr32(at, ch), w32_wr32(at + 4, 0);
  c->r[4] = at - 16;
  api(c, "kernel32.dll!GetStringTypeW", 4, 1, at, 1, at + 4);
  c->r[4] = esp;
  back(c, w32_rd32(at + 4) & 0xffff & mask);
}
REFUSES(_stricmp, W32_EINVAL, ANY_INT) REFUSES(_strnicmp, W32_EINVAL, ANY_INT) REFUSES(strcoll, W32_EINVAL, ANY_INT)
REFUSES(_mbscmp, W32_EINVAL, ANY_INT) REFUSES(_mbsicmp, W32_EINVAL, ANY_INT) REFUSES(_wcsicmp, W32_EINVAL, ANY_INT)
REFUSES(_wcsnicmp, W32_EINVAL, ANY_INT) REFUSES(_wcsicoll, W32_EINVAL, ANY_INT) REFUSES(wcscoll, W32_EINVAL, ANY_INT)
REFUSES(_mbscspn, W32_EINVAL, 0) REFUSES(_mbsstr, W32_EINVAL, 0)
LEFT(_mbsnbcpy) { back(c, A(2) ? refuse(c, "_mbsnbcpy", W32_EINVAL, 0) : A(0)); }

// The _s functions (dst, size, src...): the buffer is left empty, and what was wrong is the result and errno. from: where
// the text would have gone; the buffer has its start behind the 0, as much as had room
static void s_refused(rc_ctx *c, const char *name, int w, uint32_t src, uint32_t from) {
  uint32_t dst = A(0), size = A(1);
  int e = !dst || !size || !src ? W32_EINVAL : W32_ERANGE;
  if (e == W32_ERANGE) memmove(RC32_H(dst + from * (uint32_t)w), RC32_H(src), (size_t)(size - from) * (size_t)w);
  if (dst && size) memset(RC32_H(dst), 0, (size_t)w);
  back(c, refuse(c, name, e, (uint32_t)e));
}
LEFT(strcpy_s) { s_refused(c, "strcpy_s", 1, A(2), 0); }
LEFT(strncpy_s) { s_refused(c, "strncpy_s", 1, A(2), 0); }
LEFT(wcsncpy_s) { s_refused(c, "wcsncpy_s", 2, A(2), 0); }
static void cat_refused(rc_ctx *c, const char *name, int w, int nothing) {  // nothing: none of the text is asked for
  uint32_t n = A(1), k = 0;
  if (A(0))
    while (k < n && (w == 1 ? *w32_crt_s(A(0) + k) : *w32_crt_w(A(0) + 2 * k))) k++;
  if (nothing && A(0) && k < n) return back(c, 0);
  s_refused(c, name, w, k < n ? A(2) : 0, k);  // (one whose text has no end within its size is no text)
}
LEFT(strcat_s) { cat_refused(c, "strcat_s", 1, 0); }
LEFT(wcsncat_s) { cat_refused(c, "wcsncat_s", 2, !A(3)); }
static void case_refused(rc_ctx *c, const char *name) {
  if (A(0)) *w32_crt_s(A(0)) = 0;  // (of no size too)
  back(c, refuse(c, name, W32_EINVAL, W32_EINVAL));
}
LEFT(_strlwr_s) { case_refused(c, "_strlwr_s"); }
LEFT(_strupr_s) { case_refused(c, "_strupr_s"); }
REFUSES(strtok_s, W32_EINVAL, 0)
static void copy_refused(rc_ctx *c, const char *name) {  // memcpy_s, memmove_s: (dst, size, src, n)
  if (name[3] == 'c' && A(0)) memset(RC32_H(A(0)), 0, A(1));
  int e = !A(0) || !A(2) ? W32_EINVAL : W32_ERANGE;
  back(c, refuse(c, name, e, (uint32_t)e));
}
LEFT(memcpy_s) { copy_refused(c, "memcpy_s"); }
LEFT(memmove_s) { copy_refused(c, "memmove_s"); }
LEFT(strcpy) { back(c, (memmove(w32_crt_s(A(0)), w32_crt_s(A(1)), strlen(w32_crt_s(A(1))) + 1), A(0))); }
LEFT(strlen) { back(c, (uint32_t)strlen(w32_crt_s(A(0)))); }  // (the tests' alone: the game has its own)
LEFT(wcstombs) {  // no text, or a count of 2 GB and up, which is no limit; the rest is the native one's
  if (A(0) && !A(2)) return back(c, 0);
  if (!A(1)) return back(c, refuse(c, "wcstombs", W32_EINVAL, 0xffffffffu));
  const uint16_t *s = w32_crt_w(A(1));
  uint32_t k = 0;
  for (; s[k] && s[k] < 256; k++) w32_crt_s(A(0))[k] = (char)s[k];
  if (s[k]) return w32_crt_errno(c, W32_EILSEQ), back(c, 0xffffffffu);
  w32_crt_s(A(0))[k] = 0;
  back(c, k);
}
LEFT(wctomb) {  // no text: whether the code has states; a character past Latin-1: it has no byte
  if (A(0)) *w32_crt_s(A(0)) = 0, w32_crt_errno(c, W32_EILSEQ);
  back(c, A(0) ? 0xffffffffu : 0);
}
LEFT(wcstombs_s) {  // (length with the 0 or null, dst, size, src, n)
  uint32_t to = A(0), dst = A(1), size = A(2), src = A(3), n = A(4);
  if (dst && size) *w32_crt_s(dst) = 0;
  if (to && !dst == !size) w32_wr32(to, dst && !n);
  if (dst && size && !n) return back(c, 0);  // (none of the text, which may be missing)
  const uint16_t *s = src ? w32_crt_w(src) : 0;
  uint32_t k = 0, most = dst || size ? n < size ? n : size : 0xffffffffu;
  if ((!dst && size) || (dst && !size) || !src) return back(c, refuse(c, "wcstombs_s", W32_EINVAL, W32_EINVAL));
  for (; k < most && s[k]; k++) {
    if (s[k] > 255) return w32_crt_errno(c, W32_EILSEQ), back(c, W32_EILSEQ);
    if (dst && k) w32_crt_s(dst)[k] = (char)s[k];  // (when it fails they are left behind the 0)
  }
  if (!dst) {  // its length alone
    if (to) w32_wr32(to, k + 1);
    return back(c, 0);
  }
  uint32_t r = 0;
  if (k >= size) {
    if (n != 0xffffffffu) return back(c, refuse(c, "wcstombs_s", W32_ERANGE, W32_ERANGE));
    k = size - 1, r = 80;  // _TRUNCATE, STRUNCATE
  }
  for (uint32_t j = 0; j < k; j++) w32_crt_s(dst)[j] = (char)s[j];
  w32_crt_s(dst)[k] = 0;
  if (to) w32_wr32(to, k + 1);
  back(c, r);
}

// --- sorting, paths, the control word ---------------------------------------------------------------------------------
// qsort where elements are equal: those keep their order, which C leaves open
static void in_order(rc_ctx *c, uint32_t fn, uint32_t *at, uint32_t *tmp, uint32_t n) {
  if (n < 2) return;
  uint32_t h = n / 2, i = 0, j = h, k = 0, v[2];
  in_order(c, fn, at, tmp, h), in_order(c, fn, at + h, tmp, n - h);
  while (i < h && j < n) {
    v[0] = at[i], v[1] = at[j];
    tmp[k++] = (int)rc32_call(c, fn, v, 2, 0, 0, 0) <= 0 ? at[i++] : at[j++];
  }
  while (i < h) tmp[k++] = at[i++];
  memcpy(at, tmp, 4 * (size_t)k);
}
LEFT(qsort) {
  uint32_t base = A(0), n = A(1), w = A(2), fn = A(3);
  if ((!base && n) || !w || !fn) return back(c, refuse(c, "qsort", W32_EINVAL, 0));
  uint32_t *at = n > 1 ? malloc(8 * (size_t)n) : 0;
  uint8_t *copy = at ? malloc((size_t)n * w) : 0;
  if (n > 1 && !copy) none(c, "qsort");
  if (copy) {
    for (uint32_t k = 0; k < n; k++) at[k] = base + k * w;
    in_order(c, fn, at, at + n, n);
    memcpy(copy, RC32_H(base), (size_t)n * w);
    for (uint32_t k = 0; k < n; k++) memcpy(RC32_H(base + k * w), copy + (at[k] - base), w);
  }
  free(copy), free(at);
  w32_crt_ret(c);
}
LEFT(bsearch) {  // one of several that are equal to the key: the one that halving comes to first
  uint32_t base = A(1), lo = 0, hi = A(2), w = A(3), fn = A(4);
  if ((!base && hi) || !w || !fn) return back(c, refuse(c, "bsearch", W32_EINVAL, 0));
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo - 1) / 2, v[2] = {A(0), base + mid * w};
    int d = (int)rc32_call(c, fn, v, 2, 0, 0, 0);
    if (!d) return back(c, v[1]);
    if (d < 0) hi = mid;
    else lo = mid + 1;
  }
  back(c, 0);
}
static void split_refused(rc_ctx *c, const char *name, int sized) {  // no path, or a part that doesn't fit: every part empty
  static const uint32_t max[4] = {3, 256, 256, 256};
  int e = A(0) ? W32_ERANGE : W32_EINVAL;
  uint32_t to[4], room[4];
  for (int k = 0; k < 4; k++) {
    to[k] = A(sized ? 1 + 2 * k : 1 + k), room[k] = sized ? A(2 + 2 * k) : to[k] ? max[k] : 0;
    if (sized && !to[k] != !room[k]) e = W32_EINVAL;
  }
  if (e == W32_ERANGE) w32_own_split(w32_crt_s(A(0)), to, room);  // (what fits is behind the 0)
  for (int k = 0; k < 4; k++)
    if (to[k] && room[k]) *w32_crt_s(to[k]) = 0;
  if (e == W32_ERANGE) return w32_crt_errno(c, e), back(c, (uint32_t)e);
  back(c, refuse(c, name, e, (uint32_t)e));
}
LEFT(_splitpath) { split_refused(c, "_splitpath", 0); }
LEFT(_splitpath_s) { split_refused(c, "_splitpath_s", 1); }
// _controlfp_s(where, new, mask): the x87's and SSE's words both set to what is asked, and told as Microsoft's abstract one
#define FP_BITS 0x030f031fu
static uint32_t fp_masks(uint32_t m) {  // the six masks in the hardware's order (invalid, denormal, zero divide...)
  return (m >> 5 & 1) | (m >> 3 & 2) | (m >> 1 & 4) | (m << 1 & 8) | (m << 4 & 0x10) | (m << 18 & 0x80000);
}
static uint32_t fp_hard(uint32_t x) {  // and back
  return (x & 1) << 5 | (x & 2) << 3 | (x & 4) << 1 | (x & 8) >> 1 | (x & 0x10) >> 4 | (x & 0x80000) >> 18;
}
static uint32_t fp_x87(uint32_t cw) {
  static const uint32_t pc[4] = {0x20000, 0, 0x10000, 0};
  return fp_masks(cw & 0x3f) | (cw >> 10 & 3) << 8 | pc[cw >> 8 & 3] | (cw & 0x1000 ? 0x40000 : 0);
}
static uint32_t fp_sse(uint32_t m) {
  static const uint32_t dn[4] = {0, 0x03000000, 0x02000000, 0x01000000};  // flushed: results 0x8000, operands 0x40
  return fp_masks(m >> 7 & 0x3f) | (m >> 13 & 3) << 8 | dn[(m >> 15 & 1) | (m >> 5 & 2)];
}
LEFT(_controlfp_s) {
  uint32_t mask = A(2), v = A(1) & mask, r = 0, m = c->mxcsr ? c->mxcsr : 0x1f80;  // (0: not set, rc_stmxcsr)
  if (v & ~FP_BITS) mask = 0, r = W32_EINVAL;
  mask &= ~0x80000u;  // (the denormals' mask is _control87's alone)
  if (mask) {
    static const uint32_t dn[4] = {0, 0x8040, 0x40, 0x8000};
    uint32_t x = (fp_x87(c->fpu.cw) & ~mask) | (A(1) & mask), y = (fp_sse(m) & ~mask) | (A(1) & mask);
    uint32_t pc = x >> 16 & 3;
    if (x != fp_x87(c->fpu.cw))  // (0x40 is nothing, and goes when the word is written)
      c->fpu.cw = (uint16_t)((c->fpu.cw & ~0x1f7fu) | fp_hard(x) | (x >> 8 & 3) << 10 | (pc == 0 ? 0x300 : pc == 1 ? 0x200 : 0) |
                             (x & 0x40000 ? 0x1000 : 0));
    y &= 0x0308031f;  // (what SSE has: no precision, no infinity)
    if (y != fp_sse(m)) {  // (and no exceptions raised)
      c->mxcsr = (m & ~0xffffu) | fp_hard(y) << 7 | (y >> 8 & 3) << 13 | dn[y >> 24 & 3];
      m = c->mxcsr ? c->mxcsr : 0x1f80;
    }
  }
  uint32_t x = fp_x87(c->fpu.cw), y = fp_sse(m), both = 0x0008031f;
  if (A(0)) w32_wr32(A(0), x | y | ((x ^ y) & both ? 0x80000000u : 0));
  back(c, r ? refuse(c, "_controlfp_s", W32_EINVAL, W32_EINVAL) : 0);
}

// --- the calendar -----------------------------------------------------------------------------------------------------
static int zone(rc_ctx *c) {  // the seconds west of UTC, by Windows
  uint32_t esp = (uint32_t)c->r[4], at = (esp - 192) & ~15u;
  c->r[4] = at - 16;
  api(c, "kernel32.dll!GetTimeZoneInformation", 1, at);
  c->r[4] = esp;
  return (int)w32_rd32(at) * 60;
}
LEFT(_tzset) { w32_crt_ret(c); }
LEFT(_get_timezone) {
  if (!A(0)) return back(c, refuse(c, "_get_timezone", W32_EINVAL, W32_EINVAL));
  int32_t w = zone(c);
  w32_wr32(A(0), (uint32_t)w);
  back(c, 0);
}
LEFT(_get_daylight) {  // the layer's zone has no summer time of its own (win32_kernel32.c)
  if (!A(0)) return back(c, refuse(c, "_get_daylight", W32_EINVAL, W32_EINVAL));
  w32_wr32(A(0), 0);
  back(c, 0);
}

// --- the names --------------------------------------------------------------------------------------------------------
// Those whose native function answers every call that there is
#define ALWAYS(X)                                                                                                          \
  X(_CIacos) X(_CIasin) X(_CIatan) X(_CIatan2) X(_CIcos) X(_CIcosh) X(_CIexp) X(_CIfmod) X(_CIlog) X(_CIlog10) X(_CIpow)     \
  X(_CIsin) X(_CIsinh) X(_CIsqrt) X(_CItan) X(_CItanh) X(log) X(ceil) X(floor) X(modf) X(frexp) X(ldexp) X(_isnan)           \
  X(_finite) X(div) X(ldiv) X(memcpy) X(memmove) X(memset) X(strchr) X(free) X(_aligned_free) X(_CxxThrowException)          \
  X(__CxxFrameHandler) X(__CxxFrameHandler2) X(__CxxFrameHandler3) X(__uncaught_exception) X(_except_handler4_common)        \
  X(_setjmp3) X(longjmp) X(_crt_debugger_hook) X(strerror) X(__sys_nerr) X(localeconv) X(___mb_cur_max_func) X(system)       \
  X(_initterm) X(_initterm_e) X(tolower) X(toupper) X(_ismbblead) X(strcmp) X(strrchr) X(strstr) X(strpbrk) X(strspn)        \
  X(strcspn) X(memchr) X(strncmp) X(strncpy) X(strncat) X(wcsstr) X(wcsncpy) X(mbtowc) X(srand) X(rand) X(_time64)           \
  X(__iob_func)
ALWAYS(NONE)
#define ROW W32_LEFT_ROW
static const w32_own_row names_r[] = {
    ALWAYS(ROW)
    ROW(_errno) ROW(_lock) ROW(_unlock) ROW(_onexit) ROW(_cexit) ROW(exit) ROW(_exit) ROW(_amsg_exit) ROW(signal) ROW(abort)
    {"?terminate@@YAXXZ", l_terminate, 0}, ROW(_purecall) ROW(_invoke_watson) ROW(_XcptFilter) ROW(_endthreadex)
    ROW(_set_invalid_parameter_handler) ROW(clock) ROW(__set_app_type) ROW(__setusermatherr) ROW(_configthreadlocale)
    ROW(setlocale) ROW(_wsetlocale) ROW(getenv) ROW(__getmainargs) ROW(_beginthreadex) ROW(__dllonexit) ROW(_clearfp)
    ROW(_getch) ROW(tmpnam) ROW(malloc) ROW(realloc) ROW(_strdup) ROW(calloc) {"??2@YAPAXI@Z", l_new, 0},
    {"??_U@YAPAXI@Z", l_new, 0}, ROW(_aligned_malloc) ROW(_aligned_realloc) ROW(_msize)
    {"?_set_new_handler@@YAP6AHI@ZP6AHI@Z@Z", l_set_new_handler, 0}, ROW(_set_new_mode) ROW(isalpha) ROW(isalnum)
    ROW(isupper) ROW(islower) ROW(isdigit) ROW(isxdigit) ROW(isspace) ROW(ispunct) ROW(iscntrl) ROW(iswctype) ROW(_stricmp)
    ROW(_strnicmp) ROW(strcoll) ROW(_mbscmp) ROW(_mbsicmp) ROW(_wcsicmp) ROW(_wcsnicmp) ROW(_wcsicoll) ROW(wcscoll)
    ROW(_mbscspn) ROW(_mbsstr) ROW(_mbsnbcpy) ROW(strcpy_s) ROW(strncpy_s) ROW(wcsncpy_s) ROW(strcat_s) ROW(wcsncat_s)
    ROW(_strlwr_s) ROW(_strupr_s) ROW(strtok_s) ROW(memcpy_s) ROW(memmove_s) ROW(strcpy) ROW(strlen) ROW(wcstombs) ROW(wctomb)
    ROW(wcstombs_s) ROW(qsort) ROW(bsearch) ROW(_splitpath) ROW(_splitpath_s) ROW(_controlfp_s) ROW(_tzset) ROW(_get_timezone)
    ROW(_get_daylight)
    {"_iob", 0, 640}, {"_HUGE", 0, 8}, {"_acmdln", 0, 4}, {"__argc", 0, 4}, {"__argv", 0, 4}, {"_fmode", 0, 4}, {"_commode", 0, 4},
    {0, 0, 0}};

// --- the images -------------------------------------------------------------------------------------------------------
static void dll_main(rc_ctx *c) {  // (base, reason, reserved): stdcall
  if (A(1) == 1 && !started) started = now_ms();
  if (!A(1) && !ended) {
    ended = 1;
    exits_run(c);
  }
  w32_crt_ret(c);
  c->r[0] = 1;
  c->r[4] = (uint32_t)(c->r[4] + 12);
}
static void dll_main_cpp(rc_ctx *c) {
  w32_crt_ret(c);
  c->r[0] = 1;
  c->r[4] = (uint32_t)(c->r[4] + 12);
}
static const w32_own_row first_r[] = {{"!DllMain", dll_main, 0}, {0, 0, 0}}, first_p[] = {{"!DllMain", dll_main_cpp, 0}, {0, 0, 0}};
static const w32_own_row *const rows_r[] = {first_r, names_r, w32_own_time, w32_own_num, w32_own_fmt, w32_own_file,
                                            w32_own_cpp_r, 0};
static const w32_own_row *const rows_p[] = {first_p, w32_own_cpp_p, 0};
static own_dll dlls[2];
static const rc32_import no_imports[] = {{0, 0, 0}};
static const int none_len;
rc32_module w32_own_msvcr100 = {.name = "ownr100", .imports = no_imports, .imports_len = &none_len};
rc32_module w32_own_msvcp100 = {.name = "ownp100", .imports = no_imports, .imports_len = &none_len};

static void put16(uint8_t *d, uint32_t v) { d[0] = (uint8_t)v, d[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *d, uint32_t v) { put16(d, v), put16(d + 2, v >> 16); }
static int by_name(const void *a, const void *b) {
  return strcmp(((const w32_own_row *)a)->name, ((const w32_own_row *)b)->name);
}
rc32_image *rc32_image_add_data(rc32_module *m, const char *path, const uint8_t *d, size_t len);  // rc32_image.c
static int add(own_dll *o) {
  static w32_own_row row[MAXROWS];
  int n = 0, nf = 0, exported = 0;
  for (const w32_own_row *const *l = o->rows; *l; l++)
    for (const w32_own_row *r = *l; r->name; r++) {
      if (n == MAXROWS) return 0;
      row[n++] = *r;
    }
  qsort(row, (size_t)n, sizeof row[0], by_name);
  for (int k = 0; k < n; k++) exported += row[k].name[0] != '!';  // (these stand first)
  uint8_t *d = calloc(1, IMAGE);
  if (!d) return 0;
  const char *dll = beside ? o->beside : o->dll;
  uint32_t base = o->base + (beside ? 0x400000 : 0), pe = 0x40, opt = pe + 24, dir = 0x200;
  uint32_t eat = dir + 40, names = eat + 4 * (uint32_t)exported, ords = names + 4 * (uint32_t)exported, text = ords + 2 * (uint32_t)exported;
  memcpy(d, "MZ", 2), put32(d + 0x3c, pe), memcpy(d + pe, "PE\0\0", 4);
  put16(d + pe + 4, 0x14c), put16(d + pe + 20, 0xe0), put16(d + pe + 22, 0x2102);
  put16(d + opt, 0x10b), put32(d + opt + 28, base), put32(d + opt + 56, IMAGE), put32(d + opt + 60, IMAGE);
  put32(d + opt + 92, 16), put32(d + opt + 96, dir);
  put32(d + dir + 12, text), put32(d + dir + 16, 1), put32(d + dir + 20, (uint32_t)exported), put32(d + dir + 24, (uint32_t)exported);
  put32(d + dir + 28, eat), put32(d + dir + 32, names), put32(d + dir + 36, ords);
  strcpy((char *)d + text, dll), text += (uint32_t)strlen(dll) + 1;
  uint32_t all = text;
  for (int k = 0; k < n; k++) all += row[k].name[0] == '!' ? 0 : (uint32_t)strlen(row[k].name) + 1;
  put32(d + opt + 100, all - dir);
  uint32_t code = (all + 15) & ~15u, at = code;
  for (int k = 0; k < n; k++) nf += row[k].fn != 0;
  uint32_t data = code + 16 * (uint32_t)nf;
  if (data + 4096 > IMAGE) return free(d), 0;
  memset(d + code, 0xcc, 16 * (size_t)nf);
  o->len = 0;
  for (int k = 0, e = 0; k < n; k++) {
    uint32_t rva;
    if (row[k].fn) {
      rva = at, d[at] = 0xc3, at += 16;
      o->table[o->len] = (rc32_entry){base + rva, row[k].fn}, o->names[o->len++] = row[k].name;
      if (!strcmp(row[k].name, "!DllMain")) put32(d + opt + 16, rva);
    } else {
      rva = data + 16, data = (rva + row[k].size + 15) & ~15u;  // (a table of functions has a word before it)
    }
    if (row[k].name[0] == '!') continue;
    put32(d + eat + 4 * (uint32_t)e, rva), put32(d + names + 4 * (uint32_t)e, text), put16(d + ords + 2 * (uint32_t)e, (uint32_t)e);
    strcpy((char *)d + text, row[k].name), text += (uint32_t)strlen(row[k].name) + 1, e++;
  }
  o->free = base + data, o->end = base + IMAGE;
  o->mod->table = o->table, o->mod->table_len = &o->len;
  rc32_image *im = rc32_image_add_data(o->mod, dll, d, IMAGE);
  free(d);
  return im != 0;
}
uint32_t w32_own_at(const char *name) {
  for (int k = 0; k < 2; k++) {
    if (name[0] != '!') {
      uint32_t g = rc32_image_export(dlls[k].base + (beside ? 0x400000 : 0), name);
      if (g) return g;
      continue;
    }
    for (int j = 0; j < dlls[k].len; j++)
      if (!strcmp(dlls[k].names[j], name)) return dlls[k].table[j].addr;
  }
  fprintf(stderr, "lp: our C runtime has no %s\n", name);
  rc_fail("w32: a name our C runtime has not", 0);
}
rc_fn w32_own_fn(const char *name) {
  for (int k = 0; k < 2; k++)
    for (int j = 0; j < dlls[k].len; j++)
      if (!strcmp(dlls[k].names[j], name)) return dlls[k].table[j].fn;
  return 0;
}
uint32_t w32_own_room(int cpp, uint32_t n) {
  own_dll *o = &dlls[cpp];
  uint32_t g = o->free;
  if (n > o->end - g) rc_fail("w32: no room in our C runtime's image", n);
  o->free = (g + n + 3) & ~3u;
  return g;
}

// The words of data that the game has by name
static void data(void) {
  uint32_t iob = w32_own_at("_iob");
  for (uint32_t k = 0; k < 3; k++) w32_wr32(iob + 32 * k + 12, k ? 2 : 1), w32_wr32(iob + 32 * k + 16, k);
  w32_wr64(w32_own_at("_HUGE"), 0x7ff0000000000000ull);
  rc_ctx *c = rc32_thread_ctx();
  w32_wr32(w32_own_at("_acmdln"), api(c, "kernel32.dll!GetCommandLineA", 0));
}
int w32_crtown_add(int next_to) {
  beside = next_to;
  dlls[0] = (own_dll){.dll = "msvcr100.dll", .beside = "ownr100.dll", .base = 0x78aa0000u, .rows = rows_r, .mod = &w32_own_msvcr100};
  dlls[1] = (own_dll){.dll = "msvcp100.dll", .beside = "ownp100.dll", .base = 0x78050000u, .rows = rows_p, .mod = &w32_own_msvcp100};
  if (!add(&dlls[0]) || !add(&dlls[1])) {
    fprintf(stderr, "lp: our C runtime can't be put into memory\n");
    return 0;
  }
  started = now_ms();
  data();
  w32_own_cpp_data();
  if (beside) return 1;
  w32_crt_own = 1;
  // there is nothing to run in a native function's place, or beside it
  static const char *const parts[] = {"MATH", "MEM", "FMT", "CRT", "HEAP", "EH", "START", "STREAMS", "FILES"};
  for (int k = 0; k < 9; k++) {
    char name[32];
    snprintf(name, sizeof name, "LP_NATIVE_%s", parts[k]);
    const char *e = getenv(name);
    if (e && *e && strcmp(e, "1"))
      fprintf(stderr, "lp: %s=%s: not with our own C runtime, which has no translated code beside its own\n", name, e);
    setenv(name, "1", 1);
  }
  return 1;
}
