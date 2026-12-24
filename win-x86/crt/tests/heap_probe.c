// crt_probe's and pair_probe's part for msvcr100's native heap functions (win-x86/shims/win32_crtheap.c) against the translated exports
// they replace. The edges are made with both, and the result, errno and _msize compared. Then blocks of every kind go
// back and forth: made by one side, measured, grown, moved and freed by the other, on one thread and on several at once.
// Each block is filled with bytes of its own and read again, so one that lost its content, or lies in another, is found.
// -bench: ns for a new and its delete, translated and native, on one thread and more.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc32.h"
#include "win32_shims.h"

int crt_heap_probe(rc_ctx *c, int verbose, int bench);
rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c

#define SENT 0xfffffff0u  // the return address the calls below push

enum { MALLOC, CALLOC, REALLOC, FREE, STRDUP, NEW, DELETE, NEWA, DELETEA, AMALLOC, AREALLOC, AFREE, NF };
static const struct { const char *name; int args; } fns[NF] = {
    {"malloc", 1}, {"calloc", 2}, {"realloc", 2}, {"free", 1}, {"_strdup", 1}, {"??2@YAPAXI@Z", 1}, {"??3@YAXPAX@Z", 1},
    {"??_U@YAPAXI@Z", 1}, {"??_V@YAXPAX@Z", 1}, {"_aligned_malloc", 2}, {"_aligned_realloc", 3}, {"_aligned_free", 1}};
static rc_fn side[2][NF];  // 0 translated, 1 native
static rc_fn f_msize, f_errno;

static long fails;
#define FAIL(...) \
  do { \
    if (__atomic_fetch_add(&fails, 1, __ATOMIC_RELAXED) < 20) fprintf(stderr, "FAIL heap: " __VA_ARGS__), fputc('\n', stderr); \
  } while (0)

// f(a0, a1, a2), cdecl: the export is entered with its return address at esp
static uint32_t run(rc_ctx *c, rc_fn f, int n, uint32_t a0, uint32_t a1, uint32_t a2) {
  uint32_t esp = (uint32_t)c->r[4], sp = esp, a[3] = {a0, a1, a2};
  while (n--) w32_wr32(sp -= 4, a[n]);
  w32_wr32(sp -= 4, SENT);
  c->r[4] = sp;
  f(c);
  if (c->ret_to != SENT || (uint32_t)c->r[4] != sp + 4) FAIL("returned to 0x%x, esp off by %d", c->ret_to, (int)((uint32_t)c->r[4] - sp - 4));
  c->r[4] = esp;
  return (uint32_t)c->r[0];
}
#define DO(s, k, ...) run(c, side[s][k], fns[k].args, __VA_ARGS__)
#define MSIZE(p) run(c, f_msize, 1, p, 0, 0)

static int is(uint32_t p, uint32_t n, uint8_t v) {
  const uint8_t *b = RC32_H(p);
  for (uint32_t k = 0; k < n; k++)
    if (b[k] != v) return 0;
  return 1;
}
static uint32_t rnd(uint32_t *s) {
  *s ^= *s << 13, *s ^= *s >> 17, *s ^= *s << 5;
  return *s;
}

