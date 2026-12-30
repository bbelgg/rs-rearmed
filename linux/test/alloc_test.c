// The Mac game's allocator and small string as the Linux build runs them natively (overrides/src/alloc_glue.c), against
// the game's own functions: busy_test.h says how.
//
//   alloc_test IMAGE [--write FILE | --against FILE]
//
// - A heap made up here, with a thread's lists that have blocks in them: made and freed blocks of every size, bare and
//   with their size before them, by the allocator's two methods and by the game's four ways to them. What is in the
//   lists, what each pool counts, and what is told before a block are to be the same.
// - Strings added to and let go on that heap: the text and the room are to be the same.
// - On x86-64 the game's own heap too: the lists run empty and full there, as the pools make blocks and take them back,
//   and four threads give each other blocks, made and freed by the game's own functions and the native ones in turn.
//   Each block has a mark over the whole of it, looked at before it is freed.
#include <pthread.h>

#include "busy_test.h"
#include "rc_ov.h"

void RC_FN(efd_heap_alloc)(rc_ctx *);
void RC_FN(efd_heap_free)(rc_ctx *);
void RC_FN(efd_malloc)(rc_ctx *);
void RC_FN(efd_alloc)(rc_ctx *);
void RC_FN(efd_free)(rc_ctx *);
void RC_FN(efd_delete)(rc_ctx *);
void RC_FN(efd_str_destroy)(rc_ctx *);
void RC_FN(string_append)(rc_ctx *);

#define POOLS 47
#define HEAP 0x1c08
#define A(p) ((uint64_t)(uintptr_t)(p))
#define AT(T, a) (*(T *)(uintptr_t)(a))
typedef struct { uint64_t first, n; } list;
typedef struct {  // one side's allocator: its place as the game has it, the heap, the lists
  void *heap;
  uint8_t of_ours;
  list *lists;
} side;
static pthread_key_t key;
static void use(const side *s) {
  AT(const void *, RC_GA(efd_heap)) = s;
  pthread_setspecific(key, s->lists);
}
static uint64_t pool_of(const side *s, int k) {
  return A(s->heap) + RC_OFF(efd_pools) + (uint64_t)k * RC_OFF(efd_pool_size);
}
static int number_of(uint64_t size) { return (int)(size < 16 ? size - 1 : ((size - 1) >> 4) + 15); }

// A call of the game's function, or of the native one
static uint64_t ask(int native, uint64_t addr, rc_fn fn, const uint64_t *a, int n) {
  uint64_t out[4] = {0};
  if (native) busy_native(fn, a, n, NULL, 0, out);
  else busy_game(addr, a, n, NULL, 0, out);
  return out[0];
}
#define ASK(native, name, ...)                                                                \
  ask(native, RC_ADDR(name), RC_FN(name), (const uint64_t[]){__VA_ARGS__},                    \
      (int)(sizeof((const uint64_t[]){__VA_ARGS__}) / 8))

// --- a heap made up here --------------------------------------------------------------------------------------------
#define LEAST 6
static void heap_made(side *s) {
  s->heap = calloc(1, HEAP), s->lists = calloc(POOLS, sizeof(list));
  AT(uint64_t, s->heap) = RC_GA(efd_heap_vtable);
  for (int k = 0; k < POOLS; k++) {
    const uint64_t size = k < 16 ? (uint64_t)k + 1 : ((uint64_t)k - 14) * 16;
    AT(uint64_t, pool_of(s, k) + RC_OFF(efd_pool_block)) = size;
    if (size < 8) continue;
    for (int i = 0; i < 20; i++) {
      uint64_t *b = aligned_alloc(64, (size + 63) & ~63ull);
      b[0] = s->lists[k].first, s->lists[k].first = A(b), s->lists[k].n++;
    }
  }
}
typedef struct {
  uint64_t at, size, full;  // full: 0 for a bare block
  int k;
} block;
#define BLOCKS 256
// (off: how far a block is from what the pool gave)
typedef struct { uint64_t n[POOLS], used[POOLS], told, off, size; } shown;
static void show(const side *s, shown *w) {
  for (int k = 0; k < POOLS; k++)
    w->n[k] = s->lists[k].n, w->used[k] = AT(uint64_t, pool_of(s, k) + RC_OFF(efd_pool_used));
}
static void marked(const block *b, int id) { memset((void *)(uintptr_t)b->at, id, b->size); }
static int unmarked(const block *b, int id) {
  for (uint64_t i = 0; i < b->size; i++)
    if (AT(uint8_t, b->at + i) != (uint8_t)id) return 0;
  return 1;
}

