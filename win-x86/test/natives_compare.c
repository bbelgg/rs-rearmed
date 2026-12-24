// Learn & Play's native libraries held to the game's own code, translated, in one process: every function of
// win32_crypto.c, and of win32_zlib.c's inflate side, called twice with the same memory, switched to the game's own and
// to the native one, and the answers, the memory and the stack compared; and the 7-Zip archives of a start unpacked by
// the game's own reader with and without the hooks of overrides/mods/sevenzip.c.
//
//   natives_compare IMAGE DLLS [GAME_DIR]
//     IMAGE     the game's code image (lp_game.exe beside the program, build/image of an install)
//     DLLS      the folder with Microsoft's msvcr100.dll and msvcp100.dll, for a build that has them (LP_MSCRT=1)
//     GAME_DIR  the game's folder, read only: its archives' tables, blocks and films, its songs, and the 7-Zip
//               archives in its cache.psarc and the overlay's
//   env NATIVES_SEED=N: other made-up inputs for zlib and after it
//
// Built by natives_compare.sh beside this file, with the translation of an install's build and the program's own host
// part. The encryption's cases are the Mac's (shims/game/test/crypto_cases.h). zlib's are made-up streams, whole, in
// pieces and damaged. The 7-Zip archives are also given a few bytes at a time, and damaged. Nothing of the game's is
// printed: counts, times, and for a difference the number of the case.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_guestobj.h"
#include "win32_native.h"

// The game's z_stream (zlib 1.2.7 for 32 bits)
typedef struct {
  uint32_t next_in, avail_in, total_in, next_out, avail_out, total_out, msg, state, zalloc, zfree, opaque, data_type, adler, reserved;
} stream32;

// The names crypto_cases.h reads the Mac's keys by, that this game has no global for: numbers this file answers
enum { AT_SNG_DSA_LEN = 16, AT_SNG_AES_LEN = 32, AT_PKG_DSA_LEN = 48, AT_IV = 64, AT_PKG_AES = 128, AT_PREVIEW = 192 };
#define RC_ADDR_key_sng_dsa_blob_len AT_SNG_DSA_LEN
#define RC_ADDR_key_sng_aes_blob_len AT_SNG_AES_LEN
#define RC_ADDR_key_pkg_dsa_blob_len AT_PKG_DSA_LEN
#define RC_ADDR_psarc_key_iv AT_IV
#define RC_ADDR_key_pkg_aes AT_PKG_AES
#define RC_ADDR_key_preview AT_PREVIEW
#include "crypto_cases.h"

