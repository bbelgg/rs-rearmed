// The Darwin layer's vector maths, as the game calls it: simd's 4x4 identity and inverse, vDSP's FFT, and vForce's
// vcosf and vpowf, by the names the image imports them by. `make -C linux check` builds and runs it on either
// architecture (arm64's under qemu-user too): x86-64's are SSE's (PFFFT) and libmvec's, arm64's NEON's (PFFFT) and
// the C library's cosf and powf, and both are held to the same references, computed in doubles. It needs no game.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dw.h"

static int g_failed;

#define CHECK(what)                                                  \
  do {                                                               \
    if (!(what)) {                                                   \
      printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #what);       \
      g_failed++;                                                    \
    }                                                                \
  } while (0)

// The layer's functions, by the names the image imports them by.
#define FN(type, symbol) ((type)dw_function(symbol))

// The units in the last place of a float by which GOT is off REF.
static double ulps(float got, double ref) {
  float r = (float)ref;
  return fabs((double)got - ref) / fabs((double)nextafterf(r, INFINITY) - (double)r);
}

// A simd_float4x4 as the game passes it: four column vectors (on x86-64 in memory, the result through a pointer; on
// arm64 in v0 to v3 each way, as four vectors of one type and nothing else). Its floats, in column order: FLOATS(a).
typedef struct {
  dw_v4f col[4];
} mat4;
#define FLOATS(a) ((float *)(a).col)

static void test_simd(void) {
  const mat4 *identity = dw_data("_matrix_identity_float4x4");
  CHECK(identity != NULL);
  if (!identity) return;
  for (int i = 0; i < 16; i++) CHECK(FLOATS(*identity)[i] == (i % 5 == 0));
  mat4 (*invert)(mat4) = FN(mat4 (*)(mat4), "___invert_f4");
  CHECK(invert != NULL);
  if (!invert) return;

  // a scale with a translation in the last column: an inverse of exact numbers, and its inverse the matrix again
  mat4 a = {{{2, 0, 0, 0}, {0, 4, 0, 0}, {0, 0, 8, 0}, {1, 2, 3, 1}}};
  mat4 r = invert(a);
  static const float want[16] = {0.5f, 0, 0, 0, 0, 0.25f, 0, 0, 0, 0, 0.125f, 0, -0.5f, -0.5f, -0.375f, 1};
  CHECK(!memcmp(FLOATS(r), want, sizeof want));
  mat4 back = invert(r);
  CHECK(!memcmp(&back, &a, sizeof a));

  // a full matrix: the product with its inverse the identity, to a float's rounding
  mat4 b;
  for (int i = 0; i < 16; i++) FLOATS(b)[i] = (float)(sin(1.3 * i + 0.2) * 3.0 + (i % 5 == 0 ? 4.0 : 0.0));
  mat4 inv = invert(b);
  double worst = 0;
  for (int row = 0; row < 4; row++)
    for (int col = 0; col < 4; col++) {
      double sum = 0;
      for (int k = 0; k < 4; k++) sum += (double)FLOATS(b)[k * 4 + row] * (double)FLOATS(inv)[col * 4 + k];
      worst = fmax(worst, fabs(sum - (row == col)));
    }
  CHECK(worst < 1e-5);

  // with no inverse: what a division by a zero determinant gives, no number
  mat4 z = {{{1, 2, 3, 4}, {2, 4, 6, 8}, {0, 1, 0, 1}, {1, 0, 1, 0}}};  // two columns in proportion
  mat4 zi = invert(z);
  int finite = 0;
  for (int i = 0; i < 16; i++) finite += isfinite(FLOATS(zi)[i]);
  CHECK(finite < 16);
}

// vDSP's FFT as the game calls it: split-complex arrays, no scaling either way.
struct split {
  float *real, *imag;
};
typedef void (*fft_fn)(const void *, const struct split *, long, const struct split *, long, unsigned long, int);

