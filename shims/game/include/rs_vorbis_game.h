// Wwise's Vorbis decoder (rs_vorbis.h) behind the three functions the sound engine calls it by, with the engine's own
// structures: the same ones in both games but for a pointer's size. Included by one file of each: the Mac game's
// (tools/ws7/recomp/overrides/src/vorbis_glue.c, 64-bit) and Learn & Play's (win-x86/shims/win32_vorbis.c, 32-bit),
// which define before it
//   RSV_PTR      the game's pointer, uint64_t or uint32_t
//   RSV_AT(p)    where that is here
//
// The three: a sound's setup packet read into a codebook (vorbis_setup), which every sound with the same setup shares
// and counts; the count going down (vorbis_release), the last one's memory given back; and packets decoded
// (vorbis_decode). The native setup is kept here beside the game's codebook, by its address.
#ifndef RS_VORBIS_GAME_H
#define RS_VORBIS_GAME_H
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "rs_vorbis.h"

typedef struct {  // oggpack_buffer: the bit of the byte at data, and how many bytes from there
  int32_t bit;
  RSV_PTR data;
  int32_t left;
} rsv_game_bits;
typedef struct {  // AkVorbisSourceState: AkTremorInfo with vorbis_dsp_state, then the file's own words
  rsv_result result;
  struct {
    rsv_game_bits packet;
    int32_t channels;
    RSV_PTR codebook;
    RSV_PTR work[RSV_CHANNELS], right[RSV_CHANNELS];
    int32_t out_begin, out_end, lW, W;
    uint16_t skip_begin, skip_end;
  } dsp;
  uint32_t unknown[sizeof(RSV_PTR) / 4];
  uint32_t mask, frames, size;  // the channels; what is asked for; how much there is
  uint8_t last;                 // and no more after it
  uint32_t chunk[6], memory[2], key;
  uint8_t short_bits, long_bits;
} rsv_game_state;
_Static_assert(offsetof(rsv_game_state, dsp.out_begin) == (sizeof(RSV_PTR) == 8 ? 0x98 : 0x54) &&
                   offsetof(rsv_game_state, mask) == (sizeof(RSV_PTR) == 8 ? 0xb8 : 0x6c) &&
                   offsetof(rsv_game_state, key) == (sizeof(RSV_PTR) == 8 ? 0xe8 : 0x9c),
               "AkVorbisSourceState, as the game has it");

typedef struct {  // a codebook in AkVorbisCodebookMgr's 31 lists
  uint32_t key;
  RSV_PTR next, memory, at;  // memory: the codec_setup_info at its start
  uint32_t used, size;
  int32_t users;
} rsv_game_codebook;
typedef struct {
  RSV_PTR list[31];
  uint32_t count;
} rsv_game_codebooks;

static rsv_tables rsv_t;  // the glue's to fill in (rsv_game_tables)
static void rsv_game_tables(rsv_tables *t);

// The setups there are. A few dozen: a sound that plays has one, and most share theirs.
static struct {
  RSV_PTR codebook;
  rsv_setup *setup;
} *rsv_kept;
static size_t rsv_nkept, rsv_room;
static pthread_mutex_t rsv_lock = PTHREAD_MUTEX_INITIALIZER;

