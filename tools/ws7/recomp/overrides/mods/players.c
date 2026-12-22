// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h): their guitar inputs. Written as a mod is (rc_mod.h),
// one source for every edition; it does something only where the switch is taken (rs_mods_cfg.players), which is
// the Mac game so far. With the switch at 2 no hook is added and nothing here runs.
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
//     player's id if no guitar has it, as Player 2's saved input gets its slot (mods_shared.c). Where two inputs
//     have one name (two Real Tone Cables) each is named with its number among them, "<name> 1", "<name> 2"
//     (list_inputs): the game's own lookup by name finds the first alone;
//   - a detector each, made by the game's constructor before the id is in a slot, and given out by the two lookups
//     while it is in one: so the game's code, and the feed on the I/O thread, find it as they find the game's. Learn &
//     Play has the two lookups in place wherever one is asked, each of which looks for the input's slot first: the edit
//     group four_players has them take the detector from the service by the input's id, for which the service is made
//     larger, and the detector is put there;
//   - the mode the game's two have in their profile, in the player's own in memory: Microphone for an input asked for
//     as one (the detector and the song then take it as such, and the gain is the one for it), Real Tone Cable for a
//     cable and Direct Connect for any other, so that what the saved profile was played with last doesn't decide;
//     and Disconnected for a player with no input, whose notes a song then doesn't listen for, as for the game's two;
//   - their sound: each time the game starts Player 1's, and when a player gets a slot after that, at the next
//     frame the manager is asked to start theirs with their own two events. The manager says yes at once for a
//     slot that plays already. Only while Player 2 is signed in, and stopped as they are signed out: who plays alone
//     doesn't hear the players kept from another run.
//
// Not here: their sound is not stopped when Player 1's is. A profile is read for each, and written back by the game's
// own code when the game saves its two (see the profiles); who plays on what is kept by players_saved.c. A song for them is players_song.c, players_view.c and
// players_tones.c.
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define SLOTS 10
#define INPUT_P1_MIC 1
#define INPUT_P2_MIC 3
#define INPUT_NONE 5
#define NAME 256
#define EVENT 32
#define BIND_FRAMES 30

static struct {
  const char *want;            // the input's name, from the environment or the last run; null: none asked for
  int mic;                     // it is asked for as a microphone
  char *name, *play, *stop;    // the same and the two events' names, where the game can read them
  _Atomic uint64_t detector;   // as the game holds it; 0 until made
  int slot;                    // the slot its id was last put in, -1: none
  int playing;                 // the manager was asked to start that slot's sound
  int said;                    // what the log last said of its input (a line once, not at every bind)
} g_p[RS_PLAYERS_MORE];
static int g_inputs;            // the hooks are in: players 3 and 4 can have inputs
static char g_set[RS_PLAYERS_MORE][NAME];  // an input chosen in the menus (players_menu.c), which `want` then is
static atomic_int g_p1_played;  // the game has started Player 1's sound, at least once
static atomic_int g_sound_due;  // it did so just now, or a player got a slot since: start theirs at the next frame

int rs_players_input(int player) {
  return player >= RS_PLAYERS_GAME && player < RS_PLAYERS_GAME + RS_PLAYERS_MORE ? 6 + 2 * (player - RS_PLAYERS_GAME) : -1;
}

static int more(void) { return rs_mods_cfg.players > RS_PLAYERS_GAME ? rs_mods_cfg.players - RS_PLAYERS_GAME : 0; }
int rs_players_more(void) { return more(); }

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

static int g_profile_read[RS_PLAYERS_MORE];  // a saved profile is in the player's entry (see the profiles)
static uint64_t input_of(const char *name);

// Whether a player is in, or is about to be: they and those of ours before them have a profile, or one asked for that
// is still looked for. Only a player who is in keeps an input from the others. One who is out has theirs while their
// page of the options is shown (its meter), silent and for anyone else to take, and its name for when they are in.
static int is_in(int i);

static void let_go(int i) {
  if (g_p[i].slot < 0) return;
  int32_t *binding = (int32_t *)(uintptr_t)RC_GA(input_binding);
  stop_sound(OV_GUESTV(input_manager, NULL, 0), i);
  if (binding[g_p[i].slot] == rs_players_input(i + RS_PLAYERS_GAME)) binding[g_p[i].slot] = INPUT_NONE;
  g_p[i].slot = -1;
  g_p[i].said = 0;
}

void rs_players_inputs_out(void) {
  for (int i = 0; g_inputs && i < more(); i++)
    if (!is_in(i)) let_go(i);
}

// Whether a slot that serves HELD is the input ID's to take: it has it, nobody has, a microphone input has (which takes
// any slot, and finds another), or a player of ours who is out, who lets go of it
static int can_have(int32_t held, int id) {
  if (held == INPUT_NONE || held == INPUT_P1_MIC || held == INPUT_P2_MIC || held == id) return 1;
  for (int i = 0; i < more(); i++)
    if (held == rs_players_input(i + RS_PLAYERS_GAME) && !is_in(i)) {
      let_go(i);
      return 1;
    }
  return 0;
}

// Whether an input can be one's microphone: any that isn't a Real Tone Cable, which has a mode of its own. 0 when
// there is none of the name, or the modes can't be set.
int rs_players_can_mic(const char *name) {
  if (!name || strlen(name) >= NAME || !RC_HAS_OFF(input_cable_slot) || !RC_ADDR(profile_set_u8) || !RC_ADDR(input_mode) ||
      !rc_mod_ptr((const void *)(uintptr_t)RC_GA(input_key_mode)))
    return 0;
  uint64_t device = input_of(name);
  return device && !(uint8_t)OV_VCALL(device, RC_SLOT(input_cable));
}

// Whether an input of that name is a Real Tone Cable: one the game takes in that mode alone, not as Direct Connect
// or a microphone. 0 when there is none of the name, or it can't be asked.
int rs_players_is_cable(const char *name) {
  if (!name || strlen(name) >= NAME || !RC_HAS_OFF(input_cable_slot)) return 0;
  uint64_t device = input_of(name);
  return device && (uint8_t)OV_VCALL(device, RC_SLOT(input_cable));
}

int rs_players_is_mic(int player) {
  int i = player - RS_PLAYERS_GAME;
  if (player >= 0 && player < RS_PLAYERS_GAME)
    return RC_ADDR(input_mode) && (uint8_t)OV_GUEST(input_mode, (uint64_t)player) == RS_MODS_MODE_MIC;
  return i >= 0 && i < more() && g_p[i].want && g_p[i].mic;
}

