// What a player plays on, as whom, and which arrangement, for the mods (runtime/rc_input.h, rc_profile.h,
// rc_arrangement.h). One source for both editions, built as a mod is. For players 3 and 4 it asks the app's own code of
// them (players.h, players_song.h), which answers for nobody with that feature off or a mod in its place.
//
// The inputs. Player 1's and 2's guitar is moved as the row INPUT of the multiplayer options moves it (players_menu.c): the
// slot of the input is bound to the player, the profile gets the device's name and the mode, and the game is told, which
// stops and starts the player's sound.
//
// The options. The game's getters and setters of a player's "Options"; a setter tells whoever listens. They take a player
// without an entry for one with, so the entry is asked for first.
//
// The arrangements. A song's page (Learn a Song's, for one player or two) has a list of records, and the place of Player 1's
// in it; Player 2's place is in the session. As it is built the page asks which arrangement is whose
// (song_page_arrangements) and then has Player 1's in the session too, by its place and its full name. PLAY takes the
// record at each place. So a choice is the places, and what the session has of Player 1's: written after that question,
// or at the page's next frame (las_alt_page) when it is open already.
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "rc_arrangement.h"
#include "rc_input.h"
#include "rc_mod.h"
#include "rc_profile.h"
#include "rc_who.h"

#include "highway.h"
#include "mods_shared.h"
#include "players.h"
#include "players_game.h"
#include "players_song.h"

#define NAME RS_PLAYERS_NAME
#define ID 36
#define SLOTS 10
_Static_assert(RC_PROFILE_NAME == RS_PLAYERS_NAME && sizeof(((rc_input *)0)->name) == NAME, "one length for the names");

#define U64(p) ((uint64_t)(uintptr_t)(p))
#define TEXT 512
// Room in the game's memory for what its calls read and write here, on the game's thread alone
enum { OUT = 0, KEY = 16, VALUE = 32, STRING = 48, NAME_AT = STRING + RS_MODS_TEXT, WORDS = NAME_AT + 64, SIZE = WORDS + TEXT };
static uint8_t *g_mem;
static int mem(void) { return g_mem || (g_mem = rc_guest_alloc(SIZE)); }

static uint64_t name_of(const char *name) {
  snprintf((char *)g_mem + NAME_AT, WORDS - NAME_AT, "%s", name);
  return U64(g_mem + NAME_AT);
}
// A string of the game's with that text, good until the next
static uint64_t string(const char *text) {
  snprintf((char *)g_mem + WORDS, TEXT, "%s", text);
  rs_g_string_over(g_mem + STRING, (const char *)g_mem + WORDS, TEXT);
  return U64(g_mem + STRING);
}
static int is_player(int player) { return player >= 0 && player < RS_PLAYERS_GAME + rs_players_more(); }
static int in_a_song(void) {
  for (int p = 0; p < RC_PLAYERS; p++) if (rs_player_game(p)) return 1;
  return 0;
}
static uint64_t context(void) { return RC_ADDR(tone_context) ? rs_g_ptr((const void *)(uintptr_t)RC_GA(tone_context)) : 0; }

// --- the inputs ------------------------------------------------------------------------------------------------------
static int has_inputs(void) {
  return RC_ADDR(input_manager) && RC_ADDR(input_binding) && RC_HAS_OFF(input_first) && RC_HAS_OFF(input_size) &&
         RC_HAS_OFF(input_name_slot) && RC_HAS_OFF(input_cable_slot) && RC_HAS_OFF(input_slot);
}
static int player_bound(int slot) {
  if (slot < 0 || slot >= SLOTS) return -1;
  const int32_t id = ((const int32_t *)(uintptr_t)RC_GA(input_binding))[slot];
  for (int p = 0; p < RC_PLAYERS; p++)
    if (is_player(p) && id == (p < RS_PLAYERS_GAME ? 2 * p : rs_players_input(p))) return p;
  return -1;
}

