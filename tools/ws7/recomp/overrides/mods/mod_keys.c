// Hotkeys for the mods (runtime/rc_keys.h). One source for both editions, built as a mod is. No hook is added before a
// mod asks for a key.
//
// Nothing in the game says that a song list's search is open: the screen's name stays. It opens with the game's own key
// (`/` on the Mac, Shift in Learn & Play) or a click on it, and takes every letter until Escape or another screen; Return
// doesn't end it, as with no match it stays open. So in a song list hotkeys stop from such a key, or any click, and come
// back with Escape or the next screen. Shift is part of hotkeys too: while it is all that opened the search, a hotkey
// with Shift still goes to its mod, and the first other key pressed is the player's typing.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef __APPLE__
#include <objc/message.h>
#include <objc/runtime.h>
#else
#include <dlfcn.h>
#endif

#include "rc_button.h"
#include "rc_game.h"
#include "rc_keys.h"
#include "rc_mod.h"
#include "rc_who.h"
#include "rs_mod_time.h"
#include "mod_buttons.h"
#include "mod_settings.h"

#define MAX_KEYS 128
#define ESCAPE 0x35
#define OPEN_KEY 0x1f  // O: with Control, the settings page
static struct { rc_key_fn fn; void *user; int code; uint32_t mods; char who[64]; } g_on[MAX_KEYS];
static int g_n, g_known;

static const struct { const char *name; int code; } KEYS[] = {
    {"A", 0x00}, {"S", 0x01}, {"D", 0x02}, {"F", 0x03}, {"H", 0x04}, {"G", 0x05}, {"Z", 0x06}, {"X", 0x07},
    {"C", 0x08}, {"V", 0x09}, {"B", 0x0b}, {"Q", 0x0c}, {"W", 0x0d}, {"E", 0x0e}, {"R", 0x0f}, {"Y", 0x10},
    {"T", 0x11}, {"1", 0x12}, {"2", 0x13}, {"3", 0x14}, {"4", 0x15}, {"6", 0x16}, {"5", 0x17}, {"9", 0x19},
    {"7", 0x1a}, {"8", 0x1c}, {"0", 0x1d}, {"O", 0x1f}, {"U", 0x20}, {"I", 0x22}, {"P", 0x23}, {"L", 0x25},
    {"J", 0x26}, {"K", 0x28}, {"N", 0x2d}, {"M", 0x2e},
    {"=", 0x18}, {"-", 0x1b}, {"]", 0x1e}, {"[", 0x21}, {"'", 0x27}, {";", 0x29}, {"\\", 0x2a}, {",", 0x2b},
    {"/", 0x2c}, {".", 0x2f}, {"`", 0x32},
    {"RETURN", 0x24}, {"TAB", 0x30}, {"SPACE", 0x31}, {"BACKSPACE", 0x33}, {"ESCAPE", 0x35},
    {"F1", 0x7a}, {"F2", 0x78}, {"F3", 0x63}, {"F4", 0x76}, {"F5", 0x60}, {"F6", 0x61}, {"F7", 0x62},
    {"F8", 0x64}, {"F9", 0x65}, {"F10", 0x6d}, {"F11", 0x67}, {"F12", 0x6f}, {"F13", 0x69}, {"F14", 0x6b},
    {"F15", 0x71}, {"F16", 0x6a}, {"F17", 0x40}, {"F18", 0x4f}, {"F19", 0x50}, {"F20", 0x5a},
    {"INSERT", 0x72}, {"HOME", 0x73}, {"PAGEUP", 0x74}, {"DELETE", 0x75}, {"END", 0x77}, {"PAGEDOWN", 0x79},
    {"LEFT", 0x7b}, {"RIGHT", 0x7c}, {"DOWN", 0x7d}, {"UP", 0x7e},
    {"NUM.", 0x41}, {"NUM*", 0x43}, {"NUM+", 0x45}, {"NUM/", 0x4b}, {"NUM-", 0x4e},
    {"NUM0", 0x52}, {"NUM1", 0x53}, {"NUM2", 0x54}, {"NUM3", 0x55}, {"NUM4", 0x56},
    {"NUM5", 0x57}, {"NUM6", 0x58}, {"NUM7", 0x59}, {"NUM8", 0x5b}, {"NUM9", 0x5c},
    // Windows' names (VK_ left out), as RSMods.ini has them
    {"OEM_PLUS", 0x18}, {"OEM_MINUS", 0x1b}, {"OEM_6", 0x1e}, {"OEM_4", 0x21}, {"OEM_7", 0x27}, {"OEM_1", 0x29},
    {"OEM_5", 0x2a}, {"OEM_COMMA", 0x2b}, {"OEM_2", 0x2c}, {"OEM_PERIOD", 0x2f}, {"OEM_3", 0x32}, {"BACK", 0x33},
    {"HELP", 0x72}, {"PRIOR", 0x74}, {"NEXT", 0x79}, {"DECIMAL", 0x41}, {"MULTIPLY", 0x43}, {"ADD", 0x45},
    {"NUMLOCK", 0x47}, {"CLEAR", 0x47}, {"DIVIDE", 0x4b}, {"SUBTRACT", 0x4e}, {"NUMPAD0", 0x52}, {"NUMPAD1", 0x53},
    {"NUMPAD2", 0x54}, {"NUMPAD3", 0x55}, {"NUMPAD4", 0x56}, {"NUMPAD5", 0x57}, {"NUMPAD6", 0x58}, {"NUMPAD7", 0x59},
    {"NUMPAD8", 0x5b}, {"NUMPAD9", 0x5c},
};

