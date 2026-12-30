// The game's allocator, its small blocks, and its small string (docs/windows/DESIGN.md "Libraries"). Every string, JSON
// value and list node of the game is a block of efd's allocator, and a menu's opening makes and frees hundreds of
// thousands: a tenth to a sixth of a pause was the way there and back. A block up to 512 bytes comes from a pool of its
// size through a list each thread keeps (TlsGetValue): one entry off the list, one number of the pool's, under the
// pool's critical section. That is done here on the game's own lists, with its own lock, so a block made by either is
// freed by the other. What isn't that (a larger block, a thread without lists, a full list to hand back) is the game's
// own (W_, win32.list `wrap`).
//
// LP_NATIVE_ALLOC=0: the game's own, all of it. =check: each is worked out here first, then done by the game's code
// under the same lock, and what the two leave is compared.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "win32_efd.h"

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }

static int mode_ = -1;  // 0 the game's own, 1 native, 2 both, compared
static uint64_t n_native, n_own, n_bad;
static __attribute__((noinline)) int mode_set(void) {
  const char *e = getenv("LP_NATIVE_ALLOC");
  int m = !e || !*e ? 1 : !strcmp(e, "0") ? 0 : !strcmp(e, "check") ? 2 : 1;
  if (mode_ < 0 && m != 1)
    fprintf(stderr, "lp: the game's allocator runs translated%s (LP_NATIVE_ALLOC=%s)\n", m ? ", checked" : "", e);
  mode_ = m;
  return m;
}
static inline int mode(void) { return __builtin_expect(mode_ < 0, 0) ? mode_set() : mode_; }
static void checked(int known, int same) {
  uint64_t n = __atomic_add_fetch(known ? &n_native : &n_own, 1, __ATOMIC_RELAXED);
  if (known && !same && __atomic_fetch_add(&n_bad, 1, __ATOMIC_RELAXED) < 20)
    fprintf(stderr, "lp: native allocator: a difference\n");
  if (known && !(n & 0xfffff))
    fprintf(stderr, "lp: native allocator: %llu native, %llu the game's own, %llu different\n",
            (unsigned long long)n_native, (unsigned long long)n_own, (unsigned long long)n_bad);
}

// The pool of a size (4 to 512) and this thread's list for it, {first block, how many}: 0 when the thread has none.
// Sizes under 16 have a pool each, the others one for every 16 bytes.
static inline uint32_t pool_of(rc_ctx *c, uint32_t heap, uint32_t size, uint32_t *list) {
  uint32_t key = rd(RC_ADDR(efd_pool_tls_index)), k = size < 16 ? size - 1 : ((size + 15) >> 4) + 14;
  if (!rd8(RC_ADDR(efd_pool_lists_on)) || key >= 64) return 0;
  w32_set_error(c, 0);  // as TlsGetValue does
  uint32_t lists = *w32_teb(c, RC32_TEB_TLSSLOTS + 4 * key);
  if (!lists) return 0;
  *list = lists + 8 * k;
  return heap + RC_OFF(efd_pools) + RC_OFF(efd_pool_size) * k;
}
static inline int pooled(uint32_t size) { return size >= 4 && size <= 0x200; }

static inline void used(uint32_t pool, uint32_t sign) {
  w32_wr32(pool + RC_OFF(efd_pool_used), rd(pool + RC_OFF(efd_pool_used)) + sign * rd(pool + RC_OFF(efd_pool_block)));
}
static uint32_t take(rc_ctx *c, uint32_t pool, uint32_t list) {
  w32_cs_enter(c, pool + RC_OFF(efd_pool_lock));
  uint32_t p = rd(list);
  if (__builtin_expect(!p, 0)) {  // eight more, from the pool's own blocks
    uint64_t esi = c->r[6];
    c->r[6] = pool;
    rc32_call(c, RC_ADDR(efd_pool_refill), &list, 1, 0, 0, 0);
    c->r[6] = esi;
    p = rd(list);
  }
  uint32_t next = rd(p), n = rd(list + 4);
  w32_wr32(list + 4, n - 1);
  w32_wr32(list, next);
  used(pool, 1);
  w32_cs_leave(pool + RC_OFF(efd_pool_lock));
  return p;
}

