// What of a typed character goes to the game, and how often (android/app/rs_android_typing.h), anywhere: check.sh
#include <stdio.h>

#include "rs_android_typing.h"

static int g_bad;
static void want(const char *what, int got, int is) {
  if (got != is) g_bad++;
  printf("%s %s\n", got == is ? "ok  " : "FAIL", what);
}

int main(void) {
  // the on-screen keyboard's: SDL makes the key (keyboard 0) beside the text
  want("a letter's key is dropped, as its text is typed",
       rs_typing_key(0, SDL_SCANCODE_A, 'a', 0, 1, 0), RS_TYPING_DROP);
  want("Shift's too, which SDL presses for a capital",
       rs_typing_key(0, SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, 0, 1, 0), RS_TYPING_DROP);
  want("Backspace is typed", rs_typing_key(0, SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE, 0, 1, 0), RS_TYPING_BACKSPACE);
  want("Return is the game's", rs_typing_key(0, SDL_SCANCODE_RETURN, SDLK_RETURN, 0, 1, 0), RS_TYPING_GAME);
  // what the app types itself for the text comes by as well
  want("the letter typed for the text is the game's",
       rs_typing_key(RS_OUR_KEYBOARD, SDL_SCANCODE_A, 'a', 0, 1, 0), RS_TYPING_GAME);
  want("and the Backspace",
       rs_typing_key(RS_OUR_KEYBOARD, SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE, 0, 1, 0), RS_TYPING_GAME);
  // a real keyboard's
  want("a letter's key is dropped while a text is typed",
       rs_typing_key(1, SDL_SCANCODE_A, 'a', 0, 1, 0), RS_TYPING_DROP);
  want("a space's too", rs_typing_key(1, SDL_SCANCODE_SPACE, SDLK_SPACE, 0, 1, 0), RS_TYPING_DROP);
  want("and one with AltGr, whose text is another character",
       rs_typing_key(1, SDL_SCANCODE_Q, 'q', SDL_KMOD_RALT, 1, 0), RS_TYPING_DROP);
  want("its Shift is the game's, the song search's key",
       rs_typing_key(1, SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, 0, 1, 0), RS_TYPING_GAME);
  want("but not in a name, where a capital brings its own",
       rs_typing_key(1, SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, 0, 1, 1), RS_TYPING_DROP);
  want("which is the game's",
       rs_typing_key(RS_OUR_KEYBOARD, SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, 0, 1, 1), RS_TYPING_GAME);
  want("else it is the game's", rs_typing_key(1, SDL_SCANCODE_A, 'a', 0, 0, 0), RS_TYPING_GAME);
  want("as one with Control is", rs_typing_key(1, SDL_SCANCODE_A, 'a', SDL_KMOD_LCTRL, 1, 0), RS_TYPING_GAME);
  want("Backspace is the game's", rs_typing_key(1, SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE, 0, 1, 0), RS_TYPING_GAME);
  want("Return too", rs_typing_key(1, SDL_SCANCODE_RETURN, SDLK_RETURN, 0, 1, 0), RS_TYPING_GAME);
  want("Escape too", rs_typing_key(1, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, 0, 1, 0), RS_TYPING_GAME);
  want("and an arrow", rs_typing_key(1, SDL_SCANCODE_LEFT, SDLK_LEFT, 0, 1, 0), RS_TYPING_GAME);
  want("and Android's back button", rs_typing_key(1, SDL_SCANCODE_AC_BACK, SDLK_AC_BACK, 0, 1, 0), RS_TYPING_GAME);
  int shifted = 0;
  for (uint32_t c = 0; c < 0x180; c++) shifted += rs_typing_shifted(c);
  want("a US keyboard has 47 characters with Shift", shifted, 47);
  want("a capital is one", rs_typing_shifted('G'), 1);
  want("a digit isn't", rs_typing_shifted('4'), 0);
  printf(g_bad ? "%d FAILED\n" : "all passed\n", g_bad);
  return g_bad != 0;
}
