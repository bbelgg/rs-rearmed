// The window's screen, its OpenGL context, the display's refresh and a frame saved as a picture (rsl_sdl.h), for the
// Linux programs' SDL 3 windows: the Mac game's shell (shell.c) and Learn & Play's (linux/lp/lp_window.c). Moved here
// from shell.c, unchanged but for the prefix of the log lines, which is each program's own.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hdr.h"
#include "rsl.h"
#include "rsl_sdl.h"
#include "gl_pass.h"

const char *rsl_sdl_tag = "[rs-rearmed]";

// --- a frame as a picture, to see what was drawn where no one is looking ---
void rsl_save_picture(SDL_Window *window, const char *path) {
  void (*read_pixels)(int, int, int, int, unsigned, unsigned, void *) =
      (void (*)(int, int, int, int, unsigned, unsigned, void *))rsl_gl_proc("glReadPixels");
  void (*bind_framebuffer)(unsigned, unsigned) = (void (*)(unsigned, unsigned))rsl_gl_proc("glBindFramebuffer");
  void (*get_integer)(unsigned, int *) = (void (*)(unsigned, int *))rsl_gl_proc("glGetIntegerv");
  void (*pixel_store)(unsigned, int) = (void (*)(unsigned, int))rsl_gl_proc("glPixelStorei");
  int w = 0, h = 0, bound = 0, pack = 4, pbo = 0;
  SDL_GetWindowSizeInPixels(window, &w, &h);
  int wide = rsl_hdr_on() ? 2 : 1;  // (an HDR window's values, in 16 bits)
  unsigned char *rgb = w > 0 && h > 0 ? malloc((size_t)w * (size_t)h * 3 * (size_t)wide) : NULL;
  FILE *f = rgb ? fopen(path, "wb") : NULL;
  if (!read_pixels || !bind_framebuffer || !get_integer || !pixel_store || !f) {
    fprintf(stderr, "%s the frame could not be saved to %s\n", rsl_sdl_tag, path);
    if (f) fclose(f);
    free(rgb);
    return;
  }
  get_integer(0x8caa, &bound);  // GL_READ_FRAMEBUFFER_BINDING
  get_integer(0x0d05, &pack);   // GL_PACK_ALIGNMENT
  get_integer(0x88ed, &pbo);    // GL_PIXEL_PACK_BUFFER_BINDING
  void (*bind_buffer)(unsigned, unsigned) = (void (*)(unsigned, unsigned))rsl_gl_proc("glBindBuffer");
  if (pbo && bind_buffer) bind_buffer(0x88eb, 0);
  bind_framebuffer(0x8ca8, 0);  // the window's own
  pixel_store(0x0d05, 1);
  read_pixels(0, 0, w, h, 0x1907 /* GL_RGB */, wide == 2 ? 0x1403 /* GL_UNSIGNED_SHORT */ : 0x1401 /* GL_UNSIGNED_BYTE */, rgb);
  pixel_store(0x0d05, pack);
  bind_framebuffer(0x8ca8, (unsigned)bound);
  if (pbo && bind_buffer) bind_buffer(0x88eb, (unsigned)pbo);
  if (wide == 2) {  // (a PPM's 16 bits have the high byte first; its comment says what the values are)
    for (size_t k = 0; k < (size_t)w * (size_t)h * 3; k++) {
      unsigned char low = rgb[k * 2];
      rgb[k * 2] = rgb[k * 2 + 1], rgb[k * 2 + 1] = low;
    }
    char text[160];
    fprintf(f, "P6\n# %s\n%d %d\n65535\n", rsl_hdr_values(text, sizeof text), w, h);
  } else fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int y = h - 1; y >= 0; y--) fwrite(rgb + (size_t)y * (size_t)w * 3 * (size_t)wide, 3 * (size_t)wide, (size_t)w, f);  // OpenGL's rows start at the bottom
  fclose(f);
  free(rgb);
  fprintf(stderr, "%s frame saved: %s (%d x %d)\n", rsl_sdl_tag, path, w, h);
}