static uint64_t on_invalid(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (by itself msvcr100 ends the process)
  (void)c, (void)self, (void)a;
  return 0;
}
static void edges(rc_ctx *c) {
  static const struct { int f; uint32_t a[3]; } e[] = {
      {MALLOC, {0}}, {MALLOC, {1}}, {MALLOC, {0x7fffffff}}, {MALLOC, {0xffffffe0u}}, {MALLOC, {0xffffffe1u}},
      {MALLOC, {0xffffffffu}}, {CALLOC, {0, 0}}, {CALLOC, {0, 8}}, {CALLOC, {8, 0}}, {CALLOC, {3, 5}}, {CALLOC, {0x10000, 0x10000}},
      {CALLOC, {0x10001, 0xffff}}, {CALLOC, {0xffffffffu, 1}}, {REALLOC, {0, 0}}, {REALLOC, {0, 10}}, {REALLOC, {0, 0xffffffffu}},
      {FREE, {0}}, {DELETE, {0}}, {DELETEA, {0}}, {STRDUP, {0}}, {AFREE, {0}}, {AMALLOC, {0, 16}}, {AMALLOC, {10, 0}},
      {AMALLOC, {10, 3}}, {AMALLOC, {10, 4096}}, {AMALLOC, {0xffffffe0u, 16}}, {AMALLOC, {0xfffffff0u, 64}}, {AREALLOC, {0, 10, 16}},
      {AREALLOC, {0, 0, 16}}, {NEW, {0}}, {NEWA, {0}}};
  rc_fn set_handler = rc32_image_translated("msvcr100.dll", "_set_invalid_parameter_handler");
  uint32_t at = run(c, f_errno, 0, 0, 0, 0);
  uint32_t was = run(c, set_handler, 1, w32_hostfn_new("invalid parameter", W32_CDECL, 5, on_invalid, 0), 0, 0);
  for (size_t k = 0; k < sizeof e / sizeof e[0]; k++) {
    int f = e[k].f, no_result = f == FREE || f == DELETE || f == DELETEA || f == AFREE;
    uint32_t r[2], err[2], size[2] = {0, 0};
    for (int s = 0; s < 2; s++) {
      w32_wr32(at, 77);
      r[s] = DO(s, f, e[k].a[0], e[k].a[1], e[k].a[2]);
      err[s] = w32_rd32(at);
      if (no_result) r[s] = 0;
      if (r[s] && f < AMALLOC) size[s] = MSIZE(r[s]);
      if (r[s]) DO(!s, f < AMALLOC ? FREE : AFREE, r[s], 0, 0);
    }
    if (r[0] && f < AMALLOC && !size[0]) size[0] = 1;  // (what Wine's makes of a block of no bytes)
    if (!r[0] != !r[1] || err[0] != err[1] || size[0] != size[1])
      FAIL("%s(0x%x, 0x%x, 0x%x): 0x%x, errno %u, _msize %u; msvcr100's 0x%x, %u, %u", fns[f].name, e[k].a[0], e[k].a[1],
           e[k].a[2], r[1], err[1], size[1], r[0], err[0], size[0]);
  }
  w32_wr32(at, 0);
  run(c, set_handler, 1, was, 0, 0);
}

static void texts(rc_ctx *c) {
  uint32_t s = w32_heap_alloc(300);
  char *t = RC32_H(s);
  for (uint32_t n = 0; n < 250; n++) {
    for (uint32_t k = 0; k < n; k++) t[k] = (char)('a' + (n + k) % 26);
    t[n] = 0;
    for (int by = 0; by < 2; by++) {
      uint32_t p = DO(by, STRDUP, s, 0, 0);
      if (!p || strcmp(RC32_H(p), t) || MSIZE(p) != n + 1) FAIL("_strdup of %u characters by %s", n, by ? "ours" : "msvcr100's");
      DO(!by, FREE, p, 0, 0);
    }
  }
  w32_heap_free(s);
}