static rc_ctx *C;
static uint64_t checks, fails;
static void differ(const char *what, int n) {
  if (fails++ < 40) fprintf(stderr, "DIFFERS %s (%d)\n", what, n);
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static uint32_t galloc(uint32_t n) {
  uint32_t g = w32_galloc(n);
  if (!g) fprintf(stderr, "no guest memory\n"), exit(2);
  return g;
}

#define ROOM (24u << 20)
#define PAGE 65536u  // (the largest a Linux has)
// Where a block of up to ROOM bytes has to end: at a page nothing may touch, so a byte read or written past it ends the run
static uint32_t edge(void) {
  uint32_t end = (galloc(ROOM + 3 * PAGE) + ROOM + 2 * PAGE) & ~(PAGE - 1);
  if (mprotect(RC32_H(end), PAGE, PROT_NONE)) perror("mprotect"), exit(2);
  return end;
}

// --- a call as the game makes it: the arguments on the guest's stack, some in registers, a return address; what a
// callee has to keep is checked
enum { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };
#define BACK 0x00c0ffeeu
static double spent[2];
static uint32_t regs[8];
static uint32_t run(rc_fn f, const char *name, const uint32_t *a, int n) {
  uint32_t esp = (uint32_t)C->r[4], sp = esp - 4 * (uint32_t)(n + 1);
  memcpy(RC32_H(sp + 4), a, 4 * (size_t)n);
  w32_wr32(sp, BACK);
  for (int k = 0; k < 8; k++) C->r[k] = regs[k];
  C->r[EBX] = 0x11111111, C->r[EBP] = 0x22222222, C->r[ESI] = 0x33333333, C->r[EDI] = 0x44444444;
  C->r[4] = sp;
  C->ret_to = 0;
  f(C);
  if (C->ret_to != BACK || (uint32_t)C->r[4] != sp + 4) differ(name, -1);
  if (C->r[EBX] != 0x11111111 || C->r[EBP] != 0x22222222 || C->r[ESI] != 0x33333333 || C->r[EDI] != 0x44444444) differ(name, -2);
  C->r[4] = esp;
  return (uint32_t)C->r[0];
}
// The game's own or the native one, by the switches, as the game's functions call each other by the same names
static uint32_t run_as(int native, rc_fn f, const char *name, const uint32_t *a, int n) {
  w32_native_crypto.mode = w32_native_inflate.mode = native ? W32_NATIVE : W32_GAMES_OWN;
  double t = now();
  uint32_t r = run(f, name, a, n);
  spent[native] += now() - t;
  return r;
}
// (a name is pasted here at once: zlib's are macros too, zlib-ng's own names for them. A translation without the
// game's own function doesn't link)
#define HAVE(name) \
  void RC_FN_##name(rc_ctx *c); \
  void RC_WFN_##name(rc_ctx *c); \
  __attribute__((used)) static const rc_fn own_##name = RC_WFN_##name;
HAVE(rsg_cryptopp_aes_ctr_decrypt) HAVE(rsg_cryptopp_aes_cfb_decrypt) HAVE(rsg_cryptopp_dsa_sha1_verify)
HAVE(rsg_rijndael_key_setup_enc) HAVE(rsg_rijndael_key_setup_dec) HAVE(rsg_rijndael_encrypt) HAVE(rsg_rijndael_decrypt)
HAVE(uncompress) HAVE(crc32) HAVE(inflateInit_) HAVE(inflate) HAVE(inflateReset) HAVE(inflateEnd)
#define RUN(native, name, ...) \
  run_as(native, RC_FN_##name, #name, (uint32_t[]){__VA_ARGS__}, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4))

// --- the encryption --------------------------------------------------------------------------------------------
static uint32_t e_in, e_out, e_out2;  // the ends of an input's block and of either side's output
static uint32_t g_out, g_small;
static int side;  // whose functions the calls below go to
static int c_setup(uint32_t *rk, const uint8_t *key, int bits, int dec) {
  if (bits != 256) return (dec ? rsg_rijndael_key_setup_dec : rsg_rijndael_key_setup_enc)(rk, key, bits);  // the game has no other
  memcpy(RC32_H(g_small), key, 32);
  uint32_t g_rk = g_small + 64;
  memset(RC32_H(g_rk), 0x5a, 256);
  regs[EAX] = g_small, regs[ECX] = dec ? 0 : g_rk;
  int nr = (int)(dec ? RUN(side, rsg_rijndael_key_setup_dec, g_rk)
                     : run_as(side, RC_FN_rsg_rijndael_key_setup_enc, "key_setup_enc", regs, 0));
  memcpy(rk, RC32_H(g_rk), 256);
  return nr;
}
static int c_enc_setup(uint32_t *rk, const uint8_t *key, int bits) { return c_setup(rk, key, bits, 0); }
static int c_dec_setup(uint32_t *rk, const uint8_t *key, int bits) { return c_setup(rk, key, bits, 1); }
static void c_block(const uint32_t *rk, int nr, const uint8_t *in, uint8_t *out, int dec) {
  uint32_t g_rk = g_small + 64, g_i = g_small + 512, g_o = g_small + 528;
  memcpy(RC32_H(g_rk), rk, 4 * 4 * (size_t)(nr + 1));
  memcpy(RC32_H(g_i), in, 16);
  regs[EAX] = g_rk, regs[ECX] = g_i;
  if (dec) RUN(side, rsg_rijndael_decrypt, (uint32_t)nr, g_o);
  else RUN(side, rsg_rijndael_encrypt, (uint32_t)nr, g_o);
  memcpy(out, RC32_H(g_o), 16);
}
static void c_enc(const uint32_t *rk, int nr, const uint8_t *in, uint8_t *out) { c_block(rk, nr, in, out, 0); }
static void c_dec(const uint32_t *rk, int nr, const uint8_t *in, uint8_t *out) { c_block(rk, nr, in, out, 1); }
static uint32_t put_key(const char *hex, uint32_t n) {  // with a byte past it: the caller may count the NUL
  memcpy(RC32_H(g_small), hex, n < 3000 ? n : 3000);
  return g_small;
}
static bool c_ctr(const uint8_t *data, uint64_t len, const char *hex, uint32_t hl, uint8_t *out, uint32_t room) {
  if (len > ROOM || room > ROOM) return false;
  uint32_t g_in = e_in - (uint32_t)len;
  memcpy(RC32_H(g_in), data, len);
  memcpy(RC32_H(g_out), out, room + 32);
  bool r = (uint8_t)RUN(side, rsg_cryptopp_aes_ctr_decrypt, g_in, (uint32_t)len, put_key(hex, hl), hl, g_out, room);
  memcpy(out, RC32_H(g_out), room + 32);
  return r;
}
static bool c_cfb(const uint8_t *in, uint32_t len, const char *hex, uint32_t hl, uint8_t *out) {
  if (len > ROOM) return false;
  int same = in == out;
  uint32_t g_in = e_in - len;
  memcpy(RC32_H(g_in), in, len);
  if (!same) memcpy(RC32_H(g_out), out, len + 32);
  bool r = (uint8_t)RUN(side, rsg_cryptopp_aes_cfb_decrypt, g_in, len, put_key(hex, hl), hl, same ? g_in : g_out);
  memcpy(out, RC32_H(same ? g_in : g_out), same ? len : len + 32);
  return r;
}
static bool c_dsa(const uint8_t *data, uint32_t len, const char *hex) {
  size_t n = strlen(hex) + 1;
  if (len > ROOM || n > 65536) return false;
  uint32_t g_in = e_in - len;
  memcpy(RC32_H(g_in), data, len);
  memcpy(RC32_H(g_out), hex, n);
  return (uint8_t)RUN(side, rsg_cryptopp_dsa_sha1_verify, g_in, len, g_out);
}
static void c_preview(uint8_t *b, size_t n) {
  uint32_t rk[64];
  int nr = c_dec_setup(rk, ck.preview, 256);
  for (size_t i = 0; i + 16 <= n; i += 16) {
    uint8_t t[16];
    memcpy(t, b + i, 16);
    c_dec(rk, nr, t, b + i);
  }
}
static const uint8_t *at(uint64_t vm) {
  static const uint32_t sng_dsa = 0x4e7, sng_aes = 0x44, pkg_dsa = 0x4e6;  // the immediates of the game's calls
  static uint8_t made_up[32], iv[16];
  switch (vm) {
    case AT_SNG_DSA_LEN: return (const uint8_t *)&sng_dsa;
    case AT_SNG_AES_LEN: return (const uint8_t *)&sng_aes;
    case AT_PKG_DSA_LEN: return (const uint8_t *)&pkg_dsa;
    case AT_IV:  // (as win32_crypto.c reads it)
      for (int k = 0; k < 4; k++) memcpy(iv + 4 * k, RC32_H(RC_ADDR(rsg_cryptopp_aes_cfb_decrypt) + 0x12e + 7 * (uint32_t)k), 4);
      return iv;
    case AT_PKG_AES:
    case AT_PREVIEW:
      for (int k = 0; k < 32; k++) made_up[k] = (uint8_t)(k * 37 + vm);
      return made_up;
  }
  return RC32_H((uint32_t)vm);
}

static void encryption(const char *game) {
  static const int groups[] = {CR_RIJNDAEL, CR_CTR, CR_CFB, CR_DSA, CR_PSARC, CR_SNG, CR_PREVIEW};
  e_in = edge(), g_out = galloc(ROOM + 64), g_small = galloc(4096);
  crypto_keys_load(at);
  cr_songs_suffix = "_p.psarc", cr_songs_dir = "/bin/generic/";
  crypto_real_init(game);
  cr_dsa_keys_init();
  crypto_api api = {.ks_enc = c_enc_setup, .ks_dec = c_dec_setup, .enc = c_enc, .dec = c_dec, .ctr = c_ctr, .cfb = c_cfb,
                    .dsa = c_dsa, .preview_ecb = c_preview};
  char *tx = NULL;
  for (size_t k = 0; k < sizeof groups / sizeof *groups; k++) {
    int g = groups[k], cases = crypto_group_cases(g), differs = 0;
    spent[0] = spent[1] = 0;
    for (int i = 0; i < cases; i++) {
      side = 0;
      crypto_run_case(&api, g, i);
      tx = realloc(tx, efd_tx_len + 1);
      memcpy(tx, efd_tx, efd_tx_len + 1);
      side = 1;
      crypto_run_case(&api, g, i);
      checks++;
      if (strcmp(tx, efd_tx)) differ(crypto_group_names[g], i), differs++;
    }
    printf("%-9s %5d cases, %d differ; in the functions: the game's %.3f s, native %.3f s\n", crypto_group_names[g], cases,
           differs, spent[0], spent[1]);
  }
  free(tx);
  // (a song file cut off inside its counter block, which the original reads on past: a failed song)
  side = 1;
  uint8_t cut[64] = {0}, out[64] = {0};
  for (uint32_t n = 0; n < 16; n++, checks++)
    if (c_ctr(cut, n, ck.sng_aes, 0x40, out, n)) differ("a cut file", (int)n);
}

// --- zlib ------------------------------------------------------------------------------------------------------
static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5; return rng; }

// uncompress by both: the answer, the length and what it made. room: the destination's
static uint64_t z_blocks, z_bytes;
static void whole_both(const uint8_t *z, uint32_t n, uint32_t room, const char *what, int k) {
  if (n > ROOM || room > ROOM) return;
  uint32_t len[2], made[2] = {e_out - room, e_out2 - room}, g_in = e_in - n, g_len = g_small;
  int32_t r[2];
  memcpy(RC32_H(g_in), z, n);
  for (int s = 0; s < 2; s++) {
    w32_wr32(g_len, room);
    r[s] = (int32_t)RUN(s, uncompress, made[s], g_len, g_in, n);
    len[s] = w32_rd32(g_len);
  }
  checks++, z_blocks++, z_bytes += room;
  if (r[0] != r[1] || len[0] != len[1] || (r[0] == Z_OK && memcmp(RC32_H(made[0]), RC32_H(made[1]), len[0]))) {
    differ(what, k);
    if (fails < 10) fprintf(stderr, "  the game's %d, %u; native %d, %u; of %u bytes into %u\n", r[0], len[0], r[1], len[1], n, room);
  }
}

// A stream through both in the same pieces, and every field compared after each call. style: how the pieces come
enum { IN_32, IN_4096, IN_RANDOM, IN_ALL, STYLES };
static void stream_both(const uint8_t *z, uint32_t n, uint32_t room, int style, const char *what, int k) {
  if (n > ROOM || room > ROOM) return;
  uint32_t g_z = g_small + 1024, g_version = g_small + 2048, g_in = e_in - n;
  strcpy(RC32_H(g_version), "1.2.7");
  memcpy(RC32_H(g_in), z, n);
  stream32 *s[2] = {RC32_H(g_z), RC32_H(g_z + 64)};
  uint32_t out[2] = {e_out - room, e_out2 - room};
  int32_t r[2] = {0, 0};
  memset(s[0], 0, 128);
  for (int i = 0; i < 2; i++) {
    s[i]->zalloc = 0, s[i]->zfree = 0;
    r[i] = (int32_t)RUN(i, inflateInit_, g_z + 64 * (uint32_t)i, g_version, 0x38);
  }
  checks++;
  if (r[0] != r[1] || !s[0]->state || !s[1]->state || s[0]->adler != s[1]->adler) differ("inflateInit_", k);
  uint32_t at = 0, made = 0;
  int ended = 0, failed = 0;
  for (int turn = 0; turn < 200000 && !ended; turn++) {
    if (style == IN_RANDOM && turn && rnd() % 200 == 0) {  // started over, as Scaleform does to go back
      for (int i = 0; i < 2; i++) r[i] = (int32_t)RUN(i, inflateReset, g_z + 64 * (uint32_t)i);
      if (r[0] != r[1] || s[0]->total_out != s[1]->total_out || s[0]->total_in != s[1]->total_in || s[0]->adler != s[1]->adler) differ("inflateReset", k);
      s[0]->avail_in = s[1]->avail_in = 0, at = 0, made = 0;
    }
    uint32_t in = 0, give = s[0]->avail_out;
    if (!s[0]->avail_in) in = style == IN_32 ? 32 : style == IN_4096 ? 4096 : style == IN_ALL ? n : rnd() % 700;
    if (in > n - at) in = n - at;
    if (!give || style == IN_RANDOM) give = style == IN_RANDOM ? rnd() % 3000 : style == IN_4096 ? 8192 : room - made;
    if (give > room - made) give = room - made;
    int flush = style == IN_32 || style == IN_4096 ? Z_SYNC_FLUSH : style == IN_ALL ? Z_FINISH : (int[]){0, 1, 2, 4, 5}[rnd() % 5];
    for (int i = 0; i < 2; i++) {
      if (!s[i]->avail_in) s[i]->next_in = g_in + at, s[i]->avail_in = in;
      s[i]->next_out = out[i] + made, s[i]->avail_out = give;
      r[i] = (int32_t)RUN(i, inflate, g_z + 64 * (uint32_t)i, (uint32_t)flush);
    }
    at = s[0]->next_in - g_in;
    uint32_t got = give - s[0]->avail_out;
    checks++;
    stream32 a = *s[0], b = *s[1];
    const char *ma = a.msg ? RC32_H(a.msg) : "", *mb = b.msg ? RC32_H(b.msg) : "";
    if (r[0] != r[1] || a.next_in != b.next_in || a.avail_in != b.avail_in || a.total_in != b.total_in || a.avail_out != b.avail_out ||
        a.total_out != b.total_out || a.next_out - out[0] != b.next_out - out[1] || a.adler != b.adler || strcmp(ma, mb) ||
        memcmp(RC32_H(out[0] + made), RC32_H(out[1] + made), got)) {
      differ(what, k);
      if (fails < 10)
        fprintf(stderr, "  call %d (flush %d): the game's %d, in %u, out %u, \"%s\"; native %d, in %u, out %u, \"%s\"\n", turn, flush,
                r[0], a.total_in, a.total_out, ma, r[1], b.total_in, b.total_out, mb);
      break;
    }
    made += got;
    ended = r[0] != Z_OK && !(r[0] == Z_BUF_ERROR && (at < n || a.avail_in) && made < room);
    if (ended && r[0] == Z_DATA_ERROR && !failed++) ended = 0;  // (asked once more after an error)
    if (r[0] == Z_OK && !got && !in && !a.avail_in && at >= n) ended = 1;
  }
  for (int i = 0; i < 2; i++) r[i] = (int32_t)RUN(i, inflateEnd, g_z + 64 * (uint32_t)i);
  if (r[0] != r[1] || s[0]->state != s[1]->state) differ("inflateEnd", k);
}

static void zlib_made_up(void) {
  static uint8_t raw[300000], z[400000], bad[400000];
  for (int k = 0; k < 4000; k++) {
    uint32_t n = k < 40 ? (uint32_t)k : rnd() % (k % 10 ? 30000 : sizeof raw);
    for (uint32_t i = 0; i < n; i++)
      raw[i] = k % 4 == 0 ? (uint8_t)"{\"SongName\":\"x\",0123456789}"[rnd() % 27] : k % 4 == 1 ? (uint8_t)(i / 300)
             : k % 4 == 2 ? (uint8_t)rnd() : (uint8_t)(i % 1000 < 500 ? rnd() : 'a' + i % 5);
    uLongf zn = sizeof z;
    if (compress2(z, &zn, raw, n, k % 10) != Z_OK) differ("compress2", k);
    whole_both(z, (uint32_t)zn, n, "a stream", k);
    whole_both(z, (uint32_t)zn, n + rnd() % 100, "a stream with room", k);
    if (n) whole_both(z, (uint32_t)zn, rnd() % n, "a stream with too little room", k);
    whole_both(z, rnd() % (uint32_t)zn, n, "a cut stream", k);
    stream_both(z, (uint32_t)zn, n + (k % 3 ? 0 : 50), k % STYLES, "a stream in pieces", k);
    for (int d = 0; d < 3; d++) {  // damaged: a bit, a run, both
      memcpy(bad, z, zn);
      for (int j = 0; j <= d; j++) {
        uint8_t *at = &bad[rnd() % (d == 2 ? zn : zn < 60 ? zn : 60)];
        *at ^= (uint8_t)(1u << (rnd() % 8));
      }
      if (d == 1) {
        uint8_t *at = &bad[rnd() % zn];
        *at = (uint8_t)rnd();
      }
      whole_both(bad, (uint32_t)zn, n + 64, "a damaged stream", k);
      stream_both(bad, (uint32_t)zn, n + 64, (int)(rnd() % STYLES), "a damaged stream in pieces", k);
    }
  }
  // every header a stream can begin with, one of a stream with a dictionary and of another window among them
  static uint8_t small[600];
  uLongf sn = sizeof small;
  if (compress2(small, &sn, raw, 200, 6) != Z_OK) differ("compress2", -1);
  for (int k = 0; k < 65536; k++) {
    small[0] = (uint8_t)k, small[1] = (uint8_t)(k >> 8);
    stream_both(small, (uint32_t)sn, 200, k % 31 ? IN_ALL : IN_RANDOM, "a header", k);
    if (k % 31 == 0) whole_both(small, (uint32_t)sn, 200, "a header", k);
  }
  // the calls' own errors (6: no destination, as a file that asks for more memory than there is leaves the song's loader)
  uint32_t g_z = g_small + 1024, g_in = e_in - (uint32_t)sn;
  small[0] = 0x78, small[1] = 0x9c, memcpy(RC32_H(g_in), small, sn);
  for (int k = 0; k < 7; k++) {
    int32_t r[2];
    stream32 left[2], *z = RC32_H(g_z);
    strcpy(RC32_H(g_small + 2048), k == 1 ? "2.0" : "1.2.7");
    for (int i = 0; i < 2; i++) {
      *z = (stream32){.msg = 77};
      w32_wr32(g_small, 200);
      r[i] = k == 6 ? (int32_t)RUN(i, uncompress, 0, g_small, g_in, (uint32_t)sn)
           : k == 0 ? (int32_t)RUN(i, inflateInit_, g_z, 0, 0x38) : k == 1 ? (int32_t)RUN(i, inflateInit_, g_z, g_small + 2048, 0x38)
           : k == 2 ? (int32_t)RUN(i, inflateInit_, g_z, g_small + 2048, 0x37) : k == 3 ? (int32_t)RUN(i, inflate, g_z, 0)
           : k == 4 ? (int32_t)RUN(i, inflateReset, g_z) : (int32_t)RUN(i, inflateEnd, g_z);
      left[i] = *z;
    }
    checks++;
    if (r[0] != r[1] || !r[0] || memcmp(&left[0], &left[1], sizeof left[0])) differ("an error of a call", k);
  }
  for (int k = 0; k < 3000; k++, checks++) {
    uint32_t n = rnd() % (k % 50 ? 300 : 200000), at = e_in - n, start = k % 3 ? rnd() : 0;  // (so at any address)
    for (uint32_t i = 0; i < n; i++) *(uint8_t *)RC32_H(at + i) = (uint8_t)rnd();
    if (RUN(0, crc32, start, at, n) != RUN(1, crc32, start, at, n)) differ("crc32", k);
  }
  if (RUN(0, crc32, 5, 0, 0) != RUN(1, crc32, 5, 0, 0)) differ("crc32 of nothing", 0);
}

// Every compressed block of an archive, and its Scaleform films (a CFX or CWS file is a zlib stream after 8 bytes)
static uint64_t films;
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
      if (z > a.bsize + 16 || fread(blk, 1, z, f) != z) break;
      uint32_t want = n - got < a.bsize ? (uint32_t)(n - got) : a.bsize;
      if (z != want) whole_both(blk, z, want, "an archive's block", (int)e);
      got += want;
    }
    uint32_t len;
    uint8_t *file = n > 16 && n < 8000000 ? cr_psarc_entry(path, &a, e, &len) : NULL;
    if (file && (!memcmp(file, "CFX", 3) || !memcmp(file, "CWS", 3))) {
      uint32_t size = (uint32_t)file[4] | (uint32_t)file[5] << 8 | (uint32_t)file[6] << 16 | (uint32_t)file[7] << 24;
      films++;
      for (int style = 0; style < STYLES; style++) stream_both(file + 8, len - 8, size, style, "a film", (int)e);
    }
    free(file);
  }
  if (f) fclose(f);
  free(blk);
  cr_psarc_close(&a);
}

