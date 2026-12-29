// The Mac game's own part of the Android app, as lp_android.c is Learn & Play's: its start in the app's folder, where
// the start on a PC (linux/install/rs_install.py) puts the settings and the Rocksmith.ini in order; the key bar away
// while a song is played; and the picture between the game and the phone's screen. The rest of its start is
// linux/src/main.c's, its window and input linux/src/shell.c's (with rs_android_face_sdl.c), its sound the Darwin
// layer's on AAudio.
#include "mac_android.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "gl_pass.h"
#include "lp_screen.h"
#include "lp_settings.h"
#include "rs_android.h"
#include "rsl.h"
#include "rsl_sdl.h"
#include "rsp_scale.h"

const char rs_android_tag[] = "mac", rs_android_search[] = "/";
const int rs_android_takes_args = 0;

// --- the start ------------------------------------------------------------------------------------------------------
void rs_android_edition_env(const char *home) { (void)home; }  // (a test build's switches are the shared app's)

void rsp_ios_launch(const char *home,
                    int game_run);  // ios/mac/rsp_ios_launch.c: the settings, the ini, the saves' account
void rs_mac_guard_on(void) {}  // (its start of the network guard: the program's own is on, with its filter, before it)

void rs_mods_init(void);  // tools/ws7/recomp/overrides/mods/mods.c: the built-in mods
void rs_audio_ring_init(void);  // tools/ws7/recomp/overrides/src/audio_ring.c: the sound engine's block

void rs_mac_start(const char **image, const char **game) {
  static char i[600], g[600];
  const char *home = rs_android_home();
  char p[1200];
  snprintf(i, sizeof i, "%s/image/Rocksmith2014_x64_decrypted", home);
  snprintf(g, sizeof g, "%s/game", home);
  *image = i, *game = g;
#ifdef RS_ANDROID_TEST  // RS_ANDROID_MOVE_IMAGE=1: something of Android's is where the image goes, so that it goes
                        // elsewhere (rc_slide)
  if (getenv("RS_ANDROID_MOVE_IMAGE"))
    mmap((void *)0x100000000ull, 1 << 16, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_FIXED_NOREPLACE, -1, 0);
#endif
  setenv("RS_CG_BACKEND", "glsl", 1);  // (the Cg library's: OpenGL ES has no ARB programs, linux/gl/gles.h)
  snprintf(p, sizeof p, "%s/options.env", home);
  lp_options_apply(p);
  const char *id = getenv("RS_STEAM_ID");
  const int by_hand = id && *id;
  rsp_ios_launch(home, 1);
  if (!by_hand) rs_android_account();
  // (players 3 and 4: their menus have to be in the copy of the game files, which the PC makes)
  const char *n = getenv("RS_MODS_PLAYERS");
  snprintf(p, sizeof p, "%s/Update/game_split.psarc", g);
  if ((!n || !*n || !strcmp(n, "3") || !strcmp(n, "4")) && access(p, R_OK)) {
    fprintf(stderr, "[menus] no files of players 3 and 4 in the copy: the game is for two players\n");
    setenv("RS_MODS_PLAYERS", "2", 1);
  }
  // (elsewhere as the program is loaded: here the settings are read long after that)
  rs_audio_ring_init();
  rs_mods_init();
}

// --- the game's screens
// -----------------------------------------------------------------------------------------------
extern uint64_t rc_slide;
int64_t rc_off(const char *name);  // rc_hook.h
uint64_t rc_addr(const char *name);

// The current menu's name, as rsp_ios.m's rs_ios_menu: the UI manager's current menu, its name an efd string
static void current_menu(char *out, int n) {
  static uint64_t at;
  static int64_t cur, name, size, own;
  *out = 0;
  if (!at) {
    uint64_t a = rc_addr("ui_manager");
    if (!a) return;
    cur = rc_off("ui_current_menu"), name = rc_off("menu_name"), size = rc_off("efd_str_size"),
    own = rc_off("efd_str_inline");
    at = rc_slide + a;
  }
  char *m = *(char **)(uintptr_t)at;
  if (!m || !(m = *(char **)(m + cur))) return;
  char *s = m + name;
  const char *p = *(char **)(s + own) == s + size ? s : *(char **)s;
  int i = 0;
  for (; p && i < n - 1 && p[i] >= 0x20 && p[i] < 0x7f; i++) out[i] = p[i];
  out[i] = 0;
}