// One step on one side: a block made, in one of three ways, or one freed, in one of three. What a caller could see
// goes to W.
typedef struct { int free, how, slot; uint64_t size, align, flags; } step;
static void step_on(const side *s, int native, const step *t, block *b, shown *w) {
  memset(w, 0, sizeof *w);
  use(s);
  if (!t->free) {
    uint64_t size = t->size, align = t->align, p;
    if (t->how == 0) p = ASK(native, efd_heap_alloc, A(s->heap), A(&size), A(&align), t->flags, 1, 0, 0xffffffff, 0);
    else if (t->how == 1) p = ASK(native, efd_malloc, t->size, t->flags);
    else p = ASK(native, efd_alloc, t->size, 0);
    const int bare = t->how == 2 || (t->flags & 0x400);
    *b = (block){p, t->size ? t->size : 1, bare ? 0 : AT(uint64_t, p - 16), 0};
    w->size = size;
    if (!bare) w->told = b->full, w->off = p - AT(uint64_t, p - 8);
  } else {
    w->size = (uint64_t)unmarked(b, t->slot);
    const uint64_t size = b->full ? ~0ull : b->size;
    if (t->how == 0) ASK(native, efd_heap_free, A(s->heap), b->at, 9, size);
    else if (t->how == 1) ASK(native, efd_free, b->at, size);
    else ASK(native, efd_delete, b->at, size);
    b->at = 0;
  }
  if (!t->free) marked(b, t->slot);
  show(s, w);
}

static void made_up(int cases) {
  static side a, b;
  static block of_a[BLOCKS], of_b[BLOCKS];
  heap_made(&a), heap_made(&b);
  uint64_t have[POOLS];
  for (int k = 0; k < POOLS; k++) have[k] = a.lists[k].n;
  static struct { int in, k; } held[BLOCKS];
  for (int i = 0; i < cases; i++) {
    step t = {.slot = (int)busy_rnd(BLOCKS)};
    t.free = held[t.slot].in, t.how = (int)busy_rnd(3);
    if (!t.free) {
      t.size = busy_rnd(8) ? 8 + busy_rnd(busy_rnd(3) ? 120 : 505) : 0;
      t.align = 16ull << (t.how ? 0 : busy_rnd(3)), t.flags = busy_rnd(3) ? 0x400 : 0;
      // (with its size before it, a block is larger by 15 and the alignment, down to a multiple of that)
      const uint64_t adds = t.how == 2 || t.flags ? 0 : (t.align + 15) & -t.align;
      const uint64_t full = (t.size || !t.how ? t.size : 1) + adds;
      if (full < 8 || full > 512) continue;
      const int k = number_of(full);
      if (have[k] <= LEAST) continue;
      held[t.slot].in = 1, held[t.slot].k = k, have[k]--;
    } else {
      const int k = held[t.slot].k;
      if (have[k] >= 31) continue;
      held[t.slot].in = 0, have[k]++;
    }
    shown y, z;
#if defined(__x86_64__)
    step_on(&a, 0, &t, &of_a[t.slot], &y);
#endif
    busy_answer(&y, sizeof y);
    step_on(&b, 1, &t, &of_b[t.slot], &z);
    BUSY_CHECK(!memcmp(&y, &z, sizeof y), "case %d: a block %s, way %d, of %llu bytes, flags %llx", i,
               t.free ? "freed" : "made", t.how, (unsigned long long)t.size, (unsigned long long)t.flags);
  }
}

