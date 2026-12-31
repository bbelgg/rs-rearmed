// libSystem's C library functions that glibc has under another name, with other numbers, or not at all.
#define _GNU_SOURCE
#include <errno.h>
#include <malloc.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dw.h"

// malloc, realloc, operator new (its nothrow form too) and new[]: a block of up to 32 KiB comes back zeroed, as
// macOS's allocator hands one back (it zeroes a tiny or small block when it is freed; a larger one keeps what it
// held, there as here). The game reads memory it never wrote that macOS gives it as zeros: the main menu's lights
// fade in from such a value, and with glibc's leftovers in it the room was drawn white or black until the fade was
// over (docs/linux/LOG.md, 2026-12-10). calloc and the frees are the host's.
#define DW_ZEROED_MAX 32768

void *dw_malloc(size_t n) { return n <= DW_ZEROED_MAX ? calloc(1, n) : malloc(n); }
DW_FUNCTION("_malloc", dw_malloc);

// What the block grows by, up to its usable end: calloc's block is zero to there, another's may not be. (The
// compiler takes realloc's block to be the n bytes asked for, and with _FORTIFY_SOURCE=3, which Ubuntu 24.04's sets
// by itself, a memset past them stops the program; the empty asm hides where q came from, so the bytes to its usable
// end, which are the block's too, can be written.)
void *dw_realloc(void *p, size_t n) {
  size_t had = p ? malloc_usable_size(p) : 0;
  char *q = realloc(p, n);
  if (q && n <= DW_ZEROED_MAX) {
    size_t now = malloc_usable_size(q);
    __asm__("" : "+r"(q));
    if (now > had) memset(q + had, 0, now - had);
  }
  return q;
}
DW_FUNCTION("_realloc", dw_realloc);

// The host's operator new, which throws std::bad_alloc where the game's would, then zeroed.
void *_Znwm(size_t n);
void *_Znam(size_t n);
void *dw_operator_new(size_t n) {
  void *p = _Znwm(n);
  if (n <= DW_ZEROED_MAX) memset(p, 0, n);
  return p;
}
DW_FUNCTION("__Znwm", dw_operator_new);
void *dw_operator_new_array(size_t n) {
  void *p = _Znam(n);
  if (n <= DW_ZEROED_MAX) memset(p, 0, n);
  return p;
}
DW_FUNCTION("__Znam", dw_operator_new_array);
// The nothrow form: no block, no exception, and nothing to zero.
void *_ZnwmRKSt9nothrow_t(size_t n, const void *nothrow);
void *dw_operator_new_nothrow(size_t n, const void *nothrow) {
  void *p = _ZnwmRKSt9nothrow_t(n, nothrow);
  if (p && n <= DW_ZEROED_MAX) memset(p, 0, n);
  return p;
}
DW_FUNCTION("__ZnwmRKSt9nothrow_t", dw_operator_new_nothrow);

// __bzero: what Apple's compiler makes of a memset to zero.
void dw_bzero(void *p, size_t n) { memset(p, 0, n); }
DW_FUNCTION("___bzero", dw_bzero);

// memset_pattern16: the 16 bytes repeated over the buffer, the last repeat cut short.
void dw_memset_pattern16(void *dst, const void *pattern, size_t n) {
  char *d = dst;
  for (; n >= 16; d += 16, n -= 16) memcpy(d, pattern, 16);
  memcpy(d, pattern, n);
}
DW_FUNCTION("_memset_pattern16", dw_memset_pattern16);

// strncpy: the bytes copied first, as by memmove, and the rest padded after, as macOS's does. The game calls it with
// overlapping buffers: its path tidying (efd's PathRemoveDotDots) takes each "/./" out with strncpy(p, p + 2,
// strlen(p + 2) + 1). glibc's can write over source it has yet to read: x86-64's in glibc 2.35, on a processor without
// AVX2, garbled some of the animated models' .nif and .kf paths at most alignments; its generic one, arm64's, pads
// first, writes the NUL inside the source, and cut each such path two characters short. Either way those models never
// loaded and the game's boot never finished: Play Song did nothing.
char *dw_strncpy(char *dst, const char *src, size_t n) {
  size_t len = strnlen(src, n);
  memmove(dst, src, len);
  memset(dst + len, 0, n - len);
  return dst;
}
DW_FUNCTION("_strncpy", dw_strncpy);