// --- the allocator's two methods -------------------------------------------------------------------
// thiscall (size_t *size, size_t *align, unsigned flags, ...), `ret 0x1c`. Without the flag 0x400 the block has its
// size and address in the eight bytes before what the caller gets, for a free that doesn't know them.
void RC_WFN(efd_heap_alloc)(rc_ctx *c);
void RC_FN(efd_heap_alloc)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4], at = rd(sp + 4), align = rd(rd(sp + 8)), heap = (uint32_t)c->r[1];
  uint32_t size = rd(at), bare = rd(sp + 12) & 0x400, list = 0;
  uint32_t full = bare ? size : size + (~(align - 1) & (align + 7));
  uint32_t pool = md && pooled(full) ? pool_of(c, heap, full, &list) : 0;
  if (!pool) {
    if (md == 2) checked(0, 1);
    RC_WFN(efd_heap_alloc)(c);
    return;
  }
  if (md == 2) {
    uint32_t lock = pool + RC_OFF(efd_pool_lock);
    w32_cs_enter(c, lock);
    uint32_t p = rd(list), next = p ? rd(p) : 0, n = rd(list + 4), u = rd(pool + RC_OFF(efd_pool_used)), got = p;
    if (p && !bare) got = (p + align + 7) & ~(align - 1);
    RC_WFN(efd_heap_alloc)(c);
    if (p)
      checked(1, (uint32_t)c->r[0] == got && rd(list) == next && rd(list + 4) == n - 1 && rd(at) == full &&
                     rd(pool + RC_OFF(efd_pool_used)) == u + rd(pool + RC_OFF(efd_pool_block)) &&
                     (bare || (rd(got - 8) == full && rd(got - 4) == p)));
    else checked(0, 1);
    w32_cs_leave(lock);
    return;
  }
  uint32_t p = take(c, pool, list);
  if (!bare) {
    w32_wr32(at, full);
    uint32_t raw = p;
    p = (p + align + 7) & ~(align - 1);
    w32_wr32(p - 8, full);
    w32_wr32(p - 4, raw);
  }
  w32_guest_ret(c, p, 0x1c);
}

// thiscall (void *block, int hint, size_t size), `ret 0xc`; a size of -1: the eight bytes before the block have it
void RC_WFN(efd_heap_free)(rc_ctx *c);
void RC_FN(efd_heap_free)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4], p = rd(sp + 4), size = rd(sp + 12), heap = (uint32_t)c->r[1], list = 0, pool = 0;
  if (md && p) {
    if (size == 0xffffffffu) {
      size = rd(p - 8);
      p = rd(p - 4);
    }
    if (pooled(size)) pool = pool_of(c, heap, size, &list);
  }
  if (!pool) {
    if (md == 2) checked(0, 1);
    RC_WFN(efd_heap_free)(c);
    return;
  }
  uint32_t lock = pool + RC_OFF(efd_pool_lock);
  w32_cs_enter(c, lock);
  uint32_t first = rd(list), n = rd(list + 4);
  if (n >= 32 || md == 2) {  // 32 or more: the game's own hands 32 back to the pool first
    uint32_t u = rd(pool + RC_OFF(efd_pool_used));
    if (md != 2) w32_cs_leave(lock);
    RC_WFN(efd_heap_free)(c);
    if (md != 2) return;
    if (n < 32)
      checked(1, rd(list) == p && rd(list + 4) == n + 1 && rd(p) == first &&
                     rd(pool + RC_OFF(efd_pool_used)) == u - rd(pool + RC_OFF(efd_pool_block)));
    else checked(0, 1);
    w32_cs_leave(lock);
    return;
  }
  w32_wr32(p, first);
  w32_wr32(list + 4, n + 1);
  w32_wr32(list, p);
  used(pool, 0xffffffffu);
  w32_cs_leave(lock);
  w32_guest_ret(c, (uint32_t)c->r[0], 12);
}

