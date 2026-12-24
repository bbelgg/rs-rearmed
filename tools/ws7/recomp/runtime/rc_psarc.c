// The game's archives, read by name (rc_psarc.h).
//
// PSARC (big endian): "PSAR", version, "zlib", the table of contents' end (from the start of the file), an entry's
// size (30), the entries, the block size (65536) and flags (4: the table is encrypted). An entry: MD5, its first block,
// its size (40 bits) and offset (40 bits). After the entries, each block's stored size (2 bytes for 64 KiB blocks):
// 0 is a whole block stored as it is, a block that zlib doesn't shrink is stored as it is too.
//
// The table's IV is not the game's here but zeros: in CFB it changes the first 16 bytes alone, and those are the first
// entry's MD5, which nothing reads.
#include "rc_psarc.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include "rc_file.h"

#if defined(__APPLE__) && !defined(RC_PSARC_RS_AES)  // (the test builds the Linux programs' way on the Mac too)
#define COMMON_CRYPTO 1
#include <CommonCrypto/CommonCryptor.h>
#else
#include "rs_crypto.h"  // shims/game's AES, which the Linux programs link (src/crypto_aes.c)
#endif

#define PSARC_ENCRYPTED 4
#define MAX_TABLE (64u << 20)
#define MAX_ENTRIES 200000
#define MAX_FILE (256u << 20)
#define MAX_BLOCK (16u << 20)

typedef struct {
  uint32_t block;
  uint64_t size, offset;
} entry;

struct rc_psarc {
  int fd;
  uint32_t block_size;
  int nentries;
  entry *e;
  uint32_t *zlen;  // each block's stored size
  uint32_t nblocks;
  char **names;    // entries 1..: names[i - 1]
  char *names_text;
};

static uint32_t be32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t be40(const uint8_t *p) { return (uint64_t)p[0] << 32 | be32(p + 1); }

static int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c |= 0x20;
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

int rc_psarc_key_from_hex(const char *hex, uint8_t key[32]) {
  for (int i = 0; i < 32; i++) {
    int hi = hex_digit(hex[2 * i]), lo = hi < 0 ? -1 : hex_digit(hex[2 * i + 1]);
    if (lo < 0) return 0;
    key[i] = (uint8_t)(hi << 4 | lo);
  }
  return 1;
}

#ifdef COMMON_CRYPTO
static int decrypt_table(uint8_t *buf, size_t n, const uint8_t key[32]) {
  static const uint8_t iv[16] = {0};
  size_t whole = (n + 15) & ~(size_t)15, moved = 0;  // CFB: the bytes past n don't change those before
  uint8_t *in = calloc(1, whole), *out = malloc(whole);
  CCCryptorRef c = NULL;
  int ok = in && out &&
           CCCryptorCreateWithMode(kCCDecrypt, kCCModeCFB, kCCAlgorithmAES, ccNoPadding, iv, key, 32, NULL, 0, 0, 0,
                                   &c) == kCCSuccess;
  if (ok) {
    memcpy(in, buf, n);
    ok = CCCryptorUpdate(c, in, whole, out, whole, &moved) == kCCSuccess && moved >= n;
    if (ok) memcpy(buf, out, n);
  }
  if (c) CCCryptorRelease(c);
  free(in);
  free(out);
  return ok;
}
#else
static int decrypt_table(uint8_t *buf, size_t n, const uint8_t key[32]) {
  uint32_t rk[60];
  uint8_t prev[16] = {0}, stream[16];
  int nr = rsg_rijndael_key_setup_enc(rk, key, 256);
  if (nr <= 0) return 0;
  for (size_t i = 0; i < n; i += 16) {
    rsg_rijndael_encrypt(rk, nr, prev, stream);
    for (size_t k = 0; k < 16 && i + k < n; k++) {
      prev[k] = buf[i + k];
      buf[i + k] ^= stream[k];
    }
  }
  return 1;
}
#endif

static int read_at(const rc_psarc *a, void *buf, size_t n, uint64_t at) {
  size_t done = 0;
  while (done < n) {
    ssize_t r = rc_file_pread(a->fd, (uint8_t *)buf + done, n - done, (off_t)(at + done));
    if (r <= 0) return 0;
    done += (size_t)r;
  }
  return 1;
}