// As players.c lists them, by the same names, which are what its functions take
static int list(rc_input *out) {
  if (!has_inputs() || !rs_highway_on_thread()) return -1;
  const uint64_t manager = OV_GUESTV(input_manager, NULL, 0);
  char device[SLOTS][NAME];
  int n = 0;
  for (int k = 0; manager && k < SLOTS; k++) {
    const uint64_t dev = rs_g_ptr(RC_HOST(manager + (uint64_t)(RC_OFF(input_first) + k * RC_OFF(input_size))));
    const char *name = dev ? RC_HOST(OV_VCALL(dev, RC_SLOT(input_name))) : NULL;
    if (!name || !*name || strlen(name) >= NAME - 4) continue;
    snprintf(device[n], NAME, "%s", name);
    const int cable = (uint8_t)OV_VCALL(dev, RC_SLOT(input_cable)) != 0;
    out[n] = (rc_input){.size = sizeof *out, .cable = cable, .microphone = !cable,
                        .player = player_bound((int)RC_LD(uint32_t, (const uint8_t *)RC_HOST(dev) + RC_OFF(input_slot)))};
    n++;
  }
  for (int k = 0; k < n; k++) {
    int same = 0, place = 0;
    for (int j = 0; j < n; j++)
      if (!strcmp(device[j], device[k])) same++, place += j <= k;
    if (same > 1) snprintf(out[k].name, NAME, "%.*s %d", NAME - 5, device[k], place);
    else snprintf(out[k].name, NAME, "%s", device[k]);
  }
  return n;
}
static int give_input(rc_input *out, const rc_input *in) {
  if (!out || out->size < 2 * sizeof(uint32_t)) return -1;
  const uint32_t size = out->size < sizeof *in ? out->size : sizeof *in;
  memcpy(out, in, size);
  out->size = size;
  return 0;
}
int rc_inputs(void) {
  rc_input l[SLOTS];
  return list(l);
}
int rc_input_get(int at, rc_input *out) {
  rc_input l[SLOTS];
  return at < 0 || at >= list(l) ? -1 : give_input(out, &l[at]);
}
int rc_input_of(int player, rc_input *out) {
  rc_input l[SLOTS];
  const int n = player >= 0 ? list(l) : -1;
  for (int k = 0; k < n; k++)
    if (l[k].player == player) return give_input(out, &l[k]);
  return -1;
}

static const void *key_word(uint64_t word) { return rc_mod_ptr((const void *)(uintptr_t)word); }
static int can_choose(void) {
  return RC_ADDR(input_key_mode) && RC_ADDR(input_key_direct) && RC_ADDR(input_key_mic) && key_word(RC_GA(input_key_mode)) &&
         key_word(RC_GA(input_key_direct)) && key_word(RC_GA(input_key_mic)) && RC_ADDR(profile_set_u8) && RC_ADDR(profile_set_string) &&
         (RS_G64() ? RC_ADDR(input_mode_changed) && RC_ADDR(input_apply_holder) && RC_ADDR(input_mode_apply)
                   : RC_ADDR(tuning_save) && RC_ADDR(input_mode_stop) && RC_ADDR(input_mode_start));
}
// What the game does when it has written a player's mode (players_menu.c's mode_changed)
static void mode_changed(int player) {
  const uint64_t input = 2 * (uint64_t)player;
  if (RS_G64()) {
    OV_GUEST(input_mode_changed, (uint64_t)player);
    OV_GUEST(input_mode_apply, OV_GUESTV(input_apply_holder, NULL, 0), input);
  } else {
    OV_GUEST(tuning_save, (uint64_t)player, 0);
    OV_GUEST(input_mode_stop, input);
    OV_GUEST(input_mode_start, input);
  }
}

