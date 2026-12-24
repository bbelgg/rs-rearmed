// The game's small string counted natively (tools/ws7/recomp/overrides/src/utf8_text.h, for both games on Linux),
// against the game's own way, a character at a time by a table of each first byte: made-up texts of up to 300 bytes, in
// ASCII, with longer characters among it, and of any bytes at all; how many characters, and each one, past the end's
// and number -1 too. (crypto_test holds it to the Mac game's own functions, where the image is.)
#include <stdio.h>
#include <stdlib.h>

#include "../../tools/ws7/recomp/overrides/src/utf8_text.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s (text %u)\n", __FILE__, __LINE__, #x, k); exit(1); } } while (0)

int main(void) {
  static uint8_t width[256], room[400];
  for (int b = 0; b < 256; b++) width[b] = b < 0xc0 || b > 0xfd ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : b < 0xf8 ? 4 : b < 0xfc ? 5 : 6;
  unsigned long counted = 0, taken = 0;
  srandom(7);
  for (unsigned k = 0; k < 60000; k++) {
    uint8_t *text = room + 8 + random() % 8;
    size_t len = (size_t)random() % 300, n = 0;
    int kind = (int)(random() % 3);
    for (size_t i = 0; i < len;) {
      uint8_t first = kind && random() % (kind == 1 ? 12 : 1) == 0 ? (uint8_t)random() : (uint8_t)(32 + random() % 95);
      if (kind == 1 && i + width[first] > len) first = 'x';
      text[i++] = first;
      if (kind == 1)
        for (unsigned j = 1; j < width[first]; j++) text[i++] = (uint8_t)(0x80 + random() % 64);
    }
    text[len] = 0;
    text[-1] = 'Z';
    const uint8_t *end = text + len, *p = text;
    while (p < end) p += width[*p], n++;
    if (p == end) {
      CHECK(utf8_count(text, end, 1) == n && utf8_count(text, end, 0) == n);
      counted++;
    }
    p = text;
    for (size_t number = 0; number < n + 5; number++) {
      const uint8_t *want = p ? p : text - 1;
      CHECK(utf8_at(text, end, number, 1) == want && utf8_at(text, end, number, 0) == want);
      if (p && p <= end) {
        uint8_t out[8] = {9, 9, 9, 9, 9, 9, 9, 9};
        utf8_take(out, p);
        for (unsigned j = 0; j < 8; j++) CHECK(out[j] == (j < width[*p] ? p[j] : j < 5 ? 0 : 9));
        taken++;
      }
      if (p) p = p > end ? 0 : p + width[*p];
    }
    CHECK(utf8_at(text, end, (size_t)-1, 1) == text - 1);
  }
  printf("text test: %lu texts counted, %lu characters taken, as the game does it\n", counted, taken);
  return 0;
}
