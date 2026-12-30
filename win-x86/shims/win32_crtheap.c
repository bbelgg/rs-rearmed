// msvcr100's heap functions, native: the twelve the game imports (docs/windows/DESIGN.md, "Libraries"), bound as the
// math ones are (win32_crtmath.c, rc32_override_add).
//
// msvcr100 has no heap of its own. Its malloc asks kernel32's HeapAlloc for the block, and HeapAlloc is the seam's
// (win32_heap.c), which these functions ask too. So a block has one form whoever made it: msvcr100's own translated code
// frees what the game got from the native malloc, and the other way round.
//
// The rules are the documented ones: a size of 0 is a block all the same, realloc of nothing is malloc and to nothing is
// free, calloc's product may not wrap. A call that can't be answered (no memory, an alignment that is no power of two)
// goes to the translated export as it came, which sets errno, calls the new handler or throws std::bad_alloc.
//
// An aligned block lies where Wine's msvcr100 puts it (dlls/msvcrt/heap.c: ALIGN_PTR, SAVED_PTR), with malloc's address
// in the word before it. Wine's _aligned_realloc refuses a block that lies anywhere else; Microsoft's functions take
// these as their own, and theirs are taken here. heap_probe (win-x86/crt/tests) checks it, block by block.
//
// LP_NATIVE_HEAP=0: the exports run translated, over the same heap. On Apple's systems they do so until somebody has run
// these there: LP_NATIVE_HEAP=1 turns them on.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_shims.h"

rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c

#define MAXREQ 0xffffffe0u  // _HEAP_MAXREQ

// The fences of a native call, once around it: win32_crtmath.c, "memory"
#if defined(__aarch64__)
#define FENCE_IN() __asm__ volatile("dmb ishst" ::: "memory")
#define FENCE_OUT() __asm__ volatile("dmb ishld" ::: "memory")
#else
#define FENCE_IN() __atomic_thread_fence(__ATOMIC_RELEASE)
#define FENCE_OUT() __atomic_thread_fence(__ATOMIC_ACQUIRE)
#endif

// HEAP_FN(id, "export") { ... }: 1 when it has answered (done), 0 when the export is to
#define HEAP_FN(id, name)                                                              \
  static int n_##id(rc_ctx *c);                                                        \
  static void x_##id(rc_ctx *c) {                                                      \
    FENCE_IN();                                                                        \
    if (__builtin_expect(n_##id(c), 1)) {                                              \
      FENCE_OUT();                                                                     \
      return;                                                                          \
    }                                                                                  \
    rc_fn crt = rc32_image_translated("msvcr100.dll", name);                           \
    if (!crt) rc_fail("w32: a translated msvcr100 export is missing", 0);              \
    crt(c);                                                                            \
  }                                                                                    \
  static int n_##id(rc_ctx *c)