// RS_METAL_RETINA=1 (Adv Display Settings' Full Resolution), as the Mac's Full Retina: on a desktop scaled above 100%
// (a high-resolution screen at 150% or 200%), the window's surface has every pixel of the screen and the game renders
// at them. Off, as the original: the surface has the desktop's points, and the desktop enlarges the picture. The
// same either way on a desktop at 100%.
int rsl_full_resolution(void) {
  const char *e = getenv("RS_METAL_RETINA");
  return e && !strcmp(e, "1");
}

// The screen a mod asked for (rs_window_screen, rsl.h): a point of the desktop, taken until the window is made.
// screen_pending: on Wayland, until the window has first gone full screen.
static int screen_asked, screen_x, screen_y, window_made, screen_pending;

int rs_window_screen(int x, int y) {
  if (window_made) return 0;
  screen_asked = 1, screen_x = x, screen_y = y;
  return 1;
}

// The game's window to the front, for a mod (rc_game_to_front, overrides/mods/game_control.c): asked for on any thread.
// A Wayland compositor may only mark it as wanting attention.
static void raise_main(void *unused) {
  (void)unused;
  int n = 0;
  SDL_Window **all = SDL_GetWindows(&n);
  if (all && n && (SDL_GetWindowFlags(all[0]) & SDL_WINDOW_MINIMIZED)) SDL_RestoreWindow(all[0]);
  if (all && n) SDL_RaiseWindow(all[0]);
  SDL_free(all);
}
int rs_window_raise(void) { return SDL_RunOnMainThread(raise_main, NULL, false) ? 0 : -1; }

static int round_i(float v) { return (int)(v < 0 ? v - 0.5f : v + 0.5f); }

// SDL's display for the point, its bounds, and the point in SDL's units (*px, *py); 0 if no display has it. A
// screen's corner is looked for before a point within one, as the settings app's screen list writes corners. The
// point is in the desktop's own units, as SDL has them, except where SDL went through Xwayland in a Wayland session
// (SDL 3 does on a compositor without wp_fifo_v1): the settings app has Wayland's logical pixels there, and Xwayland's
// are those times its scale when X11 programs scale themselves (KWin's way), a scale SDL has as each display's content
// scale (Xft.dpi). So there the bounds over that scale are looked at first, then the bounds as they are.
SDL_DisplayID rsl_screen_at(int x, int y, SDL_Rect *r, int *px, int *py) {
  const char *driver = SDL_GetCurrentVideoDriver(), *session = getenv("WAYLAND_DISPLAY");
  int xwayland = driver && !strcmp(driver, "x11") && session && *session;
  int n = 0;
  SDL_DisplayID *list = SDL_GetDisplays(&n), found = 0;
  for (int pass = 0; pass < 4 && !found; pass++) {  // corners, scaled then as they are; then within, the same
    int corner = pass < 2, scaled = !(pass & 1);
    if (scaled && !xwayland) continue;
    for (int i = 0; list && i < n && !found; i++) {
      if (!SDL_GetDisplayBounds(list[i], r)) continue;
      float s = scaled ? SDL_GetDisplayContentScale(list[i]) : 1;
      if (scaled && (s <= 0 || s == 1)) continue;  // (no scale: the bounds as they are)
      int bx = round_i(r->x / s), by = round_i(r->y / s), bw = round_i(r->w / s), bh = round_i(r->h / s);
      if (corner ? x == bx && y == by : x >= bx && x < bx + bw && y >= by && y < by + bh)
        found = list[i], *px = round_i(x * s), *py = round_i(y * s);
    }
  }
  SDL_free(list);
  return found;
}

