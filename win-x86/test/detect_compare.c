// The note detection's sums done natively (win-x86/shims/win32_detect.c) held to the game's own code, translated, in
// one process, on the same made-up numbers. engine_compare.h has how it is started; detection_compare.c has the whole
// detection both ways, on a guitar.
//
// All of the memory has to be the same afterwards, to the last bit but for which NaN a NaN is.
#include "engine_compare.h"
#include "rc32_x87.h"
#include "win32_native.h"

extern w32_native w32_native_detect;
static float *at(uint32_t g) { return (float *)RC32_H(g); }
static float number(uint32_t u) {
  float f;
  return memcpy(&f, &u, 4), f;
}
static uint32_t bits(float f) {
  uint32_t u;
  return memcpy(&u, &f, 4), u;
}
static double cpu(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static double took[9][2];
static uint64_t calls[9];

// A call whose answer is a float in st(0): run() with the answer taken off the x87 stack
static rc_fn float_fn;
static double float_said;
static void with_float(rc_ctx *c) {
  float_fn(c);
  float_said = c->fpu.st[c->fpu.top];
  rc87_pop(c);
}
static float run_float(rc_fn f, const uint32_t in[8], const uint32_t *a, int n, int pops, const char *name,
                       uint64_t no) {
  float_fn = f;
  run(with_float, in, a, n, pops, KEPT, name, no);
  return (float)float_said;
}
static void one_float(int which, uint32_t fn, const uint32_t in[8], const uint32_t *a, int n, int pops,
                      const char *name, uint64_t no) {
  float said[3];
  for (int s = 0; s < 3; s++) {
    w32_native_detect.mode = (const int[]){W32_GAMES_OWN, W32_NATIVE, W32_BOTH}[s];
    said[s] = run_float(rc32_lookup(fn), in, a, n, pops, name, no);
  }
  if (!same_floats(said, said + 1, 1) || !same_floats(said, said + 2, 1)) differ(name, no);
  if (w32_native_detect.bad) differ("the game's check finds something", no), w32_native_detect.bad = 0;
  checks++, calls[which]++;
}
// The time of each form alone: the same calls many times over
static void time_float(int which, uint32_t fn, const uint32_t in[8], const uint32_t *a, int n, int pops) {
  for (int s = 0; s < 2; s++) {
    w32_native_detect.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const double t = cpu();
    for (int k = 0; k < 1000; k++) run_float(rc32_lookup(fn), in, a, n, pops, "timed", 0);
    took[which][s] += cpu() - t;
  }
}

// --- the angle of a point --------------------------------------------------------------------------------------------
static void an_angle(uint64_t no) {
  uint32_t a[2] = {odd_float((int)below(7)), odd_float((int)below(7))};
  if (!below(6)) a[1] = a[0] ^ (below(2) ? 0x80000000 : 0);  // on a diagonal
  if (!below(6)) a[below(2)] = below(2) ? 0 : 0x80000000;    // on an axis
  if (!below(8)) a[1] = a[0] + below(3) - 1;                 // next to a diagonal
  one_float(0, 0x149b960, (uint32_t[8]){0}, a, 2, 0, "an angle", no);
}

// --- a value between places, and how strong a half tone is -----------------------------------------------------------
static void a_value(uint64_t no) {
  uint32_t a[5];
  const int style = (int)below(7);
  for (int k = 0; k < 4; k++) a[k] = odd_float(style);
  a[4] = below(8) ? bits((float)below(1u << 20) / 1048576) : odd_float((int)below(7));
  one_float(1, 0x106c270, (uint32_t[8]){0}, a, 5, 0, "a value between places", no);
}

// The detection's object, as win32_detect.c has it
enum { SELF = 0x1400, PLACES = 4096, HOPS = 1024, SAID = 0x7d0 };
static const uint32_t half_rows[] = {0x458, 0x46c, 0x480, 0x494, 0x4a8, 0x4bc, 0x4d0, 0x4e4, 0x4f8, 0x50c};
static uint32_t memory, room, self, spectra, sound, settings, answers, said;
static uint8_t *before, *after[3];
static uint32_t given(uint32_t bytes) {
  const uint32_t g = room;
  room += (bytes + 31) & ~15u;
  return g;
}
static void a_row(uint32_t at, uint32_t n, uint32_t there) {
  wr(at + 4, given(4 * n)), wr(at + 8, there), wr(at + 12, n), wr(at + 16, 0);
}
static void put(uint32_t g, float f) { *at(g) = f; }
static void object_made(uint32_t n, uint32_t hop) {
  room = memory;
  self = given(SELF), sound = given(20), settings = given(0x60), said = given(SAID), answers = given(4 * SAID);
  spectra = given(0x200);
  memset(RC32_H(memory), 0, room - memory);
  wr(self + 0x414, hop), wr(self + 0x418, spectra), wr(self + 0xdd0, n), wr(self + 0xdd4, n / 2);
  wr(self + 0xdcc, bits(48000)), put(self + 0x135c, 440), wr(self + 0x1238, settings);
  a_row(sound, n, n), a_row(self + 0x41c, n, n), a_row(self + 0x430, n, n), a_row(self + 0x444, n, n);
  for (size_t k = 0; k < sizeof half_rows / 4; k++) a_row(self + half_rows[k], hop / 2, hop / 2);
  a_row(self + 0x520, n / 2, n / 2), a_row(self + 0x548, 101, 101);
  // the past ones
  const uint32_t past = 11 + below(9), tones = 101;
  wr(self + 0x55c, 0xffffffff), wr(self + 0x560, past), wr(self + 0x56c, given(20 * past)), wr(self + 0x57c, 0);
  *(uint8_t *)RC32_H(self + 0x580) = 1;
  for (uint32_t k = 0; k < past; k++) a_row(rd(self + 0x56c) + 20 * k, tones, tones);
  a_row(self + 0x584, tones, tones), a_row(self + 0x598, tones, tones);
  // what was new
  const uint32_t news = 3 + below(8);
  wr(self + 0x1250, given(4 * news)), wr(self + 0x1254, 0xffffffff), wr(self + 0x1258, news), wr(self + 0x1260, 0);
  a_row(self + 0x1264, news, news);
  wr(self + 0xdb8, answers), wr(self + 0xdbc, 0), wr(self + 0xdc0, 4);
  wr(self + 0x11ec, 1 + below(2)), wr(self + 0x11f4, below(5) ? 28 + below(20) : below(102));
  put(self + 0xdd8, -10), put(self + 0xddc, -60);
  // the spectra's own: sizes, places and rows
  wr(spectra, n), wr(spectra + 4, hop), wr(spectra + 8, n / 2);
}

static void put_time(uint32_t g, double x) { memcpy(RC32_H(g), &x, 8); }
static float loudness(void) {  // around the places where the game asks whether it is louder
  static const float edge[] = {0, -100, -50, -55, -49.9f, -50.1f, 5, -120};
  return below(4) ? -0.1f * (float)below(1200) : edge[below(8)];
}
static void a_sound(float *x, uint32_t n) {
  // (the last three: sizes whose squares, or that themselves, are too small for a float's usual form)
  const float loud = (float[]){1, 0.3f, 0.01f, 1e-4f, 1e-7f, 30, 0, 1e-20f, 1e-23f, 1e-38f}[below(10)];
  const float step = 0.001f * (float)(1 + below(400));
  const int kind = (int)below(4);
  for (uint32_t k = 0; k < n; k++) {
    const float noise = (float)(int32_t)rnd() / 2147483648.0f;
    x[k] = loud * (kind == 0 ? noise : kind == 1 ? sinf(step * (float)k) : k > n / 2 ? noise : 0.01f * noise);
  }
  if (!below(4)) x[n - 1 - below(12)] *= 1e6f;  // the highest among the last, where the window leaves little
}
// What was there before the block: as blocks before left it, or made up
static void state_made(int odd) {
  const uint32_t hop = rd(self + 0x414), past = rd(self + 0x560), news = rd(self + 0x1258);
  for (size_t k = 0; k < sizeof half_rows / 4; k++) {
    if (odd) fill(rd(self + half_rows[k] + 4), (int)hop / 2, odd);
    else if (!below(4))
      for (uint32_t i = 0; i < hop / 2; i++)
        at(rd(self + half_rows[k] + 4))[i] = (k < 2 || k == 5 || k == 7 ? 20.0f : 7.0f) * at(sound)[0] +
                                             (float)(int32_t)rnd() / 536870912.0f;
  }
  for (uint32_t k = 0; k < news; k++) at(rd(self + 0x1250))[k] = (float)below(100);
  for (uint32_t k = 0; k < past; k++) fill(rd(rd(self + 0x56c) + 20 * k + 4), 101, odd ? odd : 1);
  wr(self + 0x55c, below(past + 1) - 1), wr(self + 0x57c, below(past + 2)), *(uint8_t *)RC32_H(self + 0x580) = below(2);
  wr(self + 0x1254, below(news + 1) - 1), wr(self + 0x1260, below(news + 1));
}
static void settings_made(float peak) {  // the last block's highest place
  for (uint32_t k = 0; k < 4; k++) {
    const uint32_t a = answers + SAID * k;
    put(a + 0x6f4, below(3) ? peak * (0.6f + 0.05f * (float)below(15)) : (float)below(1000) / 1000);
    put(a + 0x700, below(3) ? -30 : below(3) ? loudness() : -50);
    *(uint8_t *)RC32_H(a + 0x794) = !below(3), put_time(a + 0x730, 10);
  }
  static const double since[] = {0.0107, 0, -1, 1, 2, 1e-9, 0.999};
  put_time(settings + 0x30, 10 + since[below(3) ? 0 : below(7)]);
  *(uint8_t *)RC32_H(settings + 0x50) = !below(4), *(uint8_t *)RC32_H(self + 0x1360) = !below(4);
  wr(self + 0xdbc, below(4)), wr(self + 0x11ec, 1 + below(5));
  if (below(4)) wr(self + 0x11ec, 2);
  put(self + 0xce8, loudness());
  if (!below(4)) put(self + 0xdd8, loudness()), put(self + 0xddc, loudness());
  if (!below(6)) put(self + 0xdd8, -55), put_time(settings + 0x30, 9);  // (at the bound, and it stays there)
  put(self + 0x1278, (float)below(60)), put(self + 0x135c, below(3) ? 440 : 400 + (float)below(800) / 10);
  if (!below(30)) put(self + 0x135c, number(odd_float(3)));  // (a period of no size)
}
static double block_took[2];
static uint64_t block_count;
static void a_block(uint64_t no) {
  extern w32_native w32_native_spectrum;
  if (no % 8 == 0) {
    const uint32_t n = 256u << below(5), hop = 64u << below(5);
    object_made(n, hop < n ? hop : n);
  }
  w32_native_spectrum.mode = W32_NATIVE;  // (the spectra are not this test's: the same for both)
  const float was = no % 8 ? *at(said + 0x6f4) : 0;
  if (no % 8 == 0 || below(2)) a_sound(at(rd(sound + 4)), rd(sound + 8));
  else if (was > 1e-3f) {  // the same again, its highest place where the game asks whether a string was struck
    float by = (0.5f + 0.5f * (float)below(1000) / 1000) / was;
    if (!below(4)) by = 1 / *at(said + 0x6fc);  // (or its level at 1, or next to it: 0 decibels)
    for (uint32_t k = 0; k < rd(sound + 8); k++) at(rd(sound + 4))[k] *= by;
    *at(said + 0x6f4) = by * was;
  }
  if (below(3)) state_made(below(3) ? 0 : 1 + (int)below(6));
  if (!below(5)) {  // nothing new, and the last few times as much below that as the game asks for a note's beginning
    const float below_that = -29.5f - 0.5f * (float)below(4);
    for (uint32_t k = 0; k < rd(self + 0x414) / 2; k++) at(rd(self + 0x4e4 + 4))[k] = 1e30f;
    for (uint32_t k = 0; k < rd(self + 0x1258); k++) at(rd(self + 0x1250))[k] = below_that;
  }
  settings_made(*at(said + 0x6f4));
  memset(RC32_H(said), 0x55, SAID);
  const uint32_t bytes = room - memory;
  memcpy(before, RC32_H(memory), bytes);
  const uint32_t a[] = {self, sound, said};
  for (int s = 0; s < 3; s++) {
    memcpy(RC32_H(memory), before, bytes);
    w32_native_detect.mode = (const int[]){W32_GAMES_OWN, W32_NATIVE, W32_BOTH}[s];
    const double t = cpu();
    run(rc32_lookup(0x105f420), (uint32_t[8]){0}, a, 3, 3, KEPT, "a block", no);
    if (s < 2) block_took[s] += cpu() - t;
    memcpy(after[s], RC32_H(memory), bytes);
  }
  block_count++, checks++;
  for (int s = 1; s < 3; s++)
    if (!same_floats(after[0], after[s], (int)bytes / 4)) {
      differ(s == 1 ? "a block" : "a block with the check on", no);
      for (uint32_t k = 0, said_so = 0; k < bytes / 4 && said_so < 6 && getenv("DETECT_SHOW"); k++)
        if (!same_floats(after[0] + 4 * k, after[s] + 4 * k, 1))
          said_so++, fprintf(stderr, "  %x (this + %x, answer + %x): %g, %g\n", 4 * k, memory + 4 * k - self,
                             memory + 4 * k - said, ((float *)after[0])[k], ((float *)after[s])[k]);
    }
  if (w32_native_detect.bad) differ("the game's check finds something in a block", no), w32_native_detect.bad = 0;
}
static void a_tone(uint64_t no) {
  if (no % 64 == 0) object_made(256u << below(5), 64), fill(rd(self + 0x520 + 4), (int)rd(self + 0x520 + 8), 1);
  settings_made(0.5f);
  one_float(2, 0x1060160, (uint32_t[8]){[EAX] = self}, (uint32_t[]){below(110), self + 0x520}, 2, 2, "a half tone", no);
}

// --- the small ones --------------------------------------------------------------------------------------------------
// A call from the same memory in all three ways; what it says (eax) counts where a caller asks for it
static void three_ways(int which, uint32_t fn, const uint32_t in[8], const uint32_t *a, int n, int pops, int says,
                       const char *name, uint64_t no) {
  const uint32_t bytes = room - memory;
  uint32_t answer[3];
  memcpy(before, RC32_H(memory), bytes);
  for (int s = 0; s < 3; s++) {
    memcpy(RC32_H(memory), before, bytes);
    w32_native_detect.mode = (const int[]){W32_GAMES_OWN, W32_NATIVE, W32_BOTH}[s];
    answer[s] = run(rc32_lookup(fn), in, a, n, pops, KEPT, name, no);
    memcpy(after[s], RC32_H(memory), bytes);
  }
  checks++;
  for (int s = 1; s < 3; s++)
    if (!same_floats(after[0], after[s], (int)bytes / 4) || (says && answer[s] != answer[0])) differ(name, no);
  if (no % 16) return;
  // the time of each form alone, from the same memory each time
  for (int s = 0; s < 2; s++) {
    w32_native_detect.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    for (int k = 0; k < 8; k++) {
      memcpy(RC32_H(memory), before, bytes);
      const double t = cpu();
      run(rc32_lookup(fn), in, a, n, pops, KEPT, name, no);
      if (k) took[which][s] += cpu() - t, calls[which] += s;
    }
  }
  if (w32_native_detect.bad) differ("the game's check finds something", no), w32_native_detect.bad = 0;
}
static void a_ring(uint64_t no) {
  const uint32_t size = below(4) ? 1 + below(1200) : 1 + below(6), in = below(2);
  const int32_t n = below(10) ? (int32_t)below(below(2) ? 600 : 12) : -(int32_t)below(3);
  room = memory;
  const uint32_t ring = given(24), floats = given(4 * size + 4), samples = given(4 * 600);
  fill(floats, (int)size + 1, 4), fill(samples, 600, 4);
  wr(ring, floats), wr(ring + 4, below(size)), wr(ring + 8, below(5) ? below(size) : rd(ring + 4)), wr(ring + 12, size);
  wr(ring + 16, 0x55555555), wr(ring + 20, below(3));
  three_ways(3 + (int)in, in ? 0x106b590 : 0x106b6d0, (uint32_t[8]){[ECX] = ring}, (uint32_t[]){samples, (uint32_t)n},
             2, 2, 1, in ? "samples into a ring" : "samples out of a ring", no);
}
static void a_peak(uint64_t no) {
  const uint32_t n = 64 + below(2000), tones = 8 + below(56);
  room = memory;
  self = given(SELF);
  a_row(self + 0x520, n + 1, n), a_row(self + 0x5ac, n + 1, n);
  const uint32_t bounds = given(8 * n + 16);
  wr(self + 0xdd4, n), wr(self + 0x5c4, bounds + 8);
  // each half tone's periods, the lowest's the longest, one after another
  const float step = 1 + (float)below(100) / 1000;
  for (int32_t k = -1; k < (int32_t)n; k++) {
    const float mid = (float)n / powf(step, (float)(k + 2));
    wr(bounds + 8 + 8 * (uint32_t)k, (uint32_t)mid), wr(bounds + 12 + 8 * (uint32_t)k, (uint32_t)(mid * step));
  }
  const uint32_t pitches = rd(self + 0x520 + 4);
  const int kind = (int)below(4);
  for (uint32_t k = 0; k <= n; k++)
    if (kind == 0) wr(pitches + 4 * k, odd_float(4));
    else if (kind == 1) put(pitches + 4 * k, (float)below(5));  // plateaus, and peaks as high as each other
    else put(pitches + 4 * k, sinf(0.01f * (float)(k * (1 + below(2)))) * 3 - (kind == 3 ? 4 : 0));
  fill(rd(self + 0x5ac + 4), (int)n, 1);
  const uint32_t low = below(20) ? below(tones) : below(2) ? 0xffffffff - below(3) : n - 1 + below(3);
  const uint32_t high = below(20) ? low + below(12) : below(2) ? 0xffffffff - below(3) : n - 1 + below(3);
  three_ways(5, 0x10622d0, (uint32_t[8]){[ECX] = self, [EDX] = low}, (uint32_t[]){given(12), high}, 2, 2, 1, "a peak",
             no);
}
static void marks(uint64_t no) {
  const uint32_t size = 1 + below(40);
  room = memory;
  self = given(SELF), answers = given(SAID * size), said = given(SAID);
  const uint32_t often = 1 + below(12);
  for (uint32_t k = 0; k <= size; k++) {
    const uint32_t a = k < size ? answers + SAID * k : said;
    put_time(a + 0x730, 10 + (below(6) ? 0.01 * below(30) : 0.2 + 1e-9 * (below(200) - 100.0)));
    *(uint8_t *)RC32_H(a + 0x7b5) = below(often) ? 0 : (uint8_t)(1 + below(2)), *(uint8_t *)RC32_H(a + 0x7a4) = 0;
  }
  wr(self + 0x414, below(3) ? 512u << below(3) : 480 + below(48000));
  wr(self + 0xdc8, below(5) ? below(size + 1) : 200);
  wr(self + 0xdb8, answers), wr(self + 0xdbc, below(size)), wr(self + 0xdc0, size);
  three_ways(6, 0x10630d0, (uint32_t[8]){[EDI] = self}, (uint32_t[]){below(20) ? said : 0}, 1, 1, 0, "marks", no);
}
static void a_list(uint32_t at, const uint32_t *notes, uint32_t some) {
  const uint32_t n = below(8) ? below(some) : 0;
  wr(at + 0xbc, below(30) ? n : 0xffffffff);
  for (uint32_t k = 0; k < 20; k++) {
    wr(at + 0x1c + 8 * k, below(12) ? notes[below(24)] : below(2) ? 0xffffffff : 128 + below(9));
    wr(at + 0x20 + 8 * k, below(6) ? bits((float)below(1000) / 10) : odd_float(4));
  }
}
static void notes_left(uint64_t no) {
  if (no % 16 == 0) {
    room = memory;
    self = given(SELF), answers = given(3 * SAID), said = given(SAID);
    for (uint32_t k = 0; k < 3; k++) {
      const uint32_t r = self + (uint32_t[]){0x12d4, 0x12e8, 0x12fc}[k];
      a_row(r, 128, k < 2 && !below(4) ? below(129) : 128), fill(rd(r + 4), 128, below(2) ? 1 : 4);
      for (uint32_t i = 0; i < 128; i++)
        if (below(2)) at(rd(r + 4))[i] = (float)below(250) - 20;
    }
    wr(self + 0xdb8, answers), wr(self + 0xdc0, 3);
  }
  uint32_t notes[24];
  for (int k = 0; k < 24; k++) notes[k] = below(128);
  wr(self + 0xdbc, below(3)), a_list(answers + SAID * rd(self + 0xdbc), notes, 21), a_list(said, notes, 21);
  put(self + 0xdd8, below(9) ? -20 : (float[]){-55, -55.1f, NAN}[below(3)]);
  put(self + 0xd38, below(9) ? 90 : (float[]){50, 49.9f, NAN}[below(3)]);
  three_ways(7, 0x1061cf0, (uint32_t[8]){0}, (uint32_t[]){self, said}, 2, 2, 0, "what is left of the notes", no);
}

// The table of shared strings: 513 lists under a lock, texts with their lengths in front. The number of a text's list
// is worked out here as well, or no text would ever be found
static uint32_t text_made(uint32_t kind, uint32_t *length) {  // few of them, so that they come again
  char t[64];
  const uint32_t n = below(8) ? below(24) : 0;
  for (uint32_t k = 0; k < n; k++) t[k] = kind % 3 ? (char)('a' + below(2)) : (char)(1 + below(255));
  t[n] = 0;
  const uint32_t g = given(72) + 4;
  memcpy(RC32_H(g), t, n + 1), *length = n, wr(g - 4, n | (below(4) ? 0 : 0x10000));
  return g;
}
static uint32_t list_of(uint32_t text) {
  uint32_t h = 0;
  for (const signed char *t = RC32_H(text); *t; t++) h = h * 33 + (uint32_t)*t;
  return h % 513;
}
static void a_shared_text(uint64_t no) {
  static uint32_t table, texts[400], lengths[400];
  if (no % 256 == 0) {
    room = memory, table = given(0x180c + 0x40);
    memset(RC32_H(table), 0, 0x184c), wr(table + 0x180c + 4, 0xffffffff);
    for (uint32_t k = 0; k < 400; k++) texts[k] = text_made(k, &lengths[k]);
    for (uint32_t k = 0; k < 513; k++) wr(table + 12 * k, given(4 * 24)), wr(table + 12 * k + 4, rd(table + 12 * k));
    for (uint32_t k = 0; k < 300; k++) {
      const uint32_t list = table + 12 * (below(20) ? list_of(texts[k]) : below(513)), end = rd(list + 4);
      if (end - rd(list) < 4 * 24) wr(end, below(12) ? texts[k] : 0), wr(list + 4, end + 4);
    }
    w32_native_detect.mode = W32_NATIVE;  // (the lock is made by its first use)
    run(rc32_lookup(0x149b5d0), (uint32_t[8]){[EAX] = table}, (uint32_t[]){texts[0], lengths[0]}, 2, 2, KEPT, "", 0);
  }
  const uint32_t k = below(400), other = below(30) ? 0 : 1 + below(5);  // (a length that isn't the text's)
  const uint32_t length = lengths[k] - (lengths[k] >= other ? other : 0);
  wr(table + 0x180c + 0x1c, below(2));
  three_ways(8, 0x149b5d0, (uint32_t[8]){[EAX] = table}, (uint32_t[]){texts[k], length}, 2, 2, 1, "a shared text",
             no);
}

void compare_all(int rounds) {
  const uint32_t all = 1u << 20;
  memory = rc32_alloc(all + 16), memory = (memory + 15) & ~15u, before = malloc(all);
  for (int s = 0; s < 3; s++) after[s] = malloc(all);
  for (int r = 0; r < 20 * rounds; r++) an_angle((uint64_t)r), a_value((uint64_t)r);
  for (int r = 0; r < 20 * rounds; r++) a_tone((uint64_t)r);
  for (int r = 0; r < 2 * rounds; r++) a_ring((uint64_t)r), a_peak((uint64_t)r), marks((uint64_t)r);
  for (int r = 0; r < 4 * rounds; r++) a_shared_text((uint64_t)r);
  for (int r = 0; r < 4 * rounds; r++) notes_left((uint64_t)r);
  for (int r = 0; r < rounds; r++) a_block((uint64_t)r);
  for (int r = 0; r < 100; r++) {
    time_float(0, 0x149b960, (uint32_t[8]){0}, (uint32_t[]){odd_float(0), odd_float(0)}, 2, 0);
    time_float(1, 0x106c270, (uint32_t[8]){0},
               (uint32_t[]){odd_float(0), odd_float(0), odd_float(0), odd_float(0), bits(0.3f)}, 5, 0);
  }
  object_made(4096, 1024), fill(rd(self + 0x520 + 4), 2048, 1);
  for (int r = 0; r < 100; r++)
    time_float(2, 0x1060160, (uint32_t[8]){[EAX] = self}, (uint32_t[]){28 + (uint32_t)r % 70, self + 0x520}, 2, 2);
  printf("an angle: the game's own %.1f ns, native %.1f; a value between places %.1f, %.1f; a half tone %.1f, %.1f\n",
         took[0][0] * 1e4, took[0][1] * 1e4, took[1][0] * 1e4, took[1][1] * 1e4, took[2][0] * 1e4, took[2][1] * 1e4);
  static const char *const k_small[] = {"samples out of a ring", "into it", "a stretch's peak", "the blocks marked",
                                        "what is left of the notes", "a shared text"};
  for (int k = 3; k < 9; k++)
    printf("%s: the game's own %.0f ns, native %.0f\n", k_small[k - 3], took[k][0] / (double)calls[k] * 1e9,
           took[k][1] / (double)calls[k] * 1e9);
  printf("a block (of any size, its spectra native in both): the game's own %.1f us, native %.1f\n",
         block_took[0] / (double)block_count * 1e6, block_took[1] / (double)block_count * 1e6);
}
