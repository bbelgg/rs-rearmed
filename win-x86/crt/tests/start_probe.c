// pair_probe's part for msvcr100's native start-up functions (win-x86/shims/win32_crtstart.c) against the translated
// exports they replace: the same calls made by both, over made-up environments' names, command lines, lists of functions,
// exit lists and wide texts, and what they answer, the registers a caller relies on and the memory they write compared.
// Then both at once on what they share: _lock's locks taken by one side and the other on several threads, a list that both
// lengthen, threads made by both, and what is left in the heap after them. -bench: ns a call, translated and native.
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc32.h"
#include "win32_crt.h"
#include "win32_shims.h"

int crt_start_probe(rc_ctx *c, int verbose, int bench);
rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c

#define SENT 0xfffffff0u  // the return address the calls below push

static long fails, compared;
#define FAIL(...) \
  do { \
    if (__atomic_fetch_add(&fails, 1, __ATOMIC_RELAXED) < 20) \
      fprintf(stderr, "FAIL start: " __VA_ARGS__), fputc('\n', stderr); \
  } while (0)
#define SAME(is, ...) do { __atomic_fetch_add(&compared, 1, __ATOMIC_RELAXED); if (!(is)) FAIL(__VA_ARGS__); } while (0)
#define T(g) ((char *)RC32_H(g))

static uint32_t crt;
static int microsofts;  // the pair is Microsoft's: its texts and its lists' room are what the native ones are to have
// The export by one side (0 translated, 1 native), cdecl, with its return address at esp
static uint32_t by(rc_ctx *c, int side, const char *name, int n, const uint32_t *a) {
  static __thread struct { const char *name; rc_fn fn[2]; } seen[64];
  int k = 0;
  while (seen[k].name && seen[k].name != name) k++;
  if (!seen[k].name) {
    seen[k].name = name;
    seen[k].fn[0] = rc32_image_translated("msvcr100.dll", name);
    seen[k].fn[1] = rc32_lookup(rc32_image_export(crt, name));
  }
  uint32_t esp = (uint32_t)c->r[4], sp = esp - 4 * (uint32_t)n - 4;
  memcpy(RC32_H(sp + 4), a, 4 * (size_t)n);
  w32_wr32(sp, SENT);
  c->r[4] = sp;
  c->r[3] = 0x33333333, c->r[5] = 0x55555555, c->r[6] = 0x66666666, c->r[7] = 0x77777777;
  uint8_t top = c->fpu.top, tag = c->fpu.tag;
  uint16_t cw = c->fpu.cw;
  uint32_t seh = *w32_teb(c, RC32_TEB_SEH);
  seen[k].fn[side](c);
  if (c->ret_to != SENT || (uint32_t)c->r[4] != sp + 4 || (uint32_t)c->r[3] != 0x33333333 ||
      (uint32_t)c->r[5] != 0x55555555 || (uint32_t)c->r[6] != 0x66666666 || (uint32_t)c->r[7] != 0x77777777 || top != c->fpu.top || tag != c->fpu.tag ||
      cw != c->fpu.cw || seh != *w32_teb(c, RC32_TEB_SEH))
    FAIL("%s by %s: the registers after it", name, side ? "ours" : "msvcr100's");
  c->r[4] = esp;
  return (uint32_t)c->r[0];
}
#define BY(side, name, ...) by(c, side, name, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4), (uint32_t[]){__VA_ARGS__})
#define BY0(side, name) by(c, side, name, 0, 0)

static uint32_t rnd(uint32_t *s) {
  *s ^= *s << 13, *s ^= *s >> 17, *s ^= *s << 5;
  return *s;
}
static int text_same(uint32_t a, uint32_t b) { return a && b ? !strcmp(T(a), T(b)) : a == b; }
static const char *text(uint32_t g) { return g ? T(g) : "(none)"; }

