// msvcr100's start-up functions, native: the lists of initializers, the environment and the command line, the locale
// that stays "C", the texts of errors, locks, threads and the clock (docs/windows/DESIGN.md, "Libraries").
//
// The pair's own translated code runs beside these, and has state of its own. So a function here does one of three
// things with a state, and never makes a second one that could go another way:
//   it works on the pair's: _errno (the word in the pair's data of a thread), _lock and _unlock (the pair's critical
//     sections), __dllonexit (its caller's list), __getmainargs (the exported __argc and __argv);
//   it answers what can't change: getenv and __getmainargs' environment (nothing the pair exports to the game changes
//     it after the start), setlocale, localeconv and ___mb_cur_max_func while the locale is "C" (win32_crt.c watches
//     it), strerror, __sys_nerr;
//   there is none: _initterm, _initterm_e, clock (but for the time it counts from), system, _clearfp.
// _beginthreadex makes a thread as CreateThread does. The pair makes its data of a thread when its code first asks for
// it, as for any thread it didn't make, and its own _endthreadex, which every thread here ends with, frees it.
//
// What stays the pair's, as its own code reads or changes the same state: _onexit, _cexit, exit and _exit (its exit
// list, which its DllMain runs too; its streams' and its DLL's end), _endthreadex (its data of a thread), signal (its
// table, which its _XcptFilter and abort read), __set_app_type and _amsg_exit (how it shows a runtime error, as
// _purecall does), __setusermatherr (its math functions call it), _configthreadlocale (its setlocale reads it).
//
// The rules are msvcr100's, by Microsoft's documentation and what its functions answer (win-x86/crt/tests, pair_probe's
// "start-up" and start_probe.c). A call it would take to its invalid parameter handler goes to the export as it came.
//
// LP_NATIVE_START=0: the exports run translated; =check: those that can be asked twice are, and what differs is logged.
// On Apple's systems they run translated until somebody has run these there: LP_NATIVE_START=1 turns them on.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "rc32.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

static int checking;
static void check(rc_ctx *c, w32_crt_fn *f);

