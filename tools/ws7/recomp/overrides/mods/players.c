// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h): their guitar inputs. Written as a mod is (rc_mod.h),
// one source for every edition; it does something only where the switch is taken (rs_mods_cfg.players), which is
// the Mac game so far. With the switch unset no hook is added and nothing here runs.
//
// What the game has for two. An input has an id: 0 Player 1's guitar, 1 their microphone, 2 Player 2's guitar, 3
// their microphone, 5 none. Each of the ten slots of open devices serves one id (input_binding). The detection
// service keeps a note detector for input 0 and one for input 2, which play_detect_input gives out, and
// detect_for_input to the feed of an input's sound. A
// slot's sound is started by the input manager from the names of two events, Play_Player<N>_Input and
// Stop_Player<N>_Input, which the sound banks have for players 1 and 2 (and, with the switch, the overlay's copies
// for 3 and 4: tools/play-native/bank_players.py).
//
// What is added for players 3 and 4:
//   - an id each, 6 and 8 (rs_players_input), which no code of the game's gives a meaning: its tests for a guitar
//     and its tables from an input to a player stop at 3, and say "not a guitar" for these or are never asked;
//   - the input each plays on, by the name the game lists it under (RS_MODS_PLAYER3_INPUT, RS_MODS_PLAYER4_INPUT):
//     after each bind of the game's, and twice a second while a player has none, the slot of that name gets the
//     player's id if no guitar has it, as Player 2's saved input gets its slot (mods_shared.c);
//   - a detector each, made by the game's constructor before the id is in a slot, and given out by the two lookups
//     while it is in one: so the game's code, and the feed on the I/O thread, find it as they find the game's;
//   - their sound: each time the game starts Player 1's, and when a player gets a slot after that, at the next
//     frame the manager is asked to start theirs with their own two events. The manager says yes at once for a
//     slot that plays already.
//
// Not here yet: a detector's listening parts are made when a song starts the input (the Mac's 0x1002315d0), which
// asks for the input's player and their profile, so nothing listens on these until the game has those players;
// their sound is not stopped when Player 1's is; and nothing is saved in a profile.
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"

#define SLOTS 10
#define INPUT_P1_MIC 1
#define INPUT_P2_MIC 3
#define INPUT_NONE 5
#define NAME 256
#define EVENT 32
#define BIND_FRAMES 30

static struct {
  const char *want;            // the input's name, from the environment; null: none asked for
  char *name, *play, *stop;    // the same and the two events' names, where the game can read them
  _Atomic uint64_t detector;   // as the game holds it; 0 until made
  int slot;                    // the slot its id was last put in, -1: none
  int playing;                 // the manager was asked to start that slot's sound
  int said;                    // what the log last said of its input (a line once, not at every bind)
} g_p[RS_PLAYERS_MORE];
static atomic_int g_p1_played;  // the game has started Player 1's sound, at least once
static atomic_int g_sound_due;  // it did so just now, or a player got a slot since: start theirs at the next frame

int rs_players_input(int player) {
  return player >= RS_PLAYERS_GAME && player < RS_PLAYERS_GAME + RS_PLAYERS_MORE ? 6 + 2 * (player - RS_PLAYERS_GAME) : -1;
}

static int more(void) { return rs_mods_cfg.players > RS_PLAYERS_GAME ? rs_mods_cfg.players - RS_PLAYERS_GAME : 0; }

static void say(int i, int what, const char *fmt, ...) {
  if (g_p[i].said == what) return;
  g_p[i].said = what;
  char line[400];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  rs_mods_logf("player %d %s", i + RS_PLAYERS_GAME + 1, line);
}

// The sound of a slot the player has lost. It has to stop before the game starts the slot for an input of its own:
// the manager leaves a slot that plays as it is. After a bind of the game's this runs first; where the game took
// the slot by a way that passes no hook point, up to half a second later.
static void stop_sound(uint64_t manager, int i) {
  if (!g_p[i].playing || g_p[i].slot < 0) return;
  OV_VCALL(manager, RC_SLOT(input_stop), (uint64_t)g_p[i].slot, 0);
  g_p[i].playing = 0;
}

