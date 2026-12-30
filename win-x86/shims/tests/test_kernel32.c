// The parts of kernel32 and ntdll that only the C runtimes ask for (win32_kernel32.c, win32_ntdll.c): the locales by
// name and what is known of en-US, the console that isn't one, the clock, the bit sets of scanf, Wine's messages, and the
// names of files as the wide functions have them: any name that is on the disk is found and comes back as it is.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "audio/audio.h"
#include "rc32.h"
#include "steam/steam32.h"
#include "win32_shims.h"

// What the two files need of the rest of the seam
int lp_frame_on = 0;
void lp_frame_event(int kind, uint64_t ns, uint64_t amount) {}
uint64_t lp_frame_now(void) { return 0; }
uint32_t audio_import(const char *name) { return 0; }
int steam32_dll_blocked(const char *name) { return 0; }
int w32_host_dll(const char *dll) { return 0; }
rc_fn w32_import(const char *name) { return 0; }
uint32_t w32_proc_cell(const char *name, rc_fn fn) { return 0; }
int rs_gfx_flush_cache(double max_seconds) { return 0; }  // (a Mac's linker leaves no weak name open)

static int fails;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

extern const w32_dll w32_dll_kernel32, w32_dll_ntdll;
static rc_ctx *c;
// a call in the import convention: arguments at esp, no return address. A stdcall function takes them off
static uint32_t call(const w32_dll *dll, const char *name, int cdecl, int n, const uint32_t *a) {
  uint32_t esp = (uint32_t)c->r[4];
  for (; dll; dll = dll->more)
    for (int k = 0; k < dll->n; k++) {
      if (strcmp(dll->fns[k].name, name)) continue;
      c->r[4] = esp - 4 * (uint32_t)n;
      for (int j = 0; j < n; j++) w32_wr32((uint32_t)c->r[4] + 4 * (uint32_t)j, a[j]);
      dll->fns[k].fn(c);
      CHECK((uint32_t)c->r[4] == (cdecl ? esp - 4 * (uint32_t)n : esp));
      c->r[4] = esp;
      return (uint32_t)c->r[0];
    }
  fprintf(stderr, "FAIL: no %s\n", name);
  exit(1);
}
#define K(name, n, ...) call(&w32_dll_kernel32, name, 0, n, (uint32_t[8]){__VA_ARGS__})
#define N(name, n, ...) call(&w32_dll_ntdll, name, 0, n, (uint32_t[8]){__VA_ARGS__})
#define W(name, n, ...) call(&w32_dll_ntdll, name, 1, n, (uint32_t[8]){__VA_ARGS__})

static uint32_t text(const char *s) {
  uint32_t g = w32_heap_alloc((uint32_t)strlen(s) + 1);
  strcpy(RC32_H(g), s);
  return g;
}
static uint32_t wide(const char *s) {
  uint32_t n = (uint32_t)strlen(s) + 1, g = w32_heap_alloc(2 * n);
  w32_put_wstr(g, n, s);
  return g;
}
static uint32_t buf;
static const char *said(void) {  // the wide text in buf
  static char s[256];
  return w32_wstr(buf, s, sizeof s);
}