// --- what doesn't change: errno's place, the texts of errors, the locale, the environment, the clock
static void constants(rc_ctx *c, uint32_t *s) {
  uint32_t e = BY0(0, "_errno");
  SAME(e == BY0(1, "_errno") && e == BY0(1, "_errno"), "_errno: another place");
  for (int k = -3; k < 60 && microsofts; k++) {
    uint32_t a = BY(0, "strerror", (uint32_t)k), b = BY(1, "strerror", (uint32_t)k);
    SAME(text_same(a, b), "strerror(%d): \"%s\", msvcr100's \"%s\"", k, text(b), text(a));
  }
  SAME(w32_rd32(BY0(0, "__sys_nerr")) == w32_rd32(BY0(1, "__sys_nerr")), "__sys_nerr");
  for (uint32_t k = 0; k <= 5; k++)
    for (int of = 0; of < 2; of++) {
      uint32_t l = of ? w32_gstr("C") : 0, a = BY(0, "setlocale", k, l), b = BY(1, "setlocale", k, l);
      SAME(text_same(a, b), "setlocale(%u, %s)", k, text(l));
    }
  SAME(BY0(0, "___mb_cur_max_func") == BY0(1, "___mb_cur_max_func"), "___mb_cur_max_func");
  uint32_t l = BY0(0, "localeconv"), m = BY0(1, "localeconv");
  for (uint32_t k = 0; k < 10; k++) SAME(text_same(w32_rd32(l + 4 * k), w32_rd32(m + 4 * k)), "localeconv: text %u", k);
  SAME(!memcmp(T(l + 40), T(m + 40), 8), "localeconv: the numbers");
  for (uint32_t k = 48; k < 80; k += 4)
    SAME(!memcmp(T(w32_rd32(l + k)), T(w32_rd32(m + k)), k == 48 ? 4 : 2), "localeconv: at %u", k);
  SAME(BY0(0, "_clearfp") == BY0(1, "_clearfp"), "_clearfp");
  for (int k = 0; k < 200; k++) {
    uint32_t a = BY0(0, "clock"), b = BY0(1, "clock"), d = BY0(0, "clock");
    SAME(b + 2 >= a && b <= d + 2, "clock: %u between %u and %u", b, a, d);
  }
  static const char *const names[] = {
      "SystemRoot", "windir", "SystemDrive", "OS", "USERNAME", "USERPROFILE", "HOMEDRIVE", "HOMEPATH", "APPDATA", "LOCALAPPDATA",
      "TEMP", "TMP", "PROGRAMFILES", "COMPUTERNAME", "LUA_PATH", "PATH"};
  uint32_t g = w32_heap_alloc(64);
  for (int k = 0; k < 4000; k++) {
    char *t = T(g);
    strcpy(t, names[rnd(s) % 16]);
    for (char *p = t; *p; p++)
      if (rnd(s) % 3 == 0 && (*p | 32) >= 'a' && (*p | 32) <= 'z') *p ^= 32;
    uint32_t n = (uint32_t)strlen(t), how = rnd(s) % 8;
    if (how == 1) t[n - 1] = 0;
    else if (how == 2) t[n] = "X= _"[rnd(s) % 4], t[n + 1] = 0;
    else if (how == 3) t[rnd(s) % n] = (char)rnd(s);
    uint32_t a = BY(0, "getenv", g), b = BY(1, "getenv", g);
    SAME(text_same(a, b), "getenv(\"%s\"): \"%s\", msvcr100's \"%s\"", t, text(b), text(a));
  }
}

// --- lists of functions: which ran, in their order
static uint32_t ran[256];
static int nran;
static uint32_t answers[8];
#define RAN(k) \
  static uint64_t ran_##k(rc_ctx *c, uint32_t self, const uint32_t *a) { return ran[nran++ & 255] = k, answers[k]; }
