// The guest's heap (win32_shims.h: w32_heap_*), one for everything that hands out memory: kernel32's Heap*, Global* and
// Local*, ole32's and oleaut32's, and msvcr100's malloc and operator new (win32_crtheap.c). So a block from any of them
// can be freed by any other.
//
// A block is 16-aligned. The 8 bytes before it are its header: the size asked for, and a tag that says whether it is in
// use, and its class. Up to 32 KB a block is a cell of one of 86 sizes: steps of 16 bytes to 640, then eight to a
// doubling. Cells of a size are cut from runs of the arena. A free one waits on a list: the thread's own first, which
// takes no lock, then the size's, which has a lock of its own. A larger block is a run of 4 KB pages, joined with its
// free neighbours when it is freed. Nothing goes back to the arena, which only grows.
//
// A block reads as zeros up to the size asked for, whoever asks: the seam's heap has always done so, though Windows
// promises it for HEAP_ZERO_MEMORY and calloc alone. A free block keeps what it had until it is handed out again.
//
// LP_HEAP=old: 1.24.0's heap (win32_heap_old.c), kept for one release to compare with; it is still the default on
// Apple's systems, where nobody has run this one yet (=new). LP_HEAP_FILL=N: blocks that aren't promised to be zeros
// are filled with bytes of N, to find code that counts on them.
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_shims.h"

#define MOST 0x7fff0000u         // the largest request
#define HEAD 8u                  // the header: at g the size (free: the next free cell), at g + 4 the tag; the block is g + HEAD
#define USED 0x48450000u         // the tag's upper half, "HE"; the lower is the class
#define FREE 0x46520000u         // "FR"; a cell that was never used has no tag at all, and reads as zeros
#define KIND(tag) ((tag) & 0xffff0000u)
#define LARGE 0xffffu            // the class of a run of pages
#define FINE 640u                // the last of the 16-byte steps
#define TOP (32u << 10)          // the largest cell, its header included
#define NCLASS 86
#define RUN (64u << 10)          // what a size takes of the arena at once, or four cells when that is more
#define KEEP (64u << 10)         // what a thread keeps of one size, or sixteen cells
#define PAGE 4096u

typedef struct { uint32_t head, n; } cell_list;
typedef struct { cell_list l[NCLASS]; } thread_cells;
static __thread thread_cells *mine;

static struct {
  pthread_mutex_t mu;
  uint32_t head;                 // the free cells
  uint32_t run, end;             // what is left of the run being cut
} sizes[NCLASS];
static uint32_t cell[NCLASS];    // a class's size
static uint16_t batch[NCLASS];   // the cells a thread takes from a size's list at once
static uint16_t keep[NCLASS];    // the cells a thread keeps

static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_key_t cells_key;
static int old;                  // LP_HEAP=old
static int fill;                 // LP_HEAP_FILL
static _Atomic uint64_t taken;   // bytes of the arena

static void cells_end(void *p);
static void heap_init(void) {
  const char *e = getenv("LP_HEAP");
#ifdef __APPLE__
  old = !e || strcmp(e, "new");
#else
  old = e && !strcmp(e, "old");
#endif
  if (old) fprintf(stderr, "w32: the heap is 1.24.0's (LP_HEAP)\n");
  if ((e = getenv("LP_HEAP_FILL"))) fill = atoi(e) & 0xff;
  int k = 0;
  for (uint32_t s = 16; s <= FINE; s += 16) cell[k++] = s;
  for (uint32_t d = 512; d < TOP; d *= 2)
    for (uint32_t s = d + d / 8; s <= 2 * d; s += d / 8)
      if (s > FINE) cell[k++] = s;
  for (k = 0; k < NCLASS; k++) {
    uint32_t b = RUN / 4 / cell[k], n = KEEP / cell[k];
    batch[k] = (uint16_t)(b > 32 ? 32 : b < 1 ? 1 : b);
    keep[k] = (uint16_t)(n < 16 ? 16 : n);
    pthread_mutex_init(&sizes[k].mu, 0);
  }
  pthread_key_create(&cells_key, cells_end);
}

// The smallest class whose cells hold n bytes, 0 < n <= TOP
static inline uint32_t class_of(uint32_t n) {
  if (n <= FINE) return (n + 15) / 16 - 1;
  uint32_t top = 31 - (uint32_t)__builtin_clz(n - 1);          // 2^top < n <= 2^(top + 1)
  uint32_t eighth = (n - 1 - (1u << top)) >> (top - 3);        // the eighth of that doubling it ends in, from 0
  return FINE / 16 - 2 + 8 * (top - 9) + eighth;               // (the first doubling's two lowest are fine steps)
}