// The setup kept for a codebook is this one from now on; NULL: none.
static int rsv_keep(RSV_PTR codebook, rsv_setup *setup) {
  int ok = 1;
  size_t i = 0;
  pthread_mutex_lock(&rsv_lock);
  while (i < rsv_nkept && rsv_kept[i].codebook != codebook) i++;
  if (i < rsv_nkept) {
    rsv_setup_free(rsv_kept[i].setup);
    if (!setup)
      rsv_kept[i] = rsv_kept[--rsv_nkept];
    else
      rsv_kept[i].setup = setup;
  } else if (setup) {
    if (rsv_nkept == rsv_room) {
      void *more = realloc(rsv_kept, (rsv_room + 64) * sizeof *rsv_kept);
      if (more) rsv_kept = more, rsv_room += 64;
      ok = more != NULL;
    }
    if (ok) rsv_kept[rsv_nkept].codebook = codebook, rsv_kept[rsv_nkept++].setup = setup;
  }
  pthread_mutex_unlock(&rsv_lock);
  return ok;
}
static const rsv_setup *rsv_of(RSV_PTR codebook) {
  const rsv_setup *s = NULL;
  pthread_mutex_lock(&rsv_lock);
  for (size_t i = 0; i < rsv_nkept && !s; i++)
    if (rsv_kept[i].codebook == codebook) s = rsv_kept[i].setup;
  pthread_mutex_unlock(&rsv_lock);
  return s;
}

// vorbis_unpack_books(codec_setup_info *, channels, oggpack_buffer *, ...): 1 when the packet is read and kept, 0 when
// it is no sound setup. The codec_setup_info has its two block sizes already.
static int rsv_game_setup(RSV_PTR codebook, int channels, RSV_PTR packet) {
  const int32_t *block = (const int32_t *)RSV_AT(codebook);
  rsv_game_bits b;
  memcpy(&b, RSV_AT(packet), sizeof b);
  if (block[0] <= 0 || block[1] <= 0 || b.bit || b.left <= 0) return 0;
  if (!rsv_t.sincos0) rsv_game_tables(&rsv_t);
  rsv_setup *s = rsv_setup_new(&rsv_t, RSV_AT(b.data), (size_t)b.left, channels, __builtin_ctz((unsigned)block[0]),
                               __builtin_ctz((unsigned)block[1]));
  if (s && !rsv_keep(codebook, s)) {
    rsv_setup_free(s);
    s = NULL;
  }
  return s != NULL;
}

// The codebook of a sound that ends, and the pointer to it in its list; NULL: there is none.
static inline rsv_game_codebook *rsv_game_find(RSV_PTR books, const rsv_game_state *d, RSV_PTR **from) {
  rsv_game_codebooks *m = (rsv_game_codebooks *)RSV_AT(books);
  for (*from = &m->list[d->key % 31]; **from; *from = &((rsv_game_codebook *)RSV_AT(**from))->next) {
    rsv_game_codebook *k = (rsv_game_codebook *)RSV_AT(**from);
    if (k->key == d->key) return k;
  }
  return NULL;
}

// DecodeVorbis(AkTremorInfo *, max_packet, data, out). 0: a codebook not of this decoder's
static inline void rsv_game_in(const rsv_game_state *g, rsv_state *d) {
  d->channels = g->dsp.channels;
  d->out_begin = g->dsp.out_begin, d->out_end = g->dsp.out_end;
  d->lW = g->dsp.lW, d->W = g->dsp.W;
  d->skip_begin = g->dsp.skip_begin, d->skip_end = g->dsp.skip_end;
  for (int c = 0; c < g->dsp.channels && c < RSV_CHANNELS; c++)
    d->work[c] = (float *)RSV_AT(g->dsp.work[c]), d->right[c] = (float *)RSV_AT(g->dsp.right[c]);
}
static inline void rsv_game_out(rsv_game_state *g, const rsv_state *d) {
  g->dsp.out_begin = d->out_begin, g->dsp.out_end = d->out_end;
  g->dsp.lW = d->lW, g->dsp.W = d->W;
  g->dsp.skip_begin = d->skip_begin, g->dsp.skip_end = d->skip_end;
}
static int rsv_game_decode(rsv_game_state *g, uint32_t max_packet, const uint8_t *data, int16_t *out) {
  const rsv_setup *s = rsv_of(g->dsp.codebook);
  rsv_state d;
  if (!s) return 0;
  rsv_game_in(g, &d);
  rsv_decode(s, &d, &g->result, max_packet, data, g->size, g->last != 0, out, g->frames);
  rsv_game_out(g, &d);
  return 1;
}
#endif
