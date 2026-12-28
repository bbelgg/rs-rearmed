// Hotkeys for a mod: a key, with or without modifiers, that calls the mod instead of the game. Two mods, or two
// features of one, that ask for the same key are named in the log (the first that takes it has it).
//
//   static int toggle(const rc_key_event *e, void *user) { if (e->down) on = !on; return 1; }
//   rc_key_on("ctrl+F5", toggle, NULL);
//
// Not called while the player types: in a text entry dialog, and in a song list from the moment its search may be open
// until Escape or another screen. RS Re-ARMed's own keys (F11, Alt+Return: full screen) never get here.
#ifndef RC_KEYS_H
#define RC_KEYS_H

#include <stdint.h>

enum { RC_KEY_SHIFT = 1, RC_KEY_CTRL = 2 };
typedef struct rc_key_event {
  uint32_t size;  // of this struct in the app: a later one has more at its end
  int32_t code;   // a macOS virtual key code (kVK_), on Linux too
  int32_t down;   // 1 pressed (again while it is held), 0 let go
  uint32_t mods;  // RC_KEY_ bits
} rc_key_event;
// 1: the key was the mod's, and the game doesn't get it (nor its repeats, nor its release); 0: the game gets it too
typedef int (*rc_key_fn)(const rc_key_event *e, void *user);

// Calls fn on the game's thread for `key`: "F5", "ctrl+K", "ctrl+shift+LEFT"; with exactly these modifiers. NULL: every
// key, whatever is held with it. The names: A to Z, 0 to 9, F1 to F20, UP DOWN LEFT RIGHT HOME END PAGEUP PAGEDOWN
// INSERT DELETE BACKSPACE RETURN TAB SPACE ESCAPE, - = [ ] ; ' \ , . / `, NUM0 to NUM9, NUM+ NUM- NUM* NUM/ NUM. ; in any
// case, and Windows' names too ("VK_NEXT"). 0, or -1 with a log line (no such key, no room: 128).
int rc_key_on(const char *key, rc_key_fn fn, void *user);
// The key code of a name without modifiers, -1 for none
int rc_key_code(const char *name);
// 1 while the player may be typing (see above)
int rc_key_typing(void);
// Presses a key in the game and lets it go, on the game's thread; ch is the character it types, 0 for none
void rc_key_send(int code, uint16_t ch);

#endif
