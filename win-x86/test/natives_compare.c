// Learn & Play's native libraries held to the game's own code, translated, in one process: every function of
// win32_crypto.c called twice with the same memory, switched to the game's own and to the native one, and the answers,
// the memory and the stack compared.
//
//   natives_compare IMAGE DLLS [GAME_DIR]
//     IMAGE     the game's code image (lp_game.exe beside the program, build/image of an install)
//     DLLS      the folder with msvcr100.dll and msvcp100.dll
//     GAME_DIR  the game's folder, read only: its archives' tables and songs
//
// Built by natives_compare.sh beside this file, with the translation of an install's build and the program's own host
// part. The encryption's cases are the Mac's (shims/game/test/crypto_cases.h). Nothing of the game's is printed: counts,
// times, and for a difference the number of the case.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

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
  w32_native_crypto.mode = native ? W32_NATIVE : W32_GAMES_OWN;
  double t = now();
  uint32_t r = run(f, name, a, n);
  spent[native] += now() - t;
  return r;
}
// (a translation without the game's own function doesn't link)
#define HAVE(name) \
  void RC_FN_##name(rc_ctx *c); \
  void RC_WFN_##name(rc_ctx *c); \
  __attribute__((used)) static const rc_fn own_##name = RC_WFN_##name;
HAVE(rsg_cryptopp_aes_ctr_decrypt) HAVE(rsg_cryptopp_aes_cfb_decrypt) HAVE(rsg_cryptopp_dsa_sha1_verify)
HAVE(rsg_rijndael_key_setup_enc) HAVE(rsg_rijndael_key_setup_dec) HAVE(rsg_rijndael_encrypt) HAVE(rsg_rijndael_decrypt)
#define RUN(native, name, ...) \
  run_as(native, RC_FN_##name, #name, (uint32_t[]){__VA_ARGS__}, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4))

// --- the encryption --------------------------------------------------------------------------------------------
static uint32_t e_in;  // the end of an input's block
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

// --- the start of the program without the game (lp_main.c's) ---------------------------------------------------
extern rc32_module msvcr100_rc32_mod, msvcp100_rc32_mod;
int w32_crtmath_register(void);
static const char *g_game;
static void *guest(void *p) {
  (void)p;
  C = rc32_thread_ctx();
  if (rc32_images_init(C)) fprintf(stderr, "a DLL failed to start\n"), exit(2);
  // the game's C++ statics, as its start-up code makes them (0x1adb6f8, 0x1adb72d)
  if (rc32_call(C, 0x1adc322, (uint32_t[]){0x1c49d6c, 0x1c49d7c}, 2, 0, 0, 0)) fprintf(stderr, "_initterm_e failed\n"), exit(2);
  rc32_call(C, 0x1adc31c, (uint32_t[]){0x1c3796c, 0x1c49d68}, 2, 0, 0, 0);
  encryption(g_game);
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
    snprintf(path, sizeof path, "%s/%s", argv[2], dll[k].file);
    if (!rc32_image_add(dll[k].m, path)) return fprintf(stderr, "cannot map %s\n", path), 2;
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
