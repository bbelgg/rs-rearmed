// The game's controller buttons for the mods (runtime/rc_button.h). One source for every edition, built as a mod is.
// Nothing is hooked, and no file edited, before a mod asks.
//
// Both games kept the console's layout. manifests/ui_inputmap.database.json gives each controller button a key (Cross
// Return, Circle Escape, the rest F1 to F10), and ui_inputactions.database.json lists the keys and buttons that do each
// thing. But neither game takes the controller's names in those lists. The keyboard's KeyF1 to KeyF10 have the same
// keys, and no list has them, so an edit puts them beside the controller's.
//
// A button goes in as a key with a code of its own (RC_BUTTON_KEY). The Mac game looks its codes up in a table with room
// for them, filled here. Learn & Play's are in win-x86/shims/win32_input.c (mac_keys). Apple's keyboards have a few keys
// with such codes (Spotlight, brightness): rsp_shell.m and w32_input_key leave those out.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_asset_help.h"
#include "rc_button.h"
#include "rc_game.h"
#include "rc_mod.h"
#include "rc_who.h"
#include "rs_mod_time.h"
#include "mod_buttons.h"
#include "mod_settings.h"

#define N RC_BUTTON_COUNT
// The key the game knows a button by (Windows' codes, which the Mac game's table gives too), and the character typed
static const struct { uint8_t vk, ch; } KEY[N] = {
    [RC_BUTTON_UP] = {38}, [RC_BUTTON_DOWN] = {40}, [RC_BUTTON_LEFT] = {37}, [RC_BUTTON_RIGHT] = {39},
    [RC_BUTTON_CONFIRM] = {13, '\r'}, [RC_BUTTON_BACK] = {27, 27}, [RC_BUTTON_WEST] = {119}, [RC_BUTTON_NORTH] = {118},
    [RC_BUTTON_L1] = {112}, [RC_BUTTON_R1] = {114}, [RC_BUTTON_L2] = {113}, [RC_BUTTON_R2] = {115},
    [RC_BUTTON_L3] = {120}, [RC_BUTTON_R3] = {121}, [RC_BUTTON_START] = {116}, [RC_BUTTON_VIEW] = {117},
    [RC_BUTTON_PAGE_UP] = {33}, [RC_BUTTON_PAGE_DOWN] = {34}, [RC_BUTTON_TOP] = {36}, [RC_BUTTON_BOTTOM] = {35},
    [RC_BUTTON_TONE_1] = {'1', '1'}, [RC_BUTTON_TONE_2] = {'2', '2'}, [RC_BUTTON_TONE_3] = {'3', '3'},
    [RC_BUTTON_TONE_4] = {'4', '4'},
};

// --- the lists of what each button does ------------------------------------------------------------------------------
static const char *const NAMES[][2] = {
    {"\"ButtonL\"", "\"KeyF1\""}, {"\"ButtonTriggerL\"", "\"KeyF2\""}, {"\"ButtonR\"", "\"KeyF3\""},
    {"\"ButtonTriggerR\"", "\"KeyF4\""}, {"\"ButtonStart\"", "\"KeyF5\""}, {"\"ButtonSelect\"", "\"KeyF6\""},
    {"\"ButtonUp\"", "\"KeyF7\""}, {"\"ButtonLeft\"", "\"KeyF8\""}, {"\"ButtonHatL\"", "\"KeyF9\""},
    {"\"ButtonHatR\"", "\"KeyF10\""},
};
// Lists that lack the button their consoles' have
static const struct { const char *list, *key; } MORE[] = {
    {"Static/UI/InputActionMap/InputChangeInstrumentPath/MacOS", "\"KeyF3\""},  // Switch Path: R1
    {"Static/UI/InputActionMap/InputChangeInstrumentPath/Win32", "\"KeyF3\""},
    {"Static/UI/InputActionMap/InputRestoreDefaults/MacOS", "\"KeyF7\""},  // Restore gain: Triangle, as Win32's has it
};
enum { NMORE = sizeof MORE / sizeof *MORE };

static int has(const char *list, size_t n, const char *name) {
  const size_t k = strlen(name);
  for (size_t i = 0; i + k <= n; i++) if (!memcmp(list + i, name, k)) return 1;
  return 0;
}

