// What the two C runtime DLLs answer the game with, msvcr100 and msvcp100, translated: Wine's (win-x86/crt/wine) or
// Microsoft's, over the Windows layer the game has (win-x86/shims), without the game. Each line this program says is
// compared with what it said of Microsoft's pair, once, on a copy a user has (pair_answers.txt, pair.py).
//
//   pair_probe CRT [cases.dll] [-native]
//   pair_probe own ...
//   pair_probe CRT -streams
//   pair_probe CRT -left [types.txt]
//   pair_probe CRT -purecall
//   pair_probe CRT cases.dll [-native] -ends 1..13 | -bench
//
// CRT: a folder with msvcr100.dll and msvcp100.dll, the ones whose translations are linked in; with lp-crt.o the two that
// are in it are taken (win-x86/crt/wine/lp_crt.c), as in the game. cases.dll: the C++ cases
// (pair_cases.cpp), when their translation is. A program that is linked without a pair has our own (win32_crtown.c), which is
// nothing without the native functions, so they are always on then. -native: the native functions on top, as in the game. They mustn't change a
// line but for the ones that are marked (pair.py) and the files, where they answer as Microsoft's whichever pair is under
// them; heap_probe.c has blocks go back and forth between them and the pair's own, and start_probe.c, eh_probe.c,
// stream_probe.c (-streams: that alone, for longer) and file_probe.c ask both. -left: what the native functions leave to the
// pair, asked of ours and of this one (left_probe.c). -purecall: a call of a pure virtual
// function, which ends a program with a message box. -ends: an exception that ends it (pair_cases_eh.h, ends).
//
// A section starts with "== its name". What is asked for is in the export lists of Wine's pair, so that the pair that is
// tested is the one that is packed.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "audio/audio.h"
#include "rc32.h"
#include "steam/steam32.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

extern rc32_module msvcr100_rc32_mod __attribute__((weak)), msvcp100_rc32_mod __attribute__((weak));  // (none in pair.py --own's)
#ifdef WITH_CASES
extern rc32_module cases_rc32_mod;
#endif

// --- what the runtimes don't ask of the Windows layer -----------------------------------------------------------------
int crt_heap_probe(rc_ctx *c, int verbose, int bench);  // heap_probe.c
int crt_eh_probe(rc_ctx *c);                            // eh_probe.c
int crt_start_probe(rc_ctx *c, int verbose, int bench);  // start_probe.c
int crt_stream_probe(rc_ctx *c, int verbose, int bench);  // stream_probe.c
int crt_file_probe(rc_ctx *c, int verbose, int bench);  // file_probe.c
int crt_left_probe(rc_ctx *c, const char *types, const rc32_module *pair);  // left_probe.c
int lp_frame_on, lp_frame_calls;
void lp_frame_event(int kind, uint64_t ns, uint64_t amount) {}
void lp_frame_call(const char *name, uint64_t ns) {}
uint64_t lp_frame_now(void) { return 0; }
uint32_t audio_import(const char *name) { return 0; }
int audio_dispatch(rc_ctx *c, const char *name) { return 0; }
uint32_t wasapi_cocreate(uint32_t clsid, uint32_t iid, uint32_t out) { return 0; }
int wasapi_has_class(uint32_t clsid) { return 0; }
void wa_taskmem_free(uint32_t g) {}
int wa_taskmem_owns(uint32_t g) { return 0; }
uint32_t wa_propvariant_clear(uint32_t pv) { return 0; }
rc_fn steam32_import(const char *name) { return 0; }
int steam32_dll_blocked(const char *name) { return 0; }
void w32_input_keyboard_state(uint32_t g, uint32_t cb) {}
void w32_input_mouse_state(uint32_t g, uint32_t cb) {}
uint32_t w32_input_events(int mouse, uint32_t dst, uint32_t cb, uint32_t n, uint32_t flags) { return 0; }
uint32_t w32_input_vk(uint32_t vk, int async) { return 0; }
void w32_input_keyboard_vk(uint32_t g) {}
void w32_input_cursor(int32_t *x, int32_t *y) {}
const rc32_import rc32_imports[] = {{0}};  // a game's
static const w32_export nothing[] = {{"", 0}};
#define NOTHING(d) __attribute__((weak)) const w32_dll w32_dll_##d = {#d ".dll", nothing, 0, 0}
NOTHING(ws2_32); NOTHING(iphlpapi); NOTHING(wininet); NOTHING(d3d9); NOTHING(d3dx9_42); NOTHING(bink2w32);

// --- calls ------------------------------------------------------------------------------------------------------------
#define say(...) dprintf(1, __VA_ARGS__)
static rc_ctx *C;
static uint32_t crt;
static uint32_t export(const char *name) {
  uint32_t g = rc32_image_export(crt, name);
  if (!g) {
    say("no export %s\n", name);
    exit(2);
  }
  return g;
}
static uint32_t high;  // a 64-bit result's upper half
static uint32_t call(const char *name, int n, ...) {
  uint32_t a[12];
  va_list ap;
  va_start(ap, n);
  for (int k = 0; k < n; k++) a[k] = va_arg(ap, uint32_t);
  va_end(ap);
  return w32_guest_call(C, export(name), W32_CDECL, 0, a, n, &high);
}
static uint32_t kernel32(const char *name, int n, ...) {
  uint32_t esp = (uint32_t)C->r[4];
  va_list ap;
  va_start(ap, n);
  for (int k = 0; k < n; k++) w32_wr32(esp - 4 * (uint32_t)(n - k), va_arg(ap, uint32_t));
  va_end(ap);
  char imp[64];
  snprintf(imp, sizeof imp, "kernel32.dll!%s", name);
  C->r[4] = esp - 4 * (uint32_t)n;
  w32_import(imp)(C);
  C->r[4] = esp;
  return (uint32_t)C->r[0];
}
#define S(s) w32_gstr(s)
#define H(g) ((char *)RC32_H(g))
static uint32_t W(const char *s) {
  uint32_t n = (uint32_t)strlen(s) + 1, g = w32_heap_alloc(2 * n);
  w32_put_wstr(g, n, s);
  return g;
}
static uint32_t room(uint32_t n) { return w32_heap_alloc(n); }
static int err(void) { return (int)w32_rd32(call("_errno", 0)); }
static void clear_err(void) { w32_wr32(call("_errno", 0), 0); }
static void told(const char *what, uint32_t r) { say("%s: %d, errno %d\n", what, (int)r, err()), clear_err(); }
static uint64_t on_refused(rc_ctx *c, uint32_t self, const uint32_t *a) {
  say("  (the invalid parameter handler)\n");
  return 0;
}

