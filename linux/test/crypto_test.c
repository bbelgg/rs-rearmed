// What the Linux build puts in place of the game's zlib, AES and 7-Zip decoder (the `zlib` override module over zlib-ng;
// the AES of `crypto`, shims/game/src/crypto_aes.c on AES-NI; the hooks of overrides/mods/sevenzip.c), against the
// game's own functions on the same inputs, in this process: the game's image loaded and its initializers run as the
// program does it, nothing of it replaced until the last part, which puts the hook points in.
//
//   crypto_test IMAGE [GAME_DIR]
//
// - AES: the shared crypto cases (shims/game/test/crypto_cases.h) that reach it, each run twice, once on the game's
//   functions and once on the Linux build's mix (the game's key setup, DSA check and key unpacker; the replaced
//   block, CTR and CFB functions), with the two transcripts compared: rijndael, ctr, cfb and preview, and with the
//   game's folder its archives' tables (psarc) and songs (sng).
// - zlib: made-up streams, and with the game's folder every compressed block of some of its archives, each inflated
//   by the game's uncompress and by zlib-ng's, the results compared; crc32 on the same bytes.
// - 7-Zip: with the game's folder, the archives of its cache.psarc and of the overlay's (the ones a start unpacks),
//   opened by the game's own reader and every file unpacked with the game's decoder, with the native one, and with both
//   compared at each call; from a stream that gives a little at a time, and from damaged copies.
// - The game's small string, counted (the `text` override module, src/utf8_text.h): made-up texts, how many characters
//   and each one of them, by the game's functions and by the module's.
// - A file looked for in all that is mounted (the `archive` override module, src/archive_glue.c): made-up archives and
//   file systems, asked by the game's functions and by the module's, for paths they have and haven't: which has it, and
//   of several which one the file is of.
// - The time each side takes, for the record (PERFORMANCE.md).
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include "crypto_cases.h"
#include "rc_ov.h"
#include "rsl.h"
#include "../../tools/ws7/recomp/overrides/src/utf8_text.h"

static int failures, checks;
#define CHECK(cond, ...)                                    \
  do {                                                      \
    checks++;                                               \
    if (!(cond) && failures++ < 20) {                       \
      fprintf(stderr, "FAILED: " __VA_ARGS__);              \
      fprintf(stderr, "\n");                                \
    }                                                       \
  } while (0)

#define GAME(T, name) ((T)(uintptr_t)RC_ADDR_##name)  // (pasted: zlib.h makes zlib's names rs_z_*)
static const uint8_t *image_at(uint64_t vm) { return (const uint8_t *)(uintptr_t)vm; }  // loaded at its own address
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// --- the two sides ----------------------------------------------------------------------------------------------
typedef void (*block_fn)(const uint32_t *, int, const uint8_t *, uint8_t *);
typedef int (*setup_fn)(uint32_t *, const uint8_t *, int);
typedef bool (*cfb_fn)(const uint8_t *, uint32_t, const char *, uint32_t, uint8_t *);

static block_fn g_preview_dec;
static void preview_ecb(uint8_t *b, size_t n) {  // the game's block loop (0x100a2aeb0), on either side's decrypt
  uint32_t rk[60];
  int nr = GAME(setup_fn, rsg_rijndael_key_setup_dec)(rk, ck.preview, 256);
  for (size_t i = 0; i + 16 <= n; i += 16) {
    uint8_t t[16];
    memcpy(t, b + i, 16);
    g_preview_dec(rk, nr, t, b + i);
  }
}
static bool linux_cfb(const uint8_t *in, uint32_t len, const char *hex, uint32_t hl, uint8_t *out) {
  return rsg_cryptopp_aes_cfb_decrypt(in, len, hex, hl, out, ck.psarc_iv);
}

