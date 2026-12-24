// Learn & Play's own code, translated, called from a test without the game running: the program's start as far as its
// code image, its C runtime's two DLLs and its C++ statics, on a thread with the game's stack. Built and linked by
// library_compare.sh beside this file. A test includes this, calls start(argc, argv, run) in main, and in run calls the
// game's functions by their image addresses.
#ifndef LP_GAME_CODE_H
#define LP_GAME_CODE_H

#include <pthread.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_guestobj.h"
#include "win32_native.h"

static rc_ctx *C;
static int checks, fails;
#define CHECK(cond, ...)                       \
  do {                                         \
    checks++;                                  \
    if (!(cond) && fails++ < 40) {             \
      fprintf(stderr, "DIFFERS " __VA_ARGS__); \
      fprintf(stderr, "\n");                   \
    }                                          \
  } while (0)
#define SLOTS(t) (int)(sizeof(t) / sizeof *(t))
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static uint32_t galloc(uint32_t n) {
  uint32_t g = w32_galloc(n);
  if (!g) fprintf(stderr, "no guest memory\n"), exit(2);
  return g;
}

// --- a function of the game's, and what one has to keep ------------------------------------------------------------
#define KEPT 4
static uint32_t method(uint32_t fn, uint32_t self, const uint32_t *a, int n) {
  static const int kept[KEPT] = {3, 5, 6, 7};  // ebx, ebp, esi, edi
  uint32_t esp = (uint32_t)C->r[4];
  for (int k = 0; k < KEPT; k++) C->r[kept[k]] = 0x11111111u * (uint32_t)(k + 1);
  uint32_t r = rc32_call(C, fn, a, n, self, 0, 0);
  for (int k = 0; k < KEPT; k++)
    CHECK(C->r[kept[k]] == 0x11111111u * (uint32_t)(k + 1), "0x%x: register %d", fn, kept[k]);
  CHECK((uint32_t)C->r[4] == esp, "0x%x: the stack", fn);
  return r;
}
#define METHOD(fn, self, ...) method(fn, self, (uint32_t[]){__VA_ARGS__}, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4))

// --- a function the translator can't read --------------------------------------------------------------------------
// A call of one ends the program (rc_fail). attempt(f, x) runs f(x), and is 0 when it came to that, with the guest's
// registers, its stack and its exception frames as they were.
static jmp_buf g_failed;
static int g_attempt;
extern void (*rc_fail_hook)(const char *why);
static void on_fail(const char *why) {
  if (g_attempt && strstr(why, "untranslated")) longjmp(g_failed, 1);
}
static __attribute__((unused, noinline)) int attempt(void (*f)(void *), void *x) {
  rc_ctx was = *C;
  uint32_t frames = w32_rd32(C->fs);
  rc32_resume_rec *mark = rc32_resume_enter(C, 0, NULL, 0);
  volatile int went = 0;
  rc_fail_hook = on_fail;
  if (!setjmp(g_failed)) {
    g_attempt = 1;
    f(x);
    went = 1;
  } else {
    *C = was, w32_wr32(C->fs, frames);
  }
  g_attempt = 0;
  rc32_resume_leave(C, mark);
  return went;
}

// --- the start of the program without the game (lp_main.c's) -------------------------------------------------------
extern rc32_module msvcr100_rc32_mod, msvcp100_rc32_mod;
int w32_crtmath_register(void);
const unsigned char *lp_crt_file(const char *dll, size_t *n);  // Wine's two are in the program (lp_main.c's weak one: none)
rc32_image *rc32_image_add_data(rc32_module *m, const char *path, const uint8_t *d, size_t len);  // rc32_image.c
static void (*g_run)(void);
static void *guest(void *p) {
  (void)p;
  C = rc32_thread_ctx();
  if (rc32_images_init(C)) fprintf(stderr, "a DLL failed to start\n"), exit(2);
  // the game's C++ statics, as its start-up code makes them (0x1adb6f8, 0x1adb72d)
  if (rc32_call(C, 0x1adc322, (uint32_t[]){0x1c49d6c, 0x1c49d7c}, 2, 0, 0, 0))
    fprintf(stderr, "_initterm_e failed\n"), exit(2);
  rc32_call(C, 0x1adc31c, (uint32_t[]){0x1c3796c, 0x1c49d68}, 2, 0, 0, 0);
  g_run();
  printf("%d checks, %d differences\n", checks, fails);
  fflush(NULL);
  _exit(fails != 0);
}
static int start(int argc, char **argv, void (*run)(void)) {  // argv: IMAGE DLLS, the test's own after them
  if (argc < 3) return fprintf(stderr, "usage: %s IMAGE DLLS\n", argv[0]), 2;
  g_run = run;
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (rc32_mem_init()) return 2;
  w32_init();
  static const struct {
    rc32_module *m;
    const char *file;
  } dll[] = {{&msvcr100_rc32_mod, "msvcr100.dll"}, {&msvcp100_rc32_mod, "msvcp100.dll"}};
  for (int k = 0; k < SLOTS(dll); k++) {
    char path[4096];
    size_t n;
    const unsigned char *own = lp_crt_file(dll[k].file, &n);
    snprintf(path, sizeof path, "%s/%s", own ? "the program's own" : argv[2], dll[k].file);
    if (!(own ? rc32_image_add_data(dll[k].m, path, own, n) : rc32_image_add(dll[k].m, path)))
      return fprintf(stderr, "cannot map %s\n", path), 2;
  }
  if (!rc32_image_add(&rc32_mod, argv[1])) return fprintf(stderr, "cannot map %s\n", argv[1]), 2;
  w32_crtmath_register(), w32_crtmem_register(), w32_crtfmt_register(&msvcr100_rc32_mod);
  if (rc32_images_bind()) return 2;
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 256u << 20);  // translated code nests deeper there than the x86 code on its own
  pthread_t t;
  if (pthread_create(&t, &a, guest, NULL)) return 2;
  pthread_join(t, NULL);
  return 2;
}

#endif