// A microphone's name goes into the profile with its mode, as the game's Options write the two: the profile is saved
// with the mode, and played alone would else be on the microphone it had before, or on none.
static void set_mic(int i) {
  static uint8_t *mem;
  const void *key = rc_mod_ptr((const void *)(uintptr_t)RC_GA(input_key_mic));
  if (!key || !RC_ADDR(profile_set_string) || (!mem && !(mem = rc_guest_alloc(RS_G_STRING + NAME)))) return;
  char device[NAME];
  snprintf((char *)mem + RS_G_STRING, NAME, "%s", rs_players_input_device(g_p[i].name, device));
  rs_g_string_over(mem, (const char *)mem + RS_G_STRING, NAME);
  OV_GUEST(profile_set_string, (uint64_t)(i + RS_PLAYERS_GAME), (uint64_t)(uintptr_t)key, RC_GUEST(mem));
}

// The mode of a player's input into their profile in memory, once they have both; and Disconnected once they have a
// profile and no input asked for, as the game's two have it with none: a song's game asks the mode whether to listen
// for their notes at all, and a mode left from an input they had (or from the profile's last run) counts each note
// missed. An input asked for that isn't there leaves the mode as it was.
static void set_mode(int i) {
  if (!g_profile_read[i] || (g_p[i].want && (g_p[i].slot < 0 || !g_p[i].name)) || !RC_HAS_OFF(input_cable_slot) ||
      !RC_ADDR(profile_set_u8) || !RC_ADDR(input_mode))
    return;
  const void *key = rc_mod_ptr((const void *)(uintptr_t)RC_GA(input_key_mode));
  if (!key) return;
  const uint64_t player = (uint64_t)(i + RS_PLAYERS_GAME);
  const int mode = !g_p[i].want                      ? RS_MODS_MODE_DISCONNECTED
                   : !rs_players_can_mic(g_p[i].name) ? RS_MODS_MODE_CABLE
                   : g_p[i].mic                       ? RS_MODS_MODE_MIC
                                                      : RS_MODS_MODE_DIRECT;
  if (mode == RS_MODS_MODE_CABLE) g_p[i].mic = 0;
  if (mode == RS_MODS_MODE_MIC) set_mic(i);
  if ((uint8_t)OV_GUEST(input_mode, player) == mode) return;
  OV_GUEST(profile_set_u8, player, (uint64_t)(uintptr_t)key, (uint64_t)mode);
  rs_mods_logf("player %d input mode: %s", (int)player + 1,
               mode == RS_MODS_MODE_MIC     ? "Microphone"
               : mode == RS_MODS_MODE_CABLE ? "Real Tone Cable"
               : mode == RS_MODS_MODE_DIRECT ? "Direct Connect"
                                             : "Disconnected");
}

// Where the game itself looks a detector up in the service by the input's id (Learn & Play, with the edits in): the
// player's is put there, again at each bind as the service may be another by then
static void put_detector(int i) {
  if (!RC_HAS_OFF(detection_service_by_input)) return;
  const uint64_t service = rs_g_ptr((const void *)(uintptr_t)RC_GA(detection_service));
  const int id = rs_players_input(i + RS_PLAYERS_GAME);
  if (service)
    RC_ST(uint32_t, (uint8_t *)RC_HOST(service) + RC_OFF(detection_service_by_input) + 2 * id,
          (uint32_t)atomic_load(&g_p[i].detector));
}

// The game's inputs in its order: each one's device (what input_by_name gives: a SoundInput's first word), its name,
// and the name a player knows it by. That
// is the device's, but where two or more have the same one (two Real Tone Cables) each gets its number among them
// after it, "<name> 1", "<name> 2": input_by_name gives the first of a name, so by the name alone a player could
// never have the second. -1 when they can't be listed.
typedef struct {
  uint64_t dev;
  char name[NAME], device[NAME];
} listed_input;

static int list_inputs(listed_input *out, int max) {
  if (!RC_HAS_OFF(input_first) || !RC_HAS_OFF(input_size) || !RC_HAS_OFF(input_name_slot)) return -1;
  uint64_t manager = OV_GUESTV(input_manager, NULL, 0);
  int n = 0;
  for (int k = 0; manager && k < SLOTS && n < max; k++) {
    // a SoundInput's first word is its device's object, which has the name (input_by_name looks at these)
    uint64_t device = rs_g_ptr(RC_HOST(manager + (uint64_t)(RC_OFF(input_first) + k * RC_OFF(input_size))));
    const char *name = device ? RC_HOST(OV_VCALL(device, RC_SLOT(input_name))) : NULL;
    if (!name || !*name || strlen(name) >= NAME - 4) continue;
    out[n].dev = device;
    snprintf(out[n].device, NAME, "%s", name);
    snprintf(out[n].name, NAME, "%s", name);
    n++;
  }
  for (int k = 0; k < n; k++) {
    int same = 0, place = 0;
    for (int j = 0; j < n; j++)
      if (!strcmp(out[j].device, out[k].device)) same++, place += j <= k;
    if (same > 1) snprintf(out[k].name, NAME, "%s %d", out[k].device, place);
  }
  return n;
}

// The input a player's name stands for (list_inputs), as input_by_name gives one: by that name, or else the first
// whose device has it, in any case, as the game's own lookup finds it (an input chosen before a second one of the name
// came). The game's isn't asked: it takes each of the ten to be there, and a saved input is looked for from the first
// frames on, when the game may have made none of them yet, or not all. 0: none.
static uint64_t input_of(const char *name) {
  listed_input l[SLOTS];
  int n = list_inputs(l, SLOTS);
  for (int k = 0; k < n; k++)
    if (!strcmp(l[k].name, name)) return l[k].dev;
  for (int k = 0; k < n; k++)
    if (!strcasecmp(l[k].device, name)) return l[k].dev;
  return 0;
}

const char *rs_players_input_device(const char *name, char *out) {
  listed_input l[SLOTS];
  int n = list_inputs(l, SLOTS);
  for (int k = 0; name && k < n; k++)
    if (!strcmp(l[k].name, name)) return strcpy(out, l[k].device);
  return name;
}