static crypto_api game_api(void) {
  crypto_api a = {
      .ks_enc = GAME(setup_fn, rsg_rijndael_key_setup_enc),
      .ks_dec = GAME(setup_fn, rsg_rijndael_key_setup_dec),
      .enc = GAME(block_fn, rsg_rijndael_encrypt),
      .dec = GAME(block_fn, rsg_rijndael_decrypt),
      .bpe = GAME(int (*)(const uint8_t *, int, uint8_t *), rsg_bpe_expand),
      .ctr = GAME(bool (*)(const uint8_t *, uint64_t, const char *, uint32_t, uint8_t *, uint32_t), rsg_cryptopp_aes_ctr_decrypt),
      .cfb = GAME(cfb_fn, rsg_cryptopp_aes_cfb_decrypt),
      .dsa = GAME(bool (*)(const uint8_t *, uint32_t, const char *), rsg_cryptopp_dsa_sha1_verify),
      .preview_ecb = preview_ecb,
  };
  return a;
}
static crypto_api linux_api(void) {  // what the program installs (linux/Makefile: overrides_crypto.inc)
  crypto_api a = game_api();
  a.enc = rsg_rijndael_encrypt, a.dec = rsg_rijndael_decrypt;
  a.ctr = rsg_cryptopp_aes_ctr_decrypt, a.cfb = linux_cfb;
  return a;
}

static void aes_cases(void) {
  static const int groups[] = {CR_RIJNDAEL, CR_CTR, CR_CFB, CR_PSARC, CR_SNG, CR_PREVIEW};
  crypto_api game = game_api(), mine = linux_api();
  char *tx = NULL;
  size_t cap = 0;
  for (size_t gi = 0; gi < sizeof groups / sizeof *groups; gi++) {
    int g = groups[gi], cases = crypto_group_cases(g), differ = 0;
    double t_game = 0, t_mine = 0;
    for (int i = 0; i < cases; i++) {
      double t0 = now();
      g_preview_dec = game.dec;
      crypto_run_case(&game, g, i);
      double t1 = now();
      if (cap < efd_tx_len + 1) tx = realloc(tx, cap = efd_tx_len + 1);
      memcpy(tx, efd_tx, efd_tx_len + 1);
      g_preview_dec = mine.dec;
      crypto_run_case(&mine, g, i);
      t_game += t1 - t0, t_mine += now() - t1;
      int same = strcmp(tx, efd_tx) == 0;
      differ += !same;
      CHECK(same, "crypto %s case %d: the Linux build's AES and the game's differ", crypto_group_names[g], i);
    }
    printf("AES %-9s %5d cases, %d differ; the game's %.3f s, the Linux build's %.3f s\n", crypto_group_names[g], cases,
           differ, t_game, t_mine);
  }
  free(tx);
}

// --- zlib -------------------------------------------------------------------------------------------------------
typedef int (*uncompress_fn)(uint8_t *, unsigned long *, const uint8_t *, unsigned long);
typedef unsigned long (*crc32_fn)(unsigned long, const uint8_t *, unsigned);
static double z_game, z_mine;
static uint64_t z_bytes, z_blocks;

static void inflate_both(const uint8_t *z, uint32_t zn, uint32_t want, const char *what) {
  uint8_t *a = malloc(want + 64), *b = malloc(want + 64);
  unsigned long an = want, bn = want;
  double t0 = now();
  int ra = GAME(uncompress_fn, uncompress)(a, &an, z, zn);
  double t1 = now();
  int rb = uncompress(b, &bn, z, zn);
  z_game += t1 - t0, z_mine += now() - t1, z_bytes += want, z_blocks++;
  // (on an error, the same error: how much of the output was written by then is zlib's own business, and differs)
  CHECK(ra == rb && (ra != Z_OK || (an == bn && !memcmp(a, b, an))), "zlib: %s: the game's uncompress gives %d (%lu bytes), "
        "zlib-ng's %d (%lu)", what, ra, an, rb, bn);
  if (ra == Z_OK) CHECK(GAME(crc32_fn, crc32)(0, a, (unsigned)an) == crc32(0, a, (uInt)an), "zlib: %s: crc32 differs", what);
  free(a), free(b);
}

