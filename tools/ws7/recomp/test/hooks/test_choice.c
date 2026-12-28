// What a player plays on, as whom, and which arrangement (runtime/rc_input.h, rc_profile.h, rc_arrangement.h:
// overrides/mods/player_choice.c), without a game: the object both editions link, over a small stand-in for the runtime
// and for the game's inputs, profiles, session and song page, laid out as either game's (GUEST 8 or 4, the width of its
// pointers). That the names are the right functions is the tables' to say, and a game run's to show.
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc.h"
#include "rc_arrangement.h"
#include "rc_hook.h"
#include "rc_input.h"
#include "rc_mid.h"
#include "rc_profile.h"

#include "players.h"
#include "players_song.h"

#ifndef GUEST
#define GUEST 8
#endif
static void failed(int line, const char *what) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, line, what), exit(1); }
#define CHECK(x) ((x) ? (void)0 : failed(__LINE__, #x))

// --- the runtime, and the game's memory ------------------------------------------------------------------------------
static _Alignas(16) uint8_t arena[1 << 20];
static size_t used = 64;
uint64_t rc_slide;
const int rc_guest_ptr_size = GUEST;
const char *rc_target(void) { return "test"; }
void *rc_guest_alloc(size_t n) {
  uint8_t *p = arena + used;
  used += (n + 15) & ~(size_t)15;
  CHECK(used < sizeof arena);
  return p;
}
static uint64_t guest(const void *p) { return p ? (uint64_t)(uintptr_t)p - rc_slide : 0; }
// What a call is handed: a guest's word, or a host's pointer into the game's memory, which the runtime turns into one
static void *host(uint64_t v) {
  if (!v || (v >= (uint64_t)(uintptr_t)arena && v < (uint64_t)(uintptr_t)(arena + sizeof arena))) return (void *)(uintptr_t)v;
  uint8_t *p = (uint8_t *)(uintptr_t)(rc_slide + v);
  CHECK(p >= arena && p < arena + sizeof arena);
  return p;
}
static void put(void *at, uint64_t word) { memcpy(at, &word, GUEST); }
static uint64_t get(const void *at) { uint64_t v = 0; memcpy(&v, at, GUEST); return v; }

enum { STR_END = 0x10, STR_ROOM = 0x10 + GUEST, STR = 0x10 + 2 * GUEST };
static void put_string(uint8_t *s, const char *text) {
  const size_t n = strlen(text);
  uint8_t *at = n < STR_END ? s : rc_guest_alloc(n + 1);
  memset(s, 0, STR), memcpy(at, text, n + (n + 1 < STR_END));
  if (at != s) put(s, guest(at));
  put(s + STR_END, guest(at + n)), put(s + STR_ROOM, at == s ? guest(s + STR_END) : guest(at + n + 1));
}
static const char *string_text(const uint8_t *s) {
  static char text[512];
  const uint8_t *at = get(s + STR_ROOM) == guest(s + STR_END) ? s : host(get(s));
  const size_t n = (size_t)((const uint8_t *)host(get(s + STR_END)) - at);
  memcpy(text, at, n), text[n] = 0;
  return text;
}
void rs_mods_text_begin(uint8_t *s) { put_string(s, ""); }
void rs_mods_text_end(uint8_t *s, char *text, size_t room) { snprintf(text, room, "%s", string_text(s)); }
void rs_mods_logf(const char *fmt, ...) { (void)fmt; }

enum { SLOT_NAME = 101, SLOT_CABLE, SLOT_RELEASE, SLOT_SIGNED, SLOT_PROFILE, SLOT_FIND, SLOT_NUMBER };
enum { INPUTS = 0x20, INPUT = 0x40, PAGE_RECORDS = 0x388, PAGE_AT = 0x3a0, RECORD = 0x100, R_ID = GUEST, R_NAME = 0x30,
       R_FULL = 0x60, R_PATH = 0xa0 };
static const struct { const char *name; int64_t v; } offs[] = {
    {"input_first", INPUTS}, {"input_size", INPUT}, {"input_slot", 0x14}, {"input_name_slot", SLOT_NAME}, {"input_cable_slot", SLOT_CABLE},
    {"json_node_release_slot", SLOT_RELEASE}, {"signin_player_slot", SLOT_SIGNED}, {"signin_name_slot", SLOT_PROFILE},
    {"json_value_find_slot", SLOT_FIND}, {"json_value_number_slot", SLOT_NUMBER}, {"json_number_value", 8},
    {"context_session", 0x20}, {"session_document", 0x10}, {"context_session_holder", 0x20}, {"session_holder_session", 0x18},
    {"efd_str_size", STR_END}, {"efd_str_inline", STR_ROOM}, {"las_page_records", PAGE_RECORDS}, {"las_page_selected", PAGE_AT},
    {"arr_record_size", RECORD}, {"arrangement_entry_id", R_ID}, {"arrangement_entry_name", R_NAME},
    {"arrangement_entry_full_name", R_FULL}, {"arrangement_entry_path_name", R_PATH}};