static int seen;
static uint64_t on_locale(rc_ctx *cc, uint32_t self, const uint32_t *a) {
  char n[16];
  seen += !strcmp(w32_wstr(a[0], n, sizeof n), "en-US") && a[2] == 0x1234;
  return 1;
}
static void locales(void) {
  uint32_t us = wide("en-US"), none = wide(""), fr = wide("fr-FR");
  CHECK(K("LocaleNameToLCID", 2, us, 0, 0, 0, 0) == 0x409 && K("LocaleNameToLCID", 2, 0, 0, 0, 0, 0) == 0x409);
  CHECK(K("LocaleNameToLCID", 2, none, 0, 0, 0, 0) == 0x7f && K("LocaleNameToLCID", 2, fr, 0, 0, 0, 0) == 0);
  CHECK(K("IsValidLocaleName", 1, us, 0, 0, 0, 0) && !K("IsValidLocaleName", 1, fr, 0, 0, 0, 0));
  CHECK(K("LCIDToLocaleName", 4, 0x409, buf, 85, 0, 0) == 6 && !strcmp(said(), "en-US"));
  CHECK(K("GetUserDefaultLocaleName", 2, buf, 85, 0, 0, 0) == 6 && !strcmp(said(), "en-US"));
  CHECK(K("GetUserDefaultLocaleName", 2, buf, 3, 0, 0, 0) == 0);  // no room
  CHECK(K("EnumSystemLocalesEx", 4, w32_hostfn_new("locale", W32_STDCALL, 3, on_locale, 0), 0, 0x1234, 0, 0) == 1 && seen == 1);

  static const struct { uint32_t type; const char *is; } info[] = {
      {0x1, "0409"}, {0x14, "$"}, {0x15, "USD"}, {0x16, "."}, {0x17, ","}, {0x18, "3;0"}, {0x50, ""}, {0x51, "-"},
      {0x2a, "Monday"}, {0x30, "Sunday"}, {0x31, "Mon"}, {0x37, "Sun"}, {0x38, "January"}, {0x43, "December"},
      {0x44, "Jan"}, {0x4f, "Dec"}, {0x1001, "English"}, {0x1002, "United States"}};
  for (size_t k = 0; k < sizeof info / sizeof info[0]; k++) {
    uint32_t n = (uint32_t)strlen(info[k].is) + 1, type = info[k].type | 0x80000000u;  // LOCALE_NOUSEROVERRIDE
    CHECK(K("GetLocaleInfoEx", 4, us, type, 0, 0, 0) == n);
    CHECK(K("GetLocaleInfoEx", 4, us, type, buf, 128, 0) == n && !strcmp(said(), info[k].is));
  }
  static const struct { uint32_t type, is; } number[] = {
      {0x19, 2}, {0x1a, 2}, {0x52, 3}, {0x53, 0}, {0x54, 1}, {0x55, 0}, {0x56, 1}, {0x57, 0}, {0x1004, 1252}};
  for (size_t k = 0; k < sizeof number / sizeof number[0]; k++)  // LOCALE_RETURN_NUMBER
    CHECK(K("GetLocaleInfoEx", 4, us, number[k].type | 0x20000000u, buf, 2, 0) == 2 && w32_rd32(buf) == number[k].is);
  CHECK(!K("GetLocaleInfoEx", 4, fr, 0x1001, buf, 128, 0) && !K("GetLocaleInfoEx", 4, us, 0x7777, buf, 128, 0));

  uint32_t ascii = w32_heap_alloc(128), types = w32_heap_alloc(256);
  for (uint32_t k = 0; k < 128; k++) *(char *)RC32_H(ascii + k) = (char)k;
  CHECK(K("GetStringTypeExA", 5, 0x409, 1, ascii, 128, types));
  for (int k = 0; k < 128; k++) {
    uint16_t t = ((uint16_t *)RC32_H(types))[k];
    CHECK(!(t & 0x100) == !isalpha(k) && !(t & 4) == !isdigit(k) && !(t & 8) == !isspace(k) && !(t & 0x10) == !ispunct(k));
  }
}

static void environment(void) {
  K("SetEnvironmentVariableA", 2, text("NAMED"), text("value"), 0, 0, 0);
  uint32_t g = K("GetEnvironmentStringsA", 0, 0, 0, 0, 0, 0), found = 0;
  for (const char *s = RC32_H(g); *s; s += strlen(s) + 1) found += !strcmp(s, "NAMED=value");
  CHECK(found == 1 && K("FreeEnvironmentStringsA", 1, g, 0, 0, 0, 0));
  CHECK(!K("VerifyConsoleIoHandle", 1, 0x1000, 0, 0, 0, 0) && !K("ReadConsoleInputA", 4, 0x1000, buf, 1, buf, 0));
  CHECK(K("IsBadStringPtrW", 2, 0x10, 5, 0, 0, 0) && !K("IsBadStringPtrW", 2, g, 5, 0, 0, 0));
}

static void time_and_bits(void) {
  uint32_t t = w32_heap_alloc(8), u = w32_heap_alloc(8);
  N("NtQuerySystemTime", 1, t, 0, 0, 0, 0), K("GetSystemTimeAsFileTime", 1, u, 0, 0, 0, 0);
  uint64_t a, b;
  memcpy(&a, RC32_H(t), 8), memcpy(&b, RC32_H(u), 8);
  CHECK(b - a < 10000000);                                                                  // the same second
  CHECK(a / 10000000 - 11644473600ull - (uint64_t)time(0) + 2 < 4);                         // and this one
  CHECK(N("RtlTimeToSecondsSince1970", 2, t, u, 0, 0, 0) == 1 && w32_rd32(u) == a / 10000000 - 11644473600ull);
  w32_wr64(t, 11644473600ull * 10000000 - 1);  // before 1970
  CHECK(N("RtlTimeToSecondsSince1970", 2, t, u, 0, 0, 0) == 0 && w32_rd32(u) == a / 10000000 - 11644473600ull);

  // the bit sets against a set of bytes
  uint32_t map = w32_heap_alloc(8), words = w32_heap_alloc(32), s = 1;
  uint8_t set[256] = {0};
  N("RtlInitializeBitMap", 3, map, words, 256, 0, 0);
  for (int k = 0; k < 3000; k++) {
    s = s * 1103515245 + 12345;
    uint32_t at = s >> 8 & 0xff, n = s >> 16 & 0xf, set1 = 1, clear = 1, in = n && at + n <= 256;
    for (uint32_t j = at; in && j < at + n; j++) set1 &= set[j], clear &= !set[j];
    CHECK(N("RtlAreBitsSet", 3, map, at, n, 0, 0) == (in && set1) && N("RtlAreBitsClear", 3, map, at, n, 0, 0) == (in && clear));
    if (k % 100 == 0) memset(set, 0, 256), memset(RC32_H(words), 0, 32);
    if (k % 7 == 0 && in) N("RtlSetBits", 3, map, at, n, 0, 0), memset(set + at, 1, n);
  }
  CHECK(!N("RtlAreBitsSet", 3, map, 250, 7, 0, 0) && !N("RtlAreBitsClear", 3, map, 0xffffffffu, 2, 0, 0));
}

