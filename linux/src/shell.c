// The Linux shell: a window, its OpenGL context, the frame loop and input, on SDL 3. It stands where the Mac's
// Cocoa shell does (shims/platform/src/rsp_shell.m), against the same C half (rsp_platform.h) and through the same
// seam to the engine (tools/ws7/recomp/app/seam_platform.c), so what the engine is told is what the Mac app tells it:
// macOS key codes and Cocoa's characters, pointer positions from the bottom left, one frame a refresh.
//
// One thread makes the context, starts the game and runs its frames. The window's mode is the engine's, as on the
// Mac (its Visual Settings' Windowed Mode, kept in Rocksmith.ini), which F11 or Alt+Enter turns over as the Mac's
// keys do; a scripted run (--frames, --size) stays the window it asked for. The switches of the installer's
// Picture group that are not Metal's are here: RS_FULLSCREEN, RS_WINDOW_ANY_SHAPE, RS_FPS, RS_GL_MTENGINE.
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dw.h"
#include "rsl.h"
#include "rsp_fps.h"
#include "rsp_platform.h"
#include "seam.h"

// What the shell's C half asks of the Mac's Metal session at the end of a run (rsp_renderer.h): the mark that the
// session ended well, and the shader cache's last write. OpenGL has neither.
void rsp_metal_session_end(void) {}
void rsp_metal_cache_flush(void) {}