int rc_key_code(const char *name) {
  if (!name) return -1;
  if (!strncasecmp(name, "VK_", 3)) name += 3;
  for (size_t k = 0; k < sizeof KEYS / sizeof *KEYS; k++)
    if (!strcasecmp(name, KEYS[k].name)) return KEYS[k].code;
  return -1;
}

// "ctrl+shift+K" -> the code, and the modifiers
static int parse(const char *key, uint32_t *mods) {
  *mods = 0;
  for (;;) {
    if (!strncasecmp(key, "ctrl+", 5)) *mods |= RC_KEY_CTRL, key += 5;
    else if (!strncasecmp(key, "shift+", 6)) *mods |= RC_KEY_SHIFT, key += 6;
    else return rc_key_code(key);
  }
}

static uint32_t modifiers(void) {
#ifdef __APPLE__
  static Class cls;
  if (!cls) cls = objc_getClass("NSEvent");
  unsigned long f = cls ? ((unsigned long (*)(Class, SEL))objc_msgSend)(cls, sel_registerName("modifierFlags")) : 0;
  return (f >> 17 & 1 ? RC_KEY_SHIFT : 0) | (f >> 18 & 1 ? RC_KEY_CTRL : 0);
#else  // SDL's bits for either Shift and either Control
  static uint16_t (*state)(void);
  static int looked;
  if (!looked++) state = (uint16_t (*)(void))dlsym(RTLD_DEFAULT, "SDL_GetModState");
  unsigned f = state ? state() : 0;
  return (f & 0x3 ? RC_KEY_SHIFT : 0) | (f & 0xc0 ? RC_KEY_CTRL : 0);
#endif
}

static char g_search[64];   // the screen whose search may be open
static int g_search_shift;  // and nothing but Shift opened it: no letter typed yet

// The game's screens with a search box, those whose movie has its library's song list: LearnASong_Songs,
// ScoreAttack_Songs, H2H_Songs, Duet_Songs, NonStopPlay_SongList, ShopSongs and ShopPacks. Any other list counts as one
// too: better a hotkey that waits than one that goes off while the player types.
static int has_search(const char *menu) { return strstr(menu, "Songs") || strstr(menu, "List") || strstr(menu, "Packs"); }

static int is_shift(int key) { return key == 0x38 || key == 0x3c; }
static int is_modifier(int key) { return key >= 0x36 && key <= 0x3f; }  // Command to Fn, either side

static void search_may_open(const rc_game_state *s, int by_shift) {
  if (s->playing || !has_search(s->menu)) return;
  if (!*g_search || !by_shift) g_search_shift = by_shift;
  snprintf(g_search, sizeof g_search, "%s", s->menu);
}

int rc_key_typing(void) {
  rc_game_state s = {.size = sizeof s};
  if (rc_game_get(&s)) return 0;
  if (*g_search && strcmp(s.menu, g_search)) g_search[0] = 0;
  return *g_search || !strcmp(s.menu, "TextEntryDialog");
}

static int is_hotkey(int code, uint32_t mods) {
  for (int k = 0; k < g_n; k++) if (g_on[k].code == code && g_on[k].mods == mods) return 1;
  return 0;
}

// Whose a key is from its press to its release. A held key is pressed again and again, and those presses are its first
// one's: else the Escape that closed the settings page would go on to pause the song.
enum { UP, GAMES, MODS, PAGES };

