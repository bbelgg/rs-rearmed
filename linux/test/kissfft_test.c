// Kiss FFT (shims/game/third_party/kissfft-131.2.0), which both games' sound engine has on Linux, against the Mac game's
// own copy of it, called where it is in the image, on the same numbers.
//
//   kissfft_test          transforms there and back of numbers made up on the spot
//   kissfft_test IMAGE    and by the game's own, for each size from 64 to 16,384 (x86-64 alone)
//
// The two agree to the last bit of a float, but in the inverse of a power of four (as complex points): there the game's
// adds in another order, and they are at most 3e-7 of the largest number apart.
#define _GNU_SOURCE
#include <math.h>

#include "game_image.h"
#include "kiss_fftr.h"
#include "rc_target_names.h"

static float *numbers(int n) {
  float *x = malloc((size_t)n * sizeof *x);
  for (int i = 0; i < n; i++) x[i] = (float)(rand() % 65536 - 32768) / 32768;
  return x;
}

static int round_trip(int n) {
  kiss_fftr_cfg there = kiss_fftr_alloc(n, 0, NULL, NULL), back = kiss_fftr_alloc(n, 1, NULL, NULL);
  float *x = numbers(n), *y = malloc((size_t)n * sizeof *y), worst = 0;
  kiss_fft_cpx *s = malloc((size_t)(n / 2 + 1) * sizeof *s);
  kiss_fftr(there, x, s);
  kiss_fftri(back, s, y);
  for (int i = 0; i < n; i++) worst = fmaxf(worst, fabsf(y[i] / (float)n - x[i]));
  free(there), free(back), free(x), free(y), free(s);
  if (worst > 1e-6f) printf("%d points there and back: %g apart\n", n, worst);
  return worst > 1e-6f;
}

#ifdef __x86_64__
static void own_fail(void) { fprintf(stderr, "the game's stack check\n"), abort(); }
static int against_own(int n, int inverse, double *own, double *native) {
  static uint64_t guard = 0x5ca1ab1e, *to_guard = &guard;
  size_t size = 0, size2 = 0;
  lead(RSG_COS, cos), lead(RSG_SIN, sin), lead(RSG_FLOOR, floor), lead(RSG_STACK_FAIL, own_fail);
  *(uint64_t **)RSG_STACK_GUARD = to_guard;
  void *(*alloc)(int, int, void *, size_t *) = (void *(*)(int, int, void *, size_t *))RC_ADDR_ak_fftr_alloc;
  void (*run)(void *, const float *, float *) =
      (void (*)(void *, const float *, float *))(inverse ? RC_ADDR_ak_fftri : RC_ADDR_ak_fftr);
  alloc(n, inverse, NULL, &size);
  kiss_fftr_alloc(n, inverse, NULL, &size2);
  void *plan = alloc(n, inverse, aligned_alloc(16, (size + 15) & ~(size_t)15), &size);
  kiss_fftr_cfg plan2 = kiss_fftr_alloc(n, inverse, aligned_alloc(16, (size2 + 15) & ~(size_t)15), &size2);
  float *a = malloc((size_t)(n + 2) * sizeof *a), *b = malloc((size_t)(n + 2) * sizeof *b), most = 0, apart = 0;
  int count = inverse ? n : n + 2;
  for (int r = 0; r < 100; r++) {
    float *x = numbers(n + 2);
    if (inverse) x[1] = x[n + 1] = 0;  // (the two that are real)
    double t = cpu(), u;
    run(plan, x, a);
    u = cpu(), *own += u - t;
    if (inverse)
      kiss_fftri(plan2, (kiss_fft_cpx *)x, b);
    else
      kiss_fftr(plan2, x, (kiss_fft_cpx *)b);
    *native += cpu() - u;
    for (int i = 0; i < count; i++) most = fmaxf(most, fabsf(a[i])), apart = fmaxf(apart, fabsf(a[i] - b[i]));
    free(x);
  }
  free(plan), free(plan2), free(a), free(b);
  int points = __builtin_ctz((unsigned)n) - 1, four = !(points & 1);
  if (apart > (inverse && four ? 3e-7f * most : 0)) {
    printf("%d points %s: %g apart, the largest number %g\n", n, inverse ? "back" : "there", apart, most);
    return 1;
  }
  return 0;
}
#endif

int main(int argc, char **argv) {
  int bad = 0;
  for (int n = 64; n <= 16384; n *= 2) bad += round_trip(n);
  bad += round_trip(96) + round_trip(160) + round_trip(480);
  printf("Kiss FFT: there and back, %s\n", bad ? "NOT the same numbers" : "the same numbers");
#ifdef __x86_64__
  if (argc > 1) {
    double own = 0, native = 0;
    int differ = 0;
    image(argv[1]);
    for (int n = 64; n <= 16384; n *= 2)
      for (int inverse = 0; inverse < 2; inverse++) differ += against_own(n, inverse, &own, &native);
    printf("Kiss FFT: %s; %.1f ms, the game's own %.1f ms\n", differ ? "NOT the game's own numbers" : "the game's own numbers",
           native * 1e3, own * 1e3);
    bad += differ;
  }
#else
  (void)argc, (void)argv;
#endif
  return bad > 0;
}