static void zlib_cases(void) {
  if (getenv("NATIVES_SEED") && atoi(getenv("NATIVES_SEED"))) rng = (uint32_t)atoi(getenv("NATIVES_SEED"));
  e_out = edge(), e_out2 = edge();
  spent[0] = spent[1] = 0;
  zlib_made_up();
  printf("zlib      made up: %llu blocks, %llu calls; the game's %.3f s, native %.3f s\n", (unsigned long long)z_blocks,
         (unsigned long long)checks, spent[0], spent[1]);
  spent[0] = spent[1] = 0, z_blocks = z_bytes = 0;
  int archives = 0;
  for (int i = 0; i < cr_npsarcs; i++) {  // the game's own archives but the largest, and one song in ten
    struct stat st;
    if (stat(cr_psarcs[i].path, &st) || st.st_size > 200 << 20 || (strstr(cr_psarcs[i].path, "/dlc/") && i % 10)) continue;
    zlib_archive(cr_psarcs[i].path), archives++;
  }
  printf("zlib      %d archives: %llu blocks, %.1f MB, %llu films; the game's %.3f s, native %.3f s\n", archives,
         (unsigned long long)z_blocks, (double)z_bytes / 1e6, (unsigned long long)films, spent[0], spent[1]);
}

// --- 7-Zip -----------------------------------------------------------------------------------------------------
void rs_sevenzip_test(int mode, uint64_t counts[2]);  // overrides/mods/sevenzip.c: 0 the game's, 1 native, 2 both
void RC_FN_sz_open(rc_ctx *c);
void RC_FN_sz_extract(rc_ctx *c);
void RC_FN_sz_free(rc_ctx *c);

