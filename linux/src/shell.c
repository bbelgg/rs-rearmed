// The Linux shell: a window, its OpenGL context, the frame loop and input, on SDL 3. It stands where the Mac's
// Cocoa shell does (shims/platform/src/rsp_shell.m), against the same C half (rsp_platform.h) and through the same
// seam to the engine (tools/ws7/recomp/app/seam_platform.c), so what the engine is told is what the Mac app tells it:
// macOS key codes and Cocoa's characters, pointer positions from the bottom left, one frame a refresh.
//
// One thread makes the context, starts the game and runs its frames. The window's mode is the engine's, as on the
// Mac (its Visual Settings' Windowed Mode, kept in Rocksmith.ini), which F11 or Alt+Enter turns over as the Mac's
// keys do; a scripted run (--frames, --size) stays the window it asked for. The switches of the installer's
// Picture group that are not Metal's are here: RS_FULLSCREEN, RS_WINDOW_ANY_SHAPE, RS_FPS, RS_GL_MTENGINE.
//
// The window is OpenGL's, or the Vulkan renderer's where that is chosen (main.c) and can be had here (vk_window.c).
// On Android the window is SDL's activity, the whole screen: the game draws at a size of its own, which is fitted to it
// (android/mac/mac_android.c), and what the touch screen and the app's life ask is the shared app's (rs_android.h).
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dw.h"
#include "hdr.h"
#include "rsl.h"
#include "rsp_fps.h"
#include "rsl_sdl.h"
#include "rsl_vk.h"
#include "rsp_platform.h"
#include "rsp_scale.h"
#include "seam.h"
#ifdef __ANDROID__
#include "mac_android.h"
#include "rs_android.h"
#endif

void *rsl_gl_lib_fn(const char *name);  // upscale.c

// What the shell's C half asks of the Mac's Metal session at the end of a run (rsp_renderer.h): the mark that the
// session ended well, which the Vulkan renderer has here (renderer.c), and the shader cache's last write. OpenGL has neither.
void rsp_metal_session_end(void) { rsl_renderer_ended(); }
void rsp_metal_cache_flush(void) {}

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