RAN(0) RAN(1) RAN(2) RAN(3) RAN(4) RAN(5) RAN(6) RAN(7)
static void lists(rc_ctx *c, uint32_t *s) {
  static const w32_hostfn fn[8] = {ran_0, ran_1, ran_2, ran_3, ran_4, ran_5, ran_6, ran_7};
  uint32_t cells[8], at = w32_heap_alloc(4 * 70);
  for (int k = 0; k < 8; k++) cells[k] = w32_hostfn_new("one of a list", W32_CDECL, 0, fn[k], 0);
  for (int round = 0; round < 1500; round++) {
    uint32_t n = rnd(s) % 8 ? rnd(s) % 12 : rnd(s) % 64;
    for (uint32_t k = 0; k < 66; k++) w32_wr32(at + 4 * k, rnd(s) % 3 ? cells[rnd(s) % 8] : 0);
    for (int k = 0; k < 8; k++) answers[k] = rnd(s) % 6 ? 0 : rnd(s);
    for (int e = 0; e < 2; e++) {
      uint32_t was[256], r[2];
      int nwas = 0;
      for (int side = 0; side < 2; side++) {
        nran = 0;
        r[side] = BY(side, e ? "_initterm_e" : "_initterm", at + 4, at + 4 + 4 * n);
        if (!side) memcpy(was, ran, sizeof was), nwas = nran;
      }
      SAME(nwas == nran && !memcmp(was, ran, 4 * (size_t)nran) && (!e || r[0] == r[1]),
           "%s of %u: ran %d and 0x%x, msvcr100's %d and 0x%x", e ? "_initterm_e" : "_initterm", n, nran, r[1], nwas, r[0]);
    }
  }
  w32_heap_free(at);
}
// A DLL's exit list: one by each side, and one that both lengthen
static void exit_lists(rc_ctx *c, uint32_t *s) {
  uint32_t v = w32_heap_alloc(24);
  for (int round = 0; round < 60; round++) {
    uint32_t first = 4u << rnd(s) % 8, n = 1 + rnd(s) % 1500;
    for (uint32_t k = 0; k < 3; k++) {
      uint32_t p = w32_heap_get(first, 0);
      w32_wr32(v + 8 * k, p), w32_wr32(v + 8 * k + 4, p);
    }
    BY(0, "_lock", 8);
    BY(1, "_unlock", 8);
    for (uint32_t k = 0; k < n; k++) {
      uint32_t f = rnd(s) % 9 ? rnd(s) : 0;
      for (uint32_t l = 0; l < 3; l++) {
        int side = l == 2 ? rnd(s) & 1 : (int)l;
        uint32_t r = BY(side, "__dllonexit", f, v + 8 * l, v + 8 * l + 4);
        SAME(r == f, "__dllonexit by %d of list %u: 0x%x of 0x%x", side, l, r, f);
      }
      if (microsofts)
        SAME(w32_heap_size(w32_rd32(v)) == w32_heap_size(w32_rd32(v + 8)), "__dllonexit's room with %u: %u, msvcr100's %u",
             k + 1, w32_heap_size(w32_rd32(v + 8)), w32_heap_size(w32_rd32(v)));
    }
    for (uint32_t k = 0; k < 3; k++)
      SAME(w32_rd32(v + 8 * k + 4) - w32_rd32(v + 8 * k) == 4 * n && !memcmp(T(w32_rd32(v)), T(w32_rd32(v + 8 * k)), 4 * n),
           "__dllonexit: list %u of %u", k, n);
    for (uint32_t k = 0; k < 3; k++) w32_heap_free(w32_rd32(v + 8 * k));
  }
}

// --- the command line. Microsoft's reads it again at each call, Wine's as it starts: of that only the program's own line
static void command_lines(rc_ctx *c, uint32_t *s) {
  uint32_t cell = rc32_image_export(crt, "_acmdln"), argc = rc32_image_export(crt, "__argc");
  uint32_t argv = rc32_image_export(crt, "__argv"), line = w32_rd32(cell), n_args = w32_rd32(argc), args = w32_rd32(argv);
  uint32_t own = w32_heap_alloc(300), out = w32_heap_alloc(32);
  static const char *const bits[] = {"a", "bc", " ", "  ", "\t", "\"", "\\", "\\\\", "\\\"", "x y", "-uplay", "\"a b\"", "C:\\dir\\",
                                     "'", "*", "\\\\\""};
  for (int k = 0; k < (microsofts ? 20000 : 1); k++) {
    char *t = T(own);
    if (k) {
      strcpy(t, rnd(s) & 1 ? "\"C:\\Program Files\\game.exe\"" : "C:\\game.exe");
      for (uint32_t n = rnd(s) % 12; n--;) strcat(t, bits[rnd(s) % 16]);
      w32_wr32(cell, own);
    }
    uint32_t r[2], got[2][5], wild = k % 5 == 4;
    for (int side = 0; side < 2; side++) {
      memset(T(out), 0, 32);
      r[side] = BY(side, "__getmainargs", out, out + 4, out + 8, wild, out + 12);
      for (uint32_t j = 0; j < 3; j++) got[side][j] = w32_rd32(out + 4 * j);
      got[side][3] = w32_rd32(argc), got[side][4] = w32_rd32(argv);
    }
    int good = r[0] == r[1] && got[0][0] == got[1][0] && got[1][3] == got[1][0] && got[1][4] == got[1][1];
    for (uint32_t j = 0; good && j <= got[0][0]; j++)
      good = text_same(w32_rd32(got[0][1] + 4 * j), w32_rd32(got[1][1] + 4 * j));
    SAME(good, "__getmainargs of %s: %u arguments, msvcr100's %u", k ? t : T(line), got[1][0], got[0][0]);
    if (k) continue;
    for (uint32_t j = 0;; j++) {
      uint32_t a = w32_rd32(got[0][2] + 4 * j), b = w32_rd32(got[1][2] + 4 * j);
      SAME(text_same(a, b), "the environment's variable %u: %s, msvcr100's %s", j, text(b), text(a));
      if (!a || !b) break;
    }
  }
  w32_wr32(cell, line), w32_wr32(argc, n_args), w32_wr32(argv, args);
}

