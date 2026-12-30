// Learn & Play's native spectra (win-x86/shims/win32_spectrum.c) held to the game's own code, translated, in one
// process: the same blocks of sound given to both. engine_compare.h has how it is started.
//
// The window is the same to the last bit, and so is all else a call leaves (the object, the counts). The transforms are
// other ones, so both are held to the same sums in double precision: the native ones may be no more than twice as far
// from those as the game's own are, or NEAR of the most there is (a spectrum's highest place; the pitches' first, which
// is the sum of all: their cube roots make more of what rounding leaves). How far each is from them, and from the
// other, is printed. A sound that dies away goes through numbers with few digits left: there each number that goes into
// a transform may be a smallest float off.
#include "engine_compare.h"
#include "win32_native.h"

extern w32_native w32_native_spectrum;

static const double NEAR[2] = {1e-6, 5e-6};  // SPECTRUM, PITCHES
#define OBJECT 0xe8u
enum { CHORD, NOISE, SILENCE, ONE_SAMPLE, STEADY, FAINT, LOUD, NO_NUMBER, DYING, KINDS };
static const char *const kind_name[KINDS] = {
    "notes with a little noise", "noise",           "silence",         "one sample",
    "a steady level",            "next to nothing", "very loud notes", "with a NaN or an infinity",
    "a note that dies away"};
enum { SPECTRUM, PITCHES };
static struct { double own, native, apart; } worst[KINDS][2];
// What is timed: the end of a block; a whole one, by its powers or by their cube roots
enum { ITS_END, POWERS, ROOTS };
static double best[3][2];  // the quickest of each: the game's own, native
static uint64_t cases;

static void sound(float *s, uint32_t n, int kind) {
  memset(s, 0, 4 * (size_t)n);
  if (kind == CHORD || kind == LOUD || kind == NO_NUMBER) {
    const int notes = 1 + (int)below(6);
    const double loud = kind == LOUD ? 1e9 : 0.02 + below(1000) / 1000.0;
    for (int k = 0; k < notes; k++) {
      const double f = 80.0 * pow(2, below(48) / 12.0) / 48000, at = below(1000) / 159.0;
      for (int h = 1; h < 12 && h * f < 0.5; h++)
        for (uint32_t j = 0; j < n; j++) s[j] += (float)(loud / h * sin(6.283185307179586 * f * h * j + at * h));
    }
    for (uint32_t j = 0; j < n; j++) s[j] += (float)(loud * 1e-4 * ((double)rnd() / 2147483648.0 - 1));
  } else if (kind == NOISE) {
    for (uint32_t j = 0; j < n; j++) s[j] = (float)((double)rnd() / 2147483648.0 - 1);
  } else if (kind == ONE_SAMPLE) s[below(n)] = 1;
  else if (kind == STEADY) for (uint32_t j = 0; j < n; j++) s[j] = 0.25f;
  else if (kind == FAINT) for (uint32_t j = 0; j < n; j++) s[j] = 1e-20f * (float)(int32_t)rnd() / 2147483648.0f;
  else if (kind == DYING) {
    const double over = 20.0 * pow(300, below(1000) / 1000.0), loud = pow(10, -(double)below(46));
    const double f = 0.05 + below(100) / 500.0;
    for (uint32_t j = 0; j < n; j++) {
      const double noise = 1e-4 * ((double)rnd() / 2147483648.0 - 1);
      s[j] = (float)(loud * exp(-(double)j / over) * (sin(f * j) + noise));
    }
  }
  if (kind == NO_NUMBER) s[below(n)] = below(2) ? NAN : INFINITY;
}

// The sums in double precision: of n numbers (re, im), a power of two
static void exactly(double *re, double *im, uint32_t n) {
  for (uint32_t i = 1, j = 0; i < n; i++) {
    uint32_t b = n >> 1;
    for (; j & b; b >>= 1) j ^= b;
    j ^= b;
    if (i < j) { double t = re[i]; re[i] = re[j], re[j] = t, t = im[i], im[i] = im[j], im[j] = t; }
  }
  for (uint32_t m = 2; m <= n; m *= 2)
    for (uint32_t k = 0; k < m / 2; k++) {
      const double a = -6.283185307179586 * k / m, wr_ = cos(a), wi = sin(a);
      for (uint32_t i = k; i < n; i += m) {
        const uint32_t j = i + m / 2;
        const double x = re[j] * wr_ - im[j] * wi, y = re[j] * wi + im[j] * wr_;
        re[j] = re[i] - x, im[j] = im[i] - y, re[i] += x, im[i] += y;
      }
    }
}
// What the pitches are, from the exact spectrum: m places of them, over what stood in `out`; returns the sum of all
static double pitches_exactly(const double *re, const double *im, uint32_t n, int rooted, int32_t lags, uint32_t m,
                              double *out) {
  double *p = malloc(8 * (size_t)n), *q = calloc(n, 8);
  for (uint32_t k = 0; k < n; k++) p[k] = re[k] * re[k] + im[k] * im[k], p[k] = rooted ? pow(p[k], 1.0f / 3.0f) : p[k];
  exactly(p, q, n);
  const double all = p[0];
  memcpy(out, p, 8 * (size_t)m);
  if (rooted) {
    for (uint32_t k = 0; k < n / 2; k++) q[k] = out[k] = 0 > out[k] ? 0 : out[k];
    for (int32_t k = 0; k < lags; k++) out[k] -= k & 1 ? 0.5 * (q[k / 2] + q[k / 2 + 1]) : q[k / 2];
    for (uint32_t k = 0; k < n / 2; k++) out[k] = 0 > out[k] ? 0 : out[k];
  }
  free(p), free(q);
  return all;
}