// Aligned blocks: every alignment and many sizes, made by one side, measured, then moved and freed by the other
static void aligned(rc_ctx *c) {
  for (uint32_t a = 1; a <= 4096; a *= 2)
    for (uint32_t n = 1; n < 40000; n += 1 + n / 3)
      for (int by = 0; by < 2; by++) {
        uint32_t p = DO(by, AMALLOC, n, a, 0);
        if (!p || p % (a < 4 ? 4 : a) || w32_heap_size(w32_rd32(p - 4)) == 0xffffffffu) {
          FAIL("_aligned_malloc(%u, %u) by %s: 0x%x", n, a, by ? "ours" : "msvcr100's", p);
          continue;
        }
        memset(RC32_H(p), 0x5a, n);
        uint32_t m = n * 2 + 1, q = DO(!by, AREALLOC, p, m, a);
        if (!q || q % a || !is(q, n, 0x5a)) FAIL("_aligned_realloc from %u to %u, %u, by the other side", n, m, a);
        else memset(RC32_H(q), 0x3c, m), p = q;
        q = DO(by, AREALLOC, p, n / 2 + 1, a);
        if (!q || q % a || !is(q, n / 2 + 1, 0x3c)) FAIL("_aligned_realloc from %u to %u, %u", m, n / 2 + 1, a);
        else p = q;
        if (n % 2) DO(!by, AFREE, p, 0, 0);
        else if (DO(!by, AREALLOC, p, 0, a)) FAIL("_aligned_realloc(p, 0, %u): not 0", a);
      }
}

// Any call on any of a few thousand blocks, by either side, some of them another thread's
enum { LIVE = 3000, SHARED = 64, THREADS = 6 };
typedef struct { uint32_t p, n, align; uint8_t v; } block;
static block shared[SHARED];
static pthread_mutex_t shared_mu = PTHREAD_MUTEX_INITIALIZER;
static long calls = 60000;
static uint32_t some_size(uint32_t *s) {  // as the game asks: nine in ten under 128 bytes, one in a thousand over 64 KB
  uint32_t r = rnd(s) % 1000, top = r < 600 ? 32 : r < 900 ? 128 : r < 960 ? 512 : r < 990 ? 4096 : r < 999 ? 65536 : 2000000;
  return top / 2 + rnd(s) % (top / 2) + 1;
}
static void fill(block *b) { memset(RC32_H(b->p), b->v, b->n); }
static void read_again(const block *b, uint32_t n) {
  if (!is(b->p, n < 300 ? n : 300, b->v)) FAIL("a block of %u bytes at 0x%x lost what it had", b->n, b->p);
}
static void *mixed(void *arg) {
  uint32_t s = 12345 + 977 * (uint32_t)(uintptr_t)arg;
  rc_ctx *c = rc32_thread_ctx();
  block *live = calloc(LIVE, sizeof *live);
  for (long k = 0; k < calls; k++) {
    block *b = &live[rnd(&s) % LIVE];
    int by = rnd(&s) & 1;
    if (!(k & 255)) {
      pthread_mutex_lock(&shared_mu);
      block *o = &shared[rnd(&s) % SHARED], t = *o;
      *o = *b, *b = t;
      pthread_mutex_unlock(&shared_mu);
    }
    if (!b->p) {
      *b = (block){0, some_size(&s), rnd(&s) % 4 ? 0 : 4u << rnd(&s) % 8, (uint8_t)rnd(&s)};
      static const int make[4] = {MALLOC, NEW, NEWA, CALLOC};
      int f = b->align ? AMALLOC : make[rnd(&s) % 4];
      b->p = f == CALLOC ? DO(by, f, 1, b->n, 0) : DO(by, f, b->n, b->align, 0);
      if (!b->p) {
        FAIL("%s of %u: no block", fns[f].name, b->n);
        continue;
      }
      if (b->p % (b->align ? b->align : 16)) FAIL("%s: 0x%x is not aligned", fns[f].name, b->p);
      if (f == CALLOC && !is(b->p, b->n, 0)) FAIL("calloc of %u: not zeros", b->n);
      if (!b->align && MSIZE(b->p) != b->n) FAIL("_msize of %u", b->n);
      fill(b);
      continue;
    }
    read_again(b, b->n);
    if (rnd(&s) % 4) {
      static const int end[3] = {FREE, DELETE, DELETEA};
      DO(by, b->align ? AFREE : end[rnd(&s) % 3], b->p, 0, 0);
      b->p = 0;
      continue;
    }
    uint32_t n = some_size(&s), q = b->align ? DO(by, AREALLOC, b->p, n, b->align) : DO(by, REALLOC, b->p, n, 0), had = b->n;
    if (!q || q % (b->align ? b->align : 16)) {
      FAIL("realloc from %u to %u: 0x%x", had, n, q);
      continue;
    }
    b->p = q, b->n = n;
    read_again(b, had < n ? had : n);
    fill(b);
  }
  for (int k = 0; k < LIVE; k++)
    if (live[k].p) DO(k & 1, live[k].align ? AFREE : FREE, live[k].p, 0, 0);
  free(live);
  rc32_thread_end();
  return 0;
}

