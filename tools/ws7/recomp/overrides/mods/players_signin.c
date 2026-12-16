// A third and a fourth player (RS_MODS_PLAYERS, mods_shared.h): Player 2's profile chosen on the Multiplayer options
// (players_menu.c's row PROFILE there), by the game's own sign-in. Written as a mod is (rc_mod.h), one source for
// every edition; called with the switch taken alone, which is the Mac game's so far.
//
// What the game has. One object signs players in (autosave_signin_query's), and its profile service has the saved
// profiles in a list, each with its id, its name and the player who has it. A player who signs in is given a pad, and
// then a machine of states asks for the profile on a screen, unless the player is signed in as one already; loads
// it, with a dialog that says so; and tells the menus with the event OnSignInFlowComplete, which the Multiplayer
// options' page takes up in its next frame (the mid point mp_options_signed). The screen that asks does one thing with the answer: it has the object sign the
// player in as that id.
//
// Here that answer is given first, so that no screen is asked: the player is signed out, as the main menu signs out
// Player 2; signed in as the profile's id, by the call of that screen, with the id from the service's own list (the
// call takes no id that isn't there); and the machine is started, as the main menu starts it. The loading, the
// saving and everything after are the game's, and nothing is written here.
#include <stdio.h>
#include <string.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "players.h"

#define SECOND 1      // the player it is for, and the pad the main menu gives them
#define UID 16        // a profile's id, the first thing of its entry
#define REFUSED 300   // frames of the page after which a machine that takes no start is told of in the log
#define SETTLED 2     // and frames after the event that it is done: what else hears of it has

static enum { IDLE, STARTING, WAITING } g_state;
static int g_able, g_frames, g_ended, g_done;  // (ended: the page has heard so)
static uint8_t *g_uid;
static char g_name[RS_PLAYERS_NAME];

static uint64_t at(uint64_t object, size_t offset) {
  uint64_t g = 0;
  if (object) memcpy(&g, (const uint8_t *)RC_HOST(object + offset), (size_t)rc_guest_ptr_size);
  return g;
}

// The id of the saved profile of that name, in the service's list, into g_uid: 1 when it is there
static int find_uid(uint64_t service, const char *name) {
  uint64_t list = at(at(service, RC_OFF(signin_profiles)), RC_OFF(profiles_list));
  const uint64_t from = at(list, 0), to = at(list, (size_t)rc_guest_ptr_size);
  const size_t size = RC_OFF(profiles_entry_size), n = strlen(name);
  for (uint64_t e = from; e && e + size <= to; e += size) {
    const uint64_t s = e + RC_OFF(profiles_entry_name), end = at(s, RC_OFF(efd_str_size));
    // (a string short enough is in its own place, which its room then ends)
    const uint64_t text = at(s, RC_OFF(efd_str_inline)) == s + RC_OFF(efd_str_size) ? s : at(s, 0);
    if (end - text != n || memcmp(RC_HOST(text), name, n)) continue;
    memcpy(g_uid, RC_HOST(e), UID);
    return 1;
  }
  return 0;
}

static int pad(uint64_t service) { return (int32_t)OV_VCALL(service, RC_SLOT(signin_player), SECOND); }

const char *rs_players_signing_in(void) { return g_state == IDLE ? NULL : g_name; }

int rs_players_sign_in(const char *name) {
  uint64_t service = g_able ? OV_GUESTV(autosave_signin_query, NULL, 0) : 0;
  if (!service || g_state != IDLE || !(g_uid || (g_uid = rc_guest_alloc(UID))) || !find_uid(service, name)) return 0;
  snprintf(g_name, sizeof g_name, "%s", name);
  if (pad(service) != -1) OV_VCALL(service, RC_SLOT(signin_out), SECOND, 0);
  OV_VCALL(service, RC_SLOT(signin_as), SECOND, RC_GUEST(g_uid));
  g_state = STARTING;
  g_frames = g_ended = g_done = 0;
  rs_mods_logf("player 2 profile: %s, signing in", name);
  return 1;
}

int rs_players_sign_in_frame(void) {
  uint64_t service = g_state != IDLE ? OV_GUESTV(autosave_signin_query, NULL, 0) : 0;
  if (!service) return 0;
  g_frames++;
  if (g_state == STARTING) {
    // signed in first: the machine, started, finds it so and asks nobody. (The list can have been read anew.)
    if (!(uint8_t)OV_VCALL(service, RC_SLOT(signin_is), SECOND)) {
      if (find_uid(service, g_name)) OV_VCALL(service, RC_SLOT(signin_as), SECOND, RC_GUEST(g_uid));
      if (!(uint8_t)OV_VCALL(service, RC_SLOT(signin_is), SECOND)) {
        if (g_frames == REFUSED) rs_mods_logf("player 2 profile: %s isn't taken", g_name);
        return 0;
      }
    }
    if (!(uint8_t)OV_VCALL(service, RC_SLOT(signin_start), SECOND, SECOND)) {  // (busy with a profile still)
      if (g_frames == REFUSED) rs_mods_logf("player 2 profile: the game takes no sign-in");
      return 0;
    }
    g_state = WAITING;
    return 0;
  }
  if (pad(service) == -1) {  // the machine gives the pad back when it fails, after its own dialog
    rs_mods_logf("player 2 profile: %s could not be signed in", g_name);
    g_state = IDLE;
    return -1;
  }
  if (!g_ended || ++g_done < SETTLED) return 0;
  rs_mods_logf("player 2 profile: %s", g_name);
  g_state = IDLE;
  return 1;
}

void rs_players_sign_in_forget(void) { g_state = IDLE; }

// The page has heard that a sign-in ended, and clears its mark of it in the same frame
static void on_ended(rc_mid_frame *f, void *user) {
  (void)f, (void)user;
  g_ended = 1;
}

int rs_players_sign_in_start(void) {
  g_able = RC_ADDR(autosave_signin_query) && RC_HAS_OFF(signin_player_slot) && RC_HAS_OFF(signin_as_slot) &&
           RC_HAS_OFF(signin_out_slot) && RC_HAS_OFF(signin_start_slot) && RC_HAS_OFF(signin_is_slot) &&
           RC_HAS_OFF(signin_profiles) && RC_HAS_OFF(profiles_list) && RC_HAS_OFF(profiles_entry_size) &&
           RC_HAS_OFF(profiles_entry_name) && RC_HAS_OFF(efd_str_size) && RC_HAS_OFF(efd_str_inline);
  if (g_able) {
    const int mid = rc_mid_add_name("mp_options_signed", on_ended, NULL);
    g_able = mid >= 0 && !rc_mid_is_none(mid);
  }
  return g_able;
}
