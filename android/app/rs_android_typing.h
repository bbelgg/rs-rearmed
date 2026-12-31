// Which of SDL's key presses are the game's while a text is typed on Android (rs_android_event), apart from the app so
// that a PC can test it (test/typing_test.c). SDL tells of a character twice: as a key and as a text. The text is what
// is typed (type_key), as it has the keyboard's own layout; so its key goes to nobody, be it one SDL made for the
// on-screen keyboard's character (keyboard 0) or a real keyboard's own.
#ifndef RS_ANDROID_TYPING_H
#define RS_ANDROID_TYPING_H

#include <SDL3/SDL.h>
#include <string.h>

#define RS_OUR_KEYBOARD 0x5253  // the app's own presses (rs_android_face_key): the key bar's, and the typed text's

enum { RS_TYPING_GAME, RS_TYPING_DROP, RS_TYPING_BACKSPACE };

// A press on keyboard WHICH; TYPING: Android gives texts now; FIELD: into a dialog's field, where a typed character
// brings its own Shift. RS_TYPING_GAME: the key as it is
static inline int rs_typing_key(SDL_KeyboardID which, SDL_Scancode code, SDL_Keycode key, SDL_Keymod mod, int typing,
                                int field) {
  if (which == RS_OUR_KEYBOARD) return RS_TYPING_GAME;
  if (which == 0) {
    if (code == SDL_SCANCODE_BACKSPACE) return RS_TYPING_BACKSPACE;  // (it has no text)
    return code == SDL_SCANCODE_RETURN ? RS_TYPING_GAME : RS_TYPING_DROP;
  }
  if (typing && field && (code == SDL_SCANCODE_LSHIFT || code == SDL_SCANCODE_RSHIFT)) return RS_TYPING_DROP;
  // (with Control there is no text: SDL's isTextInputEvent. Return, Tab, Escape and the arrows have none either)
  return typing && key >= ' ' && key < 0x7f && !(mod & SDL_KMOD_CTRL) ? RS_TYPING_DROP : RS_TYPING_GAME;
}

// Whether C, a character of a US keyboard, is typed with Shift
static inline int rs_typing_shifted(uint32_t c) {
  return (c >= 'A' && c <= 'Z') || (c && c < 0x80 && strchr("!@#$%^&*()_+{}|:\"<>?~", (int)c));
}
#endif
