// The game's archives, read by name (rc_psarc.h).
//
// PSARC (big endian): "PSAR", version, "zlib", the table of contents' end (from the start of the file), an entry's
// size (30), the entries, the block size (65536) and flags (4: the table is encrypted). An entry: MD5, its first block,
// its size (40 bits) and offset (40 bits). After the entries, each block's stored size (2 bytes for 64 KiB blocks):
// 0 is a whole block stored as it is, a block that zlib doesn't shrink is stored as it is too.
//
// The game's own archives, every one of both games: .wem, .bk2, .7z and .sng files are stored as they are, everything
// else is in zlib. A .wem, .bk2 or .7z of more than one block begins at a multiple of 8 KB, and what is before it to get
// there is a block of zeros that no entry has (of size 0 where there is nothing to fill). An empty file has a block of
// size 0. The blocks' sizes are in the order of the data, which is not that of the entries.
//
// The table's IV is not the game's here but zeros: in CFB it changes the first 16 bytes alone, and those are the first
// entry's MD5, which nothing reads. Written back with zeros too, those come out as they were.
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
  uint8_t head[32], *toc;  // as they are in the file, the table decrypted
  size_t toc_len, entry_size, width;  // width: the bytes of a block's stored size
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
static void put_be(uint8_t *p, uint64_t v, size_t bytes) {
  while (bytes--) *p++ = (uint8_t)(v >> (8 * bytes));
}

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

