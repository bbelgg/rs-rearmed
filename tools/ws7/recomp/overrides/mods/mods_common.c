// What the built-in fixes share with the library that is one of their features as a mod (tools/mods/players), which is
// built with a copy of this file: the game's small string, and Player 2's saved input. One source for both editions.
#include <stdio.h>
#include <string.h>

#include "mods_shared.h"
#include "players.h"
#include "rc_mod.h"

// Set in the app when a library does the players: whose colour is read, whose guitar is made (rc_feature_answer)
int (*rs_players_colour_by)(void), (*rs_players_guitar_by)(void);

// ------------------------------------------------------------------------------------------------
// Two players on any input: Player 2's saved input. A player's input mode and input live in their profile, but
// the game restores a saved input for Player 1 alone, after the profile screen; Player 2 takes the first slot
// free. So before the game looks for a slot for Player 2's guitar (input_bind), this finds the input their profile
// names, when the profile is on Direct Connect or the microphone, and gives it the slot. It has to be there that
// early: moving the input of a running stream crashes the I/O thread, in the callback that feeds the player.
// RS_MODS_MULTIPLAYER=0 is the original. The fix's other half is each edition's own (mods_shared.h).
//
// Both games have the function: the Mac's takes (input, force), Learn & Play's the input in a register, with
// `force` folded away, 0 in every call of either game (each one's symbols.map has the reading), and the hook sees
// the Mac's call. What it reads is the same in both: the ten slots (input_binding: 0-3 an input, 5 nothing), the
// profile's keys (pointers to their text), a string of the profile, the input of a name and its slot.
// Each edition's own version of this left the profile's text to the game when it was too long to be in the
// string, a block of the game's memory at every call; this one frees it.
// ------------------------------------------------------------------------------------------------
#define INPUT_P1_MIC 1
#define INPUT_P2_GUITAR 2
#define INPUT_P2_MIC 3
#define INPUT_NONE 5
#define INPUT_SLOTS 10
#define P2_STRING RS_MODS_TEXT
#define P2_NAME 256

// A pointer for the game, at its own width
static void put_ptr(uint8_t *at, const void *p) {
  uint64_t g = RC_GUEST(p);
  memcpy(at, &g, (size_t)rc_guest_ptr_size);
}

// The game's small string, which its functions write a text into: the text in place or behind a pointer at its
// start, its end at efd_str_size, and efd_str_inline holds the address of that word while the text is in place.
// rs_mods_text_begin makes `s` (RS_MODS_TEXT bytes of the game's memory) an empty one. rs_mods_text_end copies its
// text out and destroys it: a text behind the pointer is the game's allocation, for one too long to be in place,
// and the string is destroyed as the game's own callers of input_profile_string destroy theirs (efd_str_destroy, a
// call in Learn & Play at 0x11dee5e, the same steps inlined on the Mac at 0x1003594b9), which frees that text and
// nothing when it is in place.
void rs_mods_text_begin(uint8_t *s) {
  uint8_t *end = s + RC_OFF(efd_str_size), *in_place = s + RC_OFF(efd_str_inline);
  memset(s, 0, RS_MODS_TEXT);
  put_ptr(end, s);
  put_ptr(in_place, end);
}

void rs_mods_text_end(uint8_t *s, char *text, size_t room) {
  uint8_t *end = s + RC_OFF(efd_str_size), *in_place = s + RC_OFF(efd_str_inline);
  const char *from = rc_mod_ptr(in_place) == (void *)end ? (const char *)s : rc_mod_ptr(s);
  const char *to = rc_mod_ptr(end);
  size_t len = from && to > from ? (size_t)(to - from) : 0;
  if (len >= room) len = room - 1;
  if (len) memcpy(text, from, len);
  text[len] = 0;
  OV_GUEST(efd_str_destroy, (uint64_t)(uintptr_t)s);
}

// The string of Player 2's profile under `key`, as text in `name` (P2_NAME bytes of the game's memory, as is `s`):
// empty when the profile has none
static void profile_string(const void *key, uint8_t *s, char *name) {
  rs_mods_text_begin(s);
  OV_GUEST(input_profile_string, RS_MODS_PLAYER_2, (uint64_t)(uintptr_t)key, (uint64_t)(uintptr_t)s);
  rs_mods_text_end(s, name, P2_NAME);
}

int rs_mods_before_input_bind(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  if (!rs_mods_cfg.multiplayer || OV_U32(a) != INPUT_P2_GUITAR) return 0;
  uint8_t mode = (uint8_t)OV_GUEST(input_mode, RS_MODS_PLAYER_2);
  if (!rs_mods_any_input(mode)) return 0;
  int32_t *binding = (int32_t *)(uintptr_t)RC_GA(input_binding);
  for (int i = 0; i < INPUT_SLOTS; i++)
    if (binding[i] == INPUT_P2_GUITAR) return 0;
  // what the game is handed has to be memory it can reach (rc_mod.h): one block a thread, kept
  static _Thread_local uint8_t *mem;
  if (!mem && !(mem = rc_guest_alloc(P2_STRING + P2_NAME))) return 0;
  char *name = (char *)mem + P2_STRING;
  const void *key = rc_mod_ptr((const void *)(uintptr_t)(mode == RS_MODS_MODE_DIRECT ? RC_GA(input_key_direct)
                                                                                   : RC_GA(input_key_mic)));
  if (!key) {  // the table's word is not the key in this game: said once, as the saved input is then never found
    static int said;
    if (!said++) rs_mods_logf("player 2: no profile key for its saved input (mode %d)", mode);
    return 0;
  }
  profile_string(key, mem, name);
  if (!name[0]) return 0;
  uint64_t manager = OV_GUESTV(input_manager, NULL, 0);
  const uint8_t *in = RC_HOST(OV_GUEST(input_by_name, manager, (uint64_t)(uintptr_t)name));
  if (!in) return 0;
  // a Real Tone Cable is the cable mode's alone (the game's own binding takes it for no other): one a profile
  // names for Direct Connect or the microphone is left, and the player has no input until another is chosen
  if (RC_HAS_OFF(input_cable_slot) && (uint8_t)OV_VCALL((uint64_t)(uintptr_t)RC_GUEST(in), RC_SLOT(input_cable))) {
    static int said;
    if (!said++) rs_mods_logf("player 2: the profile's input \"%s\" is a Real Tone Cable, not one for mode %d: none taken", name, mode);
    return 0;
  }
  uint32_t slot = RC_LD(uint32_t, in + RC_OFF(input_slot));
  if (slot >= INPUT_SLOTS) return 0;
  // a microphone input takes any slot, and finds another; and a player of ours who kept this input from another run
  // gives it to Player 2, or the game would find them another than the one their INPUT shows
  int32_t held = binding[slot];
  if (held == INPUT_NONE || held == INPUT_P1_MIC || held == INPUT_P2_MIC || rs_players_give_up((int)slot)) {
    binding[slot] = INPUT_P2_GUITAR;
    rs_mods_logf("player 2 on \"%s\"", name);
  }
  return 0;
}
