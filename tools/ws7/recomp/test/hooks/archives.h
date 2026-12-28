// The archives of the tests of the edits of the game's files, made here: a PSARC as the game's are
// (runtime/rc_psarc.c), its table encrypted or not, and a 7z with one LZMA folder a file (runtime/rc_7z.c). Made up:
// nothing is the game's.
#ifndef ARCHIVES_H
#define ARCHIVES_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "rc_7z.h"

typedef struct {
  const char *name;
  const void *data;
  size_t n;
} member;

typedef struct {
  uint8_t *b;
  size_t n;
} buf;

static inline void put(buf *o, const void *p, size_t n) {
  o->b = realloc(o->b, o->n + n + 1);
  if (n) memcpy(o->b + o->n, p, n);
  o->n += n;
}
static inline void put8(buf *o, unsigned v) {
  uint8_t c = (uint8_t)v;
  put(o, &c, 1);
}
static inline void put_be(buf *o, uint64_t v, int bytes) {
  while (bytes--) put8(o, (unsigned)(v >> (8 * bytes)));
}
static inline void put_le(buf *o, uint64_t v, int bytes) {
  for (int k = 0; k < bytes; k++) put8(o, (unsigned)(v >> (8 * k)));
}
static inline void put_num(buf *o, uint64_t v) {  // 7z's number, below 2^56
  int n = 0;
  while (v >= 1ull << (7 * (n + 1))) n++;
  put8(o, ((0xFF00u >> n) & 0xFF) | (unsigned)(v >> (8 * n)));
  put_le(o, v, n);
}

static inline buf make_7z(const member *m, int n) {
  buf body = {0}, h = {0}, start = {0}, out = {0};
  size_t sizes[16];
  uint8_t props[5];
  for (int i = 0; i < n; i++) {
    uint8_t *e = rc_lzma_encode_literals(m[i].data, m[i].n, &sizes[i], props);
    put(&body, e, sizes[i]);
    free(e);
  }
  put8(&h, 0x01), put8(&h, 0x04), put8(&h, 0x06), put_num(&h, 0), put_num(&h, (uint64_t)n), put8(&h, 0x09);
  for (int i = 0; i < n; i++) put_num(&h, sizes[i]);
  put8(&h, 0x00), put8(&h, 0x07), put8(&h, 0x0B), put_num(&h, (uint64_t)n), put8(&h, 0);
  for (int i = 0; i < n; i++) put(&h, "\x01\x23\x03\x01\x01\x05", 6), put(&h, props, 5);
  put8(&h, 0x0C);
  for (int i = 0; i < n; i++) put_num(&h, m[i].n);
  put8(&h, 0x00), put8(&h, 0x08), put8(&h, 0x0A), put8(&h, 1);
  for (int i = 0; i < n; i++) put_le(&h, crc32(0, m[i].data, (uInt)m[i].n), 4);
  put8(&h, 0x00), put8(&h, 0x00), put8(&h, 0x05), put_num(&h, (uint64_t)n);
  buf names = {0};
  put8(&names, 0);
  for (int i = 0; i < n; i++)
    for (const char *s = m[i].name;; s++) {
      put8(&names, (uint8_t)*s), put8(&names, 0);
      if (!*s) break;
    }
  put8(&h, 0x11), put_num(&h, names.n), put(&h, names.b, names.n), put8(&h, 0x00), put8(&h, 0x00);
  put_le(&start, body.n, 8), put_le(&start, h.n, 8), put_le(&start, crc32(0, h.b, (uInt)h.n), 4);
  put(&out, "7z\xBC\xAF\x27\x1C\x00\x04", 8), put_le(&out, crc32(0, start.b, (uInt)start.n), 4);
  put(&out, start.b, start.n), put(&out, body.b, body.n), put(&out, h.b, h.n);
  free(body.b), free(h.b), free(start.b), free(names.b);
  return out;
}

// encrypt: the table's cipher, or NULL for a plain one. As the game's are, a .wem or a .7z is
// stored as it is, and one of more than a block begins at a multiple of 8 KB, after a block of zeros.
static inline buf make_psarc(const member *m, int n, void (*encrypt)(uint8_t *table, size_t len)) {
  enum { BLOCK = 65536 };
  buf list = {0}, table = {0}, sizes = {0}, body = {0}, out = {0};
  for (int i = 0; i < n; i++) put(&list, m[i].name, strlen(m[i].name)), put(&list, "\n", i < n - 1);
  uint32_t blocks = 0;
  size_t nblocks = 0, at;
#define STREAMED(i) ((i) >= 0 && (strstr(m[i].name, ".wem") || strstr(m[i].name, ".7z")))
  for (int i = -1; i < n; i++) {
    const size_t nb = ((i < 0 ? list.n : m[i].n) + BLOCK - 1) / BLOCK;
    nblocks += nb + (nb > 1 && STREAMED(i));
  }
  at = 32 + 30 * (size_t)(n + 1) + 2 * nblocks;
  const size_t table_end = at;
  for (int i = -1; i < n; i++) {
    const uint8_t *d = i < 0 ? list.b : m[i].data;
    const size_t len = i < 0 ? list.n : m[i].n;
    const int plain = STREAMED(i);
    if (plain && len > BLOCK) {
      const size_t pad = (8192 - (at + body.n) % 8192) % 8192;
      put_be(&sizes, pad, 2), blocks++;
      for (size_t k = 0; k < pad; k++) put8(&body, 0);
    }
    for (int k = 0; k < 16; k++) put8(&table, 0);
    put_be(&table, blocks, 4), put_be(&table, len, 5), put_be(&table, at + body.n, 5);
    for (size_t p = 0; p < len; p += BLOCK, blocks++) {
      const size_t want = len - p < BLOCK ? len - p : BLOCK;
      uLongf z = compressBound(BLOCK);
      uint8_t *c = malloc(z);
      compress2(c, &z, d + p, want, 9);
      if (z < want && !plain) put(&body, c, z), put_be(&sizes, z, 2);
      else put(&body, d + p, want), put_be(&sizes, want == BLOCK ? 0 : want, 2);
      free(c);
    }
  }
  put(&table, sizes.b, sizes.n);
  if (encrypt) encrypt(table.b, table.n);
  put(&out, "PSAR\0\1\0\4zlib", 12), put_be(&out, table_end, 4), put_be(&out, 30, 4), put_be(&out, (uint64_t)n + 1, 4);
  put_be(&out, BLOCK, 4), put_be(&out, encrypt ? 4 : 0, 4), put(&out, table.b, table.n), put(&out, body.b, body.n);
  free(list.b), free(table.b), free(sizes.b), free(body.b);
  return out;
}

static inline int write_all(const char *path, const void *p, size_t n) {
  FILE *f = fopen(path, "wb");
  if (!f) return 0;
  int ok = fwrite(p, 1, n, f) == n;
  return !fclose(f) && ok;
}
static inline buf read_all(const char *path) {
  buf o = {0};
  FILE *f = fopen(path, "rb");
  if (!f) return o;
  char b[4096];
  for (size_t k; (k = fread(b, 1, sizeof b, f));) put(&o, b, k);
  fclose(f);
  if (o.b) o.b[o.n] = 0;
  return o;
}

#endif
