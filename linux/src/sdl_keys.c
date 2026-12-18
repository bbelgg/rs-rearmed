// The keys as a Mac has them, for the games' key tables (rsl_sdl.h): SDL's scancodes as macOS virtual key codes, and
// the characters Cocoa would report. Moved here from shell.c, unchanged, for Learn & Play's window too.
#include "rsl_sdl.h"

// SDL's scancodes (the key's place) as macOS virtual key codes, which the game's key table is indexed by
int rsl_mac_keycode(SDL_Scancode sc) {
  static const struct {
    SDL_Scancode sc;
    int mac;
  } k[] = {
      {SDL_SCANCODE_A, 0x00}, {SDL_SCANCODE_S, 0x01}, {SDL_SCANCODE_D, 0x02}, {SDL_SCANCODE_F, 0x03},
      {SDL_SCANCODE_H, 0x04}, {SDL_SCANCODE_G, 0x05}, {SDL_SCANCODE_Z, 0x06}, {SDL_SCANCODE_X, 0x07},
      {SDL_SCANCODE_C, 0x08}, {SDL_SCANCODE_V, 0x09}, {SDL_SCANCODE_B, 0x0b}, {SDL_SCANCODE_Q, 0x0c},
      {SDL_SCANCODE_W, 0x0d}, {SDL_SCANCODE_E, 0x0e}, {SDL_SCANCODE_R, 0x0f}, {SDL_SCANCODE_Y, 0x10},
      {SDL_SCANCODE_T, 0x11}, {SDL_SCANCODE_1, 0x12}, {SDL_SCANCODE_2, 0x13}, {SDL_SCANCODE_3, 0x14},
      {SDL_SCANCODE_4, 0x15}, {SDL_SCANCODE_6, 0x16}, {SDL_SCANCODE_5, 0x17}, {SDL_SCANCODE_EQUALS, 0x18},
      {SDL_SCANCODE_9, 0x19}, {SDL_SCANCODE_7, 0x1a}, {SDL_SCANCODE_MINUS, 0x1b}, {SDL_SCANCODE_8, 0x1c},
      {SDL_SCANCODE_0, 0x1d}, {SDL_SCANCODE_RIGHTBRACKET, 0x1e}, {SDL_SCANCODE_O, 0x1f}, {SDL_SCANCODE_U, 0x20},
      {SDL_SCANCODE_LEFTBRACKET, 0x21}, {SDL_SCANCODE_I, 0x22}, {SDL_SCANCODE_P, 0x23}, {SDL_SCANCODE_RETURN, 0x24},
      {SDL_SCANCODE_L, 0x25}, {SDL_SCANCODE_J, 0x26}, {SDL_SCANCODE_APOSTROPHE, 0x27}, {SDL_SCANCODE_K, 0x28},
      {SDL_SCANCODE_SEMICOLON, 0x29}, {SDL_SCANCODE_BACKSLASH, 0x2a}, {SDL_SCANCODE_COMMA, 0x2b},
      {SDL_SCANCODE_SLASH, 0x2c}, {SDL_SCANCODE_N, 0x2d}, {SDL_SCANCODE_M, 0x2e}, {SDL_SCANCODE_PERIOD, 0x2f},
      {SDL_SCANCODE_TAB, 0x30}, {SDL_SCANCODE_SPACE, 0x31}, {SDL_SCANCODE_GRAVE, 0x32}, {SDL_SCANCODE_BACKSPACE, 0x33},
      {SDL_SCANCODE_ESCAPE, 0x35}, {SDL_SCANCODE_KP_PERIOD, 0x41}, {SDL_SCANCODE_KP_MULTIPLY, 0x43},
      {SDL_SCANCODE_KP_PLUS, 0x45}, {SDL_SCANCODE_KP_DIVIDE, 0x4b}, {SDL_SCANCODE_KP_ENTER, 0x4c},
      {SDL_SCANCODE_KP_MINUS, 0x4e}, {SDL_SCANCODE_KP_EQUALS, 0x51}, {SDL_SCANCODE_KP_0, 0x52},
      {SDL_SCANCODE_KP_1, 0x53}, {SDL_SCANCODE_KP_2, 0x54}, {SDL_SCANCODE_KP_3, 0x55}, {SDL_SCANCODE_KP_4, 0x56},
      {SDL_SCANCODE_KP_5, 0x57}, {SDL_SCANCODE_KP_6, 0x58}, {SDL_SCANCODE_KP_7, 0x59}, {SDL_SCANCODE_KP_8, 0x5b},
      {SDL_SCANCODE_KP_9, 0x5c}, {SDL_SCANCODE_F5, 0x60}, {SDL_SCANCODE_F6, 0x61}, {SDL_SCANCODE_F7, 0x62},
      {SDL_SCANCODE_F3, 0x63}, {SDL_SCANCODE_F8, 0x64}, {SDL_SCANCODE_F9, 0x65}, {SDL_SCANCODE_F11, 0x67},
      {SDL_SCANCODE_F10, 0x6d}, {SDL_SCANCODE_F12, 0x6f}, {SDL_SCANCODE_HOME, 0x73}, {SDL_SCANCODE_PAGEUP, 0x74},
      {SDL_SCANCODE_DELETE, 0x75}, {SDL_SCANCODE_F4, 0x76}, {SDL_SCANCODE_END, 0x77}, {SDL_SCANCODE_F2, 0x78},
      {SDL_SCANCODE_PAGEDOWN, 0x79}, {SDL_SCANCODE_F1, 0x7a}, {SDL_SCANCODE_LEFT, 0x7b}, {SDL_SCANCODE_RIGHT, 0x7c},
      {SDL_SCANCODE_DOWN, 0x7d}, {SDL_SCANCODE_UP, 0x7e},
      // (a PC keyboard's Insert is the Mac's Help, its Num Lock the keypad's Clear: as a Mac has them)
      {SDL_SCANCODE_INSERT, 0x72}, {SDL_SCANCODE_NUMLOCKCLEAR, 0x47}, {SDL_SCANCODE_F13, 0x69},
      {SDL_SCANCODE_F14, 0x6b}, {SDL_SCANCODE_F15, 0x71}, {SDL_SCANCODE_F16, 0x6a}, {SDL_SCANCODE_F17, 0x40},
      {SDL_SCANCODE_F18, 0x4f}, {SDL_SCANCODE_F19, 0x50}, {SDL_SCANCODE_F20, 0x5a},
  };
  for (size_t i = 0; i < sizeof k / sizeof *k; i++)
    if (k[i].sc == sc) return k[i].mac;
  return -1;
}