// A key to the game, as the Mac shell posts it: the macOS key code, and the character Cocoa would report. A modifier
// key is a flagsChanged on the Mac, which the shell passes on only while Control is down, as a key-down of its key
// code with no character (rsp_flags_changed_forwards): Control's own press reaches the game (Path/Input at the main
// menu), its release and the other modifiers alone don't. MOD is the modifiers after the change, as SDL reports them.
static void post_key(SDL_Scancode sc, SDL_Keymod mod, int down) {
  int modifier = rsl_mac_modifier_keycode(sc);
  if (modifier >= 0) {
    if (rsp_flags_changed_forwards(mod & SDL_KMOD_CTRL ? RSP_MOD_CONTROL : 0)) rsp_post_input(RSP_EV_KEYDOWN, modifier, 0);
    return;
  }
  int code = rsl_mac_keycode(sc);
  if (code < 0) return;
  int ch = rsl_cocoa_character(sc, mod);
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

// RS_FULLSCREEN (the installer's Window mode): 0 a window, 1 full screen, whatever the game's setting; -1 without.
static int window_mode_forced(void) {
  const char *e = getenv("RS_FULLSCREEN");
  return e && !strcmp(e, "0") ? 0 : e && !strcmp(e, "1") ? 1 : -1;
}

// The least size of the window, the engine's own floor (rsp_game_bootstrap)
enum { MIN_WINDOW_W = 800, MIN_WINDOW_H = 600 };

// RS_RESOLUTION=WxH (the installer's Resolution; the Mac game has no such setting in its menus): the size a window
// starts with, and in full screen, where the window is the desktop's size, the most the game draws, scaled up to the
// screen as a render scale is (upscale.c). Its shape is the screen's then. A size below the floor is none.
static int resolution(int *w, int *h) {
#ifdef __ANDROID__
  return 0;  // (the picture's size is the render scale's there; the PC's settings, copied the first time, may have one)
#endif
  const char *e = getenv("RS_RESOLUTION");
  int rw, rh, n = 0;
  if (!e || sscanf(e, "%dx%d%n", &rw, &rh, &n) != 2 || e[n] || rw < MIN_WINDOW_W || rh < MIN_WINDOW_H) return 0;
  *w = rw, *h = rh;
  return 1;
}

// --- the window ---
static void *gl_function(const char *name) { return rsl_shim_function("OpenGL", name); }

static SDL_Window *g_window;
static rs_gfx_context *g_vk;  // the Vulkan renderer's context, whose frames the window shows; NULL: OpenGL draws

// The game's picture for the window's W x H pixels, and whether it is full screen: every change of either goes through
// here. With a render scale of its own (RS_METAL_SCALE) that one counts.
static void set_mode(int full, int w, int h) {
  static double was = 1.0;
  int rw, rh;
  double fit = 1.0;
  if (full && w > 0 && h > 0 && rsp_metal_scale() == 1.0 && resolution(&rw, &rh)) {
    fit = (double)rw / w < (double)rh / h ? (double)rw / w : (double)rh / h;
    if (fit > 1.0) fit = 1.0;
  }
  if (fit != was) {
    was = fit;
    rsl_render_fit(fit, !g_vk);
    rsp_set_render_scale(rsl_render_scale());
    fprintf(stderr, "[rs-rearmed] resolution (RS_RESOLUTION): the game draws %dx%d for %dx%d\n", (int)lround(w * fit),
            (int)lround(h * fit), w, h);
  }
  rsp_set_display_mode(full, w, h);
}

// Whether the Vulkan renderer draws: it was chosen (main.c's word), and the renderer's library could open it, which it did
// as it was loaded with the image. So it is known before SDL starts.
static int vulkan_draws(void) {
  const char *renderer = getenv("RS_GL_BACKEND");
  return renderer && !strcmp(renderer, "vulkan") && rsl_vk_chosen(gl_function);
}

// The window for the renderer that draws, with its context current: 0 when there is none to be had.
static int make_window(int w, int h) {
  // The title says which Rocksmith this is, beside the game's own title logo.
  const char *title = "Rocksmith 2014 (RS Re-ARMed)";
  SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (rsl_full_resolution() ? SDL_WINDOW_HIGH_PIXEL_DENSITY : 0);
  if (vulkan_draws() && (g_window = rsl_vk_window(title, w, h, flags))) {
    int pw = w, ph = h;
    SDL_GetWindowSizeInPixels(g_window, &pw, &ph);
    if ((g_vk = rsl_vk_context(g_window, pw, ph, NULL))) {
      rsl_renderer_begun();
      return 1;
    }
    SDL_DestroyWindow(g_window);
  }
  rsl_renderer_ended();
  rsl_gl_attributes();
  SDL_GLContext context = NULL;
  flags |= SDL_WINDOW_OPENGL;
  g_window = rsl_hdr_asked() ? rsl_hdr_create_window(title, w, h, flags, &context) : SDL_CreateWindow(title, w, h, flags);
  if (g_window && !context) context = SDL_GL_CreateContext(g_window);
  if (!context || !SDL_GL_MakeCurrent(g_window, context)) {
    fprintf(stderr, "[rs-rearmed] no window with an OpenGL compatibility context: %s\n", SDL_GetError());
    return 0;
  }
  rsl_log_graphics();
  rsl_hdr_start(g_window);
  return 1;
}

static void save_picture(const char *path) {
  if (g_vk) rsl_vk_save_picture(g_vk, path);
  else rsl_save_picture(g_window, path);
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
  rsl_hdr_prefer_wayland();
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "[rs-rearmed] no display: %s\n", SDL_GetError());
    return 1;
  }
  int w = 1280, h = 720;
  resolution(&w, &h);
  if (opt->width > 0) w = opt->width;
  if (opt->height > 0) h = opt->height;
  // Never below the least size the window is held to (the engine's floor, 800x600): SDL would enlarge a smaller one at
  // once, and the game is told the enlarged size, but SDL's offscreen driver keeps the surface at the size asked for,
  // so the game would draw into a corner of a scripted run's pictures.
  if (w < MIN_WINDOW_W || h < MIN_WINDOW_H) {
    int aw = w, ah = h;
    w = w < MIN_WINDOW_W ? MIN_WINDOW_W : w, h = h < MIN_WINDOW_H ? MIN_WINDOW_H : h;
    fprintf(stderr, "[rs-rearmed] the window: %dx%d asked for, below its least size (%dx%d): %dx%d\n", aw, ah,
            MIN_WINDOW_W, MIN_WINDOW_H, w, h);
  }
  if (!make_window(w, h)) return 1;
  SDL_Window *window = g_window;
  rsl_place_window(window);
  SDL_SetWindowMinimumSize(window, MIN_WINDOW_W, MIN_WINDOW_H);
  // (the size the game is told is the surface's pixels: the window's points times its pixel density)
  SDL_GetWindowSizeInPixels(window, &w, &h);
  rsl_vk_size(w, h);
  float density = SDL_GetWindowPixelDensity(window);
  if (density > 1.01f)
    fprintf(stderr, "[rs-rearmed] full resolution (RS_METAL_RETINA): the desktop is scaled %.0f%%, the game draws at its "
            "%dx%d pixels\n", density * 100, w, h);