// The archive's file as the game's reader has it (0x14256f0): a block with the file's Read and Seek, which are this
// program's here, the SDK's own look-ahead over them (four functions and 16 KB), and the archive's lists
#define SZ_BLOCK 0x4078
#define SZ_LISTS 0x4028
#define SZ_ALLOC 0x1e68b2c  // the game's ISzAlloc and the one for what a call throws away, {alloc, free} each
#define SZ_ALLOC_TEMP 0x1e68b34
static struct { const uint8_t *data; uint32_t n, at, piece; } sz;
static uint64_t sz_read(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (stream, buffer, size *): 8 at the end
  (void)c, (void)self;
  uint32_t n = w32_rd32(a[2]);
  if (n > sz.n - sz.at) n = sz.n - sz.at;
  if (n > sz.piece) n = sz.piece;
  memcpy(RC32_H(a[1]), sz.data + sz.at, n);
  sz.at += n;
  w32_wr32(a[2], n);
  return n ? 0 : 8;
}
static uint64_t sz_seek(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (stream, int64 *, from)
  (void)c, (void)self;
  int64_t to;
  memcpy(&to, RC32_H(a[1]), 8);
  to += a[2] == 1 ? sz.at : a[2] == 2 ? sz.n : 0;
  if (to < 0 || to > sz.n) return 8;
  sz.at = (uint32_t)to;
  memcpy(RC32_H(a[1]), &to, 8);
  return 0;
}

