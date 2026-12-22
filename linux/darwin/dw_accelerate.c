// Accelerate, as much of it as the game uses: vDSP's complex FFT, which its note detection and tuner run on the
// guitar's signal, and two of vForce's four-at-once functions (at the end).
//
// vDSP_fft_zop is the out-of-place complex transform on split-complex data (the real parts in one array, the
// imaginary in another, each with a stride), of 2^log2n points, with vDSP's scaling: none in either direction, so
// forward then inverse gives the input times the number of points. A setup serves every size up to the one it was
// made for. The game's one call is forward, with strides of 1, at 1,024, 4,096 or 8,192 points, on a setup of 8,192
// (its note detector), each input block.
//
// The transform is PFFFT's (third_party/pffft), four lanes at once (SSE's on x86-64, NEON's on arm64): on x86-64 5
// to 6 times as fast as a plain radix-2 one at those sizes (8,192 points in 23 us on the Bazzite PC, 42 us on the
// Steam Deck, against 137 and 238), with the same result to a float's rounding. PFFFT takes interleaved complex numbers, so each call copies the data into
// a buffer of its thread's and back; below 16 points, which PFFFT doesn't do, a radix-2 transform does it.
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>

#include "dw.h"
#include "pffft.h"

#define FFT_MOST 24     // log2n: vDSP's largest
#define PFFFT_LEAST 4  // PFFFT's smallest complex transform, 16 points

typedef struct {
  unsigned log2n;    // the largest size it serves
  float *cos, *sin;  // of 2*pi*k/N for k < N/2, N = 2^log2n (the radix-2 transform's)
} fft_setup;

typedef struct {
  float *real, *imag;
} split_complex;

fft_setup *dw_vDSP_create_fftsetup(unsigned long log2n, int radix) {
  if (radix != 0 || log2n < 1 || log2n > FFT_MOST) return NULL;  // kFFTRadix2
  fft_setup *s = calloc(1, sizeof *s);
  size_t half = (size_t)1 << (log2n - 1);
  if (!s) return NULL;
  s->log2n = (unsigned)log2n;
  s->cos = malloc(half * sizeof(float));
  s->sin = malloc(half * sizeof(float));
  if (!s->cos || !s->sin) {
    free(s->cos);
    free(s->sin);
    free(s);
    return NULL;
  }
  for (size_t k = 0; k < half; k++) {
    double a = M_PI * (double)k / (double)half;
    s->cos[k] = (float)cos(a);
    s->sin[k] = (float)sin(a);
  }
  return s;
}
DW_FUNCTION("_vDSP_create_fftsetup", dw_vDSP_create_fftsetup);

void dw_vDSP_destroy_fftsetup(fft_setup *s) {
  if (!s) return;
  free(s->cos);
  free(s->sin);
  free(s);
}
DW_FUNCTION("_vDSP_destroy_fftsetup", dw_vDSP_destroy_fftsetup);

// The radix-2 transform, in place in the output: the input there in bit-reversed order, then the passes.
static void radix2(const fft_setup *s, const split_complex *in, long in_stride, const split_complex *out, long out_stride,
                   unsigned long log2n, int direction) {
  size_t n = (size_t)1 << log2n;
  // the input copied in order, then put in bit-reversed order by swaps: so the output may be the input
  if (in->real != out->real || in->imag != out->imag || in_stride != out_stride)
    for (size_t i = 0; i < n; i++) {
      out->real[(long)i * out_stride] = in->real[(long)i * in_stride];
      out->imag[(long)i * out_stride] = in->imag[(long)i * in_stride];
    }
  for (size_t i = 0; i < n; i++) {
    size_t r = 0;
    for (unsigned b = 0; b < log2n; b++) r |= ((i >> b) & 1) << (log2n - 1 - b);
    if (r <= i) continue;
    float *a = &out->real[(long)i * out_stride], *b = &out->real[(long)r * out_stride], t = *a;
    *a = *b, *b = t;
    a = &out->imag[(long)i * out_stride], b = &out->imag[(long)r * out_stride], t = *a;
    *a = *b, *b = t;
  }
  size_t table_step = ((size_t)1 << s->log2n) / 2;  // the table's index for one step of a two-point pass
  for (size_t len = 2; len <= n; len <<= 1, table_step >>= 1) {
    size_t half = len / 2;
    for (size_t start = 0; start < n; start += len)
      for (size_t k = 0; k < half; k++) {
        float wr = s->cos[k * table_step], wi = direction >= 0 ? -s->sin[k * table_step] : s->sin[k * table_step];
        float *ar = &out->real[(long)(start + k) * out_stride], *ai = &out->imag[(long)(start + k) * out_stride];
        float *br = &out->real[(long)(start + k + half) * out_stride], *bi = &out->imag[(long)(start + k + half) * out_stride];
        float tr = *br * wr - *bi * wi, ti = *br * wi + *bi * wr;
        *br = *ar - tr, *bi = *ai - ti;
        *ar += tr, *ai += ti;
      }
  }
}