static const char *const HOW[] = {"Real Tone Cable", "Microphone", "Disconnected", "Direct Connect"};
int rc_input_choose(int player, const char *name, int how) {
  const char *who = RC_CALLER(), *why = NULL;
  rc_input l[SLOTS];
  const rc_input *in = NULL;
  const int n = list(l);
  if (n < 0 || !can_choose() || !mem()) why = rs_highway_on_thread() ? "not on this game" : "not on the game's thread";
  else if (!is_player(player)) why = "no such player";
  else if (how < RC_INPUT_CABLE || how > RC_INPUT_DIRECT) why = "no such way to play";
  else if (in_a_song()) why = "a song is on";
  else if (how != RC_INPUT_NONE) {
    for (int k = 0; k < n && !in; k++)
      if (name ? !strcmp(l[k].name, name)
               : how == RC_INPUT_CABLE && l[k].cable && l[k].player == player) in = &l[k];
    for (int k = 0; k < n && !in && !name && how == RC_INPUT_CABLE; k++)
      if (l[k].cable && l[k].player < 0) in = &l[k];
    if (!in) why = name ? "there is no such input" : "no input is free for it";
    else if (in->player >= 0 && in->player != player) why = "another player has it";
    else if ((how == RC_INPUT_CABLE) != in->cable) why = in->cable ? "it is a Real Tone Cable" : "it isn't a Real Tone Cable";
  } else if (name) why = "Disconnected has no input";
  if (!why) {
    if (player >= RS_PLAYERS_GAME) {
      if (rs_players_set_input(player, in ? in->name : NULL, how == RC_INPUT_MICROPHONE)) rs_players_saved_chose_input(player);
      else why = "the input could not be taken";
    } else if (!rs_players_game_input(player, in ? in->name : NULL)) {
      why = "the input could not be taken";
    } else {
      char device[NAME];
      if (how == RC_INPUT_MICROPHONE || how == RC_INPUT_DIRECT)
        OV_GUEST(profile_set_string, (uint64_t)player,
                 U64(key_word(how == RC_INPUT_MICROPHONE ? RC_GA(input_key_mic) : RC_GA(input_key_direct))),
                 string(rs_players_input_device(in->name, device)));
      OV_GUEST(profile_set_u8, (uint64_t)player, U64(key_word(RC_GA(input_key_mode))), (uint64_t)how);
      mode_changed(player);
    }
  }
  if (why) {
    fprintf(stderr, "[rc] input: %s can't give player %d %s%s%s: %s\n", who, player + 1, name ? "\"" : "", name ? name : "an input",
            name ? "\"" : "", why);
    return -1;
  }
  fprintf(stderr, "[rc] input: %s gave player %d %s%s%s\n", who, player + 1, HOW[how], in ? ": " : "", in ? in->name : "");
  return 0;
}

// --- the profiles ----------------------------------------------------------------------------------------------------
int rc_profiles(char (*names)[RC_PROFILE_NAME], int max) {
  return names && max > 0 && rs_highway_on_thread() ? rs_players_saved(names, max) : -1;
}

int rc_profile_of(int player, char *name, size_t room) {
  char text[NAME] = "";
  if (!rs_highway_on_thread() || !is_player(player) || !mem()) return -1;
  if (player >= RS_PLAYERS_GAME) {
    const char *has = rs_players_profile(player);
    snprintf(text, sizeof text, "%s", has ? has : "");
  } else {
    if (!rs_g_has_signin() || !RC_HAS_OFF(signin_player_slot) || !RC_HAS_OFF(signin_name_slot)) return -1;
    const uint64_t service = rs_g_signin();
    if (!service || (int32_t)OV_VCALL(service, RC_SLOT(signin_player), (uint64_t)player) == -1) return -1;
    rs_mods_text_begin(g_mem + STRING);
    rs_g_vcall_out(g_mem + STRING, service, (int)RC_SLOT(signin_name), (uint64_t)player);
    rs_mods_text_end(g_mem + STRING, text, sizeof text);
  }
  if (name && room) snprintf(name, room, "%s", text);
  return *text ? 0 : -1;
}

// Whether the game's getters can be asked of the player: they have a profile, and its entry has its options
static int has_options(int player) {
  if (rc_profile_of(player, NULL, 0) || !RC_ADDR(profile_of_player) || !RC_ADDR(json_find) || !RC_HAS_OFF(json_node_release_slot) ||
      !context())
    return 0;
  memset(g_mem + OUT, 0, 8);
  OV_GUEST(profile_of_player, U64(g_mem + OUT), context(), (uint64_t)player);
  const uint64_t entry = rs_g_ptr(g_mem + OUT);
  if (!entry) return 0;
  const int has = OV_GUEST(json_find, entry, name_of("Options")) != 0;
  OV_VCALL(entry, RC_SLOT(json_node_release));
  return has;
}
static int is_key(const char *key) { return key && *key && strlen(key) < WORDS - NAME_AT; }