// START_FN(name, result) { body }: 1 when it has answered (w32_crt_i), 0 when the export is to. result, for the check:
// 'i' a number, 's' a text, 'n' the address of a number, 'l' of the locale's numbers, 'c' a time in ms; 0: it isn't
// asked twice
#define START_FN(name_, result_)                                                        \
  static int n_##name_(rc_ctx *c);                                                      \
  static void x_##name_(rc_ctx *c);                                                     \
  static w32_crt_fn f_##name_ = {#name_, n_##name_, 0, result_, x_##name_, 0, 0, 0};    \
  static void x_##name_(rc_ctx *c) {                                                    \
    if (__builtin_expect(checking, 0) && f_##name_.result) {                            \
      check(c, &f_##name_);                                                             \
      return;                                                                           \
    }                                                                                   \
    W32_CRT_IN();                                                                       \
    if (n_##name_(c)) {                                                                 \
      W32_CRT_OUT();                                                                    \
      w32_crt_ret(c);                                                                   \
    } else {                                                                            \
      w32_crt_leave(c, &f_##name_);                                                     \
    }                                                                                   \
  }                                                                                     \
  static int n_##name_(rc_ctx *c)

// The call made by the translated export inside a native one, which takes the return address after it
static void by_crt(rc_ctx *c, w32_crt_fn *f) {
  w32_crt_translated(c, f);
  c->r[4] = (uint32_t)(c->r[4] - 4);
}

// Guest memory for good, once: *at, or what make() gives it
static uint32_t once(uint32_t *at, uint32_t (*make)(void)) {
  uint32_t g = __atomic_load_n(at, __ATOMIC_ACQUIRE), none = 0;
  if (g || !(g = make())) return g;
  return __atomic_compare_exchange_n(at, &none, g, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ? g : none;
}

// --- errno ------------------------------------------------------------------------------------------
// The address of the pair's own, asked of it once a thread (it stays where it is as long as the thread runs)
START_FN(_errno, 0) {
  static __thread uint32_t at;
  if (!at) by_crt(c, &f__errno), at = (uint32_t)c->r[0];
  return w32_crt_i(c, at);
}

// --- the texts of errors ------------------------------------------------------------------------------
#define NERR 43
static const char *const errors[NERR] = {
    "No error", "Operation not permitted", "No such file or directory", "No such process", "Interrupted function call",
    "Input/output error", "No such device or address", "Arg list too long", "Exec format error", "Bad file descriptor",
    "No child processes", "Resource temporarily unavailable", "Not enough space", "Permission denied", "Bad address", 0,
    "Resource device", "File exists", "Improper link", "No such device", "Not a directory", "Is a directory",
    "Invalid argument", "Too many open files in system", "Too many open files", "Inappropriate I/O control operation",
    0, "File too large", "No space left on device", "Invalid seek", "Read-only file system", "Too many links",
    "Broken pipe", "Domain error", "Result too large", 0, "Resource deadlock avoided", 0, "Filename too long", "No locks available",
    "Function not implemented", "Directory not empty", "Illegal byte sequence"};
START_FN(strerror, 's') {  // msvcr100 copies the text to a place of the thread's; here each has its own, for good
  uint32_t e = A(0);
  return w32_crt_i(c, w32_gstr(e < NERR && errors[e] ? errors[e] : "Unknown error"));
}
static uint32_t make_nerr(void) {
  uint32_t g = w32_heap_alloc(4);
  if (g) w32_wr32(g, NERR);
  return g;
}
START_FN(__sys_nerr, 'n') {
  static uint32_t at;
  return w32_crt_i(c, once(&at, make_nerr));
}

// --- the locale, "C" ------------------------------------------------------------------------------------
START_FN(setlocale, 's') {  // asked for, or set to what it is; any other is the CRT's, and win32_crt.c's to know of
  uint32_t l = A(1);
  if (w32_crt_c_locale() && A(0) <= 5 && (!l || !strcmp(w32_crt_s(l), "C"))) return w32_crt_i(c, w32_gstr("C"));
  w32_crt_locale_call(c);
  return 0;
}
// struct lconv: ten texts, eight numbers of a byte (127: none), and eight of the texts wide
static uint32_t make_lconv(void) {
  uint32_t g = w32_heap_alloc(48 + 32 + 4), wide = g + 80;
  if (!g) return 0;
  for (uint32_t k = 0; k < 10; k++) w32_wr32(g + 4 * k, w32_gstr(k ? "" : "."));
  memset(RC32_H(g + 40), 127, 8);
  w32_wr32(wide, '.');  // L".", and L"" after its first character
  for (uint32_t k = 0; k < 8; k++) w32_wr32(g + 48 + 4 * k, k ? wide + 2 : wide);
  return g;
}
START_FN(localeconv, 'l') {
  static uint32_t at;
  return w32_crt_c_locale() && w32_crt_i(c, once(&at, make_lconv));
}
START_FN(___mb_cur_max_func, 'i') { return w32_crt_c_locale() && w32_crt_i(c, 1); }

// --- the environment, the command line --------------------------------------------------------------------
// The environment as the program starts with it, in the guest's memory: what the pair copies in its DllMain. The game
// has no _putenv, and getenv doesn't see what SetEnvironmentVariable does after
#define MAXENV 64
static uint32_t env[MAXENV];  // "NAME=value"
static int nenv;
static void env_copy(void) {
  const char *e;
  nenv = 0;
  for (int k = 0; nenv < MAXENV - 1 && (e = w32_env_nth(k)); k++)
    if (*e != '=') env[nenv++] = w32_gstr(e);
}
START_FN(getenv, 's') {
  if (!A(0)) return 0;
  const char *name = w32_crt_s(A(0));
  size_t n = strlen(name);
  if (n > 1000) return 0;
  for (int k = 0; k < nenv && n; k++) {
    const char *e = w32_crt_s(env[k]);
    if (!strncasecmp(e, name, n) && e[n] == '=') return w32_crt_i(c, env[k] + (uint32_t)n + 1);
  }
  return w32_crt_i(c, 0);
}

// The command line's arguments: its first, the program, ends at a blank outside quotes. In the others 2n backslashes
// before a quote are n, and one more than that n and a quote; two quotes in a row within quotes are one, and those go on.
// Into p, each with its 0; the bytes, and in *count how many arguments
static size_t arguments(const char *s, char *p, int *count) {
  char *p0 = p;
  int quoted = 0, n = 1;
  for (; *s && (quoted || (*s != ' ' && *s != '\t')); s++)
    if (*s == '"') quoted = !quoted;
    else *p++ = *s;
  *p++ = 0;
  for (;;) {
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) break;
    for (quoted = 0; *s && (quoted || (*s != ' ' && *s != '\t'));) {
      size_t slashes = strspn(s, "\\");
      if (s[slashes] == '"') {
        memset(p, '\\', slashes / 2), p += slashes / 2;
        s += slashes + 1;
        if (slashes & 1) *p++ = '"';
        else if (quoted && *s == '"') *p++ = *s++;
        else quoted = !quoted;
      } else if (slashes) {
        memset(p, '\\', slashes), p += slashes, s += slashes;
      } else {
        *p++ = *s++;
      }
    }
    *p++ = 0, n++;
  }
  *count = n;
  return (size_t)(p - p0);
}
static uint32_t export_at(const char *name) { return rc32_image_export(rc32_image_base("msvcr100.dll"), name); }
START_FN(__getmainargs, 0) {  // (argc, argv, environment, wildcards, start-up: its first word is _set_new_mode's)
  uint32_t line = w32_rd32(export_at("_acmdln")), argc = export_at("__argc"), argv = export_at("__argv");
  if (!A(0) || !A(1) || !A(2) || !line || !argc || !argv) return 0;
  if (A(4) && w32_rd32(A(4))) {
    if (!w32_crt_own) return 0;
    uint32_t mode = w32_rd32(A(4));
    w32_guest_call(c, export_at("_set_new_mode"), W32_CDECL, 0, &mode, 1, 0);
  }
  const char *s = w32_crt_s(line);
  size_t n = strlen(s);
  // (our own pair leaves a * and a ? as they are)
  if (!w32_crt_own && (!n || *s == ' ' || *s == '\t' || n > 60000 || (A(3) && strpbrk(s, "*?")))) return 0;
  char *t = malloc(n + 2);
  int count = 0;
  size_t bytes = t ? arguments(s, t, &count) : 0;
  uint32_t words = 4 * (uint32_t)(count + 1), g = bytes ? w32_heap_get(words + (uint32_t)bytes, 0) : 0;
  uint32_t e = g ? w32_heap_get(4 * (uint32_t)(nenv + 1), 0) : 0;
  if (e) {
    memcpy(RC32_H(g + words), t, bytes);
    uint32_t at = g + words;
    for (int k = 0; k < count; k++, at += (uint32_t)strlen(w32_crt_s(at)) + 1) w32_wr32(g + 4 * (uint32_t)k, at);
    w32_wr32(g + words - 4, 0);
    for (int k = 0; k <= nenv; k++) w32_wr32(e + 4 * (uint32_t)k, k < nenv ? env[k] : 0);
    w32_wr32(argc, (uint32_t)count), w32_wr32(argv, g);
    w32_wr32(A(0), (uint32_t)count), w32_wr32(A(1), g), w32_wr32(A(2), e);
  } else if (g) {
    w32_heap_free(g);
  }
  free(t);
  return e && w32_crt_i(c, 0);
}

// No other program is started (the seam refuses CreateProcess): msvcr100's answer where there is no command interpreter
START_FN(system, 'i') {
  if (!A(0)) return w32_crt_i(c, 0);
  fprintf(stderr, "lp: system(\"%.200s\") refused\n", w32_crt_s(A(0)));
  w32_crt_errno(c, 2);  // ENOENT
  return w32_crt_i(c, 0xffffffffu);
}

// --- lists of functions --------------------------------------------------------------------------------
// The initializers from a to b, a 0 left out; with stop, up to the first that answers something, which is the result
static uint32_t each(rc_ctx *c, uint32_t a, uint32_t b, int stop) {
  for (uint32_t fn, r; a < b; a += 4)
    if ((fn = w32_rd32(a)) && (r = w32_guest_call(c, fn, W32_CDECL, 0, 0, 0, 0)) && stop) return r;
  return 0;
}
START_FN(_initterm, 0) { each(c, A(0), A(1), 0); return 1; }
START_FN(_initterm_e, 0) { return w32_crt_i(c, each(c, A(0), A(1), 1)); }

// --- locks ------------------------------------------------------------------------------------------------
// The pair has a critical section for each number, made when it is first asked for. That call is the pair's, and
// tells which it is (w32_cs_last, the last one the thread entered); the others go to it at once
#define LOCKS 64
static uint32_t lock_at[LOCKS];
START_FN(_lock, 0) {
  uint32_t n = A(0), cs = n < LOCKS ? __atomic_load_n(&lock_at[n], __ATOMIC_ACQUIRE) : 0;
  if (cs) {
    w32_cs_enter(c, cs);
    return 1;
  }
  w32_cs_last = 0;
  by_crt(c, &f__lock);
  if (n < LOCKS && w32_cs_last) __atomic_store_n(&lock_at[n], w32_cs_last, __ATOMIC_RELEASE);
  return 1;
}
START_FN(_unlock, 0) {
  uint32_t n = A(0), cs = n < LOCKS ? __atomic_load_n(&lock_at[n], __ATOMIC_ACQUIRE) : 0;
  if (cs) w32_cs_leave(cs);
  return cs != 0;
}

// A DLL's exit list, in a block of the heap that is the DLL's own (*begin to *end): one more at its end, and twice the
// room when there is none, but 2 KB more at most. Its caller holds the exit lists' lock (_lock(8)), as msvcr100 does in
// here
START_FN(__dllonexit, 0) {  // (function, &begin, &end)
  uint32_t begin = A(1) ? w32_rd32(A(1)) : 0, end = A(2) ? w32_rd32(A(2)) : 0;
  uint32_t cs = __atomic_load_n(&lock_at[8], __ATOMIC_ACQUIRE);
  if (!begin || end < begin || !cs) return 0;
  w32_cs_enter(c, cs);
  begin = w32_rd32(A(1)), end = w32_rd32(A(2));
  uint32_t used = end - begin, room = w32_heap_size(begin), more = room < 2048 ? room : 2048, at = begin;
  if (room == 0xffffffffu || used + 4 > room + more) at = 0;  // no block of the heap, or one of no room
  else if (used + 4 > room) at = w32_heap_realloc(begin, room + more, 0, 0);
  if (at) w32_wr32(at + used, A(0)), w32_wr32(A(1), at), w32_wr32(A(2), at + used + 4);
  w32_cs_leave(cs);
  return at && w32_crt_i(c, A(0));
}

// --- threads ------------------------------------------------------------------------------------------------
// The function of an export of the pair, called with n words
static uint32_t ask(rc_ctx *c, const char *name, const uint32_t *a, int n) {
  return w32_guest_call(c, export_at(name), W32_CDECL, 0, a, n, 0);
}
// The frame of exception handling that a thread has around its function: an exception nothing takes goes to the pair's
// _XcptFilter (signal's functions, and then UnhandledExceptionFilter). (record, frame, context, dispatcher), cdecl
static void on_exception(rc_ctx *c) {
  uint32_t rec = A(0), r = 1;  // ExceptionContinueSearch
  if (!(w32_rd32(rec + 4) & 6)) {  // not as frames are taken down
    uint32_t p = (uint32_t)c->r[4] - 16, code = w32_rd32(rec), esp = (uint32_t)c->r[4];
    w32_wr32(p, rec), w32_wr32(p + 4, A(2));  // EXCEPTION_POINTERS
    c->r[4] = p;
    int32_t say = (int32_t)ask(c, "_XcptFilter", (uint32_t[]){code, p}, 2);
    if (say > 0) ask(c, "_exit", &code, 1);
    c->r[4] = esp;
    if (say < 0) r = 0;  // ExceptionContinueExecution
  }
  w32_crt_i(c, r);
  w32_crt_ret(c);
}
static uint32_t handler_cell(void) { return w32_hostfn_direct("a thread's frame", on_exception); }
static uint32_t handler_at, starter_at;
// A thread of _beginthreadex: its one argument is a block with the function and the function's argument
static void thread_starts(rc_ctx *c) {
  uint32_t block = A(0), fn = w32_rd32(block), arg = w32_rd32(block + 4), node = ((uint32_t)c->r[4] - 32) & ~15u;
  w32_heap_free(block);
  w32_wr32(node, *w32_teb(c, RC32_TEB_SEH)), w32_wr32(node + 4, once(&handler_at, handler_cell));
  *w32_teb(c, RC32_TEB_SEH) = node;
  c->r[4] = node;
  uint32_t code = w32_guest_call(c, fn, W32_STDCALL, 0, &arg, 1, 0);
  ask(c, "_endthreadex", &code, 1);  // frees what the pair has of the thread, and ends it: it doesn't come back
  rc_fail("w32: _endthreadex came back", code);
}
static uint32_t starter_cell(void) { return w32_hostfn_direct("a thread of _beginthreadex", thread_starts); }
START_FN(_beginthreadex, 0) {  // (security, stack, function, argument, flags, &id)
  uint32_t start = once(&starter_at, starter_cell), block = 0;
  if (A(2) && start && w32_crt_c_locale()) block = w32_heap_get(8, 0);
  if (!block) return 0;
  static rc_fn create;
  if (!create) create = w32_import("kernel32.dll!CreateThread");
  w32_wr32(block, A(2)), w32_wr32(block + 4, A(3));
  uint32_t esp = (uint32_t)c->r[4], a[6] = {A(0), A(1), start, block, A(4), A(5)};
  memcpy(RC32_H(esp - 24), a, 24);
  c->r[4] = esp - 24;
  create(c);
  c->r[4] = esp;
  if (!c->r[0]) w32_heap_free(block);  // the pair tries again, and sets errno
  return c->r[0] != 0;
}

// --- the clock, the floating point status --------------------------------------------------------------------
static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
// ms since the pair's DllMain noted the time, by the clock it reads (GetSystemTimeAsFileTime's). When that was, an
// answer of its own tells: the first that came at once. (One that took longer, the thread off its processor or the
// clock set meanwhile, would put every later answer that far out)
START_FN(clock, 'c') {
  static int64_t started;
  int64_t now = now_ms(), since = __atomic_load_n(&started, __ATOMIC_RELAXED);
  if (since) return w32_crt_i(c, (uint32_t)(now - since));
  by_crt(c, &f_clock);
  if ((uint64_t)(now_ms() - now) <= 1) __atomic_store_n(&started, now - (int32_t)c->r[0], __ATOMIC_RELAXED);
  return 1;
}
// The runtime's floating point sets no exception's bit (rc32_x87.h). One that something put there is the CRT's to tell
START_FN(_clearfp, 'i') { return !((c->fpu.sw & 0xff) | (c->mxcsr & 0x3f)) && w32_crt_i(c, 0); }

// --- all of them -----------------------------------------------------------------------------------------------
static w32_crt_fn *const all[] = {
    CRT_ROW(_errno), CRT_ROW(strerror), CRT_ROW(__sys_nerr), CRT_ROW(setlocale), CRT_ROW(localeconv),
    CRT_ROW(___mb_cur_max_func), CRT_ROW(getenv), CRT_ROW(__getmainargs), CRT_ROW(system), CRT_ROW(_initterm),
    CRT_ROW(_initterm_e), CRT_ROW(_lock), CRT_ROW(_unlock), CRT_ROW(__dllonexit), CRT_ROW(_beginthreadex),
    CRT_ROW(clock), CRT_ROW(_clearfp), 0};
w32_crt_fn *w32_crtstart_nth(int k) { return k >= 0 && k < (int)(sizeof all / sizeof all[0]) ? all[k] : 0; }

int w32_crtstart_register(const rc32_module *msvcr100) {
  const char *e = getenv("LP_NATIVE_START");
#ifdef __APPLE__
  int on = e && *e && *e != '0';  // not run on a Mac yet
#else
  int on = !e || *e != '0';
#endif
  if (!on) {
    fprintf(stderr, "lp: msvcr100's start-up functions run translated (LP_NATIVE_START)\n");
    return 0;
  }
  checking = e && !strcmp(e, "check");
  if (checking) fprintf(stderr, "lp: LP_NATIVE_START=check: the translated functions are asked beside these\n");
  w32_crt_watch(msvcr100);
  env_copy();
  int n = 0;
  for (int k = 0; all[k]; k++) n += !rc32_override_add("msvcr100.dll", all[k]->name, all[k]->entry);
  return n;
}

// --- the check ------------------------------------------------------------------------------------------------
static int same_text(uint32_t a, uint32_t b) { return a && b ? !strcmp(w32_crt_s(a), w32_crt_s(b)) : a == b; }
static int same(char kind, uint32_t a, uint32_t b) {
  if (kind == 's') return same_text(a, b);
  if (kind == 'n') return w32_rd32(a) == w32_rd32(b);
  if (kind == 'c') return a - b + 50 < 100;
  if (kind != 'l') return a == b;
  int r = !memcmp(RC32_H(a + 40), RC32_H(b + 40), 8);
  for (uint32_t k = 0; k < 10; k++) r &= same_text(w32_rd32(a + 4 * k), w32_rd32(b + 4 * k));
  for (uint32_t k = 48; k < 80; k += 4) r &= !memcmp(RC32_H(w32_rd32(a + k)), RC32_H(w32_rd32(b + k)), k == 48 ? 4 : 2);
  return r;
}
// The call made natively, then by the pair, whose answer stands
static void check(rc_ctx *c, w32_crt_fn *f) {
  static long bad;
  uint32_t a0 = A(0);
  rc_ctx before = *c;
  int r = f->native(c);
  uint32_t v = (uint32_t)c->r[0];
  *c = before;
  w32_crt_translated(c, f);
  __atomic_fetch_add(r ? &f->calls : &f->passed, 1, __ATOMIC_RELAXED);
  if (!r || same(f->result, v, (uint32_t)c->r[0]) || __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED) > 50) return;
  int text = f->result == 's';
  fprintf(stderr, "lp: LP_NATIVE_START=check: %s(0x%x): 0x%x \"%s\", the CRT's 0x%x \"%s\"\n", f->name, a0, v,
          text && v ? w32_crt_s(v) : "", (uint32_t)c->r[0], text && c->r[0] ? w32_crt_s((uint32_t)c->r[0]) : "");
}