static inline uint32_t next_of(uint32_t g) { return w32_rd32(g); }
static inline void set_next(uint32_t g, uint32_t next) { w32_wr32(g, next); }
static inline uint32_t tag_of(uint32_t p) { return p >= 0x10010 ? w32_rd32(p - 4) : 0; }
static inline int is_block(uint32_t p) { return KIND(tag_of(p)) == USED; }

// --- cells -------------------------------------------------------------------------------------------
// A cell of class k from the size's list or its run, under its lock; 0 when the arena has no more
static uint32_t cell_take(uint32_t k) {
  uint32_t g = sizes[k].head;
  if (g) {
    sizes[k].head = next_of(g);
    return g;
  }
  if (sizes[k].run == sizes[k].end) {
    uint32_t n = RUN / cell[k] > 4 ? RUN / cell[k] : 4, r = rc32_alloc(n * cell[k] + HEAD);
    if (!r) return 0;
    sizes[k].run = r + 16 - HEAD;  // (the arena's blocks are 16-aligned, and so are the heap's)
    sizes[k].end = sizes[k].run + n * cell[k];
    atomic_fetch_add_explicit(&taken, n * cell[k], memory_order_relaxed);
  }
  g = sizes[k].run;
  sizes[k].run += cell[k];
  return g;
}

// The first n cells of a thread's list of class k, to the size's
static void cells_give(cell_list *l, uint32_t k, uint32_t n) {
  uint32_t first = l->head, last = first;
  for (uint32_t i = 1; i < n; i++) last = next_of(last);
  l->head = next_of(last);
  l->n -= n;
  pthread_mutex_lock(&sizes[k].mu);
  set_next(last, sizes[k].head);
  sizes[k].head = first;
  pthread_mutex_unlock(&sizes[k].mu);
}

static thread_cells *cells_new(void) {  // this thread's lists; 0 with the old heap, or no memory
  pthread_once(&once, heap_init);
  if (!old && (mine = calloc(1, sizeof *mine))) pthread_setspecific(cells_key, mine);
  return mine;
}
static void cells_end(void *p) {  // the thread ends
  thread_cells *t = p;
  for (uint32_t k = 0; k < NCLASS; k++)
    if (t->l[k].n) cells_give(&t->l[k], k, t->l[k].n);
  mine = 0;
  free(t);
}

// The thread's list of class k filled again, and one cell more
static uint32_t cells_fill(cell_list *l, uint32_t k) {
  pthread_mutex_lock(&sizes[k].mu);
  uint32_t g = cell_take(k), x;
  for (int i = 1; g && i < batch[k] && (x = cell_take(k)); i++) {
    set_next(x, l->head);
    l->head = x;
    l->n++;
  }
  pthread_mutex_unlock(&sizes[k].mu);
  return g;
}

// --- blocks over TOP: runs of pages ------------------------------------------------------------------
// The free runs, by address, no two of them neighbours. A block takes the smallest that fits and leaves the rest. A run in use
// has its length in its first word, 8 bytes before the block's header.
static struct { uint32_t at, n; } *runs;
static int nruns, room_runs;
static pthread_mutex_t runs_mu = PTHREAD_MUTEX_INITIALIZER;

static void run_drop(int k) { memmove(&runs[k], &runs[k + 1], (size_t)(--nruns - k) * sizeof *runs); }
static void run_free(uint32_t at, uint32_t n) {
  pthread_mutex_lock(&runs_mu);
  int k = 0, hi = nruns;  // the first run after this one
  while (k < hi) {
    int mid = (k + hi) / 2;
    if (runs[mid].at < at) k = mid + 1;
    else hi = mid;
  }
  if (k < nruns && at + n == runs[k].at) {
    n += runs[k].n;
    run_drop(k);
  }
  if (k && runs[k - 1].at + runs[k - 1].n == at) {
    runs[k - 1].n += n;
  } else {
    void *more = nruns < room_runs ? runs : realloc(runs, (size_t)(2 * room_runs + 256) * sizeof *runs);
    if (more) {  // (else its memory is lost to the heap)
      if (nruns == room_runs) room_runs = 2 * room_runs + 256;
      runs = more;
      memmove(&runs[k + 1], &runs[k], (size_t)(nruns++ - k) * sizeof *runs);
      runs[k].at = at;
      runs[k].n = n;
    }
  }
  pthread_mutex_unlock(&runs_mu);
}
static uint32_t run_take(uint32_t size) {  // the header's address, its tag 0 when the pages were never used
  uint32_t n = (size + 2 * HEAD + PAGE - 1) & ~(PAGE - 1), at = 0;
  int best = -1;
  pthread_mutex_lock(&runs_mu);
  for (int k = 0; k < nruns; k++)
    if (runs[k].n >= n && (best < 0 || runs[k].n < runs[best].n)) best = k;
  if (best >= 0) {
    at = runs[best].at;
    runs[best].at += n;
    if (!(runs[best].n -= n)) run_drop(best);
  }
  pthread_mutex_unlock(&runs_mu);
  if (at) {
    w32_wr32(at + HEAD + 4, FREE);
  } else {
    if (!(at = rc32_alloc(n))) return 0;
    atomic_fetch_add_explicit(&taken, n, memory_order_relaxed);
  }
  w32_wr32(at, n);
  return at + HEAD;
}