// A thread's buffer for PFFFT, of `floats` at least (aligned as PFFFT needs), freed when the thread ends
static pthread_key_t g_buffer_key;
static pthread_once_t g_buffer_once = PTHREAD_ONCE_INIT;
static _Thread_local float *t_buffer;
static _Thread_local size_t t_buffer_floats;

static void buffer_free(void *p) { pffft_aligned_free(p); }
static void buffer_key(void) { pthread_key_create(&g_buffer_key, buffer_free); }

static float *thread_buffer(size_t floats) {
  if (t_buffer_floats >= floats) return t_buffer;
  float *b = pffft_aligned_malloc(floats * sizeof(float));
  if (!b) return NULL;
  pthread_once(&g_buffer_once, buffer_key);
  pffft_aligned_free(t_buffer);
  t_buffer = b, t_buffer_floats = floats;
  pthread_setspecific(g_buffer_key, b);
  return b;
}

// PFFFT's setup for each size, made when the size is first asked for and kept for the run: one depends on the size
// alone, is only read once made and serves any thread, so every vDSP setup shares it (the game makes new vDSP setups
// for each song and destroys none). A size two threads ask for at once is made by both and one of them is kept.
static _Atomic(PFFFT_Setup *) g_pffft[FFT_MOST + 1];

static PFFFT_Setup *pffft_for(unsigned long log2n) {
  _Atomic(PFFFT_Setup *) *slot = &g_pffft[log2n];
  PFFFT_Setup *p = atomic_load_explicit(slot, memory_order_acquire), *none = NULL;
  if (p) return p;
  if (!(p = pffft_new_setup(1 << log2n, PFFFT_COMPLEX))) return NULL;
  if (atomic_compare_exchange_strong_explicit(slot, &none, p, memory_order_acq_rel, memory_order_acquire)) {
    dw_log("vDSP_fft_zop: %lu points, by PFFFT", 1ul << log2n);  // once for each size
    return p;
  }
  pffft_destroy_setup(p);  // another thread's came first
  return none;
}

// direction: 1 forward (e^-i), -1 inverse (e^+i).
void dw_vDSP_fft_zop(const fft_setup *s, const split_complex *in, long in_stride, const split_complex *out, long out_stride,
                     unsigned long log2n, int direction) {
  if (!s || log2n > s->log2n) return;
  size_t n = (size_t)1 << log2n;
  PFFFT_Setup *p = log2n >= PFFFT_LEAST ? pffft_for(log2n) : NULL;
  float *data = p ? thread_buffer(4 * n) : NULL;  // the numbers interleaved, then PFFFT's work area
  if (!data) {
    radix2(s, in, in_stride, out, out_stride, log2n, direction);
    return;
  }
  for (size_t i = 0; i < n; i++) data[2 * i] = in->real[(long)i * in_stride], data[2 * i + 1] = in->imag[(long)i * in_stride];
  pffft_transform_ordered(p, data, data, data + 2 * n, direction >= 0 ? PFFFT_FORWARD : PFFFT_BACKWARD);
  for (size_t i = 0; i < n; i++) out->real[(long)i * out_stride] = data[2 * i], out->imag[(long)i * out_stride] = data[2 * i + 1];
}
DW_FUNCTION("_vDSP_fft_zop", dw_vDSP_fft_zop);

// vForce's vcosf and vpowf: four floats at once, in one vector register (dw_v4f). The game calls them often (about
// 140,000 and 36,000 times a second at the tuner).
//
// On x86-64, by glibc's vector functions (libmvec: SSE's four lanes, within 4 units in the last place, as vForce is
// not exact either): 4 to 5 times as fast as four calls of cosf, and half again as fast as four of powf (on the Steam
// Deck 8.6 and 31.5 ns a call, against 34.8 and 46.1).
//
// On arm64, by four calls of cosf and of powf (glibc's, within a unit in the last place): its libmvec has them from
// glibc 2.38, after the edition's oldest, Ubuntu 22.04's 2.35.
#if defined(__x86_64__)
dw_v4f _ZGVbN4v_cosf(dw_v4f x);
dw_v4f _ZGVbN4vv_powf(dw_v4f x, dw_v4f y);

dw_v4f dw_vcosf(dw_v4f x) { return _ZGVbN4v_cosf(x); }
dw_v4f dw_vpowf(dw_v4f x, dw_v4f y) { return _ZGVbN4vv_powf(x, y); }
#else
dw_v4f dw_vcosf(dw_v4f x) { return (dw_v4f){cosf(x[0]), cosf(x[1]), cosf(x[2]), cosf(x[3])}; }
dw_v4f dw_vpowf(dw_v4f x, dw_v4f y) { return (dw_v4f){powf(x[0], y[0]), powf(x[1], y[1]), powf(x[2], y[2]), powf(x[3], y[3])}; }
#endif
DW_FUNCTION("_vcosf", dw_vcosf);
DW_FUNCTION("_vpowf", dw_vpowf);
