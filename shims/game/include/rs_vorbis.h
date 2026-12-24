// Wwise's Vorbis decoder, native: every song and most of the game's own sounds go through it (src/ak_vorbis.c). One
// decoder for both games: Audiokinetic's is Xiph's Tremor (its low-memory branch), changed to floating point and to a
// packing of its own, and this is the same source changed in the same way, so the samples are the game's to the bit.
#ifndef RS_VORBIS_H
#define RS_VORBIS_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { RSV_CHANNELS = 6, RSV_BOOKS = 1024 };

// The tables, read from the game's own image: they are the same in both games.
typedef struct {
  const float *sincos0;  // 1026: the sine and the cosine of i/1024 of a quarter turn, i = 0 to 512
  const float *sincos1;  // 1024: of the places halfway between those
  const float *window;   // 128, 256, 512, 1024 and 2048: the rising half of the window of each block size
  const float *floor;    // 256: the floor curve's steps
  // A book of the game's library by its number: the packed book, how many bytes may be read there. NULL: no such book.
  const uint8_t *(*book)(unsigned id, size_t *size);
} rsv_tables;

typedef struct rsv_setup rsv_setup;  // what a sound's setup packet says: books, floors, residues, mappings, modes

// A setup packet read. NULL: not a sound setup (a book there isn't, a number out of its range, cut short).
rsv_setup *rsv_setup_new(const rsv_tables *t, const uint8_t *packet, size_t size, int channels, int short_bits,
                         int long_bits);
void rsv_setup_free(rsv_setup *s);

// The state of one sound between two calls: the game's vorbis_dsp_state, whose memory the pointers lead into.
typedef struct {
  int channels;
  int32_t out_begin, out_end;     // the decoded frames not handed out yet; out_begin -1: nothing decoded yet
  int32_t lW, W;                  // the block before, the block now: 0 short, 1 long
  uint16_t skip_begin, skip_end;  // frames to leave out at the start, and at the end
  float *work[RSV_CHANNELS];      // half a long block
  float *right[RSV_CHANNELS];     // a quarter: the right side of the block before, to lay over
} rsv_state;

// AkTremorInfo's numbers
enum { RSV_LAST_PACKET = 4 };                                      // status
enum { RSV_FAIL = 2, RSV_NO_MORE = 0x11, RSV_READY = 0x2d, RSV_NEEDED = 0x2e };  // code (AKRESULT)
typedef struct {
  uint32_t returned, code, status, consumed;
} rsv_result;

// DecodeVorbis: up to `frames` frames (16 bits, the channels side by side) out of the packets in data, each with its
// length before it. Nothing outside data[0..size) is read, whatever it says.
void rsv_decode(const rsv_setup *s, rsv_state *d, rsv_result *r, uint32_t max_packet, const uint8_t *data, uint32_t size,
                int last, int16_t *out, uint32_t frames);

void rsv_transform(const rsv_tables *t, int n, float *x);  // the inverse MDCT by itself, for the tests

#ifdef __cplusplus
}
#endif
#endif
