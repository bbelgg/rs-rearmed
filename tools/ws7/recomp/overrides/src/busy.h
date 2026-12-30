// What the native forms of the Mac game's busiest functions share, on Linux: the modules BUSY of linux/Makefile
// names (src/<module>_glue.c, names/overrides/<module>.list; what only some of them share is in busy_at.h and
// busy_scene.h). On arm64 they stand in for translated code, on x86-64 for the game's own (linux/src/patch.c:
// rsl_install_busy). Their tests hold each to the game's own function (linux/test/busy_test.h).
//
// Each has a switch, RS_NATIVE_<MODULE>: 0 is the game's own function (on arm64 its translation, kept beside: `wrap` in
// the list), check runs both and compares.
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

#if defined(__x86_64__)  // the game's image is at its own addresses (linux/src/direct.c), so each is a number
#undef RC_A
#define RC_A(vmaddr) ((uint64_t)(vmaddr))
#endif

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

// --- what comes next ------------------------------------------------------------------------------------------------
// The walks spend most of their time waiting for memory. busy_soon asks for `size` bytes that are to be read soon, and
// goes on: any address will do, one that isn't there too.
static inline __attribute__((always_inline)) void busy_soon(uint64_t at, uint32_t size) {
  for (uint32_t k = 0; k < size; k += 64) __builtin_prefetch((const void *)(uintptr_t)(at + k));
}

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
// (one with up to four more arguments, which are on the stack)
static inline void busy_call_more(rc_ctx *c, uint64_t target, uint64_t back) { busy_call(c, target, back); }
#else  // x86-64: a call by the processor's own registers, of a vector's low half only
static inline void busy_call_(rc_ctx *c, uint64_t target, const uint64_t *stack) {
  const uint64_t g[6] = {c->r[7], c->r[6], c->r[2], c->r[1], c->r[8], c->r[9]};
  uint64_t d[8], out[4];
  for (int i = 0; i < 8; i++) d[i] = c->x[i][0];
  rc_call_guest_regs(target, g, 6, d, 8, stack, stack ? 4 : 0, out);
  c->r[0] = out[0], c->r[2] = out[1];
  c->x[0] = (rc_v128){out[2], 0}, c->x[1] = (rc_v128){out[3], 0};
}
static inline void busy_call_more(rc_ctx *c, uint64_t target, uint64_t back) {
  (void)back;
  busy_call_(c, target, (const uint64_t *)(uintptr_t)c->r[4]);
}
// By the C convention, which the game's functions have too, so the compiler makes the call: what no function here is
// asked for isn't passed on or kept, a third number of a vector register and rdx after the call.
typedef struct { uint64_t rax; double xmm0; } busy_answer_;
static inline void busy_call(rc_ctx *c, uint64_t target, uint64_t back) {
  (void)back;
  double a, b;
  memcpy(&a, &c->x[0], 8), memcpy(&b, &c->x[1], 8);
  const busy_answer_ r =
      ((busy_answer_ (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, double, double))(uintptr_t)target)(
          c->r[7], c->r[6], c->r[2], c->r[1], c->r[8], c->r[9], a, b);
  c->r[0] = r.rax;
  memcpy(&c->x[0], &r.xmm0, 8);
}
// (the game's own function past the jump at its start; in the tests, which write none, the function itself)
rc_fn rs_busy_own(uint64_t address);
#define BUSY_GAMES(name, c)                                                                 \
  do {                                                                                      \
    static rc_fn own_;                                                                      \
    rc_fn f_ = __atomic_load_n(&own_, __ATOMIC_RELAXED);                                    \
    if (!f_ && (f_ = rs_busy_own(RC_ADDR(name)))) __atomic_store_n(&own_, f_, __ATOMIC_RELAXED); \
    if (f_) {                                                                               \
      f_(c);                                                                                \
      break;                                                                                \
    }                                                                                       \
    busy_call_((c), RC_GA(name), (const uint64_t *)(uintptr_t)((c)->r[4] + 8));             \
    (c)->r[4] += 8;                                                                         \
  } while (0)
#endif