int64_t rc_off(const char *name) {
  for (size_t k = 0; k < sizeof offs / sizeof *offs; k++) if (!strcmp(name, offs[k].name)) return offs[k].v;
  return RC_NO_OFF;
}
static int32_t *binding;
static uint8_t *context_at, *key_mode, *key_direct, *key_mic, *connect_at;
static const char *missing = "";
uint64_t rc_addr(const char *name) {
  if (!strcmp(name, "input_binding")) return guest(binding);
  if (!strcmp(name, "tone_context")) return guest(context_at);
  if (!strcmp(name, "rs_connect_service")) return guest(connect_at);
  if (!strcmp(name, "input_key_mode")) return guest(key_mode);
  if (!strcmp(name, "input_key_direct")) return guest(key_direct);
  if (!strcmp(name, "input_key_mic")) return guest(key_mic);
  return strcmp(name, missing) != 0;
}
static struct { const char *name; rc_hook_pre_fn pre; rc_hook_post_fn post; void *user; } hook;
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  CHECK(!strcmp(name, "song_page_arrangements") && !hook.name);
  hook.name = name, hook.pre = pre, hook.post = post, hook.user = user;
  return 0;
}
static rc_mid_fn mid;
int rc_mid_add_name(const char *name, rc_mid_fn fn, void *user) { CHECK(!strcmp(name, "las_alt_page") && !user && !mid); mid = fn; return 3; }
int rc_mid_is_none(int point) { (void)point; return 0; }
int rc_mid_value(int point, const char *v) { CHECK(point == 3 && !strcmp(v, "page")); return 0; }
static uint8_t *page;
uint64_t rc_mid_get(const rc_mid_frame *f, int v) { (void)f, (void)v; return (uint64_t)(uintptr_t)page; }

// --- the app's other files ---------------------------------------------------------------------------------------------
static int on_thread = 1, playing, more;
static uint32_t frame = 10;
int rs_highway_follow(void) { return 0; }
int rs_highway_on_thread(void) { return on_thread; }
uint32_t rs_highway_frame(void) { return frame; }
const char *rs_player_game(int player) { return player < playing ? "game" : NULL; }
int rs_players_more(void) { return more; }
int rs_players_input(int player) { return player == 2 ? 6 : player == 3 ? 8 : -1; }
const char *rs_players_profile(int player) { return more && player == 2 ? "Third" : NULL; }
int rs_players_saved(char (*names)[RS_PLAYERS_NAME], int max) {
  snprintf(names[0], RS_PLAYERS_NAME, "First");
  if (max > 1) snprintf(names[1], RS_PLAYERS_NAME, "Second");
  return max > 1 ? 2 : 1;
}
static char given[RS_PLAYERS_NAME + 32];
static int saved_choice;
int rs_players_game_input(int player, const char *name) {
  snprintf(given, sizeof given, "%d:%s", player, name ? name : "none");
  return 1;
}
int rs_players_set_input(int player, const char *name, int microphone) {
  snprintf(given, sizeof given, "%d:%s:%d", player, name ? name : "none", microphone);
  return 1;
}
void rs_players_saved_chose_input(int player) { saved_choice = player; }
const char *rs_players_input_device(const char *name, char *out) {  // the device's own name, without the number
  strcpy(out, name);
  const size_t n = strlen(out);
  if (n > 2 && out[n - 2] == ' ') out[n - 2] = 0;
  return out;
}
static int third = 1;
int rs_players_on_page(int player) { return player == 2 ? third : -1; }
int rs_players_pick(int player, int at) { CHECK(player == 2); third = at; return 1; }
static const char *third_id = "";
const char *rs_players_arrangement(int player, const char *second) { return player == 2 && *second ? third_id : NULL; }
void rs_players_id_text(const uint64_t id[2], char text[33]) { memset(text, 'A' + (int)(id[0] & 15), 32), text[32] = 0; }
static rc_chart_fn edit;
static int edit_order;
int rc_chart_on_load(rc_chart_fn fn, void *user, int order) { CHECK(!edit && !user); edit = fn, edit_order = order; return 0; }