int rc_profile_number(int player, const char *key, double *out) {
  if (!is_key(key) || !out || !RC_ADDR(profile_get_float) || !has_options(player)) return -1;
  float *v = (float *)(void *)(g_mem + VALUE);
  *v = 0;
  if (!(uint8_t)OV_GUEST(profile_get_float, (uint64_t)player, name_of(key), U64(v))) return -1;
  *out = *v;
  return 0;
}
int rc_profile_bool(int player, const char *key, int *out) {
  if (!is_key(key) || !out || !RC_ADDR(profile_get_bool) || !has_options(player)) return -1;
  g_mem[VALUE] = 0;
  if (!(uint8_t)OV_GUEST(profile_get_bool, (uint64_t)player, name_of(key), U64(g_mem + VALUE))) return -1;
  *out = g_mem[VALUE] != 0;
  return 0;
}
int rc_profile_text(int player, const char *key, char *out, size_t room) {
  if (!is_key(key) || !out || !room || !RC_ADDR(input_profile_string) || !has_options(player)) return -1;
  rs_mods_text_begin(g_mem + STRING);
  const int has = (uint8_t)OV_GUEST(input_profile_string, (uint64_t)player, name_of(key), U64(g_mem + STRING));
  char text[TEXT];
  rs_mods_text_end(g_mem + STRING, text, sizeof text);
  if (!has) return -1;
  snprintf(out, room, "%s", text);
  return 0;
}

static int is_input_key(const char *key) {
  const char *const k[] = {RC_ADDR(input_key_mode) ? key_word(RC_GA(input_key_mode)) : NULL,
                           RC_ADDR(input_key_direct) ? key_word(RC_GA(input_key_direct)) : NULL,
                           RC_ADDR(input_key_mic) ? key_word(RC_GA(input_key_mic)) : NULL};
  for (int i = 0; i < 3; i++) if (k[i] && !strcmp(k[i], key)) return 1;
  return 0;
}
static int refuse(const char *who, int player, const char *key, const char *why) {
  fprintf(stderr, "[rc] profile: %s can't set %s of player %d: %s\n", who, key ? key : "nothing", player + 1, why);
  return -1;
}
static const char NOT_THERE[] = "the profile has no such option, or it can't be asked now";

int rc_profile_set_number(int player, const char *key, double value) {
  double was;
  if (!isfinite(value) || !isfinite((float)value)) return refuse(RC_CALLER(), player, key, "not a number");
  if (!RC_ADDR(profile_set_float) || rc_profile_number(player, key, &was)) return refuse(RC_CALLER(), player, key, NOT_THERE);
  if (is_input_key(key)) return refuse(RC_CALLER(), player, key, "rc_input_choose does that");
  const float f = (float)value;
  uint32_t bits;
  memcpy(&bits, &f, sizeof bits);
  rc_call_name_f("profile_set_float", (uint64_t[]){(uint64_t)player, name_of(key), bits}, 3, 1u << 2);
  return 0;
}
int rc_profile_set_bool(int player, const char *key, int value) {
  int was;
  if (!RC_ADDR(profile_set_bool) || rc_profile_bool(player, key, &was)) return refuse(RC_CALLER(), player, key, NOT_THERE);
  OV_GUEST(profile_set_bool, (uint64_t)player, name_of(key), (uint64_t)(value != 0));
  return 0;
}
int rc_profile_set_text(int player, const char *key, const char *value) {
  char was[4];
  if (!value || strlen(value) >= TEXT) return refuse(RC_CALLER(), player, key, "no text, or too long a one");
  if (!RC_ADDR(profile_set_string) || rc_profile_text(player, key, was, sizeof was)) return refuse(RC_CALLER(), player, key, NOT_THERE);
  if (is_input_key(key)) return refuse(RC_CALLER(), player, key, "rc_input_choose does that");
  const uint64_t text = string(value);
  OV_GUEST(profile_set_string, (uint64_t)player, name_of(key), text);
  return 0;
}

// --- the arrangements ------------------------------------------------------------------------------------------------
#define MOST 64
#define PAGES 16
static struct { rc_arrangement_fn fn; void *user; } g_on_page[PAGES];
static int g_non_page;
static rc_arrangement g_list[MOST];
static char g_full[MOST][NAME];  // Attributes.FullName, by which the session has Player 1's
static int g_n;
static int g_page_value = -1;    // the mid point's
static uint32_t g_seen;          // the frame the page was last seen open in
static int g_opening;            // the mods are being told of a page
static int g_first = -1;         // Player 1's place, as the page has it
static int g_want[RC_PLAYERS] = {-1, -1, -1, -1};  // chosen, and not yet the page's

static int page_open(void) { return g_opening || (g_seen && rs_highway_frame() - g_seen <= 2); }

