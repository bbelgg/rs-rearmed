// The note detection's sums, native (overrides/src/detect_glue.c), held to the game's own machine code: busy_test.h
// says how, on x86-64 and on arm64. A detector and all that it points to is made up in one stretch of memory, the whole
// of which is to come out the same, to the last bit but for which NaN a NaN is. What makes its window and its spectra
// are the test's own functions, in the place of the game's (loops_test.c has those).
//
// x86-64's alone, as arm64's test has no code of the game's to go on in: a whole block.
#include <math.h>
#include <sys/mman.h>

#include "busy_at.h"
#include "busy_test.h"

#define NATIVE(name) void RC_FN(name)(rc_ctx *c)
NATIVE(detection_angle); NATIVE(detection_between); NATIVE(detection_strength); NATIVE(detection_block);
NATIVE(detection_pitch); NATIVE(shared_text_find);
#define COUNT(a) (sizeof(a) / sizeof *(a))
#define X86 (busy_file == NULL || !busy_reading)

enum { ROOM = 0x90000, MOST = 4096 };
static uint8_t memory_[ROOM] __attribute__((aligned(256))), before[ROOM], after[ROOM];
#define M G(memory_)
static uint32_t below(uint32_t n) { return (uint32_t)busy_rnd(n); }
static float part(void) { return (float)below(1 << 24) / (1 << 24); }
static float some(float most) { return most * (2 * part() - 1); }
static uint32_t odd_float(void) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80012345,
                                 0x7f7fffff, 0xff7fffff, 0x4f000000, 0xcf000001, 0x5f000000};
  return odd[below(COUNT(odd))];
}
static uint32_t any_float(float most) {  // of any size, and now and then an odd one
  const uint32_t how = busy_timing ? 9 : below(10);
  return how == 0 ? odd_float() : how == 1 ? (uint32_t)busy_rnd(0) : rc_u32f(some(how < 5 ? most / 100 : most));
}

static uint64_t out[4], out_native[4];
// What answers in xmm0, a float
static void answers(const char *what, int no, uint64_t address, rc_fn native, const uint64_t *a, int n,
                    const uint64_t *fl, int nf, int floats) {
  float own[2] = {0, 0}, is[2];
  if (busy_game(address, a, n, fl, nf, out)) memcpy(own, &out[2], sizeof own);
  busy_answer(own, sizeof own);
  busy_native(native, a, n, fl, nf, out_native);
  memcpy(is, &out_native[2], sizeof is);
  BUSY_CHECK(same_bits_or_nan(own, is, (size_t)floats), "%s, case %d: %a and %a, not %a and %a", what, no, is[0], is[1],
             own[0], own[1]);
}

static void angle(int no) {
  uint64_t fl[2] = {any_float(100), any_float(100)};
  if (!below(8)) fl[1] = fl[0] ^ (below(2) ? 0x80000000u : 0);
  const uint32_t nought = below(8) ? 2 : below(2);
  if (nought < 2) fl[nought] = below(2) ? 0x80000000u : 0;
  answers("an angle", no, RC_ADDR(detection_angle), RC_FN(detection_angle), NULL, 0, fl, 2, 1);
}
static void between(int no) {
  uint64_t fl[5];
  const float most = below(2) ? 1 : 1000;
  for (int k = 0; k < 5; k++) fl[k] = any_float(k < 4 ? most : 2);
  answers("a value between places", no, RC_ADDR(detection_between), RC_FN(detection_between), NULL, 0, fl, 5, 1);
}

// --- a detector -----------------------------------------------------------------------------------------------------
enum { SELF = 0x100, SETTINGS = 0x1700, SOUND = 0x1800, SAID = 0x1900, BOUNDS = 0x2200, TIMES = 0x2800, PAST = 0x2c00,
       NEWS = 0x3000, BLOCKS = 0x4000, FREE = 0x10000 };