// --- the game ------------------------------------------------------------------------------------------------------------
static struct { char name[32], text[64]; double v; int has; } session[8];
static uint8_t *manager, *document, *entry, *number, *session_at;
static struct { const char *name; char kind; double v; char text[64]; } options[] = {
    {"GuitarVolume", 'n', 80, ""}, {"LeftHand", 'b', 0, ""}, {"Route", 't', 0, "Lead"}, {"InputMode", 'n', 0, ""},
    {"DirectInput", 't', 0, "Old"}, {"MicInput", 't', 0, "Old"}};
static int releases, signed_in = 2, instrument = 1, entries = 2, songs[2] = {-1, -1};
static char told[400];
static void tell(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  const size_t n = strlen(told);
  vsnprintf(told + n, sizeof told - n, fmt, ap);
  va_end(ap);
}
static int did(const char *what) { const int is = !strcmp(told, what); if (!is) fprintf(stderr, "told: %s\n", told); *told = 0; return is; }

static int member(const char *name, int make) {
  for (int k = 0; k < 8; k++) if (!strcmp(session[k].name, name)) return k;
  for (int k = 0; make && k < 8; k++)
    if (!*session[k].name) return snprintf(session[k].name, sizeof session[k].name, "%s", name), k;
  return -1;
}
static void set_member(uint64_t out, uint64_t object, uint64_t key, double v, const char *text) {
  CHECK(host(object) == document && !get(host(out)));
  const int k = member(host(get(host(key))), 1);
  session[k].v = v, session[k].has = 1;
  snprintf(session[k].text, sizeof session[k].text, "%s", text);
  put(host(out), guest(number));
}
static double session_number(const char *name) { const int k = member(name, 0); return k < 0 ? -1 : session[k].v; }
static const char *session_text(const char *name) { const int k = member(name, 0); return k < 0 ? "" : session[k].text; }

