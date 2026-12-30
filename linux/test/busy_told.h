// What the tests of methods made up in one stretch of memory share (things_test.c, nodes_test.c, passes_test.c), beyond
// busy_test.h: the memory, what the test's own methods write down of who called them, and a case both ways. All that
// was told and the whole of the memory are to come out the same.
#ifndef RS_BUSY_TOLD_H
#define RS_BUSY_TOLD_H

#include <fcntl.h>
#include <unistd.h>

#include "busy_at.h"
#include "busy_test.h"

#define COUNT(a) (sizeof(a) / sizeof *(a))
#define X86 (busy_file == NULL || !busy_reading)

enum { ROOM = 0x18000 };
static uint8_t memory_[ROOM] __attribute__((aligned(256))), before[ROOM], after[ROOM];
#define M G(memory_)
static inline uint32_t below(uint32_t n) { return (uint32_t)busy_rnd(n); }
static inline uint32_t rnd(void) { return (uint32_t)(busy_rnd(0) >> 13); }

// What was called: numbers, and places of the memory above as how far in they are
static uint64_t told[1 << 14], kept[1 << 14];
static uint32_t tolds, kepts;
static void tell(uint64_t x) {
  if (tolds < COUNT(told)) told[tolds++] = x - M < ROOM ? 0xadd0000000000000ull + (x - M) : x;
}

// A case. alone: x86-64's. whole: all of the memory is to be the same
static uint64_t out[4], out_native[4];
static int answers_wide;  // (an answer of 64 bits, not of 32; -1: none, and what is in rax is anything)
static void tell_answer(uint64_t rax) {
  if (answers_wide >= 0) tell(answers_wide ? rax : (uint32_t)rax);
}
static void missed(const char *what, int no) {
  uint32_t k = 0;
  while (k < tolds && k < kepts && told[k] == kept[k]) k++;
  const int same = tolds == kepts && k == tolds;
  BUSY_CHECK(same, "%s, case %d: of %u things told and %u the %uth is %llx, not %llx", what, no, tolds, kepts, k,
             (unsigned long long)(k < tolds ? told[k] : 0), (unsigned long long)(k < kepts ? kept[k] : 0));
}
static void (*at_first)(void), (*at_last)(void);  // done before each of the two, and after it (what else is to be told)
static void both(const char *what, int no, int alone, uint64_t address, rc_fn native, const uint64_t *a, int n,
                 int whole) {
  if (!X86 && alone) return;
  memcpy(before, memory_, ROOM);
  tolds = 0;
  if (at_first) at_first();
  if (busy_game(address, a, n, NULL, 0, out)) {
    if (at_last) at_last();
    memcpy(after, memory_, ROOM), memcpy(memory_, before, ROOM);
    tell_answer(out[0]), memcpy(kept, told, sizeof kept), kepts = tolds;
  }
  tolds = 0;
  if (at_first) at_first();
  busy_native(native, a, n, NULL, 0, out_native);
  if (at_last) at_last();
  tell_answer(out_native[0]);
  if (X86 && whole) {
    size_t at = 0;
    const float *x = (const float *)after, *y = (const float *)memory_;
    while (at < ROOM / 4 && same_bits_or_nan(x + at, y + at, 1)) at++;
    BUSY_CHECK(at == ROOM / 4, "%s, case %d: at 0x%zx %08x, not %08x", what, no, 4 * at,
               at < ROOM / 4 ? rc_u32f(y[at]) : 0, at < ROOM / 4 ? rc_u32f(x[at]) : 0);
  }
  if (!alone) busy_answer(&kepts, 4), busy_answer(kept, 8 * (kepts < COUNT(kept) ? kepts : COUNT(kept)));
  missed(what, no);
}
#define BOTH(what, name, alone, whole, ...) \
  both(what, no, alone, RC_ADDR(name), RC_FN(name), ((const uint64_t[]){__VA_ARGS__}), \
       (int)COUNT(((const uint64_t[]){__VA_ARGS__})), whole)

// The game writes a line for some of what is odd: to nobody
static inline void quiet(int is) {
  static int was = -1;
  fflush(stdout);
  if (is) {
    const int none = open("/dev/null", O_WRONLY);
    was = dup(1), dup2(none, 1), close(none);
  } else if (was >= 0) {
    dup2(was, 1), close(was), was = -1;
  }
}

// A function of the test's own in the place of one of the game's, which the game's code and the native one then call:
// on x86-64 a jump over its first instructions, on arm64 an entry of the table of translated functions.
//   GIVEN(name, a, b, d, e) { return ...; }     // of up to four whole numbers
//   static const busy_given of[] = {IN_PLACE(name), ...};  given(of, COUNT(of));
typedef struct { uint64_t at; uint64_t (*fn)(uint64_t, uint64_t, uint64_t, uint64_t); rc_fn translated; } busy_given;
#define IN_PLACE(name) {RC_ADDR(name), s_##name, c_##name}
#define GIVEN(name, a, b, d, e)                                                  \
  static uint64_t s_##name(uint64_t a, uint64_t b, uint64_t d, uint64_t e);      \
  static __attribute__((unused)) void c_##name(rc_ctx *c) {                      \
    c->r[0] = s_##name(c->r[7], c->r[6], c->r[2], c->r[1]), c->r[4] += 8;        \
  }                                                                              \
  static uint64_t s_##name(uint64_t a, uint64_t b, uint64_t d, uint64_t e)
#if defined(__x86_64__)
#include <sys/mman.h>
static inline void given(const busy_given *of, int n) {
  for (int i = 0; i < n; i++) {
    const uint64_t at = RC_A(of[i].at);
    uint8_t code[14] = {0xff, 0x25, 0, 0, 0, 0};
    memcpy(code + 6, &of[i].fn, 8);
    if (mprotect(P(at & ~4095ull), 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) perror("mprotect"), exit(2);
    memcpy(P(at), code, sizeof code);
  }
}
#else
static inline void given(const busy_given *of, int n) {
  static uint32_t place[(0x101400000 - 0x100000000) / 16];
  uint64_t first = ~0ull;
  for (int i = 0; i < n; i++) if (G(of[i].translated) < first) first = G(of[i].translated);
  for (int i = 0; i < n; i++)
    place[(of[i].at - 0x100000000) / 16] =
        (uint32_t)(16 | (of[i].at & 15)) << 27 | (uint32_t)((G(of[i].translated) - first) >> 2);
  rc_disp.tab = place, rc_disp.fbase = first, rc_disp.lo = RC_A(0x100000000), rc_disp.n = sizeof place / 4;
}
#endif

#endif
