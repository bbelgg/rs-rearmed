// The game's own buttons, those of its console controllers, for a mod that reads a controller, a pedal or a remote
// control, and for one that listens to them. Each screen does with a button what it did on a console: Start pauses a
// song, L2 and R2 go from group to group in a song list, and so on.
//
//   static int on_button(const rc_button_event *e, void *user) {
//     if (e->button != RC_BUTTON_L3) return 0;
//     if (e->down && !e->repeat) fprintf(stderr, "[my mod] L3\n");
//     return 1;  // the mod's: the game doesn't get it
//   }
//   __attribute__((constructor)) static void init(void) { rc_button_on(on_button, NULL); }
//
// A mod that only listens needs no controller of its own to read: another mod sends the buttons, and two that read the
// same controller would press everything twice.
//
// These are not keys: no hotkey (rc_keys.h) goes off by one. While the mods' settings page is open they work the page.
// In Learn & Play the keyboard's F1 to F10 press L1 to R3 too once a mod asks for the buttons, but as keys: no listener
// hears them.
#ifndef RC_BUTTON_H
#define RC_BUTTON_H

#include <stdint.h>

enum {
  RC_BUTTON_UP, RC_BUTTON_DOWN, RC_BUTTON_LEFT, RC_BUTTON_RIGHT,
  RC_BUTTON_CONFIRM,  // Cross, A: select
  RC_BUTTON_BACK,     // Circle, B
  RC_BUTTON_WEST,     // Square, X: a song list's search, Skip Tuner, Riff Repeater
  RC_BUTTON_NORTH,    // Triangle, Y: favourite
  RC_BUTTON_L1, RC_BUTTON_R1, RC_BUTTON_L2, RC_BUTTON_R2,
  RC_BUTTON_L3,       // nothing in the game
  RC_BUTTON_R3,       // reverses a song list
  RC_BUTTON_START,    // Options, Menu: pauses a song (it doesn't go on with it: Back does), Tools in the menus
  RC_BUTTON_VIEW,     // Create, View: Path/Input
  // no controller's, but the game has them for its lists and its tones
  RC_BUTTON_PAGE_UP, RC_BUTTON_PAGE_DOWN, RC_BUTTON_TOP, RC_BUTTON_BOTTOM,
  RC_BUTTON_TONE_1, RC_BUTTON_TONE_2, RC_BUTTON_TONE_3, RC_BUTTON_TONE_4,
  RC_BUTTON_COUNT
};
// The key code a hook on input_sink sees for a button. A few of Apple's keys have such codes too (Spotlight's is 0x81):
// the app keeps those from the game and from the hooks.
#define RC_BUTTON_KEY(button) (0x80 + (button))

typedef struct rc_button_event {
  uint32_t size;   // of this struct in the app: a later one has more at its end
  int32_t button;  // RC_BUTTON_
  int32_t down;    // 1 pressed (again when it is sent again while held), 0 let go
  uint32_t held;   // every button held now, this one too: 1 << RC_BUTTON_
  int32_t repeat;  // 1: pressed again while held, not a first press
} rc_button_event;
// 1: the button was the mod's, and neither the game nor a later listener gets it; asked at its first press, and it
// stays so until it is let go. 0: it goes on.
typedef int (*rc_button_fn)(const rc_button_event *e, void *user);

// Has the game know the buttons. In the constructor of a mod that sends them: the game reads which button does what as
// it starts. 0, or -1 with a log line (not in this game or build, or too late).
int rc_button_init(void);
// Presses a button, or lets it go. The game gets it in its next frame, from whichever thread this is called; a press
// and its release reach it in two frames. The game repeats nothing: to go on through a list, press it again while it is
// held. While the game's window isn't in front a press is dropped, and what is held is let go as it leaves the front.
// 0, or -1: no such button, or no rc_button_init.
int rc_button_send(int button, int down);
// Calls fn on the game's thread for each button a mod sends, before the game gets it. In a mod's constructor; it does
// rc_button_init's work too. 0, or -1 with a log line (as there, or no room: 32).
int rc_button_on(rc_button_fn fn, void *user);

#endif