static int option(uint64_t player, const char *key, char kind) {
  CHECK((int)player < entries);  // the game's own would read through a null
  for (int k = 0; k < (int)(sizeof options / sizeof *options); k++)
    if (!strcmp(options[k].name, key) && options[k].kind == kind) return k;
  return -1;
}
static uint64_t call(const char *name, const uint64_t *a, int n) {
  if (!strcmp(name, "input_manager")) return guest(manager);
  if (!strcmp(name, "player_instrument")) return (uint64_t)instrument;
  if (!strcmp(name, "autosave_signin_query")) return guest(entry);
  if (!strcmp(name, "input_apply_holder")) return 0x77;
  if (!strcmp(name, "input_mode_changed")) return tell("changed %d;", (int)a[0]), 0;
  if (!strcmp(name, "input_mode_apply")) return CHECK(a[0] == 0x77), tell("apply %d;", (int)a[1]), 0;
  if (!strcmp(name, "tuning_save")) return CHECK(!a[1]), tell("changed %d;", (int)a[0]), 0;
  if (!strcmp(name, "input_mode_stop")) return tell("apply "), 0;
  if (!strcmp(name, "input_mode_start")) return tell("%d;", (int)a[0]), 0;
  if (!strcmp(name, "loc_text")) {
    char text[80];
    snprintf(text, sizeof text, "%s", string_text(host(a[1])));
    return put_string(host(a[0]), text), 0;
  }
  if (!strcmp(name, "json_key_make") || !strcmp(name, "json_key_intern")) {
    const char *of = host(a[GUEST == 8 ? 1 : 0]);
    char *kept = rc_guest_alloc(strlen(of) + 1);
    strcpy(kept, of);
    return put(host(a[GUEST == 8 ? 0 : 1]), guest(kept)), 0;
  }
  if (!strcmp(name, "json_key_free")) return 0;
  if (!strcmp(name, "json_set_text")) return set_member(a[0], a[1], a[2], 0, host(a[3])), 0;
  if (!strcmp(name, "json_get_number")) {
    const int k = member(host(a[2]), 0);
    CHECK(host(a[1]) == document);
    if (k >= 0) memcpy(host(a[0]), &session[k].v, 8);
    return k >= 0;
  }
  if (!strcmp(name, "profile_of_player")) return put(host(a[0]), (int)a[2] < entries ? guest(entry) : 0), 0;
  if (!strcmp(name, "json_find")) return CHECK(host(a[0]) == entry && !strcmp(host(a[1]), "Options")), guest(number);
  if (!strcmp(name, "session_song_id")) {
    CHECK(host(a[0]) == session_at);
    if (songs[a[1]] < 0) return 0;
    uint64_t id[2] = {(uint64_t)songs[a[1]], 0};
    return memcpy(host(a[2]), id, sizeof id), 1;
  }
  int k;
  if (!strcmp(name, "profile_get_float")) {
    if ((k = option(a[0], host(a[1]), 'n')) >= 0) *(float *)host(a[2]) = (float)options[k].v;
    return 0xab00 + (k >= 0);  // (a bool: the rest of the register is left as it was)
  }
  if (!strcmp(name, "profile_get_bool")) {
    if ((k = option(a[0], host(a[1]), 'b')) >= 0) *(uint8_t *)host(a[2]) = options[k].v != 0;
    return 0xab00 + (k >= 0);
  }
  if (!strcmp(name, "input_profile_string")) {
    if ((k = option(a[0], host(a[1]), 't')) >= 0) put_string(host(a[2]), options[k].text);
    return 0xab00 + (k >= 0);
  }
  if (!strcmp(name, "profile_set_bool")) return tell("%d %s=%s;", (int)a[0], (char *)host(a[1]), a[2] ? "yes" : "no"), 0;
  if (!strcmp(name, "profile_set_u8")) return tell("%d %s=%d;", (int)a[0], (char *)host(a[1]), (int)a[2]), 0;
  if (!strcmp(name, "profile_set_string")) return tell("%d %s=\"%s\";", (int)a[0], (char *)host(a[1]), string_text(host(a[2]))), 0;
  fprintf(stderr, "FAIL: a call of %s (%d)\n", name, n), exit(1);
}
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) { return call(name, a, n); }
uint64_t rc_call_name_f(const char *name, const uint64_t *a, int n, uint32_t floats) {
  float f;
  CHECK(!strcmp(name, "profile_set_float") && n == 3 && floats == 1u << 2);
  memcpy(&f, &a[2], 4);
  return tell("%d %s=%.1f;", (int)a[0], (char *)host(a[1]), f), 0;
}
uint64_t rc_call_name_regs(const char *name, const uint64_t *a, int n, const uint64_t regs[8], uint32_t mask) {
  CHECK(GUEST == 4 && !strcmp(name, "json_set_number") && n == 4 && mask == 1);
  const uint64_t d = a[2] | a[3] << 32;
  double v;
  memcpy(&v, &d, 8);
  return set_member(regs[0], a[0], a[1], v, ""), 0;
}
uint64_t rc_call_guest(uint64_t fn, const uint64_t *a, int n, const uint64_t *d, int nd, double *out) {
  CHECK(GUEST == 8 && fn == 1 && n == 3 && nd == 1 && !out);  // json_set_number, the one that goes this way
  double v;
  memcpy(&v, d, 8);
  return set_member(a[0], a[1], a[2], v, ""), 0;
}
uint64_t ov_vcall_n(uint64_t object, int slot, const uint64_t *a, int n) {
  const uint8_t *o = host(object);
  if (slot == SLOT_NAME) return get(o + 8);
  if (slot == SLOT_CABLE) return 0xab00 + o[0x10];
  if (slot == SLOT_RELEASE) return releases++, 0;
  if (slot == SLOT_SIGNED) return (int)a[1] < signed_in ? a[1] : 0xffffffffu;
  if (slot == SLOT_PROFILE) return CHECK(n == 3 && host(a[GUEST == 8 ? 1 : 0]) == entry), put_string(host(a[GUEST == 8 ? 0 : 1]), a[2] ? "Second" : "First"), 0;
  CHECK(GUEST == 4);
  if (slot == SLOT_FIND) {
    const int k = member(host(a[1]), 0);
    CHECK(o == document);
    if (k >= 0) memcpy(number + 8, &session[k].v, 8);
    return k >= 0 ? guest(number) : 0;
  }
  CHECK(slot == SLOT_NUMBER && o == number);
  return guest(number);
}