// Each list for the Mac and for Windows gets the keys at its end: the prompts show the first
static int edit_actions(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  (void)user;
  const char *t = (const char *)in, *more[NMORE];
  size_t len;
  for (size_t k = 0; k < NMORE; k++) more[k] = rc_json_find(t, n, MORE[k].list, &len);
  int lists = 0;
  for (size_t i = 0; i < n; i++) lists += t[i] == '[';
  char *o = malloc(n + (size_t)lists * 96 + 1);  // (all ten keys, with ", " before each, are 91 characters)
  size_t w = 0, from = 0;
  int added = 0;
  for (size_t i = 0; o && i < n;) {
    if (t[i] != '"') { i++; continue; }
    const size_t name = i;
    if (!(i = rc_json_string_(t, n, i))) break;
    if (i - name != 7 || (memcmp(t + name, "\"MacOS\"", 7) && memcmp(t + name, "\"Win32\"", 7))) continue;
    size_t at = rc_json_space_(t, n, i);
    if (at >= n || t[at] != ':') continue;
    at = rc_json_space_(t, n, at + 1);
    const size_t end = at < n && t[at] == '[' ? rc_json_value_(t, n, at) : 0;
    if (!end) continue;
    const char *list = t + at;
    const size_t size = end - at;
    size_t last = end - 1;  // the ']', then back over the space before it
    while (last > at + 1 && strchr(" \t\r\n", t[last - 1])) last--;
    int empty = last == at + 1;
    memcpy(o + w, t + from, last - from), w += last - from, from = last;
    uint32_t put = 0;
    for (size_t k = 0; k < sizeof NAMES / sizeof *NAMES; k++) {
      int want = has(list, size, NAMES[k][0]);
      for (size_t m = 0; m < NMORE; m++) want |= more[m] == list && !strcmp(MORE[m].key, NAMES[k][1]);
      if (!want || has(list, size, NAMES[k][1])) continue;
      w += (size_t)sprintf(o + w, "%s%s", empty ? "" : ", ", NAMES[k][1]);
      empty = 0, put |= 1u << k;
    }
    added += put != 0;
    i = end;
  }
  if (!o || !added) {
    free(o);
    return -1;
  }
  memcpy(o + w, t + from, n - from), w += n - from;
  rc_asset_set(out, o, w);
  free(o);
  return 1;
}

// --- sending ---------------------------------------------------------------------------------------------------------
#define MAX_ON 32
static struct { rc_button_fn fn; void *user; } g_on[MAX_ON];
static int g_non, g_ready;  // 1 the game knows the buttons, -1 it can't

#define NQ 256
static struct { int8_t button, down; } g_q[NQ];
static unsigned g_head, g_tail;
static int g_away, g_let_go;  // the window isn't in front; everything held is to be let go
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

// Whose a button is from its press to its release, as a key's (mod_keys.c). The game's thread's alone
enum { UP, GAMES, MODS, PAGES };
static uint8_t g_whose[N];
static int g_heard[N];  // how many listeners heard the press: they hear the rest too
static uint32_t g_held;

int rs_button_of(int key) { return key >= RC_BUTTON_KEY(0) && key < RC_BUTTON_KEY(N) ? key - RC_BUTTON_KEY(0) : -1; }

void rs_button_to_game(int b, int down) {
  if (rc_guest_ptr_size == 8) {  // the Mac game's table, which it fills as it starts
    uint64_t at = RC_ADDR(scaleform_keycode_table);
    volatile uint32_t *t = at ? (volatile uint32_t *)(uintptr_t)RC_A(at) : NULL;
    if (t && !t[RC_BUTTON_KEY(b)]) t[RC_BUTTON_KEY(b)] = KEY[b].vk;
  }
  OV_GUEST(input_sink, down ? 1 : 2, (uint32_t)RC_BUTTON_KEY(b), KEY[b].ch);
}

static void to_page(int b) {
  static const struct { uint8_t button, key; } AS[] = {
      {RC_BUTTON_UP, 0x7e},    {RC_BUTTON_DOWN, 0x7d},    {RC_BUTTON_LEFT, 0x7b},
      {RC_BUTTON_RIGHT, 0x7c}, {RC_BUTTON_CONFIRM, 0x24}, {RC_BUTTON_BACK, 0x35},
  };
  for (size_t k = 0; k < sizeof AS / sizeof *AS; k++)
    if (AS[k].button == b) rs_settings_key(&(rc_key_event){sizeof(rc_key_event), AS[k].key, 1, 0});
}

