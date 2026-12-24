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
// - The time each side takes, for the record (PERFORMANCE.md).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

#include "crypto_cases.h"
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
  if (failures) printf("crypto test: %d of %d checks failed\n", failures, checks);
  else printf("crypto test: all %d checks passed\n", checks);
  return failures != 0;
}