static void put_input(int k, const char *name, int cable, uint32_t slot) {
  uint8_t *d = rc_guest_alloc(0x40), *text = rc_guest_alloc(64);
  strcpy((char *)text, name), put(d + 8, guest(text)), d[0x10] = (uint8_t)cable, memcpy(d + 0x14, &slot, 4);
  put(manager + INPUTS + k * INPUT, guest(d));
}
static uint8_t *word(const char *text) {
  uint8_t *at = rc_guest_alloc(8), *s = rc_guest_alloc(strlen(text) + 1);
  return strcpy((char *)s, text), put(at, guest(s)), at;
}
static void build(void) {
  rc_slide = GUEST == 8 ? 0 : (uint64_t)(uintptr_t)arena;
  binding = rc_guest_alloc(40), manager = rc_guest_alloc(0x400), document = rc_guest_alloc(64), entry = rc_guest_alloc(64);
  number = rc_guest_alloc(64), session_at = rc_guest_alloc(64), context_at = rc_guest_alloc(8), connect_at = rc_guest_alloc(8);
  key_mode = word("InputMode"), key_direct = word("DirectInput"), key_mic = word("MicInput");
  put(connect_at, guest(entry));
  uint8_t *context = rc_guest_alloc(64), *holder = rc_guest_alloc(64);
  put(context_at, guest(context)), put(context + 0x20, guest(holder)), put(holder + 0x10, guest(document)), put(holder + 0x18, guest(session_at));
  for (int k = 0; k < 10; k++) binding[k] = 5;
}
// Another song's page: its records
static void put_page(const char *const (*r)[3], int n, uint32_t at) {
  page = rc_guest_alloc(0x400);
  uint8_t *first = rc_guest_alloc((size_t)n * RECORD);
  put(page + PAGE_RECORDS, guest(first)), put(page + PAGE_RECORDS + GUEST, guest(first + n * RECORD)), memcpy(page + PAGE_AT, &at, 4);
  for (int k = 0; k < n; k++) {
    char id[33], full[64];
    memset(id, r[k][0][0], 32), id[32] = 0, snprintf(full, sizeof full, "Song_%s", r[k][1]);
    put_string(first + k * RECORD + R_ID, id), put_string(first + k * RECORD + R_NAME, r[k][1]);
    put_string(first + k * RECORD + R_FULL, full), put_string(first + k * RECORD + R_PATH, r[k][2]);
  }
}
static uint32_t page_at(void) { uint32_t v; memcpy(&v, page + PAGE_AT, 4); return v; }
// The page asks which arrangement is whose, as the game does: Player 1's to the page, Player 2's to the session
static uint64_t ask(uint32_t p1, double p2) {
  static uint64_t stack[8];
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)page, c.r[4] = (uint64_t)(uintptr_t)stack;
  CHECK(!hook.pre(&c, hook.user));
  memcpy(page + PAGE_AT, &p1, 4);
  const int k = member("LAS_ArrangementIdxP2", 1);
  session[k].v = p2, session[k].has = 1;
  c.r[0] = p1 != 0xffffffff;
  hook.post(&c, hook.user);
  return c.r[0];
}
static void page_frame(void) { rc_mid_frame f = {0}; frame++, mid(&f, NULL); }