// --- the sections -----------------------------------------------------------------------------------------------------
static void heap(void) {
  clear_err();
  uint32_t p = call("malloc", 1, 0), q = call("malloc", 1, 0);
  say("malloc(0) %d, another %d\n", p != 0, p != q);
  call("free", 1, p), call("free", 1, q), call("free", 1, 0);
  p = call("malloc", 1, 100);
  say("_msize %u\n", call("_msize", 1, p));
  memset(H(p), 'a', 100);
  p = call("realloc", 2, p, 100000);
  say("realloc keeps %d, aligned %u\n", H(p)[99] == 'a', p & 7);
  p = call("realloc", 2, p, 10);
  say("smaller keeps %d\n", H(p)[9] == 'a');
  clear_err();
  told("to nothing", call("realloc", 2, p, 0));
  told("from nothing", call("realloc", 2, 0, 16) != 0);
  told("too much", call("malloc", 1, 0xffffffe0u));
  told("a product that wraps", call("calloc", 2, 0x10001, 0x10001));
  p = call("calloc", 2, 7, 9);
  int zeros = 1;
  for (int k = 0; k < 63; k++) zeros &= !H(p)[k];
  say("calloc's zeros %d\n", zeros);
  for (uint32_t a = 1; a <= 4096; a *= 4) {
    p = call("_aligned_malloc", 2, 100, a);
    memset(H(p), 'x', 100);
    q = call("_aligned_realloc", 3, p, 300, a);
    say("at multiples of %u: %u %u %d\n", a, p % a, q % a, H(q)[99] == 'x');
    call("_aligned_free", 1, q);
  }
  clear_err();
  told("at multiples of 3", call("_aligned_malloc", 2, 10, 3));
  say("_strdup \"%s\", of nothing %x\n", H(call("_strdup", 1, S("a copy"))), call("_strdup", 1, 0));
}