// --- swscanf_s, by the check's own comparison (win32_crt.c)
static void scans(rc_ctx *c, uint32_t *s, int wide) {
  w32_crt_fn *f = w32_crt_named(wide ? "swscanf_s" : "sscanf_s");
  uint32_t a[8] = {w32_heap_alloc(400), w32_heap_alloc(200)}, esp = (uint32_t)c->r[4];
  for (uint32_t k = 2; k < 8; k++) a[k] = w32_heap_alloc(16);
  static const char *const conv[] = {"%d", "%x", "%4X", "%u", "%i", "%hu", "%I64d", "%*d", "%f", "%lf", " ", "VID_", ",",
                                     "%3d", "%%", "%8X"};
  long left = 0;
  for (int k = 0; k < 20000; k++) {
    char t[300] = "", fmt[150] = "", why[200] = "";
    for (uint32_t n = 1 + rnd(s) % 6; n--;) {
      const char *d = conv[rnd(s) % 16];
      // (Wine's takes no D for an exponent, and goes past blanks for "%%")
      if (!microsofts && (strchr(d, 'f') || d[1] == '%')) d = "%u";
      strcat(fmt, d);
      char v[40];
      uint32_t x = rnd(s) >> rnd(s) % 32;
      if (*d != '%') snprintf(v, sizeof v, "%s", rnd(s) % 9 ? d : "-");
      else if (d[1] == '%') strcpy(v, "%");
      else if (strchr("xX", d[strlen(d) - 1])) snprintf(v, sizeof v, "%X", x);
      else snprintf(v, sizeof v, strchr(d, 'f') ? "%d.25" : rnd(s) & 1 ? "%d" : "-%d", (int)x);
      if (rnd(s) % 4 == 0) strcat(v, " ");
      if (rnd(s) % 30) strcat(t, v);
    }
    if (rnd(s) % 40 == 0) t[rnd(s) % (strlen(t) + 1)] = 0;
    if (wide) w32_put_wstr(a[0], 200, t), w32_put_wstr(a[1], 100, fmt);
    else strcpy(T(a[0]), t), strcpy(T(a[1]), fmt);
    for (uint32_t j = 2; j < 8; j++) memset(T(a[j]), (int)rnd(s), 16);
    w32_wr32(esp - 36, SENT);
    memcpy(T(esp - 32), a, 32);
    c->r[4] = esp - 36;
    int r = w32_crt_compare(c, f, why, sizeof why);
    c->r[4] = esp;
    if (!r && !microsofts && strstr(why, "result 0x")) r = 1;  // Wine's, where the text ends early
    if (r < 0) left++;
    else SAME(r, "%s(\"%s\", \"%s\"): %s", f->name, t, fmt, why);
  }
  if (left > 9000) FAIL("%s: %ld of 20000 left to msvcr100's", f->name, left);
}

// --- locks and threads, by both sides at once
static uint32_t count_at;
static int broken;
static void *counts(void *arg) {
  rc_ctx *c = rc32_thread_ctx();
  uint32_t s = 99 + 7 * (uint32_t)(uintptr_t)arg;
  for (int k = 0; k < 20000; k++) {
    int in = rnd(&s) & 1, out = rnd(&s) & 1, again = rnd(&s) % 4 == 0;
    BY(in, "_lock", 13);
    if (again) BY(!in, "_lock", 13);
    uint32_t v = w32_rd32(count_at);
    if (__atomic_add_fetch((uint32_t *)RC32_H(count_at + 4), 1, __ATOMIC_SEQ_CST) != 1) broken = 1;
    if (!(k & 127)) sched_yield();
    __atomic_sub_fetch((uint32_t *)RC32_H(count_at + 4), 1, __ATOMIC_SEQ_CST);
    w32_wr32(count_at, v + 1);
    if (again) BY(!out, "_unlock", 13);
    BY(out, "_unlock", 13);
  }
  rc32_thread_end();
  return 0;
}
static void locks(rc_ctx *c) {
  count_at = w32_heap_alloc(8);
  pthread_t t[6];
  for (uintptr_t k = 0; k < 6; k++) pthread_create(&t[k], 0, counts, (void *)k);
  for (int k = 0; k < 6; k++) pthread_join(t[k], 0);
  SAME(w32_rd32(count_at) == 120000 && !broken, "_lock by both sides: %u of 120000", w32_rd32(count_at));
  for (uint32_t n = 0; n < 24; n++) {  // each number's lock is one, whoever takes it
    BY(1, "_lock", n), BY(1, "_unlock", n);
    w32_cs_last = 0, BY(0, "_lock", n);
    uint32_t a = w32_cs_last;
    w32_cs_last = 0, BY(1, "_lock", n);
    SAME(a && a == w32_cs_last && w32_rd32(a + 8) == 2, "_lock(%u): 0x%x, msvcr100's 0x%x", n, w32_cs_last, a);
    BY(0, "_unlock", n), BY(1, "_unlock", n);
    SAME(w32_rd32(a + 8) == 0 && w32_rd32(a + 12) == 0, "_unlock(%u)", n);
  }
}

