// What the native forms of the Mac game's busiest functions share, on arm64 Linux, where the game's code is translated:
// the modules scene, drawing, effects and loops (src/<module>_glue.c, names/overrides/<module>.list). On x86-64 the
// game's own code runs and none of them is in the program; they are compiled there for their tests alone
// (linux/test/busy_test.h), which hold each to the game's own function.
//
// Each has a switch, RS_NATIVE_<MODULE>: 0 is the game's own function (its translation, kept beside: `wrap` in the
// list), check runs both and compares.
//
// The sums are the game's: compiled with -ffp-contract=off, a product and a sum are two roundings.
//
// Memory order. The translation keeps x86's: a fence at every read and write of the game's memory. A native function's
// reads and writes are plain, with fences at its edges and around every call of the game's code, as a relaxed
// translated function has them (xlat/relaxed.py): busy_enter before its first access, busy_leave after its last. To
// another thread each stretch between them is one step, in its place among the others. That is enough for code that
// tells other threads nothing by plain memory within the stretch, and waits for nothing there: read each function for
// it.
#ifndef RS_BUSY_H
#define RS_BUSY_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_ov.h"

// --- the switch -----------------------------------------------------------------------------------------------------
enum { BUSY_OWN, BUSY_NATIVE, BUSY_BOTH };
typedef struct {
  const char *name, *what;  // RS_NATIVE_..., and what the log calls it
  int mode;                 // -1: not read yet
  uint64_t calls, bad;
} busy_part;
static __attribute__((noinline, unused)) int busy_read(busy_part *p) {
  const char *e = getenv(p->name);
  const int m = !e || !*e ? BUSY_NATIVE : !strcmp(e, "0") ? BUSY_OWN : !strcmp(e, "check") ? BUSY_BOTH : BUSY_NATIVE;
  if (m != BUSY_NATIVE && __atomic_load_n(&p->mode, __ATOMIC_RELAXED) < 0)
    fprintf(stderr, "[rs-rearmed] %s: %s (%s=%s)\n", p->what,
            m == BUSY_BOTH ? "native and the game's own, compared" : "the game's own", p->name, e);
  __atomic_store_n(&p->mode, m, __ATOMIC_RELAXED);
  return m;
}
static inline int busy_mode(busy_part *p) {
  const int m = __atomic_load_n(&p->mode, __ATOMIC_RELAXED);
  return __builtin_expect(m < 0, 0) ? busy_read(p) : m;
}
static inline void busy_checked(busy_part *p, const char *which, int same) {
  const uint64_t calls = __atomic_add_fetch(&p->calls, 1, __ATOMIC_RELAXED);
  if (!same && __atomic_fetch_add(&p->bad, 1, __ATOMIC_RELAXED) < 20)
    fprintf(stderr, "[rs-rearmed] %s: %s: a difference\n", p->what, which);
  if (!(calls & (calls - 1)) && calls >= 64)
    fprintf(stderr, "[rs-rearmed] %s: %llu calls compared, %llu different\n", p->what, (unsigned long long)calls,
            (unsigned long long)p->bad);
}

// --- memory order ---------------------------------------------------------------------------------------------------
#if defined(__aarch64__)
static inline void busy_enter(void) { __asm__ volatile("dmb ish" ::: "memory"); }
static inline void busy_leave(void) { __asm__ volatile("dmb ishld" ::: "memory"); }
#else
static inline void busy_enter(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
static inline void busy_leave(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
#endif

// --- the game's own code --------------------------------------------------------------------------------------------
// BUSY_GAMES(name, c): the game's own function, from the context the native one was given (it pops the return address).
// busy_call(c, target, back): a call of the game's, or of a native function the game was given, as its code makes one:
// the arguments in c's registers, `back` the image's address after the call. What the callee may change changes in c.
// Both with busy_leave before and busy_enter after, where the caller has read or written the game's memory.
#if defined(__aarch64__)
#define BUSY_GAMES(name, c) do { void RC_WFN(name)(rc_ctx *); RC_WFN(name)(c); } while (0)
static inline void busy_call(rc_ctx *c, uint64_t target, uint64_t back) {
  const uint64_t to = RC_A(back);
  c->r[4] -= 8;
  memcpy((void *)(uintptr_t)c->r[4], &to, 8);
  rc_icall(c, target);
}
#else  // the tests on x86-64: a call by the processor's own registers, of a vector's low half only
static inline void busy_call_(rc_ctx *c, uint64_t target, const uint64_t *stack) {
  const uint64_t g[6] = {c->r[7], c->r[6], c->r[2], c->r[1], c->r[8], c->r[9]};
  uint64_t d[8], out[4];
  for (int i = 0; i < 8; i++) d[i] = c->x[i][0];
  rc_call_guest_regs(target, g, 6, d, 8, stack, stack ? 4 : 0, out);
  c->r[0] = out[0], c->r[2] = out[1];
  c->x[0] = (rc_v128){out[2], 0}, c->x[1] = (rc_v128){out[3], 0};
}
static inline void busy_call(rc_ctx *c, uint64_t target, uint64_t back) {
  (void)back;
  busy_call_(c, target, NULL);
}
#define BUSY_GAMES(name, c) \
  do { busy_call_((c), RC_GA(name), (const uint64_t *)(uintptr_t)((c)->r[4] + 8)); (c)->r[4] += 8; } while (0)
#endif

#endif