static uint32_t file;
static void where(const char *what) {
  int pos = (int)call("ftell", 1, file), eof = call("feof", 1, file) != 0, error = call("ferror", 1, file) != 0;
  say("  %s: at %d, eof %d, error %d, errno %d\n", what, pos, eof, error, err());
}
static void in_mode(uint32_t name, const char *mode, int k) {
  uint32_t b = room(4096);
  clear_err();
  file = call("fopen", 2, name, S(mode));
  say("fopen \"%s\" %d, errno %d\n", mode, file != 0, err());
  if (!file) return;
  int f = (int)call("fprintf", 4, file, S("line %d of %s\n"), k, S(mode)), s = (int)call("fputs", 2, S("puts\r\n"), file);
  int c = (int)call("fputc", 2, 'c', file), w = (int)call("fwrite", 4, S("0123456789"), 3, 3, file);
  say("  fprintf %d, fputs %d, fputc %d, fwrite %d, fflush %d\n", f, s, c, w, (int)call("fflush", 1, file));
  where("written");
  call("rewind", 1, file);
  int n = (int)call("fread", 4, b, 1, 4000, file);
  unsigned sum = 0;
  for (int i = 0; i < n; i++) sum = sum * 31 + (uint8_t)H(b)[i];
  say("  fread %d, sum %x\n", n, sum);
  where("read");
  say("  fclose %d\n", (int)call("fclose", 1, file));
}
static void by_lines(uint32_t name, const char *mode) {
  uint32_t b = room(64);
  file = call("fopen", 2, name, S(mode));
  for (int i = 0; i < 6; i++) {
    memset(H(b), 0, 64);
    int got = call("fgets", 3, b, i == 1 ? 3 : 60, file) == b;
    say("  fgets \"%s\" %d", mode, got);
    for (int j = 0; j < 20 && H(b)[j]; j++) say(" %02x", (uint8_t)H(b)[j]);
    say("\n");
    where("so");
  }
  static const struct { int to, from; const char *what; } seeks[] = {
      {5, 0, "fseek to 5"}, {-3, 2, "to 3 before the end"}, {-300, 1, "to before the start"}, {1000, 0, "to past the end"}};
  for (int k = 0; k < 4; k++) {
    int r = (int)call("fseek", 3, file, (uint32_t)seeks[k].to, seeks[k].from);
    say("  %s %d\n", seeks[k].what, r);
    where("then");
  }
  clear_err();
  int r = (int)call("_fseeki64", 4, file, 7, 0, 0);
  uint32_t low = call("_ftelli64", 1, file);
  say("  _fseeki64 %d, _ftelli64 %u %u\n", r, low, high);
  say("  fread in fives %d\n", (int)call("fread", 4, b, 5, 12, file));
  where("read");
  uint32_t fd = call("_fileno", 1, file), first = call("_setmode", 2, fd, 0x8000);
  say("  _setmode %x, then %x\n", first, call("_setmode", 2, fd, 0x4000));
  call("fclose", 1, file);
}
static void stats(const char *path) {
  uint32_t st = room(64);
  static const char *const fn[] = {"_stat64i32", "_stat64", "_wstat64"};
  for (int k = 0; k < 3; k++) {
    memset(H(st), 0xee, 64);
    clear_err();
    int r = (int)call(fn[k], 2, k == 2 ? W(path) : S(path), st), mode = *(uint16_t *)H(st + 6), links = *(int16_t *)H(st + 8);
    int size = mode & 0x4000 ? 0 : (int)w32_rd32(st + (k ? 24 : 20));  // (a folder's is the host's)
    if (r) say("%s \"%s\" %d, errno %d\n", fn[k], path, r, err());
    else say("%s \"%s\" 0, mode %o, links %d, size %d\n", fn[k], path, mode, links, size);
  }
}
// Names of files outside ASCII: the narrow functions have them as the bytes on the disk, UTF-8 or not, and so must the
// runtime's. How many of the things the game does with its files go wrong for them
static char names_dir[1100];  // C:\names on the host
static int on_disk(const char *name) {
  char p[1300];
  struct stat st;
  snprintf(p, sizeof p, "%s/%s", names_dir, name);
  return lstat(p, &st) ? 0 : S_ISDIR(st.st_mode) ? 2 : 1;
}
static void names(void) {
  static const char *const all[] = {"plain", "Bj\xc3\xb6rk", "\xe6\x97\xa5\xe6\x9c\xac", "\xf0\x9f\x8e\xb8", "caf\xe9", "\x96", "a\xc3"};
  uint32_t found = room(600), st = room(64), to = room(8);
  char p[1300], win[300], win2[300], name2[300];
  int wrong = 0;
  for (int k = 0; k < 7; k++) {
    snprintf(p, sizeof p, "%s/%s", names_dir, all[k]);
    if (mkdir(p, 0755)) continue;  // (a Mac's disk takes UTF-8 alone)
    rmdir(p);
    snprintf(win, sizeof win, "C:\\names\\%s", all[k]);
    file = call("fopen", 2, S(win), S("wb"));
    if (file) call("fputs", 2, S("seven b"), file), call("fclose", 1, file);
    int bad = !file + (on_disk(all[k]) != 1);
    // found as the game finds its songs, and opened as it opens them
    uint32_t h = kernel32("FindFirstFileA", 2, S("C:\\names\\*"), found);
    while (H(found + 44)[0] == '.' && kernel32("FindNextFileA", 2, h, found)) {}
    kernel32("FindClose", 1, h);
    bad += strcmp(H(found + 44), all[k]) != 0;
    file = call("_fsopen", 3, S(win), S("rb"), 0x40);
    bad += !file || call("fread", 4, found, 1, 100, file) != 7;
    if (file) call("fclose", 1, file);
    w32_wr32(to, 0);
    bad += call("fopen_s", 3, to, S(win), S("rb")) != 0;
    if (w32_rd32(to)) call("fclose", 1, w32_rd32(to));
    bad += call("_stat64", 2, S(win), st) != 0 || w32_rd32(st + 24) != 7;
    bad += call("_stat64i32", 2, S(win), st) != 0 || w32_rd32(st + 20) != 7;
    snprintf(name2, sizeof name2, "%s two", all[k]);
    snprintf(win2, sizeof win2, "%s two", win);
    w32_wr32(to, 0);
    bad += call("_wfopen_s", 3, to, W(win), W("rb")) != 0 || call("fread", 4, found, 1, 100, w32_rd32(to)) != 7;
    if (w32_rd32(to)) call("fclose", 1, w32_rd32(to));
    bad += call("_wstat64", 2, W(win), st) != 0 || w32_rd32(st + 24) != 7;
    bad += call("rename", 2, S(win), S(win2)) != 0 || on_disk(name2) != 1 || on_disk(all[k]);
    bad += call("remove", 1, S(win2)) != 0 || on_disk(name2);
    bad += call("_mkdir", 1, S(win)) != 0 || on_disk(all[k]) != 2;
    if (rmdir(p)) unlink(p);
    if (bad) say("the name %d: %d of 11 wrong\n", k, bad);
    wrong += bad;
  }
  say("names outside ASCII, %d wrong\n", wrong);
}
// A disk that is full: fclose is the last to say that something wasn't written
static void full(void) {
  uint32_t name = S("C:\\full.bin"), b = room(10000);
  struct rlimit was, none;
  getrlimit(RLIMIT_FSIZE, &was), none = was, none.rlim_cur = 0;
  signal(SIGXFSZ, SIG_IGN);
  for (uint32_t n = 10; n <= 10000; n *= 10) {
    file = call("fopen", 2, name, S("wb"));
    setrlimit(RLIMIT_FSIZE, &none);
    int wrote = call("fwrite", 4, b, 1, n, file) == n, error = call("ferror", 1, file) != 0, r = (int)call("fclose", 1, file);
    file = call("fopen", 2, name, S("wb"));
    call("fwrite", 4, b, 1, n, file);
    int flushed = (int)call("fflush", 1, file), after = (int)call("fclose", 1, file);
    setrlimit(RLIMIT_FSIZE, &was);
    say("no room for %u bytes: fwrite took them %d, ferror %d, fclose %d; fflush %d, and then fclose %d\n", n, wrote, error, r,
        flushed, after);
  }
}
// What goes to the console, byte by byte: a file has its place for this
static void console(void) {
  char p[1200];
  uint8_t b[200];
  uint32_t out = call("__iob_func", 0) + 32;
  snprintf(p, sizeof p, "%s/console", names_dir);
  int was = dup(1), f = open(p, O_RDWR | O_CREAT | O_TRUNC, 0644), n[6];
  dup2(f, 1);
  n[0] = (int)call("printf", 3, S("%d %s\n"), 5, S("text")), n[1] = (int)call("puts", 1, S("a\nb"));
  n[2] = (int)call("fputs", 2, S("c\r\n"), out), n[3] = (int)call("fputc", 2, '\n', out);
  n[4] = (int)call("fwrite", 4, S("d\ne"), 1, 3, out), n[5] = (int)call("fprintf", 3, out + 32, S("%c"), 'f');
  int k = (int)pread(f, b, sizeof b, 0);
  call("fflush", 1, out);
  int after = (int)pread(f, b, sizeof b, 0);
  dup2(was, 1), close(was), close(f), unlink(p);
  say("the console: printf %d, puts %d, fputs %d, fputc %d, fwrite %d, %d of %d bytes there before fflush:", n[0], n[1], n[2], n[3],
      n[4], k, after);
  for (int i = 0; i < after; i++) say(" %02x", b[i]);
  uint32_t in = out - 32;
  say("\nits input: fgetc %d", (int)call("fgetc", 1, in));
  say(", feof %d, ferror %d\n", call("feof", 1, in) != 0, call("ferror", 1, in) != 0);
}
static void files(void) {
  uint32_t one = S("C:\\Rocksmith2014\\probe.txt"), two = S("C:\\Rocksmith2014\\probe2.txt"), big = room(100000);
  clear_err();
  told("a file that isn't there", call("fopen", 2, one, S("rb")));
  static const char *const modes[] = {"w", "wb", "w+", "a", "r+b", "rt", "a+t", "wbc", "wbn", "rbS", "rbR"};
  for (int k = 0; k < 11; k++) in_mode(one, modes[k], k);
  file = call("fopen", 2, one, S("wb"));
  call("fwrite", 4, S("one\r\ntwo\nthree\r\r\n\x1a" "after\n"), 1, 24, file);
  call("fclose", 1, file);
  by_lines(one, "r");
  by_lines(one, "rb");
  // a larger one, read as the game reads its archives
  for (int k = 0; k < 100000; k++) H(big)[k] = (char)(k * 7 + k / 251);
  file = call("fopen", 2, one, S("wb"));
  say("a large file %d\n", (int)call("fwrite", 4, big, 1, 100000, file));
  call("fclose", 1, file);
  file = call("_fsopen", 3, one, S("rb"), 0x40);
  int wrong = 0;
  for (uint32_t k = 0, x = 12345; k < 400; k++) {
    x = x * 1103515245 + 12345;
    int at = (int)(x >> 8) % 100000, n = (int)(x >> 3) % 9000, want = n < 100000 - at ? n : 100000 - at;
    call("fseek", 3, file, at, 0);
    int got = (int)call("fread", 4, big, 1, n, file), good = got == want && (int)call("ftell", 1, file) == at + got;
    for (int i = 0; i < got; i++) good &= H(big)[i] == (char)((at + i) * 7 + (at + i) / 251);
    wrong += !good;
  }
  say("400 reads all over it, %d wrong\n", wrong);
  where("then");
  call("fclose", 1, file);
  uint32_t to = room(8), st = room(64);
  w32_wr32(to, 5);
  clear_err();
  int r = (int)call("fopen_s", 3, to, S("C:\\no\\such"), S("r"));
  say("fopen_s of none %d, %u, errno %d\n", r, w32_rd32(to), err());
  r = (int)call("fopen_s", 3, to, one, S("r"));
  say("fopen_s %d, %d\n", r, w32_rd32(to) != 0);
  call("fclose", 1, w32_rd32(to));
  r = (int)call("_wfopen_s", 3, to, W("C:\\Rocksmith2014\\probe.txt"), W("rb"));
  say("_wfopen_s %d, %d\n", r, w32_rd32(to) != 0);
  r = (int)call("_fstat64i32", 2, call("_fileno", 1, w32_rd32(to)), st);
  say("_fstat64i32 %d, mode %o, size %d\n", r, *(uint16_t *)H(st + 6), (int)w32_rd32(st + 20));
  call("fclose", 1, w32_rd32(to));
  call("_mkdir", 1, S("C:\\Rocksmith2014\\folder"));
  static const char *const paths[] = {
      "C:\\Rocksmith2014\\probe.txt", "C:\\Rocksmith2014\\folder", "C:\\Rocksmith2014\\folder\\", "C:\\none", "probe.txt",
      "folder/../PROBE.TXT", ""};
  for (int k = 0; k < 7; k++) stats(paths[k]);
  clear_err();
  for (int k = 0; k < 2; k++) told("rename", call("rename", 2, one, two));
  for (int k = 0; k < 2; k++) told("remove", call("remove", 1, two));
  for (int k = 0; k < 2; k++) told("_mkdir", call("_mkdir", 1, S("C:\\Rocksmith2014\\made")));
  say("_getcwd %s\n", call("_getcwd", 2, big, 260) ? H(big) : "none");
  clear_err();
  told("_getcwd into 3 bytes", call("_getcwd", 2, big, 3));
  uint32_t name = call("tmpnam", 1, 0);
  say("tmpnam %d\n", name && strlen(H(name)) > 2);
  uint32_t iob = call("__iob_func", 0);
  for (uint32_t k = 0; k < 3; k++) say("the standard file %u has the number %d\n", k, (int)call("_fileno", 1, iob + 32 * k));
  call("printf", 3, S("printf %d %s\n"), 5, S("a text")), call("puts", 1, S("puts")), call("fflush", 1, iob + 32);
  console();
  names();
  full();
}

