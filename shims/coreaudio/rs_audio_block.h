// The sound engine's block, smaller than the game has it (RS_WWISE_BLOCK; a trial, off by default): what the two games'
// editions have in common of it. The Mac game's block is a number in some sixty places of its code (the edit groups
// wwise_block_N, overrides/src/audio_ring.c), Learn & Play's a variable (win-x86/shims/win32_block.c).
//
// What stands in the way in both is Wwise's convolution, the guitar's cabinets and some rooms. A response is cut into
// pieces of B frames, B being the game's block, each kept as the spectrum of 2B, made when the sound banks were. The
// plug-in takes B frames, with zeros up to 2B, times each piece, and the later half of what comes out is that piece's
// share, as many blocks further on. With another block its Init refuses, the engine drops the effect, and the amplifier
// plays without its cabinet. Here a block of N frames, N a part of B, goes the same way: with zeros up to 2B, times
// each piece, whose share belongs B / N blocks further on for each. Of what comes out the first N frames are this
// block's, and the rest is added to the next ones. It is the same convolution, with nothing later than before.
#ifndef RS_AUDIO_BLOCK_H
#define RS_AUDIO_BLOCK_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// RS_WWISE_BLOCK: 128, 64 or 32 (1: 128); 0: not set, or no such block. None smaller: the output's buffer is 32 frames
// at least, and so is PipeWire's as it comes, so a block of 16 would come two at a time and save nothing
static inline uint32_t rs_audio_block_wanted(void) {
  const char *v = getenv("RS_WWISE_BLOCK");
  const uint32_t n = v ? (uint32_t)strtoul(v, NULL, 10) : 0;
  return n == 1 ? 128 : n == 128 || n == 64 || n == 32 ? n : 0;
}
#endif

// (outside the guard: rs_audio_host.h has the above without this)
#if defined RS_AUDIO_BLOCK_CONVOLUTION && !defined RS_AUDIO_BLOCK_CONVOLUTION_H
#define RS_AUDIO_BLOCK_CONVOLUTION_H
// A convolution's fields, and the game's three functions, which who includes this has
typedef struct {
  uint32_t block, size;        // B and 2B
  uint32_t pieces, bins;       // bins: the complex numbers of a sum
  const uint16_t *piece_bins;  // and of each piece
  const float *response;       // the pieces, one after the other
  float *ring;                 // a sum for each block to come, B / N for each piece, and behind them B floats, the rest
  void *user;
} rs_conv;
static void rs_conv_to(const rs_conv *v, const float *time, float *freq);  // to a spectrum, without a scale
static void rs_conv_back(const rs_conv *v, const float *freq, float *time);
static void rs_conv_add(const rs_conv *v, float *sum, const float *freq, const float *piece, uint32_t bins);  // sum += f * p

// The block that is AT in the ring's count: GIVEN frames at IO of the N of a block, which come back as N. TIME and FREQ
// are the plug-in's own scratch, `size` floats and two more in FREQ
static void rs_conv_block(const rs_conv *v, uint32_t at, float *io, uint32_t given, uint32_t n, float *time, float *freq) {
  const uint32_t steps = v->block / n, slots = steps * v->pieces, each = v->bins * 2u;
  float *rest = v->ring + (size_t)slots * each, *now = v->ring + (size_t)(at % slots) * each;
  const float *piece = v->response;
  memcpy(time, io, given * sizeof *time);
  memset(time + given, 0, (v->size - given) * sizeof *time);
  rs_conv_to(v, time, freq);
  for (uint32_t k = 0; k < v->pieces; k++) {
    rs_conv_add(v, v->ring + (size_t)((at % slots + steps * k) % slots) * each, freq, piece, v->piece_bins[k]);
    piece += v->piece_bins[k] * 2u;
  }
  memcpy(freq, now, each * sizeof *freq);
  memset(freq + each, 0, (v->size + 2 - each) * sizeof *freq);
  memset(now, 0, each * sizeof *now);
  rs_conv_back(v, freq, time);
  const float scale = 1.0f / (float)v->size, *out = time + v->block;
  for (uint32_t i = 0; i < n; i++) io[i] = out[i] * scale + rest[i];
  for (uint32_t i = n; i < v->block; i++) rest[i - n] = out[i] * scale + rest[i];
  memset(rest + v->block - n, 0, n * sizeof *rest);
}
#endif
