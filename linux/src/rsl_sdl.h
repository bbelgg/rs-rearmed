// What the Linux programs' SDL 3 windows share: the Mac game's shell (shell.c) and Learn & Play's window
// (linux/lp/lp_window.c). The keys as a Mac has them (sdl_keys.c), the window's screen, its OpenGL context's
// attributes, the display's refresh and a frame saved as a picture (sdl_screen.c), and a frame shown, with the wait for
// the screen (frame_wait.c).
#ifndef RSL_SDL_H
#define RSL_SDL_H

#include <SDL3/SDL.h>
#include <stdint.h>

// The prefix of these files' log lines: "[rs-rearmed]" in the Mac game's program, "lp:" in Learn & Play's.
extern const char *rsl_sdl_tag;

// --- keys (sdl_keys.c) ---
// SDL's scancode (the key's place) as a macOS virtual key code, which the games' key tables are indexed by; -1 none.
int rsl_mac_keycode(SDL_Scancode sc);
// The character Cocoa reports for a key (NSEvent's characters): what was typed, or for a key that types nothing one
// of Cocoa's own code points (the arrows and function keys from 0xF700); 0 none.
int rsl_cocoa_character(SDL_Scancode sc, SDL_Keymod mod);
// A modifier key's macOS key code (Control, Shift, Option, Command, Caps Lock; the Super key counts as Command), or -1.
int rsl_mac_modifier_keycode(SDL_Scancode sc);

// --- the window (sdl_screen.c) ---
// RS_METAL_RETINA=1 (Adv Display Settings' Full Resolution): the window's surface has every pixel of a scaled desktop.
int rsl_full_resolution(void);
// The window to the screen a mod asked for (rs_window_screen), when it is made; and on Wayland, to that screen's
// corner just before it first goes full screen (rsl_place_full). rsl_screen_placed: full screen the desktop chose
// was the first, so nothing is left to place.
void rsl_place_window(SDL_Window *window);
void rsl_place_full(SDL_Window *window);
void rsl_screen_placed(void);
// SDL's display for a point of the desktop, as rs_window_screen has it (its bounds in *r, the point in SDL's units
// in *px, *py); 0 if no display has it.
SDL_DisplayID rsl_screen_at(int x, int y, SDL_Rect *r, int *px, int *py);
// Whether a mod asked for a screen, and its point (rs_window_screen); 0 if none did.
int rsl_screen_asked(int *x, int *y);
// The refresh rate of the display the window is on; 60 where it is not told.
double rsl_display_refresh(SDL_Window *window);
// The OpenGL context the games draw with, asked of SDL before the window is made: Apple's legacy context is a
// compatibility one, RGBA8 with depth 24 and stencil 8, double-buffered.
void rsl_gl_attributes(void);
// Which graphics card and driver draw the game, and through which window system, logged once the context is current.
void rsl_log_graphics(void);
// The window's framebuffer 0 as it is, saved to PATH as a PPM picture.
void rsl_save_picture(SDL_Window *window, const char *path);

// --- a frame shown, and the wait for the screen (frame_wait.c) ---
// The window's frame shown (the swap, and low-latency presentation), and with VSYNC the wait for the screen, PERIOD_NS a
// refresh: before the game begins its next frame, so that it reads its keys and its clock after the wait, and until one
// finished picture at most waits for the screen; with low-latency presentation none; and one more where frames come
// late. RS_WAIT_FIRST=0: the wait and the queue as the driver and SDL have them.
void rsl_show_frame(SDL_Window *window, int vsync, uint64_t period_ns);
// The rule for that: how many pictures more than ASKED wait, where MOST can. A call a frame with the times it began, was
// drawn and was over with its wait, and a refresh's, all in ns. A rule begins as {0}.
typedef struct {
  int more, late, bad;           // the answer; the frames late in this second; whether the second before had too many
  int64_t last, left, longest;   // the last frame's end, what is left of the second, the game's part of its longest frame
  int64_t since, until, hold;    // the last change, no change back before, the next one's length
} rsl_queue_rule;
int rsl_more_waits(rsl_queue_rule *rule, int asked, int most, int64_t begun, int64_t drawn, int64_t now, int64_t period);

#endif