// The table of contents decrypted, or encrypted, in place
#ifdef COMMON_CRYPTO
static int crypt_table(uint8_t *buf, size_t n, const uint8_t key[32], int encrypt) {
  static const uint8_t iv[16] = {0};
  size_t whole = (n + 15) & ~(size_t)15, moved = 0;  // CFB: the bytes past n don't change those before
  uint8_t *in = calloc(1, whole), *out = malloc(whole);
  CCCryptorRef c = NULL;
  int ok = in && out &&
           CCCryptorCreateWithMode(encrypt ? kCCEncrypt : kCCDecrypt, kCCModeCFB, kCCAlgorithmAES, ccNoPadding, iv, key,
                                   32, NULL, 0, 0, 0, &c) == kCCSuccess;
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
static int crypt_table(uint8_t *buf, size_t n, const uint8_t key[32], int encrypt) {
  uint32_t rk[60];
  uint8_t prev[16] = {0}, stream[16];
  int nr = rsg_rijndael_key_setup_enc(rk, key, 256);
  if (nr <= 0) return 0;
  for (size_t i = 0; i < n; i += 16) {
    rsg_rijndael_encrypt(rk, nr, prev, stream);
    for (size_t k = 0; k < 16 && i + k < n; k++) {
      uint8_t in = buf[i + k];
      buf[i + k] ^= stream[k];
      prev[k] = encrypt ? buf[i + k] : in;
    }
  }
  return 1;
}
#endif

static int read_at(int fd, void *buf, size_t n, uint64_t at) {
  size_t done = 0;
  while (done < n) {
    ssize_t r = rc_file_pread(fd, (uint8_t *)buf + done, n - done, (off_t)(at + done));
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
      if (!read_at(a->fd, out + pos, (size_t)want, off)) goto fail;
      pos += want;
      off += a->block_size;
      continue;
    }
    if (stored > a->block_size || !read_at(a->fd, in, stored, off)) goto fail;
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
  int fd = rc_file_open(path, O_RDONLY);
  if (fd < 0) return NULL;
  rc_psarc *a = calloc(1, sizeof *a);
  if (!a) {
    rc_file_close(fd);
    return NULL;
  }
  a->fd = fd;
  const uint8_t *h = a->head;
  if (!read_at(a->fd, a->head, sizeof a->head, 0) || memcmp(h, "PSAR", 4) || memcmp(h + 8, "zlib", 4)) goto fail;
  uint32_t toc_end = be32(h + 12), entry_size = be32(h + 16), n = be32(h + 20), flags = be32(h + 28);
  a->block_size = be32(h + 24);
  if (toc_end <= 32 || toc_end > MAX_TABLE || entry_size < 30 || !n || n > MAX_ENTRIES || a->block_size < 256 ||
      a->block_size > MAX_BLOCK || (uint64_t)n * entry_size > toc_end - 32)
    goto fail;
  size_t toc_len = a->toc_len = toc_end - 32;
  uint8_t *toc = a->toc = malloc(toc_len);
  if (!toc || !read_at(a->fd, toc, toc_len, 32)) goto fail;
  if ((flags & PSARC_ENCRYPTED) && (!key || !crypt_table(toc, toc_len, key, 0))) goto fail;
  a->nentries = (int)n;
  a->entry_size = entry_size;
  a->e = calloc(n, sizeof *a->e);
  if (!a->e) goto fail;
  for (uint32_t i = 0; i < n; i++) {
    const uint8_t *p = toc + (size_t)i * entry_size;
    a->e[i] = (entry){be32(p + 16), be40(p + 20), be40(p + 25)};
  }
  size_t width = a->width = a->block_size <= 0x100 ? 1 : a->block_size <= 0x10000 ? 2 : a->block_size <= 0x1000000 ? 3 : 4;
  const uint8_t *sizes = toc + (size_t)n * entry_size;
  a->nblocks = (uint32_t)((toc_len - (size_t)n * entry_size) / width);
  a->zlen = calloc(a->nblocks ? a->nblocks : 1, sizeof *a->zlen);
  if (!a->zlen) goto fail;
  for (uint32_t k = 0; k < a->nblocks; k++)
    for (size_t j = 0; j < width; j++) a->zlen[k] = a->zlen[k] << 8 | sizes[k * width + j];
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
  rc_psarc_close(a);
  return NULL;
}

int rc_psarc_find(const rc_psarc *a, const char *name) {
  for (int i = 0; i < a->nentries - 1; i++)
    if (!strcasecmp(a->names[i], name)) return i;
  return -1;
}

int rc_psarc_files(const rc_psarc *a) { return a->nentries - 1; }
const char *rc_psarc_name(const rc_psarc *a, int file) { return a->names[file]; }

uint8_t *rc_psarc_read(const rc_psarc *a, int file, size_t *len) {
  return file < 0 ? NULL : read_entry(a, file + 1, len);
}

void rc_psarc_close(rc_psarc *a) {
  if (!a) return;
  rc_file_close(a->fd);
  free(a->toc);
  free(a->e);
  free(a->zlen);
  free(a->names);
  free(a->names_text);
  free(a);
}

// ------------------------------------------------------------------------------------------------
// An archive with some of its files changed, as the game's packer lays one out (above). Its data is in the order the
// archive has it: runs of the archive's own bytes, the changed files among them, and zeros where a file begins later
// than the last one ended.
// ------------------------------------------------------------------------------------------------
typedef struct {
  uint64_t at, n;       // where it is in the new archive, and its length
  const uint8_t *data;  // the changed file, NULL for bytes of the archive
  uint64_t from;        // where those are in it
} run;

struct rc_psarc_new {
  uint8_t *head;  // the header and the table
  uint64_t size;
  run *runs;  // in order
  size_t nruns;
  uint8_t **packed;  // a changed file's blocks
  int npacked;
};

typedef struct {
  const entry *e;
  int i;  // the entry's place in the table
} placed;

static int by_offset(const void *a, const void *b) {
  const placed *x = a, *y = b;
  if (x->e->offset != y->e->offset) return x->e->offset < y->e->offset ? -1 : 1;
  if (x->e->block != y->e->block) return x->e->block < y->e->block ? -1 : 1;
  return x->i - y->i;
}

static uint64_t blocks_of(const rc_psarc *a, uint64_t size) {
  return size ? (size + a->block_size - 1) / a->block_size : 1;
}

#define ALIGN 8192
static int is_kind(const char *name, const char *end) {
  const size_t n = strlen(name), k = strlen(end);
  return n >= k && !strcasecmp(name + n - k, end);
}
static int is_streamed(const char *name) { return is_kind(name, ".wem") || is_kind(name, ".bk2") || is_kind(name, ".7z"); }

// data in blocks, in zlib where that is smaller unless plain: their bytes, malloc'ed, and each one's stored size in
// sizes (width bytes each)
static uint8_t *pack(const rc_psarc *a, const uint8_t *data, size_t n, int plain, uint8_t *sizes, size_t *out_n) {
  uLong bound = compressBound(a->block_size);
  uint8_t *out = malloc(n ? n : 1), *z = malloc(bound);
  size_t o = 0;
  if (out && z) {
    for (size_t p = 0; p < n; p += a->block_size, sizes += a->width) {
      size_t want = n - p < a->block_size ? n - p : a->block_size, stored = want;
      uLongf got = bound;
      if (!plain && compress2(z, &got, data + p, want, 9) == Z_OK && got < want) stored = got;
      memcpy(out + o, stored < want ? z : data + p, stored);
      put_be(sizes, stored == a->block_size ? 0 : stored, a->width);
      o += stored;
    }
  } else {
    free(out);
    out = NULL;
  }
  free(z);
  *out_n = o;
  return out;
}

rc_psarc_new *rc_psarc_edit(const rc_psarc *a, int n, const int *files, const uint8_t *const *data, const size_t *lens,
                            const uint8_t key[32]) {
  const size_t count = (size_t)a->nentries, table = count * a->entry_size;
  const uint32_t flags = be32(a->head + 28);
  const off_t end = rc_file_lseek(a->fd, 0, SEEK_END);
  uint64_t nblocks = 0;
  rc_psarc_new *w = calloc(1, sizeof *w);
  placed *order = calloc(count, sizeof *order);
  int *change = malloc(count * sizeof *change);  // the entry's new version in data, or -1
  if (!w || !order || !change || end < 0 || n < 0) goto fail;
  for (size_t i = 0; i < count; i++) order[i] = (placed){&a->e[i], (int)i}, change[i] = -1;
  for (int k = 0; k < n; k++) {
    if (files[k] < 0 || files[k] >= a->nentries - 1 || lens[k] > MAX_FILE) goto fail;
    change[files[k] + 1] = k;
  }
  for (size_t i = 0; i < count; i++) {
    const uint64_t nb = blocks_of(a, change[i] < 0 ? a->e[i].size : lens[change[i]]);
    nblocks += nb + (i && nb > 1 && is_streamed(a->names[i - 1]));
  }
  if (32 + table + nblocks * a->width > MAX_TABLE) goto fail;
  const size_t toc_len = table + (size_t)nblocks * a->width;
  w->head = malloc(32 + toc_len);
  w->runs = calloc(count, sizeof *w->runs);
  w->packed = calloc((size_t)n + 1, sizeof *w->packed);
  if (!w->head || !w->runs || !w->packed) goto fail;
  memcpy(w->head, a->head, 32);
  memcpy(w->head + 32, a->toc, table);
  put_be(w->head + 12, 32 + toc_len, 4);
  uint8_t *entries = w->head + 32, *sizes = entries + table;
  memset(sizes, 0, toc_len - table);
  uint64_t at = 32 + toc_len;
  uint32_t block = 0;
  qsort(order, count, sizeof *order, by_offset);
  for (size_t k = 0; k < count; k++) {
    const entry *e = order[k].e;
    const int c = change[order[k].i];
    const uint64_t size = c < 0 ? e->size : lens[c], nb = blocks_of(a, size);
    const char *name = order[k].i ? a->names[order[k].i - 1] : "";
    uint8_t *p = entries + (size_t)order[k].i * a->entry_size;
    if (nb > 1 && is_streamed(name)) {
      const uint64_t pad = (ALIGN - at % ALIGN) % ALIGN;
      put_be(sizes, pad % a->block_size, a->width);
      sizes += a->width;
      block++;
      at += pad;
    }
    run r = {at, 0, NULL, e->offset};
    if (c >= 0) {
      size_t got;
      const int plain = is_streamed(name) || is_kind(name, ".sng");
      if (!(r.data = w->packed[w->npacked] = pack(a, data[c], lens[c], plain, sizes, &got))) goto fail;
      w->npacked++;
      r.n = got;
      put_be(p + 20, size, 5);
    } else if (size) {
      if (nb > a->nblocks || e->block > a->nblocks - nb) goto fail;
      for (uint64_t b = 0; b < nb; b++) r.n += a->zlen[e->block + b] ? a->zlen[e->block + b] : a->block_size;
      if (e->offset > (uint64_t)end || r.n > (uint64_t)end - e->offset) goto fail;
      memcpy(sizes, a->toc + table + (size_t)e->block * a->width, (size_t)nb * a->width);
    }
    put_be(p + 16, block, 4);
    put_be(p + 25, at, 5);
    sizes += nb * a->width;
    block += (uint32_t)nb;
    at += r.n;
    run *last = w->nruns ? &w->runs[w->nruns - 1] : NULL;
    if (last && !last->data && !r.data && last->at + last->n == r.at && last->from + last->n == r.from) last->n += r.n;
    else if (r.n) w->runs[w->nruns++] = r;
  }
  w->size = at;
  if ((flags & PSARC_ENCRYPTED) && (!key || !crypt_table(entries, toc_len, key, 1))) goto fail;
  free(order);
  free(change);
  return w;
fail:
  free(order);
  free(change);
  rc_psarc_new_free(w);
  return NULL;
}

int64_t rc_psarc_new_size(const rc_psarc_new *w) { return (int64_t)w->size; }

int64_t rc_psarc_new_read(const rc_psarc_new *w, int fd, void *buf, uint64_t n, int64_t off) {
  const uint64_t head = be32(w->head + 12);  // the header and the table
  uint64_t at = (uint64_t)off, done = 0;
  if (off < 0) return -1;
  if (at >= w->size) return 0;
  if (n > w->size - at) n = w->size - at;
  if (at < head) {
    done = n < head - at ? n : head - at;
    memcpy(buf, w->head + at, done);
  }
  size_t lo = 0, hi = w->nruns;
  while (done < n && lo + 1 < hi) {  // the last run that begins at or before at + done
    size_t mid = (lo + hi) / 2;
    if (w->runs[mid].at <= at + done) lo = mid;
    else hi = mid;
  }
  for (; done < n && lo < w->nruns; lo++) {
    const run *r = &w->runs[lo];
    if (at + done < r->at) {
      const uint64_t gap = r->at - at - done < n - done ? r->at - at - done : n - done;
      memset((uint8_t *)buf + done, 0, gap);
      done += gap;
    }
    const uint64_t in = at + done - r->at;
    if (done == n || in >= r->n) continue;
    const uint64_t k = r->n - in < n - done ? r->n - in : n - done;
    if (r->data) memcpy((uint8_t *)buf + done, r->data + in, k);
    else if (!read_at(fd, (uint8_t *)buf + done, k, r->from + in)) return -1;
    done += k;
  }
  return (int64_t)done;
}

void rc_psarc_new_free(rc_psarc_new *w) {
  if (!w) return;
  for (int i = 0; i < w->npacked; i++) free(w->packed[i]);
  free(w->packed);
  free(w->runs);
  free(w->head);
  free(w);
}
