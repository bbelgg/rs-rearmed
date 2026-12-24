// Override module `text`: the game's small string counted natively (utf8_text.h), in the Mac game on Linux.
// RS_NATIVE_TEXT=0: on x86-64 the game's own code (linux/src/patch.c leaves it as it is). On arm64, where that isn't in
// the program beside this, a character at a time, as the game does.
#include <stdlib.h>

#include "rc_ov.h"
#include "utf8_text.h"

static int fast(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_NATIVE_TEXT");
    on = !(e && *e == '0');
  }
  return on;
}

// The string: its text in place, or a pointer to it; where the text ends; and where its room ends (in place: the
// address of the end's own field)
static const uint8_t *text_of(const uint8_t *s, const uint8_t **end) {
  const uint8_t *room = *(const uint8_t *const *)(s + RC_OFF(efd_str_inline));
  *end = *(const uint8_t *const *)(s + RC_OFF(efd_str_size));
  return room == s + RC_OFF(efd_str_size) ? s : *(const uint8_t *const *)s;
}

void RC_FN(efd_str_length)(rc_ctx *c) {
  OV_ARGS_OF(efd_str_length, a, c);
  const uint8_t *end, *text = text_of(OV_PTR(a, uint8_t), &end);
  OV_RET_U64(c, utf8_count(text, end, fast()));
}

void RC_FN(efd_str_char_at)(rc_ctx *c) {
  OV_ARGS_OF(efd_str_char_at, a, c);
  uint8_t *out = OV_PTR(a, uint8_t);
  const uint8_t *end, *text = text_of(OV_PTR(a, uint8_t), &end);
  size_t number = OV_U64(a);
  utf8_take(out, utf8_at(text, end, number, fast()));
  OV_RET_U64(c, (uint64_t)(uintptr_t)out);
}