typedef struct {
  int32_t r;
  uint32_t size;
  uLong crc;
} sz_file;
static double sz_time[3];
static uint64_t sz_files, sz_bytes;
// Every file of an archive, its answers in *out; how many, or -1 when it doesn't open
static int sevenzip_all(const uint8_t *data, uint32_t n, uint32_t piece, int mode, sz_file **out) {
  static uint32_t block, read, seek;
  uint64_t counts[2];
  rs_sevenzip_test(mode, counts);
  if (!block) {
    block = galloc(SZ_BLOCK);
    read = w32_hostfn_new("Read", W32_CDECL, 3, sz_read, 0), seek = w32_hostfn_new("Seek", W32_CDECL, 3, sz_seek, 0);
  }
  sz.data = data, sz.n = n, sz.at = 0, sz.piece = piece;
  uint32_t *b = RC32_H(block), lists = block + SZ_LISTS, stream = block + 0xc;
  memset(b, 0, SZ_BLOCK);
  b[0] = read, b[1] = seek, b[3] = 0x142a3b0, b[4] = 0x142a410, b[5] = 0x142a420, b[6] = 0x142a480, b[7] = block;
  double t0 = now();
  regs[ECX] = stream;
  int32_t r = (int32_t)run(RC_FN_sz_open, "sz_open", &lists, 1);
  int files = 0;
  if (!r) {
    files = (int)w32_rd32(lists + 0x1c);
    *out = calloc((size_t)files + 1, sizeof **out);
    uint32_t g = g_small;  // {folder, what was unpacked, its room, the file's place in it, its size}
    w32_wr32(g, 0xffffffff), w32_wr32(g + 4, 0), w32_wr32(g + 8, 0);
    for (int i = 0; i < files; i++) {
      sz_file *f = &(*out)[i];
      if (i % 3 == 0) {  // two files of a folder one after the other are unpacked once: every third asks anew
        uint32_t old = w32_rd32(g + 4);
        if (old) rc32_call(C, w32_rd32(SZ_ALLOC + 4), (uint32_t[]){0, old}, 2, 0, 0, 0);
        w32_wr32(g, 0xffffffff), w32_wr32(g + 4, 0), w32_wr32(g + 8, 0);
      }
      w32_wr32(g + 12, 0), w32_wr32(g + 16, 0);
      regs[EAX] = lists;
      f->r = (int32_t)run(RC_FN_sz_extract, "sz_extract",
                          (uint32_t[]){stream, (uint32_t)i, g, g + 4, g + 8, g + 12, g + 16, SZ_ALLOC, SZ_ALLOC_TEMP}, 9);
      sz_time[mode] += now() - t0;
      uint32_t made = w32_rd32(g + 4), room = w32_rd32(g + 8), at = w32_rd32(g + 12), size = w32_rd32(g + 16);
      if (!f->r && at + size <= room) f->size = size, f->crc = crc32(0, made ? RC32_H(made + at) : (void *)"", size);
      t0 = now();
    }
    uint32_t old = w32_rd32(g + 4);
    if (old) rc32_call(C, w32_rd32(SZ_ALLOC + 4), (uint32_t[]){0, old}, 2, 0, 0, 0);
  }
  regs[EAX] = lists;
  run(RC_FN_sz_free, "sz_free", regs, 0);
  return r ? -1 : files;
}