#ifdef __ANDROID__
  rs_mac_window(window, SDL_GL_GetCurrentContext(), &w, &h);
  dw_display_set_modes((const int[1][2]){{w, h}}, 1);
#else
  if (!window_any_shape()) SDL_SetWindowAspectRatio(window, 16.0f / 9.0f, 16.0f / 9.0f);
  tell_display_modes(window);
#endif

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
  int hdr = rsl_hdr_on() && !g_vk;  // the frames go through hdr.c, in the place of the render scale's passes and what follows them
  if (hdr) rsl_hdr_gl_start();

  int overlay = !g_vk || rsl_overlay_through(gl_function);  // (with Vulkan there is no OpenGL of the system's to draw with)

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
#ifdef __ANDROID__
  forced = 1;  // (and W x H is the render scale's already)
#else
  if (rsl_render_scale() != 1.0) rsp_set_render_scale(rsl_render_scale());
#endif
  set_mode(forced >= 0 ? forced : scripted ? 0 : rsp_is_fullscreen(), w, h);

  int done = 0, in_fullscreen = 0, swap = -1, pointer = 1, quick = 0, hidden = 0;
  int fps = rsp_fps();  // RS_FPS: frames start on a clock of ours, and are not held for the display
  uint64_t fps_next = 0;
  double refresh = rsl_display_refresh(window), last_input = (double)SDL_GetTicksNS() / 1e9;
  long frame = 0;
  Uint64 last = SDL_GetTicksNS();
  while (!done) {
    // The window follows the engine's mode, as the Mac shell's timer has it; the size that comes of it is told
    // to the engine when the window has it (the pixel size's event).
    int engine_fullscreen = rsp_is_fullscreen();
#ifdef __ANDROID__  // (the whole screen, whatever the game's Windowed Mode says; the frames keep to the screen's clock
                    // or to ours)
    if (!engine_fullscreen) rsp_set_display_mode(1, w, h);
    in_fullscreen = engine_fullscreen;
    fps = rs_android_pace();
    rs_android_wait_ms();  // (the touch screen's and the keyboard's keys that are due)
#endif
    if (engine_fullscreen != in_fullscreen) {
      in_fullscreen = engine_fullscreen;
      rsl_hdr_fullscreen(in_fullscreen);
      if (in_fullscreen) rsl_place_full(window);  // the first time, on Wayland: on the screen a mod asked for
      SDL_SetWindowFullscreen(window, in_fullscreen != 0);
    }
    int want_swap = fps || rsp_no_vsync() ? 0 : 1;
    if (want_swap != swap) {
      swap = want_swap;
      if (g_vk) rsl_vk_state(swap, hidden);
      else SDL_GL_SetSwapInterval(swap);
    }
    // (before the keys are looked at, as the wait for the screen is at the end of this loop: what comes while it waits
    // is this frame's)
    if (fps) rsp_fps_wait(&fps_next, 1000000000ull / (uint64_t)fps);
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
#ifdef __ANDROID__
      if (rs_android_event(&e)) continue;
#endif
      switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
          rsp_request_quit();
          break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: rsp_set_focus(1); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: rsp_set_focus(0); break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
#ifdef __ANDROID__
          rs_mac_resized();
          break;
#endif
          w = e.window.data1, h = e.window.data2;
          rsl_vk_size(w, h);
          set_mode(rsp_is_fullscreen(), w, h);
          break;
        // A window no one sees: the Vulkan renderer hands it no frames (OpenGL's swap has a limit of its own)
        case SDL_EVENT_WINDOW_HIDDEN:
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_OCCLUDED:
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_EXPOSED:
          hidden = e.type == SDL_EVENT_WINDOW_HIDDEN || e.type == SDL_EVENT_WINDOW_MINIMIZED || e.type == SDL_EVENT_WINDOW_OCCLUDED;
          if (g_vk) rsl_vk_state(swap, hidden);
          break;
        // The desktop's own way into and out of full screen (a window rule, its shortcut): the engine is told.
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
          in_fullscreen = e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
          rsl_hdr_fullscreen(in_fullscreen);
          if (in_fullscreen) rsl_screen_placed();  // (full screen the desktop chose is the first too)
          if (rsp_is_fullscreen() != in_fullscreen) set_mode(in_fullscreen, w, h);
          break;
        // The window on another screen, or its screen at another rate (the desktop's settings, a laptop on battery)
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED: refresh = rsl_display_refresh(window); break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
          // F11 and Alt+Enter turn full screen over, as the Mac's keys for it do (rsp_is_fullscreen_toggle), and
          // are not the game's.
          if (e.key.scancode == SDL_SCANCODE_F11 ||
              ((e.key.scancode == SDL_SCANCODE_RETURN || e.key.scancode == SDL_SCANCODE_KP_ENTER) && (e.key.mod & SDL_KMOD_ALT))) {
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) set_mode(!rsp_is_fullscreen(), w, h);
            break;
          }
          if (e.key.repeat && rsl_mac_modifier_keycode(e.key.scancode) >= 0) break;  // (a Mac's modifiers don't repeat)
          post_key(e.key.scancode, e.key.mod, e.type == SDL_EVENT_KEY_DOWN);
          break;
        case SDL_EVENT_MOUSE_MOTION: {
          last_input = (double)SDL_GetTicksNS() / 1e9;
          double d = SDL_GetWindowPixelDensity(window);  // (the pointer is in points, the engine's size in pixels)
          if (d <= 0) d = 1;
#ifdef __ANDROID__  // (the picture is a part of the screen)
          double x, y;
          rs_mac_mouse(e.motion.x, e.motion.y, &x, &y);
          rsp_post_input(RSP_EV_MOUSEMOVE, rsp_mouse_engine_coord(x), rsp_mouse_engine_coord(y));
          break;
#endif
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
    play_script(frame + 1);
#ifdef __ANDROID__
    if (rs_mac_frame_begin()) swap = -1;  // (the window's new surface has EGL's own)
#else
    if (g_vk) {  // the game's picture at the engine's size, as rsp_set_display_mode makes it (rsp_engine.c: to_engine)
      int ew = (int)lround(w * rsl_render_scale()), eh = (int)lround(h * rsl_render_scale());
      rsl_gfx.resize(g_vk, ew > 0 ? ew : 1, eh > 0 ? eh : 1);
    } else if (hdr) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      rsl_hdr_begin(w, h);
    } else if (rsl_render_scale() > 1.0) {  // supersampling: the game's frame drawn at the render size, off the window
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      rsl_supersample_begin(w, h);
    }
