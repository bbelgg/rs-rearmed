// The game's small string natively (win-x86/shims/win32_efd.c: string_append, efd_str_destroy) held to the game's own
// code, translated, in one process: a string that is added to until it ends, step by step beside a copy of the text kept
// here, each step either way. engine_compare.h has how it is started.
//
// The two ways take turns on strings of their own, as the allocator is the same for both: what a string holds, how much
// room it has, whether its text is its own or a block's, and what comes back have to be the same, and at the end as many
// blocks have to be in use as at the start: a block that isn't given back, or twice, shows there, and in another
// string's text, all of which are looked at again. The blocks come from this thread's lists, which the game makes as a
// thread begins (0x130a290) and this makes as it does: without them every block is the game's own way, and nothing of
// the native one is compared. Each list has to hold as many as it says. What is added is anything: nothing, a few
// letters, more than a pool has a block for, or a part of the string itself.
#include "engine_compare.h"

void RC_FN(string_append)(rc_ctx *c);
void RC_WFN(string_append)(rc_ctx *c);
void RC_FN(efd_str_destroy)(rc_ctx *c);
void RC_WFN(efd_str_destroy)(rc_ctx *c);
static const rc_fn append[2] = {RC_WFN(string_append), RC_FN(string_append)};
static const rc_fn destroy[2] = {RC_WFN(efd_str_destroy), RC_FN(efd_str_destroy)};

#define STRINGS 64
#define MOST 6000u
#define GAP 0x40u
static uint32_t strings[2], text;
static char kept[STRINGS][MOST + 1];
static uint32_t lengths[STRINGS];
static uint64_t grown, ended, itself;

static uint32_t begin(uint32_t s) { return rd(s + 0x14) == s + 0x10 ? s : rd(s); }
static void an_empty_one(uint32_t s) { wr(s, 0), wr(s + 0x10, s), wr(s + 0x14, s + 0x10); }
static void as_kept(int k, uint64_t no) {
  const uint32_t a = strings[0] + GAP * (uint32_t)k, b = strings[1] + GAP * (uint32_t)k;
  for (int s = 0; s < 2; s++) {
    const uint32_t g = s ? b : a;
    if (rd(g + 0x10) - begin(g) != lengths[k] || memcmp(RC32_H(begin(g)), kept[k], lengths[k] + 1))
      differ(s ? "a text, native" : "a text, the game's own", no);
  }
  if ((begin(a) == a) != (begin(b) == b) || (begin(a) != a && rd(a + 0x14) - rd(a) != rd(b + 0x14) - rd(b)))
    differ("a string's room", no);
}
static void add(int k, uint64_t no) {
  const uint32_t most = MOST - lengths[k], len = lengths[k];
  uint32_t n = below(8) ? below(24) : below(3) ? below(200) : below(1500), from = 0;
  if (n > most) n = most;
  const int own = len && !below(12);
  char add_it[1500];
  if (own) from = below(len), n = 1 + below(len - from < 1500 ? len - from : 1500), n = n > most ? most : n, itself++;
  else for (uint32_t j = 0; j < n; j++) *(char *)RC32_H(text + j) = (char)(below(9) ? 'a' + below(26) : rnd());
  memcpy(add_it, own ? kept[k] + from : RC32_H(text), n);
  const int in_it = begin(strings[0] + GAP * (uint32_t)k) == strings[0] + GAP * (uint32_t)k;
  for (int s = 0; s < 2; s++) {
    const uint32_t g = strings[s] + GAP * (uint32_t)k, b = own ? begin(g) + from : text;
    const uint32_t in[8] = {rnd(), rnd(), rnd(), rnd(), 0, rnd(), g, rnd()};
    if (run(append[s], in, (uint32_t[]){b, b + n}, 2, 2, KEPT, "the registers", no) != g)
      differ("the answer", no);
  }
  memcpy(kept[k] + len, add_it, n), kept[k][len + n] = 0, lengths[k] = len + n;
  grown += in_it && begin(strings[0] + GAP * (uint32_t)k) != strings[0] + GAP * (uint32_t)k;
  as_kept(k, no), checks++;
}
static void end(int k, uint64_t no) {
  for (int s = 0; s < 2; s++) {
    const uint32_t g = strings[s] + GAP * (uint32_t)k;
    if (!below(20) && begin(g) == g) wr(g, 0);
    uint32_t in[8] = {rnd(), g, rnd(), rnd(), 0, rnd(), rnd(), rnd()}, was[6];
    memcpy(was, RC32_H(g), 24);
    run(destroy[s], in, 0, 0, 0, KEPT, "the registers", no);
    if (memcmp(was, RC32_H(g), 24)) differ("a string that has ended", no);
    if (*(uint8_t *)RC32_H(RC_ADDR(efd_free_flag))) differ("the mark around a free", no);
    an_empty_one(g);
  }
  kept[k][0] = 0, lengths[k] = 0, ended++, checks++;
}
// How much of the pools' blocks is in use, all sizes together (the blocks beyond a pool's sizes are the heap's)
static uint32_t in_use(void) {
  const uint32_t heap = rd(rd(RC_ADDR(efd_heap)));
  uint32_t all = 0;
  for (uint32_t k = 0; k < 47; k++) all += rd(heap + RC_OFF(efd_pools) + RC_OFF(efd_pool_size) * k + RC_OFF(efd_pool_used));
  return all;
}
#define LISTS 47u
static uint32_t lists;
static void lists_of_this_thread(void) {
  lists = rc32_alloc(8 * LISTS);
  if (!lists) fprintf(stderr, "no memory\n"), exit(2);
  memset(RC32_H(lists), 0, 8 * LISTS);
  *w32_teb(C, RC32_TEB_TLSSLOTS + 4 * rd(RC_ADDR(efd_pool_tls_index))) = lists;
  *(uint8_t *)RC32_H(RC_ADDR(efd_pool_lists_on)) = 1;
}
static uint64_t in_lists;
static void lists_whole(uint64_t no) {  // each as long as it says
  for (uint32_t k = 0; k < LISTS; k++) {
    uint32_t n = 0;
    for (uint32_t b = rd(lists + 8 * k); b && n < 100; b = rd(b)) n++;
    if (n != rd(lists + 8 * k + 4)) differ("a list of free blocks", no);
    in_lists += n;
  }
}
static double one_time(int native, uint32_t n) {  // a string of two parts, each n letters, and its end
  const uint32_t g = strings[0];
  double best = 1e9;
  for (int pass = 0; pass < 20; pass++) {
    const double from = now();
    for (int k = 0; k < 2000; k++) {
      an_empty_one(g);
      for (int j = 0; j < 2; j++)
        run(append[native], (uint32_t[8]){[ESI] = g}, (uint32_t[]){text, text + n}, 2, 2, 0, "timed", 0);
      run(destroy[native], (uint32_t[8]){[ECX] = g}, 0, 0, 0, 0, "timed", 0);
    }
    best = fmin(best, (now() - from) / 2000);
  }
  return best * 1e9;
}

