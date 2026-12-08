// CommonCrypto's SHA-1, as much of it as the project's shared code asks for (shims/game/src/crypto_dsa.c: the hash
// under the DSA check, and its test's cases): CC_SHA1_Init, CC_SHA1_Update, CC_SHA1_Final and CC_SHA1, FIPS 180-4's
// algorithm as it is.
#ifndef RS_COMPAT_COMMONDIGEST_H
#define RS_COMPAT_COMMONDIGEST_H

#include <stdint.h>
#include <string.h>

#define CC_SHA1_DIGEST_LENGTH 20
#define CC_SHA1_BLOCK_BYTES 64
typedef uint32_t CC_LONG;

typedef struct {
  uint32_t h[5];
  uint64_t bytes;
  uint8_t block[64];
  unsigned used;
} CC_SHA1_CTX;

static inline uint32_t rs_sha1_rol(uint32_t x, int n) { return x << n | x >> (32 - n); }

static inline void rs_sha1_block(uint32_t h[5], const uint8_t *p) {
  uint32_t w[80];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
  for (int i = 16; i < 80; i++) w[i] = rs_sha1_rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
  for (int i = 0; i < 80; i++) {
    uint32_t f, k;
    if (i < 20) f = (b & c) | (~b & d), k = 0x5a827999;
    else if (i < 40) f = b ^ c ^ d, k = 0x6ed9eba1;
    else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8f1bbcdc;
    else f = b ^ c ^ d, k = 0xca62c1d6;
    uint32_t t = rs_sha1_rol(a, 5) + f + e + k + w[i];
    e = d, d = c, c = rs_sha1_rol(b, 30), b = a, a = t;
  }
  h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
}

static inline int CC_SHA1_Init(CC_SHA1_CTX *c) {
  static const uint32_t start[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
  memcpy(c->h, start, sizeof start);
  c->bytes = 0, c->used = 0;
  return 1;
}

static inline int CC_SHA1_Update(CC_SHA1_CTX *c, const void *data, CC_LONG len) {
  const uint8_t *p = (const uint8_t *)data;
  c->bytes += len;
  while (len) {
    unsigned n = 64 - c->used < len ? 64 - c->used : len;
    memcpy(c->block + c->used, p, n);
    c->used += n, p += n, len -= n;
    if (c->used == 64) rs_sha1_block(c->h, c->block), c->used = 0;
  }
  return 1;
}

static inline int CC_SHA1_Final(unsigned char *md, CC_SHA1_CTX *c) {
  uint64_t bits = c->bytes * 8;
  uint8_t pad = 0x80, zero = 0, len[8];
  CC_SHA1_Update(c, &pad, 1);
  while (c->used != 56) CC_SHA1_Update(c, &zero, 1);
  for (int i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
  CC_SHA1_Update(c, len, 8);
  for (int i = 0; i < 5; i++)
    md[4 * i] = (uint8_t)(c->h[i] >> 24), md[4 * i + 1] = (uint8_t)(c->h[i] >> 16), md[4 * i + 2] = (uint8_t)(c->h[i] >> 8),
    md[4 * i + 3] = (uint8_t)c->h[i];
  return 1;
}

static inline unsigned char *CC_SHA1(const void *data, CC_LONG len, unsigned char *md) {
  CC_SHA1_CTX c;
  CC_SHA1_Init(&c);
  CC_SHA1_Update(&c, data, len);
  CC_SHA1_Final(md, &c);
  return md;
}

#endif