#endif
    if (clear_color && clear) {  // (after supersampling's start: the game's frame is off the window then)
      clear_color(0.0f, 0.0f, 0.0f, 1.0f);
      clear(0x4500);  // the colour, the depth and the stencil
    }
    done = rsp_game_frame();
    frame++;
    // The render scale's frame to the window's size (upscale.c), before the overlay, so the mods' text stays sharp;
    // then sharpened (RS_METAL_SHARPEN), after any scaling
#ifdef __ANDROID__
    rs_mac_frame_end(done);
#else
    if (!done && g_vk) {
      rsl_gfx.scene_end(g_vk, w, h);
    } else if (!done && !hdr) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      if (rsl_render_scale() < 1.0) rsl_upscale_run(w, h);
      else if (rsl_render_scale() > 1.0) rsl_supersample_end(w, h);
      rsl_sharpen_run(w, h);
    }
#endif
    // The mods' drawing over the frame (shims/include/rs_overlay.h, the Mac shell's own rsp_overlay.c), before it
    // is shown or saved.
    if (!done && !hdr && overlay && rsp_overlay_active()) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      rsp_overlay_run(w, h);
    }
    // A mod's colour grade over all of it (picture_grade.c: rearmed-mods' Sunlight), last before it is shown.
    if (!done && g_vk) {
      rsl_vk_grade(g_vk);
    } else if (!done) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      if (hdr) rsl_hdr_end(w, h);  // (all of these, and the frame encoded for the screen)
      else rsl_picture_grade_run(w, h);
    }
    if (g_vk) rsl_gfx.present(g_vk);  // (and a picture of it after that: what is shown is made as it is presented)
    if (opt->picture && opt->picture_every > 0 && frame % opt->picture_every == 0) {
      char path[1024];
      snprintf(path, sizeof path, "%s.%06ld.ppm", opt->picture, frame);
      save_picture(path);
    } else if (opt->picture && !opt->picture_every && frame == opt->picture_frame) {
      save_picture(opt->picture);
    }
    int paced = 0;
    if (g_vk) {
      paced = rsl_vk_wait(g_vk, (uint64_t)(1e9 / refresh));  // the wait for the screen, and then the next frame begins
    } else {
#ifdef RS_GLES
      static void (*mark)(void);  // (a recording's frames: gl/glrec.c)
      static int marks;
      if (!marks++) mark = (void (*)(void))rsl_gl_lib_fn("rs_system_gl_frame");
      if (mark) mark();
#endif
#ifdef __ANDROID__
      rsl_before_swap(swap == 1);
      rs_android_swap(window);
      rsl_after_swap(swap == 1);
#else
      rsl_hdr_before_swap();
      rsl_show_frame(window, swap == 1, (uint64_t)(1e9 / refresh));  // the swap, and the wait for the screen after it
#endif
    }
    // One frame a refresh. Where the swap does not wait for one (no display, a compositor that does not hold
    // it, vertical sync off in the game), the loop keeps to the display's rate itself: the game's clock is the
    // real one. A fixed rate (RS_FPS) has waited for its frame's start already. A few quick frames alone are the
    // driver's, which has pictures ready again after a late one: held here, they would go on beside the refresh
    // and not with it.
    Uint64 now = SDL_GetTicksNS(), period = (Uint64)(1e9 / refresh);
#ifdef __ANDROID__
    period = 0;  // (its swap does wait, for a rate that changes without a word to SDL)
#endif
    quick = now - last < period * 8 / 10 ? quick + 1 : 0;
    if (!fps && !paced && quick > (swap ? 8 : 0)) SDL_DelayPrecise(period - (now - last));
    last = SDL_GetTicksNS();
    if (opt->frames > 0 && frame >= opt->frames) break;
  }
  rsl_survey(0);
  fprintf(stderr, "[rs-rearmed] %ld frames%s\n", frame, done ? "; the engine has shut down" : "");
  if (opt->survey) rsl_report_survey(stderr);
  return 0;
}