void compare_all(int rounds) {
  for (int s = 0; s < 2; s++) strings[s] = rc32_alloc(STRINGS * GAP);
  text = rc32_alloc(4096);
  if (!strings[0] || !strings[1] || !text) fprintf(stderr, "no memory\n"), exit(2);
  for (int s = 0; s < 2; s++) for (uint32_t k = 0; k < STRINGS; k++) an_empty_one(strings[s] + GAP * k);
  rc32_call(C, RC_ADDR(efd_alloc), (uint32_t[]){16, 0x400}, 2, 0, 0, 0);  // (the first call makes the allocator)
  lists_of_this_thread();
  const uint32_t before = in_use();
  for (int k = 0; k < 100 * rounds; k++) {
    const int which = (int)below(STRINGS);
    if (lengths[which] >= MOST || !below(9)) end(which, (uint64_t)k);
    else add(which, (uint64_t)k);
    lists_whole((uint64_t)k);
    if (!(k & 1023)) for (int j = 0; j < STRINGS; j++) as_kept(j, (uint64_t)k);
  }
  for (int k = 0; k < STRINGS; k++) end(k, 0);
  if (in_use() != before) differ("the blocks in use", in_use() - before);
  if (!in_lists) differ("no block came from this thread's lists", 0);
  printf("%llu strings into a block, %llu ended, %llu added to by themselves\n", (unsigned long long)grown,
         (unsigned long long)ended, (unsigned long long)itself);
  printf("two parts and the end: in the string: the game's own %.0f ns, native %.0f; in a block: %.0f, %.0f\n",
         one_time(0, 6), one_time(1, 6), one_time(0, 30), one_time(1, 30));
}
