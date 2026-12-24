// The guest's heap as 1.24.0 had it, behind LP_HEAP=old (win32_heap.c): kept for one release to compare with, and still
// the default on Apple's systems until somebody has run the new one there. Then this file goes.
//
// A block has a 16-byte header (requested size, the class capacity, a magic) before the address the guest gets. Up to
// 1 MB the blocks come from w32_galloc's power-of-two classes; larger ones are 64 KB-rounded runs kept on a free list.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_shims.h"

#define HMAGIC 0x48454150u  // "HEAP"
#define BIG (1u << 20)
typedef struct big { uint32_t g, cap; struct big *next; } big;
static big *big_free;
static pthread_mutex_t big_mu = PTHREAD_MUTEX_INITIALIZER;

static uint32_t cap_for(uint32_t n) {
  if (n <= BIG) {
    uint32_t c = 16;
    while (c < n) c <<= 1;
    return c;
  }
  return (n + 0xffff) & ~0xffffu;
}

uint32_t w32_heap_old_alloc(uint32_t size) {
  if (size > 0x7fff0000u) return 0;
  uint32_t cap = cap_for(size + 16), g = 0;
  // Only what was asked for is cleared in a block that is used again, not its whole class or
  // capacity: w32_heap_old_realloc clears what a block grows into.
  if (cap <= BIG) {
    g = w32_galloc_part(cap, size + 16);
  } else {
    pthread_mutex_lock(&big_mu);
    for (big **p = &big_free; *p; p = &(*p)->next)
      if ((*p)->cap >= cap && (*p)->cap <= 2 * cap) {
        big *b = *p;
        *p = b->next;
        g = b->g;
        cap = b->cap;
        free(b);
        break;
      }
    pthread_mutex_unlock(&big_mu);
    if (g) memset(RC32_H(g), 0, size + 16);
    else g = rc32_alloc(cap);
  }
  if (!g) return 0;
  w32_wr32(g, size);
  w32_wr32(g + 4, cap);
  w32_wr32(g + 8, HMAGIC);
  return g + 16;
}
static int is_block(uint32_t p) { return p >= 0x10010 && w32_rd32(p - 8) == HMAGIC; }
uint32_t w32_heap_old_size(uint32_t p) { return is_block(p) ? w32_rd32(p - 16) : 0xffffffffu; }
int w32_heap_old_free(uint32_t p) {
  if (!is_block(p)) return 0;
  uint32_t g = p - 16, cap = w32_rd32(g + 4);
  w32_wr32(g + 8, 0);
  if (cap <= BIG) {
    w32_gfree(g, cap);
  } else {
    big *b = malloc(sizeof *b);
    *b = (big){g, cap, 0};
    pthread_mutex_lock(&big_mu);
    b->next = big_free;
    big_free = b;
    pthread_mutex_unlock(&big_mu);
  }
  return 1;
}
uint32_t w32_heap_old_realloc(uint32_t p, uint32_t n, int in_place) {
  if (!is_block(p) || n > 0x7fff0000u) return 0;  // (n + 16 must not wrap)
  uint32_t old = w32_rd32(p - 16), cap = w32_rd32(p - 12);
  if (n + 16 <= cap) {
    if (n > old) memset(RC32_H(p + old), 0, n - old);
    w32_wr32(p - 16, n);
    return p;
  }
  if (in_place) return 0;
  uint32_t q = w32_heap_old_alloc(n);
  if (!q) return 0;
  memcpy(RC32_H(q), RC32_H(p), old < n ? old : n);
  w32_heap_old_free(p);
  return q;
}