// A player's id into the slot of their input, if it is there and theirs to have. One who is out gets none unless ASKED
static void bind_one(int i, int asked) {
  int32_t *binding = (int32_t *)(uintptr_t)RC_GA(input_binding);
  if (!g_p[i].want) return;
  put_detector(i);
  int id = rs_players_input(i + RS_PLAYERS_GAME);
  if (g_p[i].slot >= 0 && binding[g_p[i].slot] == id) return;
  if (g_p[i].slot >= 0) {  // the game gave the slot to another input, or cleared them all
    stop_sound(OV_GUESTV(input_manager, NULL, 0), i);
    g_p[i].slot = -1;
  }
  if (!asked && !is_in(i)) return;
  if (!g_p[i].name) {
    char *mem = rc_guest_alloc(NAME + 2 * EVENT);
    if (!mem) return;
    snprintf(mem, NAME, "%s", g_p[i].want);
    snprintf(mem + NAME, EVENT, "Play_Player%d_Input", i + RS_PLAYERS_GAME + 1);
    snprintf(mem + NAME + EVENT, EVENT, "Stop_Player%d_Input", i + RS_PLAYERS_GAME + 1);
    g_p[i].name = mem, g_p[i].play = mem + NAME, g_p[i].stop = mem + NAME + EVENT;
  }
  const uint8_t *in = RC_HOST(input_of(g_p[i].name));
  if (!in) {
    say(i, 1, "has no input: none is named \"%s\"", g_p[i].name);
    return;
  }
  uint32_t slot = RC_LD(uint32_t, in + RC_OFF(input_slot));
  if (slot >= SLOTS) return;
  int32_t held = binding[slot];
  if (!can_have(held, id)) {
    say(i, 2, "has no input: \"%s\" is another player's (input %d)", g_p[i].name, held);
    return;
  }
  if (!atomic_load(&g_p[i].detector)) {
    void *d = rc_guest_alloc((size_t)RC_OFF(detector_size));
    if (!d) return;
    OV_GUEST(detector_init, (uint64_t)(uintptr_t)d, (uint64_t)id);
    atomic_store(&g_p[i].detector, RC_GUEST(d));
    put_detector(i);
  }
  binding[slot] = id;
  g_p[i].slot = (int)slot;
  say(i, 3 + (int)slot, "on \"%s\" (slot %u, input %d)", g_p[i].name, slot, id);
  if (atomic_load(&g_p1_played)) atomic_store(&g_sound_due, 1);
  set_mode(i);
}

// All of them: after each bind of the game's, and harmless when nothing changed
static void bind(void) {
  for (int i = 0; i < more(); i++) bind_one(i, 0);
}

void rs_players_inputs_shown(void) {
  for (int i = 0; g_inputs && i < more(); i++) bind_one(i, 1);
}

static void after_input_bind(rc_ctx *c, void *user) {
  (void)c; (void)user;
  bind();
}

// The inputs the game has, by their names and in its order: what a player chooses from in the menus
// (players_menu.c). -1 when they can't be listed
int rs_players_inputs(char (*names)[RS_PLAYERS_NAME], int max) {
  listed_input l[SLOTS];
  int n = g_inputs ? list_inputs(l, SLOTS) : -1;
  if (n > max) n = max;
  for (int k = 0; k < n; k++) snprintf(names[k], RS_PLAYERS_NAME, "%s", l[k].name);
  return n;
}

// A player of the game's (0 or 1) given the slot of the input of that name, in place of the one their guitar
// had: the game keeps a slot once given, whatever the profile then says, so a change of input in the menus moves
// it here. A null name gives the slot up, for the game to find one by the profile's mode. 0, with nothing
// changed, when the input is another player's or not there.
int rs_players_game_input(int player, const char *name) {
  if (player < 0 || player >= RS_PLAYERS_GAME || (name && strlen(name) >= NAME)) return 0;
  int32_t *binding = (int32_t *)(uintptr_t)RC_GA(input_binding);
  const int id = 2 * player;
  int slot = -1;
  if (name) {
    const uint8_t *in = RC_HOST(input_of(name));
    if (!in) return 0;
    slot = (int)RC_LD(uint32_t, in + RC_OFF(input_slot));
    if (slot < 0 || slot >= SLOTS) return 0;
    if (!can_have(binding[slot], id)) return 0;
  }
  for (int k = 0; k < SLOTS; k++)
    if (binding[k] == id) binding[k] = INPUT_NONE;
  if (slot >= 0) binding[slot] = id;
  return 1;
}

const char *rs_players_input_name(int player) {
  int i = player - RS_PLAYERS_GAME;
  return g_inputs && i >= 0 && i < more() ? g_p[i].want : NULL;
}

// A player of ours takes the input of that name in place of the one they had, as a microphone with `mic`, or none
// for a null: 1 when they then have it. 0 leaves the player with none (the input is another player's, or there is none of the name).
int rs_players_set_input(int player, const char *name, int mic) {
  int i = player - RS_PLAYERS_GAME;
  if (!g_inputs || i < 0 || i >= more() || (name && strlen(name) >= NAME)) return 0;
  let_go(i);
  g_p[i].said = 0;
  g_p[i].mic = mic && rs_players_can_mic(name);
  if (!name || !*name) {
    g_p[i].want = NULL;
    rs_mods_logf("player %d input: none", player + 1);
    set_mode(i);
    return 1;
  }
  if (name != g_set[i]) snprintf(g_set[i], NAME, "%s", name);
  g_p[i].want = g_set[i];
  if (g_p[i].name) snprintf(g_p[i].name, NAME, "%s", g_set[i]);
  bind_one(i, 1);
  return g_p[i].slot >= 0;
}

int rs_players_give_up(int slot) {
  const int32_t *binding = (const int32_t *)(uintptr_t)RC_GA(input_binding);
  for (int i = 0; i < more(); i++)
    if (g_p[i].slot == slot && binding[slot] == rs_players_input(i + RS_PLAYERS_GAME)) {
      let_go(i);
      return 1;
    }
  return 0;
}