// The window to the screen a mod asked for. On X11 it goes there when it is made, its top left corner at the point,
// moved in so that all of it is on that screen: SDL takes full screen's screen from the window's centre (or from a
// screen's corner), so full screen goes there too, and a window the player moves since is theirs. On Wayland the
// desktop places a window, and only full screen can be asked for on a screen: place_full sets the position to that
// screen's corner just before the window first goes full screen, which SDL takes for its output (SDL keeps a
// position Wayland refuses, but only until the window is shown); once full screen, a window can't go to another
// screen (KWin keeps it on its output).
void rsl_place_window(SDL_Window *window) {
  window_made = 1;
  if (!screen_asked) return;
  SDL_Rect r = {0, 0, 0, 0};
  int x = 0, y = 0, w = 0, h = 0;
  SDL_DisplayID found = rsl_screen_at(screen_x, screen_y, &r, &x, &y);
  if (!found) {
    fprintf(stderr, "%s a mod asked for the screen at %d, %d: there is none, and the window starts where the "
            "desktop puts it\n", rsl_sdl_tag, screen_x, screen_y);
    return;
  }
  const char *name = SDL_GetDisplayName(found), *driver = SDL_GetCurrentVideoDriver();
  int wayland = driver && !strcmp(driver, "wayland");
  if (wayland) screen_pending = 1;
  else {
    SDL_GetWindowSize(window, &w, &h);
    if (x > r.x + r.w - w) x = r.x + r.w - w;
    if (y > r.y + r.h - h) y = r.y + r.h - h;
    SDL_SetWindowPosition(window, x < r.x ? r.x : x, y < r.y ? r.y : y);
  }
  fprintf(stderr, "%s the window starts on %s, the screen at %d, %d (%dx%d), as a mod asked%s\n",
          rsl_sdl_tag, name ? name : "a screen", r.x, r.y, r.w, r.h,
          wayland ? ": full screen goes there, and a window where the desktop puts it" : "");
}

void rsl_place_full(SDL_Window *window) {
  if (!screen_pending) return;
  screen_pending = 0;
  SDL_Rect r = {0, 0, 0, 0};
  int x = 0, y = 0;
  if (rsl_screen_at(screen_x, screen_y, &r, &x, &y)) SDL_SetWindowPosition(window, r.x, r.y);  // (a corner: that screen)
}

void rsl_screen_placed(void) { screen_pending = 0; }

int rsl_screen_asked(int *x, int *y) {
  *x = screen_x, *y = screen_y;
  return screen_asked;
}

// The refresh rate of the display the window is on, for the frames a swap does not hold to it; 60 where it is
// not told (no display).
double rsl_display_refresh(SDL_Window *window) {
  const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
  return m && m->refresh_rate >= 20 && m->refresh_rate <= 1000 ? (double)m->refresh_rate : 60.0;
}

void rsl_gl_attributes(void) {
  // Apple's legacy context is a compatibility one: the game's stream has the alpha test and fixed-function calls.
#ifdef __ANDROID__
  int es = 1;
#elif defined(RS_GLES)  // (make's GLES=1, for tests: linux/gl/gles.h)
  const char *ask = getenv("RS_GL_ES");
  int es = ask && *ask == '1';
#else
  int es = 0;
#endif
  if (es) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);  // (or newer, as the driver has it: linux/gl/gles.c)
  } else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
}

void rsl_log_graphics(void) {
  // Which graphics card and driver draw the game, and through which window system: the driver's own words (the game
  // itself is told Apple's: linux/gl/system_gl.c), for a report from a machine with several cards or an odd setup
  const unsigned char *(*gl_string)(unsigned) = (const unsigned char *(*)(unsigned))rsl_gl_proc("glGetString");
  if (gl_string) {
    const unsigned char *vendor = gl_string(0x1F00), *renderer = gl_string(0x1F01), *version = gl_string(0x1F02);
    fprintf(stderr, "%s graphics: %s, by %s (OpenGL %s); the window through %s\n", rsl_sdl_tag,
            renderer ? (const char *)renderer : "?", vendor ? (const char *)vendor : "?", version ? (const char *)version : "?",
            SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
  }
}