// --- the game's two ways to it ----------------------------------------------------------------------
// efd_malloc: eax = the size, cdecl (int flags); efd_alloc: cdecl (size_t size, int flags), with 0x400 set. Each asks
// the allocator there is (the first call makes it) for a block aligned to 16.
static inline uint32_t heap_now(void) {
  if (!rd8(RC_ADDR(efd_heap_set))) return 0;
  uint32_t heap = rd(rd(RC_ADDR(efd_heap)));
  return rd(rd(heap) + 4) == RC_ADDR(efd_heap_alloc) ? heap : 0;
}
static uint32_t alloc_bare(rc_ctx *c, uint32_t size) {
  uint32_t heap, pool, list;
  if (mode() != 1 || !pooled(size) || !(heap = heap_now()) || !(pool = pool_of(c, heap, size, &list))) return 0;
  return take(c, pool, list);
}
void RC_WFN(efd_malloc)(rc_ctx *c);
void RC_FN(efd_malloc)(rc_ctx *c) {
  uint32_t p = rd((uint32_t)c->r[4] + 4) & 0x400 ? alloc_bare(c, (uint32_t)c->r[0]) : 0;
  if (p) w32_guest_ret(c, p, 0);
  else RC_WFN(efd_malloc)(c);
}
void RC_WFN(efd_alloc)(rc_ctx *c);
void RC_FN(efd_alloc)(rc_ctx *c) {
  uint32_t p = alloc_bare(c, rd((uint32_t)c->r[4] + 4));
  if (p) w32_guest_ret(c, p, 0);
  else RC_WFN(efd_alloc)(c);
}

// --- the small string -------------------------------------------------------------------------------
// Where the text fits the room there is, it is put there; to make more room is string_append's, and for a new text the
// game's own (string_assign).
static inline void str_set(uint32_t s, uint32_t at, const char *t, uint32_t n) {
  memmove(RC32_H(at), t, n);
  *(char *)RC32_H(at + n) = 0;
  w32_wr32(s + 0x10, at + n);
}
static void str_grown(rc_ctx *c, uint32_t s, const char *t, uint32_t n, uint32_t fn) {
  uint64_t esp = c->r[4], esi = c->r[6];
  uint32_t big = n > 0x2000 ? w32_galloc_part(n, 0) : 0, g = big ? big : ((uint32_t)esp - n - 16) & ~15u;
  if (n > 0x2000 && !big) rc_fail("lp: no memory for a text of the game's", n);
  memcpy(RC32_H(g), t, n);
  if (!big) c->r[4] = g;  // (below it is in use)
  c->r[0] = c->r[6] = s;
  rc32_call(c, fn, (uint32_t[]){g, g + n}, 2, 0, 0, 0);
  c->r[4] = esp;
  c->r[6] = esi;
  if (big) w32_gfree(big, n);
}
void efd_str_assign(rc_ctx *c, uint32_t s, const char *t, uint32_t n) {
  if (n < efd_str_room(s)) str_set(s, efd_str_begin(s), t, n);
  else str_grown(c, s, t, n, RC_ADDR(string_assign));
}
void efd_str_append(rc_ctx *c, uint32_t s, const char *t, uint32_t n) {
  if (efd_str_len(s) + n < efd_str_room(s)) str_set(s, efd_str_end(s), t, n);
  else str_grown(c, s, t, n, RC_ADDR(string_append));
}