// The players' ids into their slots: after each bind of the game's, and harmless when nothing changed
static void bind(void) {
  int32_t *binding = (int32_t *)(uintptr_t)RC_GA(input_binding);
  uint64_t manager = 0;
  for (int i = 0; i < more(); i++) {
    if (!g_p[i].want) continue;
    int id = rs_players_input(i + RS_PLAYERS_GAME);
    if (g_p[i].slot >= 0 && binding[g_p[i].slot] == id) continue;
    if (!manager) manager = OV_GUESTV(input_manager, NULL, 0);
    if (g_p[i].slot >= 0) {  // the game gave the slot to another input, or cleared them all
      stop_sound(manager, i);
      g_p[i].slot = -1;
    }
    if (!g_p[i].name) {
      char *mem = rc_guest_alloc(NAME + 2 * EVENT);
      if (!mem) continue;
      snprintf(mem, NAME, "%s", g_p[i].want);
      snprintf(mem + NAME, EVENT, "Play_Player%d_Input", i + RS_PLAYERS_GAME + 1);
      snprintf(mem + NAME + EVENT, EVENT, "Stop_Player%d_Input", i + RS_PLAYERS_GAME + 1);
      g_p[i].name = mem, g_p[i].play = mem + NAME, g_p[i].stop = mem + NAME + EVENT;
    }
    const uint8_t *in = RC_HOST(OV_GUEST(input_by_name, manager, (uint64_t)(uintptr_t)g_p[i].name));
    if (!in) {
      say(i, 1, "has no input: none is named \"%s\"", g_p[i].name);
      continue;
    }
    uint32_t slot = RC_LD(uint32_t, in + RC_OFF(input_slot));
    if (slot >= SLOTS) continue;
    int32_t held = binding[slot];  // a microphone input takes any slot, and finds another
    if (held != INPUT_NONE && held != INPUT_P1_MIC && held != INPUT_P2_MIC && held != id) {
      say(i, 2, "has no input: \"%s\" is another player's", g_p[i].name);
      continue;
    }
    if (!atomic_load(&g_p[i].detector)) {
      void *d = rc_guest_alloc((size_t)RC_OFF(detector_size));
      if (!d) continue;
      OV_GUEST(detector_init, (uint64_t)(uintptr_t)d, (uint64_t)id);
      atomic_store(&g_p[i].detector, RC_GUEST(d));
    }
    binding[slot] = id;
    g_p[i].slot = (int)slot;
    say(i, 3 + (int)slot, "on \"%s\" (slot %u, input %d)", g_p[i].name, slot, id);
    if (atomic_load(&g_p1_played)) atomic_store(&g_sound_due, 1);
  }
}

static void after_input_bind(rc_ctx *c, void *user) {
  (void)c; (void)user;
  bind();
}

// The detector of one of their inputs, as the game holds it, into *out: 0 while the input has no slot, as the game's
// own lookups say of an input of its own. 0 for another input: the game's to answer.
static int detector_of(uint32_t input, uint64_t *out) {
  for (int i = 0; i < more(); i++)
    if ((int)input == rs_players_input(i + RS_PLAYERS_GAME)) {
      const int32_t *binding = (const int32_t *)(uintptr_t)RC_GA(input_binding);
      int slot = g_p[i].slot;
      *out = slot >= 0 && binding[slot] == (int32_t)input ? atomic_load(&g_p[i].detector) : 0;
      return 1;
    }
  return 0;
}

static int before_play_detect_input(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t d;
  if (!detector_of(OV_U32(a), &d)) return 0;
  ov_ret_u64(c, d);
  return 1;
}

static int before_detect_for_input(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  uint64_t d;
  if (!detector_of(OV_U32(a), &d)) return 0;
  ov_ret_u64(c, d);
  return 1;
}

static int before_post_event(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *name = OV_PTR(a, const char);
  if (name && !strcmp(name, "Play_Player1_Input")) {
    atomic_store(&g_p1_played, 1);
    atomic_store(&g_sound_due, 1);
  }
  return 0;
}

static int before_frame(rc_ctx *c, void *user) {
  (void)c; (void)user;
  // the game's first binding of its inputs passes no hook point, and an input can be plugged in later: a player
  // without a slot is looked at again twice a second
  static unsigned frames;
  if (++frames % BIND_FRAMES == 0) bind();
  if (!atomic_exchange(&g_sound_due, 0)) return 0;
  uint64_t manager = 0;
  for (int i = 0; i < more(); i++) {
    if (g_p[i].slot < 0) continue;
    if (!manager) manager = OV_GUESTV(input_manager, NULL, 0);
    int ok = (uint8_t)OV_VCALL(manager, RC_SLOT(input_start), (uint64_t)g_p[i].slot, (uint64_t)(uintptr_t)g_p[i].play,
                               (uint64_t)(uintptr_t)g_p[i].stop) != 0;
    if (ok != g_p[i].playing)
      rs_mods_logf("player %d sound: %s (%s, slot %d)", i + RS_PLAYERS_GAME + 1, ok ? "started" : "not started",
                   g_p[i].play, g_p[i].slot);
    g_p[i].playing = ok;
  }
  return 0;
}