static void sevenzip_three_ways(const uint8_t *data, uint32_t n, uint32_t piece, const char *what, int k) {
  sz_file *a[3] = {NULL, NULL, NULL};
  int files[3];
  for (int mode = 0; mode < 3; mode++) files[mode] = sevenzip_all(data, n, piece, mode, &a[mode]);
  for (int mode = 1; mode < 3; mode++) {
    checks++;
    if (files[mode] != files[0]) differ(what, k);
    for (int i = 0; i < files[0] && files[mode] == files[0]; i++, checks++)
      if (a[0][i].r != a[mode][i].r || a[0][i].size != a[mode][i].size || a[0][i].crc != a[mode][i].crc) {
        differ(what, k);
        if (fails < 10) fprintf(stderr, "  file %d: the game's %d, %u; mode %d: %d, %u\n", i, a[0][i].r, a[0][i].size, mode, a[mode][i].r, a[mode][i].size);
      }
  }
  for (int i = 0; i < files[0]; i++) sz_files++, sz_bytes += a[0][i].size;
  for (int mode = 0; mode < 3; mode++) free(a[mode]);
}

static void sevenzip_cases(const char *game) {
  if (!game) return;
  rc32_call(C, RC_ADDR(sz_crc_table), NULL, 0, 0, 0, 0);
  static const char *const in[] = {"cache.psarc", "Update/patcharchives.psarc"};
  int archives = 0;
  uint64_t damaged = 0;
  for (int k = 0; k < 2; k++) {
    char path[4096];
    snprintf(path, sizeof path, "%s/%s", game, in[k]);
    cr_psarc a;
    if (cr_psarc_open(path, &a)) continue;
    for (uint32_t e = 1; e < a.nent; e++) {
      uint32_t n;
      uint8_t *z = cr_psarc_entry(path, &a, e, &n);
      if (z && n > 64 && !memcmp(z, "7z\xbc\xaf\x27\x1c", 6)) {
        archives++;
        sevenzip_three_ways(z, n, 1u << 14, "archive", archives);  // as the game's own stream gives it
        double kept[3];
        uint64_t files = sz_files, bytes = sz_bytes;
        memcpy(kept, sz_time, sizeof kept);
        if (n < 1000000) sevenzip_three_ways(z, n, 7, "archive, 7 bytes at a time,", archives);
        uint64_t lists;  // where the packed data end and the archive's lists begin
        memcpy(&lists, z + 12, 8);
        uint8_t *bad = malloc(n);
        for (int d = 0; d < (n < 1000000 ? 12 : 1) && lists > 16 && lists + 32 < n; d++, damaged++) {
          memcpy(bad, z, n);
          for (uint64_t j = 0; j <= lists / 3000; j++) {
            uint8_t *at = &bad[32 + rnd() % lists];
            *at ^= (uint8_t)(1 << rnd() % 8);
          }
          sevenzip_three_ways(bad, n, 1u << 14, "a damaged archive", d);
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
  if (counts[1]) differ("7-Zip calls", (int)counts[1]);
  if (archives && !counts[0]) differ("7-Zip calls compared: the hook points aren't in this translation", 0);
  printf("7-Zip     %d archives: %llu files, %.1f MB, and %llu damaged ones; %llu calls compared; the game's %.3f s, native %.3f s\n",
         archives, (unsigned long long)sz_files, (double)sz_bytes / 1e6, (unsigned long long)damaged,
         (unsigned long long)counts[0], sz_time[0], sz_time[1]);
}

// --- the start of the program without the game (lp_main.c's) ---------------------------------------------------
extern rc32_module msvcr100_rc32_mod, msvcp100_rc32_mod;
int w32_crtmath_register(void);
const unsigned char *lp_crt_file(const char *dll, size_t *n);  // Wine's two are in the program (lp_main.c's weak one: none)
rc32_image *rc32_image_add_data(rc32_module *m, const char *path, const uint8_t *d, size_t len);  // rc32_image.c
static const char *g_game;
static void *guest(void *p) {
  (void)p;
  C = rc32_thread_ctx();
  if (rc32_images_init(C)) fprintf(stderr, "a DLL failed to start\n"), exit(2);
  // the game's C++ statics, as its start-up code makes them (0x1adb6f8, 0x1adb72d)
  if (rc32_call(C, 0x1adc322, (uint32_t[]){0x1c49d6c, 0x1c49d7c}, 2, 0, 0, 0)) fprintf(stderr, "_initterm_e failed\n"), exit(2);
  rc32_call(C, 0x1adc31c, (uint32_t[]){0x1c3796c, 0x1c49d68}, 2, 0, 0, 0);
  encryption(g_game);
  zlib_cases();
  sevenzip_cases(g_game);
  printf("natives_compare: %llu checks, %llu differences\n", (unsigned long long)checks, (unsigned long long)fails);
  fflush(NULL);
  _exit(fails != 0);
}

int main(int argc, char **argv) {
  if (argc < 3) return fprintf(stderr, "usage: natives_compare IMAGE DLLS [GAME_DIR]\n"), 2;
  g_game = argc > 3 ? argv[3] : NULL;
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (rc32_mem_init()) return 2;
  w32_init();
  static const struct { rc32_module *m; const char *file; } dll[] = {{&msvcr100_rc32_mod, "msvcr100.dll"}, {&msvcp100_rc32_mod, "msvcp100.dll"}};
  for (size_t k = 0; k < sizeof dll / sizeof *dll; k++) {
    char path[4096];
    size_t n;
    const unsigned char *own = lp_crt_file(dll[k].file, &n);
    snprintf(path, sizeof path, "%s/%s", own ? "the program's own" : argv[2], dll[k].file);
    if (!(own ? rc32_image_add_data(dll[k].m, path, own, n) : rc32_image_add(dll[k].m, path)))
      return fprintf(stderr, "cannot map %s\n", path), 2;
  }
  if (!rc32_image_add(&rc32_mod, argv[1])) return fprintf(stderr, "cannot map %s\n", argv[1]), 2;
  w32_crtmath_register(), w32_crtmem_register(), w32_crtfmt_register(&msvcr100_rc32_mod);
  if (rc32_images_bind()) return 2;
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 256u << 20);  // translated code nests deeper there than the x86 code on its own
  pthread_t t;
  if (pthread_create(&t, &a, guest, NULL)) return 2;
  pthread_join(t, NULL);
  return 2;
}
