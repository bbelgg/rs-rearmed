// What the comparisons of this folder share: the program without the game started as lp_main.c does, a call as the game
// makes it, made-up numbers. Each has a compare_all; engine_compare.sh builds and runs them.
//
//   PROGRAM IMAGE DLLS [ROUNDS]
//     IMAGE     the game's code image (lp_game.exe beside the program, build/image of an install)
//     DLLS      the folder with Microsoft's msvcr100.dll and msvcp100.dll, where the build has them (else Wine's)
//     ROUNDS    how much of each (3000)
//   env COMPARE_SEED=N: other made-up inputs
//
// Nothing of the game's is printed: counts, times, and for a difference the number of the case.
#ifndef ENGINE_COMPARE_H
#define ENGINE_COMPARE_H
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "lp_dlls.h"
#include "rc_abi.h"
#include "win32_efd.h"

static rc_ctx *C;
static uint64_t checks, fails;
static void differ(const char *what, uint64_t n) {
  if (fails++ < 40) fprintf(stderr, "DIFFERS %s (%llu)\n", what, (unsigned long long)n);
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static uint32_t rng = 2463534242u;
static uint32_t rnd(void) { rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5; return rng; }
static uint32_t below(uint32_t n) { return (uint32_t)((uint64_t)rnd() * n >> 32); }
static uint32_t rd(uint32_t g) { return w32_rd32(g); }
static void wr(uint32_t g, uint32_t v) { w32_wr32(g, v); }

// --- a call as the game makes it: registers, the arguments on the guest's stack, a return address
enum { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };
#define BACK 0x00c0ffeeu
// What the call leaves: eax, and whether what a callee keeps is kept (`keeps`: a register each bit; the x87 stack)
static uint32_t run(rc_fn f, const uint32_t in[8], const uint32_t *a, int n, int pops, unsigned keeps, const char *name,
                    uint64_t no) {
  const uint32_t esp = (uint32_t)C->r[ESP], sp = esp - 4 * (uint32_t)(n + 1);
  for (int k = 0; k < n; k++) wr(sp + 4 + 4 * (uint32_t)k, a[k]);
  wr(sp, BACK);
  for (int k = 0; k < 8; k++) C->r[k] = in[k];
  C->r[ESP] = sp, C->ret_to = 0;
  const uint8_t top = C->fpu.top, tag = C->fpu.tag;
  f(C);
  if (C->ret_to != BACK || (uint32_t)C->r[ESP] != sp + 4 + 4 * (uint32_t)pops) differ(name, no);
  for (int k = 0; k < 8; k++)
    if (keeps >> k & 1 && (uint32_t)C->r[k] != in[k]) differ(name, no);
  if (C->fpu.top != top || C->fpu.tag != tag) differ(name, no);
  C->r[ESP] = esp;
  return (uint32_t)C->r[EAX];
}
#define KEPT (1u << EBX | 1u << EBP | 1u << ESI | 1u << EDI)

// --- made-up numbers ---
static uint32_t odd_float(int style) {
  static const uint32_t edge[] = {0,          0x80000000, 1,          0x80000001, 0x007fffff, 0x00800000,
                                  0x80800000, 0x33800000, 0x3f800000, 0xbf800000, 0x3f800001, 0x3f7fffff,
                                  0x4b800000, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00000,
                                  0xffc00000, 0x7fc12345, 0x5f000000, 0x20000000, 0x1f800000};
  union { float f; uint32_t u; } v;
  switch (style) {
    case 0: v.f = (float)((int32_t)rnd()) / 2147483648.0f; return v.u;              // a turn's: within one
    case 1: v.f = (float)((int32_t)rnd()) / 1048576.0f; return v.u;                 // a place's: some thousand
    case 2: return rnd();                                                           // any bits
    case 3: return edge[below(sizeof edge / sizeof *edge)];                         // the edges
    case 4: return below(4) ? odd_float((int)below(2)) : odd_float(2 + (int)below(2));  // some of each
    case 5: v.u = (rnd() & 0x807fffff) | (100 + below(56)) << 23; return v.u;       // sizes far apart, none lost
    default:
      v.u = (rnd() & 0x8000000f) | (127 - 13 * below(3)) << 23;
      return v.u;  // sums that cancel, and show their order
  }
}
static void fill(uint32_t g, int n, int style) {
  for (int k = 0; k < n; k++) wr(g + 4 * (uint32_t)k, odd_float(style));
}
static int same_floats(const void *x, const void *y, int n) {  // of two that are no number, whatever bits
  const float *a = x, *b = y;
  for (int k = 0; k < n; k++)
    if (memcmp(a + k, b + k, 4) && !(isnan(a[k]) && isnan(b[k]))) return 0;
  return 1;
}


void compare_all(int rounds);

// --- the start of the program without the game (lp_main.c's) ---------------------------------------------------
static int compare_rounds = 3000;
static void *guest(void *p) {
  (void)p;
  C = rc32_thread_ctx();
  if (rc32_images_init(C)) fprintf(stderr, "a DLL failed to start\n"), exit(2);
  // the game's C++ statics, as its start-up code makes them (0x1adb6f8, 0x1adb72d)
  if (rc32_call(C, 0x1adc322, (uint32_t[]){0x1c49d6c, 0x1c49d7c}, 2, 0, 0, 0))
    fprintf(stderr, "_initterm_e failed\n"), exit(2);
  rc32_call(C, 0x1adc31c, (uint32_t[]){0x1c3796c, 0x1c49d68}, 2, 0, 0, 0);
  if (getenv("COMPARE_SEED") && atoi(getenv("COMPARE_SEED")))
    rng = (uint32_t)atoi(getenv("COMPARE_SEED")) * 2654435761u | 1;
  compare_all(compare_rounds);
  printf("%s: %llu checks, %llu differences\n", program_invocation_short_name, (unsigned long long)checks,
         (unsigned long long)fails);
  fflush(NULL);
  _exit(fails != 0);
}

int main(int argc, char **argv) {
  if (argc < 3) return fprintf(stderr, "usage: %s IMAGE DLLS [ROUNDS]\n", argv[0]), 2;
  if (argc > 3) compare_rounds = atoi(argv[3]);
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (rc32_mem_init()) return 2;
  w32_init();
  if (!lp_dlls(argv[2])) return 2;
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