static void zlib_made_up(void) {
  srand(11);
  for (int i = 0; i < 400; i++) {
    uint32_t n = (uint32_t)(rand() % 200000) + 1;
    uint8_t *raw = malloc(n);
    int kind = i % 4;  // text-like, runs, random, a mix
    for (uint32_t k = 0; k < n; k++)
      raw[k] = kind == 0 ? (uint8_t)("the quick brown fox "[(k * 7 + k / 13) % 20]) : kind == 1 ? (uint8_t)(k / 300)
             : kind == 2 ? (uint8_t)rand() : (uint8_t)((k % 1000 < 500) ? rand() : 'a' + k % 5);
    unsigned long zn = compressBound(n);
    uint8_t *z = malloc(zn);
    CHECK(compress2(z, &zn, raw, n, i % 10) == Z_OK, "zlib: compress2");
    char what[64];
    snprintf(what, sizeof what, "made-up stream %d", i);
    inflate_both(z, (uint32_t)zn, n, what);
    if (i % 25 == 0) inflate_both(z, (uint32_t)zn / 2, n, "a cut stream");  // both fail the same way
    free(raw), free(z);
  }
}

// Every compressed block of an archive, in order, inflated by both
static void zlib_archive(const char *path) {
  cr_psarc a;
  if (cr_psarc_open(path, &a)) return;
  FILE *f = fopen(path, "rb");
  uint8_t *blk = malloc(a.bsize + 16);
  for (uint32_t e = 0; f && e < a.nent; e++) {
    const uint8_t *t = a.toc + e * a.esize;
    uint32_t zi = be32(t + 16);
    uint64_t n = be40(t + 20), off = be40(t + 25), got = 0;
    fseeko(f, (off_t)off, SEEK_SET);
    while (got < n && zi < a.nz) {
      uint32_t z = a.zs[zi++];
      if (z == 0) z = a.bsize;
      if (fread(blk, 1, z, f) != z) break;
      uint32_t want = n - got < a.bsize ? (uint32_t)(n - got) : a.bsize;
      if (z != want) inflate_both(blk, z, want, path);
      got += want;
    }
  }
  if (f) fclose(f);
  free(blk);
  cr_psarc_close(&a);
}

static void zlib_cases(void) {
  zlib_made_up();
  int archives = 0;
  for (int i = 0; i < cr_npsarcs; i++) {  // the game's own archives, and one DLC archive in fifty
    const char *p = cr_psarcs[i].path;
    if (strstr(p, "/dlc/") && i % 50) continue;
    zlib_archive(p), archives++;
  }
  printf("zlib: %llu blocks, %.1f MB inflated (made-up, and %d archives); the game's %.3f s, zlib-ng's %.3f s\n",
         (unsigned long long)z_blocks, (double)z_bytes / 1e6, archives, z_game, z_mine);
}

// --- 7-Zip ------------------------------------------------------------------------------------------------------
void rs_sevenzip_test(int mode, uint64_t counts[2]);  // overrides/mods/sevenzip.c: 0 the game's, 1 native, 2 both
int rsl_install_hooks(void);

typedef struct {  // the SDK's ILookInStream, over memory
  int (*look)(void *, const void **, size_t *);
  int (*skip)(void *, size_t);
  int (*read)(void *, void *, size_t *);
  int (*seek)(void *, int64_t *, int);
  const uint8_t *data;
  size_t n, at, piece;
} mem_stream;
static int m_look(void *p, const void **buf, size_t *n) {
  mem_stream *m = p;
  size_t left = m->n - m->at, most = left < m->piece ? left : m->piece;
  if (*n > most) *n = most;
  *buf = m->data + m->at;
  return 0;
}
static int m_skip(void *p, size_t n) { return ((mem_stream *)p)->at += n, 0; }
static int m_read(void *p, void *buf, size_t *n) {
  mem_stream *m = p;
  if (*n > m->n - m->at) *n = m->n - m->at;
  memcpy(buf, m->data + m->at, *n);
  return m->at += *n, 0;
}
static int m_seek(void *p, int64_t *at, int from) {
  mem_stream *m = p;
  int64_t to = *at + (from == 0 ? 0 : from == 1 ? (int64_t)m->at : (int64_t)m->n);
  if (to < 0 || (uint64_t)to > m->n) return 8;  // SZ_ERROR_READ
  *at = to;
  return m->at = (size_t)to, 0;
}
static void *m_alloc(void *p, size_t n) { return (void)p, n ? malloc(n) : NULL; }
static void m_free(void *p, void *a) { (void)p, free(a); }
static struct { void *(*alloc)(void *, size_t); void (*free)(void *, void *); } g_alloc = {m_alloc, m_free};

