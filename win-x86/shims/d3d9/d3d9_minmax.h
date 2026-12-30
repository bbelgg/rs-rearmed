// The smallest and the largest of n 16-bit indices (n > 0): eight at a time where the processor has them (SSE2, NEON),
// which is every one the layer is built for. d3d9_minmax16_plain is the form the test holds it to.
#ifndef D3D9_MINMAX_H
#define D3D9_MINMAX_H
#include <stdint.h>
#if defined(__SSE2__)
#include <emmintrin.h>
#elif defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#endif

static inline void d3d9_minmax16_plain(const uint16_t *p, uint32_t n, uint32_t *mn, uint32_t *mx) {
    uint32_t lo = p[0], hi = p[0];
    for (uint32_t k = 1; k < n; k++) {
        lo = p[k] < lo ? p[k] : lo;
        hi = p[k] > hi ? p[k] : hi;
    }
    *mn = lo;
    *mx = hi;
}

static inline void d3d9_minmax16(const uint16_t *p, uint32_t n, uint32_t *mn, uint32_t *mx) {
#if defined(__SSE2__)
    if (n >= 8) {
        // SSE2 has the signed minimum and maximum alone, which order the unsigned ones with their top bit turned over
        const __m128i top = _mm_set1_epi16((short)0x8000);
        __m128i lo = _mm_xor_si128(_mm_loadu_si128((const __m128i *)p), top), hi = lo;
        for (uint32_t k = 8; k + 8 <= n; k += 8) {
            __m128i v = _mm_xor_si128(_mm_loadu_si128((const __m128i *)(p + k)), top);
            lo = _mm_min_epi16(lo, v);
            hi = _mm_max_epi16(hi, v);
        }
        // the last eight, some of them again
        __m128i v = _mm_xor_si128(_mm_loadu_si128((const __m128i *)(p + n - 8)), top);
        lo = _mm_min_epi16(lo, v);
        hi = _mm_max_epi16(hi, v);
        uint16_t e[16];
        _mm_storeu_si128((__m128i *)e, _mm_xor_si128(lo, top));
        _mm_storeu_si128((__m128i *)(e + 8), _mm_xor_si128(hi, top));
        uint32_t skip;
        d3d9_minmax16_plain(e, 8, mn, &skip);
        d3d9_minmax16_plain(e + 8, 8, &skip, mx);
        return;
    }
#elif defined(__ARM_NEON) && defined(__aarch64__)
    if (n >= 8) {
        uint16x8_t lo = vld1q_u16(p), hi = lo;
        for (uint32_t k = 8; k + 8 <= n; k += 8) {
            uint16x8_t v = vld1q_u16(p + k);
            lo = vminq_u16(lo, v);
            hi = vmaxq_u16(hi, v);
        }
        uint16x8_t v = vld1q_u16(p + n - 8);
        *mn = vminvq_u16(vminq_u16(lo, v));
        *mx = vmaxvq_u16(vmaxq_u16(hi, v));
        return;
    }
#endif
    d3d9_minmax16_plain(p, n, mn, mx);
}
#endif