// The session's document, 0 before there is one
static uint64_t session(void) {
  const uint64_t c = context(), s = c ? rs_g_at(c, RC_OFF(context_session)) : 0;
  return s ? rs_g_at(s, RC_OFF(session_document)) : 0;
}
static void key_begin(const char *name) {
  memset(g_mem, 0, VALUE);
  rs_g_key(g_mem + KEY, (const char *)(uintptr_t)name_of(name));
}
static void key_end(void) {
  const uint64_t set = rs_g_ptr(g_mem + OUT);
  if (set) OV_VCALL(set, RC_SLOT(json_node_release));
  rs_g_key_free(g_mem + KEY);
}
static void set_number(uint64_t object, const char *name, double v) {
  key_begin(name);
  rs_g_set_number(g_mem + OUT, object, g_mem + KEY, v);
  key_end();
}
static void set_text(uint64_t object, const char *name, const char *text) {
  key_begin(name);
  snprintf((char *)g_mem + WORDS, TEXT, "%s", text);
  OV_GUEST(json_set_text, U64(g_mem + OUT), object, U64(g_mem + KEY), U64(g_mem + WORDS));
  key_end();
}

// A string of the game's: its text in place when its room's end is its own (efd_str_inline), else where it points
static void game_text(uint64_t s, char *out, size_t room) {
  const uint8_t *h = RC_HOST(s);
  const uint64_t text = rs_g_ptr(h + RC_OFF(efd_str_inline)) == s + (uint64_t)RC_OFF(efd_str_size) ? s : rs_g_ptr(h);
  const uint64_t end = rs_g_ptr(h + RC_OFF(efd_str_size));
  *out = 0;
  if (!text || end < text || end - text >= room) return;
  memcpy(out, RC_HOST(text), (size_t)(end - text));
  out[end - text] = 0;
}
static int kind_of(const char *path) {
  static const char *const KIND[] = {"", "Lead", "Rhythm", "Bass", "Combo"};
  for (int k = 1; k < (int)(sizeof KIND / sizeof *KIND); k++) if (!strcasecmp(path, KIND[k])) return k;
  return RC_ARRANGEMENT_OTHER;
}

// The page's records, when they are others than those known
static void read_page(const uint8_t *page) {
  const uint8_t *records = page + RC_OFF(las_page_records);
  const uint64_t first = rs_g_ptr(records), end = rs_g_ptr(records + rc_guest_ptr_size), size = (uint64_t)RC_OFF(arr_record_size);
  int n = first && end > first ? (int)((end - first) / size) : 0;
  if (n > MOST) n = MOST;
  char id[ID];
  int same = n == g_n;
  for (int k = 0; same && k < n; k++) {
    game_text(first + (uint64_t)k * size + (uint64_t)RC_OFF(arrangement_entry_id), id, sizeof id);
    same = !strcmp(id, g_list[k].id);
  }
  if (same) return;
  memset(g_list, 0, sizeof g_list);
  memset(g_want, -1, sizeof g_want);
  g_n = n;
  char name[MOST][sizeof g_list->name];
  for (int k = 0; k < n; k++) {
    const uint64_t r = first + (uint64_t)k * size;
    rc_arrangement *a = &g_list[k];
    a->size = sizeof *a;
    game_text(r + (uint64_t)RC_OFF(arrangement_entry_id), a->id, sizeof a->id);
    game_text(r + (uint64_t)RC_OFF(arrangement_entry_path_name), a->path, sizeof a->path);
    game_text(r + (uint64_t)RC_OFF(arrangement_entry_full_name), g_full[k], sizeof g_full[k]);
    a->kind = kind_of(a->path);
    rs_mods_text_begin(g_mem + STRING);
    OV_GUEST(loc_text, U64(g_mem + STRING), r + (uint64_t)RC_OFF(arrangement_entry_name));
    rs_mods_text_end(g_mem + STRING, name[k], sizeof name[k]);
  }
  for (int k = 0; k < n; k++) {
    int alike = 0, place = 0;
    for (int j = 0; j < n; j++)
      if (!strcmp(name[j], name[k])) alike++, place += j <= k;
    if (alike > 1) snprintf(g_list[k].name, sizeof g_list[k].name, "%.*s %d", (int)sizeof g_list[k].name - 4, name[k], place);
    else memcpy(g_list[k].name, name[k], sizeof name[k]);
  }
}