// ns a new and its delete, 64 blocks alive
typedef struct { int by; double ns; } timing;
static double now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static void *timed(void *arg) {
  enum { PAIRS = 300000 };
  timing *t = arg;
  rc_ctx *c = rc32_thread_ctx();
  uint32_t live[64] = {0}, size[1024], s = 99;
  for (int k = 0; k < 1024; k++)
    do size[k] = some_size(&s);
    while (size[k] > 4096);
  double t0 = now_ns();
  for (int k = 0; k < PAIRS; k++) {
    uint32_t *p = &live[k * 7 % 64];
    if (*p) DO(t->by, DELETE, *p, 0, 0);
    *p = DO(t->by, NEW, size[k % 1024], 0, 0);
  }
  t->ns = (now_ns() - t0) / PAIRS;
  for (int k = 0; k < 64; k++) DO(t->by, DELETE, live[k], 0, 0);
  rc32_thread_end();
  return 0;
}

static void on_threads(int n, void *(*f)(void *), void *arg, size_t each) {
  pthread_t t[THREADS];
  for (int k = 0; k < n; k++) pthread_create(&t[k], 0, f, each ? (char *)arg + (size_t)k * each : (void *)(uintptr_t)(k + 1));
  for (int k = 0; k < n; k++) pthread_join(t[k], 0);
}

int crt_heap_probe(rc_ctx *c, int verbose, int bench) {
  uint32_t base = rc32_image_base("msvcr100.dll");
  for (int k = 0; k < NF; k++) {
    side[0][k] = rc32_image_translated("msvcr100.dll", fns[k].name);
    side[1][k] = rc32_lookup(rc32_image_export(base, fns[k].name));
    if (!side[0][k] || !side[1][k] || side[0][k] == side[1][k]) {
      fprintf(stderr, "FAIL heap: %s is not overridden (LP_NATIVE_HEAP)\n", fns[k].name);
      return 1;
    }
  }
  f_msize = rc32_image_translated("msvcr100.dll", "_msize");
  f_errno = rc32_image_translated("msvcr100.dll", "_errno");
  if (!f_msize || !f_errno) {
    fprintf(stderr, "FAIL heap: no _msize or no _errno\n");
    return 1;
  }
  edges(c);
  texts(c);
  aligned(c);
  on_threads(1, mixed, 0, 0);
  on_threads(THREADS, mixed, 0, 0);
  for (int k = 0; k < SHARED; k++)
    if (shared[k].p) DO(1, shared[k].align ? AFREE : FREE, shared[k].p, 0, 0);
  if (bench)
    for (int by = 0; by < 2; by++)
      for (int n = 1; n <= 4; n *= 2) {
        timing t[4];
        double sum = 0;
        for (int k = 0; k < n; k++) t[k].by = by;
        on_threads(n, timed, t, sizeof t[0]);
        for (int k = 0; k < n; k++) sum += t[k].ns;
        fprintf(stderr, "bench heap: new and delete, %d thread%s: %.0f ns %s\n", n, n > 1 ? "s" : "", sum / n,
                by ? "native" : "translated");
      }
  if (verbose || fails)
    fprintf(stderr, "heap: %d functions by both sides, %ld calls on each of 7 threads: %ld wrong\n", NF, calls, fails);
  return fails != 0;
}