// The first `n` listeners, or until one takes it: how many heard it, and in *took whether the last did
static int tell(int b, int down, int repeat, int n, int *took) {
  rc_button_event e = {sizeof e, b, down, g_held, repeat};
  int k = 0, take = 0;
  while (k < n && !take) {
    RS_MOD_CALL(g_on[k].fn, take = g_on[k].fn(&e, g_on[k].user) != 0 && took);
    k++;
  }
  if (took) *took = take;
  return k;
}

static void press(int b) {
  const int was = g_whose[b], page = rs_settings_is_open();
  g_held |= 1u << b;
  // One held since before the page opened does nothing on it, and one of the page's nothing in the game once it closed
  if (page || was == PAGES) {
    if (page && (was == UP || was == PAGES)) to_page(b);
    if (was == UP) g_whose[b] = PAGES, g_heard[b] = 0;
    return;
  }
  if (was == UP) {
    int took = 0;
    g_heard[b] = tell(b, 1, 0, g_non, &took);
    g_whose[b] = took ? MODS : GAMES;
  } else {
    tell(b, 1, 1, g_heard[b], NULL);
  }
  if (g_whose[b] == GAMES) rs_button_to_game(b, 1);
}

static void let_go(int b) {
  const int was = g_whose[b];
  if (was == UP) return;
  g_held &= ~(1u << b);
  g_whose[b] = UP;
  tell(b, 0, 0, g_heard[b], NULL);
  if (was == GAMES) rs_button_to_game(b, 0);
}

static void on_frame(const rc_game_event *e, void *user) {
  (void)e, (void)user;
  pthread_mutex_lock(&g_lock);
  const int all = g_let_go;
  g_let_go = 0;
  // what a listener sends from here on is the next frame's
  int left = (int)((g_tail + NQ - g_head) % NQ);
  pthread_mutex_unlock(&g_lock);
  if (all) for (int b = 0; b < N; b++) let_go(b);
  uint32_t now = 0;  // pressed for the first time in this frame: let go in the next, or the game could miss it
  for (; left > 0; left--) {
    pthread_mutex_lock(&g_lock);
    const int any = !g_let_go && g_head != g_tail;
    const int b = any ? g_q[g_head].button : 0, down = any && g_q[g_head].down, wait = any && !down && now >> b & 1;
    if (any && !wait) g_head = (g_head + 1) % NQ;
    pthread_mutex_unlock(&g_lock);
    if (!any || wait) return;
    if (!down) {
      let_go(b);
      continue;
    }
    if (g_whose[b] == UP) now |= 1u << b;
    press(b);
  }
}

static int on_focus(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const int away = !(OV_I32(a) & 0xff);
  pthread_mutex_lock(&g_lock);
  if (away && !g_away) g_head = g_tail, g_let_go = 1;
  g_away = away;
  pthread_mutex_unlock(&g_lock);
  return 0;
}

// --- the calls -------------------------------------------------------------------------------------------------------
static int start(const char *who) {
  if (g_ready) return g_ready > 0 ? 0 : -1;
  g_ready = -1;
  if (rc_asset_edit("manifests/ui_inputactions.database.json", edit_actions, NULL) ||
      rc_hook_add_order("set_app_focus", on_focus, NULL, NULL, -100) || rc_game_on(RC_GAME_FRAME, on_frame, NULL)) {
    fprintf(stderr, "[rc] buttons, asked for by %s: this game or build gives mods none\n", who);
    return -1;
  }
  g_ready = 1;
  return 0;
}

int rc_button_init(void) { return start(RC_CALLER()); }

int rc_button_on(rc_button_fn fn, void *user) {
  const char *who = RC_CALLER();
  if (!fn || start(who)) return -1;
  if (g_non == MAX_ON) {
    fprintf(stderr, "[rc] buttons, asked for by %s: all %d places are taken\n", who, MAX_ON);
    return -1;
  }
  g_on[g_non].fn = fn, g_on[g_non++].user = user;
  return 0;
}

int rc_button_send(int button, int down) {
  if (button < 0 || button >= N || g_ready <= 0) return -1;
  pthread_mutex_lock(&g_lock);
  const unsigned next = (g_tail + 1) % NQ;
  if (g_away) {
    // let go already
  } else if (next != g_head) {
    g_q[g_tail].button = (int8_t)button, g_q[g_tail].down = down != 0;
    g_tail = next;
  } else {  // no frame for long: better all of it let go than one held for good
    g_head = g_tail, g_let_go = 1;
  }
  pthread_mutex_unlock(&g_lock);
  return 0;
}
