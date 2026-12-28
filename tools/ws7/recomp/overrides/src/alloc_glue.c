// Override module `alloc`: the Mac game's allocator, its small blocks, and its small string added to and let go,
// native, on Linux (busy.h has the switch, RS_NATIVE_ALLOC). Learn & Play's are win-x86/shims/win32_efd.c.
//
// Every string, JSON value and list node of the game is a block of efd's allocator, hundreds of thousands of them each
// time a menu opens. A block of 8 to 512 bytes comes from a pool of its size through a list that each thread keeps
// (pthread_getspecific): one entry off the list, and one number of the pool's, under the pool's lock. That is done here
// on the game's own lists, with its own lock, so a block made by either is freed by the other. What isn't that is the
// game's own function's: a smaller or larger block, a thread without lists, an empty list to fill, a full one to hand
// back.
//
// The Mac's compiler put the string's other two functions that are native in Learn & Play, one made and one assigned,
// into each of their callers: here they are the blocks alone.
//
// Memory order: the lists are the thread's own; the pool's number is written under its lock.
#include <pthread.h>

#include "busy.h"
#include "rc_ov.h"

static busy_part part = {"RS_NATIVE_ALLOC", "the allocator", -1};

static inline uint64_t r64(uint64_t at) { return *(const uint64_t *)(uintptr_t)at; }
static inline void w64(uint64_t at, uint64_t v) { *(uint64_t *)(uintptr_t)at = v; }
static inline uint8_t r8(uint64_t at) { return *(const uint8_t *)(uintptr_t)at; }

// The game's lock, by the functions its code calls (the image's import slots)
static inline void lock(uint64_t pool) {
  ((int (*)(uint64_t))(uintptr_t)r64(RC_GA(mutex_lock_at)))(pool + RC_OFF(efd_pool_lock));
}
static inline void unlock(uint64_t pool) {
  ((int (*)(uint64_t))(uintptr_t)r64(RC_GA(mutex_unlock_at)))(pool + RC_OFF(efd_pool_lock));
}

// This thread's list for blocks of a size, {first block, how many}, and the size's pool: 0 where there is none. Sizes
// under 16 have a pool each, the others one for every 16 bytes.
static inline uint64_t list_of(uint64_t heap, uint64_t size, uint64_t *pool) {
  if (size < 8 || size > 0x200 || !r8(RC_GA(efd_pool_lists_on))) return 0;
  const uint64_t lists = (uint64_t)(uintptr_t)pthread_getspecific((pthread_key_t)r64(RC_GA(efd_pool_tls_index)));
  if (!lists) return 0;
  const uint64_t k = size < 16 ? size - 1 : ((size - 1) >> 4) + 15;
  *pool = heap + RC_OFF(efd_pools) + RC_OFF(efd_pool_size) * k;
  return lists + 16 * k;
}

// A block, or 0: the game's own has to make one
static inline uint64_t take(uint64_t heap, uint64_t size) {
  uint64_t pool, list = list_of(heap, size, &pool), p;
  if (__builtin_expect(!list || !(p = r64(list)), 0)) return 0;
  w64(list, r64(p));
  w64(list + 8, r64(list + 8) - 1);
  lock(pool);
  w64(pool + RC_OFF(efd_pool_used), r64(pool + RC_OFF(efd_pool_used)) + r64(pool + RC_OFF(efd_pool_block)));
  unlock(pool);
  return p;
}
static inline int give(uint64_t heap, uint64_t p, uint64_t size) {
  uint64_t pool, list = list_of(heap, size, &pool), n;
  if (__builtin_expect(!list || (n = r64(list + 8)) >= 32, 0)) return 0;  // 32: they go back to the pool first
  w64(p, r64(list));
  w64(list, p);
  w64(list + 8, n + 1);
  lock(pool);
  w64(pool + RC_OFF(efd_pool_used), r64(pool + RC_OFF(efd_pool_used)) - r64(pool + RC_OFF(efd_pool_block)));
  unlock(pool);
  return 1;
}

// --- the allocator's two methods ------------------------------------------------------------------------------------
// efd_heap_alloc (heap, size_t *size, size_t *align, unsigned flags, ...). Without the flag 0x400 the block has its
// size and address in the 16 bytes before what the caller gets, for a free that doesn't know them, and *size counts
// them.
#define BARE 0x400
static inline uint64_t full_of(uint64_t size, uint64_t align, uint64_t flags) {
  return flags & BARE ? size : size + ((align + 15) & -align);
}
static inline uint64_t told(uint64_t p, uint64_t full, uint64_t align, uint64_t flags) {
  if (flags & BARE) return p;
  const uint64_t at = (p + align + 15) & -align;
  w64(at - 16, full), w64(at - 8, p);
  return at;
}
static int efd_heap_alloc_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t align = r64(a[2]), full = full_of(r64(a[1]), align, a[3]), p = take(a[0], full);
  (void)c;
  if (!p) return 0;
  w64(a[1], full);
  *r = told(p, full, align, a[3]);
  return 1;
}
static int efd_heap_free_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {  // (heap, block, hint, size or -1)
  uint64_t p = a[1], size = a[3];
  (void)c;
  *r = 0;
  if (!p) return 1;
  if (size == ~0ull) size = r64(p - 16), p = r64(p - 8);
  return give(a[0], p, size);
}