// What was chosen becomes the page's and the session's: 1 when Player 1's did
static int apply(uint8_t *page) {
  const uint64_t s = session();
  int first = 0;
  for (int p = 0; p < RC_PLAYERS; p++) {
    const int at = g_want[p];
    if (at < 0 || at >= g_n || (p < RS_PLAYERS_GAME && !s)) continue;
    g_want[p] = -1;
    if (p >= RS_PLAYERS_GAME) {
      if (!rs_players_pick(p, at)) fprintf(stderr, "[rc] arrangement: player %d stays on the one they had\n", p + 1);
    } else if (p) {
      set_number(s, "LAS_ArrangementIdxP2", at);
    } else {
      RC_ST(uint32_t, page + RC_OFF(las_page_selected), (uint32_t)at);
      set_number(s, "LAS_ArrangementIdx", at);
      set_text(s, "LAS_ArrangementFullName", g_full[at]);
      g_first = at, first = 1;
    }
  }
  return first;
}
static int place_on(const uint8_t *page) {
  const uint32_t at = RC_LD(uint32_t, page + RC_OFF(las_page_selected));
  return at < (uint32_t)g_n ? (int)at : -1;
}

// (page) -> bool: the game asks which arrangement is whose. After it the places are there and nothing of them is drawn
static _Thread_local uint8_t *t_page;
static int before_ask(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  t_page = OV_PTR(a, uint8_t);
  return 0;
}
static void after_ask(rc_ctx *c, void *user) {
  (void)user;
  if (!t_page || !mem()) return;
  const uint64_t was = c->r[0];
  uint8_t *page = t_page;
  read_page(page);
  memset(g_want, -1, sizeof g_want);
  g_first = place_on(page);
  if (g_first < 0 && g_n) g_first = 0;  // (what the page makes of none)
  g_opening = 1;
  for (int k = 0; g_n && k < g_non_page; k++) g_on_page[k].fn(g_on_page[k].user);
  const int chosen = apply(page);
  g_opening = 0;
  g_seen = rs_highway_frame();
  c->r[0] = chosen ? 1 : was;  // 0 is for the game to take the first
}

// The page is open, at each of its frames
static void on_frame(rc_mid_frame *f, void *user) {
  (void)user;
  uint8_t *page = (uint8_t *)(uintptr_t)rc_mid_get(f, g_page_value);
  if (!page || !mem()) return;
  if (!page_open()) memset(g_want, -1, sizeof g_want);  // chosen for a page that went before it could be told
  read_page(page);
  apply(page);
  g_first = place_on(page);
  g_seen = rs_highway_frame();
}

int rc_arrangement_follow(void) {
  static int state;
  if (state) return state > 0 ? 0 : -1;
  state = -1;
  static const char MISSING[] = "[rc] arrangement: not on this game (a name or a hook point is missing)\n";
  if (!RC_ADDR(tone_context) || !RC_ADDR(json_set_number) || !RC_ADDR(json_set_text) || !RC_ADDR(loc_text) || !rs_g_has_keys() ||
      !rs_g_has_number() || !RC_HAS_OFF(json_node_release_slot) || !RC_HAS_OFF(context_session) || !RC_HAS_OFF(session_document) ||
      !RC_HAS_OFF(las_page_records) || !RC_HAS_OFF(las_page_selected) || !RC_HAS_OFF(arr_record_size) ||
      !RC_HAS_OFF(arrangement_entry_id) || !RC_HAS_OFF(arrangement_entry_name) || !RC_HAS_OFF(arrangement_entry_path_name) ||
      !RC_HAS_OFF(arrangement_entry_full_name) || !RC_HAS_OFF(efd_str_inline) || !RC_HAS_OFF(efd_str_size) || rs_highway_follow())
    return fputs(MISSING, stderr), -1;
  const int point = rc_mid_add_name("las_alt_page", on_frame, NULL);
  if (point < 0 || rc_mid_is_none(point) || (g_page_value = rc_mid_value(point, "page")) < 0 ||
      rc_hook_add_name("song_page_arrangements", before_ask, after_ask, NULL))
    return fputs(MISSING, stderr), -1;
  state = 1;
  return 0;
}
int rc_arrangement_on_page(rc_arrangement_fn fn, void *user) {
  if (!fn || g_non_page == PAGES) {
    fprintf(stderr, "[rc] arrangement: %s can't be told of a song's page (%s)\n", RC_CALLER(), fn ? "too many are" : "no function");
    return -1;
  }
  if (rc_arrangement_follow()) return -1;
  g_on_page[g_non_page].fn = fn, g_on_page[g_non_page++].user = user;
  return 0;
}