int rs_players_input_taken(int player) {
  int i = player - RS_PLAYERS_GAME;
  if (!g_inputs || i < 0 || i >= more() || !g_p[i].want || g_p[i].slot >= 0) return 0;
  const uint8_t *in = RC_HOST(input_of(g_p[i].want));
  const uint32_t slot = in ? RC_LD(uint32_t, in + RC_OFF(input_slot)) : SLOTS;
  return slot < SLOTS && ((const int32_t *)(uintptr_t)RC_GA(input_binding))[slot] != INPUT_NONE;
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

int rs_players_hears(int player) {
  uint64_t d = 0;
  return detector_of((uint32_t)rs_players_input(player), &d) && d;
}

static int before_play_detect_input(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint64_t d;
  if (!detector_of(OV_U32(a), &d)) return 0;
  ov_ret_u64(c, d);
  return 1;
}

// The feed of an input's sound, on the audio thread. The game gives the feed to a slot as a detector is started
// (detect_start: a song, a tuner, the options' meters) and takes it away before the detector's parts are made again,
// waiting for a feed under way; a slot keeps its feed when it goes to another input. The feed finds the detector by
// the slot's input, so a slot that changed hands on the options, which the game's own menus never do with a feed on,
// feeds a detector that was never started, or one whose parts are being made: a write through a part that is not
// there. The feed is given a detector only while its first part says it is fed (detector_part_fed), which is the
// time the game's own waiting covers; otherwise none, as for an input with no slot. (Learn & Play has the lookup in
// the feed itself, where the edit FD1 of the group four_players does the same.)
static uint64_t fed(uint64_t d) {
  const uint64_t part = d ? rs_g_ptr(RC_HOST(d)) : 0;
  return part && RC_LD(uint8_t, (const uint8_t *)RC_HOST(part) + RC_OFF(detector_part_fed)) ? d : 0;
}

static int before_detect_for_input(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_U64(a);
  uint64_t d;
  if (!detector_of(OV_U32(a), &d)) return 0;
  ov_ret_u64(c, fed(d));
  return 1;
}

// (and the game's own two the same way)
static void after_detect_for_input(rc_ctx *c, void *user) {
  (void)user;
  c->r[0] = fed(c->r[0]);
}

// The slot of an input as list_inputs gives it, SLOTS for none
static uint32_t slot_of(uint64_t device) {
  return device ? RC_LD(uint32_t, (const uint8_t *)RC_HOST(device) + RC_OFF(input_slot)) : SLOTS;
}

int rs_players_game_has(int player, char *name) {
  const int32_t *binding = (const int32_t *)(uintptr_t)RC_GA(input_binding);
  listed_input l[SLOTS];
  const int n = list_inputs(l, SLOTS);
  for (int k = 0; k < n; k++) {
    const uint32_t slot = slot_of(l[k].dev);
    if (slot >= SLOTS || binding[slot] != 2 * player) continue;
    snprintf(name, NAME, "%s", l[k].name);
    return 1;
  }
  return 0;
}

// Whether what a slot serves is the guitar of a player other than this one, who is in
static int is_others(int32_t held, int player) {
  for (int p = 0; p < RS_PLAYERS_GAME; p++)
    if (held == 2 * p) return p != player;
  for (int i = 0; i < more(); i++)
    if (held == rs_players_input(i + RS_PLAYERS_GAME)) return is_in(i);
  return 0;
}

int rs_players_game_taken(int player, const char *name) {
  const uint32_t slot = slot_of(input_of(name));
  return slot < SLOTS && is_others(((const int32_t *)(uintptr_t)RC_GA(input_binding))[slot], player);
}

int rs_players_cable_free(int player) {
  listed_input l[SLOTS];
  const int n = list_inputs(l, SLOTS);
  int cables = 0;
  for (int k = 0; k < n; k++) {
    if (!rs_players_is_cable(l[k].name)) continue;
    cables++;
    if (!rs_players_game_taken(player, l[k].name)) return 1;
  }
  return !cables;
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

// A song asks for a player's sound again: at the next frame, as the manager is asked for all of them
int rs_players_sound(int player) {
  int i = player - RS_PLAYERS_GAME;
  if (!g_inputs || i < 0 || i >= more() || g_p[i].slot < 0) return 0;
  atomic_store(&g_sound_due, 1);
  return 1;
}

static void profiles_look(void);

// Whether Multiplayer is on: Player 2 is signed in, which is the game's own sign of it (its main menu signs them out
// each time it is shown). Who chose a profile and an input here is in from the start of every run, and is heard only
// then: somebody who plays alone doesn't hear them. Where the game can't be asked, yes. It is asked only once there is
// a sound to start or to stop: at the start of a run the game has nothing yet that signs players in.
static int g_multiplayer;

static int multiplayer(void) {
  if (!rs_g_has_signin() || !RC_HAS_OFF(signin_player_slot)) return 1;
  const uint64_t service = rs_g_signin();
  return service && (int32_t)OV_VCALL(service, RC_SLOT(signin_player), RS_MODS_PLAYER_2) != -1;
}

static void multiplayer_look(void) {
  const int was = g_multiplayer;
  g_multiplayer = multiplayer();
  if (g_multiplayer == was) return;
  if (g_multiplayer) {
    if (atomic_load(&g_p1_played)) atomic_store(&g_sound_due, 1);
    return;
  }
  for (int i = 0; i < more(); i++) stop_sound(OV_GUESTV(input_manager, NULL, 0), i);
}

static int before_frame(rc_ctx *c, void *user) {
  (void)c; (void)user;
  // the game's first binding of its inputs passes no hook point, and an input can be plugged in later: a player
  // without a slot is looked at again twice a second
  static unsigned frames;
  if (++frames % BIND_FRAMES == 0) {
    bind();
    if (g_multiplayer || atomic_load(&g_p1_played)) multiplayer_look();
    profiles_look();
    rs_players_saved_frame();
  }
  rs_players_menu_frame();
  if (!atomic_load(&g_sound_due)) return 0;
  multiplayer_look();
  atomic_store(&g_sound_due, 0);
  if (!g_multiplayer) return 0;  // (asked for again once it is on)
  uint64_t manager = 0;
  for (int i = 0; i < more(); i++) {
    if (g_p[i].slot < 0 || !is_in(i)) continue;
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
//
// A saved profile for a player (RS_MODS_PLAYER3_PROFILE, RS_MODS_PLAYER4_PROFILE: its name, as the profile list
// shows it). The game's own way to give a player one stops at two players in every layer (the list's command and
// the profile service refuse a third, and the object that loads and saves a player's file exists for two). Here the
// game's storage reads and parses a file of the save folder, as the service has it read LocalProfiles.json, the list
// of profiles with each one's name and id; the profile's own file is the id and "_PRFLDB", and its members are merged
// into the player's entry over the defaults the setups left. What the player changes in it is written back to that
// file by the game's own code (see the profiles written, below).
static int g_profiles_value = -1;
static uint64_t g_entry[RS_PLAYERS_MORE];    // the two entries made here, as the game holds them; 0 until made
static const char *g_profile[RS_PLAYERS_MORE];  // the profile's name, from there too; null: none asked for
static int g_profile_tries;                  // looks left for the list of profiles; 0: done, or given up
static char g_chosen[RS_PLAYERS_MORE][NAME]; // a name chosen in the menus (players_menu.c), which g_profile then is
// A profile is merged into the entry over what is there, and nothing takes a member out again: the entry a second
// profile is read into in a run keeps what the first had and the second lacks (a song's statistics, say). It is
// played so, and written to no file from then on in the run (see the profiles written): the next run reads the one
// chosen into a fresh entry.
static char g_first[RS_PLAYERS_MORE][NAME];  // the first profile read into the player's entry in this run
static int g_mixed[RS_PLAYERS_MORE];         // another has been read into it since

#define PROFILE_TRIES 20  // ten seconds from the first frame: the storage and the list are there well before
#define PROFILE_ID 40
#define PROFILE_FILE 64

const char *rs_players_profile(int player) {
  int i = player - RS_PLAYERS_GAME;
  return i >= 0 && i < RS_PLAYERS_MORE && g_profile_read[i] ? g_profile[i] : NULL;
}

static int is_in(int i) {
  for (int k = 0; k <= i; k++)
    if (!g_profile_read[k] && (!g_profile[k] || g_profile_tries <= 0)) return 0;
  return 1;
}

// A file of the save folder as the game's document, with a reference for the caller, and its object in `object`
// (the caller's `out` is a pointer's room in the game's memory, `file` the name there); 0 when it can't be read
static uint64_t document(uint8_t *out, const char *file, uint64_t *object) {
  uint64_t storage = OV_GUESTV(profile_storage, NULL, 0);
  memset(out, 0, 8);
  *object = 0;
  if (!storage) return 0;
  rs_g_vcall_out(out, storage, (int)RC_SLOT(profile_storage_json), (uint64_t)(uintptr_t)file);
  uint64_t doc = rs_g_ptr(out);
  if (doc) *object = OV_VCALL(doc, RC_SLOT(json_node_object));
  return doc;
}

// The text of an object's member, in `text` (`room` bytes); empty when it has none. `s` and `key` are the game's
// memory: a small string's room, and the member's name
static void member_text(uint64_t object, uint8_t *s, const char *key, char *text, size_t room) {
  rs_mods_text_begin(s);
  OV_GUEST(json_get_text, (uint64_t)(uintptr_t)s, object, (uint64_t)(uintptr_t)key);
  rs_mods_text_end(s, text, room);
}

// The profiles asked for, read into the players' entries: 1 when there is no more to do, 0 to look again later
// (the list of profiles could not be read yet)
enum { OUT = 0, STRING = 8, KEY = STRING + RS_MODS_TEXT, FILE_ = KEY + 16, SIZE = FILE_ + PROFILE_FILE };
static uint8_t *g_mem;  // room in the game's memory for what its calls read and write here

// The list of saved profiles as the game's document, with a reference for the caller, and its array in `list`
// with how many it has in `n`; 0 when it can't be read
static uint64_t saved_profiles(uint64_t *list, uint32_t *n) {
  char *key = (char *)g_mem + KEY, *file = (char *)g_mem + FILE_;
  uint64_t all = 0;
  *list = 0;
  snprintf(file, PROFILE_FILE, "LocalProfiles.json");
  uint64_t doc = document(g_mem + OUT, file, &all);
  if (doc && all) {
    snprintf(key, 16, "Profiles");
    *list = OV_GUEST(json_find_array, all, (uint64_t)(uintptr_t)key);
  }
  *n = *list ? rs_g_count(*list) : 0;
  return doc;
}

static int profiles_can_load(void);
static void read_from(int i, const char *file);

int rs_players_saved(char (*names)[RS_PLAYERS_NAME], int max) {
  if (!profiles_can_load() || (!g_mem && !(g_mem = rc_guest_alloc(SIZE)))) return -1;
  uint8_t *mem = g_mem;
  char *key = (char *)mem + KEY;
  uint64_t list = 0;
  uint32_t n = 0;
  uint64_t doc = saved_profiles(&list, &n);
  if (!doc) return -1;
  int count = 0;
  for (uint32_t k = 0; k < n && count < max; k++) {
    OV_GUEST(json_array_at, (uint64_t)(uintptr_t)(mem + OUT), list, k);
    uint64_t value = rs_g_ptr(mem + OUT), o = value ? OV_VCALL(value, RC_SLOT(json_node_object)) : 0;
    if (o) {
      snprintf(key, 16, "PlayerName");
      member_text(o, mem + STRING, key, names[count], RS_PLAYERS_NAME);
      if (*names[count]) count++;
    }
    if (value) OV_VCALL(value, RC_SLOT(json_node_release));
  }
  OV_VCALL(doc, RC_SLOT(json_node_release));
  return count;
}

static int profiles_load(void) {
  if (!g_mem && !(g_mem = rc_guest_alloc(SIZE))) return 1;
  uint8_t *mem = g_mem;
  char *key = (char *)mem + KEY, *file = (char *)mem + FILE_;
  uint64_t list = 0;
  uint32_t n = 0;
  uint64_t doc = saved_profiles(&list, &n);
  if (!doc) return 0;
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    if (!g_profile[i] || !g_entry[i] || g_profile_read[i]) continue;
    char id[PROFILE_ID] = "";
    int named = 0;
    for (uint32_t k = 0; k < n && !named; k++) {
      OV_GUEST(json_array_at, (uint64_t)(uintptr_t)(mem + OUT), list, k);
      uint64_t value = rs_g_ptr(mem + OUT), o = value ? OV_VCALL(value, RC_SLOT(json_node_object)) : 0;
      if (o) {
        char name[NAME];
        snprintf(key, 16, "PlayerName");
        member_text(o, mem + STRING, key, name, sizeof name);
        if (!strcmp(name, g_profile[i])) {
          named = 1;
          snprintf(key, 16, "UniqueID");
          member_text(o, mem + STRING, key, id, sizeof id);
        }
      }
      if (value) OV_VCALL(value, RC_SLOT(json_node_release));
    }
    // the id becomes a file's name: letters and digits, as the game makes them, or it is not used
    int plain = *id != 0;
    for (const char *c = id; *c; c++)
      if (!((*c >= '0' && *c <= '9') || (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z'))) plain = 0;
    uint64_t one = 0, saved = 0;
    if (plain) {
      snprintf(file, PROFILE_FILE, "%s_PRFLDB", id);
      one = document(mem + OUT, file, &saved);
    }
    if (saved) {
      OV_GUEST(json_object_merge, g_entry[i], saved, 1);
      if (!*g_first[i]) snprintf(g_first[i], sizeof g_first[i], "%s", g_profile[i]);
      else if (strcmp(g_first[i], g_profile[i])) g_mixed[i] = 1;
      g_profile_read[i] = 1;
      rs_mods_logf("player %d profile: \"%s\" (read)", i + RS_PLAYERS_GAME + 1, g_profile[i]);
      if (g_inputs) bind_one(i, 0);  // in from now on: their input is theirs, if nobody took it, and is heard
      if (g_p[i].slot >= 0 && atomic_load(&g_p1_played)) atomic_store(&g_sound_due, 1);
      set_mode(i);
      read_from(i, file);  // as read, with the mode of the input it is played on: what is put over it after is a change
      rs_players_saved_options(i + RS_PLAYERS_GAME);
    } else if (named) {
      rs_mods_logf("player %d has no profile: the file of \"%s\" could not be read", i + RS_PLAYERS_GAME + 1, g_profile[i]);
    } else {
      rs_mods_logf("player %d has no profile: none is named \"%s\"", i + RS_PLAYERS_GAME + 1, g_profile[i]);
    }
    if (one) OV_VCALL(one, RC_SLOT(json_node_release));
  }
  OV_VCALL(doc, RC_SLOT(json_node_release));
  return 1;
}

// --- the profiles written ------------------------------------------------------------------------------------
// The profile read for player 3 or 4 is written back to the file it was read from, by the game's own code: the text
// the game makes of a player's entry for its save (profile_text), and the game's write of a save file
// (save_file_write, in Learn & Play save_file_write_short: packed, encrypted and handed to the Steam storage's
// FileWrite, which is the app's own copy of the saves, never Steam's), as GRProfileSave does for Players 1 and 2.
// That is done when the game saves one of its two (profile_save_now, in Learn & Play profile_save_now_one), and
// before another profile is chosen for the player; and only when the text is another
// than at the read or the last write. Never written: a profile that another player has (the other of ours, or
// Player 1's or 2's, by the names of the files the service gives theirs); one that was not read whole; one read into
// an entry that had another profile's in this run (g_mixed); any file but the one it was read from; anything while
// the storage is not the app's own (the Steam layer's), or the service would not write through it. Before the first write of a file in a run, the file as it is is kept beside it, its
// name and ".before-players".
static char g_file[RS_PLAYERS_MORE][PROFILE_FILE];  // the file the profile was read from: empty, none
static uint64_t g_sum[RS_PLAYERS_MORE];             // its text, at the read or the last write; 0: not known
static char g_beside[2 * RS_PLAYERS_MORE][PROFILE_FILE];  // files kept beside themselves in this run
static pthread_mutex_t g_writing = PTHREAD_MUTEX_INITIALIZER;
static int g_write_said[RS_PLAYERS_MORE];  // a reason not to write, logged once a player

#define KEPT_BESIDE ".before-players"
#define SAVE_KIND "PRFLDB"

// The room for what the calls read and write here, a thread's own: the game saves on the thread that asks
enum { W_TEXT = 0, W_NAME = W_TEXT + RS_MODS_TEXT, W_OTHER = W_NAME + PROFILE_FILE, W_KIND = W_OTHER + RS_MODS_TEXT,
       W_FUNCTOR = W_KIND + 16, W_SIZE = W_FUNCTOR + 16 };
static _Thread_local uint8_t *t_wmem;

static int can_write(void) {
  return RC_ADDR(profile_text) && (RS_G64() ? RC_ADDR(save_file_write) : RC_ADDR(save_file_write_short)) &&
         RC_ADDR(profile_save_done) && RC_ADDR(tone_context) && rs_g_has_signin() &&
         RC_HAS_OFF(signin_save_name_slot) && RC_HAS_OFF(signin_cloud_slot) && RC_ADDR(efd_str_destroy) &&
         (t_wmem || (t_wmem = rc_guest_alloc(W_SIZE)));
}

static uint64_t sum_of(const char *text, size_t n) {  // FNV-1a; never 0
  uint64_t h = 1469598103934665603ull;
  while (n--) h = (h ^ (uint8_t)*text++) * 1099511628211ull;
  return h ? h : 1;
}

// The text the game saves of a player's entry, in the string at `s` (the game's memory, RS_MODS_TEXT bytes): its
// first byte and length in *text and *n; 0 when it has none, or no end of its own. The caller destroys the string.
static int text_of(int player, uint8_t *s, const char **text, size_t *n) {
  rs_mods_text_begin(s);
  OV_GUEST(profile_text, rs_g_ptr((const void *)(uintptr_t)RC_GA(tone_context)), (uint64_t)player, RC_GUEST(s));
  uint8_t *end = s + RC_OFF(efd_str_size), *in_place = s + RC_OFF(efd_str_inline);
  const char *from = rc_mod_ptr(in_place) == (void *)end ? (const char *)s : rc_mod_ptr(s);
  const char *to = rc_mod_ptr(end);
  if (!from || !to || to <= from || *to) return 0;
  *text = from;
  *n = (size_t)(to - from);
  return 1;
}

// The sum of the text the game makes of a player's entry now; 0 when it makes none
static uint64_t sum_now(int player) {
  const char *text;
  size_t n;
  const uint64_t sum = text_of(player, t_wmem + W_TEXT, &text, &n) ? sum_of(text, n) : 0;
  OV_GUEST(efd_str_destroy, RC_GUEST(t_wmem + W_TEXT));
  return sum;
}

static void read_from(int i, const char *file) {
  snprintf(g_file[i], sizeof g_file[i], "%s", file);
  g_sum[i] = 0;
  g_write_said[i] = 0;
  if (can_write()) g_sum[i] = sum_now(i + RS_PLAYERS_GAME);
}

// The Steam layer's remote storage, which the game's saves are written to: none unless it is the layer's own (the
// app's copy of the saves), and not Steam's. On the Mac its ISteamRemoteStorage, in the image of the layer; in
// Learn & Play, whose layer is always the app's own and serves the game from functions of the program, those
// (steam32h_file_*, win-x86/shims/steam/steam32_host.h).
typedef _Bool (*file_write_fn)(void *, const char *, const void *, int32_t);
typedef int32_t (*file_read_fn)(void *, const char *, void *, int32_t);
typedef _Bool (*file_exists_fn)(void *, const char *);
typedef int32_t (*file_size_fn)(void *, const char *);
typedef int64_t (*file_time_fn)(void *, const char *);
enum { FILE_WRITE = 0, FILE_READ = 1, FILE_EXISTS = 13, FILE_SIZE = 15, FILE_TIME = 16 };  // ISteamRemoteStorage014
#define STORAGE_FN(o, slot, type) ((type)((*(void ***)(o))[slot]))
static struct {
  void *mac;  // the Mac layer's object
  int (*write)(const char *, const void *, int32_t);
  int32_t (*read)(const char *, void *, int32_t, uint32_t);
  int (*exists)(const char *);
  int32_t (*size)(const char *);
  int64_t (*time)(const char *);
} g_st;

static int storage(void) {
  static int looked, ok;
  if (looked) return ok;
  looked = 1;
  if (!RS_G64()) {
    g_st.write = (int (*)(const char *, const void *, int32_t))dlsym(RTLD_DEFAULT, "steam32h_file_write");
    g_st.read = (int32_t (*)(const char *, void *, int32_t, uint32_t))dlsym(RTLD_DEFAULT, "steam32h_file_read");
    g_st.exists = (int (*)(const char *))dlsym(RTLD_DEFAULT, "steam32h_file_exists");
    g_st.size = (int32_t (*)(const char *))dlsym(RTLD_DEFAULT, "steam32h_file_size");
    g_st.time = (int64_t (*)(const char *))dlsym(RTLD_DEFAULT, "steam32h_file_timestamp");
    return ok = g_st.write && g_st.read && g_st.exists && g_st.size && g_st.time;
  }
  void *(*create)(const char *) = (void *(*)(const char *))dlsym(RTLD_DEFAULT, "SteamInternal_CreateInterface");
  void *s = create ? create("STEAMREMOTESTORAGE_INTERFACE_VERSION014") : NULL;
  Dl_info a, b;
  if (s && dladdr((void *)create, &a) && dladdr(s, &b) && a.dli_fbase == b.dli_fbase) g_st.mac = s;
  return ok = g_st.mac != NULL;
}
static int st_exists(const char *f) {
  return g_st.mac ? STORAGE_FN(g_st.mac, FILE_EXISTS, file_exists_fn)(g_st.mac, f) : g_st.exists(f);
}
static int32_t st_size(const char *f) {
  return g_st.mac ? STORAGE_FN(g_st.mac, FILE_SIZE, file_size_fn)(g_st.mac, f) : g_st.size(f);
}
static int64_t st_time(const char *f) {
  return g_st.mac ? STORAGE_FN(g_st.mac, FILE_TIME, file_time_fn)(g_st.mac, f) : g_st.time(f);
}
static int32_t st_read(const char *f, void *bytes, int32_t n) {
  return g_st.mac ? STORAGE_FN(g_st.mac, FILE_READ, file_read_fn)(g_st.mac, f, bytes, n) : g_st.read(f, bytes, n, 0);
}
static int st_write(const char *f, const void *bytes, int32_t n) {
  return g_st.mac ? STORAGE_FN(g_st.mac, FILE_WRITE, file_write_fn)(g_st.mac, f, bytes, n) : g_st.write(f, bytes, n);
}

// 1 when Player 1 or 2 has the file, or that can't be told: the service's name of their save file of the kind
static int theirs(const char *file) {
  const uint64_t service = rs_g_signin();
  if (!service) return 1;
  snprintf((char *)t_wmem + W_KIND, 16, SAVE_KIND);
  for (int player = 0; player < RS_PLAYERS_GAME; player++) {
    char name[PROFILE_FILE];
    rs_mods_text_begin(t_wmem + W_OTHER);
    const uint64_t out = RC_GUEST(t_wmem + W_OTHER);  // the place of the name: before the service on the Mac, after it in Learn & Play
    const uint64_t args[] = {RS_G64() ? out : service, RS_G64() ? service : out, (uint64_t)player, RC_GUEST(t_wmem + W_KIND)};
    ov_vcall_n(service, (int)RC_SLOT(signin_save_name), args, 4);
    rs_mods_text_end(t_wmem + W_OTHER, name, sizeof name);
    if (!strcasecmp(name, file)) return 1;
  }
  return 0;
}

// The file as it is, kept beside it once a run (1), or there is none to keep; 0 when it could not be kept
static int keep_beside(const char *file) {
  for (int k = 0; k < 2 * RS_PLAYERS_MORE; k++)
    if (!strcmp(g_beside[k], file)) return 1;
  int k = 0;
  while (k < 2 * RS_PLAYERS_MORE && *g_beside[k]) k++;
  if (k == 2 * RS_PLAYERS_MORE) return 0;
  char beside[PROFILE_FILE + sizeof KEPT_BESIDE];
  snprintf(beside, sizeof beside, "%s" KEPT_BESIDE, file);
  int ok = 1;
  if (st_exists(file)) {
    const int32_t size = st_size(file);
    void *bytes = size > 0 ? malloc((size_t)size) : NULL;
    ok = bytes && st_read(file, bytes, size) == size && st_write(beside, bytes, size);
    free(bytes);
    if (ok) rs_mods_logf("players: %s kept as %s before it is written", file, beside);
  }
  if (ok) snprintf(g_beside[k], sizeof g_beside[k], "%s", file);
  return ok;
}

static void not_written(int i, const char *why) {
  if (g_write_said[i]++) return;
  rs_mods_logf("player %d profile: \"%s\" not written (%s)", i + RS_PLAYERS_GAME + 1, g_profile[i], why);
}

static void write_one(int i, const char *when) {
  const int player = i + RS_PLAYERS_GAME;
  if (!g_profile_read[i] || !g_profile[i] || !*g_file[i]) return;  // nothing read whole
  const uint64_t sum = sum_now(player);
  if (sum && sum == g_sum[i]) return;  // as it was read or last written
  const uint64_t service = rs_g_signin();
  const char *no = !sum ? "the game made no text of it"
                 : !g_sum[i] ? "its text at the read is not known"
                 : g_mixed[i] ? "another profile was read into this player's before it in this run: the next run writes it"
                 : !storage() ? "the saves are not the app's own"
                 : !service ? "the game has no service for its saves yet"
                 : !(uint8_t)OV_VCALL(service, RC_SLOT(signin_cloud)) ? "the service writes no saves to the storage"
                 : NULL;
  for (int k = 0; k < RS_PLAYERS_MORE && !no; k++)
    if (k != i && g_profile_read[k] && g_profile[k] && !strcmp(g_profile[k], g_profile[i])) no = "the other player has it too";
  if (!no && theirs(g_file[i])) no = "Player 1 or 2 has it";
  if (!no && !keep_beside(g_file[i])) no = "the file could not be kept beside it first";
  const char *text;
  size_t n;
  uint8_t *s = t_wmem + W_TEXT;
  const int made = !no;  // the text made again, to be written: the string is destroyed after
  if (made && (!text_of(player, s, &text, &n) || sum_of(text, n) != sum)) no = "its text changed while it was written";
  if (!no) {
    snprintf((char *)t_wmem + W_NAME, PROFILE_FILE, "%s", g_file[i]);
    memset(t_wmem + W_FUNCTOR, 0, 16);
    const int64_t before = (int64_t)time(NULL);
    if (RS_G64())
      OV_GUEST(save_file_write, (uint64_t)player, RC_GUEST(t_wmem + W_NAME), 0, 0, RC_GUEST(text), (uint64_t)(n + 1),
               RC_GA(profile_save_done), 0, RC_GUEST(t_wmem + W_FUNCTOR));
    else  // no context, as above; the functor itself, none
      OV_GUEST(save_file_write_short, RC_GUEST(t_wmem + W_NAME), 0, RC_GUEST(text), (uint64_t)(n + 1),
               RC_GA(profile_save_done), 0);
    const char *wrote = (const char *)t_wmem + W_NAME;
    if (st_time(wrote) >= before && st_size(wrote) > 0) {
      g_sum[i] = sum;
      g_write_said[i] = 0;
      rs_mods_logf("player %d profile: \"%s\" written (%s)", player + 1, g_profile[i], when);
      rs_players_saved_written(g_profile[i]);
    } else {
      no = "the write failed";
    }
  }
  if (made) OV_GUEST(efd_str_destroy, RC_GUEST(s));
  if (no) not_written(i, no);
}

void rs_players_profiles_write(const char *when) {
  if (!more() || !can_write()) return;
  pthread_mutex_lock(&g_writing);
  for (int i = 0; i < more(); i++) write_one(i, when);
  pthread_mutex_unlock(&g_writing);
}

static void after_profile_save(rc_ctx *c, void *user) {
  (void)user;
  const uint64_t was = c->r[0];
  rs_players_profiles_write("the game saved its players");
  c->r[0] = was;
}

int rs_players_playing(void) {
  int n = RS_PLAYERS_GAME;
  while (n < RS_PLAYERS_GAME + more() && g_profile_read[n - RS_PLAYERS_GAME]) n++;
  return n;
}

int rs_players_choose(int player, const char *name) {
  int i = player - RS_PLAYERS_GAME;
  if (i >= 0 && i < more()) rs_players_profiles_write("another profile is chosen");  // what it has, before it goes
  if (!name && i >= 0 && i < more()) {  // out: what was read stays in the player's entry, with no one to play it
    g_profile[i] = NULL;
    g_profile_read[i] = 0;
    rs_mods_logf("player %d profile: none", player + 1);
    rs_players_inputs_out();  // their input is the others' to take, and those after them are out too
    return 1;
  }
  if (i < 0 || i >= more() || !name || !*name || !g_entry[i] || !profiles_can_load()) return 0;
  char was[NAME];
  const int had = g_profile_read[i];
  snprintf(was, sizeof was, "%s", had ? g_profile[i] : "");
  g_profile_read[i] = 0;  // first: a save asked for meanwhile finds no profile here, not half of two
  snprintf(g_chosen[i], sizeof g_chosen[i], "%s", name);
  g_profile[i] = g_chosen[i];
  profiles_load();
  if (g_profile_read[i]) return 1;
  if (had) {  // the one the player has stays
    snprintf(g_chosen[i], sizeof g_chosen[i], "%s", was);
    g_profile_read[i] = 1;
  }
  return 0;
}

// Twice a second from the frame hook, until the profiles asked for are read or the looks run out
static void profiles_look(void) {
  if (g_profile_tries <= 0) return;
  if (profiles_load()) g_profile_tries = 0;
  else if (!--g_profile_tries) rs_mods_logf("players: no saved profiles (the list of profiles could not be read)");
  if (!g_profile_tries) rs_players_inputs_out();  // whose profile there was none of
}

static void on_profiles(rc_mid_frame *f, void *user) {
  (void)user;
  void *found = (void *)(uintptr_t)rc_mid_get(f, g_profiles_value);
  // (on Linux the edits are written after this was hooked, and a group that can't be is off again: two profiles then)
  if (!found || !rc_edit_is_on("four_players")) return;
  uint64_t list = RC_GUEST(found);
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    uint64_t o = OV_GUEST(efd_alloc, (uint64_t)RC_OFF(rs_object_size_property_object), 0);
    if (!o) return;
    OV_GUEST(property_object_ctor, o);
    OV_VCALL(o, RC_SLOT(property_object_ref));  // the maker's reference, as the game takes it
    OV_GUEST(json_array_add, list, o);         // the list takes its own
    OV_VCALL(o, RC_SLOT(json_node_release));
    g_entry[i] = o;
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

// The game finds their detectors: by its two lookups, or in the service, where the edits of profiles_start have it look
static int detectors_start(void) {
  if (!RC_HAS_OFF(detector_part_fed)) return 0;
  if (!RS_G64()) return RC_HAS_OFF(detection_service_by_input) && RC_ADDR(detection_service) && rc_edit_is_on("four_players");
  return !rc_hook_add_name("play_detect_input", before_play_detect_input, NULL, NULL) &&
         !rc_hook_add_name("detect_for_input", before_detect_for_input, after_detect_for_input, NULL);
}

// What reading a saved profile needs of the game
static int profiles_can_load(void) {
  return RC_ADDR(profile_storage) && RC_ADDR(json_find_array) && rs_g_has_count() && RC_ADDR(json_array_at) &&
         RC_ADDR(json_get_text) && RC_ADDR(json_object_merge) && RC_ADDR(efd_str_destroy) &&
         RC_HAS_OFF(profile_storage_json_slot) && RC_HAS_OFF(json_node_object_slot) && RC_HAS_OFF(efd_str_size) &&
         RC_HAS_OFF(efd_str_inline);
}

void rs_players_start(void) {
  static const char *const ENV[RS_PLAYERS_MORE] = {[0] = "RS_MODS_PLAYER3_INPUT", [1] = "RS_MODS_PLAYER4_INPUT"};
  rs_players_saved_start();
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    const char *v = getenv(ENV[i]);
    if (!v) v = rs_players_saved_input(i + RS_PLAYERS_GAME);
    g_p[i].mic = v && !strncmp(v, RS_PLAYERS_MIC, strlen(RS_PLAYERS_MIC));
    if (g_p[i].mic) v += strlen(RS_PLAYERS_MIC);
    g_p[i].want = i < more() && v && *v && strlen(v) < NAME ? v : NULL;
    if (g_p[i].want && g_p[i].name) snprintf(g_p[i].name, NAME, "%s", g_p[i].want);
    g_p[i].slot = -1;
    g_p[i].playing = g_p[i].said = 0;
  }
  if (!more()) return;
  g_inputs = 0;
  rs_players_menu_start();
  static int profiles;  // once, as the hooks below
  if (!profiles) {
    profiles = profiles_start() ? 1 : -1;
    if (profiles < 0) rs_mods_logf("players: no profiles for players 3 and 4 (a name, the mid point or the edits are missing)");
  }
  static const char *const SAVED[RS_PLAYERS_MORE] = {[0] = "RS_MODS_PLAYER3_PROFILE", [1] = "RS_MODS_PLAYER4_PROFILE"};
  int saved = 0;
  for (int i = 0; i < RS_PLAYERS_MORE; i++) {
    const char *v = getenv(SAVED[i]);
    if (!v) v = rs_players_saved_profile(i + RS_PLAYERS_GAME);
    g_profile[i] = i < more() && profiles > 0 && v && *v && strlen(v) < NAME ? v : NULL;
    g_profile_read[i] = 0;
    saved += g_profile[i] != NULL;
  }
  if (saved && !profiles_can_load()) {
    rs_mods_logf("players: no saved profiles (a name is missing)");
    saved = 0;
  }
  static int hooked;  // the hooks are added once: a second start reads the settings again
  if (!hooked)
    hooked = !RC_ADDR(detector_init) || !RC_HAS_OFF(detector_size) || !RC_HAS_OFF(input_start_slot) ||
             !RC_HAS_OFF(input_stop_slot) ||
             !detectors_start() ||
             rc_hook_add_name("input_bind", NULL, after_input_bind, NULL) ||
             rc_hook_add_name("ak_post_event_name", before_post_event, NULL, NULL) ||
             rc_hook_add_name("game_frame", before_frame, NULL, NULL) ? -1 : 1;
  if (hooked < 0) {
    rs_mods_logf("players: no inputs for players 3 and 4 (a name or hook point is missing)");
    for (int i = 0; i < RS_PLAYERS_MORE; i++) g_p[i].want = NULL;
    return;
  }
  g_inputs = 1;
  static int writes;  // once, as the hooks above
  if (!writes++ && (!can_write() || rc_hook_add_name(RS_G64() ? "profile_save_now" : "profile_save_now_one", NULL, after_profile_save, NULL)))
    rs_mods_logf("players: the profiles of players 3 and 4 are not written (a name or hook point is missing)");
  static int song;  // once, as the hooks
  if (!song++) rs_players_song_start();
  g_profile_tries = saved ? PROFILE_TRIES : 0;
  for (int i = 0; i < more(); i++)
    if (g_p[i].want)
      rs_mods_logf("player %d input: \"%s\"%s", i + RS_PLAYERS_GAME + 1, g_p[i].want, g_p[i].mic ? " as a microphone" : "");
    else rs_mods_logf("player %d input: none (%s names it)", i + RS_PLAYERS_GAME + 1, ENV[i]);
}