static void texts(void) {
  static const int e[] = {0, 1, 2, 5, 9, 12, 13, 17, 22, 24, 28, 33, 34, 38, 41, 42, 50, 100, -1};
  for (size_t k = 0; k < sizeof e / sizeof e[0]; k++) say("strerror(%d) \"%s\"\n", e[k], H(call("strerror", 1, e[k])));
  say("__sys_nerr %d\n", (int)w32_rd32(call("__sys_nerr", 0)));
  for (int k = 0; k < 3; k++) say("_configthreadlocale(%d) %d\n", k, (int)call("_configthreadlocale", 1, k));
}

static void locales(void) {
  static const char *const names[] = {
      0, "", "C", "English_United States.1252", "French", "nonsense", ".1252", ".ACP", "LC_ALL=C"};
  for (int k = 0; k < 9; k++) {
    uint32_t r = call("setlocale", 2, 0, names[k] ? S(names[k]) : 0), l = call("localeconv", 0);
    say("setlocale(LC_ALL, \"%s\") \"%s\"\n", names[k] ? names[k] : "(no name)", r ? H(r) : "none");
    say("  localeconv \"%s\" \"%s\" \"%s\" \"%s\" %d, %d bytes at most\n", H(w32_rd32(l)), H(w32_rd32(l + 4)),
        H(w32_rd32(l + 12)), H(w32_rd32(l + 16)), H(l)[0x28], (int)call("___mb_cur_max_func", 0));
    int alpha = call("isalpha", 1, 0xe9) != 0, upper = (int)call("toupper", 1, 0xe9);
    int before = (int)call("strcoll", 2, S("abc"), S("ABD")) < 0;
    say("  isalpha(0xe9) %d, toupper(0xe9) %x, \"abc\" before \"ABD\" %d\n", alpha, upper, before);
  }
  for (int k = 1; k < 6; k++) {
    uint32_t r = call("setlocale", 2, k, S("English"));
    say("setlocale(%d, \"English\") \"%s\"", k, r ? H(r) : "none");
    say(", all \"%s\"\n", H(call("setlocale", 2, 0, 0)));
    call("setlocale", 2, 0, S("C"));
  }
}

// Four of the game's names for msvcp100 stand for more than one function: Microsoft's linker made one of several that do
// the same, and which of them the game means isn't known. All of them do nothing, or return 0
static void merged(void) {
  static const struct { const char *name; int thiscall, args; } fn[] = {
      {"??1_Container_base12@std@@QAE@XZ", 1, 0}, {"?_Init@?$codecvt@DDH@std@@IAEXABV_Locinfo@2@@Z", 1, 1},
      {"?denorm_min@?$numeric_limits@F@std@@SAFXZ", 0, 0}, {"?denorm_min@?$numeric_limits@_J@std@@SA_JXZ", 0, 0}};
  uint32_t cpp = rc32_image_base("msvcp100.dll"), self = room(64), arg = self + 32, hi = 0;
  for (int k = 0; k < 4; k++) {
    int same = 1;
    for (uint32_t j = 0; j < 64; j += 4) w32_wr32(self + j, self + 40);  // (each a pointer into itself)
    uint32_t r = w32_guest_call(C, rc32_image_export(cpp, fn[k].name), fn[k].thiscall ? W32_THISCALL : W32_CDECL, self, &arg,
                                fn[k].args, &hi);
    for (uint32_t j = 0; j < 64; j += 4) same &= w32_rd32(self + j) == self + 40;
    if (fn[k].thiscall) say("%s: the object as it was %d\n", fn[k].name, same);
    else say("%s: %x, %x\n", fn[k].name, r, k == 3 ? hi : 0);
  }
}