// The current menu looked at every few frames, between two of the game's: not by a hook on its frame, as Learn &
// Play's, which here runs on a stack that Android's Java takes no call from (rcapp_on_big_stack; rs_android_app.c's
// own_stack)
static void follow_menus(void) {
  static unsigned frames;
  char m[64];
  if (frames++ % 6) return;
  current_menu(m, sizeof m);
  rs_android_menu(m);
}

// --- the picture
// ------------------------------------------------------------------------------------------------------ The game draws
// at a size of its own (rs_android_screen: 720 lines, at RS_METAL_SCALE), off the window, by the renderer's stand-in
// for the window that supersampling uses on a PC (linux/gl/picture_gl.c); each frame is then fitted to the screen,
// clear of the cut-outs, as linux/lp/lp_window.c fits Learn & Play's.
static SDL_Window *g_window;
static SDL_GLContext g_context;
static int g_w, g_h;        // the game's size
static int g_ww, g_wh;      // the window's, in pixels
static int g_r[4];          // where the picture is in it, from the bottom left
static GLuint g_tex;
static GLuint (*g_screen)(int, int);
static void (*g_hold)(int);

static void place(void) {
  const int side = rs_android_side();
  SDL_GetWindowSizeInPixels(g_window, &g_ww, &g_wh);
  lp_letterbox(g_w, g_h, g_ww - 2 * side, g_wh, g_r);
  g_r[0] += side;
}

void rs_mac_window(SDL_Window *window, SDL_GLContext context, int *w, int *h) {
  g_window = window, g_context = context;
  rs_android_screen(rsl_full_resolution(), rsp_metal_scale(), &g_w, &g_h);
  *w = g_w, *h = g_h;
  place();
  g_screen = (GLuint(*)(int, int))rsl_gl_lib_fn("rs_system_gl_screen");
  g_hold = (void (*)(int))rsl_gl_lib_fn("rs_system_gl_screen_hold");
  if (!g_screen || !g_hold || !rsl_gl_calls("mac"))
    rs_android_fail("The game's picture can't be set up on this device.");
  fprintf(stderr, "mac: the game draws %dx%d, shown at %dx%d of the screen's %dx%d\n", g_w, g_h, g_r[2], g_r[3], g_ww,
          g_wh);
  rs_android_init();
  rs_android_ready();  // (the microphone asked for, before the game lists its inputs)
}

// (the app was in the background: SDL, on this same thread, has the context on the window's new surface already, or
// made another context as the driver lost it)
static void back(void *u) {
  (void)u;
  if (SDL_GL_GetCurrentContext() != g_context) rs_android_lost();
  void (*fresh)(void) = (void (*)(void))rsl_gl_lib_fn("rs_system_gl_new_surface");
  if (fresh) fresh();
}

int rs_mac_frame_begin(void) {
  int held = rs_android_gate(NULL, back, NULL);
  if (held) place();
  g_tex = g_screen(g_w, g_h);
  g_hold(0);
  return held;
}

void rs_mac_frame_end(int last) {
  if (!last) follow_menus();
  g_hold(1);
  rsl_gl_saved s;
  rsl_gl_save(&s);
  p_glDisable(GL_SCISSOR_TEST);
  p_glDisable(GL_FRAMEBUFFER_SRGB);
  p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  p_glClearColor(0, 0, 0, 1);
  p_glClear(GL_COLOR_BUFFER_BIT);  // the bars
  if (g_tex) rsl_fit_run(g_tex, g_w, g_h, g_r, g_ww, g_wh);
  rsl_sharpen_run(g_ww, g_wh);
  rsl_gl_restore(&s);
}

void rs_mac_resized(void) { place(); }

// A point of the window in the game's pixels, from the bottom left
void rs_mac_mouse(float x, float y, double *gx, double *gy) {
  const int side = rs_android_side();
  double d = SDL_GetWindowPixelDensity(g_window), k;
  int32_t px, py;
  if (d <= 0) d = 1;
  lp_view_to_pixels(x * d - side, y * d, g_ww - 2 * side, g_wh, g_w, g_h, &px, &py, &k);
  *gx = px, *gy = g_h - 1 - py;
}
