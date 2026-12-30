// The cabinets (and rooms) with a block smaller than 256 frames: RS_WWISE_BLOCK, a trial (audio.h). What it does and
// why is in rs_audio_block.h, which has the sums, the same as Learn & Play's (win-x86/shims/win32_block.c). The
// plug-in's pieces are of 256 frames here, and the edits (wwise_block_N) let its Init pass and give its ring of sums
// more room; a block then goes through here.
#include <string.h>

#include "audio.h"
#include "rc_hook.h"
#define RS_AUDIO_BLOCK_CONVOLUTION
#include "rs_audio_block.h"

// The plugin's convolution, as 0x100a68d14 reads it
typedef struct {
  void *unknown, *fft, *ifft;
  uint8_t gap1[0x10];
  float *response[2];  // each one's spectra, one piece after the other
  float **ring;        // a channel's sums, a spectrum for each block to come
  uint32_t at;         // this block's: counts on, and is taken round here
  uint8_t gap2[0xc];
  uint32_t block, size;  // 256 and 512
  uint8_t gap3[0x14];
  uint32_t pieces;
  uint32_t gap4;
  uint16_t bins;  // of a sum
  uint8_t gap5[0x12];
  uint16_t *piece_bins;
} convolution;
_Static_assert(__builtin_offsetof(convolution, response) == 0x28 && __builtin_offsetof(convolution, ring) == 0x38 &&
               __builtin_offsetof(convolution, at) == 0x40 && __builtin_offsetof(convolution, block) == 0x50 &&
               __builtin_offsetof(convolution, pieces) == 0x6c && __builtin_offsetof(convolution, bins) == 0x74 &&
               __builtin_offsetof(convolution, piece_bins) == 0x88, "the convolution's fields");

#define P(p) ((uint64_t)(uintptr_t)(p))
static void rs_conv_to(const rs_conv *v, const float *time, float *freq) {
  OV_GUEST(ak_conv_fft, P(((convolution *)v->user)->fft), P(time), P(freq));
}
static void rs_conv_back(const rs_conv *v, const float *freq, float *time) {
  OV_GUEST(ak_conv_ifft, P(((convolution *)v->user)->ifft), P(freq), P(time));
}
static void rs_conv_add(const rs_conv *v, float *sum, const float *freq, const float *piece, uint32_t bins) {
  OV_GUEST(ak_conv_multiply, P(v->user), P(sum), P(freq), P(piece), bins);
}

static int before_block(rc_ctx *c, void *user) {
  (void)user;
  const uint32_t *stack = (const uint32_t *)(uintptr_t)(c->r[4] + 8);  // (the return address first)
  convolution *v = (convolution *)(uintptr_t)c->r[7];
  uint32_t n = AK_REFILL_FRAMES, given = (uint32_t)c->r[2];
  static _Atomic int said;
  if (v->block != 256 || v->size != 512 || !v->pieces || v->pieces * v->bins * (256 / n) * 8 < 1024) {
    if (!atomic_exchange(&said, 1)) rs_audio_log("a convolution of %u, %u frames: left as it is", v->block, n);
    return 0;
  }
  if (!atomic_exchange(&said, 1)) rs_audio_log("cabinets: pieces of 256 frames, %u of them here, in blocks of %u", v->pieces, n);
  const rs_conv r = {v->block, v->size, v->pieces, v->bins, v->piece_bins, v->response[stack[2]], v->ring[stack[0]], v};
  rs_conv_block(&r, v->at, (float *)(uintptr_t)c->r[6], given < n ? given : n, n, (float *)(uintptr_t)c->r[1],
                (float *)(uintptr_t)c->r[8]);
  return 1;
}

void rs_audio_conv_init(void) {
  if (rc_hook_add(RC_ADDR(ak_conv_block), before_block, NULL, NULL)) rs_audio_log("no hook point for the cabinets");
}
