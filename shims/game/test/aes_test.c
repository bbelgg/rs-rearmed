// The AES of rs_crypto.h (src/crypto_aes.c), with no game: the published answers of FIPS-197 (appendix C) and NIST SP
// 800-38A (F.3.17, F.5.5) for blocks, CTR and CFB; and where the processor's AES instructions do the work, their answers
// held to the reference code's for random keys of every size, lengths, places in memory, counters that carry, and
// CFB in place. What the game's own code answers is crypto_cases.h's to compare.
#include <stdio.h>

#include "../src/crypto_aes.c"

static int failures;
static void check(int ok, const char *what, int n) {
  if (!ok && failures++ < 20) fprintf(stderr, "FAILED: %s (%d)\n", what, n);
}

static void hex(const char *s, uint8_t *out) { rsg_hex_decode(s, strlen(s), out); }

static void published(void) {
  static const char *const cipher[3] = {"69c4e0d86a7b0430d8cdb78070b4c55a", "dda97ca4864cdfe06eaf70a0ec0d7191",
                                        "8ea2b7ca516745bfeafc49904b496089"};
  uint8_t key[32], pt[16], ct[16], out[16];
  uint32_t rk[60];
  for (int i = 0; i < 32; i++) key[i] = (uint8_t)i;
  hex("00112233445566778899aabbccddeeff", pt);
  for (int k = 0; k < 3; k++) {
    hex(cipher[k], ct);
    int nr = rsg_rijndael_key_setup_enc(rk, key, 128 + 64 * k);
    rsg_rijndael_encrypt(rk, nr, pt, out);
    check(nr == 10 + 2 * k && !memcmp(out, ct, 16), "FIPS-197 encryption", 128 + 64 * k);
    nr = rsg_rijndael_key_setup_dec(rk, key, 128 + 64 * k);
    rsg_rijndael_decrypt(rk, nr, ct, out);
    check(nr == 10 + 2 * k && !memcmp(out, pt, 16), "FIPS-197 decryption", 128 + 64 * k);
  }
  static const char k256[] = "603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4";
  uint8_t text[64], in[80], got[64], iv[16];
  hex("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
      "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710", text);
  hex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"
      "601ec313775789a5b7a7f504bbf3d228f443e3ca4d62b59aca84e990cacaf5c5"
      "2b0930daa23de94ce87017ba2d84988ddfc9c58db67aada613c2dd08457941a6", in);
  check(rsg_cryptopp_aes_ctr_decrypt(in, 80, k256, 64, got, 64) && !memcmp(got, text, 64), "SP 800-38A CTR", 256);
  hex("dc7e84bfda79164b7ecd8486985d386039ffed143b28b1c832113c6331e5407b"
      "df10132415e54b92a13ed0a8267ae2f975a385741ab9cef82031623d55b1e471", in);
  for (int i = 0; i < 16; i++) iv[i] = (uint8_t)i;
  check(rsg_cryptopp_aes_cfb_decrypt(in, 64, k256, 64, got, iv) && !memcmp(got, text, 64), "SP 800-38A CFB", 256);
  check(!rsg_cryptopp_aes_ctr_decrypt(in, 15, k256, 64, got, 64), "data shorter than a counter", 15);
  check(!rsg_cryptopp_aes_ctr_decrypt(in, 64, k256, 62, got, 64) && !rsg_cryptopp_aes_cfb_decrypt(in, 64, k256, 34, got, iv),
        "a key of another size", 0);
}

#ifdef RS_AES_HW
static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5; return rng; }

static void against_reference(void) {
  enum { MOST = 400 };
  uint8_t key[32], iv[16], in[MOST + 32], out[2][MOST + 32];
  uint32_t rk[60];
  char khex[65];
  for (int n = 0; n < 20000; n++) {
    int bytes = 16 + 8 * (int)(rnd() % 3), len = (int)(rnd() % MOST), at = (int)(rnd() % 16), room = rnd() % 4 ? len : (int)(rnd() % MOST);
    for (int i = 0; i < 32; i++) key[i] = (uint8_t)rnd(), sprintf(khex + 2 * (i % 32), "%02x", key[i]);
    for (int i = 0; i < 16; i++) iv[i] = rnd() % 3 ? 0xff : (uint8_t)rnd();
    for (int i = 0; i < MOST + 32; i++) in[i] = (uint8_t)rnd();
    int nr = rsg_rijndael_key_setup_enc(rk, key, bytes * 8);
    for (int k = 0; k < 2; k++) hw_on = k, rsg_rijndael_encrypt(rk, nr, in + at, out[k]);
    check(!memcmp(out[0], out[1], 16), "a block encrypted", n);
    nr = rsg_rijndael_key_setup_dec(rk, key, bytes * 8);
    for (int k = 0; k < 2; k++) hw_on = k, rsg_rijndael_decrypt(rk, nr, in + at, out[k]);
    check(!memcmp(out[0], out[1], 16), "a block decrypted", n);
    if (rnd() % 2) memcpy(in + at, iv, 16);  // a counter about to carry
    for (int k = 0; k < 2; k++) {
      hw_on = k;
      memset(out[k], 0xa5, sizeof out[k]);
      rsg_cryptopp_aes_ctr_decrypt(in + at, (uint64_t)len + 16, khex, (uint32_t)bytes * 2, out[k] + at, (uint32_t)room);
    }
    check(!memcmp(out[0], out[1], sizeof out[0]), "CTR", len);
    for (int k = 0; k < 2; k++) {
      hw_on = k;
      memset(out[k], 0xa5, sizeof out[k]);
      if (n % 2) memcpy(out[k] + at, in, (size_t)len);  // in place
      rsg_cryptopp_aes_cfb_decrypt(n % 2 ? out[k] + at : in, (uint32_t)len, khex, (uint32_t)bytes * 2, out[k] + at, iv);
    }
    check(!memcmp(out[0], out[1], sizeof out[0]), n % 2 ? "CFB in place" : "CFB", len);
  }
}
#endif

int main(void) {
  const char *how = "the reference code's (no instructions for it in this build)";
#ifdef RS_AES_HW
  int there = hw_there();
  hw_on = 0;
  published();
  if (there) {
    against_reference();
    hw_on = 1;
    published();
  }
  how = there ? "the processor's instructions' and the reference code's, the same" : "the reference code's (this processor has no instructions for it)";
#else
  published();
#endif
  if (failures) printf("AES test: %d checks failed\n", failures);
  else printf("AES test: passed; %s\n", how);
  return failures != 0;
}
