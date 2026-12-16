// What the Mac game and Learn & Play do in different ways, for players*.c: the rest of them is one code for both, by
// the names of tools/targets. The width of a guest pointer tells the two apart, as in mods_shared.c.
#ifndef RS_PLAYERS_GAME_H
#define RS_PLAYERS_GAME_H

#include <stdint.h>
#include <string.h>

#include "rc_mod.h"

#define RS_G64() (rc_guest_ptr_size == 8)

// A guest pointer at a place of the game's memory, as the guest's word
static inline uint64_t rs_g_ptr(const void *at) {
  uint64_t g = 0;
  memcpy(&g, at, (size_t)rc_guest_ptr_size);
  return g;
}
static inline void rs_g_set_ptr(void *at, uint64_t g) { memcpy(at, &g, (size_t)rc_guest_ptr_size); }

// The game's small string with its text outside, at `s` (RS_G_STRING bytes will do for either game): where the text
// is, its end, and the end of its room
#define RS_G_STRING 32
static inline void rs_g_string_over(void *s, const char *text, size_t room) {
  const uint64_t at = RC_GUEST(text);
  memset(s, 0, (size_t)RC_OFF(efd_str_inline) + (size_t)rc_guest_ptr_size);
  rs_g_set_ptr(s, at);
  rs_g_set_ptr((uint8_t *)s + RC_OFF(efd_str_size), at + strlen(text));
  rs_g_set_ptr((uint8_t *)s + RC_OFF(efd_str_inline), at + room);
}

// A member's name as the game's key, with a reference, into `key` (a guest pointer's room in the game's memory);
// and that reference given back. Learn & Play's maker takes the two the other way round, and the key itself to free.
static inline int rs_g_has_keys(void) {
  return (RS_G64() ? RC_ADDR(json_key_make) : RC_ADDR(json_key_intern)) && RC_ADDR(json_key_free);
}
static inline void rs_g_key(void *key, const char *name) {
  memset(key, 0, (size_t)rc_guest_ptr_size);
  if (RS_G64()) OV_GUEST(json_key_make, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)name);
  else OV_GUEST(json_key_intern, (uint64_t)(uintptr_t)name, (uint64_t)(uintptr_t)key);
}
static inline void rs_g_key_free(void *key) {
  if (RS_G64()) OV_GUEST(json_key_free, (uint64_t)(uintptr_t)key);
  else if (rs_g_ptr(key)) OV_GUEST(json_key_free, rs_g_ptr(key));
}

// How many values an array has; Learn & Play has the count in place wherever it is asked
static inline int rs_g_has_count(void) { return RS_G64() ? RC_ADDR(json_array_count) != 0 : RC_HAS_OFF(json_array_items); }
static inline uint32_t rs_g_count(uint64_t array) {
  if (RS_G64()) return (uint32_t)OV_GUEST(json_array_count, array);
  const uint8_t *items = (const uint8_t *)RC_HOST(array) + RC_OFF(json_array_items);
  return (uint32_t)((rs_g_ptr(items + rc_guest_ptr_size) - rs_g_ptr(items)) / (unsigned)rc_guest_ptr_size);
}

// A method that gives its result, an object or a string of the game's, at `out`: the place comes before the object
// on the Mac and after it in Learn & Play
static inline uint64_t rs_g_vcall_out(void *out, uint64_t object, int slot, uint64_t arg) {
  const uint64_t o = RC_GUEST(out);
  const uint64_t args[] = {RS_G64() ? o : object, RS_G64() ? object : o, arg};
  return ov_vcall_n(object, slot, args, 3);
}

#endif