// --- strings --------------------------------------------------------------------------------------------------------
typedef struct { uint64_t w[4]; } str;
static const char *text_of(const str *s) {
  return s->w[3] == A(&s->w[2]) ? (const char *)s : (const char *)(uintptr_t)s->w[0];
}
static void strings(int cases) {
  static side a, b;
  heap_made(&a), heap_made(&b);
  static char some[2048];
  for (int i = 0; i < (int)sizeof some; i++) some[i] = (char)busy_rnd(256);
  for (int i = 0; i < cases; i++) {
    str s = {{0}}, t = {{0}};
    s.w[2] = A(&s), s.w[3] = A(&s.w[2]), t.w[2] = A(&t), t.w[3] = A(&t.w[2]);
    uint64_t len = 0;
    for (int j = (int)busy_rnd(7); j >= 0; j--) {
      const uint64_t n = busy_rnd(busy_rnd(2) ? 12 : 70), from = A(some) + busy_rnd(1500);
      if ((len + (len > n ? len : n) + 1) > 512) break;
      len += n;
      struct { uint64_t rest, len, room, own, n[POOLS]; char t[512]; } y, z;
      memset(&y, 0, sizeof y), memset(&z, 0, sizeof z);
#if defined(__x86_64__)
      use(&a);
      y.rest = ASK(0, string_append, A(&s), from, from + n) == A(&s);
      y.own = s.w[3] == A(&s.w[2]), y.room = y.own ? 16 : s.w[3] - s.w[0], y.len = s.w[2] - A(text_of(&s));
      memcpy(y.t, text_of(&s), len + 1);
      for (int k = 0; k < POOLS; k++) y.n[k] = a.lists[k].n;
#endif
      busy_answer(&y, sizeof y);
      use(&b);
      z.rest = ASK(1, string_append, A(&t), from, from + n) == A(&t);
      z.own = t.w[3] == A(&t.w[2]), z.room = z.own ? 16 : t.w[3] - t.w[0], z.len = t.w[2] - A(text_of(&t));
      memcpy(z.t, text_of(&t), len + 1);
      for (int k = 0; k < POOLS; k++) z.n[k] = b.lists[k].n;
      BUSY_CHECK(!memcmp(&y, &z, sizeof y), "string %d: %llu bytes added, to %llu", i, (unsigned long long)n,
                 (unsigned long long)len);
    }
    uint64_t y[POOLS] = {0};
#if defined(__x86_64__)
    use(&a);
    ASK(0, efd_str_destroy, A(&s));
    for (int k = 0; k < POOLS; k++) y[k] = a.lists[k].n;
#endif
    busy_answer(y, sizeof y);
    use(&b);
    ASK(1, efd_str_destroy, A(&t));
    int same = 1;
    for (int k = 0; k < POOLS; k++) same &= y[k] == b.lists[k].n;
    BUSY_CHECK(same, "string %d let go", i);
  }
}

// --- the game's own heap --------------------------------------------------------------------------------------------
#if defined(__x86_64__)
#define SLOT(heap, n) (AT(uint64_t, AT(uint64_t, heap) + 8 * (uint64_t)(n)))
static void lists_for_thread(uint64_t heap, int make) {
  rc_call_guest_ex(SLOT(heap, make ? 10 : 11), &heap, 1, NULL, 0, (uint64_t[4]){0});
}
static void whole(int cases) {  // one thread, the lists empty and full again
  static side a, b;
  static block of_a[4096], of_b[4096];
  uint64_t out[4];
  side *both[2] = {&a, &b};
  for (int i = 0; i < 2; i++) {
    rc_call_guest_ex(RC_GA(efd_heap_make), NULL, 0, NULL, 0, out);
    both[i]->heap = (void *)(uintptr_t)out[0];
    lists_for_thread(out[0], 1);
    both[i]->lists = pthread_getspecific(key);
  }
  int more = 1;
  for (int i = 0; i < cases; i++) {
    if (!busy_rnd(3000)) more = !more;  // for a while more is made than freed, then the other way round
    step t = {.slot = (int)busy_rnd(4096), .how = (int)busy_rnd(3)};
    t.free = of_a[t.slot].at != 0;
    if (t.free == more && busy_rnd(3)) continue;
    t.size = busy_rnd(9) ? busy_rnd(busy_rnd(3) ? 90 : 700) : busy_rnd(5000), t.align = 16;
    t.flags = busy_rnd(3) ? 0x400 : 0;
    if (!t.how && !t.size) t.size = 1;
    shown y, z;
    step_on(&a, 0, &t, &of_a[t.slot], &y), step_on(&b, 1, &t, &of_b[t.slot], &z);
    BUSY_CHECK(!memcmp(&y, &z, sizeof y), "the game's heap, case %d: a block %s, way %d, of %llu bytes", i,
               t.free ? "freed" : "made", t.how, (unsigned long long)t.size);
  }
}