typedef struct {
  int r;
  size_t size;
  unsigned long crc;
} sz_file;
static double sz_time[3];
static uint64_t sz_bytes, sz_files;
// Every file of an archive by the game's reader, its answers in *out; how many, or -1 when it doesn't open
static int sevenzip_all(const uint8_t *data, size_t n, size_t piece, int mode, sz_file **out) {
  uint64_t counts[2];
  rs_sevenzip_test(mode, counts);
  mem_stream in = {m_look, m_skip, m_read, m_seek, data, n, 0, piece};
  uint8_t archive[0x80] = {0};
  double t0 = now();
  int r = GAME(int (*)(void *, void *, void *, void *), sz_open)(archive, &in, &g_alloc, &g_alloc);
  int files = 0;
  if (r == 0) {
    memcpy(&files, archive + 0x30, 4);
    *out = calloc((size_t)files + 1, sizeof **out);
    for (int i = 0; i < files; i++) {
      uint32_t folder = 0xffffffff;
      uint8_t *buf = NULL;
      size_t room = 0, offset = 0, size = 0;
      sz_file *f = &(*out)[i];
      f->r = GAME(int (*)(const void *, void *, uint32_t, uint32_t *, uint8_t **, size_t *, size_t *, size_t *, void *, void *),
                  sz_extract)(archive, &in, (uint32_t)i, &folder, &buf, &room, &offset, &size, &g_alloc, &g_alloc);
      sz_time[mode] += now() - t0;
      if (f->r == 0 && offset + size <= room) f->size = size, f->crc = crc32(0, buf + offset, (uInt)size);
      free(buf);
      t0 = now();
    }
  }
  GAME(void (*)(void *, void *), sz_free)(archive, &g_alloc);
  return r ? -1 : files;
}

static void sevenzip_three_ways(const uint8_t *data, size_t n, size_t piece, const char *what, int k) {
  sz_file *a[3] = {NULL, NULL, NULL};
  int files[3];
  for (int mode = 0; mode < 3; mode++) files[mode] = sevenzip_all(data, n, piece, mode, &a[mode]);
  for (int mode = 1; mode < 3; mode++) {
    CHECK(files[mode] == files[0], "7-Zip: %s %d: %d files, %d with the native decoder", what, k, files[0], files[mode]);
    for (int i = 0; i < files[0] && files[mode] == files[0]; i++)
      CHECK(a[0][i].r == a[mode][i].r && a[0][i].size == a[mode][i].size && a[0][i].crc == a[mode][i].crc,
            "7-Zip: %s %d, file %d: the game's %d, %zu bytes; mode %d: %d, %zu", what, k, i, a[0][i].r, a[0][i].size, mode,
            a[mode][i].r, a[mode][i].size);
  }
  for (int i = 0; i < files[0]; i++) sz_files++, sz_bytes += a[0][i].size;
  for (int mode = 0; mode < 3; mode++) free(a[mode]);
}

