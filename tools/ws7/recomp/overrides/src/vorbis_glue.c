// Override module `vorbis`: Wwise's Vorbis decoder in the Mac game, by the one both games share (shims/game:
// rs_vorbis.h; its doors and the engine's structures rs_vorbis_game.h). The samples are the game's own to the bit.
#include <stddef.h>

#include "rc_ov.h"
#define RSV_PTR uint64_t
#define RSV_AT(p) ((void *)(uintptr_t)(p))
#include "rs_vorbis_game.h"

static void *at(uint64_t vmaddr) { return (void *)(uintptr_t)RC_A(vmaddr); }

// The books are packed one after another in the image, 874 bytes the longest.
static const uint8_t *book(unsigned id, size_t *size) {
  if (id >= RC_OFF(ak_vorbis_codebook_count)) return NULL;
  *size = 874;
  return ((const uint8_t *const *)at(RC_ADDR(ak_vorbis_codebooks)))[id];
}
static void rsv_game_tables(rsv_tables *t) {
  t->window = at(RC_ADDR(vorbis_windows));
  t->floor = at(RC_ADDR(vorbis_floor_steps));
  t->book = book;
  t->sincos1 = at(RC_ADDR(vorbis_sincos1));
  t->sincos0 = at(RC_ADDR(vorbis_sincos0));
}

void RC_FN(vorbis_setup)(rc_ctx *c) {
  OV_ARGS_OF(vorbis_setup, a, c);
  uint64_t codebook = OV_U64(a);
  int channels = OV_I32(a);
  uint64_t packet = OV_U64(a);
  OV_RET_I32(c, rsv_game_setup(codebook, channels, packet) ? 0 : -133);  // OV_EBADHEADER: the engine gives the sound up
}

void RC_FN(vorbis_release)(rc_ctx *c) {
  OV_ARGS_OF(vorbis_release, a, c);
  uint64_t books = OV_U64(a), *from;
  rsv_game_state *d = OV_PTR(a, rsv_game_state);
  rsv_game_codebook *k = rsv_game_find(books, d, &from);
  if (k && --k->users <= 0) {
    uint64_t pool = *(uint32_t *)at(RC_ADDR(ak_lengine_pool));
    *from = k->next;
    ((rsv_game_codebooks *)books)->count--;
    if (k->memory) {
      rsv_keep(k->memory, NULL);
      OV_GUEST(ak_free, pool, k->memory);
    }
    OV_GUEST(ak_free, pool, (uint64_t)(uintptr_t)k);
  }
  ov_ret_void(c);
}

void RC_FN(vorbis_decode)(rc_ctx *c) {
  OV_ARGS_OF(vorbis_decode, a, c);
  rsv_game_state *g = OV_PTR(a, rsv_game_state);
  uint16_t max_packet = (uint16_t)OV_U32(a);
  const uint8_t *data = OV_PTR(a, uint8_t);
  int16_t *out = OV_PTR(a, int16_t);
  if (!rsv_game_decode(g, max_packet, data, out)) g->result.returned = 0, g->result.code = RSV_FAIL;
  ov_ret_void(c);
}