// --- keys: SDL's scancodes (the key's place) as macOS virtual key codes, which the game's key table is indexed by ---
static int mac_keycode(SDL_Scancode sc) {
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
static int cocoa_character(SDL_Scancode sc, SDL_Keymod mod) {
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

// --- keys from a script, to drive the game where no one is at the keyboard ---
// "600:return,900:down,960:a": at that frame the key goes down, four frames later up, as if typed.
#define MAX_SCRIPT 256
static struct {
  long frame;
  SDL_Scancode sc;
} g_script[MAX_SCRIPT];
static int g_nscript;

static void read_script(const char *text) {
  static const struct {
    const char *name;
    SDL_Scancode sc;
  } names[] = {{"return", SDL_SCANCODE_RETURN}, {"enter", SDL_SCANCODE_RETURN}, {"escape", SDL_SCANCODE_ESCAPE},
               {"up", SDL_SCANCODE_UP}, {"down", SDL_SCANCODE_DOWN}, {"left", SDL_SCANCODE_LEFT},
               {"right", SDL_SCANCODE_RIGHT}, {"space", SDL_SCANCODE_SPACE}, {"tab", SDL_SCANCODE_TAB},
               {"backspace", SDL_SCANCODE_BACKSPACE}, {"delete", SDL_SCANCODE_DELETE}, {"ctrl", SDL_SCANCODE_LCTRL}};
  while (text && *text && g_nscript < MAX_SCRIPT) {
    char *end;
    long frame = strtol(text, &end, 10);
    if (end == text || *end != ':') break;
    const char *key = end + 1;
    size_t n = strcspn(key, ",");
    SDL_Scancode sc = SDL_SCANCODE_UNKNOWN;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
      if (strlen(names[i].name) == n && !strncmp(names[i].name, key, n)) sc = names[i].sc;
    if (sc == SDL_SCANCODE_UNKNOWN && n == 1 && key[0] >= 'a' && key[0] <= 'z') sc = (SDL_Scancode)(SDL_SCANCODE_A + (key[0] - 'a'));
    if (sc == SDL_SCANCODE_UNKNOWN && n == 1 && key[0] >= '1' && key[0] <= '9') sc = (SDL_Scancode)(SDL_SCANCODE_1 + (key[0] - '1'));
    if (sc == SDL_SCANCODE_UNKNOWN) fprintf(stderr, "[rs-rearmed] --keys: no key called %.*s\n", (int)n, key);
    else g_script[g_nscript].frame = frame, g_script[g_nscript++].sc = sc;
    text = key + n + (key[n] == ',');
  }
}

static void post_key(SDL_Scancode sc, SDL_Keymod mod, int down);

static void play_script(long frame) {
  for (int i = 0; i < g_nscript; i++) {
    // (Control held while it is down, as SDL reports a modifier key's own press)
    if (g_script[i].frame == frame) post_key(g_script[i].sc, g_script[i].sc == SDL_SCANCODE_LCTRL ? SDL_KMOD_LCTRL : SDL_KMOD_NONE, 1);
    if (g_script[i].frame + 4 == frame) post_key(g_script[i].sc, SDL_KMOD_NONE, 0);
  }
}

// --- a frame as a picture, to see what was drawn where no one is looking ---
static void save_picture(SDL_Window *window, const char *path) {
  void (*read_pixels)(int, int, int, int, unsigned, unsigned, void *) = (void (*)(int, int, int, int, unsigned, unsigned, void *))SDL_GL_GetProcAddress("glReadPixels");
  void (*bind_framebuffer)(unsigned, unsigned) = (void (*)(unsigned, unsigned))SDL_GL_GetProcAddress("glBindFramebuffer");
  void (*get_integer)(unsigned, int *) = (void (*)(unsigned, int *))SDL_GL_GetProcAddress("glGetIntegerv");
  void (*pixel_store)(unsigned, int) = (void (*)(unsigned, int))SDL_GL_GetProcAddress("glPixelStorei");
  int w = 0, h = 0, bound = 0, pack = 4, pbo = 0;
  SDL_GetWindowSizeInPixels(window, &w, &h);
  unsigned char *rgb = w > 0 && h > 0 ? malloc((size_t)w * (size_t)h * 3) : NULL;
  FILE *f = rgb ? fopen(path, "wb") : NULL;
  if (!read_pixels || !bind_framebuffer || !get_integer || !pixel_store || !f) {
    fprintf(stderr, "[rs-rearmed] the frame could not be saved to %s\n", path);
    if (f) fclose(f);
    free(rgb);
    return;
  }
  get_integer(0x8caa, &bound);  // GL_READ_FRAMEBUFFER_BINDING
  get_integer(0x0d05, &pack);   // GL_PACK_ALIGNMENT
  get_integer(0x88ed, &pbo);    // GL_PIXEL_PACK_BUFFER_BINDING
  void (*bind_buffer)(unsigned, unsigned) = (void (*)(unsigned, unsigned))SDL_GL_GetProcAddress("glBindBuffer");
  if (pbo && bind_buffer) bind_buffer(0x88eb, 0);
  bind_framebuffer(0x8ca8, 0);  // the window's own
  pixel_store(0x0d05, 1);
  read_pixels(0, 0, w, h, 0x1907 /* GL_RGB */, 0x1401 /* GL_UNSIGNED_BYTE */, rgb);
  pixel_store(0x0d05, pack);
  bind_framebuffer(0x8ca8, (unsigned)bound);
  if (pbo && bind_buffer) bind_buffer(0x88eb, (unsigned)pbo);
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int y = h - 1; y >= 0; y--) fwrite(rgb + (size_t)y * (size_t)w * 3, 3, (size_t)w, f);  // OpenGL's rows start at the bottom
  fclose(f);
  free(rgb);
  fprintf(stderr, "[rs-rearmed] frame saved: %s (%d x %d)\n", path, w, h);
}

// A modifier key's macOS key code (Control, Shift, Option, Command, Caps Lock; the Super key counts as Command), or -1.
static int mac_modifier_keycode(SDL_Scancode sc) {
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

// A key to the game, as the Mac shell posts it: the macOS key code, and the character Cocoa would report. A modifier
// key is a flagsChanged on the Mac, which the shell passes on only while Control is down, as a key-down of its key
// code with no character (rsp_flags_changed_forwards): Control's own press reaches the game (Path/Input at the main
// menu), its release and the other modifiers alone don't. MOD is the modifiers after the change, as SDL reports them.
static void post_key(SDL_Scancode sc, SDL_Keymod mod, int down) {
  int modifier = mac_modifier_keycode(sc);
  if (modifier >= 0) {
    if (rsp_flags_changed_forwards(mod & SDL_KMOD_CTRL ? RSP_MOD_CONTROL : 0)) rsp_post_input(RSP_EV_KEYDOWN, modifier, 0);
    return;
  }
  int code = mac_keycode(sc);
  if (code < 0) return;
  int ch = cocoa_character(sc, mod);
  if (down) rsp_post_input(RSP_EV_KEYDOWN, code, (int)rsp_pack_keydown_char((uint16_t)ch, mod & SDL_KMOD_GUI ? RSP_MOD_COMMAND : 0));
  else rsp_post_input(RSP_EV_KEYUP, code, ch);
}

// The display's modes, for the renderer's list: each size once.
static void tell_display_modes(SDL_Window *window) {
  int n = 0, count = 0, modes[64][2];
  SDL_DisplayMode **list = SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(window), &n);
  for (int i = 0; list && i < n && count < 64; i++) {
    int seen = 0;
    for (int k = 0; k < count; k++) seen |= modes[k][0] == list[i]->w && modes[k][1] == list[i]->h;
    if (!seen && list[i]->w >= 800 && list[i]->h >= 600) modes[count][0] = list[i]->w, modes[count++][1] = list[i]->h;
  }
  SDL_free(list);
  if (count) dw_display_set_modes(modes, count);
}

// RS_WINDOW_ANY_SHAPE, on unless 0, as the Mac shell reads it: a window takes any shape, and the game follows it.
// Off, a window keeps 16:9, the original's only shape for one.
static int window_any_shape(void) {
  const char *e = getenv("RS_WINDOW_ANY_SHAPE");
  return !(e && *e && strchr("0nNfF", e[0]));
}

// RS_METAL_RETINA=1 (Adv Display Settings' Full Resolution), as the Mac's Full Retina: on a desktop scaled above 100%
// (a high-resolution screen at 150% or 200%), the window's surface has every pixel of the screen and the game renders
// at them. Off, as the original: the surface has the desktop's points, and the desktop enlarges the picture. The
// same either way on a desktop at 100%.
static int full_resolution(void) {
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

static int round_i(float v) { return (int)(v < 0 ? v - 0.5f : v + 0.5f); }

// SDL's display for the point, its bounds, and the point in SDL's units (*px, *py); 0 if no display has it. A
// screen's corner is looked for before a point within one, as the settings app's screen list writes corners. The
// point is in the desktop's own units, as SDL has them, except where SDL went through Xwayland in a Wayland session
// (SDL 3 does on a compositor without wp_fifo_v1): the settings app has Wayland's logical pixels there, and Xwayland's
// are those times its scale when X11 programs scale themselves (KWin's way), a scale SDL has as each display's content
// scale (Xft.dpi). So there the bounds over that scale are looked at first, then the bounds as they are.
static SDL_DisplayID screen_at(int x, int y, SDL_Rect *r, int *px, int *py) {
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
static void place_window(SDL_Window *window) {
  window_made = 1;
  if (!screen_asked) return;
  SDL_Rect r = {0, 0, 0, 0};
  int x = 0, y = 0, w = 0, h = 0;
  SDL_DisplayID found = screen_at(screen_x, screen_y, &r, &x, &y);
  if (!found) {
    fprintf(stderr, "[rs-rearmed] a mod asked for the screen at %d, %d: there is none, and the window starts where the "
            "desktop puts it\n", screen_x, screen_y);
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
  fprintf(stderr, "[rs-rearmed] the window starts on %s, the screen at %d, %d (%dx%d), as a mod asked%s\n",
          name ? name : "a screen", r.x, r.y, r.w, r.h,
          wayland ? ": full screen goes there, and a window where the desktop puts it" : "");
}

static void place_full(SDL_Window *window) {
  if (!screen_pending) return;
  screen_pending = 0;
  SDL_Rect r = {0, 0, 0, 0};
  int x = 0, y = 0;
  if (screen_at(screen_x, screen_y, &r, &x, &y)) SDL_SetWindowPosition(window, r.x, r.y);  // (a corner: that screen)
}

// RS_FULLSCREEN (the installer's Window mode): 0 a window, 1 full screen, whatever the game's setting; -1 without.
static int window_mode_forced(void) {
  const char *e = getenv("RS_FULLSCREEN");
  return e && !strcmp(e, "0") ? 0 : e && !strcmp(e, "1") ? 1 : -1;
}

// The refresh rate of the display the window is on, for the frames a swap does not hold to it; 60 where it is
// not told (no display).
static double display_refresh(SDL_Window *window) {
  const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
  return m && m->refresh_rate >= 20 && m->refresh_rate <= 1000 ? (double)m->refresh_rate : 60.0;
}

int rsl_shell_run(const rsl_shell_options *opt) {
  // RS_GL_MTENGINE=1 (Adv Display Settings' Multithreaded GL Engine): Mesa's own, its OpenGL calls made on a
  // thread of the driver's. Mesa reads the switch when the context is made.
  const char *mt = getenv("RS_GL_MTENGINE");
  if (mt && !strcmp(mt, "1")) setenv("mesa_glthread", "true", 0);
  // One way to an OpenGL context on X11 and Wayland alike: EGL, which the renderer's library asks for the
  // current context (linux/gl/system_gl.c).
  SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
  SDL_SetHint(SDL_HINT_APP_ID, "rs-rearmed");
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "[rs-rearmed] no display: %s\n", SDL_GetError());
    return 1;
  }
  // Apple's legacy context is a compatibility one: the game's stream has the alpha test and fixed-function calls.
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  int w = opt->width > 0 ? opt->width : 1280, h = opt->height > 0 ? opt->height : 720;
  // The title says which Rocksmith this is, beside the game's own title logo.
  SDL_Window *window = SDL_CreateWindow("Rocksmith 2014 (RS Re-ARMed)", w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                        (full_resolution() ? SDL_WINDOW_HIGH_PIXEL_DENSITY : 0));
  SDL_GLContext context = window ? SDL_GL_CreateContext(window) : NULL;
  if (!context || !SDL_GL_MakeCurrent(window, context)) {
    fprintf(stderr, "[rs-rearmed] no window with an OpenGL compatibility context: %s\n", SDL_GetError());
    return 1;
  }
  // Which graphics card and driver draw the game, and through which window system: the driver's own words (the game
  // itself is told Apple's: linux/gl/system_gl.c), for a report from a machine with several cards or an odd setup
  const unsigned char *(*gl_string)(unsigned) = (const unsigned char *(*)(unsigned))SDL_GL_GetProcAddress("glGetString");
  if (gl_string) {
    const unsigned char *vendor = gl_string(0x1F00), *renderer = gl_string(0x1F01), *version = gl_string(0x1F02);
    fprintf(stderr, "[rs-rearmed] graphics: %s, by %s (OpenGL %s); the window through %s\n",
            renderer ? (const char *)renderer : "?", vendor ? (const char *)vendor : "?", version ? (const char *)version : "?",
            SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
  }
  place_window(window);
  SDL_SetWindowMinimumSize(window, 800, 600);
  // (the size the game is told is the surface's pixels: the window's points times its pixel density)
  SDL_GetWindowSizeInPixels(window, &w, &h);
  float density = SDL_GetWindowPixelDensity(window);
  if (density > 1.01f)
    fprintf(stderr, "[rs-rearmed] full resolution (RS_METAL_RETINA): the desktop is scaled %.0f%%, the game draws at its "
            "%dx%d pixels\n", density * 100, w, h);
  if (!window_any_shape()) SDL_SetWindowAspectRatio(window, 16.0f / 9.0f, 16.0f / 9.0f);
  tell_display_modes(window);

  // The engine behind the hooks, and its `NSOpenGLContext`: the context as the renderer's library knows it.
  rsp_set_hooks(rcapp_seam_hooks());
  void *(*current_context)(void) = (void *(*)(void))rsl_shim_function("OpenGL", "CGLGetCurrentContext");
  if (rsp_hooks()->gl_context && current_context) rsp_hooks()->gl_context(rsp_hooks()->ctx, current_context());
  // Each frame starts black, as the game's own drawView starts it on the Mac (shims/platform/src/rsp_shell.m), through
  // the game's OpenGL (the renderer's library, whose state it is): a frame the game draws nothing in, as it loads, is
  // black and not what the buffer held before.
  void (*clear_color)(float, float, float, float) =
      (void (*)(float, float, float, float))rsl_shim_function("OpenGL", "glClearColor");
  void (*clear)(unsigned) = (void (*)(unsigned))rsl_shim_function("OpenGL", "glClear");

  read_script(opt->keys);
  rsl_survey(opt->survey);
  rsp_boot boot = {opt->game_dir, opt->game_dir, 0, NULL};
  if (rsp_game_bootstrap(&boot)) {
    fprintf(stderr, "[rs-rearmed] the game did not start\n");
    return 1;
  }
  rsp_set_focus(1);
  // The window's mode: the engine's own setting, read from its Rocksmith.ini at the start; RS_FULLSCREEN's; a
  // window for a scripted run, whose pictures are of the size it asked for.
  int scripted = opt->frames > 0 || opt->width > 0, forced = window_mode_forced();
  // RS_METAL_SCALE: the engine renders at that fraction of the window, and upscale.c scales each frame to it (up
  // below 100%, down above it)
  if (rsl_render_scale() != 1.0) rsp_set_render_scale(rsl_render_scale());
  rsp_set_display_mode(forced >= 0 ? forced : scripted ? 0 : rsp_is_fullscreen(), w, h);

  int done = 0, in_fullscreen = 0, swap = -1, pointer = 1;
  int fps = rsp_fps();  // RS_FPS: frames start on a clock of ours, and are not held for the display
  uint64_t fps_next = 0;
  double refresh = display_refresh(window), last_input = (double)SDL_GetTicksNS() / 1e9;
  long frame = 0;
  Uint64 last = SDL_GetTicksNS();
  while (!done) {
    // The window follows the engine's mode, as the Mac shell's timer has it; the size that comes of it is told
    // to the engine when the window has it (the pixel size's event).
    int engine_fullscreen = rsp_is_fullscreen();
    if (engine_fullscreen != in_fullscreen) {
      in_fullscreen = engine_fullscreen;
      if (in_fullscreen) place_full(window);  // the first time, on Wayland: on the screen a mod asked for
      SDL_SetWindowFullscreen(window, in_fullscreen != 0);
    }
    int want_swap = fps || rsp_no_vsync() ? 0 : 1;
    if (want_swap != swap) {
      swap = want_swap;
      SDL_GL_SetSwapInterval(swap);
    }
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
          rsp_request_quit();
          break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: rsp_set_focus(1); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: rsp_set_focus(0); break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
          w = e.window.data1, h = e.window.data2;
          rsp_set_display_mode(rsp_is_fullscreen(), w, h);
          break;
        // The desktop's own way into and out of full screen (a window rule, its shortcut): the engine is told.
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
          in_fullscreen = e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
          if (in_fullscreen) screen_pending = 0;  // (full screen the desktop chose is the first too)
          if (rsp_is_fullscreen() != in_fullscreen) rsp_set_display_mode(in_fullscreen, w, h);
          break;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED: refresh = display_refresh(window); break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
          // F11 and Alt+Enter turn full screen over, as the Mac's keys for it do (rsp_is_fullscreen_toggle), and
          // are not the game's.
          if (e.key.scancode == SDL_SCANCODE_F11 ||
              ((e.key.scancode == SDL_SCANCODE_RETURN || e.key.scancode == SDL_SCANCODE_KP_ENTER) && (e.key.mod & SDL_KMOD_ALT))) {
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) rsp_set_display_mode(!rsp_is_fullscreen(), w, h);
            break;
          }
          if (e.key.repeat && mac_modifier_keycode(e.key.scancode) >= 0) break;  // (a Mac's modifiers don't repeat)
          post_key(e.key.scancode, e.key.mod, e.type == SDL_EVENT_KEY_DOWN);
          break;
        case SDL_EVENT_MOUSE_MOTION: {
          last_input = (double)SDL_GetTicksNS() / 1e9;
          double d = SDL_GetWindowPixelDensity(window);  // (the pointer is in points, the engine's size in pixels)
          if (d <= 0) d = 1;
          rsp_post_input(RSP_EV_MOUSEMOVE, rsp_mouse_engine_coord(e.motion.x * d),
                         rsp_mouse_engine_coord((double)h - e.motion.y * d));
          break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
          if (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT)
            rsp_post_input(e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? RSP_EV_MOUSEDOWN : RSP_EV_MOUSEUP,
                           e.button.button == SDL_BUTTON_RIGHT, 0);
          break;
        case SDL_EVENT_MOUSE_WHEEL: {
          int up;
          if (rsp_scroll_event(e.wheel.y, &up)) rsp_post_input(RSP_EV_SCROLL, up, 1);
          break;
        }
        default: break;
      }
    }
    // The pointer goes when it has rested, and comes back when it moves, as on the Mac.
    int act = rsp_cursor_policy((double)SDL_GetTicksNS() / 1e9, last_input, &pointer);
    if (act < 0) SDL_HideCursor();
    else if (act > 0) SDL_ShowCursor();
    if (fps) rsp_fps_wait(&fps_next, 1000000000ull / (uint64_t)fps);
    play_script(frame + 1);
    if (rsl_render_scale() > 1.0) {  // supersampling: the game's frame drawn at the render size, off the window
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      rsl_supersample_begin(w, h);
    }
    if (clear_color && clear) {  // (after supersampling's start: the game's frame is off the window then)
      clear_color(0.0f, 0.0f, 0.0f, 1.0f);
      clear(0x4500);  // the colour, the depth and the stencil
    }
    done = rsp_game_frame();
    frame++;
    // The render scale's frame to the window's size (upscale.c), before the overlay, so the mods' text stays sharp;
    // then sharpened (RS_METAL_SHARPEN), after any scaling
    if (!done) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      if (rsl_render_scale() < 1.0) rsl_upscale_run(w, h);
      else if (rsl_render_scale() > 1.0) rsl_supersample_end(w, h);
      rsl_sharpen_run(w, h);
    }
    // The mods' drawing over the frame (shims/include/rs_overlay.h, the Mac shell's own rsp_overlay.c), before it
    // is shown or saved.
    if (!done && rsp_overlay_active()) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      rsp_overlay_run(w, h);
    }
    // A mod's colour grade over all of it (picture_grade.c: rearmed-mods' Sunlight), last before it is shown.
    if (!done) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      rsl_picture_grade_run(w, h);
    }
    if (opt->picture && opt->picture_every > 0 && frame % opt->picture_every == 0) {
      char path[1024];
      snprintf(path, sizeof path, "%s.%06ld.ppm", opt->picture, frame);
      save_picture(window, path);
    } else if (opt->picture && !opt->picture_every && frame == opt->picture_frame) {
      save_picture(window, opt->picture);
    }
    SDL_GL_SwapWindow(window);
    rsl_after_swap(swap == 1);  // low-latency presentation (upscale.c: RS_METAL_DRAWABLES=2)
    // One frame a refresh. Where the swap does not wait for one (no display, a compositor that does not hold
    // it, vertical sync off in the game), the loop keeps to the display's rate itself: the game's clock is the
    // real one. A fixed rate (RS_FPS) has waited for its frame's start already.
    Uint64 now = SDL_GetTicksNS(), period = (Uint64)(1e9 / refresh);
    if (!fps && now - last < period * 8 / 10) SDL_DelayPrecise(period - (now - last));
    last = SDL_GetTicksNS();
    if (opt->frames > 0 && frame >= opt->frames) break;
  }
  rsl_survey(0);
  fprintf(stderr, "[rs-rearmed] %ld frames%s\n", frame, done ? "; the engine has shut down" : "");
  if (opt->survey) rsl_report_survey(stderr);
  return 0;
}
