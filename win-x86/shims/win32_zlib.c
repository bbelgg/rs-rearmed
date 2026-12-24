// The game's zlib (1.2.7, for everything but its online side, which has a copy of its own) by the host's: on Linux
// zlib-ng (linux/zlib/build-zlib-ng.sh), the one the Mac game's Linux program has for that game's zlib, on the Mac and
// iOS the system's libz (as the Mac game's override of its zlib uses). Its output is another zlib stream than the
// game's zlib makes of the same data, and either one's inflate reads both.
//
// compress2, for the profile's save: the game's own, translated, at level 9, with deflate's longest_match hot, was
// about 40% of that pause (docs/windows/DESIGN.md#libraries). At level 5 at most: of a profile's 1.6 MB of text
// zlib-ng makes the same 249 KB at 5 as at the 9 the game asks for, in half the time. (Classic zlib 1.3.1 makes made-up
// text like it 3 to 23% larger at 5 than at 9, in a quarter of the time or less; the Mac's and iOS's libz are not
// measured.) The translated one (its W_, win32.list `wrap`) runs when the native one can't do it (a destination the
// host's zlib finds too small).
//
// The inflate side, on Linux: uncompress, which reads the archives' blocks, the songs' files and the profile;
// inflateInit_, inflate, inflateReset and inflateEnd, which Scaleform (its films) and libpng call; and crc32, libpng's.
// They are all the ways in there are. The answers are the game's zlib's, and what it leaves in the game's memory: the
// stream's fields after each call, a message as a string of the game's, and in uncompress a length that an error
// leaves as it was. The state is the host's, with a word for the game in the stream's `state`: nothing of the game's
// looks at it, and its zalloc and zfree are not called.
//
// LP_NATIVE_ZLIB=0: the game's own, all of it. =check: the inflate side twice, compared (win32_native.h; a stream is
// followed by one of the host's beside it).
//
// Image VAs: compress2 0x19b0840 (its one caller is the profile save, 0x134ecd7, which passes 9), uncompress 0x19b0790,
// inflateInit_ 0x19b0b00, inflate 0x19b0c40, inflateReset 0x19b0980, inflateEnd 0x19b2170, crc32 0x19b2480: cdecl, with
// zlib's own prototypes, uLong 32 bits.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

void RC_WFN(compress2)(rc_ctx *c);

static int native = -1;

void RC_FN(compress2)(rc_ctx *c) {
  if (native < 0) {
    const char *off = getenv("LP_NATIVE_ZLIB");
    native = !(off && !strcmp(off, "0"));
    if (!native) fprintf(stderr, "lp: the profile's compression runs translated (LP_NATIVE_ZLIB=0)\n");
  }
  if (!native) {
    RC_WFN(compress2)(c);
    return;
  }
  uint32_t sp = (uint32_t)c->r[4], a[5], dl32;
  memcpy(a, RC32_H(sp + 4), sizeof a);  // dest, destLen, source, sourceLen, level
  memcpy(&dl32, RC32_H(a[1]), 4);
  uLongf dl = dl32;
  w32_fence_write();
  int r = compress2(RC32_H(a[0]), &dl, RC32_H(a[2]), a[3], (int)a[4] > 5 ? 5 : (int)a[4]);
  w32_fence_read();
  if (r == Z_BUF_ERROR) {  // dest sized by the game's own compressBound, which another zlib's output may pass
    RC_WFN(compress2)(c);
    return;
  }
  if (r == Z_OK) {
    dl32 = (uint32_t)dl;
    memcpy(RC32_H(a[1]), &dl32, 4);
  }
  w32_guest_ret(c, (uint32_t)r, 0);
}

