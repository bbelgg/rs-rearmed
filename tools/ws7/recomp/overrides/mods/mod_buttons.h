// The controller buttons for the mods (mod_buttons.c), what the keys (mod_keys.c) ask of them.
#ifndef MOD_BUTTONS_H
#define MOD_BUTTONS_H
// RC_BUTTON_ of a key code input_sink got, or -1: a key's. (This is also what links mod_buttons.c into the app from its
// library: the rest of it only mods call.)
int rs_button_of(int key);
#endif