static side shared;
static block swap_[512];
static pthread_mutex_t swap_lock = PTHREAD_MUTEX_INITIALIZER;
static int broken;
static void *worker(void *arg) {
  uint64_t seed = 77777 + 1000003 * (uint64_t)(uintptr_t)arg;
  lists_for_thread(A(shared.heap), 1);
  for (int i = 0; i < 400000; i++) {
    seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
    const int native = (seed >> 40) & 1, slot = (int)((seed >> 20) % 512);
    const uint64_t size = 1 + (seed >> 8) % ((seed & 3) ? 100 : 600);
    block mine = {(native ? ASK(1, efd_alloc, size, 0) : ASK(0, efd_alloc, size, 0)), size, 0, 0}, was;
    marked(&mine, (int)(size * 7));
    pthread_mutex_lock(&swap_lock);
    was = swap_[slot], swap_[slot] = mine;
    pthread_mutex_unlock(&swap_lock);
    if (!was.at) continue;
    if (!unmarked(&was, (int)(was.size * 7))) __atomic_fetch_add(&broken, 1, __ATOMIC_RELAXED);
    if ((seed >> 41) & 1) ASK(1, efd_free, was.at, was.size);
    else ASK(0, efd_free, was.at, was.size);
  }
  lists_for_thread(A(shared.heap), 0);
  return NULL;
}
static void threads(void) {
  uint64_t out[4];
  rc_call_guest_ex(RC_GA(efd_heap_make), NULL, 0, NULL, 0, out);
  shared.heap = (void *)(uintptr_t)out[0];
  lists_for_thread(out[0], 1);
  shared.lists = pthread_getspecific(key);
  AT(const void *, RC_GA(efd_heap)) = &shared;
  pthread_t t[4];
  const int checks = busy_checks;  // (four threads count them at once)
  for (uintptr_t i = 0; i < 4; i++) pthread_create(&t[i], NULL, worker, (void *)i);
  for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
  for (int i = 0; i < 512; i++)
    if (swap_[i].at) ASK(i & 1, efd_free, swap_[i].at, swap_[i].size);
  busy_checks = checks;
  int left = 0;
  for (int k = 0; k < POOLS; k++) left += AT(uint64_t, pool_of(&shared, k) + RC_OFF(efd_pool_used)) != 0;
  BUSY_CHECK(!broken, "four threads: %d blocks were not as they had been left", broken);
  BUSY_CHECK(!left, "four threads: %d pools count blocks that were freed", left);
}
#endif

static void run(void) {
#if defined(__x86_64__)  // the game's initializers have made its allocator
  key = (pthread_key_t)AT(uint64_t, RC_GA(efd_pool_tls_index));
#else
  pthread_key_create(&key, NULL);
  AT(uint64_t, RC_GA(efd_pool_tls_index)) = key;
#endif
  const void *heap = AT(const void *, RC_GA(efd_heap)), *lists = pthread_getspecific(key);
  const uint8_t set = AT(uint8_t, RC_GA(efd_heap_set)), on = AT(uint8_t, RC_GA(efd_pool_lists_on));
  AT(uint8_t, RC_GA(efd_heap_set)) = AT(uint8_t, RC_GA(efd_pool_lists_on)) = 1;
  made_up(200000);
  strings(30000);
#if defined(__x86_64__)
  whole(600000);
  threads();
#endif
  AT(const void *, RC_GA(efd_heap)) = heap, pthread_setspecific(key, lists);
  AT(uint8_t, RC_GA(efd_heap_set)) = set, AT(uint8_t, RC_GA(efd_pool_lists_on)) = on;
}
int main(int argc, char **argv, char **envp) { return busy_main("the allocator", run, argc, argv, envp); }