// --- a function with plain arguments --------------------------------------------------------------------------------
// BUSY_PLAIN(name, part): one that takes up to six whole numbers (addresses among them) and gives one back, or nothing.
// The module has before it
//   static int name_native(rc_ctx *c, const uint64_t a[6], uint64_t *r)  // 1 and the answer, 0: the game's own does it
//   static uint64_t name_both(rc_ctx *c, const uint64_t a[6])            // RS_NATIVE_...=check, with name_own(c, a)
// On x86-64 rs_plain_<name> stands in the game's function's place as a C function of the same type, by a jump alone
// (linux/src/patch.c), and c is NULL: small functions, called often, where a context for each call would be most of
// their time. What such a function calls of the game's it calls by OV_GUEST.
#if defined(__aarch64__)
#define BUSY_PLAIN(name, part)                                                                        \
  void RC_FN(name)(rc_ctx *c) {                                                                       \
    const uint64_t a[6] = {c->r[7], c->r[6], c->r[2], c->r[1], c->r[8], c->r[9]}, sp = c->r[4];       \
    const int m = busy_mode(&(part));                                                                 \
    uint64_t r = 0;                                                                                   \
    int done = m == BUSY_BOTH;                                                                        \
    if (done) {                                                                                       \
      r = name##_both(c, a);                                                                          \
    } else if (m == BUSY_NATIVE) {                                                                    \
      busy_enter();                                                                                   \
      done = name##_native(c, a, &r);                                                                 \
      busy_leave();                                                                                   \
    }                                                                                                 \
    c->r[0] = done ? r : name##_own(c, a);                                                            \
    c->r[4] = sp + 8;                                                                                 \
  }
#define BUSY_PLAIN_OWN(name)                                                                          \
  static uint64_t name##_own(rc_ctx *c, const uint64_t a[6]) {                                        \
    const uint64_t sp = c->r[4];                                                                      \
    c->r[7] = a[0], c->r[6] = a[1], c->r[2] = a[2], c->r[1] = a[3], c->r[8] = a[4], c->r[9] = a[5];   \
    BUSY_GAMES(name, c);                                                                              \
    c->r[4] = sp;                                                                                     \
    return c->r[0];                                                                                   \
  }
#else
typedef uint64_t (*busy_plain_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
// (the game's own past the jump at its start; in the tests, which write none, the function itself)
busy_plain_fn rs_busy_own_plain(uint64_t address);
#define BUSY_PLAIN(name, part)                                                                        \
  uint64_t rs_plain_##name(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) { \
    const uint64_t a[6] = {a0, a1, a2, a3, a4, a5};                                                   \
    const int m = busy_mode(&(part));                                                                 \
    uint64_t r = 0;                                                                                   \
    if (m == BUSY_BOTH) return name##_both(NULL, a);                                                  \
    return m == BUSY_NATIVE && name##_native(NULL, a, &r) ? r : name##_own(NULL, a);                  \
  }                                                                                                   \
  void RC_FN(name)(rc_ctx *c) {                                                                       \
    c->r[0] = rs_plain_##name(c->r[7], c->r[6], c->r[2], c->r[1], c->r[8], c->r[9]);                  \
    c->r[4] += 8;                                                                                     \
  }
#define BUSY_PLAIN_OWN(name)                                                                          \
  static __attribute__((noinline)) uint64_t name##_own(rc_ctx *c, const uint64_t a[6]) {              \
    static busy_plain_fn own_;                                                                        \
    busy_plain_fn f = __atomic_load_n(&own_, __ATOMIC_RELAXED);                                       \
    (void)c;                                                                                          \
    if (!f) {                                                                                         \
      if (!(f = rs_busy_own_plain(RC_ADDR(name)))) f = (busy_plain_fn)(uintptr_t)RC_GA(name);         \
      __atomic_store_n(&own_, f, __ATOMIC_RELAXED);                                                   \
    }                                                                                                 \
    return f(a[0], a[1], a[2], a[3], a[4], a[5]);                                                     \
  }
#endif
// One that only looks: check asks both, and `same` says whether two answers are the same
#define BUSY_PLAIN_LOOK(name, part, same)                                                             \
  static uint64_t name##_both(rc_ctx *c, const uint64_t a[6]) {                                       \
    uint64_t r = 0;                                                                                   \
    busy_enter();                                                                                     \
    const int done = name##_native(c, a, &r);                                                         \
    busy_leave();                                                                                     \
    const uint64_t own = name##_own(c, a);                                                            \
    if (done) busy_checked(&(part), #name, same(r, own));                                             \
    return own;                                                                                       \
  }                                                                                                   \
  BUSY_PLAIN(name, part)
#define BUSY_SAME(x, y) ((x) == (y))
#define BUSY_SAME_BOOL(x, y) ((uint8_t)(x) == (uint8_t)(y))

#endif