int rc_arrangements(void) { return rs_highway_on_thread() ? g_n : 0; }
int rc_arrangement_get(int at, rc_arrangement *out) {
  if (at < 0 || at >= rc_arrangements() || !out || out->size < 2 * sizeof(uint32_t)) return -1;
  const uint32_t size = out->size < sizeof *out ? out->size : sizeof *out;
  memcpy(out, &g_list[at], size);
  out->size = size;
  return 0;
}
static int place_of(const char *id) {
  for (int k = 0; id && *id && k < g_n; k++) if (!strcasecmp(g_list[k].id, id)) return k;
  return -1;
}
// The one a player of the game's plays, as the session has it from PLAY on
static int played(int player, char id[33]) {
  const uint64_t c = context();
  if (!c || !RC_ADDR(session_song_id) || !RC_HAS_OFF(context_session_holder) || !RC_HAS_OFF(session_holder_session)) return 0;
  const uint64_t holder = rs_g_at(c, RC_OFF(context_session_holder));
  const uint64_t s = holder ? rs_g_at(holder, RC_OFF(session_holder_session)) : 0;
  uint64_t bytes[2];
  memset(g_mem + VALUE, 0, sizeof bytes);
  if (!s || !(uint8_t)OV_GUEST(session_song_id, s, (uint64_t)player, U64(g_mem + VALUE))) return 0;
  memcpy(bytes, g_mem + VALUE, sizeof bytes);
  rs_players_id_text(bytes, id);
  return 1;
}
int rc_arrangement_of(int player) {
  char id[33];
  double at;
  if (!rs_highway_on_thread() || !is_player(player) || !g_n || !mem()) return -1;
  if (page_open()) {
    if (g_want[player] >= 0) return g_want[player];
    if (player >= RS_PLAYERS_GAME) return rs_players_on_page(player);
    if (!player) return g_first;
    const uint64_t s = session();
    if (!s || !rs_g_number(g_mem + VALUE, s, (const char *)(uintptr_t)name_of("LAS_ArrangementIdxP2"))) return -1;
    memcpy(&at, g_mem + VALUE, sizeof at);
    return at >= 0 && at < g_n ? (int)at : -1;
  }
  if (player < RS_PLAYERS_GAME) return played(player, id) ? place_of(id) : -1;
  return played(1, id) ? place_of(rs_players_arrangement(player, id)) : -1;
}

int rc_arrangement_choose(int player, const char *id) {
  const char *who = RC_CALLER(), *why = NULL;
  const int at = place_of(id);
  if (!rs_highway_on_thread()) why = "not on the game's thread";
  else if (!is_player(player)) why = "no such player";
  else if (!page_open()) why = "no song's page is open";
  else if (at < 0) why = "it isn't the song's";
  else if (RC_ADDR(player_instrument)) {
    const uint32_t kind = (uint32_t)OV_GUEST(player_instrument, (uint64_t)player);
    if (kind == 1 && g_list[at].kind == RC_ARRANGEMENT_BASS) why = "the player is on a guitar";
    if (kind == 2 && g_list[at].kind != RC_ARRANGEMENT_BASS && g_list[at].kind != RC_ARRANGEMENT_OTHER) why = "the player is on a bass";
  }
  if (why) {
    fprintf(stderr, "[rc] arrangement: %s can't choose %s for player %d: %s\n", who, at >= 0 ? g_list[at].name : id ? id : "none",
            player + 1, why);
    return -1;
  }
  g_want[player] = at;
  fprintf(stderr, "[rc] arrangement: %s chose %s for player %d\n", who, g_list[at].name, player + 1);
  return 0;
}

// --- the variants ----------------------------------------------------------------------------------------------------
#define OFFERS 256
#define CHOSEN 256
#define FIRST (-100)  // before the edits of charts that are for every arrangement
static struct { char id[ID], *name; rc_chart_fn fn; void *user; } g_offers[OFFERS];  // an empty id: every arrangement
static struct { char id[ID]; const char *name; } g_chosen[CHOSEN];  // the name is an offer's, there for good
static int g_noffers, g_nchosen;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

// Under the lock. An offer for the arrangement alone goes before one of the name for every one
static int offer_of(const char *id, const char *name) {
  int all = -1;
  for (int k = 0; k < g_noffers; k++) {
    if (strcmp(g_offers[k].name, name)) continue;
    if (*g_offers[k].id && !strcasecmp(g_offers[k].id, id)) return k;
    if (!*g_offers[k].id) all = k;
  }
  return all;
}
static int chosen_at(const char *id) {
  for (int k = 0; k < g_nchosen; k++) if (!strcasecmp(g_chosen[k].id, id)) return k;
  return -1;
}