// --- the tests -------------------------------------------------------------------------------------------------------------
static void inputs(void) {
  rc_input in = {.size = sizeof in};
  CHECK(rc_inputs() == 0 && rc_input_of(0, &in));
  put_input(0, "Real Tone Cable", 1, 2), put_input(1, "Interface", 0, 4), put_input(3, "Real Tone Cable", 1, 6), put_input(4, "Webcam", 0, 7);
  binding[2] = 0, binding[4] = 2, binding[7] = 6, binding[6] = 3;
  CHECK(rc_inputs() == 4 && rc_input_get(4, &in) && rc_input_get(-1, &in) && rc_input_get(0, NULL));
  CHECK(!rc_input_get(0, &in) && !strcmp(in.name, "Real Tone Cable 1") && in.cable && !in.microphone && in.player == 0);
  CHECK(!rc_input_get(2, &in) && !strcmp(in.name, "Real Tone Cable 2") && in.player == -1);  // a microphone of Player 2's isn't their guitar
  CHECK(!rc_input_of(1, &in) && !strcmp(in.name, "Interface") && !in.cable && in.microphone && in.player == 1);
  CHECK(!rc_input_get(3, &in) && in.player == -1 && rc_input_of(2, &in) && rc_input_of(-1, &in));
  more = 1;
  CHECK(!rc_input_of(2, &in) && !strcmp(in.name, "Webcam") && in.player == 2);
  struct { rc_input in; } small = {{.size = 12}};  // a mod of another day, with a shorter struct
  small.in.player = 77;
  CHECK(!rc_input_get(0, &small.in) && small.in.size == 12 && small.in.cable == 1 && small.in.player == 77);
  on_thread = 0;
  CHECK(rc_inputs() == -1 && rc_input_of(0, &in) && rc_input_choose(0, NULL, RC_INPUT_NONE));
  on_thread = 1;

  // Player 1 to the second cable, by its name; the profile gets the mode alone
  CHECK(!rc_input_choose(0, "Real Tone Cable 2", RC_INPUT_CABLE) && !strcmp(given, "0:Real Tone Cable 2"));
  CHECK(did("0 InputMode=0;changed 0;apply 0;"));
  CHECK(!rc_input_choose(0, NULL, RC_INPUT_CABLE) && !strcmp(given, "0:Real Tone Cable 1") && did("0 InputMode=0;changed 0;apply 0;"));  // their own
  CHECK(!rc_input_choose(1, NULL, RC_INPUT_CABLE) && !strcmp(given, "1:Real Tone Cable 2") && did("1 InputMode=0;changed 1;apply 2;"));  // a free one
  CHECK(!rc_input_choose(1, "Interface", RC_INPUT_DIRECT) && did("1 DirectInput=\"Interface\";1 InputMode=3;changed 1;apply 2;"));
  CHECK(!rc_input_choose(1, "Interface", RC_INPUT_MICROPHONE) && did("1 MicInput=\"Interface\";1 InputMode=1;changed 1;apply 2;"));
  CHECK(!rc_input_choose(0, NULL, RC_INPUT_NONE) && !strcmp(given, "0:none") && did("0 InputMode=2;changed 0;apply 0;"));
  CHECK(!rc_input_choose(2, "Webcam", RC_INPUT_MICROPHONE) && !strcmp(given, "2:Webcam:1") && saved_choice == 2 && did(""));
  // what can't be
  *given = 0;
  CHECK(rc_input_choose(0, "Interface", RC_INPUT_DIRECT) && rc_input_choose(0, "Webcam", RC_INPUT_DIRECT));  // another's
  CHECK(rc_input_choose(0, "Real Tone Cable 2", RC_INPUT_MICROPHONE) && rc_input_choose(1, "Interface", RC_INPUT_CABLE));
  CHECK(rc_input_choose(0, "Nothing", RC_INPUT_DIRECT) && rc_input_choose(0, NULL, RC_INPUT_DIRECT) && rc_input_choose(0, "Interface", RC_INPUT_NONE));
  CHECK(rc_input_choose(3, NULL, RC_INPUT_NONE) && rc_input_choose(-1, NULL, RC_INPUT_NONE) && rc_input_choose(0, NULL, 4));
  playing = 1;
  CHECK(rc_input_choose(0, NULL, RC_INPUT_NONE));
  playing = more = 0;
  CHECK(!*given && did(""));
}

static void profiles(void) {
  char names[4][RC_PROFILE_NAME], name[RC_PROFILE_NAME], text[8];
  double v = 0;
  int on = 1;
  CHECK(rc_profiles(names, 4) == 2 && !strcmp(names[1], "Second") && rc_profiles(names, 0) == -1);
  CHECK(!rc_profile_of(1, name, sizeof name) && !strcmp(name, "Second") && rc_profile_of(2, name, sizeof name));
  CHECK(!rc_profile_number(0, "GuitarVolume", &v) && v == 80 && rc_profile_number(0, "Nothing", &v) && rc_profile_number(0, "Route", &v));
  CHECK(!rc_profile_bool(0, "LeftHand", &on) && !on && !rc_profile_text(1, "Route", text, sizeof text) && !strcmp(text, "Lead"));
  CHECK(!rc_profile_set_number(1, "GuitarVolume", 62.5) && did("1 GuitarVolume=62.5;"));
  CHECK(!rc_profile_set_bool(0, "LeftHand", 7) && did("0 LeftHand=yes;"));
  CHECK(!rc_profile_set_text(0, "Route", "Bass") && did("0 Route=\"Bass\";"));
  // nothing new, nothing of another kind, and not the inputs
  CHECK(rc_profile_set_number(0, "Mine", 1) && rc_profile_set_bool(0, "Route", 1) && rc_profile_set_text(0, "GuitarVolume", "9"));
  CHECK(rc_profile_set_number(0, "InputMode", 1) && rc_profile_set_text(0, "MicInput", "x") && rc_profile_set_number(0, "GuitarVolume", 0. / 0.));
  CHECK(rc_profile_set_number(0, NULL, 1) && rc_profile_set_text(0, "Route", NULL));
  signed_in = 1;  // Player 2 has none: the game isn't asked for what it would read through a null
  CHECK(rc_profile_number(1, "GuitarVolume", &v) && rc_profile_set_bool(1, "LeftHand", 1));
  signed_in = 2, entries = 1;
  CHECK(rc_profile_number(1, "GuitarVolume", &v));
  entries = 2;
  const int before = releases;
  more = 1, entries = 3;
  CHECK(!rc_profile_of(2, name, sizeof name) && !strcmp(name, "Third") && !rc_profile_number(2, "GuitarVolume", &v) && releases == before + 1);
  CHECK(rc_profile_of(3, name, sizeof name));
  more = 0, entries = 2;
  CHECK(did(""));
}