static int ran;
static uint64_t f_ran(rc_ctx *c, uint32_t self, const uint32_t *a) { return ran++, 0; }
static uint64_t f_thread(rc_ctx *c, uint32_t self, const uint32_t *a) {
  uint32_t e = w32_guest_call(c, export("_errno"), W32_CDECL, 0, 0, 0, 0);
  w32_wr32(e, 99);
  say("  in a thread: its own errno %d\n", e != a[0]);
  return 0x77;
}
static uint64_t f_ends(rc_ctx *c, uint32_t self, const uint32_t *a) {
  uint32_t code = 0x55;
  w32_guest_call(c, export("_endthreadex"), W32_CDECL, 0, &code, 1, 0);
  say("  _endthreadex came back\n");
  return 0;
}
static uint64_t f_end(rc_ctx *c, uint32_t self, const uint32_t *a) { return say("a function of the exit list\n"), 0; }
static uint32_t join(uint32_t thread) {  // its exit code
  uint32_t code = room(4);
  kernel32("WaitForSingleObject", 2, thread, 5000);
  kernel32("GetExitCodeThread", 2, thread, code);
  kernel32("CloseHandle", 1, thread);
  return w32_rd32(code);
}
static void program(void) {
  uint32_t a = room(64), t = room(64);
  say("getenv \"%s\" \"%s\" %d\n", H(call("getenv", 1, S("SystemRoot"))), H(call("getenv", 1, S("systemdrive"))),
      call("getenv", 1, S("NOT_THERE")) != 0);
  int r = (int)call("__getmainargs", 5, a, a + 4, a + 8, 0, a + 12);
  uint32_t args = w32_rd32(a + 4), argv = w32_rd32(export("__argv"));
  say("__getmainargs %d: %d, \"%s\", and then %x\n", r, (int)w32_rd32(a), H(w32_rd32(args)), w32_rd32(args + 4));
  say("_acmdln \"%s\"\n", H(w32_rd32(export("_acmdln"))));
  say("__argc %d, __argv \"%s\"\n", (int)w32_rd32(export("__argc")), H(w32_rd32(argv)));
  uint32_t huge[2];
  memcpy(huge, H(export("_HUGE")), 8);
  say("_fmode %x, _commode %x, _HUGE %08x%08x\n", w32_rd32(export("_fmode")), w32_rd32(export("_commode")), huge[1], huge[0]);
  uint32_t s = call("signal", 2, 11, 1);
  say("signal %x, then %x\n", s, call("signal", 2, 11, 0));
  say("clock %d\n", call("clock", 0) < 600000);
  r = (int)call("_controlfp_s", 3, a, 0, 0);
  say("_controlfp_s %d %x, _clearfp %x\n", r, w32_rd32(a), call("_clearfp", 0));
  say("rand %d", (int)call("rand", 0));
  call("srand", 1, 7);
  say(", from 7 %d", (int)call("rand", 0));
  say(" %d\n", (int)call("rand", 0));
  call("_lock", 1, 8), call("_lock", 1, 8), call("_unlock", 1, 8), call("_unlock", 1, 8);
  // the lists of functions a program starts and ends with
  uint32_t note = w32_hostfn_new("a function of a list", W32_CDECL, 0, f_ran, 0), list = room(32), from = room(4), to = room(4);
  w32_wr32(list + 4, note), w32_wr32(list + 12, note);
  call("_initterm", 2, list, list + 20);
  say("_initterm ran %d", ran), ran = 0;
  r = (int)call("_initterm_e", 2, list, list + 20);
  say(", _initterm_e %d and ran %d\n", r, ran), ran = 0;
  uint32_t first = call("malloc", 1, 16);
  w32_wr32(from, first), w32_wr32(to, first);
  int took = 0;
  for (int k = 0; k < 40; k++) took += call("__dllonexit", 3, note, from, to) == note;
  say("__dllonexit took %d, its list has %u\n", took, (w32_rd32(to) - w32_rd32(from)) / 4);
  say("_onexit %d\n", call("_onexit", 1, note) == note);
  call("__set_app_type", 1, 2), call("__setusermatherr", 1, note), call("_crt_debugger_hook", 1, 1);
  // threads
  uint32_t mine = call("_errno", 0);
  w32_wr32(mine, 3);
  uint32_t h = call("_beginthreadex", 6, 0, 0, w32_hostfn_new("a thread", W32_STDCALL, 1, f_thread, 0), mine, 0, t);
  uint32_t id = w32_rd32(t), code = join(h);  // (its own line comes first)
  say("_beginthreadex %d, an id %d: it ended with %x, errno here is still %d\n", h != 0, id != 0, code, err());
  h = call("_beginthreadex", 6, 0, 0x40000, w32_hostfn_new("a thread that ends itself", W32_STDCALL, 1, f_ends, 0), 0, 4, t);
  kernel32("ResumeThread", 1, h);
  say("one that ends itself: %x\n", join(h));
}