// How far each is from the exact one, as a part of `most`
static void hold(int kind, int which, const double *exact, double most, const float *own, const float *mine, uint32_t n,
                 double smallest, const char *what, uint64_t no) {
  double a = 0, b = 0, ab = 0;
  checks++;
  if (!isfinite(most)) {  // then the game's own is to have made it
    if (!same_floats(own, mine, (int)n)) differ(what, no);
    return;
  }
  for (uint32_t k = 0; k < n; k++) {
    a = fmax(a, fabs(own[k] - exact[k])), b = fmax(b, fabs(mine[k] - exact[k])),
    ab = fmax(ab, fabs((double)own[k] - mine[k]));
  }
  if (most > 0) {
    a /= most, b /= most, ab /= most;
    if (!(b <= fmax(2 * a, NEAR[which] + n * smallest / most))) {
      differ(what, no);
      if (fails < 40) fprintf(stderr, "  the game's own %.3g from the exact one, native %.3g\n", a, b);
    }
    worst[kind][which].own = fmax(worst[kind][which].own, a),
    worst[kind][which].native = fmax(worst[kind][which].native, b);
    worst[kind][which].apart = fmax(worst[kind][which].apart, ab);
  } else if (!(ab == 0)) differ(what, no);
}

// The game's own object for blocks of n samples, and of so many for the shorter one
static uint32_t object(uint32_t n, uint32_t shorter) {
  const uint32_t self = w32_galloc(OBJECT);
  memset(RC32_H(self), 0, OBJECT);
  run(rc32_lookup(0x13f3210), (uint32_t[8]){[EAX] = n, [ESI] = self}, 0, 0, 0, 0, "the object", n);
  run(rc32_lookup(0x13f35c0), (uint32_t[8]){[EAX] = shorter}, &self, 1, 1, 0, "the object's shorter block", n);
  return self;
}
static uint32_t row(uint32_t n) {  // an array as the game has them: the numbers at +4, how many at +8
  const uint32_t a = w32_galloc(0x14), p = (w32_galloc(4 * n + 16) + 15) & ~15u;
  wr(a, 0), wr(a + 4, p), wr(a + 8, n), wr(a + 12, n), wr(a + 16, 16);
  memset(RC32_H(p), 0, 4 * (size_t)n);
  return a;
}
static float *numbers(uint32_t a) { return (float *)RC32_H(rd(a + 4)); }

