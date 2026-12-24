// The characters of the game's small string, UTF-8: how many there are, and the one at a place. One source for both
// games on Linux (overrides/src/text_glue.c; win-x86/shims/win32_text.c).
//
// The game counts through the text from its first character for each question, a character at a time. When it takes
// the hash of a name it asks for the length and for one character at every character: a song's archive has 30 such
// names, of a path's length, and with them the counting was most of what mounting it cost. Here eight characters are
// passed over at once where each is one byte (`fast`); a longer one is taken as the game takes it, by its first byte.
#ifndef UTF8_TEXT_H
#define UTF8_TEXT_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The bytes of a character by its first one, as the game's table has them (a byte that begins none counts for itself)
static inline unsigned utf8_width(uint8_t first) {
  return first < 0xc0 || first >= 0xfe ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : first < 0xf8 ? 4 : first < 0xfc ? 5 : 6;
}
// Eight characters of one byte: no byte has both of its highest bits
static inline int utf8_eight(const uint8_t *p) {
  uint64_t w;
  memcpy(&w, p, 8);
  return !(w & w << 1 & 0x8080808080808080ull);
}

static inline size_t utf8_count(const uint8_t *p, const uint8_t *end, int fast) {
  size_t n = 0;
  while (p != end) {
    if (fast && end - p >= 8 && utf8_eight(p)) p += 8, n += 8;
    else p += utf8_width(*p), n++;
  }
  return n;
}

// Where the character with this number begins, as the game says it: a number past the end's gives the byte before the
// text's first, as does -1
static inline const uint8_t *utf8_at(const uint8_t *text, const uint8_t *end, size_t number, int fast) {
  const uint8_t *p = text;
  if (number == (size_t)-1) return text - 1;
  while (number) {
    if (fast && number >= 8 && end - p >= 8 && utf8_eight(p)) {
      p += 8, number -= 8;
    } else {
      if (p > end) return text - 1;
      p += utf8_width(*p), number--;
    }
  }
  return p;
}
// The character at p as the game hands it out: its bytes, then zeros up to five
static inline void utf8_take(uint8_t *out, const uint8_t *p) {
  unsigned n = utf8_width(*p);
  memcpy(out, p, n);
  if (n < 5) memset(out + n, 0, 5 - n);
}
#endif
