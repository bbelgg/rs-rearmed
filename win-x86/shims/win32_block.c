// The sound engine's block in Learn & Play, as RS_WWISE_BLOCK has it: 64 or 32 frames at a time in place of the game's
// own 128, for less guitar delay (docs/linux/DESIGN.md "Smaller blocks of the sound engine"; the Mac game's half is
// overrides/src/audio_ring.c and audio_conv.c). A trial, off by default.
//
// The block is a number in the engine here, which the game writes just before it starts the engine: 128, or 256 with
// Win32UltraLowLatencyMode=0 in its Rocksmith.ini. All of the engine goes by it, but for the convolution's responses,
// the cabinets, which are cut for 128 (rs_audio_block.h). So the number is written again as the engine starts, and with
// one below 128:
//   - the guitar's input, whose stream the game opens with a number of its own, 128 too, is opened with this one: it
//     would be given two or four blocks at a time, and all but the last heard later than they need to be;
//   - a convolution's Init, which asks the engine for its block and refuses any that isn't its response's, is told
//     that one;
//   - its ring of sums has room for the blocks between, for what is left of one, and for a count of its own, as the
//     plug-in's starts over too soon;
//   - a block goes through rs_conv_block.
// And the length of a fade is divided by the whole milliseconds of a block, of which 32 frames have none. So with 32
// the engine has 128's, and the edits wwise_block_32 make four blocks of each: a fade lasts as long as the game has it.
// The silent output, which the game has in place of its own while its window is in the background, divides the time
// gone by with the same number: a division by 0, and the end of the game. It has 128's too, and takes four blocks for
// each.
//
// The functions are the game's (win32.list `wrap`): the original runs in each, and alone without the switch.
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "rc_abi.h"
#include "rc_mid.h"
#include "rs_audio_host.h"
#include "win32_efd.h"
#include "win32_shims.h"
#define RS_AUDIO_BLOCK_CONVOLUTION
#include "rs_audio_block.h"

void RC_WFN(ak_init)(rc_ctx *c);
void RC_WFN(si_open)(rc_ctx *c);
void RC_WFN(ak_conv_init)(rc_ctx *c);
void RC_WFN(ak_conv_room)(rc_ctx *c);
void RC_WFN(ak_conv_clear)(rc_ctx *c);
void RC_WFN(ak_conv_block)(rc_ctx *c);
void RC_WFN(ak_effect_block)(rc_ctx *c);
void RC_WFN(ak_idle_needed)(rc_ctx *c);
void RC_FN(ak_fftr)(rc_ctx *c);
void RC_FN(ak_fftri)(rc_ctx *c);
void RC_FN(fft_complex_mac)(rc_ctx *c);

// The plug-in's convolution, as 0x1a03c00 reads it
typedef struct {
  uint32_t unknown, fft, ifft, gap1[2];
  uint32_t response[2];  // each one's spectra, one piece after the other
  uint32_t ring;         // a channel's sums, a spectrum for each block to come
  uint32_t at, gap2[3];
  uint32_t block, size;  // 128 and 256
  uint32_t gap3[5];
  uint32_t pieces, gap4;
  uint16_t bins, gap5;  // of a sum
  uint32_t gap6[2];
  uint32_t channels;
  uint32_t piece_bins;
} convolution;
_Static_assert(__builtin_offsetof(convolution, response) == 0x14 && __builtin_offsetof(convolution, ring) == 0x1c &&
               __builtin_offsetof(convolution, block) == 0x30 && __builtin_offsetof(convolution, pieces) == 0x4c &&
               __builtin_offsetof(convolution, bins) == 0x54 && __builtin_offsetof(convolution, channels) == 0x60 &&
               __builtin_offsetof(convolution, piece_bins) == 0x64, "the convolution's fields");

static uint32_t g_block;  // what the switch has asked for (0: nothing), from the engine's start

// Before the mods load, as the edits are fixed from then on
void w32_block_init(void) {
  if (rs_audio_block_wanted() == 32) rc_edit_enable("wwise_block_32");
}

// AK::SoundEngine::Init, cdecl int(settings, platform settings)
void RC_NFN(ak_init)(rc_ctx *c) {
  const uint32_t at = RC_ADDR(ak_block_frames), own = w32_rd32(at), ms = RC_ADDR(ak_block_ms);
  const char *v = getenv("RS_WWISE_BLOCK");
  uint32_t n = rs_audio_block_wanted();
  if (n == 32 && !rc_edit_is_on("wwise_block_32")) n = 64;
  if (n) {
    w32_wr32(at, n);
    g_block = n;
    rs_audio_log("the sound engine renders %u frames at a time (RS_WWISE_BLOCK; %u as the game has it)", n, own);
  } else if (v && *v && strcmp(v, "0")) {
    rs_audio_log("RS_WWISE_BLOCK=%s: no such block (128, 64, 32): the sound engine renders its own %u frames", v, own);
  }
  RC_WFN(ak_init)(c);
  if (n == 32) w32_wr32(ms, 128 / 48);
}

// How many blocks the silent output takes now, thiscall int(uint32_t *blocks), ret 4
void RC_FN(ak_idle_needed)(rc_ctx *c) {
  const uint32_t blocks = w32_rd32((uint32_t)c->r[4] + 4);
  if (g_block != 32) {
    RC_WFN(ak_idle_needed)(c);
    return;
  }
  w32_wr32((uint32_t)c->r[1] + RC_OFF(ak_idle_ms), 128 / 48);
  RC_WFN(ak_idle_needed)(c);
  w32_wr32(blocks, 4 * w32_rd32(blocks));
}