// The input sink's codes: 1 key down, 2 key up (a its code), 4 button up, 5 button down (a the button)
static int on_input(rc_ctx *c, void *user) {
  (void)user;
  static uint8_t whose[128], pressed[8];  // the keys; the buttons whose press the game didn't get
  OV_ARGS(a, c);
  int code = OV_I32(a), key = OV_I32(a);
  rc_game_state s = {.size = sizeof s};
  int page = rs_settings_is_open();  // the mods' settings page: every key and the mouse are its own
  if (code == 5 && !page && !rc_game_get(&s)) search_may_open(&s, 0);
  if ((code == 4 || code == 5) && key >= 0 && key < 8) {  // (the release of a button the game has seen pressed is the game's)
    int keep = code == 5 ? page : pressed[key];
    pressed[key] = code == 5 && page;
    if (!keep) return 0;
    ov_ret_void(c);
    return 1;
  }
  if ((code != 1 && code != 2) || key < 0 || key >= 128) {
    // a controller's button (mod_buttons.c) is no hotkey, but one opens a search and one closes it
    const int button = code == 1 ? rs_button_of(key) : -1;
    if (button == RC_BUTTON_WEST && !rc_game_get(&s)) search_may_open(&s, 0);
    if (button == RC_BUTTON_BACK) g_search[0] = 0;
    if (!page || code < 3 || code > 5) return 0;
    ov_ret_void(c);
    return 1;
  }
  const int was = whose[key];
  if (page || was == PAGES) {
    rc_key_event e = {sizeof e, key, code == 1, modifiers()};
    // One held since before the page opened does nothing on it, and one held since it closed nothing in the game. On the
    // page the arrows go on while they are held; Control+O, which opens it as well as closes it, doesn't.
    if (page && e.down && (was == UP || (was == PAGES && key != OPEN_KEY))) rs_settings_key(&e);
    if (!e.down) whose[key] = UP;
    else if (was == UP) whose[key] = PAGES;
    if (!e.down && (was == UP || was == GAMES)) return 0;  // (the release of a key the game has seen pressed is the game's)
    ov_ret_void(c);
    return 1;
  }
  int take = 0;
  if (code == 1 && (key == RC_OFF(song_search_key) || key == RC_OFF(song_search_key2)) && !rc_game_get(&s))
    search_may_open(&s, is_shift(key));
  if (code == 1 && key == ESCAPE) g_search[0] = 0;
  int typing = rc_key_typing();
  if (typing && *g_search && g_search_shift && code == 1 && was != MODS && !is_modifier(key)) {
    uint32_t mods = modifiers();
    if (mods & RC_KEY_SHIFT && is_hotkey(key, mods)) typing = 0;
    else g_search_shift = 0;
  }
  if (code == 2 && was == MODS) typing = 0;  // the release of a press that was a mod's
  if (!typing) {
    rc_key_event e = {sizeof e, key, code == 1, modifiers()};
    for (int k = 0; k < g_n && !take; k++) {
      if (g_on[k].code >= 0 && g_on[k].code != key) continue;
      // a release is the mod's whatever is still held with it, if the press was
      if (g_on[k].code >= 0 && e.down && g_on[k].mods != e.mods) continue;
      if (g_on[k].code >= 0 && !e.down && was != MODS) continue;
      RS_MOD_CALL(g_on[k].fn, take = g_on[k].fn(&e, g_on[k].user) != 0 && e.down);
    }
  }
  take |= was == MODS;  // whatever is still held with it, and whatever the mod says of it now
  whose[key] = code == 2 ? UP : take ? MODS : GAMES;
  if (!take) return 0;
  ov_ret_void(c);
  return 1;
}

int rs_keys_ready(void) { return g_known > 0; }

int rc_key_on(const char *key, rc_key_fn fn, void *user) {
  const char *who = rc_who(RC_CALLER());
  uint32_t mods = 0;
  int code = key ? parse(key, &mods) : -1;
  if (!fn || (key && code < 0)) {
    fprintf(stderr, "[rc] key %s, asked for by %s: there is no such key\n", key ? key : "(any)", who);
    return -1;
  }
  if (!g_known) {
    rc_game_state s = {.size = sizeof s};
    g_known = !rc_game_get(&s) && !rc_hook_add_order("input_sink", on_input, NULL, NULL, -100) ? 1 : -1;
  }
  if (g_known < 0 || g_n == MAX_KEYS) {
    fprintf(stderr, "[rc] key %s, asked for by %s: %s\n", key ? key : "(any)", who,
            g_known < 0 ? "this game or build gives mods no keys" : "all 128 are taken");
    return -1;
  }
  for (int k = 0; key && k < g_n; k++)
    if (g_on[k].code == code && g_on[k].mods == mods)
      fprintf(stderr, "[rc] key %s is asked for by %s and by %s\n", key, g_on[k].who, who);
  g_on[g_n].fn = fn, g_on[g_n].user = user, g_on[g_n].code = code, g_on[g_n].mods = mods;
  snprintf(g_on[g_n++].who, sizeof g_on->who, "%s", who);
  return 0;
}

void rc_key_send(int code, uint16_t ch) {
  OV_GUEST(input_sink, 1, (uint32_t)code, ch);
  OV_GUEST(input_sink, 2, (uint32_t)code, ch);
}