// The start-up's functions, before a locale is set: win32_crtstart.c's among them
static int order[64], norder, stop_at;
static uint64_t f_nth(rc_ctx *c, uint32_t self, const uint32_t *a) {  // one of a list: its own number is in fs's last error
  if (norder < 64) order[norder++] = norder;
  return stop_at && norder == stop_at ? 0x1234 : 0;
}
static uint32_t in_thread;
static uint64_t f_alone(rc_ctx *c, uint32_t self, const uint32_t *a) {  // a thread: what the runtime keeps for it is its own
  uint32_t e = w32_guest_call(c, export("_errno"), W32_CDECL, 0, 0, 0, 0), two = 2, r;
  w32_wr32(e, 1000 + a[0]);
  r = w32_guest_call(c, export("strerror"), W32_CDECL, 0, &two, 1, 0);
  __atomic_fetch_add(&in_thread, e == w32_guest_call(c, export("_errno"), W32_CDECL, 0, 0, 0, 0) && w32_rd32(e) == 1000 + a[0] &&
                     !strcmp(H(r), "No such file or directory"), __ATOMIC_SEQ_CST);
  return a[0];
}
static uint32_t count_at;
static uint64_t f_counts(rc_ctx *c, uint32_t self, const uint32_t *a) {  // a thread that counts in guest memory under _lock
  uint32_t n = 9;
  for (int k = 0; k < 3000; k++) {
    w32_guest_call(c, export("_lock"), W32_CDECL, 0, &n, 1, 0);
    if (!(k & 7)) w32_guest_call(c, export("_lock"), W32_CDECL, 0, &n, 1, 0);
    uint32_t v = w32_rd32(count_at);
    if (!(k & 63)) sched_yield();
    w32_wr32(count_at, v + 1);
    if (!(k & 7)) w32_guest_call(c, export("_unlock"), W32_CDECL, 0, &n, 1, 0);
    w32_guest_call(c, export("_unlock"), W32_CDECL, 0, &n, 1, 0);
  }
  return 0;
}
static uint32_t join(uint32_t thread);
static void scans(const char *text, const char *format) {
  uint32_t b = room(32);
  memset(H(b), 0xee, 32);
  clear_err();
  int r = (int)call("swscanf_s", 6, W(text), W(format), b, b + 8, b + 16, b + 24);
  say("swscanf_s(\"%s\", \"%s\") %d, errno %d:", text, format, r, err());
  for (int k = 0; k < 8; k++) say(" %x", w32_rd32(b + 4 * k));
  say("\n");
}
static void start_up(void) {
  uint32_t a = room(256);
  clear_err();
  // the texts of errors
  uint32_t e1 = call("strerror", 1, 2), e2 = call("strerror", 1, 2);
  say("strerror's text stays where it is %d, errno %d\n", e1 == e2, err());
  for (int k = 0; k <= 45; k++) say("%d \"%s\"\n", k, H(call("strerror", 1, k)));
  say("the number of them stays where it is %d\n", call("__sys_nerr", 0) == call("__sys_nerr", 0));
  // the locale, while it is "C"
  static const char *const c_names[] = {0, "C"};
  for (int k = 0; k < 7; k++) {
    clear_err();
    uint32_t r = call("setlocale", 2, k, c_names[k & 1] ? S(c_names[k & 1]) : 0);
    say("setlocale(%d, %s) \"%s\", errno %d\n", k, k & 1 ? "\"C\"" : "0", r ? H(r) : "none", err());
  }
  uint32_t l = call("localeconv", 0);
  say("localeconv, the same place %d:", l == call("localeconv", 0));
  for (int k = 0; k < 10; k++) say(" \"%s\"", H(w32_rd32(l + 4 * k)));
  for (int k = 0; k < 8; k++) say(" %d", H(l)[40 + k]);
  for (int k = 0; k < 8; k++) say(" %x", *(uint16_t *)H(w32_rd32(l + 48 + 4 * k)));
  say(", %d bytes at most\n", (int)call("___mb_cur_max_func", 0));
  // the environment
  static const char *const env[] = {"SystemRoot", "SYSTEMROOT", "OS", "os", "Temp", "TMP", "O", "OSx", "", "=", "OS=",
                                    "OS=Windows_NT", "HOMEPATH"};
  for (int k = 0; k < 13; k++) {
    clear_err();
    uint32_t r = call("getenv", 1, S(env[k]));
    int again = r == call("getenv", 1, S(env[k]));
    say("getenv(\"%s\") \"%s\", the same place %d, errno %d\n", env[k], r ? H(r) : "none", again, err());
  }
  kernel32("SetEnvironmentVariableA", 2, S("PROBE"), S("set later")), kernel32("SetEnvironmentVariableA", 2, S("OS"), S("other"));
  say("what is set after the start isn't there: %d, \"%s\"\n", call("getenv", 1, S("PROBE")) == 0, H(call("getenv", 1, S("OS"))));
  kernel32("SetEnvironmentVariableA", 2, S("PROBE"), 0), kernel32("SetEnvironmentVariableA", 2, S("OS"), S("Windows_NT"));
  told("getenv(0)", call("getenv", 1, 0));
  // no other program
  told("system(0)", call("system", 1, 0));
  told("system(\"\")", call("system", 1, S("")));
  told("system(\"dir\")", call("system", 1, S("dir")));
  // the clock, against the system's
  uint32_t t0 = call("clock", 0), s0 = kernel32("GetTickCount", 0);
  kernel32("Sleep", 1, 60);
  int d = (int)(call("clock", 0) - t0), s = (int)(kernel32("GetTickCount", 0) - s0);
  say("clock goes with the system's %d, from the start %d\n", d > 40 && d - s < 25 && s - d < 25, (int)t0 >= 0 && t0 < 60000);
  say("_clearfp %x\n", call("_clearfp", 0));
  // lists of functions
  uint32_t fn = w32_hostfn_new("one of a list", W32_CDECL, 0, f_nth, 0), list = a;
  for (int k = 0; k < 16; k++) w32_wr32(list + 4 * k, k % 3 == 1 ? 0 : fn);
  static const struct { int from, to, stop; } part[] = {{0, 16, 0}, {0, 0, 0}, {1, 2, 0}, {3, 9, 3}, {0, 16, 1}, {5, 6, 0}, {4, 3, 0}};
  for (int k = 0; k < 7; k++) {
    norder = 0, stop_at = 0;
    if (part[k].to >= part[k].from) call("_initterm", 2, list + 4 * part[k].from, list + 4 * part[k].to);
    int n = norder;
    norder = 0, stop_at = part[k].stop;
    int r = (int)call("_initterm_e", 2, list + 4 * part[k].from, list + 4 * part[k].to);
    say("a list from %d to %d: _initterm ran %d, _initterm_e %x and ran %d\n", part[k].from, part[k].to, n, r, norder);
  }
  stop_at = 0;
  // a DLL's exit list, which is its own
  uint32_t from = a + 100, to = a + 104, block = call("malloc", 1, 4);
  w32_wr32(from, block), w32_wr32(to, block);
  uint32_t wrong = 0;
  for (uint32_t k = 0; k < 3000; k++) {
    uint32_t r = call("__dllonexit", 3, 0x10000 + k, from, to);
    wrong += r != 0x10000 + k || w32_rd32(to) - w32_rd32(from) != 4 * (k + 1);
  }
  for (uint32_t k = 0; k < 3000; k++) wrong += w32_rd32(w32_rd32(from) + 4 * k) != 0x10000 + k;
  say("3000 in a list of a DLL's, %u wrong\n", wrong);
  call("free", 1, w32_rd32(from));
  // numbers from a wide text
  static const char *const wide[][2] = {
      {"VID_045E&PID_028E", "VID_%4X"}, {"PID_28e", "PID_%4X"}, {"pid_028E", "PID_%4X"}, {"", "%d"}, {"  ", "%d"},
      {"12 -7 0x1f 017", "%d %d %x %i"}, {"12,13;14", "%u,%u;%hu"}, {"99999999999 4", "%d%d"}, {"7", "%*d%d"}, {"a", "%d"},
      {"123456", "%3d%1d%d"}, {"18446744073709551615", "%I64u"}, {"+5 %", "%d %%%d"}, {"1.5 2e3", "%f %lf"}, {"VID_", "VID_%4X"}};
  for (int k = 0; k < 15; k++) scans(wide[k][0], wide[k][1]);
  // threads: each has its own errno and texts, and _lock's locks keep them apart
  uint32_t h[8], t = w32_hostfn_new("a thread by itself", W32_STDCALL, 1, f_alone, 0), codes = 0;
  for (uint32_t r = 0; r < 4; r++) {
    for (uint32_t k = 0; k < 8; k++)
      h[k] = call("_beginthreadex", 6, 0, k & 1 ? 0x20000 : 0, t, r * 8 + k, k & 2 ? 0x10000 : 0, k & 4 ? a : 0);
    for (uint32_t k = 0; k < 8; k++) codes += join(h[k]) == r * 8 + k;
  }
  say("32 threads: %d ended with their numbers, %d had their own errno\n", codes, in_thread);
  clear_err();
  told("a thread of nothing", call("_beginthreadex", 6, 0, 0, 0, 0, 0, 0));
  count_at = a, w32_wr32(a, 0);
  t = w32_hostfn_new("a thread that counts", W32_STDCALL, 1, f_counts, 0);
  for (int k = 0; k < 4; k++) h[k] = call("_beginthreadex", 6, 0, 0, t, 0, 0, 0);
  for (int k = 0; k < 4; k++) join(h[k]);
  say("four threads count under a lock: %u\n", w32_rd32(a));
}