// memcpy and __memcpy_chk: as memmove, as macOS's are. Apple's memcpy has been safe over overlapping buffers for
// years, by design, and the game makes such a copy: a wide string's assign (in the function at 0x100ccbd90) moves 452
// bytes 448 bytes forward, over the source's last 4. glibc's arm64 memcpy copies forwards above 128 bytes, writes
// over those 4 before it reads them, and ends the copy with the string's first 4 bytes in their place; x86-64's gave
// that copy whole in every version tried, glibc 2.35's SSSE3 one too (that one goes wrong only the other way round).
// memmove costs a few instructions more, on long copies alone.
void *__memmove_chk(void *dst, const void *src, size_t n, size_t dstlen);
void *dw_memcpy(void *dst, const void *src, size_t n) { return memmove(dst, src, n); }
DW_FUNCTION("_memcpy", dw_memcpy);
void *dw_memcpy_chk(void *dst, const void *src, size_t n, size_t dstlen) { return __memmove_chk(dst, src, n, dstlen); }
DW_FUNCTION("___memcpy_chk", dw_memcpy_chk);

// __exp10, __exp10f: what Apple's compiler makes of pow(10, x). As pow, which is exact where the result is (a
// thousand for 3): glibc's own exp10 is that only from 2.39.
double dw_exp10(double x) { return pow(10.0, x); }
DW_FUNCTION("___exp10", dw_exp10);
float dw_exp10f(float x) { return powf(10.0f, x); }
DW_FUNCTION("___exp10f", dw_exp10f);

// __sincosf_stret: both at once, returned as a pair of floats in one register, as a C struct of two is.
struct dw_float2 {
  float sin, cos;
};
struct dw_float2 dw_sincosf_stret(float x) {
  struct dw_float2 r;
  sincosf(x, &r.sin, &r.cos);
  return r;
}
DW_FUNCTION("___sincosf_stret", dw_sincosf_stret);

// ___mb_cur_max: MB_CUR_MAX is a call on Darwin. One byte a character: the C locale.
int dw_mb_cur_max(void) { return 1; }
DW_FUNCTION("____mb_cur_max", dw_mb_cur_max);

// mbtowc, wctomb: a character is its byte in Darwin's C locale, past ASCII too, where glibc's C locale has none there
// (both answer -1). The game writes a text of its JSON with them and reads it back (0x100105d00, 0x100104e20), a byte
// past ASCII as \u00C3: with glibc's an accented letter of a player's name, or of a tone's, was left out of the save.
int dw_mbtowc(wchar_t *w, const char *s, size_t n) {
  if (!s) return 0;
  if (!n) return -1;
  if (w) *w = (unsigned char)*s;
  return *s != 0;
}
DW_FUNCTION("_mbtowc", dw_mbtowc);
int dw_wctomb(char *s, wchar_t w) {
  if (!s) return 0;
  if (w < 0 || w > 255) return -1;
  *s = (char)w;
  return 1;
}
DW_FUNCTION("_wctomb", dw_wctomb);

// setlocale: the game stays in the C locale whatever it asks for (the rune table of dw_rune.c is that locale's,
// and numbers are read and written with a point on every machine), so nothing reaches the host's setlocale.
// The category numbers differ too (LC_ALL is 0 on Darwin and 6 here), which then does not matter.
char *dw_setlocale(int category, const char *locale) {
  (void)category, (void)locale;
  return "C";
}
DW_FUNCTION("_setlocale", dw_setlocale);

// strerror: of a Darwin number.
char *dw_strerror(int darwin) {
  static __thread char unknown[40];
  if (darwin == 0) return strerror(0);
  for (int host = 1; host < 140; host++)
    if (dw_errno_from_host(host) == darwin && !(darwin == 5 && host != EIO)) return strerror(host);
  snprintf(unknown, sizeof unknown, "Unknown error: %d", darwin);
  return unknown;
}
DW_FUNCTION("_strerror", dw_strerror);