// --- profiles ----------------------------------------------------------------------------------------------
// The game's database service keeps a list of profiles, Persistent.Profiles, one entry a player: an empty property
// object each, which a dozen per-player setups then fill (the options' defaults among them) and a profile loaded
// for the player replaces the contents of. Every "this player's option" the game reads goes through that list by
// the player's number. It makes two entries and runs the setups for two; the edit group four_players has the
// setups run for four, and here, at the mid point before the first of them, the list gets its two more entries,
// made as the game makes its own. Always two: three players have a fourth profile nobody uses.
static int g_profiles_value = -1;

static void on_profiles(rc_mid_frame *f, void *user) {
  (void)user;
  void *found = (void *)(uintptr_t)rc_mid_get(f, g_profiles_value);
  if (!found) return;
  uint64_t list = RC_GUEST(found);
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    uint64_t o = OV_GUEST(efd_alloc, (uint64_t)RC_OFF(rs_object_size_property_object), 0);
    if (!o) return;
    OV_GUEST(property_object_ctor, o);
    OV_VCALL(o, RC_SLOT(property_object_ref));  // the maker's reference, as the game takes it
    OV_GUEST(json_array_add, list, o);         // the list takes its own
    OV_VCALL(o, RC_SLOT(json_node_release));
  }
  rs_mods_logf("players: %d profiles", RS_PLAYERS_GAME + RS_PLAYERS_MORE);
}

// 1 when the game will set four profiles up. The edit group goes on only once the mid point is hooked: four setups
// over a list of two would ask for profiles that are not there.
static int profiles_start(void) {
  if (!RC_ADDR(efd_alloc) || !RC_ADDR(property_object_ctor) || !RC_ADDR(json_array_add) ||
      !RC_HAS_OFF(rs_object_size_property_object) || !RC_HAS_OFF(property_object_ref_slot) ||
      !RC_HAS_OFF(json_node_release_slot))
    return 0;
  int point = rc_mid_add_name("players_profiles", on_profiles, NULL);
  if (point < 0 || rc_mid_is_none(point)) return 0;
  g_profiles_value = rc_mid_value(point, "profiles");
  return g_profiles_value >= 0 && !rc_edit_enable("four_players");
}

void rs_players_start(void) {
  static const char *const ENV[RS_PLAYERS_MORE] = {[0] = "RS_MODS_PLAYER3_INPUT", [1] = "RS_MODS_PLAYER4_INPUT"};
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    const char *v = getenv(ENV[i]);
    g_p[i].want = i < more() && v && *v && strlen(v) < NAME ? v : NULL;
    g_p[i].slot = -1;
    g_p[i].playing = g_p[i].said = 0;
  }
  if (!more()) return;
  static int profiles;  // once, as the hooks below
  if (!profiles) {
    profiles = profiles_start() ? 1 : -1;
    if (profiles < 0) rs_mods_logf("players: no profiles for players 3 and 4 (a name, the mid point or the edits are missing)");
  }
  static int hooked;  // the hooks are added once: a second start reads the settings again
  if (!hooked)
    hooked = !RC_ADDR(detector_init) || !RC_HAS_OFF(detector_size) || !RC_HAS_OFF(input_start_slot) ||
             !RC_HAS_OFF(input_stop_slot) ||
             rc_hook_add_name("play_detect_input", before_play_detect_input, NULL, NULL) ||
             rc_hook_add_name("detect_for_input", before_detect_for_input, NULL, NULL) ||
             rc_hook_add_name("input_bind", NULL, after_input_bind, NULL) ||
             rc_hook_add_name("ak_post_event_name", before_post_event, NULL, NULL) ||
             rc_hook_add_name("game_frame", before_frame, NULL, NULL) ? -1 : 1;
  if (hooked < 0) {
    rs_mods_logf("players: no inputs for players 3 and 4 (a name or hook point is missing)");
    for (int i = 0; i < RS_PLAYERS_MORE; i++) g_p[i].want = NULL;
    return;
  }
  for (int i = 0; i < more(); i++)
    if (g_p[i].want) rs_mods_logf("player %d input: \"%s\"", i + RS_PLAYERS_GAME + 1, g_p[i].want);
    else rs_mods_logf("player %d input: none (%s names it)", i + RS_PLAYERS_GAME + 1, ENV[i]);
}