static void test_fft_simple(void *(*create)(unsigned long, int), fft_fn fft, void (*destroy)(void *)) {
  void *setup = create(10, 0);  // up to 1,024 points
  CHECK(setup != NULL && create(10, 1) == NULL);
  enum { N = 256 };
  static float xr[N], xi[N], yr[N], yi[N], zr[N], zi[N];
  for (int i = 0; i < N; i++) xr[i] = cosf(2.0f * 3.14159265f * 5.0f * (float)i / N), xi[i] = 0;  // five cycles
  struct split x = {xr, xi}, y = {yr, yi}, z = {zr, zi};
  fft(setup, &x, 1, &y, 1, 8, 1);  // forward, on a setup made for a larger size
  int peaks = 0;
  for (int k = 0; k < N; k++) {
    float mag = sqrtf(yr[k] * yr[k] + yi[k] * yi[k]);
    if (k == 5 || k == N - 5) peaks += fabsf(mag - N / 2.0f) < 0.05f;  // half the points in each of the two bins
    else CHECK(mag < 0.05f);
  }
  CHECK(peaks == 2);
  fft(setup, &y, 1, &z, 1, 8, -1);  // and back: the input times the number of points
  float worst = 0;
  for (int i = 0; i < N; i++) {
    float d = fabsf(zr[i] / N - xr[i]);
    if (d > worst) worst = d;
    if (fabsf(zi[i] / N) > worst) worst = fabsf(zi[i] / N);
  }
  CHECK(worst < 1e-4f);
  // an impulse at point one: a turning phase, e^(-2 pi i k / N) forward
  for (int i = 0; i < N; i++) xr[i] = i == 1, xi[i] = 0;
  fft(setup, &x, 1, &y, 1, 8, 1);
  CHECK(fabsf(yr[0] - 1) < 1e-5f && fabsf(yi[N / 4] + 1) < 1e-4f && fabsf(yr[N / 2] + 1) < 1e-4f);
  destroy(setup);
}

// Against a plain DFT in doubles, forward and inverse: the game's sizes (1,024, 4,096 and 8,192 points, on a setup of
// 8,192, with strides of 1), PFFFT's smallest (16), and 8 points (below it: the radix-2 path); with a stride of 2 and
// the output over the input as well. Returns the worst error, as a share of the largest output.
static double fft_against_dft(void *setup, fft_fn fft, unsigned log2n, int dir, int stride2) {
  long n = 1L << log2n, s = stride2 ? 2 : 1;
  float *re = malloc(s * n * sizeof(float)), *im = malloc(s * n * sizeof(float));
  float *outr = malloc(n * sizeof(float)), *outi = malloc(n * sizeof(float));
  double *wr = malloc(n * sizeof(double)), *wi = malloc(n * sizeof(double));
  for (long i = 0; i < n; i++) {
    wr[i] = sin(0.37 * (double)i) + 0.25 * cos(1.9 * (double)i), wi[i] = 0.5 * sin(0.011 * (double)(i * i));
    re[s * i] = (float)wr[i], im[s * i] = (float)wi[i];
  }
  struct split in = {re, im}, out = {outr, outi};
  if (stride2) {
    fft(setup, &in, 2, &in, 2, log2n, dir);  // in place
    for (long i = 0; i < n; i++) outr[i] = re[2 * i], outi[i] = im[2 * i];
  } else {
    fft(setup, &in, 1, &out, 1, log2n, dir);
  }
  double worst = 0, big = 0;
  for (long k = 0; k < n; k += (n > 64 ? 97 : 1)) {  // every point of a small one, a spread of a large one
    double sr = 0, si = 0;
    for (long i = 0; i < n; i++) {
      double a = -dir * 2.0 * M_PI * (double)((i * k) % n) / (double)n;
      sr += wr[i] * cos(a) - wi[i] * sin(a), si += wr[i] * sin(a) + wi[i] * cos(a);
    }
    worst = fmax(worst, fmax(fabs(outr[k] - sr), fabs(outi[k] - si)));
    big = fmax(big, fmax(fabs(sr), fabs(si)));
  }
  free(re), free(im), free(outr), free(outi), free(wr), free(wi);
  return worst / (big + 1);
}

