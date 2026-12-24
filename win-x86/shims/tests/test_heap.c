// The guest's heap (win32_heap.c), and the one before it (win32_heap_old.c) with LP_HEAP=old: blocks of every size, what
// they read as, blocks grown, shrunk, moved and freed twice, and many threads that allocate and free at once, each
// other's blocks among them. No block may overlap another: each is filled with bytes of its own and read again.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc32.h"
#include "win32_shims.h"

int w32_log;  // win32_guestobj.c's log level

static int old;  // LP_HEAP=old: the heap that joins no blocks
static int fails;
#define CHECK(x) \
  do { \
    if (!(x) && __atomic_fetch_add(&fails, 1, __ATOMIC_RELAXED) < 20) fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
  } while (0)

static int all(uint32_t p, uint32_t n, uint8_t v) {
  const uint8_t *b = RC32_H(p);
  for (uint32_t k = 0; k < n; k++)
    if (b[k] != v) return 0;
  return 1;
}
static void set(uint32_t p, uint32_t n, uint8_t v) { memset(RC32_H(p), v, n); }

// Each size to 5000 and the ones around each step above: aligned, of the size asked for, zeros, also when it is used again
static void sizes(void) {
  static uint32_t p[6000];
  static uint32_t size[6000];
  int n = 0;
  for (uint32_t s = 0; s <= 5000; s++) size[n++] = s;
  for (uint32_t s = 5120; s <= 70000; s += 512)
    for (uint32_t d = 0; d < 3; d++) size[n++] = s - 9 + d;
  for (int round = 0; round < 2; round++) {
    for (int k = 0; k < n; k++) {
      p[k] = w32_heap_get(size[k], k & 1);
      CHECK(p[k] && !(p[k] & 15) && w32_heap_size(p[k]) == size[k] && all(p[k], size[k], 0));
      if (p[k]) set(p[k], size[k], (uint8_t)(k * 7 + 1));
    }
    for (int k = 0; k < n; k++) CHECK(all(p[k], size[k], (uint8_t)(k * 7 + 1)));
    for (int k = 0; k < n; k++) CHECK(w32_heap_free(p[(k * 7) % n]));  // (n is no multiple of 7)
  }
}

static void edges(void) {
  uint32_t p = w32_heap_alloc(100), stale = p;
  CHECK(w32_heap_free(p) && !w32_heap_free(p) && w32_heap_size(p) == 0xffffffffu);  // freed twice, no block any more
  CHECK(!w32_heap_free(0) && !w32_heap_free(0x1000) && !w32_heap_realloc(0, 10, 0, 0) && !w32_heap_realloc(stale, 10, 0, 0));
  CHECK(!w32_heap_get(0x7fff0001u, 0) && !w32_heap_get(0xffffffffu, 1));
  p = w32_heap_alloc(10);
  CHECK(!w32_heap_realloc(p, 0xfffffff0u, 0, 0) && w32_heap_size(p) == 10);  // a call that fails leaves the block

  // grown and shrunk through every size: what it had stays, the rest is zeros
  uint32_t had = 10;
  set(p, had, 0xa5);
  for (uint32_t n = 11; n < 300000; n += n / 5) {
    uint32_t q = w32_heap_realloc(p, n, 0, n & 1);
    CHECK(q && w32_heap_size(q) == n && all(q, had, 0xa5) && all(q + had, n - had, 0));
    if (!(p = q)) return;
    set(p, had = n, 0xa5);
  }
  for (uint32_t n = had / 2; n; n /= 3) {
    uint32_t q = w32_heap_realloc(p, n, 0, 0);
    CHECK(q && w32_heap_size(q) == n && all(q, n, 0xa5));
    p = q;
  }
  CHECK(w32_heap_free(p));
  // in its place, or not at all
  p = w32_heap_alloc(1000);
  CHECK(w32_heap_realloc(p, 20, 1, 0) == p && w32_heap_size(p) == 20);
  CHECK(!w32_heap_realloc(p, 1 << 20, 1, 0) && w32_heap_size(p) == 20);
  CHECK(w32_heap_free(p));
}

