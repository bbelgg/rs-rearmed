// A mod's settings in the game. Every mod's are on one page, MOD SETTINGS, which the player opens from the game's Adv
// Display Settings or with Control+O, and changes with the arrow keys. RS Re-ARMed draws the page, keeps what was chosen
// (settings.txt in the mod's own folder, rc_mod_dir) and tells the mod when it changes.
//
//   static void loft(int value, void *user) { hide_loft = value; }
//   static const rc_setting s = {.size = sizeof s, .page = "MY MOD", .id = "hide_loft", .label = "HIDE THE VENUE",
//                                .help = "Black behind the highway, for a stream.", .changed = loft};
//   int h = rc_setting_add(&s);   hide_loft = rc_setting_get(h);
#ifndef RC_SETTINGS_H
#define RC_SETTINGS_H

#include <stdint.h>

typedef struct rc_setting {
  uint32_t size;       // sizeof(rc_setting)
  const char *page;    // the heading it is under: the mod's name as players know it
  const char *id;      // its name in settings.txt: letters, digits, - _ and .
  const char *label;
  const char *help;    // what it does, one short sentence; or NULL
  const char *const *choices;  // the texts it can be, ended by NULL; NULL: OFF and ON
  int32_t value;       // the default, a place in choices
  void (*changed)(int value, void *user);  // the player's change, on the game's thread; or NULL
  void *user;
} rc_setting;

// Adds a setting; the texts are copied. Its handle, or -1 with a log line (something missing, an id
// the mod has added already, no room: 256, 16 choices).
int rc_setting_add(const rc_setting *s);
// Its value now: what was kept, else the default. -1 for no such handle
int rc_setting_get(int handle);
// Sets and keeps it, without calling changed. 0, or -1
int rc_setting_set(int handle, int value);
// Opens the page, on the game's thread; 0, or -1 (no setting to show)
int rc_settings_open(void);

#endif