static int opened, had[2], want_at = -1, want_second = -1, answer;
static void choose_place(int player, int at) {
  rc_arrangement a = {.size = sizeof a};
  CHECK(!rc_arrangement_get(at, &a));
  answer = rc_arrangement_choose(player, a.id);
  CHECK(answer || rc_arrangement_of(player) == at);
}
static void on_page(void *user) {
  CHECK(user == &opened);
  opened++;
  had[0] = rc_arrangement_of(0), had[1] = rc_arrangement_of(1);
  if (want_at >= 0) choose_place(0, want_at);
  if (want_second >= 0) choose_place(1, want_second);
}

static void arrangements(void) {
  static const char *const one[][3] = {{"A", "Lead", "Lead"}, {"B", "Rhythm", "Rhythm"}, {"C", "Bass", "Bass"}, {"D", "Lead", "Lead"}};
  static const char *const two[][3] = {{"E", "Combo", "Combo"}, {"F", "Something longer", "Other"}};
  rc_arrangement a = {.size = sizeof a};
  CHECK(!rc_arrangement_on_page(on_page, &opened) && !rc_arrangement_follow() && rc_arrangement_on_page(NULL, NULL));
  CHECK(!rc_arrangements() && rc_arrangement_get(0, &a) && rc_arrangement_of(0) == -1);

  // a page as the game has it: what the game answers stays its own
  put_page(one, 4, 0xffffffff);
  CHECK(ask(3, 1) == 1 && opened == 1 && had[0] == 3 && had[1] == 1 && page_at() == 3 && session_number("LAS_ArrangementIdxP2") == 1);
  CHECK(ask(0xffffffff, 1) == 0 && had[0] == 0 && session_number("LAS_ArrangementIdx") == -1);
  CHECK(rc_arrangements() == 4 && !rc_arrangement_get(0, &a) && !strcmp(a.name, "Lead 1") && a.kind == RC_ARRANGEMENT_LEAD);
  CHECK(strlen(a.id) == 32 && !rc_arrangement_get(3, &a) && !strcmp(a.name, "Lead 2") && !strcmp(a.path, "Lead"));
  CHECK(!rc_arrangement_get(2, &a) && !strcmp(a.name, "Bass") && a.kind == RC_ARRANGEMENT_BASS && a.id[0] == 'C');

  // chosen as it is opened: the game is told there is one, and the session has all of it
  want_at = 1, want_second = 3;
  CHECK(ask(0xffffffff, 0) == 1 && !answer && page_at() == 1 && session_number("LAS_ArrangementIdx") == 1);
  CHECK(session_number("LAS_ArrangementIdxP2") == 3 && !strcmp(session_text("LAS_ArrangementFullName"), "Song_Rhythm"));
  want_second = -1, want_at = 2;  // a bass, on a guitar
  CHECK(ask(0, 0) == 1 && answer && page_at() == 0);
  instrument = 2;
  CHECK(ask(0, 0) == 1 && !answer && page_at() == 2);
  instrument = 1, want_at = -1;

  // and while it is open: there at its next frame
  ask(0, 0), page_frame();
  CHECK(rc_arrangement_of(0) == 0 && rc_arrangement_of(1) == 0 && rc_arrangement_of(2) == -1);
  choose_place(0, 3), choose_place(1, 1);
  CHECK(!answer && page_at() == 0);
  page_frame();
  CHECK(page_at() == 3 && session_number("LAS_ArrangementIdx") == 3 && session_number("LAS_ArrangementIdxP2") == 1 && rc_arrangement_of(0) == 3);
  uint32_t by_hand = 0;  // the player chooses another: theirs it is
  memcpy(page + PAGE_AT, &by_hand, 4), page_frame(), page_frame();
  CHECK(page_at() == 0 && rc_arrangement_of(0) == 0);
  CHECK(rc_arrangement_choose(0, "0") && rc_arrangement_choose(0, NULL) && rc_arrangement_choose(2, a.id) && rc_arrangement_choose(0, ""));
  more = 1;
  CHECK(rc_arrangement_of(2) == 1);
  choose_place(2, 0), page_frame();
  CHECK(!answer && third == 0 && rc_arrangement_of(2) == 0);

  // the page has gone: what they play is the session's, and nothing is chosen
  rc_arrangement_get(1, &a);
  CHECK(!rc_arrangement_choose(0, a.id));
  frame += 3;
  CHECK(rc_arrangement_choose(0, a.id) && rc_arrangement_of(0) == -1);
  third_id = a.id, songs[0] = 3, songs[1] = 0;
  CHECK(rc_arrangement_of(0) == 3 && rc_arrangement_of(1) == 0 && rc_arrangement_of(2) == 1);
  songs[0] = 9;  // a song that isn't the page's
  CHECK(rc_arrangement_of(0) == -1);
  more = 0;
  page_frame(), page_frame();
  CHECK(page_at() == 0);  // what was chosen as it went isn't taken up when it is back

  // another song's
  put_page(two, 2, 0), page_frame();
  CHECK(rc_arrangements() == 2 && !rc_arrangement_get(1, &a) && !strcmp(a.name, "Something longer") && a.kind == RC_ARRANGEMENT_OTHER);
  struct { rc_arrangement a; } small = {{.size = 8}};
  CHECK(!rc_arrangement_get(0, &small.a) && small.a.size == 8 && small.a.kind == RC_ARRANGEMENT_COMBO && !*small.a.id);
}