static void sevenzip_cases(const char *game) {
  if (!game) return;
  if (rsl_install_hooks() <= 0) CHECK(0, "no hook points");
  GAME(void (*)(void), sz_crc_table)();
  static const char *const in[] = {"cache.psarc", "Update/patcharchives.psarc"};
  int archives = 0;
  uint64_t damaged = 0;
  for (int k = 0; k < 2; k++) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", game, in[k]);
    cr_psarc a;
    if (cr_psarc_open(path, &a)) continue;
    for (uint32_t e = 1; e < a.nent; e++) {
      uint32_t n;
      uint8_t *z = cr_psarc_entry(path, &a, e, &n);
      if (z && n > 64 && !memcmp(z, "7z\xbc\xaf\x27\x1c", 6)) {
        archives++;
        sevenzip_three_ways(z, n, 1 << 14, "archive", archives);  // as the game's own stream gives it
        double kept[3];
        uint64_t files = sz_files, bytes = sz_bytes;
        memcpy(kept, sz_time, sizeof kept);
        if (n < 1000000) sevenzip_three_ways(z, n, 7, "archive, 7 bytes at a time,", archives);
        uint64_t lists;  // where the packed data end and the archive's lists begin
        memcpy(&lists, z + 12, 8);
        uint8_t *bad = malloc(n);
        for (int d = 0; d < (n < 1000000 ? 12 : 1) && lists > 16 && lists + 32 < n; d++, damaged++) {
          memcpy(bad, z, n);
          for (uint64_t j = 0; j <= lists / 3000; j++) bad[32 + (((uint64_t)rand() << 16) ^ (uint64_t)rand()) % lists] ^= (uint8_t)(1 << rand() % 8);
          sevenzip_three_ways(bad, n, 1 << 14, "a damaged archive", d);
        }
        free(bad);
        memcpy(sz_time, kept, sizeof kept);
        sz_files = files, sz_bytes = bytes;
      }
      free(z);
    }
    cr_psarc_close(&a);
  }
  uint64_t counts[2];
  rs_sevenzip_test(1, counts);
  CHECK(counts[1] == 0, "7-Zip: %llu calls differ", (unsigned long long)counts[1]);
  printf("7-Zip: %d archives, %llu files, %.1f MB, and %llu damaged ones; %llu calls compared; the game's %.3f s, the Linux "
         "build's %.3f s\n", archives, (unsigned long long)sz_files, (double)sz_bytes / 1e6, (unsigned long long)damaged,
         (unsigned long long)counts[0], sz_time[0], sz_time[1]);
}

// --- the time of the AES modes alone --------------------------------------------------------------------------
static void aes_times(void) {
  const uint32_t n = 4 << 20;
  uint8_t *in = malloc(n + 16), *out = malloc(n);
  for (uint32_t i = 0; i < n + 16; i++) in[i] = (uint8_t)(i * 2654435761u >> 24);
  crypto_api game = game_api(), mine = linux_api();
  double t0 = now();
  game.ctr(in, n + 16, ck.psarc_hex, 0x41, out, n);
  double t1 = now();
  mine.ctr(in, n + 16, ck.psarc_hex, 0x41, out, n);
  double t2 = now();
  game.cfb(in, n, ck.psarc_hex, 0x41, out);
  double t3 = now();
  mine.cfb(in, n, ck.psarc_hex, 0x41, out);
  double t4 = now();
  printf("AES on 4 MB: CTR the game's %.1f ms, the Linux build's %.1f ms; CFB %.1f ms, %.1f ms\n", (t1 - t0) * 1e3,
         (t2 - t1) * 1e3, (t3 - t2) * 1e3, (t4 - t3) * 1e3);
  free(in), free(out);
}

// --- text -------------------------------------------------------------------------------------------------------
// The string: its text in place or a pointer to it, where the text ends, and where its room does (in place: the
// address of the end's own field)
typedef struct {
  union {
    uint8_t in_place[16];
    const uint8_t *text;
  };
  const uint8_t *end;
  const void *room;
} small_string;
typedef uint64_t (*length_fn)(const small_string *);
typedef uint8_t *(*char_at_fn)(uint8_t *out, const small_string *, uint64_t number);

static void text_cases(void) {
  static const char *const longer[] = {"\xc3\xa9", "\xe2\x82\xac", "\xf0\x9f\x8e\xb8", "\xc2\xa0"};
  static uint8_t room[256];
  srandom(5);
  for (int k = 0; k < 20000; k++) {
    small_string s;
    size_t want = (size_t)random() % (k & 1 ? 12 : 200), n = 0;
    uint8_t *t = k & 1 ? s.in_place : room + 1;
    while (n < want) {
      const char *c = longer[random() % 4];
      if (random() % 15 || n + strlen(c) > want) t[n++] = (uint8_t)(32 + random() % 95);
      else memcpy(t + n, c, strlen(c)), n += strlen(c);
    }
    t[n] = 0;
    s.end = t + n;
    if (k & 1) s.room = &s.end;
    else s.text = t, s.room = t + n + 1;
    uint64_t length = GAME(length_fn, efd_str_length)(&s);
    CHECK(length == utf8_count(t, s.end, 1), "a text of %zu bytes has %llu characters", n, (unsigned long long)length);
    for (uint64_t number = 0; number <= length; number++) {
      uint8_t a[8] = {7, 7, 7, 7, 7, 7, 7, 7}, b[8] = {7, 7, 7, 7, 7, 7, 7, 7};
      GAME(char_at_fn, efd_str_char_at)(a, &s, number);
      utf8_take(b, utf8_at(t, s.end, number, 1));
      CHECK(!memcmp(a, b, 8), "character %llu of a text of %zu bytes", (unsigned long long)number, n);
    }
  }
}