// --- the heap ------------------------------------------------------------------------------------------
// A block with its header written; *blank: it reads as zeros
static uint32_t take(uint32_t size, int *blank) {
  thread_cells *t = mine;
  if (size > MOST || (__builtin_expect(!t, 0) && !(t = cells_new()))) return 0;
  uint32_t g, k = LARGE;
  if (__builtin_expect(size <= TOP - HEAD, 1)) {
    k = class_of(size + HEAD);
    cell_list *l = &t->l[k];
    if (__builtin_expect((g = l->head) != 0, 1)) {
      l->head = next_of(g);
      l->n--;
    } else {
      g = cells_fill(l, k);
    }
  } else {
    g = run_take(size);
  }
  if (!g) return 0;
  *blank = !w32_rd32(g + 4);
  w32_wr32(g, size);
  w32_wr32(g + 4, USED | k);
  return g + HEAD;
}

uint32_t w32_heap_get(uint32_t size, int zero) {
  int blank, byte = zero ? 0 : fill;
  uint32_t p = take(size, &blank);
  if (!p) return old && size <= MOST ? w32_heap_old_alloc(size) : 0;
  if (!blank || byte) memset(RC32_H(p), byte, size);
  return p;
}
uint32_t w32_heap_alloc(uint32_t size) { return w32_heap_get(size, 1); }

uint32_t w32_heap_size(uint32_t p) {
  return is_block(p) ? w32_rd32(p - HEAD) : old ? w32_heap_old_size(p) : 0xffffffffu;
}

int w32_heap_free(uint32_t p) {
  uint32_t tag = tag_of(p), k = tag & 0xffffu, g = p - HEAD;
  if (__builtin_expect(KIND(tag) != USED, 0)) return old && w32_heap_old_free(p);  // not a block, or free already
  if (__builtin_expect(k >= NCLASS, 0)) {
    if (k != LARGE) return 0;
    w32_wr32(g + 4, FREE);
    run_free(g - HEAD, w32_rd32(g - HEAD));
    return 1;
  }
  w32_wr32(g + 4, FREE);
  thread_cells *t = mine;
  if (__builtin_expect(!t, 0) && !(t = cells_new())) return 1;  // (no memory for the thread's lists: the cell is lost)
  cell_list *l = &t->l[k];
  set_next(g, l->head);
  l->head = g;
  if (__builtin_expect(++l->n > keep[k], 0)) cells_give(l, k, l->n / 2);
  return 1;
}

uint32_t w32_heap_realloc(uint32_t p, uint32_t size, int in_place, int zero) {
  if (size > MOST) return 0;
  if (!is_block(p)) return old ? w32_heap_old_realloc(p, size, in_place) : 0;
  uint32_t had = w32_rd32(p - HEAD), k = tag_of(p) & 0xffffu, q = p;
  uint32_t room = k == LARGE ? w32_rd32(p - 2 * HEAD) - 2 * HEAD : cell[k] - HEAD;
  int blank = 0, byte = zero ? 0 : fill;
  if (size <= room && (in_place || size >= room / 2 || room <= 256)) {  // where it is, unless a much smaller cell would do
    w32_wr32(p - HEAD, size);
  } else {
    if (in_place || !(q = take(size, &blank))) return 0;
    memcpy(RC32_H(q), RC32_H(p), had < size ? had : size);
    w32_heap_free(p);
  }
  if (size > had && (!blank || byte)) memset(RC32_H(q + had), byte, size - had);
  return q;
}

const char *w32_heap_said(uint32_t tag) {
  return KIND(tag) == USED ? ", a block in use" : KIND(tag) == FREE ? ", a block given back" : "";
}
uint64_t w32_heap_taken(void) { return atomic_load_explicit(&taken, memory_order_relaxed); }
