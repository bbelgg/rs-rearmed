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

static int mode_ = -1;  // 0 the game's own, 1 native, 2 both, compared
static uint64_t n_calls, n_bad;
static int mode(void) {
  if (mode_ < 0) {
    const char *e = getenv("LP_NATIVE_VORBIS");
    mode_ = !e || !*e ? 1 : !strcmp(e, "0") ? 0 : !strcmp(e, "check") ? 2 : 1;
    if (mode_ != 1)
      fprintf(stderr, "lp: the sound engine's Vorbis decoder runs translated%s (LP_NATIVE_VORBIS=%s)\n",
              mode_ ? ", checked" : "", e);
  }
  return mode_;
}
static void differs(const char *what) {
  if (n_bad++ < 20) fprintf(stderr, "lp: native Vorbis: call %llu: %s not the game's\n", (unsigned long long)n_calls, what);
}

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
  if (m == 1) {
    w32_guest_ret(c, ok ? 0 : (uint32_t)-133, 0);  // OV_EBADHEADER: the engine gives the sound up
    return;
  }
  RC_WFN(vorbis_setup)(c);
  if (m && ok != !(uint32_t)c->r[0]) differs("a setup's answer");
}

// thiscall void (AkVorbisCodebookMgr *, AkVorbisSourceState *)
void RC_FN(vorbis_release)(rc_ctx *c) {
  if (mode()) {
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
  n_calls++;
  if (!s) differs("a sound without a setup");
  if (!ran) return;
  if (memcmp(&g->result, &had.result, sizeof had.result))
    differs("what it says");
  else if (memcmp(RC32_H(a[3]), pcm, (size_t)g->result.returned * (size_t)g->dsp.channels * 2))
    differs("a sample");
  else if (g->dsp.out_begin != d.out_begin || g->dsp.out_end != d.out_end || g->dsp.W != d.W || g->dsp.lW != d.lW ||
           g->dsp.skip_begin != d.skip_begin)
    differs("the state");
  if (n_calls >= 1024 && !(n_calls & (n_calls - 1)))
    fprintf(stderr, "lp: native Vorbis: %llu calls, %llu different\n", (unsigned long long)n_calls, (unsigned long long)n_bad);
}

// cdecl void (AkTremorInfo *, uint16_t max_packet, uint8_t *data, int16_t *out)
void RC_FN(vorbis_decode)(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4], a[4];
  memcpy(a, RC32_H(sp + 4), sizeof a);
  rsv_game_state *g = RC32_H(a[0]);
  if (mode() != 1) {
    if (mode())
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
