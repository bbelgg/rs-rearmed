// Wwise's Vorbis decoder in Learn & Play, by the one both games share (shims/game: rs_vorbis.h; its doors and the
// engine's structures rs_vorbis_game.h). Every song goes through it, and most of the game's own sounds: translated it
// took five times as long. The samples are the game's own to the bit.
//
// LP_NATIVE_VORBIS=0: the game's own, translated. =check: both, on two copies of a sound's state; what they give is
// compared, and the game's own is what is heard. The Mac, iOS and iPadOS have the game's own for now
// (docs/windows/details/PLAN.md).
#include <stddef.h>
#include <stdio.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

void RC_WFN(vorbis_setup)(rc_ctx *c);
void RC_WFN(vorbis_release)(rc_ctx *c);
void RC_WFN(vorbis_decode)(rc_ctx *c);

#ifndef LP_VORBIS  // (a build without the decoder)
void RC_FN(vorbis_setup)(rc_ctx *c) { RC_WFN(vorbis_setup)(c); }
void RC_FN(vorbis_release)(rc_ctx *c) { RC_WFN(vorbis_release)(c); }
void RC_FN(vorbis_decode)(rc_ctx *c) { RC_WFN(vorbis_decode)(c); }
#else
#define RSV_PTR uint32_t
#define RSV_AT(p) RC32_H(p)
#include "rs_vorbis_game.h"

w32_native w32_native_vorbis = {.name = "LP_NATIVE_VORBIS", .what = "Vorbis decoder", .mode = -1, .original = RC_WFN(vorbis_decode)};
static inline int mode(void) { return w32_native_mode(&w32_native_vorbis, 1); }

static const uint8_t *book(unsigned id, size_t *size) {  // packed one after another, 874 bytes the longest
  if (id >= RC_OFF(ak_vorbis_codebook_count)) return NULL;
  *size = 874;
  return RC32_H(w32_rd32(RC_ADDR(ak_vorbis_codebooks) + 4 * id));
}
static void rsv_game_tables(rsv_tables *t) {
  t->window = RC32_H(RC_ADDR(vorbis_windows));
  t->floor = RC32_H(RC_ADDR(vorbis_floor_steps));
  t->book = book;
  t->sincos1 = RC32_H(RC_ADDR(vorbis_sincos1));
  t->sincos0 = RC32_H(RC_ADDR(vorbis_sincos0));
}

// cdecl int (codec_setup_info *, int channels, oggpack_buffer *, CAkVorbisAllocator *)
void RC_FN(vorbis_setup)(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4], a[3];
  memcpy(a, RC32_H(sp + 4), sizeof a);
  int m = mode(), ok = m && rsv_game_setup(a[0], (int)a[1], a[2]);
  if (m == W32_NATIVE) {
    w32_guest_ret(c, ok ? 0 : (uint32_t)-133, 0);  // OV_EBADHEADER: the engine gives the sound up
    return;
  }
  RC_WFN(vorbis_setup)(c);
  if (m == W32_BOTH) w32_native_checked(&w32_native_vorbis, "a setup's answer", ok == !(uint32_t)c->r[0]);
}

// thiscall void (AkVorbisCodebookMgr *, AkVorbisSourceState *)
void RC_FN(vorbis_release)(rc_ctx *c) {
  if (mode() != W32_GAMES_OWN) {
    uint32_t *from;
    const rsv_game_codebook *k = rsv_game_find((uint32_t)c->r[1], RC32_H(w32_rd32((uint32_t)c->r[4] + 4)), &from);
    if (k && k->users <= 1 && k->memory) rsv_keep(k->memory, NULL);
  }
  RC_WFN(vorbis_release)(c);
}

// The native one on a copy of the state and its buffers, the game's on the state itself
static void both(rc_ctx *c, rsv_game_state *g, const uint32_t *a) {
  static _Thread_local float *buf;
  static _Thread_local int16_t *pcm;
  const rsv_setup *s = rsv_of(g->dsp.codebook);
  const int32_t *block = RC32_H(g->dsp.codebook);
  const size_t half = (size_t)(block[1] >> 1), each = half + half / 2, bytes = (size_t)g->frames * (size_t)g->dsp.channels * 2;
  rsv_game_state had = *g;
  rsv_state d;
  if (!buf) buf = malloc(RSV_CHANNELS * 3 * 2048 * sizeof *buf);
  pcm = realloc(pcm, bytes + 2);
  int ran = s && buf && pcm && g->dsp.channels >= 1 && g->dsp.channels <= RSV_CHANNELS && half <= 2048;
  if (ran) {
    rsv_game_in(g, &d);
    for (int i = 0; i < g->dsp.channels; i++) {
      memcpy(buf + (size_t)i * each, d.work[i], half * 4), memcpy(buf + (size_t)i * each + half, d.right[i], half * 2);
      d.work[i] = buf + (size_t)i * each, d.right[i] = d.work[i] + half;
    }
    rsv_decode(s, &d, &had.result, a[1] & 0xffff, RC32_H(a[2]), g->size, g->last != 0, pcm, g->frames);
  }
  RC_WFN(vorbis_decode)(c);
  const char *apart = NULL;
  if (!s)
    apart = "a sound without a setup";
  else if (!ran)
    return;
  else if (memcmp(&g->result, &had.result, sizeof had.result))
    apart = "what it says";
  else if (memcmp(RC32_H(a[3]), pcm, (size_t)g->result.returned * (size_t)g->dsp.channels * 2))
    apart = "a sample";
  else if (g->dsp.out_begin != d.out_begin || g->dsp.out_end != d.out_end || g->dsp.W != d.W || g->dsp.lW != d.lW ||
           g->dsp.skip_begin != d.skip_begin)
    apart = "the state";
  w32_native_checked(&w32_native_vorbis, apart, !apart);
}

// cdecl void (AkTremorInfo *, uint16_t max_packet, uint8_t *data, int16_t *out)
void RC_FN(vorbis_decode)(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4], a[4];
  memcpy(a, RC32_H(sp + 4), sizeof a);
  rsv_game_state *g = RC32_H(a[0]);
  int m = mode();
  if (m != W32_NATIVE) {
    if (m == W32_BOTH)
      both(c, g, a);
    else
      RC_WFN(vorbis_decode)(c);
    return;
  }
  w32_fence_read();
  if (!rsv_game_decode(g, a[1] & 0xffff, RC32_H(a[2]), RC32_H(a[3]))) g->result.returned = 0, g->result.code = RSV_FAIL;
  w32_fence_write();
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}
#endif