// --- the game's ways to it ------------------------------------------------------------------------------------------
// The allocator there is; 0 before the first call, which makes it, and for another kind.
static inline uint64_t heap_now(uint64_t at, uint64_t method) {
  if (r8(RC_GA(efd_heap_set)) != 1) return 0;
  const uint64_t heap = r64(r64(RC_GA(efd_heap)));
  return r64(r64(heap) + at) == RC_A(method) ? heap : 0;
}
#define HEAP_ALLOCS heap_now(0x10, RC_ADDR(efd_heap_alloc))
#define HEAP_FREES heap_now(0x18, RC_ADDR(efd_heap_free))
static inline int made(uint64_t size, uint64_t flags, uint64_t *r) {  // aligned to 16
  const uint64_t heap = HEAP_ALLOCS, full = full_of(size ? size : 1, 16, flags), p = heap ? take(heap, full) : 0;
  if (!p) return 0;
  *r = told(p, full, 16, flags);
  return 1;
}
static int efd_malloc_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) { return (void)c, made(a[0], a[1], r); }
static int efd_alloc_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) { return (void)c, made(a[0], BARE, r); }
static int efd_free_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {  // nothing once the allocator is gone
  uint64_t heap;
  *r = 0;
  if (!a[0] || r8(RC_GA(efd_heap_gone))) return 1;
  return (heap = HEAP_FREES) && efd_heap_free_native(c, (uint64_t[6]){heap, a[0], 9, a[1] ? a[1] : 1}, r);
}
static int efd_delete_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  uint64_t heap;
  *r = 0;
  if (!a[0]) return 1;
  return (heap = HEAP_FREES) && efd_heap_free_native(c, (uint64_t[6]){heap, a[0], 3, a[1]}, r);
}

// --- RS_NATIVE_ALLOC=check ------------------------------------------------------------------------------------------
// What the native one would leave is worked out first, from the thread's own list, then the game's own runs, and what
// it left is compared.
BUSY_PLAIN_OWN(efd_heap_alloc)
BUSY_PLAIN_OWN(efd_heap_free)
BUSY_PLAIN_OWN(efd_malloc)
BUSY_PLAIN_OWN(efd_alloc)
BUSY_PLAIN_OWN(efd_free)
BUSY_PLAIN_OWN(efd_delete)
typedef uint64_t own_fn(rc_ctx *c, const uint64_t a[6]);
static uint64_t alloc_both(rc_ctx *c, const uint64_t a[6], own_fn *own, const char *name, uint64_t heap, uint64_t size,
                           uint64_t align, uint64_t flags) {
  uint64_t pool, list = 0, p = 0, next = 0, n = 0;
  busy_enter();
  const uint64_t full = full_of(size, align, flags);
  if (heap && (list = list_of(heap, full, &pool)) && (p = r64(list))) next = r64(p), n = r64(list + 8);
  busy_leave();
  const uint64_t r = own(c, a);
  busy_enter();
  if (p) {
    const uint64_t at = flags & BARE ? p : (p + align + 15) & -align;
    busy_checked(&part, name, r64(list) == next && r64(list + 8) == n - 1 && r == at &&
                                  (flags & BARE || (r64(r - 16) == full && r64(r - 8) == p)));
  }
  busy_leave();
  return r;
}
static uint64_t free_both(rc_ctx *c, const uint64_t a[6], own_fn *own, const char *name, uint64_t heap, uint64_t p,
                          uint64_t size) {
  uint64_t pool, list = 0, first = 0, n = 32;
  busy_enter();
  if (p && size == ~0ull) size = r64(p - 16), p = r64(p - 8);
  if (p && heap && (list = list_of(heap, size, &pool))) first = r64(list), n = r64(list + 8);
  busy_leave();
  const uint64_t r = own(c, a);
  busy_enter();
  if (n < 32) busy_checked(&part, name, r64(list) == p && r64(list + 8) == n + 1 && r64(p) == first);
  busy_leave();
  return r;
}
static uint64_t efd_heap_alloc_both(rc_ctx *c, const uint64_t a[6]) {
  return alloc_both(c, a, efd_heap_alloc_own, "efd_heap_alloc", a[0], r64(a[1]), r64(a[2]), a[3]);
}
static uint64_t efd_heap_free_both(rc_ctx *c, const uint64_t a[6]) {
  return free_both(c, a, efd_heap_free_own, "efd_heap_free", a[0], a[1], a[3]);
}
static uint64_t efd_malloc_both(rc_ctx *c, const uint64_t a[6]) {
  return alloc_both(c, a, efd_malloc_own, "efd_malloc", HEAP_ALLOCS, a[0] ? a[0] : 1, 16, a[1]);
}
static uint64_t efd_alloc_both(rc_ctx *c, const uint64_t a[6]) {
  return alloc_both(c, a, efd_alloc_own, "efd_alloc", HEAP_ALLOCS, a[0] ? a[0] : 1, 16, BARE);
}
static uint64_t efd_free_both(rc_ctx *c, const uint64_t a[6]) {
  return free_both(c, a, efd_free_own, "efd_free", HEAP_FREES, r8(RC_GA(efd_heap_gone)) ? 0 : a[0], a[1] ? a[1] : 1);
}
static uint64_t efd_delete_both(rc_ctx *c, const uint64_t a[6]) {
  return free_both(c, a, efd_delete_own, "efd_delete", HEAP_FREES, a[0], a[1]);
}
BUSY_PLAIN(efd_heap_alloc, part)
BUSY_PLAIN(efd_heap_free, part)
BUSY_PLAIN(efd_malloc, part)
BUSY_PLAIN(efd_alloc, part)
BUSY_PLAIN(efd_free, part)
BUSY_PLAIN(efd_delete, part)

