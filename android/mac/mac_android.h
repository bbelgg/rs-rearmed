// What the Mac game's part of the Android app (mac_android.c) does for the program's own start and window
// (linux/src/main.c, shell.c), where a phone is not a PC.
#ifndef MAC_ANDROID_H
#define MAC_ANDROID_H

#include <SDL3/SDL.h>

// The game's image and its folder, in the app's; before them the settings, Rocksmith.ini and the saves' account
void rs_mac_start(const char **image, const char **game);

// The window made: W x H, the size the game draws at; the shared app started
void rs_mac_window(SDL_Window *window, SDL_GLContext context, int *w, int *h);
void rs_mac_resized(void);
int rs_mac_frame_begin(
    void);  // before the game draws. 1: the app was in the background, and the window has a new surface
void rs_mac_frame_end(int last);  // its picture on the screen. LAST: the game has ended
void rs_mac_mouse(float x, float y, double *gx, double *gy);
#endif