static void messages(void) {  // a Wine DLL's: the header, a text it keeps, the text
  int fd[2], err = dup(2);
  char out[256] = "";
  if (pipe(fd)) return;
  fflush(stderr), dup2(fd[1], 2), close(fd[1]);
  uint32_t channel = w32_heap_alloc(16), kept[40];
  strcpy((char *)RC32_H(channel) + 1, "seh");
  W("__wine_dbg_header", 3, 1, channel, text("terminate"), 0, 0);
  for (int k = 0; k < 40; k++) {
    char t[8];
    snprintf(t, sizeof t, "ended%d", k);
    kept[k] = W("__wine_dbg_strdup", 1, text(t), 0, 0, 0, 0);
  }
  W("__wine_dbg_output", 1, kept[39], 0, 0, 0, 0);
  K("WriteConsoleA", 5, 0x1000, text("\nraw..."), 5, buf, 0);
  fflush(stderr), dup2(err, 2), close(err);
  ssize_t n = read(fd[0], out, sizeof out - 1);
  close(fd[0]);
  CHECK(n > 0 && !strcmp(out, "wine: seh:terminate: ended39\nraw.") && w32_rd32(buf) == 5);
  for (int k = 8; k < 40; k++) CHECK(atoi((char *)RC32_H(kept[k]) + 5) == k);  // the last 32 are kept
}

// S to UTF-16 and back by the code page cp: whether the bytes are the same again
static int comes_back(uint32_t cp, const char *s) {
  uint32_t g = text(s), w = w32_heap_alloc(256), b = w32_heap_alloc(256);
  uint32_t n = K("MultiByteToWideChar", 6, cp, 1, g, 0xffffffffu, w, 128);
  CHECK(n && n == K("MultiByteToWideChar", 6, cp, 1, g, 0xffffffffu, 0, 0));
  uint32_t k = K("WideCharToMultiByte", 8, cp, 0, w, 0xffffffffu, b, 256, 0, 0);
  CHECK(k == K("WideCharToMultiByte", 8, cp, 0, w, 0xffffffffu, 0, 0, 0, 0));
  return k == strlen(s) + 1 && !strcmp(RC32_H(b), s);
}
static void names(void) {
  // UTF-8; then what is none: Latin-1, a sequence cut off, a byte that only goes on, one too many of them, "/" in two
  // bytes, half a surrogate pair, one past the last character
  static const char *const good[] = {"plain", "\xc3\x96yster", "\xe6\x97\xa5\xe6\x9c\xac", "\xf0\x9f\x8e\xb8", "\xef\xbf\xbd"},
                    *const odd[] = {"\xd6yster", "caf\xe9", "a\xe6\x97", "\x80", "\xc3\x96\x96", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80"};
  char dir[] = "/tmp/test_kernel32_XXXXXX", p[256];
  CHECK(mkdtemp(dir) != 0);
  setenv("LP_USER_DIR", dir, 1), setenv("LP_GAME_DIR", dir, 1);
  snprintf(p, sizeof p, "%s/c", dir), mkdir(p, 0755);
  int made = 0, found = 0;
  for (size_t k = 0; k < sizeof good / sizeof good[0] + sizeof odd / sizeof odd[0]; k++) {
    size_t n = sizeof good / sizeof good[0];
    const char *s = k < n ? good[k] : odd[k - n];
    CHECK(comes_back(W32_CP_NAMES, s) && (k >= n || comes_back(65001, s)));
    snprintf(p, sizeof p, "%s/c/%s", dir, s);
    FILE *f = fopen(p, "w");  // (a Mac's disk takes no name that isn't UTF-8)
    if (f) made++, fclose(f);
  }
  CHECK(K("MultiByteToWideChar", 6, 65001, 0, text("caf\xe9"), 0xffffffffu, buf, 128) == 5 && ((uint16_t *)RC32_H(buf))[3] == 0xfffd);
  uint32_t fd = w32_heap_alloc(600), h = K("FindFirstFileW", 2, wide("C:\\*"), fd);
  CHECK(h != 0xffffffffu);
  do {
    char win[300], host[512], name[256];
    snprintf(win, sizeof win, "C:\\%s", w32_wstr(fd + 44, name, sizeof name));
    if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
    found += K("GetFileAttributesW", 1, wide(win)) == 0x20 && !access(w32_path(win, host, sizeof host), F_OK);
    unlink(host);
  } while (K("FindNextFileW", 2, h, fd));
  K("FindClose", 1, h);
  CHECK(found == made && made >= 5);
  snprintf(p, sizeof p, "%s/c", dir);
  CHECK(!rmdir(p) && !rmdir(dir));
}

int main(void) {
  if (rc32_mem_init()) return 1;
  c = rc32_thread_ctx();
  buf = w32_heap_alloc(512);
  locales();
  environment();
  time_and_bits();
  messages();
  names();
  printf("test_kernel32: %s\n", fails ? "FAILED" : "OK");
  return fails != 0;
}
