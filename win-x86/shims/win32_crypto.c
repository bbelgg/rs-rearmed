// The game's encryption, by the source the Mac app has for it (shims/game/src/crypto_*.c). The game asks three things
// of Crypto++: to decrypt a song's file (AES-CTR), an archive's table (AES-CFB), and to check a signature (DSA). Those
// three are answered here, and nothing else of the game reaches Crypto++. The profile and two files of the packages use
// the public Rijndael reference code instead, whose four functions are here too. On Linux the blocks are the
// processor's AES instructions; the reference algorithm where it has none, and on the Mac and iOS.
//
// The switch is LP_NATIVE_CRYPTO (win32_native.h): 0, the game's own code; check, both, compared.
//
// The keys are the game's, given by its code as it gives them to its own. The one thing the original has inside is the
// tables' IV, which it writes on its stack from the four words of four instructions: they are read there, in the
// image, as the Mac app reads its game's (psarc_key_iv). None of it is in this source.
//
// The original's functions, by address: the CTR call 0x19bd950, cdecl int(data, length, key's hex text, its length,
// out, out's size); the CFB call 0x19be040, cdecl int(in, length, key's hex text, its length, out); the DSA check
// 0x19bfeb0, cdecl int(data, length, key's hex text). Each answers in al, and 0 for a key it can't read, which the
// original finds by an exception it catches. The Rijndael functions take registers of their own (whole-program
// optimization): the key schedules the key in eax (always 256 bits) and return the rounds, 14; the encrypting one has
// its words in ecx, the decrypting one on the stack; the blocks have the words in eax, the input in ecx, and the
// rounds and the output on the stack, which the caller removes.
#include "rs_crypto.h"
#include "win32_efd.h"
#include "win32_native.h"

W32_OWN(rsg_cryptopp_aes_ctr_decrypt);
W32_OWN(rsg_cryptopp_aes_cfb_decrypt);
W32_OWN(rsg_cryptopp_dsa_sha1_verify);
W32_OWN(rsg_rijndael_key_setup_enc);
W32_OWN(rsg_rijndael_key_setup_dec);
W32_OWN(rsg_rijndael_encrypt);
W32_OWN(rsg_rijndael_decrypt);

w32_native w32_native_crypto = {.name = "LP_NATIVE_CRYPTO", .what = "encryption", .mode = -1, .original = RC_WFN(rsg_cryptopp_aes_ctr_decrypt)};
#define MODE(name) w32_native_mode(&w32_native_crypto, RC_WFN_##name != 0)

