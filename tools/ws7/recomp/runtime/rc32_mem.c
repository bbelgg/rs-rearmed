// 32-bit guests: the 4 GB guest window (rc32.h).
//
// The whole window is reserved PROT_NONE at start and committed in pieces: each image at its
// preferred base, and an arena for everything else the guest may point to (stacks, TEBs, heap
// blocks, the import areas). The first 64 KB stay unmapped, so a null pointer still faults. The
// arena steps over the images inside its range (Microsoft's DLLs prefer 0x78000000 and up). 64 KB on
// either side of the window are kept free with it: an address the translated code computes without
// the wrap at 4 GB (rc32_gen.h, RC_MR) faults there, as the wrapped one would.
//
// On Linux the window asks for huge pages (rs_huge_page, linux/compat), but for the threads' stacks. The game walks its
// scene from object to object all over its heap, and with 4 KB pages every other step is a page whose address the
// processor has to look up first. A huge page is there as a whole once a byte of it is touched. So the arena is committed
// by whole ones, and the stacks, of which a thread uses the top alone, lie together in blocks of their own.
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

#include "rc32.h"

#define WINDOW (1ull << 32)
#define EDGE 0x10000u  // (a whole number of pages: they have 4, 16 or 64 KB)
// The arena: above the usual image bases (0x400000, DLLs at 0x10000000..0x3fffffff) and below
// the top of the space a 32-bit large-address-aware process would see.
#define ARENA_LO 0x50000000u
#define ARENA_HI 0xf0000000u

uint8_t *rc_mem;
uint64_t rc_slide;  // the same base under the name a mod knows (RC_A)
uint64_t rc_img_lo, rc_img_hi;  // the game's image, host addresses (rc32_image_add)
static uint32_t arena_next = ARENA_LO, arena_committed = ARENA_LO;
static uint32_t step = 1u << 20;  // the arena is committed up to a multiple of this
static int huge;                  // the window is on huge pages, of `step` bytes
static pthread_mutex_t arena_mu = PTHREAD_MUTEX_INITIALIZER;
// the images' ranges [lo, hi)
#define MAX_RESERVED 16
static struct { uint64_t lo, hi; } reserved[MAX_RESERVED];
static int nreserved;

int rc32_mem_init(void) {
  if (rc_mem) return 0;
  size_t align = EDGE;
#ifdef __linux__
  size_t page = rs_huge_page();
  if (page) align = page;
#endif
  void *p = mmap(0, WINDOW + 2 * EDGE + align, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) {
    fprintf(stderr, "rc32: cannot reserve the 4 GB guest window (errno %d)\n", errno);
    return -1;
  }
  rc_mem = (uint8_t *)(((uintptr_t)p + EDGE + align - 1) & ~(uintptr_t)(align - 1));
  rc_slide = (uint64_t)(uintptr_t)rc_mem;
#ifdef __linux__
  if (page && !madvise(rc_mem, WINDOW, MADV_HUGEPAGE)) {
    huge = 1;
    step = (uint32_t)page;
  }
#endif
  return 0;
}

int rc32_mem_commit(uint32_t g, uint32_t size) {
  if (rc32_mem_init()) return -1;
  uint64_t pg = (uint64_t)getpagesize();
  uint64_t lo = (uint64_t)g & ~(pg - 1), hi = ((uint64_t)g + size + pg - 1) & ~(pg - 1);
  if (lo < 0x10000 || hi > WINDOW) return -1;
  return mprotect(rc_mem + lo, hi - lo, PROT_READ | PROT_WRITE);
}

void rc32_mem_guard(uint32_t g, uint32_t size) { mprotect(rc_mem + g, size, PROT_NONE); }

int rc32_mem_reserve(uint32_t g, uint32_t size) {
  uint64_t lo = g, hi = (uint64_t)g + size;
  int rc = -1;
  pthread_mutex_lock(&arena_mu);
  if (nreserved < MAX_RESERVED && !(lo < arena_next && hi > ARENA_LO)) {
    rc = 0;
    for (int k = 0; k < nreserved; k++)
      if (lo < reserved[k].hi && hi > reserved[k].lo) rc = -1;
    if (!rc) {
      reserved[nreserved].lo = lo;
      reserved[nreserved].hi = hi;
      nreserved++;
    }
  }
  pthread_mutex_unlock(&arena_mu);
  return rc;
}

uint32_t rc32_arena_used(void) { return arena_next - ARENA_LO; }

uint32_t rc32_alloc(uint32_t size) {
  if (rc32_mem_init()) return 0;
  pthread_mutex_lock(&arena_mu);
  uint64_t a = (arena_next + 15) & ~15u;
  uint32_t r = 0;
  for (int k = 0; k < nreserved; k++)  // step over the images (restart after each step)
    if (a < reserved[k].hi && a + size > reserved[k].lo) {
      a = (reserved[k].hi + 15) & ~15ull;
      k = -1;
    }
  if (a > arena_committed) arena_committed = (uint32_t)(a & ~0xfffull);  // a page boundary
  if (a + size <= ARENA_HI) {
    arena_next = (uint32_t)(a + size);
    if (arena_next > arena_committed) {
      uint32_t to = (uint32_t)(((uint64_t)arena_next + step - 1) & ~(uint64_t)(step - 1));
      if (rc32_mem_commit(arena_committed, to - arena_committed) == 0) {
        arena_committed = to;
        r = (uint32_t)a;
      }
    } else {
      r = (uint32_t)a;
    }
  }
  // No clearing: the arena only grows, so a block is pages of the window nothing has written yet,
  // which read as zero, and one that is never written (most of a stack) stays out of memory.
  pthread_mutex_unlock(&arena_mu);
  return r;
}

// Ordinary pages for memory that is mostly never touched
static void small_pages(uint32_t g, uint32_t size) {
#ifdef __linux__
  uint32_t pg = (uint32_t)getpagesize(), lo = (g + pg - 1) & ~(pg - 1), hi = (g + size) & ~(pg - 1);
  if (huge && hi > lo) madvise(rc_mem + lo, hi - lo, MADV_NOHUGEPAGE);
#else
  (void)g, (void)size;
#endif
}

#define STACKS (32u << 20)
uint32_t rc32_alloc_stack(uint32_t size) {
  static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  static uint32_t next, end;
  if (rc32_mem_init()) return 0;
  if (!huge || size > STACKS) return rc32_alloc(size);
  pthread_mutex_lock(&mu);
  size = (size + 15) & ~15u;
  if (end - next < size && (next = rc32_alloc(STACKS))) {
    end = next + STACKS;
    small_pages(next, STACKS);
  }
  uint32_t r = next;
  if (r) next += size;
  else end = 0;
  pthread_mutex_unlock(&mu);
  return r ? r : rc32_alloc(size);
}

int rc32_mem_fresh(uint32_t g, uint32_t size) {
  uint64_t pg = (uint64_t)getpagesize();
  if ((g & (pg - 1)) || (size & (pg - 1)) || g < 0x10000 || (uint64_t)g + size > WINDOW) return -1;
  void *p = mmap(rc_mem + g, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED, -1, 0);
  if (p == MAP_FAILED) return -1;
  small_pages(g, size);  // (a stack's again)
  return 0;
}