static int threads_ok;
static uint64_t f_thread(rc_ctx *c, uint32_t self, const uint32_t *a) {
  uint32_t e = BY0(a[0] & 1, "_errno");
  int good = w32_rd32(e) == 0;
  w32_wr32(e, a[0]);
  BY(0, "strerror", 2);  // (the pair's data of the thread, with a block of its own)
  good &= BY0(!(a[0] & 1), "_errno") == e && w32_rd32(e) == a[0];
  __atomic_fetch_add(&threads_ok, good, __ATOMIC_SEQ_CST);
  if (a[0] % 3 == 0) w32_guest_call(c, rc32_image_export(crt, "_endthreadex"), W32_CDECL, 0, a, 1, 0);
  return a[0];
}
static void windows(rc_ctx *c, const char *name, int n, const uint32_t *a) {  // a function of kernel32
  uint32_t esp = (uint32_t)c->r[4];
  memcpy(T(esp - 4 * (uint32_t)n), a, 4 * (size_t)n);
  c->r[4] = esp - 4 * (uint32_t)n;
  w32_import(name)(c);
  c->r[4] = esp;
}
static uint64_t some_threads(rc_ctx *c, int side, int n) {  // what the heap has taken after them
  uint32_t fn = w32_hostfn_new("a thread of start_probe", W32_STDCALL, 1, f_thread, 0), out = w32_heap_alloc(8), h[8];
  for (int k = 0; k < n; k += 8) {
    for (uint32_t j = 0; j < 8; j++) {
      w32_wr32(out, 0);
      h[j] = BY(side, "_beginthreadex", 0, 0, fn, (uint32_t)k + j, 0, j & 1 ? out : 0);
      SAME(h[j] && !(j & 1) == !w32_rd32(out), "_beginthreadex by %d: 0x%x, id 0x%x", side, h[j], w32_rd32(out));
    }
    for (uint32_t j = 0; j < 8; j++) {
      windows(c, "kernel32.dll!WaitForSingleObject", 2, (uint32_t[]){h[j], 20000});
      windows(c, "kernel32.dll!GetExitCodeThread", 2, (uint32_t[]){h[j], out});
      windows(c, "kernel32.dll!CloseHandle", 1, (uint32_t[]){h[j]});
      SAME(w32_rd32(out) == (uint32_t)k + j, "a thread by %d ended with %u, not %u", side, w32_rd32(out), (uint32_t)k + j);
    }
  }
  w32_heap_free(out);
  return w32_heap_taken();
}
static void threads(rc_ctx *c) {
  some_threads(c, 0, 400), some_threads(c, 1, 400);
  uint64_t a = some_threads(c, 0, 8), b = some_threads(c, 1, 1600);
  SAME(b - a < 65536, "1600 threads left %llu bytes in the heap", (unsigned long long)(b - a));
  SAME(threads_ok == 2408, "threads with their own errno: %d of 2408", threads_ok);
}