static void test_accelerate(void) {
  void *(*create)(unsigned long, int) = FN(void *(*)(unsigned long, int), "_vDSP_create_fftsetup");
  fft_fn fft = FN(fft_fn, "_vDSP_fft_zop");
  void (*destroy)(void *) = FN(void (*)(void *), "_vDSP_destroy_fftsetup");
  CHECK(create && fft && destroy);
  if (!create || !fft || !destroy) return;
  test_fft_simple(create, fft, destroy);

  void *setup = create(13, 0);
  CHECK(setup != NULL);
  static const unsigned sizes[] = {13, 12, 10, 4, 3};
  for (unsigned t = 0; t < sizeof sizes / sizeof *sizes; t++)
    for (int dir = 1; dir >= -1; dir -= 2)
      for (int stride2 = 0; stride2 < 2; stride2++) {
        double e = fft_against_dft(setup, fft, sizes[t], dir, stride2);
        if (!(e < 1e-5 * sizes[t])) printf("FFT of %u points, direction %d, stride %d: off by %g\n", 1u << sizes[t], dir, stride2 + 1, e);
        CHECK(e < 1e-5 * sizes[t]);
      }
  destroy(setup);
}

static void test_vforce(void) {
  dw_v4f (*vcos)(dw_v4f) = FN(dw_v4f (*)(dw_v4f), "_vcosf");
  dw_v4f (*vpow)(dw_v4f, dw_v4f) = FN(dw_v4f (*)(dw_v4f, dw_v4f), "_vpowf");
  CHECK(vcos && vpow);
  if (!vcos || !vpow) return;
  // each lane its own: exact answers
  dw_v4f out = vpow((dw_v4f){0.0f, 1.0f, 2.0f, 3.0f}, (dw_v4f){2.0f, 2.0f, 2.0f, 2.0f});
  CHECK(out[0] == 0.0f && out[1] == 1.0f && out[2] == 4.0f && out[3] == 9.0f);
  out = vpow((dw_v4f){5.0f, 2.0f, 0.25f, 7.0f}, (dw_v4f){0.0f, -1.0f, 0.5f, 1.0f});
  CHECK(out[0] == 1.0f && out[1] == 0.5f && out[2] == 0.5f && out[3] == 7.0f);
  out = vcos((dw_v4f){0.0f, 1.0f, -1.0f, 3.14159265f});
  CHECK(out[0] == 1.0f && ulps(out[1], cos(1.0)) <= 1 && out[2] == out[1] && ulps(out[3], cos((double)3.14159265f)) <= 1);
  // against double precision: within 4 units in the last place (vForce's bound, and libmvec's), over a wide range
  double worst_cos = 0, worst_pow = 0;
  for (int i = 0; i < 4000; i += 4) {
    float x[4], y[4];
    for (int k = 0; k < 4; k++) x[k] = (float)(i + k - 2000) * 0.37f, y[k] = (float)((i + k) % 97) / 24.0f - 1.0f;
    dw_v4f c = vcos((dw_v4f){x[0], x[1], x[2], x[3]});
    for (int k = 0; k < 4; k++) worst_cos = fmax(worst_cos, ulps(c[k], cos((double)x[k])));
    for (int k = 0; k < 4; k++) x[k] = fabsf(x[k]) + 0.01f;
    dw_v4f p = vpow((dw_v4f){x[0], x[1], x[2], x[3]}, (dw_v4f){y[0], y[1], y[2], y[3]});
    for (int k = 0; k < 4; k++) worst_pow = fmax(worst_pow, ulps(p[k], pow((double)x[k], (double)y[k])));
  }
  if (!(worst_cos <= 4 && worst_pow <= 4)) printf("vcosf %.2f, vpowf %.2f units in the last place off\n", worst_cos, worst_pow);
  CHECK(worst_cos <= 4 && worst_pow <= 4);
}

int main(void) {
  setenv("RS_DARWIN_LOG", "0", 1);
  dw_init();
  test_simd();
  test_accelerate();
  test_vforce();
  if (g_failed) {
    printf("the Darwin layer's vector maths: %d checks failed\n", g_failed);
    return 1;
  }
#if defined(__x86_64__)
  const char *how = "x86-64: PFFFT's SSE, libmvec";
#elif defined(__aarch64__)
  const char *how = "arm64: PFFFT's NEON, the C library's cosf and powf";
#else
  const char *how = "PFFFT's plain C";
#endif
  printf("the Darwin layer's vector maths (%s): simd's inverse, vDSP's FFT, vForce's vcosf and vpowf: all checks passed\n", how);
  return 0;
}