#ifdef WITH_CASES
static uint32_t cases;
static void cxx(int k) {
  uint32_t a = (uint32_t)k;
  w32_guest_call(C, rc32_image_export(cases, "pair_cases"), W32_CDECL, 0, &a, 1, 0);
}
// Every kind of C++ work on eight threads at once: each has the answer it had alone
static int alone[8], wrong;
static int work(rc_ctx *c, uint32_t k) {
  return (int)w32_guest_call(c, rc32_image_export(cases, "pair_work"), W32_CDECL, 0, &k, 1, 0);
}
static void *worker(void *arg) {
  rc_ctx *c = rc32_thread_ctx();
  for (uint32_t k = 0; k < 60; k++) {
    uint32_t w = (k + (uint32_t)(uintptr_t)arg * 5) % 8;
    if (work(c, w) != alone[w]) __atomic_fetch_add(&wrong, 1, __ATOMIC_RELAXED);
  }
  rc32_thread_end();
  return 0;
}
static void at_once(void) {
  pthread_t t[8];
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 16 << 20);
  for (uint32_t k = 0; k < 8; k++) alone[k] = work(C, k);
  for (uintptr_t k = 0; k < 8; k++) pthread_create(&t[k], &at, worker, (void *)k);
  for (int k = 0; k < 8; k++) pthread_join(t[k], 0);
  say("eight threads of C++ at once: %d of 480 answers wrong\n", wrong);
}
#endif

// The imports that the translated code uses (CRT/<dll>/imports.txt, gen_crt.py) and the Windows layer hasn't: how many
static int imports_missing(const char *dir) {
  int missing = 0;
  for (int k = 0; k < 2; k++) {
    const char *dll = k ? "msvcp100" : "msvcr100";
    char path[1200], name[256];
    snprintf(path, sizeof path, "%s/%s/imports.txt", dir, dll);
    FILE *f = fopen(path, "r");
    if (!f) continue;
    while (fgets(name, sizeof name, f)) {
      name[strcspn(name, "\n")] = 0;
      if (!strncmp(name, "msvc", 4) || w32_import(name)) continue;  // (each other's are the images' own)
      fprintf(stderr, "pair_probe: the Windows layer has no %s, which %s uses\n", name, dll);
      missing++;
    }
    fclose(f);
  }
  return missing;
}

// lp-crt.o's own files (win-x86/crt/wine/lp_crt.c), when it is linked in
__attribute__((weak)) const unsigned char *lp_crt_file(const char *dll, size_t *n) { return 0; }
rc32_image *rc32_image_add_data(rc32_module *m, const char *path, const uint8_t *d, size_t len);  // rc32_image.c
static rc32_image *pair_add(rc32_module *m, const char *dir, const char *dll) {
  char p[1200];
  size_t n;
  const unsigned char *own = lp_crt_file(dll, &n);
  snprintf(p, sizeof p, "%s/%s", dir, dll);
  fprintf(stderr, "pair_probe: %s: %s\n", dll, own ? "the one in lp-crt.o" : p);
  return own ? rc32_image_add_data(m, dll, own, n) : rc32_image_add(m, p);
}