// An access violation in a thread, which nothing in it takes: signal's function for it has it, and the thread goes on. (So
// with Microsoft's too; Wine's _beginthreadex has no frame around a thread)
static int signalled;
static uint64_t f_signal(rc_ctx *c, uint32_t self, const uint32_t *a) { return signalled += a[0] == 11, 0; }
static uint64_t f_raises(rc_ctx *c, uint32_t self, const uint32_t *a) {
  static uint32_t to;
  if (!to) to = w32_hostfn_new("signal's function", W32_CDECL, 1, f_signal, 0);
  BY(0, "signal", 11, to);
  windows(c, "kernel32.dll!RaiseException", 4, (uint32_t[]){0xc0000005u, 0, 0, 0});
  return 0x66;
}
static void exceptions(rc_ctx *c) {
  uint32_t fn = w32_hostfn_new("a thread that raises", W32_STDCALL, 1, f_raises, 0), out = w32_heap_alloc(4);
  for (int side = !microsofts; side < 2; side++) {
    signalled = 0;
    uint32_t h = BY(side, "_beginthreadex", 0, 0, fn, 0, 0, 0);
    windows(c, "kernel32.dll!WaitForSingleObject", 2, (uint32_t[]){h, 20000});
    windows(c, "kernel32.dll!GetExitCodeThread", 2, (uint32_t[]){h, out});
    SAME(signalled == 1 && w32_rd32(out) == 0x66, "an exception in a thread by %d: signal's function ran %d times, then %x",
         side, signalled, w32_rd32(out));
  }
}

// A cell of w32_hostfn_direct, which the start of a thread and its frame's handler are: run however it is called
static int direct_ran;
static void direct(rc_ctx *c) {
  direct_ran++;
  c->r[0] = A(0) + 1;
  w32_crt_ret(c);
}
static void direct_cells(rc_ctx *c) {
  uint32_t g = w32_hostfn_direct("a cell of start_probe", direct), a = 41;
  SAME(w32_guest_call(c, g, W32_CDECL, 0, &a, 1, 0) == 42 && direct_ran == 1, "w32_guest_call of a direct cell: ran %d times", direct_ran);
  SAME(rc32_call(c, g, &a, 1, 0, 0, 0) == 42 && direct_ran == 2, "rc32_call of a direct cell: ran %d times", direct_ran);
}

static void timed(rc_ctx *c) {
  uint32_t os = w32_gstr("SystemRoot"), list = w32_heap_alloc(16), out = w32_heap_alloc(16);
  uint32_t vid = w32_heap_alloc(64), format = w32_heap_alloc(32);
  w32_put_wstr(vid, 32, "VID_045E&PID_028E"), w32_put_wstr(format, 16, "VID_%4X");
  static const char *const names[] = {"_errno", "getenv", "strerror", "localeconv", "_lock", "clock", "_initterm", "swscanf_s",
                                      "__dllonexit"};
  for (int f = 0; f < 9; f++) {
    double ns[2];
    for (int side = 0; side < 2; side++) {
      struct timespec t0, t1;
      if (f == 8) w32_wr32(out, w32_heap_get(128, 0)), w32_wr32(out + 4, w32_rd32(out));
      clock_gettime(CLOCK_MONOTONIC, &t0);
      for (int k = 0; k < 50000; k++) {
        if (f == 1) BY(side, names[f], os);
        else if (f == 2) BY(side, names[f], 2);
        else if (f == 4) BY(side, "_lock", 8), BY(side, "_unlock", 8);
        else if (f == 6) BY(side, names[f], list, list + 16);
        else if (f == 7) BY(side, names[f], vid, format, out);
        else if (f == 8) BY(side, names[f], 0x1000, out, out + 4);
        else BY0(side, names[f]);
      }
      clock_gettime(CLOCK_MONOTONIC, &t1);
      ns[side] = ((double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec)) / 50000;
    }
    fprintf(stderr, "bench start: %s: %.0f ns translated, %.0f native\n", f == 4 ? "_lock and _unlock" : names[f], ns[0], ns[1]);
  }
}

int crt_start_probe(rc_ctx *c, int verbose, int bench) {
  w32_crt_fn *f;
  crt = rc32_image_base("msvcr100.dll");
  for (int k = 0; (f = w32_crtstart_nth(k)); k++)
    if (rc32_lookup(rc32_image_export(crt, f->name)) != f->entry) {
      fprintf(stderr, "FAIL start: %s is not overridden (LP_NATIVE_START)\n", f->name);
      return 1;
    }
  uint32_t s = 20251225;
  microsofts = !strcmp(T(BY(0, "strerror", 0)), "No error");
  constants(c, &s);
  lists(c, &s);
  exit_lists(c, &s);
  command_lines(c, &s);
  scans(c, &s, 0), scans(c, &s, 1);
  locks(c);
  threads(c);
  exceptions(c);
  direct_cells(c);
  if (bench) timed(c);
  if (verbose || fails) fprintf(stderr, "start: %ld answers compared, %ld differ\n", compared, fails);
  return fails != 0;
}