// The character Cocoa reports for a key (NSEvent's characters): what was typed, or for a key that types nothing
// one of Cocoa's own code points (the arrows and function keys from 0xF700).
int rsl_cocoa_character(SDL_Scancode sc, SDL_Keymod mod) {
  switch (sc) {
    case SDL_SCANCODE_UP: return 0xf700;
    case SDL_SCANCODE_DOWN: return 0xf701;
    case SDL_SCANCODE_LEFT: return 0xf702;
    case SDL_SCANCODE_RIGHT: return 0xf703;
    case SDL_SCANCODE_DELETE: return 0xf728;
    case SDL_SCANCODE_HOME: return 0xf729;
    case SDL_SCANCODE_END: return 0xf72b;
    case SDL_SCANCODE_PAGEUP: return 0xf72c;
    case SDL_SCANCODE_PAGEDOWN: return 0xf72d;
    case SDL_SCANCODE_RETURN: return 0x0d;
    case SDL_SCANCODE_KP_ENTER: return 0x03;
    case SDL_SCANCODE_BACKSPACE: return 0x7f;
    case SDL_SCANCODE_TAB: return 0x09;
    case SDL_SCANCODE_ESCAPE: return 0x1b;
    case SDL_SCANCODE_INSERT: return 0xf746;        // (the Help key's)
    case SDL_SCANCODE_NUMLOCKCLEAR: return 0xf739;  // (Clear's)
    default: break;
  }
  if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return 0xf704 + (int)(sc - SDL_SCANCODE_F1);
  if (sc >= SDL_SCANCODE_F13 && sc <= SDL_SCANCODE_F20) return 0xf710 + (int)(sc - SDL_SCANCODE_F13);
  SDL_Keycode key = SDL_GetKeyFromScancode(sc, mod, false);
  return key >= 0x20 && key < 0x10000 && !(key & SDLK_SCANCODE_MASK) ? (int)key : 0;
}

// A modifier key's macOS key code (Control, Shift, Option, Command, Caps Lock; the Super key counts as Command), or -1.
int rsl_mac_modifier_keycode(SDL_Scancode sc) {
  switch (sc) {
    case SDL_SCANCODE_LCTRL: return 0x3b;
    case SDL_SCANCODE_RCTRL: return 0x3e;
    case SDL_SCANCODE_LSHIFT: return 0x38;
    case SDL_SCANCODE_RSHIFT: return 0x3c;
    case SDL_SCANCODE_LALT: return 0x3a;
    case SDL_SCANCODE_RALT: return 0x3d;
    case SDL_SCANCODE_LGUI: return 0x37;
    case SDL_SCANCODE_RGUI: return 0x36;
    case SDL_SCANCODE_CAPSLOCK: return 0x39;
    default: return -1;
  }
}
