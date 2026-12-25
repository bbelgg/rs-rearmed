// What the tests of the native forms of the Mac game's busiest functions share (overrides/src/busy.h): scene_test.c,
// drawing_test.c, effects_test.c, loops_test.c.
//
//   <module>_test IMAGE [--write FILE | --against FILE]
//
// On x86-64 the game's image is loaded as the program loads it, and each case is given to the game's own machine code,
// whose answer is kept in FILE, and to the native function. On arm64 there is no code of the game's to run: the image
// is there for its numbers, and the native function is held to the answers in FILE. So a case is made of numbers alone
// (busy_rnd, the same on both), and an answer has no address in it. A method of a made-up object is a C function of
// the test's own, on either.
//
//   uint64_t out[4];                                  // rax, rdx, xmm0, xmm1
//   float y[N], z[N];
//   busy_game(RC_ADDR(f), args, 3, fl, 1, out);       // x86-64: the game's own, into y (arm64: nothing)
//   busy_answer(y, sizeof y);                         // written on x86-64, read on arm64
//   busy_native(RC_FN(f), args, 3, fl, 1, out);       // on a fresh copy, z
//   BUSY_CHECK(!memcmp(y, z, sizeof y), "case %d", k);
#ifndef RS_BUSY_TEST_H
#define RS_BUSY_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "busy.h"
#include "rc_rt.h"

static int busy_failures, busy_checks;
#define BUSY_CHECK(cond, ...)                      \
  do {                                             \
    busy_checks++;                                 \
    if (!(cond) && busy_failures++ < 20) {         \
      fprintf(stderr, "FAILED: " __VA_ARGS__);     \
      fprintf(stderr, "\n");                       \
    }                                              \
  } while (0)

static uint64_t busy_seed = 88172645463325252ull;
static inline uint64_t busy_rnd(uint64_t n) {
  busy_seed ^= busy_seed << 13, busy_seed ^= busy_seed >> 7, busy_seed ^= busy_seed << 17;
  return n ? busy_seed % n : busy_seed;
}

// The answers' file
static FILE *busy_file;
static int busy_reading;
static inline void busy_answer(void *p, size_t n) {
  if (!busy_file) return;
  if (busy_reading ? fread(p, 1, n, busy_file) != n : fwrite(p, 1, n, busy_file) != n) {
    fprintf(stderr, "the answers' file: %s\n", busy_reading ? "too short, another test's?" : "not written");
    exit(2);
  }
}

// The native function, called as translated code calls it: a context of its own, the return address on its stack. What
// the caller keeps (rbx, rbp, r12 to r15, the stack) is to be as it was.
static inline void busy_native(rc_fn fn, const uint64_t *ints, int ni, const uint64_t *fl, int nf, uint64_t out[4]) {
  static _Thread_local uint64_t stack[1 << 16] __attribute__((aligned(16)));
  static const int order[6] = {7, 6, 2, 1, 8, 9}, kept[6] = {3, 5, 12, 13, 14, 15};
  static _Thread_local rc_ctx *own;
  rc_ctx *c = own ? own : (own = rc_thread_ctx());
  const rc_ctx before = *c;
  uint64_t *sp = stack + (1 << 16) - 64;
  for (int i = 0; i < 16; i++) c->r[i] = 0x5a5a5a5a00000000ull + (uint64_t)i;
  for (int i = 0; i < 16; i++) c->x[i] = (rc_v128){0x7fc0dead7fc0deadull, 0x7fc0dead7fc0deadull};
  for (int i = 0; i < ni && i < 6; i++) c->r[order[i]] = ints[i];
  for (int i = 6; i < ni; i++) sp[i - 6] = ints[i];
  for (int i = 0; i < nf && i < 8; i++) c->x[i] = (rc_v128){fl[i], 0};
  *--sp = 0x5e7;
  c->r[4] = (uint64_t)(uintptr_t)sp;
  fn(c);
  int same = c->r[4] == (uint64_t)(uintptr_t)(sp + 1);
  for (int i = 0; i < 6; i++) same &= c->r[kept[i]] == 0x5a5a5a5a00000000ull + (uint64_t)kept[i];
  BUSY_CHECK(same, "a native function left the caller's registers or stack otherwise");
  out[0] = c->r[0], out[1] = c->r[2], out[2] = c->x[0][0], out[3] = c->x[1][0];
  *c = before;
}

#if defined(__x86_64__)
#include "rsl.h"
// The game's own machine code. 1: it ran
static inline int busy_game(uint64_t addr, const uint64_t *ints, int ni, const uint64_t *fl, int nf, uint64_t out[4]) {
  rc_call_guest_ex(RC_A(addr), ints, ni, fl, nf, out);
  return 1;
}
static inline int busy_image(const char *path, int argc, char **argv, char **envp) {
  setenv("RS_DARWIN_LOG", "0", 1);
  rsl_info info;
  if (rsl_load(path, 0, &info)) return 1;
  rsl_direct_image(info.lo, info.hi);
  rsl_run_initializers(argc, argv, envp);
  return 0;
}
#else
#include <dlfcn.h>
static inline int busy_game(uint64_t addr, const uint64_t *ints, int ni, const uint64_t *fl, int nf, uint64_t out[4]) {
  (void)addr, (void)ints, (void)ni, (void)fl, (void)nf;
  memset(out, 0, 32);
  return 0;
}
// The runtime with no translation: no function of the game's is there to be called (rc_fail says so), and an import is
// the C library's function of its name, or none
typedef struct {
  uint64_t vmaddr;
  rc_fn fn;
} rc_entry;
const rc_entry rc_table[1];
const int rc_table_len = 0;
static void busy_no_import(void) {
  fprintf(stderr, "the test: an import that the C library doesn't have was called\n");
  abort();
}
void *rc_image_bind(const char *dylib, const char *name, int lazy) {
  (void)dylib, (void)lazy;
  void *f = dlsym(RTLD_DEFAULT, *name == '_' ? name + 1 : name);
  return f ? f : (void *)(uintptr_t)busy_no_import;
}
static inline int busy_image(const char *path, int argc, char **argv, char **envp) {
  (void)argc, (void)argv, (void)envp;
  return rc_image_load(path);
}
#endif

static inline int busy_main(const char *what, void (*run)(void), int argc, char **argv, char **envp) {
  if (argc != 2 && argc != 4) return fprintf(stderr, "usage: %s IMAGE [--write FILE | --against FILE]\n", argv[0]), 2;
  if (argc == 4) {
    busy_reading = !strcmp(argv[2], "--against");
    if (!(busy_file = fopen(argv[3], busy_reading ? "rb" : "wb"))) return perror(argv[3]), 2;
  }
#if !defined(__x86_64__)
  if (!busy_reading) return fprintf(stderr, "on arm64 --against FILE, the answers x86-64's --write kept\n"), 2;
#endif
  if (busy_image(argv[1], argc, argv, envp)) return 1;
  run();
  if (busy_file && busy_reading && fgetc(busy_file) != EOF) BUSY_CHECK(0, "the answers' file has more than was asked");
  if (busy_file && fclose(busy_file)) return perror(argv[3]), 2;
  if (busy_failures) printf("%s: %d of %d checks failed\n", what, busy_failures, busy_checks);
  else printf("%s: all %d checks passed\n", what, busy_checks);
  return busy_failures != 0;
}

#endif
