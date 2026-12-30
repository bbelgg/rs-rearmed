// The game's small string counted natively on Linux: how many characters it has, and the one with a number. One source
// with the Mac game's there (tools/ws7/recomp/overrides/src/utf8_text.h, which says why).
//
// LP_NATIVE_TEXT=0: the game's own. =check: both, compared (win32_native.h).
#include "../../tools/ws7/recomp/overrides/src/utf8_text.h"
#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_text = {.name = "LP_NATIVE_TEXT", .what = "strings counted", .mode = -1};
static inline int mode(void) { return w32_native_mode(&w32_native_text, 1); }

// The string: its text in place, or a pointer to it; where the text ends; and where its room ends (in place: the
// address of the end's own field)
static const uint8_t *text_of(uint32_t s, const uint8_t **end) {
  uint32_t text = w32_rd32(s + RC_OFF(efd_str_inline)) == s + RC_OFF(efd_str_size) ? s : w32_rd32(s);
  *end = (const uint8_t *)RC32_H(text) + (int32_t)(w32_rd32(s + RC_OFF(efd_str_size)) - text);
  return RC32_H(text);
}

// thiscall (string), plain ret
void RC_WFN(efd_str_length)(rc_ctx *c);
void RC_FN(efd_str_length)(rc_ctx *c) {
  int m = mode();
  if (m == W32_GAMES_OWN) {
    RC_WFN(efd_str_length)(c);
    return;
  }
  const uint8_t *end, *text = text_of((uint32_t)c->r[1], &end);
  uint32_t n = (uint32_t)utf8_count(text, end, 1);
  w32_fence_read();
  if (m == W32_BOTH) {
    RC_WFN(efd_str_length)(c);
    w32_native_checked(&w32_native_text, "how many", n == (uint32_t)c->r[0]);
    return;
  }
  w32_guest_ret(c, n, 0);
}

// (number@ecx, string, out), ret 8: out, with the character's bytes and zeros, five in all
void RC_WFN(efd_str_char_at)(rc_ctx *c);
void RC_FN(efd_str_char_at)(rc_ctx *c) {
  int m = mode();
  if (m == W32_GAMES_OWN) {
    RC_WFN(efd_str_char_at)(c);
    return;
  }
  uint32_t number = (uint32_t)c->r[1], sp = (uint32_t)c->r[4], s = w32_rd32(sp + 4), out = w32_rd32(sp + 8);
  const uint8_t *end, *text = text_of(s, &end), *at = utf8_at(text, end, number == 0xffffffffu ? (size_t)-1 : number, 1);
  if (m == W32_BOTH) {
    uint8_t made[8];
    utf8_take(made, at);
    RC_WFN(efd_str_char_at)(c);
    w32_native_checked(&w32_native_text, "one of them", (uint32_t)c->r[0] == out && !memcmp(made, RC32_H(out), 5));
    return;
  }
  utf8_take(RC32_H(out), at);
  w32_fence_read();
  w32_guest_ret(c, out, 8);
}