static uint64_t free_at;
static void a_row(uint64_t row, uint32_t n, uint32_t room, float most, int odd) {
  w64(row, busy_rnd(0)), w64(row + 8, free_at), w32(row + 0x10, n), w32(row + 0x14, below(9999)),
      w32(row + 0x18, below(9999));
  for (uint32_t k = 0; k < room; k++) wf(free_at + 4 * k, some(most));
  if (odd) for (int k = 0; k < 3; k++) w32(free_at + 4 * below(n ? n : 1), odd_float());
  free_at += (4 * room + 15) & ~15u;
}
static uint64_t self, length, fresh;
static int odd_one;
static void detector(uint32_t most_samples) {
  static const uint32_t rows[] = {0x440, 0x460, 0x480, 0x4a0, 0x4c0, 0x4e0, 0x500, 0x520, 0x540, 0x560, 0x580, 0x5a0};
  self = M + SELF, free_at = M + FREE;
  length = 16u << below(9);
  if (length > most_samples || busy_timing) length = most_samples;
  fresh = length >> below(3);
  if (fresh < 8 || busy_timing) fresh = length / 2;
  odd_one = !busy_timing && !below(4);
  memset(memory_, 0, FREE);
  for (uint32_t k = 0; k < 0x1500; k += 4) w32(self + k, (uint32_t)busy_rnd(0));
  const float loud = below(4) ? 1 : 100;
  w32(self + 0x414, (uint32_t)fresh), w64(self + 0x418, 0x77);
  a_row(self + 0x420, (uint32_t)length, (uint32_t)length, 1, 0);
  for (size_t k = 0; k < COUNT(rows); k++)
    a_row(self + rows[k], (uint32_t)length, (uint32_t)length, k >= 4 && k != 7 && k != 9 ? 3.2f : loud,
          odd_one && !below(4));
  const uint32_t periods = 64 + below(1400);
  a_row(self + 0x5c0, periods, periods + 8, 1, 0), a_row(self + 0x5e0, 8, 8, 1, 0);
  // the strengths, the past ones, their mean
  const uint32_t room = 1 + below(16), there = below(3) ? below(room + 2) : room;
  a_row(self + 0x600, 101, 104, 1, 0), a_row(self + 0x658, below(9) ? 101 : below(101), 104, 1, 0),
      a_row(self + 0x678, 101, 104, 1, 0);
  w32(self + 0x620, below(9) ? below(room) : ~0u), w32(self + 0x624, room), w64(self + 0x638, M + PAST),
      w32(self + 0x650, there);
  w8(self + 0x654, below(4) != 0);
  for (uint32_t k = 0; k < room; k++) {
    const uint32_t n = below(9) ? 101 : below(102);
    a_row(M + PAST + 0x20 * k, n, 104, 1, odd_one && !below(8));
  }
  // the past answers
  const uint32_t blocks = 2 + below(14);
  w64(self + 0xec8, M + BLOCKS), w32(self + 0xed0, below(3) ? below(blocks) : 0), w32(self + 0xed4, blocks);
  for (uint32_t k = 0; k < blocks; k++) {
    const uint64_t b = M + BLOCKS + 0x7d0 * k;
    wf(b + 0x6f4, below(4) ? part() : 0.1f * part()), wf(b + 0x700, -100 * part()), w8(b + 0x794, below(3) == 0);
    *(double *)P(b + 0x730) = 100 + (below(3) ? part() : 3 * part());
  }
  w32(self + 0xee0, rc_u32f(48000)), w32(self + 0xee4, (uint32_t)length), w32(self + 0xee8, periods);
  wf(self + 0xeec, below(4) ? -60 * part() : -100 * part()), wf(self + 0xef0, -60 - 40 * part()),
      wf(self + 0xdf8, -100 * part());
  w32(self + 0x1300, below(3) ? 2 : below(4)), w32(self + 0x1308, busy_timing ? 20 : below(105));
  w64(self + 0x1358, M + SETTINGS), *(double *)P(M + SETTINGS + 0x48) = 100.5 + part(),
      w8(M + SETTINGS + 0x68, below(3) == 0);
  // how much was new, of late
  const uint32_t few = busy_timing ? 5 : 3 + below(below(4) ? 10 : 30);
  w64(self + 0x1378, M + NEWS), w32(self + 0x1380, below(few + 1) - 1u), w32(self + 0x1384, few),
      w32(self + 0x138c, below(few + 1));
  for (uint32_t k = 0; k < few; k++) wf(M + NEWS + 4 * k, below(3) ? 100 * part() : (float)below(3));
  a_row(self + 0x1390, few, few, 1, 0);
  wf(self + 0x13b0, below(2) ? 60 * part() : some(30)), wf(self + 0x14dc, 440 + some(20)),
      w8(self + 0x14e0, below(3) == 0);
  if (odd_one && below(2))
    w32((self + (uint32_t[]){0xeec, 0xef0, 0xdf8, 0x13b0, 0x14dc, 0xee0}[below(6)]), odd_float());
}
static void strength(int no) {
  detector(16);
  if (!below(5)) wf(self + 0x14dc, some(5000));  // (periods that are out of the row)
  for (uint32_t k = 0; k < 1500 && odd_one; k += 1 + below(200)) w32(r64(self + 0x5c8) + 4 * k, odd_float());
  const uint32_t k = below(9) ? below(101) : below(140) - 20u;
  // (what has no period in the row may lie before it: there is the row before)
  answers("a half tone", no, RC_ADDR(detection_strength), RC_FN(detection_strength),
          (uint64_t[]){self, k, self + 0x5c0}, 3, NULL, 0, 1);
}
static void pitch(int no) {
  detector(16);
  const uint32_t n = r32(self + 0xee8);
  const uint32_t k = busy_timing ? 1 + below(60) : below(9) ? below(n < 64 ? n : 64) : below(200) - 60u;
  const uint64_t bounds = M + BOUNDS + 8 * 70, hertz = free_at, places = r64(self + 0x5c8);
  w64(self + 0x6c0, bounds), w64(self + 0x6a0, hertz);
  float at = 4000;
  const float step = below(3) ? 6 : 0.1f;
  for (uint32_t i = 0; i < n + 8; i++) wf(hertz + 4 * i, at), at -= step * part();
  for (uint32_t i = 0; i < 280; i++) {
    const uint32_t first = 2 + below(n - 8);
    w32(M + BOUNDS + 8 * i, first), w32(M + BOUNDS + 8 * i + 4, first + (below(9) ? below(40) : 0));
  }
  // (the stretch itself: from the next half tone's first place to the last of the one before)
  if (below(9)) {
    const uint32_t first = 2 + below(n - 8), left = n - first - 2;
    w32(bounds + 8 * (uint64_t)(int64_t)((int32_t)k + 1), first);
    w32(bounds + 8 * (uint64_t)(int64_t)((int32_t)k - 1) + 4, first + 1 + below(left < 90 ? left : 90));
  }
  const float all = below(4) ? 0 : -2;  // (none over -1: no peak)
  for (uint32_t i = 0; i < n + 8; i++)
    wf(places + 4 * i, below(3)   ? part() + all
                       : below(2) ? (float)below(3) / 2 + all
                                  : rf(places + 4 * i - 4));
  for (uint32_t i = 0; i < n && odd_one; i += 1 + below(60)) w32(places + 4 * i, odd_float());
  answers("a half tone's pitch", no, RC_ADDR(detection_pitch), RC_FN(detection_pitch), (uint64_t[]){self, 0, k}, 3,
          NULL, 0, 2);
  if (X86) BUSY_CHECK((uint32_t)out[0] == (uint32_t)out_native[0], "a pitch's place, case %d", no);
}

