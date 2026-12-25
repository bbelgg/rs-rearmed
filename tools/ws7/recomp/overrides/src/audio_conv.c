// The cabinets (and rooms) with a block smaller than 256 frames: RS_WWISE_BLOCK=1, an experiment (audio.h).
//
// Wwise's convolution plugin takes a response cut into pieces of 256 frames, each as a spectrum of 512 made when the
// sound banks were, and works on blocks of 256 alone: with another block its Init refuses, the engine drops the effect,
// and the guitar's amplifier plays without its cabinet. The edits (wwise_block_N) let Init pass and give the plugin's ring
// of sums more room; a block then goes through here. It is the same convolution with nothing later than before: a
// block of N frames, with zeros up to 512, times each piece, whose result belongs S = 256 / N blocks further on for each
// piece, and of what comes out the first N frames are this block's, the rest is added to the next ones.
#include <string.h>

#include "audio.h"
#include "rc_hook.h"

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

static void block(convolution *v, float *io, uint32_t n, float *time, float *freq, uint32_t channel, uint32_t response) {
  const uint32_t steps = v->block / n, slots = steps * v->pieces, each = v->bins * 2u;
  float *ring = v->ring[channel], *rest = ring + (size_t)slots * each, *now = ring + (size_t)(v->at % slots) * each;
  const float *piece = v->response[response];
  memcpy(time, io, n * sizeof *time);
  memset(time + n, 0, (v->size - n) * sizeof *time);
  OV_GUEST(ak_conv_fft, P(v->fft), P(time), P(freq));
  for (uint32_t k = 0; k < v->pieces; k++) {
    float *sum = ring + (size_t)((v->at + steps * k) % slots) * each;
    OV_GUEST(ak_conv_multiply, P(v), P(sum), P(freq), P(piece), v->piece_bins[k]);
    piece += v->piece_bins[k] * 2u;
  }
  memcpy(freq, now, each * sizeof *freq);
  memset(freq + each, 0, (v->size + 2 - each) * sizeof *freq);
  memset(now, 0, each * sizeof *now);
  OV_GUEST(ak_conv_ifft, P(v->ifft), P(freq), P(time));
  const float scale = 1.0f / (float)v->size, *out = time + v->block;
  for (uint32_t i = 0; i < n; i++) io[i] = out[i] * scale + rest[i];
  for (uint32_t i = n; i < v->block; i++) rest[i - n] = out[i] * scale + rest[i];
  memset(rest + v->block - n, 0, n * sizeof *rest);
}

static int before_block(rc_ctx *c, void *user) {
  (void)user;
  const uint32_t *stack = (const uint32_t *)(uintptr_t)(c->r[4] + 8);  // (the return address first)
  convolution *v = (convolution *)(uintptr_t)c->r[7];
  uint32_t n = (uint32_t)c->r[2];
  static _Atomic int said;
  if (v->block != 256 || v->size != 512 || !n || n > 256 || 256 % n || !v->pieces || v->pieces * v->bins * (256 / n) * 8 < 1024) {
    if (!atomic_exchange(&said, 1)) rs_audio_log("a convolution of %u, %u frames: left as it is", v->block, n);
    return 0;
  }
  if (!atomic_exchange(&said, 1)) rs_audio_log("cabinets: pieces of 256 frames, %u of them here, in blocks of %u", v->pieces, n);
  block(v, (float *)(uintptr_t)c->r[6], n, (float *)(uintptr_t)c->r[1], (float *)(uintptr_t)c->r[8], stack[0], stack[2]);
  return 1;
}

void rs_audio_conv_init(void) {
  if (rc_hook_add(RC_ADDR(ak_conv_block), before_block, NULL, NULL)) rs_audio_log("no hook point for the cabinets");
}
