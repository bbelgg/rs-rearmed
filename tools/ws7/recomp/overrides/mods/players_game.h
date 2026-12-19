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
// A hook's next argument where it is a pointer, as the guest's word: a hook sees a host pointer (rc_hook.h), and what a
// call gives back or a field holds is the guest's
#define RS_G_ARG(a) RC_GUEST(OV_PTR(a, const void))
static inline void rs_g_set_ptr(void *at, uint64_t g) { memcpy(at, &g, (size_t)rc_guest_ptr_size); }
// The pointer in an object of the game's, that many bytes into it; and one put there
static inline uint64_t rs_g_at(uint64_t object, int64_t off) { return rs_g_ptr((const uint8_t *)RC_HOST(object) + off); }
static inline void rs_g_set_at(uint64_t object, int64_t off, uint64_t g) {
  rs_g_set_ptr((uint8_t *)RC_HOST(object) + off, g);
}
// What holds the game's services, 0 before there is one
static inline uint64_t rs_g_holder(void) {
  return RS_G64() ? OV_GUESTV(input_apply_holder, NULL, 0) : rs_g_ptr((const void *)(uintptr_t)RC_GA(service_holder));
}

// The object that signs the players in (the RSConnect service's): a function of the Mac's gives it, a global holds it
// in Learn & Play; 0 before there is one
static inline int rs_g_has_signin(void) {
  return RS_G64() ? RC_ADDR(autosave_signin_query) != 0 : RC_ADDR(rs_connect_service) != 0;
}
static inline uint64_t rs_g_signin(void) {
  if (RS_G64()) return OV_GUESTV(autosave_signin_query, NULL, 0);
  return rs_g_ptr((const void *)(uintptr_t)RC_GA(rs_connect_service));
}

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
// The same of a method that takes nothing else: a copy of a value, with a reference, at `out`
static inline void rs_g_copy(void *out, uint64_t value) {
  const uint64_t o = RC_GUEST(out);
  const uint64_t args[] = {RS_G64() ? o : value, RS_G64() ? value : o};
  ov_vcall_n(value, RC_SLOT(json_node_copy), args, 2);
}

// A number as an object's member; `out` gets the value with a reference. The number is two words of the stack in
// Learn & Play.
static inline void rs_g_set_number(void *out, uint64_t object, void *key, double v) {
  uint64_t d;
  memcpy(&d, &v, sizeof d);
  if (RS_G64()) {
    const uint64_t ints[] = {RC_GUEST(out), object, RC_GUEST(key)};
    rc_call_guest(RC_GA(json_set_number), ints, 3, &d, 1, NULL);
  } else {
    const uint64_t args[] = {object, RC_GUEST(key), (uint32_t)d, d >> 32}, regs[8] = {RC_GUEST(out)};
    rc_call_name_regs("json_set_number", args, 4, regs, 1);
  }
}

// The number of the part of a song that is worked on, which the game's spawner keeps
static inline void rs_g_set_part(int id) {
  const uint64_t holder = rs_g_holder();
  if (RS_G64()) {
    OV_GUEST(game_part_set, holder, (uint64_t)id);
    return;
  }
  const uint64_t spawner = holder ? rs_g_at(holder, RC_OFF(scene_spawner)) : 0;
  const int32_t part = id;
  if (spawner) memcpy((uint8_t *)RC_HOST(spawner) + RC_OFF(scene_spawner_part), &part, 4);
}

// A hook's argument that is a pointer, as the guest's word: a hook sees a host pointer (rc_hook.h), in register i of
// the view (7 the first, 6 the second, 2 the third, 1 the fourth, 8 the fifth)
#define RS_G_REG(c, i) RC_GUEST((const void *)(uintptr_t)(c)->r[i])

// A member of an object as a number, the double into `out` (8 bytes of the game's memory): 0 when it has none. Learn &
// Play has the Mac's json_get_number in place wherever it is asked: the member, its number object, the double in it.
static inline int rs_g_has_number(void) {
  return RS_G64() ? RC_ADDR(json_get_number) != 0
                  : RC_HAS_OFF(json_value_find_slot) && RC_HAS_OFF(json_value_number_slot) &&
                        RC_HAS_OFF(json_number_value);
}
static inline int rs_g_number(void *out, uint64_t object, const char *name) {
  if (RS_G64()) return (uint8_t)OV_GUEST(json_get_number, (uint64_t)(uintptr_t)out, object, (uint64_t)(uintptr_t)name);
  const uint64_t member = object ? OV_VCALL(object, RC_SLOT(json_value_find), (uint64_t)(uintptr_t)name) : 0;
  const uint64_t number = member ? OV_VCALL(member, RC_SLOT(json_value_number)) : 0;
  if (!number) return 0;
  memcpy(out, (const uint8_t *)RC_HOST(number) + RC_OFF(json_number_value), 8);
  return 1;
}

#endif