int main(int argc, char **argv) {
  const char *dir = 0, *cases_dll = 0;
  int native = 0, heap_fns = 0, start_fns = 0, stream_fns = 0, file_fns = 0, eh_fns = 0;
  int purecall = 0, streams = 0, left = 0, ends = 0, bench = 0;
  for (int k = 1; k < argc; k++) {
    if (!strcmp(argv[k], "-native")) native = 1;
    else if (!strcmp(argv[k], "-streams")) native = streams = 1;
    else if (!strcmp(argv[k], "-left")) native = left = 1;
    else if (!strcmp(argv[k], "-purecall")) purecall = 1;
    else if (!strcmp(argv[k], "-bench")) bench = 1;
    else if (!strcmp(argv[k], "-ends") && k + 1 < argc) ends = atoi(argv[++k]);
    else if (!dir) dir = argv[k];
    else cases_dll = argv[k];
  }
  if (!dir) {
    fprintf(stderr, "usage: pair_probe CRT [cases.dll] [-native | -streams | -purecall | -left [types.txt]]\n");
    return 2;
  }
  char root[] = "/tmp/pair_probe_XXXXXX", p[1200];  // the drives C: and the game's folder, made here and removed after
  if (!mkdtemp(root)) return 2;
  snprintf(p, sizeof p, "%s/game", root), mkdir(p, 0755), setenv("LP_GAME_DIR", p, 1);
  snprintf(p, sizeof p, "%s/user", root), mkdir(p, 0755), setenv("LP_USER_DIR", p, 1);
  snprintf(p, sizeof p, "%s/user/c", root), mkdir(p, 0755);
  snprintf(names_dir, sizeof names_dir, "%s/names", p), mkdir(names_dir, 0755);
  setenv("TZ", getenv("PAIR_ZONE") ? getenv("PAIR_ZONE") : "UTC", 1);  // (the recorded answers are in UTC)
  unsetenv("LP_ARGS");
  if (rc32_mem_init()) return 2;
  w32_init();
  int own = !&msvcr100_rc32_mod, missing = own ? 0 : imports_missing(dir);
  const rc32_module *msvcr100 = own ? &w32_own_msvcr100 : &msvcr100_rc32_mod;
  if (own) native = 1;
  if (own ? !w32_crtown_add(0) : !pair_add(&msvcr100_rc32_mod, dir, "msvcr100.dll") || !pair_add(&msvcp100_rc32_mod, dir, "msvcp100.dll"))
    return 2;
  if (left && (own || !w32_crtown_add(1))) return 2;
#ifdef WITH_CASES
  if (cases_dll && !left && !rc32_image_add(&cases_rc32_mod, cases_dll)) return 2;
#endif
  if (native) {
    setenv("LP_NATIVE_HEAP", "1", 0);
    setenv("LP_NATIVE_CRT", "1", 0);
    setenv("LP_NATIVE_START", "1", 0);
    setenv("LP_NATIVE_STREAMS", "1", 0);
    setenv("LP_NATIVE_FILES", "1", 0);
    heap_fns = w32_crtheap_register();
    fprintf(stderr, "pair_probe: native: %d math, %d memory, %d formatting, %d strings and numbers, %d heap, %d exceptions\n",
            w32_crtmath_register(), w32_crtmem_register(), w32_crtfmt_register(msvcr100),
            w32_crt_register(msvcr100), heap_fns, eh_fns = w32_crteh_register());
    start_fns = w32_crtstart_register(msvcr100);
    stream_fns = w32_crtstream_register();
    file_fns = w32_crtfile_register(msvcr100);
    fprintf(stderr, "pair_probe: native: %d of the start-up, %d of msvcp100, %d files\n", start_fns, stream_fns, file_fns);
    if (own) heap_fns = eh_fns = start_fns = stream_fns = file_fns = 0;  // (the probes that ask both have nobody else to ask)
  }
  if (rc32_images_bind()) return 2;
  crt = rc32_image_base("msvcr100.dll");
  C = rc32_thread_ctx();
  if (rc32_images_init(C)) return 2;
  call("_set_invalid_parameter_handler", 1, w32_hostfn_new("the invalid parameter handler", W32_CDECL, 5, on_refused, 0));
  if (streams) return crt_stream_probe(C, 1, 1);
  if (left) {
    int bad = crt_left_probe(C, cases_dll, msvcr100);
    snprintf(p, sizeof p, "rm -rf '%s'", root);
    return system(p) != 0 || bad;
  }
  if (purecall) {
    snprintf(p, sizeof p, "rm -rf '%s'", root);
    if (system(p)) return 2;
    call("__set_app_type", 1, 2);  // a program with a window
    call("_purecall", 0);
    return 2;
  }
#ifdef WITH_CASES
  if (bench && cases_dll) {  // each kind of work of pair_cases.cpp, ns a round
    static const struct { int k, rounds; const char *what; } w[] = {
        {0, 200, "a throw and its catch"}, {1, 200, "a throw of an object, a destructor, a catch by its base"},
        {6, 260, "a throw up a frame, and again"}, {2, 2000, "a cast across"}, {7, 2000, "a cast in a larger class"}};
    cases = rc32_image_base("cases.dll");
    for (int i = 0; i < 5; i++) {
      double best = 1e18;
      for (int k = 0; k < 40; k++) {
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a), work(C, w[i].k), clock_gettime(CLOCK_MONOTONIC, &b);
        double ns = ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / w[i].rounds;
        if (ns < best) best = ns;
      }
      say("%s: %.0f ns\n", w[i].what, best);
    }
    snprintf(p, sizeof p, "rm -rf '%s'", root);
    return system(p) != 0;
  }
  if (ends && cases_dll) {
    snprintf(p, sizeof p, "rm -rf '%s'", root);
    if (system(p)) return 2;
    cases = rc32_image_base("cases.dll");
    call("__set_app_type", 1, 2);
    cxx(10 + ends);
    return 0;
  }
#endif
  if (file_fns) missing += crt_file_probe(C, 1, getenv("FILE_BENCH") != 0);  // (before a locale is set)
  static const struct { const char *name; void (*run)(void); } sections[] = {
      {"start-up", start_up}, {"heap", heap}, {"files", files}, {"texts", texts}, {"other locales", locales},
      {"program", program}, {"names of several functions", merged}};
  for (int k = 0; k < 7; k++) {
    say("== %s\n", sections[k].name);
    sections[k].run();
    if (!k && start_fns) missing += crt_start_probe(C, 1, getenv("BENCH") != 0);  // (before a locale is set)
  }
  // the locale is "C" again, but the native functions are off for good once there was another one (win32_crt.h)
  if (native) __atomic_fetch_and(&w32_crt_special, ~1, __ATOMIC_RELAXED);
#ifdef WITH_CASES
  if (cases_dll) {
    static const char *const names[] = {"C++ exceptions", "structured exceptions", "types", "streams, written",
                                        "streams, read", "streams that throw", "C++, the rest", "C++ exceptions, more",
                                        "casts, more"};
    cases = rc32_image_base("cases.dll");
    for (int k = 0; k < 9; k++) {
      say("== %s\n", names[k]);
      cxx(k);
    }
    // (Microsoft's, translated and alone, stops there: known by its longer list of exports)
    say("== casts that are refused\n");
    if (rc32_image_export(crt, "??_7exception@std@@6B@")) say("  left out\n");
    else cxx(9);
    say("== streams whose buffer throws\n");
    cxx(10);
    say("== threads\n");
    at_once();
  }
#endif
  if (heap_fns) missing += crt_heap_probe(C, 1, 0);
  if (eh_fns) missing += crt_eh_probe(C);
  if (stream_fns) missing += crt_stream_probe(C, 1, 0);
  say("== the end\n");
  snprintf(p, sizeof p, "rm -rf '%s'", root);
  if (system(p)) return 2;
  call("_onexit", 1, w32_hostfn_new("a function for the end", W32_CDECL, 0, f_end, 0));
  call("_cexit", 0);  // what exit does, but for the process's end (Microsoft's exit looks at the main image, and there is none)
  say("_cexit came back\n");
  kernel32("ExitProcess", 1, missing ? 1 : 0);  // the DLLs' end, and this process's
  return 2;
}