// system: the game never runs a command. On the Mac the network guard stops the one the game has (opening a web
// page); here none starts at all.
int dw_system(const char *command) {
  dw_log("system(\"%s\") not run", command ? command : "");
  return command ? -1 : 0;  // system(NULL) asks whether there is a shell: no
}
DW_FUNCTION("_system", dw_system);

// --- signals ---
// The numbers differ from 7 on (Darwin's SIGBUS is 10, Linux's 7). Faults are the loader's to report, so the
// game's handlers for them are taken and never installed; to ignore a signal or restore its default is done;
// any other handler of the game's is noted and not installed, as nothing sends the game those signals.
static int host_signal(int darwin) {
  static const signed char k[] = {0, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, -1 /* SIGEMT */, SIGFPE,
                                  SIGKILL, SIGBUS, SIGSEGV, SIGSYS, SIGPIPE, SIGALRM, SIGTERM, SIGURG, SIGSTOP,
                                  SIGTSTP, SIGCONT, SIGCHLD, SIGTTIN, SIGTTOU, SIGIO, SIGXCPU, SIGXFSZ, SIGVTALRM,
                                  SIGPROF, SIGWINCH, -1 /* SIGINFO */, SIGUSR1, SIGUSR2};
  return darwin > 0 && darwin < (int)sizeof k ? k[darwin] : -1;
}

static int is_fault(int host) {
  return host == SIGSEGV || host == SIGBUS || host == SIGILL || host == SIGFPE || host == SIGABRT || host == SIGTRAP;
}

static int set_disposition(int darwin, uintptr_t handler) {
  int host = host_signal(darwin);
  if (host < 0) {
    if (darwin == 7 || darwin == 29) return 0;  // a signal Linux has not: nothing ever sends it
    errno = EINVAL;
    return -1;
  }
  if (is_fault(host)) return 0;
  if (handler > 1) {  // 0 is SIG_DFL and 1 SIG_IGN, on both
    dw_log("a handler for signal %d (Darwin's number) is not installed", darwin);
    return 0;
  }
  return signal(host, handler ? SIG_IGN : SIG_DFL) == SIG_ERR ? -1 : 0;
}

void *dw_signal(int sig, void *handler) {
  if (set_disposition(sig, (uintptr_t)handler)) return (void *)-1;  // SIG_ERR
  return NULL;                                                      // the old one: the default
}
DW_FUNCTION("_signal", dw_signal);

// Darwin's struct sigaction: the handler, a 4-byte mask, the flags.
struct dw_sigaction {
  void *handler;
  uint32_t mask;
  int flags;
};

int dw_sigaction(int sig, const struct dw_sigaction *act, struct dw_sigaction *old) {
  if (old) memset(old, 0, sizeof *old);
  return act ? set_disposition(sig, (uintptr_t)act->handler) : 0;
}
DW_FUNCTION("_sigaction", dw_sigaction);

// --- the terminal: there is none ---
static int no_terminal(void) {
  errno = ENOTTY;
  return -1;
}
int dw_tcgetattr(int fd, void *termios) {
  (void)fd, (void)termios;
  return no_terminal();
}
DW_FUNCTION("_tcgetattr", dw_tcgetattr);

int dw_tcsetattr(int fd, int actions, const void *termios) {
  (void)fd, (void)actions, (void)termios;
  return no_terminal();
}
DW_FUNCTION("_tcsetattr", dw_tcsetattr);

#ifdef __ANDROID__
// --- what bionic has in no library: bzero, a macro there, and compiler-rt's functions, which each library has to
// itself ---
void dw_bzero_bionic(void *p, size_t n) { memset(p, 0, n); }
DW_ANDROID_FUNCTION("_bzero", dw_bzero_bionic);

unsigned __int128 dw_udivti3(unsigned __int128 a, unsigned __int128 b) { return a / b; }
DW_ANDROID_FUNCTION("___udivti3", dw_udivti3);

unsigned __int128 dw_umodti3(unsigned __int128 a, unsigned __int128 b) { return a % b; }
DW_ANDROID_FUNCTION("___umodti3", dw_umodti3);
#endif