// Large blocks, freed in another order than they were made, join again: what the heap takes of the arena stays near the
// most that was in use at once
static void large(void) {
  enum { N = 200 };
  uint32_t p[N], s = 1, before = rc32_arena_used(), most = 0;
  for (int round = 0; round < 12; round++) {
    uint32_t sum = 0;
    for (int k = 0; k < N; k++) {
      uint32_t n = 33000 + (s = s * 1103515245 + 12345) / 65536 % 65536 * 6;
      sum += n + 4096;
      p[k] = w32_heap_get(n, 0);
      CHECK(p[k] && all(p[k], n, 0));
      if (p[k]) set(p[k], n, 0xff);
    }
    for (int k = 0; k < N; k++) CHECK(w32_heap_free(p[(k * 37 + round) % N]));
    if (sum > most) most = sum;
    uint32_t q = w32_heap_get(sum / 4 * 3, 1);  // most of it in one piece
    CHECK(q && all(q, sum / 4 * 3, 0) && w32_heap_free(q));
  }
  uint32_t took = rc32_arena_used() - before;
  printf("test_heap: 2,400 large blocks, at most %u MB at once: the arena grew by %u MB\n", most >> 20, took >> 20);
  CHECK(old || took < most / 4 * 5);
}

// Many threads, a third of the blocks freed by another thread than the one that made them
enum { THREADS = 8, LIVE = 2000, CALLS = 300000, SHARED = 256 };
typedef struct { uint32_t p, n; uint8_t v; } block;
static block shared[SHARED];
static pthread_mutex_t shared_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t rnd(uint32_t *s) {
  *s ^= *s << 13, *s ^= *s >> 17, *s ^= *s << 5;
  return *s;
}
static uint32_t some_size(uint32_t *s) {  // mostly small, as a game's are
  uint32_t r = rnd(s) % 1000, top = r < 600 ? 64 : r < 900 ? 256 : r < 990 ? 4096 : r < 999 ? 40000 : 400000;
  return rnd(s) % top;
}
static void *thread(void *arg) {
  uint32_t s = 12345 + 977 * (uint32_t)(uintptr_t)arg;
  block *live = calloc(LIVE, sizeof *live);
  for (int k = 0; k < CALLS; k++) {
    block *b = &live[rnd(&s) % LIVE];
    if (rnd(&s) % 3 == 0) {  // swapped for one another thread left
      pthread_mutex_lock(&shared_mu);
      block *o = &shared[rnd(&s) % SHARED], t = *o;
      *o = *b, *b = t;
      pthread_mutex_unlock(&shared_mu);
    }
    if (!b->p) {
      b->n = some_size(&s);
      b->v = (uint8_t)rnd(&s);
      b->p = w32_heap_get(b->n, k & 1);
      CHECK(b->p && all(b->p, b->n < 4096 ? b->n : 4096, 0));
      if (b->p) set(b->p, b->n, b->v);
      continue;
    }
    CHECK(w32_heap_size(b->p) == b->n && all(b->p, b->n < 4096 ? b->n : 4096, b->v));
    if (rnd(&s) % 4) {
      CHECK(w32_heap_free(b->p));
      b->p = 0;
    } else {
      uint32_t n = some_size(&s), q = w32_heap_realloc(b->p, n, 0, 0);
      CHECK(q && all(q, n < b->n ? n : b->n, b->v));
      if (q) set(b->p = q, b->n = n, b->v);
    }
  }
  for (int k = 0; k < LIVE; k++)
    if (live[k].p) CHECK(w32_heap_free(live[k].p));
  free(live);
  return 0;
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static void threads(void) {
  uint32_t used = 0;
  double t0 = now();
  for (int round = 0; round < 3; round++) {  // new threads each time: the lists of those that ended are used again
    pthread_t t[THREADS];
    for (uintptr_t k = 0; k < THREADS; k++) pthread_create(&t[k], 0, thread, (void *)(k + 1));
    for (int k = 0; k < THREADS; k++) pthread_join(t[k], 0);
    if (!round) used = rc32_arena_used();
  }
  for (int k = 0; k < SHARED; k++)
    if (shared[k].p) CHECK(w32_heap_free(shared[k].p));
  printf("test_heap: 3 x %d threads of %d calls: %.1f s, the arena at %u MB after the first round, %u MB after the third\n",
         THREADS, CALLS, now() - t0, used >> 20, rc32_arena_used() >> 20);
  CHECK(rc32_arena_used() < used + used / 2);
}

// The arena used up: no block, no crash, and what is freed is there again
static void full(void) {
  uint32_t p[4], n = 0;
  while (n < 4 && (p[n] = w32_heap_get(1u << 30, 0))) n++;  // (it has 2.5 GB; nothing is written to these)
  CHECK(n && n < 4);
  while (n) CHECK(w32_heap_free(p[--n]));
  CHECK((p[0] = w32_heap_get(5000, 1)) && w32_heap_free(p[0]));
}

int main(void) {
  const char *e = getenv("LP_HEAP");
  if (rc32_mem_init()) return 1;
  old = e && !strcmp(e, "old");
  sizes();
  edges();
  large();
  threads();
  full();
  printf("test_heap%s: %s\n", old ? " (LP_HEAP=old)" : "", fails ? "FAILED" : "OK");
  return fails != 0;
}
