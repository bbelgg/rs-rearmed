// What the C of a translated library includes: the runtime's header for generated code, and the instructions the game's
// code has none of (gen_library.py). Kept out of runtime/ and xlat/, which are in the key of every translated game.
#ifndef RC_LIBRARY_GEN_H
#define RC_LIBRARY_GEN_H
#include "rc_gen.h"

// pmaddubsw: the first operand's bytes unsigned, the second's signed, each pair's products added and saturated
#if defined(__aarch64__) && !defined(RC_SSE_GENERIC)
RC_AI rc_v128 rc_pmaddubsw(rc_v128 a, rc_v128 b) {
  int8x16_t s = vreinterpretq_s8_u8(rc_v8(b));
  int16x8_t lo = vmulq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(rc_v8(a)))), vmovl_s8(vget_low_s8(s)));
  int16x8_t hi = vmulq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(rc_v8(a)))), vmovl_s8(vget_high_s8(s)));
  return RC_VR(vqaddq_s16(vuzp1q_s16(lo, hi), vuzp2q_s16(lo, hi)));
}
#else
RC_AI rc_v128 rc_pmaddubsw(rc_v128 a, rc_v128 b) {
  rc_vu x = RC_U(a), y = RC_U(b), r;
  for (int i = 0; i < 8; i++) {
    int n = (int)x.b[2 * i] * y.sb[2 * i] + (int)x.b[2 * i + 1] * y.sb[2 * i + 1];
    r.sw[i] = n < -32768 ? -32768 : n > 32767 ? 32767 : n;
  }
  return r.v;
}
#endif
#endif