// --- the inflate side -------------------------------------------------------------------------------------------
W32_OWN(uncompress);
W32_OWN(crc32);
W32_OWN(inflateInit_);
W32_OWN(inflate);
W32_OWN(inflateReset);
W32_OWN(inflateEnd);
w32_native w32_native_inflate = {.name = "LP_NATIVE_ZLIB", .what = "zlib (inflate)", .mode = -1, .original = RC_WFN(inflate)};
#define MODE(name) w32_native_mode(&w32_native_inflate, RC_WFN_##name != 0)

static inline uint32_t stack(rc_ctx *c, int k) { return w32_rd32((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }  // argument k
static inline void *host(uint32_t g) { return g ? RC32_H(g) : NULL; }

// The game's z_stream, 14 words
typedef struct {
  uint32_t next_in, avail_in, total_in, next_out, avail_out, total_out, msg, state, zalloc, zfree, opaque;
  int32_t data_type;
  uint32_t adler, reserved;
} stream32;
_Static_assert(sizeof(stream32) == 0x38, "the size the game gives inflateInit_");

// What the stream's `state` names: a small block of the game's memory with the host's stream in it
#define STATE_MAGIC 0x5a4e4731u
typedef struct {
  uint64_t zs;
  uint32_t magic, zero;
} state32;
static uint32_t state_new(z_stream *zs) {
  uint32_t g = w32_galloc(sizeof(state32));
  if (g) *(state32 *)RC32_H(g) = (state32){(uint64_t)(uintptr_t)zs, STATE_MAGIC, 0};
  return g;
}
static z_stream *state_of(const stream32 *s) {
  const state32 *t = host(s ? s->state : 0);
  return t && t->magic == STATE_MAGIC ? (z_stream *)(uintptr_t)t->zs : NULL;
}

// inflateInit_'s checks, and the host's stream: Z_OK or the error the game's gives
static int init(const char *version, uint32_t size, z_stream **zs) {
  *zs = NULL;
  if (!version || version[0] != '1' || size != sizeof(stream32)) return Z_VERSION_ERROR;
  if (!(*zs = calloc(1, sizeof **zs))) return Z_MEM_ERROR;
  int r = inflateInit(*zs);
  if (r != Z_OK) free(*zs), *zs = NULL;
  return r;
}
static void end(z_stream *zs) {
  inflateEnd(zs);
  free(zs);
}
// One call of inflate on the game's stream, its output at `out` (the game's own place for it, or a check's)
static int step(z_stream *zs, stream32 *s, uint8_t *out, int flush) {
  if (!out || (!s->next_in && s->avail_in)) return Z_STREAM_ERROR;
  zs->next_in = host(s->next_in);
  zs->avail_in = s->avail_in;
  zs->next_out = out;
  zs->avail_out = s->avail_out;
  uLong sum = zs->adler;
  int r = inflate(zs, flush);
  uint32_t in = s->avail_in - zs->avail_in, made = s->avail_out - zs->avail_out;
  s->next_in += in, s->avail_in -= in;
  if (r != Z_NEED_DICT) s->total_in += in;  // (which zlib returns before it counts)
  s->next_out += made, s->avail_out -= made, s->total_out += made;
  s->msg = zs->msg ? w32_gstr(zs->msg) : 0;
  s->data_type = zs->data_type;
  if (r != Z_DATA_ERROR || zs->adler != sum) s->adler = (uint32_t)zs->adler;
  else if (made) s->adler = (uint32_t)adler32(s->adler, out, made);  // (zlib-ng leaves out what came before the error)
  return r;
}

// As the game's uncompress, zlib 1.2.7's: a newer one sets the length after an error too. (A dest of 0, which the
// song's loader has when a damaged file asks for more memory than there is, is an error, as it was.)
static int whole(uint8_t *dest, uint32_t *dest_len, const uint8_t *source, uint32_t n) {
  z_stream zs = {0};
  zs.next_in = (Bytef *)source, zs.avail_in = n, zs.next_out = dest, zs.avail_out = *dest_len;
  int r = inflateInit(&zs);
  if (r != Z_OK) return r;
  r = inflate(&zs, Z_FINISH);
  uint32_t made = *dest_len - zs.avail_out, left = zs.avail_in;
  int e = inflateEnd(&zs);
  if (r != Z_STREAM_END) return r == Z_NEED_DICT || (r == Z_BUF_ERROR && !left) ? Z_DATA_ERROR : r;
  *dest_len = made;
  return e;
}

void RC_FN(uncompress)(rc_ctx *c) {
  int m = MODE(uncompress);
  if (m == W32_GAMES_OWN) {
    RC_WFN(uncompress)(c);
    return;
  }
  const uint32_t dest = stack(c, 0), dest_len = stack(c, 1), source = stack(c, 2), n = stack(c, 3);
  uint32_t len = w32_rd32(dest_len);
  if (m == W32_NATIVE) {
    w32_fence_write();
    int r = whole(host(dest), &len, host(source), n);
    w32_fence_read();
    if (r == Z_OK) w32_wr32(dest_len, len);
    w32_guest_ret(c, (uint32_t)r, 0);
    return;
  }
  uint8_t *mine = malloc((size_t)len + 1);
  int r = whole(dest ? mine : NULL, &len, host(source), n);
  RC_WFN(uncompress)(c);
  w32_native_checked(&w32_native_inflate, "uncompress", r == (int32_t)c->r[0] && (r != Z_OK || (len == w32_rd32(dest_len) &&
                                                                                     !memcmp(mine, RC32_H(dest), len))));
  free(mine);
}

void RC_FN(crc32)(rc_ctx *c) {
  int m = MODE(crc32);
  uint32_t r = 0;
  if (m != W32_GAMES_OWN) {
    w32_fence_read();
    r = (uint32_t)crc32(stack(c, 0), host(stack(c, 1)), stack(c, 2));
  }
  if (m == W32_NATIVE) {
    w32_guest_ret(c, r, 0);
    return;
  }
  RC_WFN(crc32)(c);
  if (m == W32_BOTH) w32_native_checked(&w32_native_inflate, "crc32", r == (uint32_t)c->r[0]);
}

// --- check: the game's streams, each with one of the host's that is given the same
typedef struct beside {
  struct beside *next;
  uint32_t state;  // the game's own state: which stream it is
  z_stream *zs;
} beside;
static beside *besides;
static pthread_mutex_t beside_mu = PTHREAD_MUTEX_INITIALIZER;
static z_stream *beside_of(uint32_t state) {
  pthread_mutex_lock(&beside_mu);
  beside *b = besides;
  while (b && b->state != state) b = b->next;
  pthread_mutex_unlock(&beside_mu);
  return b ? b->zs : NULL;
}
static void beside_new(uint32_t state, z_stream *zs) {
  beside *b = malloc(sizeof *b);
  pthread_mutex_lock(&beside_mu);
  *b = (beside){besides, state, zs};
  besides = b;
  pthread_mutex_unlock(&beside_mu);
}
static void beside_end(uint32_t state) {
  pthread_mutex_lock(&beside_mu);
  beside **p = &besides, *b;
  while (*p && (*p)->state != state) p = &(*p)->next;
  if ((b = *p)) *p = b->next;
  pthread_mutex_unlock(&beside_mu);
  if (!b) return;
  end(b->zs);
  free(b);
}
// (data_type is not compared: inflate keeps there how far into a block it is, for a use the game doesn't make of it)
static int same_stream(const stream32 *a, const stream32 *b) {
  return a->next_in == b->next_in && a->avail_in == b->avail_in && a->total_in == b->total_in && a->next_out == b->next_out &&
         a->avail_out == b->avail_out && a->total_out == b->total_out && a->adler == b->adler && !a->msg == !b->msg &&
         (!a->msg || !strcmp(RC32_H(a->msg), RC32_H(b->msg)));
}

void RC_FN(inflateInit_)(rc_ctx *c) {
  int m = MODE(inflateInit_);
  if (m == W32_GAMES_OWN) {
    RC_WFN(inflateInit_)(c);
    return;
  }
  stream32 *s = host(stack(c, 0));
  z_stream *zs;
  int r = init(host(stack(c, 1)), stack(c, 2), &zs);
  if (r == Z_OK && !s) r = Z_STREAM_ERROR, end(zs), zs = NULL;
  if (m == W32_NATIVE) {
    if (zs && !(s->state = state_new(zs))) r = Z_MEM_ERROR, end(zs), zs = NULL;
    if (s && r != Z_VERSION_ERROR) s->msg = 0;
    if (zs) s->total_in = s->total_out = 0, s->adler = 1;
    w32_guest_ret(c, (uint32_t)r, 0);
    return;
  }
  RC_WFN(inflateInit_)(c);
  w32_native_checked(&w32_native_inflate, "inflateInit", r == (int32_t)c->r[0]);
  if (zs && !(uint32_t)c->r[0]) beside_new(s->state, zs);
  else if (zs) end(zs);
}

void RC_FN(inflate)(rc_ctx *c) {
  int m = MODE(inflate);
  stream32 *s = host(stack(c, 0));
  int flush = (int)stack(c, 1);
  if (m == W32_NATIVE) {
    z_stream *zs = state_of(s);
    w32_fence_write();
    int r = zs ? step(zs, s, host(s->next_out), flush) : Z_STREAM_ERROR;
    w32_fence_read();
    w32_guest_ret(c, (uint32_t)r, 0);
    return;
  }
  z_stream *zs = m == W32_BOTH && s ? beside_of(s->state) : NULL;
  if (!zs) {
    RC_WFN(inflate)(c);
    return;
  }
  stream32 t = *s;
  uint32_t out = s->next_out, state = s->state;
  uint8_t *mine = malloc((size_t)s->avail_out + 1);
  int r = step(zs, &t, out ? mine : NULL, flush);
  RC_WFN(inflate)(c);
  int same = r == (int32_t)c->r[0] && same_stream(&t, s) && !memcmp(mine, host(out), t.next_out - out);
  w32_native_checked(&w32_native_inflate, "inflate", same);
  if (!same) beside_end(state);
  free(mine);
}

void RC_FN(inflateReset)(rc_ctx *c) {
  int m = MODE(inflateReset);
  stream32 *s = host(stack(c, 0));
  if (m == W32_NATIVE) {
    z_stream *zs = state_of(s);
    int r = zs ? inflateReset(zs) : Z_STREAM_ERROR;
    if (r == Z_OK) s->total_in = s->total_out = 0, s->msg = 0, s->adler = 1;
    w32_guest_ret(c, (uint32_t)r, 0);
    return;
  }
  z_stream *zs = m == W32_BOTH && s ? beside_of(s->state) : NULL;
  int r = zs ? inflateReset(zs) : Z_STREAM_ERROR;
  RC_WFN(inflateReset)(c);
  if (zs) w32_native_checked(&w32_native_inflate, "inflateReset", r == (int32_t)c->r[0]);
}

void RC_FN(inflateEnd)(rc_ctx *c) {
  int m = MODE(inflateEnd);
  stream32 *s = host(stack(c, 0));
  if (m == W32_NATIVE) {
    z_stream *zs = state_of(s);
    if (zs) {
      memset(RC32_H(s->state), 0, sizeof(state32));
      w32_gfree(s->state, sizeof(state32));
      s->state = 0;
      end(zs);
    }
    w32_guest_ret(c, (uint32_t)(zs ? Z_OK : Z_STREAM_ERROR), 0);
    return;
  }
  uint32_t state = s ? s->state : 0;
  RC_WFN(inflateEnd)(c);
  if (m == W32_BOTH && state && !(uint32_t)c->r[0]) beside_end(state);
}