static uint32_t self, in, out[3];  // the object, the sound, and where the pitches and the two parts of a spectrum go
static void one_size(uint32_t n, uint32_t shorter, int rounds) {
  self = object(n, shorter), in = row(n);
  for (int k = 0; k < 3; k++) out[k] = row(n);
  const size_t size = 4 * (size_t)n;
  float *own = malloc(3 * size), *mine = malloc(3 * size), *before = malloc(3 * size);
  double *exact = malloc(6 * size), *re = exact + n, *im = exact + 2 * n;
  for (int k = 0; k < 3; k++) best[k][0] = best[k][1] = 1;
  for (int r = 0; r < rounds; r++) {
    const int kind = r % KINDS, rooted = below(4) != 0, lacks = below(20) ? 0 : 1 + (int)below(2);
    const uint64_t no = (uint64_t)n << 32 | (uint32_t)r;
    sound(numbers(in), n, kind);
    wr(self + 8, below(8) ? n / 2 : below(2) ? 0xffffffffu : 1 + below(n - 1));
    for (uint32_t k = 0; k < 3 * n; k++) before[k] = (float)(int32_t)rnd() / 2147483648.0f;
    const uint32_t a[4] = {out[0], lacks == 1 ? 0 : out[1], lacks == 2 ? 0 : out[2],
                           (rnd() & 0xffffff00u) | (uint32_t)rooted};
    uint8_t left[2][OBJECT], left0[OBJECT];
    uint32_t count[2];
    memcpy(left0, RC32_H(self), OBJECT);
    // the window
    float *w = numbers(out[0]);
    for (int s = 0; s < 3; s++) {  // the game's own; native; the game's own with its check of the native one
      memcpy(w, numbers(in), size);
      w32_native_spectrum.mode = s == 0 ? W32_GAMES_OWN : s == 1 ? W32_NATIVE : W32_BOTH;
      run(rc32_lookup(0x106c320), (uint32_t[8]){[EAX] = n, [EDX] = rd(out[0] + 4)}, 0, 0, 0, KEPT,
          "the window's registers", no);
      if (!s) memcpy(own, w, size);
      else if (!same_floats(own, w, (int)n)) differ("the window", no);
      if (w32_native_spectrum.bad)
        differ("the game's check finds something in the window", no), w32_native_spectrum.bad = 0;
      checks++;
    }
    for (int whole = 1; whole >= 0;
         whole--) {  // the whole block with its pitches; then its end alone, as the game has them
      const uint32_t m = whole ? n : shorter;
      for (uint32_t k = 0; k < m; k++) re[k] = whole ? own[k] : numbers(in)[n - m + k], im[k] = 0;
      exactly(re, im, m);
      for (int s = 0; s < 3; s++) {
        memcpy(RC32_H(self), left0, OBJECT);
        for (uint32_t k = 0; k < 3; k++) memcpy(numbers(out[k]), before + k * n, size), wr(out[k] + 8, n);
        w32_native_spectrum.mode = s == 0 ? W32_GAMES_OWN : s == 1 ? W32_NATIVE : W32_BOTH;
        const double t = now();
        if (whole)
          run(rc32_lookup(0x13f3690), (uint32_t[8]){[ECX] = in, [EDI] = self}, a, 4, 4, KEPT,
              "the spectrum's registers", no);
        else
          run(rc32_lookup(0x13f3ab0), (uint32_t[8]){[EDX] = in, [EDI] = self}, a + 1, 2, 2, KEPT,
              "the shorter one's registers", no);
        if (s < 2) best[whole + (whole & rooted)][s] = fmin(best[whole + (whole & rooted)][s], now() - t);
        memcpy(left[s & 1], RC32_H(self), OBJECT), count[s & 1] = rd(out[0] + 8);
        for (uint32_t k = 0; k < 3; k++) memcpy((s & 1 ? mine : own) + k * n, numbers(out[k]), size);
        if (!s) continue;
        if (memcmp(left[0], left[1], OBJECT) || count[0] != count[1]) differ("what is left in the object", no);
        // (a steady level has a spectrum of three places, and all others, whose cube roots count here, are what
        // rounding left)
        if (w32_native_spectrum.bad && kind != STEADY) differ("the game's check finds something", no);
        w32_native_spectrum.bad = 0;
        checks++;
        if (s == 2) { if (memcmp(own, numbers(out[0]), size)) differ("what the check leaves", no); continue; }
        if (lacks) {
          if (!same_floats(own, mine, (int)(3 * n))) differ("without a part, the game's own", no);
          continue;
        }
        double most = 0;
        for (uint32_t k = 0; k < m; k++) most = most >= hypot(re[k], im[k]) ? most : hypot(re[k], im[k]);
        hold(kind, SPECTRUM, re, most, own + n, mine + n, m, 0x1p-149, "a spectrum's real part", no);
        hold(kind, SPECTRUM, im, most, own + 2 * n, mine + 2 * n, m, 0x1p-149, "a spectrum's imaginary part",
             no);
        for (uint32_t k = m; k < n; k++)
          if (own[n + k] != mine[n + k] || own[2 * n + k] != mine[2 * n + k]) {
            differ("past a shorter spectrum", no);
            break;
          }
        if (!whole) { if (memcmp(own, mine, size)) differ("the pitches, by the shorter one", no); continue; }
        for (uint32_t k = 0; k < n; k++) exact[k] = before[k];
        most = pitches_exactly(re, im, n, rooted, (int32_t)rd(self + 8), count[0], exact);
        hold(kind, PITCHES, exact, most, own, mine, n, rooted ? cbrt(0x1p-149) : 0x1p-149, "the pitches", no);
      }
    }
    cases++;
  }
  printf(
      "blocks of %5u: %4llu; at best %6.1f us, native %5.1f; by the powers alone %6.1f, %5.1f; an end of %5u %5.1f, "
      "%5.1f\n",
      n, (unsigned long long)cases, best[ROOTS][0] * 1e6, best[ROOTS][1] * 1e6, best[POWERS][0] * 1e6,
      best[POWERS][1] * 1e6, shorter, best[ITS_END][0] * 1e6, best[ITS_END][1] * 1e6);
  cases = 0;
  free(own), free(mine), free(before), free(exact);
}

void compare_all(int rounds) {
  one_size(4096, 2048, rounds);
  static const uint32_t size[][2] = {{4096, 1024}, {4096, 4096}, {2048, 512},  {1024, 1024},
                                     {8192, 2048}, {256, 64},    {16384, 4096}};
  for (size_t k = 0; k < sizeof size / sizeof *size; k++) one_size(size[k][0], size[k][1], rounds / 8 + KINDS);
  printf("furthest from the exact sums, as a part of the most there is: the game's own, native; and from each other\n");
  for (int k = 0; k < KINDS; k++)
    for (int j = 0; j < 2 && k != SILENCE && k != NO_NUMBER; j++)
      printf("  %-26s %s  %8.2g  %8.2g  %8.2g\n", j ? "" : kind_name[k], j ? "pitches " : "spectrum", worst[k][j].own,
             worst[k][j].native, worst[k][j].apart);
}