static int ran;
static int harder(rc_chart *c, void *user) { (void)c; ran = 1 + (user != NULL); return 1; }
static int nothing(rc_chart *c, void *user) { (void)c, (void)user; ran = 3; return 0; }
static void variants(void) {
  char lead[33], bass[33];
  memset(lead, 'A', 32), memset(bass, 'C', 32), lead[32] = bass[32] = 0;
  rc_chart chart = {.size = sizeof chart, .name = "song_lead", .nlevels = 3};
  strcpy(chart.id, lead);
  CHECK(!rc_arrangement_variants(lead) && !rc_arrangement_variant(lead, 0) && !edit);
  CHECK(!rc_arrangement_offer(NULL, "Harder", harder, NULL) && edit && edit_order < 0);
  CHECK(!rc_arrangement_offer(lead, "Plain", nothing, NULL) && !rc_arrangement_offer(lead, "Harder", harder, &ran));
  CHECK(rc_arrangement_offer("short", "X", harder, NULL) && rc_arrangement_offer(NULL, "", harder, NULL) && rc_arrangement_offer(NULL, "X", NULL, NULL));
  CHECK(rc_arrangement_variants(lead) == 2 && rc_arrangement_variants(bass) == 1 && !strcmp(rc_arrangement_variant(bass, 0), "Harder"));
  CHECK(!strcmp(rc_arrangement_variant(lead, 0), "Plain") && !strcmp(rc_arrangement_variant(lead, 1), "Harder") && !rc_arrangement_variant(lead, 2));
  CHECK(!edit(&chart, NULL) && !ran && !rc_arrangement_variant_of(lead));  // none is chosen
  CHECK(!rc_arrangement_choose_variant(lead, "Harder") && edit(&chart, NULL) == 1 && ran == 2);  // its own before everyone's
  CHECK(!strcmp(rc_arrangement_variant_of(lead), "Harder") && !rc_arrangement_variant_of(bass));
  CHECK(rc_arrangement_choose_variant(bass, "Plain") && rc_arrangement_choose_variant("x", "Harder"));
  CHECK(!rc_arrangement_choose_variant(lead, "Plain") && !edit(&chart, NULL) && ran == 3);
  strcpy(chart.id, bass), ran = 0;
  CHECK(!edit(&chart, NULL) && !ran && !rc_arrangement_choose_variant(bass, "Harder") && edit(&chart, NULL) == 1 && ran == 1);
  CHECK(!rc_arrangement_choose_variant(bass, NULL) && !rc_arrangement_variant_of(bass) && (ran = 0, !edit(&chart, NULL)) && !ran);
  CHECK(!rc_arrangement_choose_variant(bass, "Harder"));
  chart.nlevels = 0;  // the lyrics' chart
  CHECK(!edit(&chart, NULL) && !ran);
}

int main(void) {
  build();
  inputs();
  profiles();
  arrangements();
  variants();
  printf("choice: ok (%d-bit)\n", 8 * GUEST);
  return 0;
}