// SoundInputPortAudio::InputOn, the input's stream opened: the input's constructor has written its frames by now
void RC_NFN(si_open)(rc_ctx *c) {
  if (g_block) w32_wr32(RC_ADDR(guitar_input_frames), g_block);
  RC_WFN(si_open)(c);
}

// A convolution whose response is cut for whole blocks of the engine's own: how many of the engine's now in each (1: as
// the game has it)
static uint32_t steps_of(const convolution *v) {
  if (!g_block || v->block <= g_block || v->block % g_block || v->size != 2 * v->block || !v->pieces || !v->bins ||
      v->bins > v->block + 1u)
    return 1;
  return v->block / g_block;
}
// Its ring's room, in sums: one for each block to come, then the rest, `block` floats, and the count
static uint32_t room_of(const convolution *v, uint32_t steps) {
  const uint32_t sum = 8u * v->bins;
  return steps * v->pieces + (4u * v->block + 4u + sum - 1) / sum;
}

// The effect's context is asked for the engine's block, thiscall uint16_t(void): a convolution's Init asks once it has
// the response's header
static _Thread_local uint32_t t_starts;
void RC_FN(ak_effect_block)(rc_ctx *c) {
  const convolution *v = t_starts ? RC32_H(t_starts) : NULL;
  if (v && steps_of(v) > 1)
    w32_guest_ret(c, v->block, 0);
  else
    RC_WFN(ak_effect_block)(c);
}
// thiscall int(memory, the effect's context, format, the engine's), ret 0x10
void RC_FN(ak_conv_init)(rc_ctx *c) {
  const uint32_t before = t_starts, self = (uint32_t)c->r[1];
  t_starts = g_block ? self : 0;
  RC_WFN(ak_conv_init)(c);
  t_starts = before;
  static _Atomic int said;
  const convolution *v = RC32_H(self);
  const uint32_t steps = g_block && c->r[0] == 1 ? steps_of(v) : 1;
  if (steps > 1 && !atomic_exchange(&said, 1))
    rs_audio_log("cabinets: pieces of %u frames, %u of them here, in blocks of %u", v->block, v->pieces, g_block);
  else if (g_block && c->r[0] != 1)
    rs_audio_log("a cabinet is left out: its effect doesn't start (%u)", (uint32_t)c->r[0]);
}

// Its ring made (thiscall int(memory, channels), ret 8) and cleared (thiscall void(void)): with the room it needs here
static void with_room(rc_ctx *c, rc_fn own) {
  convolution *v = RC32_H((uint32_t)c->r[1]);
  const uint32_t steps = steps_of(v), pieces = v->pieces;
  if (steps > 1) v->pieces = room_of(v, steps);
  own(c);
  v->pieces = pieces;
}
void RC_FN(ak_conv_room)(rc_ctx *c) { with_room(c, RC_WFN(ak_conv_room)); }
void RC_FN(ak_conv_clear)(rc_ctx *c) { with_room(c, RC_WFN(ak_conv_clear)); }

// --- a block ---
typedef struct { rc_ctx *c; uint32_t self; } caller;
static void game(const rs_conv *v, rc_fn f, uint32_t self, const uint32_t *a, uint32_t n) {
  rc_ctx *c = ((const caller *)v->user)->c;
  const uint64_t sp = c->r[4];
  const uint32_t to = (uint32_t)sp - 4 * n - 4;
  memcpy(RC32_H(to + 4), a, 4 * n);
  w32_wr32(to, 0);
  c->r[4] = to, c->r[1] = self;
  f(c);
  c->r[4] = sp;
}
static void rs_conv_to(const rs_conv *v, const float *time, float *freq) {
  const uint32_t self = ((const caller *)v->user)->self;
  game(v, RC_FN(ak_fftr), 0, (uint32_t[]){((convolution *)RC32_H(self))->fft, RC32_G(time), RC32_G(freq)}, 3);
}
static void rs_conv_back(const rs_conv *v, const float *freq, float *time) {
  const uint32_t self = ((const caller *)v->user)->self;
  game(v, RC_FN(ak_fftri), 0, (uint32_t[]){((convolution *)RC32_H(self))->ifft, RC32_G(freq), RC32_G(time)}, 3);
}
static void rs_conv_add(const rs_conv *v, float *sum, const float *freq, const float *piece, uint32_t bins) {
  game(v, RC_FN(fft_complex_mac), ((const caller *)v->user)->self,
       (uint32_t[]){RC32_G(sum), RC32_G(freq), RC32_G(piece), bins}, 4);
}

// thiscall void(float *io, frames, float *time, float *freq, 0, channel, response), ret 0x1c
void RC_NFN(ak_conv_block)(rc_ctx *c) {
  const uint32_t self = (uint32_t)c->r[1];
  const convolution *v = RC32_H(self);
  const uint32_t steps = steps_of(v);
  if (steps < 2) {
    RC_WFN(ak_conv_block)(c);
    return;
  }
  uint32_t a[7];
  memcpy(a, RC32_H((uint32_t)c->r[4] + 4), sizeof a);
  caller who = {c, self};
  const rs_conv r = {v->block, v->size, v->pieces, v->bins, RC32_H(v->piece_bins), RC32_H(v->response[a[6]]),
                     RC32_H(w32_rd32(v->ring + 4 * a[5])), &who};
  uint32_t *count = (uint32_t *)(r.ring + (size_t)(steps * r.pieces) * 2u * r.bins + r.block);
  rs_conv_block(&r, *count, RC32_H(a[0]), a[1] < g_block ? a[1] : g_block, g_block, RC32_H(a[2]), RC32_H(a[3]));
  *count = (*count + 1) % (steps * r.pieces);
  w32_guest_ret(c, (uint32_t)c->r[0], 28);
}