static inline uint32_t arg(rc_ctx *c, int k) { return w32_rd32((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }
static inline int done(rc_ctx *c, uint32_t v) {  // the export's `ret`: cdecl, the caller drops the arguments
  c->r[0] = v;
  memcpy(&c->ret_to, RC32_H((uint32_t)c->r[4]), 4);
  c->r[4] = (uint32_t)(c->r[4] + 4);
  return 1;
}

static inline uint32_t get(uint32_t n, int zero) { return n > MAXREQ ? 0 : w32_heap_get(n ? n : 1, zero); }
static inline int alloc(rc_ctx *c, uint32_t n, int zero) {
  uint32_t p = get(n, zero);
  return p && done(c, p);
}
HEAP_FN(malloc, "malloc") { return alloc(c, arg(c, 0), 0); }
HEAP_FN(new, "??2@YAPAXI@Z") { return alloc(c, arg(c, 0), 0); }
HEAP_FN(new_array, "??_U@YAPAXI@Z") { return alloc(c, arg(c, 0), 0); }
HEAP_FN(calloc, "calloc") {
  uint64_t n = (uint64_t)arg(c, 0) * arg(c, 1);
  return n <= MAXREQ && alloc(c, (uint32_t)n, 1);
}

static inline int release(rc_ctx *c) {
  w32_heap_free(arg(c, 0));
  return done(c, (uint32_t)c->r[0]);
}
HEAP_FN(free, "free") { return release(c); }
HEAP_FN(delete, "??3@YAXPAX@Z") { return release(c); }
HEAP_FN(delete_array, "??_V@YAXPAX@Z") { return release(c); }

HEAP_FN(realloc, "realloc") {
  uint32_t p = arg(c, 0), n = arg(c, 1), q = 0;
  if (!p) return alloc(c, n, 0);
  if (!n) w32_heap_free(p);
  else if (n > MAXREQ || !(q = w32_heap_realloc(p, n, 0, 0))) return 0;
  return done(c, q);
}

HEAP_FN(strdup, "_strdup") {
  uint32_t s = arg(c, 0), p = 0;
  if (s) {
    uint32_t n = (uint32_t)strlen(RC32_H(s)) + 1;
    if (!(p = get(n, 0))) return 0;
    memcpy(RC32_H(p), RC32_H(s), n);
  }
  return done(c, p);
}

// n bytes at a multiple of a, a power of two; 0 when a is none, or there is no memory
static uint32_t aligned(uint32_t n, uint32_t a) {
  if (!a || a & (a - 1)) return 0;
  if (a < 4) a = 4;
  uint32_t b = (uint64_t)n + a + 4 > MAXREQ ? 0 : get(n + a + 4, 0), p = (b + a + 4) & ~(a - 1);
  if (!b) return 0;
  w32_wr32(p - 4, b);
  return p;
}
static inline uint32_t under(uint32_t p) { return w32_rd32((p & ~3u) - 4); }  // malloc's address of an aligned block
HEAP_FN(aligned_malloc, "_aligned_malloc") {
  uint32_t p = aligned(arg(c, 0), arg(c, 1));
  return p && done(c, p);
}
HEAP_FN(aligned_free, "_aligned_free") {
  uint32_t p = arg(c, 0);
  if (p) w32_heap_free(under(p));
  return done(c, (uint32_t)c->r[0]);
}
HEAP_FN(aligned_realloc, "_aligned_realloc") {
  uint32_t p = arg(c, 0), n = arg(c, 1), q = 0, b = p ? under(p) : 0, had = p ? w32_heap_size(b) : 0;
  if (p && had == 0xffffffffu) return 0;
  if (!p || n) {
    if (!(q = aligned(n, arg(c, 2)))) return 0;
    had -= p - b;  // what fits from p to the block's end
    if (p) memcpy(RC32_H(q), RC32_H(p), had < n ? had : n);
  }
  if (p) w32_heap_free(b);
  return done(c, q);
}

static const struct { const char *name; rc_fn fn; } overrides[] = {
    {"malloc", x_malloc}, {"calloc", x_calloc}, {"realloc", x_realloc}, {"free", x_free}, {"_strdup", x_strdup},
    {"??2@YAPAXI@Z", x_new}, {"??3@YAXPAX@Z", x_delete}, {"??_U@YAPAXI@Z", x_new_array}, {"??_V@YAXPAX@Z", x_delete_array},
    {"_aligned_malloc", x_aligned_malloc}, {"_aligned_realloc", x_aligned_realloc}, {"_aligned_free", x_aligned_free},
};

int w32_crtheap_register(void) {
  const char *e = getenv("LP_NATIVE_HEAP");
#ifdef __APPLE__
  int on = e && *e && *e != '0';
#else
  int on = !e || *e != '0';
#endif
  if (!on) {
    fprintf(stderr, "lp: msvcr100's heap functions run translated (LP_NATIVE_HEAP)\n");
    return 0;
  }
  int n = 0;
  for (size_t k = 0; k < sizeof overrides / sizeof overrides[0]; k++)
    n += !rc32_override_add("msvcr100.dll", overrides[k].name, overrides[k].fn);
  return n;
}
