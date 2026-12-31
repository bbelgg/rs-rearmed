// The editions' face where their window is SDL's (linux/lp/lp_window.c, linux/src/shell.c): the touch screen, the key
// bar and Android's keyboard as SDL's own mouse, wheel and key events, so the two shells take them as they take a
// desktop's and need nothing of their own for it.
#include "rs_android.h"
#include "rs_android_typing.h"
#include "rsl_sdl.h"

static SDL_WindowID window(float *px) {  // the window, and its pixels per point
  int n = 0;
  SDL_Window **w = SDL_GetWindows(&n);
  SDL_WindowID id = w && n ? SDL_GetWindowID(w[0]) : 0;
  *px = id ? SDL_GetWindowPixelDensity(w[0]) : 1;
  if (*px <= 0) *px = 1;
  SDL_free(w);
  return id;
}

static float g_x, g_y;
void rs_android_face_mouse(float x, float y) {
  float d;
  SDL_Event e = {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .timestamp = SDL_GetTicksNS(), .windowID = window(&d)}};
  e.motion.x = x / d, e.motion.y = y / d, e.motion.xrel = e.motion.x - g_x, e.motion.yrel = e.motion.y - g_y;
  g_x = e.motion.x, g_y = e.motion.y;
  SDL_PushEvent(&e);
}
void rs_android_face_button(int button, int down) {
  float d;
  SDL_Event e = {.button = {.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP,
                            .timestamp = SDL_GetTicksNS(),
                            .windowID = window(&d),
                            .button = (Uint8)(button ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT),
                            .down = down != 0,
                            .clicks = 1,
                            .x = g_x,
                            .y = g_y}};
  SDL_PushEvent(&e);
}
void rs_android_face_wheel(int steps) {
  float d;
  SDL_Event e = {.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .timestamp = SDL_GetTicksNS(), .windowID = window(&d),
                           .y = (float)steps, .integer_y = steps, .mouse_x = g_x, .mouse_y = g_y}};
  SDL_PushEvent(&e);
}
// (CH says whether a typed character is a shifted one: the shells take the character from the key and Shift)
void rs_android_face_key(int mac, int down, uint32_t ch) {
  float d;
  int sc = SDL_SCANCODE_UNKNOWN;
  for (int s = 1; s < SDL_SCANCODE_COUNT && !sc; s++)
    if (rsl_mac_keycode((SDL_Scancode)s) == mac || rsl_mac_modifier_keycode((SDL_Scancode)s) == mac) sc = s;
  if (!sc) return;
  SDL_Keymod shift = ch > ' ' && ch < 0x7f && SDL_GetKeyFromScancode((SDL_Scancode)sc, SDL_KMOD_NONE, false) != ch
                         ? SDL_KMOD_LSHIFT
                         : SDL_KMOD_NONE;
  SDL_Event e = {.key = {.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP,
                         .timestamp = SDL_GetTicksNS(),
                         .windowID = window(&d),
                         .which = RS_OUR_KEYBOARD,
                         .scancode = (SDL_Scancode)sc,
                         .key = SDL_GetKeyFromScancode((SDL_Scancode)sc, shift, true),
                         .mod = shift,
                         .down = down != 0}};
  SDL_PushEvent(&e);
}
void rs_android_face_background(int on) {
  float d;
  SDL_Event e = {.window = {.type = on ? SDL_EVENT_WINDOW_FOCUS_LOST : SDL_EVENT_WINDOW_FOCUS_GAINED,
                            .timestamp = SDL_GetTicksNS(),
                            .windowID = window(&d)}};
  SDL_PushEvent(&e);
}