static uint8_t *read_entry(const rc_psarc *a, int i, size_t *len) {
  if (i < 0 || i >= a->nentries || a->e[i].size > MAX_FILE) return NULL;
  uint64_t size = a->e[i].size, off = a->e[i].offset, pos = 0;
  uint32_t b = a->e[i].block;
  uint8_t *out = malloc((size_t)size + 1), *in = malloc(a->block_size);
  if (!out || !in) goto fail;
  while (pos < size) {
    if (b >= a->nblocks) goto fail;
    uint32_t stored = a->zlen[b++];
    uint64_t want = size - pos < a->block_size ? size - pos : a->block_size;
    if (!stored) {  // a whole block as it is
      if (!read_at(a, out + pos, (size_t)want, off)) goto fail;
      pos += want;
      off += a->block_size;
      continue;
    }
    if (stored > a->block_size || !read_at(a, in, stored, off)) goto fail;
    off += stored;
    int zlib = stored >= 2 && (in[0] & 0x0f) == 8 && ((unsigned)in[0] << 8 | in[1]) % 31 == 0;
    uLongf got = (uLongf)want;
    if (zlib && uncompress(out + pos, &got, in, stored) == Z_OK && got == want) {
      pos += want;
      continue;
    }
    if (stored != want) goto fail;  // neither zlib nor the block as it is
    memcpy(out + pos, in, stored);
    pos += want;
  }
  free(in);
  out[size] = 0;
  *len = (size_t)size;
  return out;
fail:
  free(in);
  free(out);
  return NULL;
}

rc_psarc *rc_psarc_open(const char *path, const uint8_t key[32]) {
  uint8_t h[32], *toc = NULL;
  int fd = rc_file_open(path, O_RDONLY);
  if (fd < 0) return NULL;
  rc_psarc *a = calloc(1, sizeof *a);
  if (!a) {
    rc_file_close(fd);
    return NULL;
  }
  a->fd = fd;
  if (!read_at(a, h, sizeof h, 0) || memcmp(h, "PSAR", 4) || memcmp(h + 8, "zlib", 4)) goto fail;
  uint32_t toc_end = be32(h + 12), entry_size = be32(h + 16), n = be32(h + 20), flags = be32(h + 28);
  a->block_size = be32(h + 24);
  if (toc_end <= 32 || toc_end > MAX_TABLE || entry_size < 30 || !n || n > MAX_ENTRIES || a->block_size < 256 ||
      a->block_size > MAX_BLOCK || (uint64_t)n * entry_size > toc_end - 32)
    goto fail;
  size_t toc_len = toc_end - 32;
  toc = malloc(toc_len);
  if (!toc || !read_at(a, toc, toc_len, 32)) goto fail;
  if ((flags & PSARC_ENCRYPTED) && (!key || !decrypt_table(toc, toc_len, key))) goto fail;
  a->nentries = (int)n;
  a->e = calloc(n, sizeof *a->e);
  if (!a->e) goto fail;
  for (uint32_t i = 0; i < n; i++) {
    const uint8_t *p = toc + (size_t)i * entry_size;
    a->e[i] = (entry){be32(p + 16), be40(p + 20), be40(p + 25)};
  }
  size_t width = a->block_size <= 0x100 ? 1 : a->block_size <= 0x10000 ? 2 : a->block_size <= 0x1000000 ? 3 : 4;
  const uint8_t *sizes = toc + (size_t)n * entry_size;
  a->nblocks = (uint32_t)((toc_len - (size_t)n * entry_size) / width);
  a->zlen = calloc(a->nblocks ? a->nblocks : 1, sizeof *a->zlen);
  if (!a->zlen) goto fail;
  for (uint32_t k = 0; k < a->nblocks; k++)
    for (size_t j = 0; j < width; j++) a->zlen[k] = a->zlen[k] << 8 | sizes[k * width + j];
  free(toc);
  toc = NULL;
  // the names, one a line, of entries 1 on
  size_t len = 0;
  a->names_text = (char *)read_entry(a, 0, &len);
  a->names = calloc(n, sizeof *a->names);
  if (!a->names_text || !a->names) goto fail;
  uint32_t k = 0;
  for (char *s = a->names_text, *e; s && *s && k < n - 1; s = e) {
    e = strpbrk(s, "\r\n");
    if (e) *e++ = 0;
    if (*s) a->names[k++] = s;
    while (e && (*e == '\r' || *e == '\n')) e++;
  }
  if (k != n - 1) goto fail;  // a name for every file, or the table isn't what it seemed (a wrong key)
  return a;
fail:
  free(toc);
  rc_psarc_close(a);
  return NULL;
}

int rc_psarc_find(const rc_psarc *a, const char *name) {
  for (int i = 0; i < a->nentries - 1; i++)
    if (!strcasecmp(a->names[i], name)) return i;
  return -1;
}

uint8_t *rc_psarc_read(const rc_psarc *a, int file, size_t *len) {
  return file < 0 ? NULL : read_entry(a, file + 1, len);
}

void rc_psarc_close(rc_psarc *a) {
  if (!a) return;
  rc_file_close(a->fd);
  free(a->e);
  free(a->zlen);
  free(a->names);
  free(a->names_text);
  free(a);
}