// --- a file among all that is mounted --------------------------------------------------------------------------------
// An archive as the game's code reads it: its table's flags; its buckets of {next, the path's MD5, the entry}; its
// priority; its lock; and its file, of which the game asks whether it is open
typedef struct node {
  struct node *next;
  uint8_t md5[16];
  uint64_t entry;
} node;
typedef struct {
  uint8_t contents[64], archive[256];
  node *buckets[37], nodes[40];
} made_archive;
// Another file system, with functions of the test's own: it has every path whose length it divides
typedef struct {
  const void *const *vtable;
  int refs, priority;
  size_t divides;
  uint64_t asked;
} made_fs;
static void ref_add(made_fs *f) { f->refs++; }
static int ref_drop(made_fs *f) { return --f->refs; }
static uint32_t fs_priority(const made_fs *f) { return (uint32_t)f->priority; }
static int fs_exists(made_fs *f, const char *path) { return f->asked++, strlen(path) % f->divides == 0; }
static int fs_yes(void) { return 1; }
static struct opened {
  made_fs *fs;
  const char *path;
} fs_opened;
static int fs_open(made_fs *f, const char *path, void **out) {
  fs_opened = (struct opened){f, path};
  *out = &fs_opened;
  return strlen(path) % 3 != 0;  // (one that fails to open is the game's to say so)
}
static const void *const fs_vtable[12] = {0, 0, (void *)ref_add, (void *)ref_drop, (void *)fs_priority, (void *)fs_open,
                                          0, (void *)fs_exists, 0, 0, (void *)fs_yes};

void RC_FN(archive_find)(rc_ctx *);
void RC_FN(files_exists)(rc_ctx *);
void RC_FN(files_open)(rc_ctx *);
static uint64_t native(void (*fn)(rc_ctx *), const void *self, const char *path, void *out) {
  uint64_t stack[8] = {0};
  rc_ctx c;
  memset(&c, 0, sizeof c);
  c.r[4] = (uint64_t)(uintptr_t)&stack[4], c.r[7] = (uint64_t)(uintptr_t)self, c.r[6] = (uint64_t)(uintptr_t)path;
  c.r[2] = (uint64_t)(uintptr_t)out;
  fn(&c);
  CHECK(c.r[4] == (uint64_t)(uintptr_t)&stack[5], "a native function's return address");
  return c.r[0];
}
#define PATHS 600
static const char *made_path(char *s, int k) {  // some very long
  sprintf(s, "Manifests/songs_dlc_%d%s%d.hsan", k, k & 1 ? "\\" : "/Songs_DLC_", k * 7);
  if (k % 50 == 9) memset(s + strlen(s), 'l', 700), s[700] = 0;
  return s;
}

static made_archive made[300];
static made_fs others[] = {{fs_vtable, 1, 0, 7, 0}, {fs_vtable, 1, 1, 11, 0}, {fs_vtable, 1, 1, 13, 0},
                           {fs_vtable, 1, 9, 97, 0}};