static int on_load(rc_chart *c, void *user) {
  (void)user;
  rc_chart_fn fn = NULL;
  void *with = NULL;
  const char *name = NULL;
  if (!*c->id || !c->nlevels) return 0;
  pthread_mutex_lock(&g_lock);
  const int k = chosen_at(c->id), o = k >= 0 && g_chosen[k].name ? offer_of(c->id, g_chosen[k].name) : -1;
  if (o >= 0) fn = g_offers[o].fn, with = g_offers[o].user, name = g_offers[o].name;
  pthread_mutex_unlock(&g_lock);
  if (!fn) return 0;
  const int changed = fn(c, with) != 0;
  fprintf(stderr, "[rc] arrangement: %s is loaded as \"%s\" of %s%s\n", c->name, name, rc_who((const void *)fn),
          changed ? "" : ", which changed nothing");
  return changed;
}

int rc_arrangement_offer(const char *id, const char *name, rc_chart_fn fn, void *user) {
  static int state;  // (asked for once, by the first offer)
  const char *who = RC_CALLER(), *why = NULL;
  if (!name || !*name || !fn) why = "it has no name, or no edit";
  else if (id && strlen(id) != 32) why = "that is no arrangement's id";
  if (!why) {
    pthread_mutex_lock(&g_lock);
    if (!state) state = rc_chart_on_load(on_load, NULL, FIRST) ? -1 : 1;
    int k = 0;
    while (k < g_noffers && (strcmp(g_offers[k].name, name) || strcasecmp(g_offers[k].id, id ? id : ""))) k++;
    if (state < 0) why = "charts can't be changed";
    else if (k == OFFERS) why = "there are too many";
    else if (k == g_noffers && !(g_offers[k].name = strdup(name))) why = "no memory";
    else {
      snprintf(g_offers[k].id, ID, "%s", id ? id : "");
      g_offers[k].fn = fn, g_offers[k].user = user;
      g_noffers += k == g_noffers;
    }
    pthread_mutex_unlock(&g_lock);
  }
  if (!why) return 0;
  fprintf(stderr, "[rc] arrangement: %s can't offer the variant \"%s\": %s\n", who, name ? name : "", why);
  return -1;
}

// The one at a place, and in *n how many there are: a name offered for all and for this one is one
static const char *variants(const char *id, int at, int *n) {
  const char *found = NULL;
  *n = 0;
  if (!id || !*id) return NULL;
  pthread_mutex_lock(&g_lock);
  for (int k = 0; k < g_noffers; k++) {
    if (offer_of(id, g_offers[k].name) != k) continue;
    if ((*n)++ == at) found = g_offers[k].name;
  }
  pthread_mutex_unlock(&g_lock);
  return found;
}
int rc_arrangement_variants(const char *id) {
  int n;
  variants(id, -1, &n);
  return n;
}
const char *rc_arrangement_variant(const char *id, int at) {
  int n;
  return at < 0 ? NULL : variants(id, at, &n);
}

int rc_arrangement_choose_variant(const char *id, const char *name) {
  const char *who = RC_CALLER(), *why = NULL;
  if (!id || strlen(id) != 32) why = "that is no arrangement's id";
  if (!why) {
    pthread_mutex_lock(&g_lock);
    const int o = name ? offer_of(id, name) : -1;
    int k = chosen_at(id);
    if (name && o < 0) why = "none of that name is offered for it";
    else if (k < 0 && name) {
      // one that was taken back leaves its place
      for (k = 0; k < g_nchosen && g_chosen[k].name;) k++;
      if (k == CHOSEN) why = "too many are chosen";
      else {
        snprintf(g_chosen[k].id, ID, "%s", id);
        g_nchosen += k == g_nchosen;
      }
    }
    if (!why && k >= 0) g_chosen[k].name = name ? g_offers[o].name : NULL;
    pthread_mutex_unlock(&g_lock);
  }
  if (!why) return 0;
  fprintf(stderr, "[rc] arrangement: %s can't choose the variant \"%s\" of %s: %s\n", who, name ? name : "", id ? id : "none", why);
  return -1;
}
const char *rc_arrangement_variant_of(const char *id) {
  if (!id) return NULL;
  pthread_mutex_lock(&g_lock);
  const int k = chosen_at(id);
  const char *name = k >= 0 ? g_chosen[k].name : NULL;
  pthread_mutex_unlock(&g_lock);
  return name;
}