// --- a whole block --------------------------------------------------------------------------------------------------
#if defined(__x86_64__)
static float window_[MOST], spectrum_[3][MOST];
static uint64_t told[32], kept[32];
static uint32_t tolds, kepts;
static void tell(uint64_t x) { if (tolds < COUNT(told)) told[tolds++] = x; }
static void window(int kind, float *samples, int n) {
  tell((uint64_t)kind), tell(G(samples)), tell((uint64_t)n);
  for (int k = 0; k < n; k++) samples[k] *= window_[k];
}
static void spectrum(uint64_t spectra, uint64_t sound, uint64_t two, uint64_t to, uint64_t more, uint64_t re,
                     uint64_t im, uint32_t rooted) {
  const uint64_t all[] = {1, spectra, sound, (uint32_t)two, to, more, re, im, rooted};
  for (size_t k = 0; k < COUNT(all); k++) tell(all[k]);
  memcpy(P(r64(to + 8)), spectrum_[0], 4 * r32(to + 0x10));
}
static void end_spectrum(uint64_t spectra, uint64_t sound, uint64_t re, uint64_t im) {
  const uint64_t all[] = {2, spectra, sound, re, im};
  for (size_t k = 0; k < COUNT(all); k++) tell(all[k]);
  memcpy(P(r64(re + 8)), spectrum_[1], 4 * length), memcpy(P(r64(im + 8)), spectrum_[2], 4 * length);
}
static void put(uint64_t address, const void *fn) {  // a jump to the test's own in a function's place
  uint8_t *at = P(address), *page = (uint8_t *)((uintptr_t)at & ~(uintptr_t)4095);
  if (mprotect(page, 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) perror("mprotect"), exit(2);
  memcpy(at, "\xff\x25\0\0\0\0", 6), memcpy(at + 6, &fn, 8);
  if (mprotect(page, 8192, PROT_READ | PROT_EXEC)) perror("mprotect"), exit(2);
}
static void whole(int no) {
  static int is_put;
  if (!is_put) {
    put(RC_GA(dsp_analysis_window), (const void *)window), put(RC_GA(dsp_spectrum), (const void *)spectrum);
    put(RC_GA(dsp_end_spectrum), (const void *)end_spectrum), is_put = 1;
  }
  detector(busy_timing ? 2048 : MOST);
  const uint32_t n = busy_timing ? (uint32_t)length : (uint32_t)length + below((uint32_t)(MOST - length) + 1);
  a_row(self + 0x420, 0, n, 1, 0);
  a_row(M + SOUND, n, n, below(3) ? 1 : 0.001f, 0);
  const float loud = below(3) ? 1 : 50;
  for (uint32_t k = 0; k < MOST; k++) {
    window_[k] = part();
    for (int s = 0; s < 3; s++) spectrum_[s][k] = below(9) || busy_timing ? some(s ? loud : 1) : 0;
  }
  if (odd_one)
    for (int k = 0; k < 4; k++) {
      const uint32_t v = odd_float();
      if (below(3)) memcpy(&spectrum_[below(3)][below((uint32_t)length)], &v, 4);
      else w32(r64(M + SOUND + 8) + 4 * below(n), v);
    }
  for (uint32_t k = 0; k < 0x7d0; k += 4) w32(M + SAID + k, (uint32_t)busy_rnd(0));
  if (!busy_timing && !below(40)) w32(self + (below(2) ? 0x1380 : 0x620), below(3) - 1u);
  if (free_at > M + ROOM) fprintf(stderr, "the test's memory: 0x%llx\n", (unsigned long long)(free_at - M)), exit(2);
  const uint64_t a[3] = {self, M + SOUND, M + SAID};
  const size_t room = free_at - M;
  memcpy(before, memory_, room), tolds = 0;
  if (no % 8 == 1) {  // places just as large as they were to come: what they are has to be asked first
    busy_game(RC_ADDR(detection_block), a, 3, NULL, 0, out);
    memcpy(after, P(r64(self + 0x488)), 4 * length), memcpy(memory_, before, room);
    for (uint32_t k = 0; k < length; k++)
      if (below(3)) memcpy(P(r64(self + 0x568) + 4 * k), after + 4 * k, 4);
    memcpy(before, memory_, room), tolds = 0;
  }
  busy_game(RC_ADDR(detection_block), a, 3, NULL, 0, out);
  memcpy(after, memory_, room), memcpy(memory_, before, room), memcpy(kept, told, sizeof kept), kepts = tolds,
      tolds = 0;
  busy_native(RC_FN(detection_block), a, 3, NULL, 0, out_native);
  size_t at = 0;
  const float *x = (const float *)after, *y = (const float *)memory_;
  while (at < room / 4 && same_bits_or_nan(x + at, y + at, 1)) at++;
  BUSY_CHECK(at == room / 4, "a block, case %d (%u, %u samples, %u new): at 0x%zx %a, not %a", no, n, (uint32_t)length,
             (uint32_t)fresh, 4 * at, at < room / 4 ? y[at] : 0, at < room / 4 ? x[at] : 0);
  BUSY_CHECK(tolds == kepts && !memcmp(told, kept, 8 * tolds), "a block, case %d: another was called", no);
}
#endif

// --- the shared texts -----------------------------------------------------------------------------------------------
enum { TEXTS = 1500, TEXT_ROOM = 48 };
static uint8_t table[0x3100] __attribute__((aligned(16))), texts[TEXTS][TEXT_ROOM] __attribute__((aligned(16)));
static uint64_t lists[513][24];
static uint32_t a_text(uint8_t *to) {
  static const char *const begins[] = {"", "Position", "g_", "Colour", "\xc3\xa4", "UV_Offset_"};
  const char *begin = begins[below(COUNT(begins))];
  uint32_t n = (uint32_t)strlen(begin);
  memset(to, 0, TEXT_ROOM), memcpy(to + 16, begin, n);
  for (uint32_t k = below(12); k; k--) to[16 + n++] = (uint8_t) "ab7\xff\xe9"[below(5)];
  memcpy(to + 8, &n, 4);
  return n;
}
static void shared_texts(void) {
  memset(table, 0, sizeof table);
  for (int k = 0; k < TEXTS; k++) {
    const uint32_t n = a_text(texts[k]);
    uint32_t hash = 0;
    for (uint32_t i = 0; i < n; i++) hash = hash * 33 + (uint32_t)(signed char)texts[k][16 + i];
    uint64_t *list = (uint64_t *)table + 3 * (hash % 513);
    if (!list[0]) list[0] = list[1] = G(lists[hash % 513]);
    if (list[1] - list[0] >= sizeof lists[0]) continue;
    if (!below(20)) w64(list[1], 0), list[1] += 8;  // (one that was let go)
    if (list[1] - list[0] < sizeof lists[0]) w64(list[1], G(texts[k] + 16)), list[1] += 8;
  }
  for (int no = 0; no < 20000; no++) {
    static uint8_t asked[TEXT_ROOM] __attribute__((aligned(16)));
    const int k = (int)below(TEXTS), how = (int)below(4);
    uint32_t n = r32(G(texts[k] + 8));
    if (how == 1) memcpy(asked, texts[k], TEXT_ROOM);
    if (how > 1) n = a_text(asked);
    w64(G(asked + 8), 0xffffffff);  // (its own length isn't looked at)
    if (!below(50)) n ^= 1;
    const uint64_t a[3] = {G(table), how ? G(asked + 16) : G(texts[k] + 16), n};
    int64_t own = 0;
    if (busy_game(RC_ADDR(shared_text_find), a, 3, NULL, 0, out)) own = out[0] ? (int64_t)(out[0] - G(texts)) : -1;
    busy_answer(&own, 8);
    busy_native(RC_FN(shared_text_find), a, 3, NULL, 0, out_native);
    const int64_t is = out_native[0] ? (int64_t)(out_native[0] - G(texts)) : -1;
    BUSY_CHECK(is == own, "a shared text, case %d: %lld, not %lld", no, (long long)is, (long long)own);
    BUSY_CHECK(!r32(G(table) + RC_OFF(shared_text_lock) + 0x48), "a shared text, case %d: the lock isn't free", no);
  }
}

static void run(void) {
  for (int no = 0; no < 200000; no++) angle(no), between(no);
  for (int no = 0; no < 20000; no++) strength(no), pitch(no);
  shared_texts();
#if defined(__x86_64__)
  for (int no = 0; no < 4000; no++) whole(no);
#endif
}
int main(int argc, char **argv, char **envp) { return busy_main("detect_test", run, argc, argv, envp); }