// --- the small string -----------------------------------------------------------------------------------------------
// 16 bytes of its own or a block's address, then the end of the text, then the end of the room: where that points at
// the word before it, the text is in the string itself.
static inline uint64_t str_own(uint64_t s) { return r64(s + 24) == s + 16; }
static inline uint64_t str_begin(uint64_t s) { return str_own(s) ? s : r64(s); }
static inline uint64_t str_room(uint64_t s) { return str_own(s) ? 16 : r64(s + 24) - r64(s); }
static inline uint64_t str_more(uint64_t len, uint64_t n) { return len + (len > n ? len : n) + 1; }

// efd_str_destroy (string *). The game sets a mark around the free.
static int efd_str_destroy_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  *r = 0;
  if (str_own(a[0]) || !r64(a[0])) return 1;
  const uint64_t p = r64(a[0]), size = r64(a[0] + 24) - p;
  *(volatile uint8_t *)(uintptr_t)RC_GA(efd_free_flag) = 1;
  if (!efd_free_native(c, (uint64_t[6]){p, size}, r)) OV_GUEST(efd_free, p, size);
  *(volatile uint8_t *)(uintptr_t)RC_GA(efd_free_flag) = 0;
  return 1;
}
BUSY_PLAIN_OWN(efd_str_destroy)
// (check: the block is efd_free's)
static uint64_t efd_str_destroy_both(rc_ctx *c, const uint64_t a[6]) { return efd_str_destroy_own(c, a); }
BUSY_PLAIN(efd_str_destroy, part)

// string_append (string *, const char *begin, const char *end): the string. Where the text fits the room there is, it
// is put there. Where it doesn't, both go to a new block, of the old length and the larger of the two.
static int string_append_native(rc_ctx *c, const uint64_t a[6], uint64_t *r) {
  const uint64_t s = a[0], from = a[1], n = a[2] - from;
  *r = s;
  if (!n) return 1;
  const uint64_t b = str_begin(s), end = r64(s + 16), len = end - b;
  if (n > 0x3fffffff || len > 0x3fffffff - n) return 0;
  if (len + n < str_room(s)) {
    memmove((void *)(uintptr_t)end, (const void *)(uintptr_t)from, n);
    *(char *)(uintptr_t)(end + n) = 0;
    w64(s + 16, end + n);
    return 1;
  }
  const uint64_t more = str_more(len, n);
  uint64_t p;
  if (!made(more, BARE, &p)) p = OV_GUEST(efd_malloc, more, BARE);
  memcpy((void *)(uintptr_t)p, (const void *)(uintptr_t)b, len);
  memcpy((void *)(uintptr_t)(p + len), (const void *)(uintptr_t)from, n);
  *(char *)(uintptr_t)(p + len + n) = 0;
  if (!str_own(s)) efd_str_destroy_native(c, (uint64_t[6]){s}, r), *r = s;
  w64(s, p), w64(s + 16, p + len + n), w64(s + 24, p + more);
  return 1;
}
BUSY_PLAIN_OWN(string_append)
// check: the game's own, on the string; the text it should have is worked out before
static uint64_t string_append_both(rc_ctx *c, const uint64_t a[6]) {
  const uint64_t s = a[0], n = a[2] - a[1];
  busy_enter();
  const uint64_t len = r64(s + 16) - str_begin(s), room = str_room(s);
  char *t = n < 1u << 20 ? malloc(len + n + 1) : NULL;
  if (t) {
    memcpy(t, (const void *)(uintptr_t)str_begin(s), len);
    memcpy(t + len, (const void *)(uintptr_t)a[1], n);
    t[len + n] = 0;
  }
  busy_leave();
  const uint64_t r = string_append_own(c, a);
  busy_enter();
  if (t)
    busy_checked(&part, "string_append",
                 r == s && r64(s + 16) - str_begin(s) == len + n &&
                     !memcmp((const void *)(uintptr_t)str_begin(s), t, len + n + 1) &&
                     str_room(s) == (len + n < room || !n ? room : str_more(len, n)));
  busy_leave();
  free(t);
  return r;
}
BUSY_PLAIN(string_append, part)