static uint64_t others_asked(void) { return others[0].asked + others[1].asked + others[2].asked + others[3].asked; }
static void make_archives(void) {
  static made_fs file = {fs_vtable, 1, 0, 1, 0};
  static uint8_t lock[0x50] __attribute__((aligned(16)));
  pthread_mutexattr_t recursive;
  pthread_mutexattr_init(&recursive), pthread_mutexattr_settype(&recursive, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init((pthread_mutex_t *)lock, &recursive);
  char s[1600];
  for (int k = 0; k < 300; k++) {
    made_archive *m = &made[k];
    int small = random() % 3 != 0;
    m->contents[RC_OFF(archive_flags)] = (uint8_t)small;
    *(uint64_t *)m->archive = RC_ADDR(archive_vtable);
    *(int *)(m->archive + 8) = 1;
    *(void **)(m->archive + 0x20) = &file, *(void **)(m->archive + 0x60) = lock;
    *(void **)(m->archive + RC_OFF(archive_contents)) = k % 20 == 7 ? NULL : m->contents;
    int nbuckets = 1 + (int)(random() % 37);
    *(void **)(m->archive + RC_OFF(archive_files)) = m->buckets;
    *(void **)(m->archive + RC_OFF(archive_files) + 8) = m->buckets + nbuckets;
    for (int i = 0; i < 40; i++) {  // (forty of the paths, by the game's own MD5s of them)
      node *n = &m->nodes[i];
      made_path(s, (int)(random() % PATHS));
      if (small) GAME(void (*)(char *), path_fold)(s);
      for (char *p = s; *p; p++) if (*p == '\\') *p = '/';
      uint8_t *object = GAME(uint8_t *(*)(const char *, int), path_intern)(s, -1);
      memcpy(n->md5, object + RC_OFF(path_obj_md5), 16);
      GAME(int (*)(void *), path_release)(object);
      uint32_t w[4];
      memcpy(w, n->md5, 16);
      node **b = &m->buckets[((uint64_t)w[0] + w[1] + w[2] + w[3]) % (unsigned)nbuckets];
      n->entry = (uint64_t)(k * 100 + i + 1), n->next = *b, *b = n;
    }
  }
}

static void archive_cases(void) {
  char s[1600];
  unsigned found = 0, asked = 0;
  for (int k = 0; k < PATHS; k++) {
    made_path(s, k);
    for (int i = 0; i < 60; i++, asked++) {
      uint64_t want = GAME(uint64_t (*)(const void *, const char *), archive_find)(made[i].archive, s);
      CHECK(native(RC_FN(archive_find), made[i].archive, s, NULL) == want, "path %d in archive %d", k, i);
      found += want != 0;
    }
  }
  CHECK(found > asked / 40 && found < asked / 5, "%u of %u found", found, asked);
  printf("archives: %u questions, %u of a file that is there\n", asked, found);
}

// Trees of file systems, made and mounted by the game's own functions: none to 300 archives and the test's own four, of
// one priority or of several, at the root and at folders
static void files_cases(void) {
  char s[1700];
  unsigned opened = 0, asked = 0;
  uint64_t by_game = 0, by_native = 0;
  double times[2] = {0, 0};  // the game's and the native ones', on the trees of 300
  int *refs = (int *)(GAME(uint8_t *(*)(const char *, int), path_intern)("manifests", -1) + RC_OFF(path_obj_refs));
  for (int k = 0; k < 24; k++) {
    uint8_t *files = calloc(1, 0x100);
    GAME(void (*)(void *, int), files_make)(files, 0);
    int n = (int[]){0, 1, 2, 16, 17, 40, 120, 300}[k % 8], priorities = 1 + k / 8;
    for (int i = 0; i < n + 4; i++) {
      void *fs = i < n ? (void *)made[i].archive : (void *)&others[i - n];
      if (i >= n && (k + i) % 3 == 0) continue;
      if (i < n) *(int *)(made[i].archive + RC_OFF(archive_priority)) = (int)(random() % priorities) * 4;
      const char *folder = i % 5 ? "" : i % 2 ? "Manifests/" : "manifests/deep";
      GAME(void (*)(void *, const char *, void *const *), files_mount)(files, folder, &fs);
    }
    for (int q = 0; q < PATHS; q++) {
      made_path(s, q);
      const char *deep = random() % 2 ? "manifests/deep/" : "manifests\\deep/";
      if (random() % 3 == 0) memmove(s + 15, s, strlen(s) + 1), memcpy(s, deep, 15);
      if (random() % 50 == 0) *s = 0;
      uint64_t before = others_asked();
      double t0 = now();
      int has = GAME(int (*)(void *, const char *), files_exists)(files, s) & 0xff;
      void *file[2] = {0, 0};
      int ok = GAME(int (*)(void *, const char *, void **), files_open)(files, s, &file[0]) & 0xff;
      times[0] += n == 300 ? now() - t0 : 0;
      struct opened was = fs_opened;
      fs_opened = (struct opened){0};
      uint64_t between = others_asked();
      int held = *refs;
      t0 = now();
      int native_has = (int)native(RC_FN(files_exists), files, s, NULL);
      int native_ok = (int)native(RC_FN(files_open), files, s, &file[1]);
      times[1] += n == 300 ? now() - t0 : 0;
      CHECK(native_has == has, "tree %d: path %d is there: %d", k, q, has);
      CHECK(native_ok == ok, "tree %d: path %d opens: %d", k, q, ok);
      CHECK(*refs == held, "tree %d: %d references to a folder's name are left", k, *refs - held);
      by_game += between - before;
      by_native += others_asked() - between;
      if (file[0] == &fs_opened || file[1] == &fs_opened)
        CHECK(file[0] == file[1] && was.fs == fs_opened.fs && was.path == fs_opened.path, "tree %d: path %d of another",
              k, q);
      else if (file[0] || file[1])  // (the archive and the entry)
        CHECK(file[0] && file[1] && !memcmp((char *)file[0] + 0x10, (char *)file[1] + 0x10, 16),
              "tree %d: path %d of another archive", k, q);
      fs_opened = (struct opened){0};
      asked++, opened += file[0] != 0;
    }
    int depth = *(int *)(*(uint8_t **)(files + RC_OFF(files_lock)) + RC_OFF(rmutex_depth));
    CHECK(!depth, "tree %d: its lock is held %d times", k, depth);
  }
  CHECK(opened > asked / 3, "%u of %u opened", opened, asked);
  // (a priority with two that have the file is asked twice; how often that is, the order of a hash set decides)
  CHECK(by_native <= by_game + by_game / 10, "the test's file systems are asked %llu times, by the game %llu",
        (unsigned long long)by_native, (unsigned long long)by_game);
  printf("files: %u paths asked of 24 trees, %u opened; two questions of 300 archives: the game's %.1f us, the native %.1f us\n",
         asked, opened, times[0] / (3 * PATHS) * 1e6, times[1] / (3 * PATHS) * 1e6);
}

// And once more as with RS_NATIVE_ARCHIVES=0, which the native functions read at their first call
static void mounted_cases(void) {
  srandom(6);
  GAME(void (*)(void), path_table_make)();
  make_archives();
  fflush(stdout);
  pid_t off = fork();
  if (!off) {
    setenv("RS_NATIVE_ARCHIVES", "0", 1);
    checks = failures = 0;
    archive_cases();
    files_cases();
    fflush(stdout);
    _exit(failures != 0);
  }
  int status;
  CHECK(waitpid(off, &status, 0) == off && !status, "the look-ups with RS_NATIVE_ARCHIVES=0");
  archive_cases();
  files_cases();
}

int main(int argc, char **argv, char **envp) {
  if (argc < 2) {
    fprintf(stderr, "usage: crypto_test IMAGE [GAME_DIR]\n");
    return 2;
  }
  setenv("RS_DARWIN_LOG", "0", 1);
  rsl_info info;
  if (rsl_load(argv[1], 0, &info)) return 1;
  rsl_direct_image(info.lo, info.hi);
  rsl_run_initializers(argc, argv, envp);
  CHECK(info.unwind, "the image's unwind tables are not registered: Crypto++'s exceptions would end the process");
  crypto_keys_load(image_at);
  crypto_real_init(argc > 2 ? argv[2] : NULL);
  printf("crypto test: the game's folder %s: %d archives, %d songs' files\n", argc > 2 ? argv[2] : "not given",
         cr_npsarcs, cr_nsngs);
  aes_cases();
  aes_times();
  zlib_cases();
  sevenzip_cases(argc > 2 ? argv[2] : NULL);
  text_cases();
  mounted_cases();
  if (failures) printf("crypto test: %d of %d checks failed\n", failures, checks);
  else printf("crypto test: all %d checks passed\n", checks);
  return failures != 0;
}