// string_assign: eax = the string (and the result), stdcall (const char *begin, const char *end)
void RC_WFN(string_assign)(rc_ctx *c);
void RC_FN(string_assign)(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4], s = (uint32_t)c->r[0], b = rd(sp + 4), n = rd(sp + 8) - b;
  if (mode() != 1 || n >= efd_str_room(s)) {
    RC_WFN(string_assign)(c);
    return;
  }
  w32_fence_write();
  str_set(s, efd_str_begin(s), RC32_H(b), n);
  w32_guest_ret(c, s, 8);
}
// string_make: eax = a new string, its two ends its own, stdcall (const char *begin, const char *end); eax: the text's
// end
void RC_WFN(string_make)(rc_ctx *c);
void RC_FN(string_make)(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4], s = (uint32_t)c->r[0], b = rd(sp + 4), n = rd(sp + 8) - b, at = s;
  if (mode() != 1 || (n < 16 ? !efd_str_own(s) : !(at = alloc_bare(c, n + 1)))) {
    RC_WFN(string_make)(c);
    return;
  }
  w32_fence_write();
  if (n >= 16) {
    w32_wr32(s, at);
    w32_wr32(s + 0x14, at + n + 1);
  }
  str_set(s, at, RC32_H(b), n);
  w32_guest_ret(c, at + n, 8);
}
// The string's end (this): its block goes back, unless the text is in the string. The game sets a mark around that, and
// leaves it out once the allocator is gone.
static int free_bare(rc_ctx *c, uint32_t p, uint32_t size) {
  uint32_t heap, pool, list;
  if (mode() != 1 || !pooled(size) || !(heap = heap_now()) || !(pool = pool_of(c, heap, size, &list))) return 0;
  const uint32_t lock = pool + RC_OFF(efd_pool_lock);
  w32_cs_enter(c, lock);
  const uint32_t n = rd(list + 4);
  if (n < 32) {  // (else the game's own hands 32 back to the pool first)
    w32_wr32(p, rd(list));
    w32_wr32(list + 4, n + 1);
    w32_wr32(list, p);
    used(pool, 0xffffffffu);
  }
  w32_cs_leave(lock);
  return n < 32;
}
// The mode of the string's end and of adding to it: on the Mac, iPhone and iPad they are off until somebody has run them
// there, unless LP_NATIVE_ALLOC asks for them
static inline int later_mode(void) {
#ifndef __linux__
  static int asked = -1;
  if (asked < 0) {
    const char *e = getenv("LP_NATIVE_ALLOC");
    asked = e && *e;
  }
  if (!asked) return 0;
#endif
  return mode();
}
static inline void mark_free(uint8_t on) { *(volatile uint8_t *)RC32_H(RC_ADDR(efd_free_flag)) = on; }
void RC_WFN(efd_str_destroy)(rc_ctx *c);
void RC_FN(efd_str_destroy)(rc_ctx *c) {
  const uint32_t s = (uint32_t)c->r[1], end = rd(s + 0x14), p = rd(s);
  const int md = later_mode();
  if (md == 1 && (end == s + 0x10 || !p)) {
    c->r[2] = s + 0x10;
    w32_guest_ret(c, end, 0);
    return;
  }
  if (md == 1 && !rd8(RC_ADDR(efd_no_free))) {
    mark_free(1);
    const int freed = free_bare(c, p, end - p);
    if (freed) {
      mark_free(0);
      w32_guest_ret(c, 0, 0);
      return;
    }
  }
  RC_WFN(efd_str_destroy)(c);
}
// string_append: esi = the string (and the result), stdcall (const char *begin, const char *end). For more room: what
// it has, twice that or the text, and one
void RC_WFN(string_append)(rc_ctx *c);
void RC_FN(string_append)(rc_ctx *c) {
  const int md = later_mode();
  const uint32_t sp = (uint32_t)c->r[4], s = (uint32_t)c->r[6], b = rd(sp + 4), n = rd(sp + 8) - b;
  const uint32_t from = efd_str_begin(s), len = efd_str_len(s);
  if (md == 2 && n < 0x10000 && len < 0x10000) {
    char *text = malloc(len + n + 1);
    if (text) memcpy(text, RC32_H(from), len), memcpy(text + len, RC32_H(b), n), text[len + n] = 0;
    RC_WFN(string_append)(c);
    if (text)
      checked(1, (uint32_t)c->r[0] == s && efd_str_len(s) == len + n &&
                     !memcmp(text, RC32_H(efd_str_begin(s)), len + n + (n != 0)));
    free(text);
    return;
  }
  // (a text that reaches into the room behind the string's own: whatever the game makes of it)
  if (md != 1 || n > 0xffffff || len > 0xffffff || (b < from + efd_str_room(s) && from + len < b + n)) {
    RC_WFN(string_append)(c);
    return;
  }
  if (n && len + n < efd_str_room(s)) {
    w32_fence_write();
    str_set(s, from + len, RC32_H(b), n);
  } else if (n) {
    const uint32_t room = len + (len > n ? len : n) + 1, at = alloc_bare(c, room);
    if (!at) {
      RC_WFN(string_append)(c);
      return;
    }
    w32_fence_write();
    memcpy(RC32_H(at), RC32_H(from), len);
    memcpy(RC32_H(at + len), RC32_H(b), n);
    *(char *)RC32_H(at + len + n) = 0;
    rc32_call(c, RC_ADDR(efd_str_destroy), 0, 0, s, 0, 0);
    w32_wr32(s, at);
    w32_wr32(s + 0x10, at + len + n);
    w32_wr32(s + 0x14, at + room);
  }
  w32_guest_ret(c, s, 8);
}