static inline uint32_t stack(rc_ctx *c, int k) { return w32_rd32((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }  // argument k

// c7 45 xx imm32, four times: mov dword ptr [ebp + xx], imm32. 0 when they aren't there.
static int psarc_iv(uint8_t iv[16]) {
  static const uint8_t slot[4] = {0xd4, 0xd8, 0xdc, 0xe0};
  const uint8_t *p = RC32_H(RC_ADDR(rsg_cryptopp_aes_cfb_decrypt) + 0x12b);
  for (int i = 0; i < 4; i++, p += 7) {
    if (p[0] != 0xc7 || p[1] != 0x45 || p[2] != slot[i]) return 0;
    memcpy(iv + 4 * i, p + 3, 4);
  }
  return 1;
}

void RC_FN(rsg_cryptopp_aes_ctr_decrypt)(rc_ctx *c) {
  int m = MODE(rsg_cryptopp_aes_ctr_decrypt);
  if (m == W32_GAMES_OWN) {
    RC_WFN(rsg_cryptopp_aes_ctr_decrypt)(c);
    return;
  }
  const uint8_t *data = RC32_H(stack(c, 0));
  const uint32_t len = stack(c, 1), key = stack(c, 2), key_len = stack(c, 3), out = stack(c, 4), room = stack(c, 5);
  // (a file cut off inside the counter block is the native one's to refuse, in a check too: the original reads on)
  if (m == W32_NATIVE || len < 16) {
    w32_fence_write();
    int r = rsg_cryptopp_aes_ctr_decrypt(data, len, RC32_H(key), key_len, RC32_H(out), room);
    w32_fence_read();
    w32_guest_ret(c, (uint32_t)r, 0);
    return;
  }
  uint8_t *mine = calloc(1, (size_t)room + 1);
  int r = rsg_cryptopp_aes_ctr_decrypt(data, len, RC32_H(key), key_len, mine, room);
  RC_WFN(rsg_cryptopp_aes_ctr_decrypt)(c);
  uint32_t n = len - 16 < room ? len - 16 : room;
  w32_native_checked(&w32_native_crypto, "AES-CTR", r == (uint8_t)c->r[0] && (!r || !memcmp(mine, RC32_H(out), n)));
  free(mine);
}

void RC_FN(rsg_cryptopp_aes_cfb_decrypt)(rc_ctx *c) {
  uint8_t iv[16];
  int m = MODE(rsg_cryptopp_aes_cfb_decrypt);
  if (m == W32_GAMES_OWN || (!psarc_iv(iv) && RC_WFN(rsg_cryptopp_aes_cfb_decrypt))) {
    RC_WFN(rsg_cryptopp_aes_cfb_decrypt)(c);
    return;
  }
  const uint32_t in = stack(c, 0), len = stack(c, 1), key = stack(c, 2), key_len = stack(c, 3), out = stack(c, 4);
  if (m == W32_NATIVE) {
    w32_fence_write();
    int r = rsg_cryptopp_aes_cfb_decrypt(RC32_H(in), len, RC32_H(key), key_len, RC32_H(out), iv);
    w32_fence_read();
    w32_guest_ret(c, (uint32_t)r, 0);
    return;
  }
  uint8_t *mine = malloc((size_t)len + 1);
  int r = rsg_cryptopp_aes_cfb_decrypt(RC32_H(in), len, RC32_H(key), key_len, mine, iv);
  RC_WFN(rsg_cryptopp_aes_cfb_decrypt)(c);
  w32_native_checked(&w32_native_crypto, "AES-CFB", r == (uint8_t)c->r[0] && (!r || !memcmp(mine, RC32_H(out), len)));
  free(mine);
}

void RC_FN(rsg_cryptopp_dsa_sha1_verify)(rc_ctx *c) {
  int m = MODE(rsg_cryptopp_dsa_sha1_verify);
  int r = m == W32_GAMES_OWN ? 0 : rsg_cryptopp_dsa_sha1_verify(RC32_H(stack(c, 0)), stack(c, 1), RC32_H(stack(c, 2)));
  if (m == W32_NATIVE) {
    w32_fence_read();
    w32_guest_ret(c, (uint32_t)r, 0);
    return;
  }
  RC_WFN(rsg_cryptopp_dsa_sha1_verify)(c);
  if (m == W32_BOTH) w32_native_checked(&w32_native_crypto, "DSA", r == (uint8_t)c->r[0]);
}

// --- the Rijndael reference code --------------------------------------------------------------------------------
#define KEY_BITS 256
#define RK_WORDS 60  // 4 for each of the 14 rounds and one more

static void key_setup(rc_ctx *c, uint32_t rk, void (*own)(rc_ctx *), int (*native)(uint32_t *, const uint8_t *, int), int m) {
  uint32_t mine[RK_WORDS];
  if (m == W32_GAMES_OWN) {
    own(c);
    return;
  }
  int nr = native(mine, RC32_H((uint32_t)c->r[0]), KEY_BITS);
  if (m == W32_BOTH) {
    own(c);
    w32_native_checked(&w32_native_crypto, "a key schedule", nr == (int)c->r[0] && !memcmp(mine, RC32_H(rk), sizeof mine));
    return;
  }
  memcpy(RC32_H(rk), mine, sizeof mine);
  w32_guest_ret(c, (uint32_t)nr, 0);
}
void RC_FN(rsg_rijndael_key_setup_enc)(rc_ctx *c) {
  key_setup(c, (uint32_t)c->r[1], RC_WFN(rsg_rijndael_key_setup_enc), rsg_rijndael_key_setup_enc, MODE(rsg_rijndael_key_setup_enc));
}
void RC_FN(rsg_rijndael_key_setup_dec)(rc_ctx *c) {
  key_setup(c, stack(c, 0), RC_WFN(rsg_rijndael_key_setup_dec), rsg_rijndael_key_setup_dec, MODE(rsg_rijndael_key_setup_dec));
}

static void block(rc_ctx *c, void (*own)(rc_ctx *), void (*native)(const uint32_t *, int, const uint8_t *, uint8_t *), int m) {
  const uint32_t nr = stack(c, 0), out = stack(c, 1);
  uint8_t mine[16];
  if (m == W32_GAMES_OWN) {
    own(c);
    return;
  }
  native(RC32_H((uint32_t)c->r[0]), (int)nr, RC32_H((uint32_t)c->r[1]), mine);
  if (m == W32_BOTH) {
    own(c);
    w32_native_checked(&w32_native_crypto, "a block", !memcmp(mine, RC32_H(out), sizeof mine));
    return;
  }
  memcpy(RC32_H(out), mine, sizeof mine);
  w32_guest_ret(c, (uint32_t)c->r[0], 0);  // (it returns nothing)
}
void RC_FN(rsg_rijndael_encrypt)(rc_ctx *c) {
  block(c, RC_WFN(rsg_rijndael_encrypt), rsg_rijndael_encrypt, MODE(rsg_rijndael_encrypt));
}
void RC_FN(rsg_rijndael_decrypt)(rc_ctx *c) {
  block(c, RC_WFN(rsg_rijndael_decrypt), rsg_rijndael_decrypt, MODE(rsg_rijndael_decrypt));
}
