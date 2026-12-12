// Learn & Play's face of the iOS app (ios/app/rs_ios.h): the game's window, in place of the Mac app's
// win-x86/app/lp_window.m, and the input to the Win32 seam (win32_input.c). lp_main (win-x86/app/lp_main.c) loads,
// binds and starts the game on a thread of its own, and the game's thread runs the game as on the Mac.
//
// The screen is the game's desktop (lp_screen_size): the screen in landscape at its own shape, without the side
// margins of the Dynamic Island or the notch, 720 pixels high
// (RS_METAL_RETINA=1: in its pixels) at RS_METAL_SCALE's percentage; an iPhone 15 Plus's is 1561x720. The game always
// has the whole screen: a windowed device of another size is asked to take the desktop's (lp_request_resolution, as
// the Mac app does for a resized window), so it draws at the screen's shape with no bars; until it has, the back
// buffer is fitted to the screen keeping its shape. libRSOpenGL scales the frame up to the screen's pixels.
//
// The switches (RS_*, LP_*) come from options.env and settings.env in the app's Documents folder (lp_settings.h), as
// the Mac app's do from its folder.
#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "lp_screen.h"
#include "rs_gfx.h"
#include "rs_ios.h"
#include "rsp_fps.h"
#include "rsp_scale.h"

int lp_main(int argc, char **argv);  // win-x86/app/lp_main.c
void lp_game_shape(int w, int h);    // win32_overrides.c
void d3d9_set_hidden_period(uint64_t ns);
void d3d9_set_fixed_period(uint64_t ns);
void w32_input_release_all(void);
void w32_input_focus(int active);
void w32_input_key(int mac_keycode, int down, uint32_t ch);
void w32_input_mouse_move(int32_t x, int32_t y, int32_t dx, int32_t dy);
void w32_input_mouse_button(int button, int down);
void w32_input_mouse_wheel(int32_t delta);
void w32_input_view_height(int32_t h);
void w32_input_script(void);
int lp_current_menu(char *out, int n);  // win32_overrides.c

const char rs_ios_tag[] = "lp";
const char rs_ios_name[] = "RS Re-ARMed Learn & Play";
const struct rs_ios_key_def rs_ios_search = {"SHIFT", 0x38, 0};  // Shift opens the song search

int rs_ios_start(int argc, char **argv) { return lp_main(argc, argv); }
int rs_ios_menu(char *out, int n) { return lp_current_menu(out, n); }

// lp_main.c's fail_alert: the message, then quit; the calling thread waits for it
void lp_ios_fail(const char *msg) { rs_ios_fail(msg); }

void lp_screen_size(int *w, int *h) {
  static int cw, ch;
  if (!cw) {
    CGSize pts;
    CGFloat backing;
    rs_ios_screen(&pts, &backing);
    double sc = rs_ios_game_scale(backing, pts.height);
    cw = (int)lround(pts.width * sc) & ~1;
    ch = (int)lround(pts.height * sc) & ~1;
  }
  *w = cw;
  *h = ch;
}

// --- the view ---------------------------------------------------------------------------------
static int any_shape(void) {
  static int on = -1;
  if (on < 0) on = lp_any_shape(getenv("RS_WINDOW_ANY_SHAPE"));
  return on;
}

static CAMetalLayer *g_layer;
static rs_gfx_context *g_ctx;
static int g_bw, g_bh;  // the back buffer

// Game pixels fewer than the screen's: libRSOpenGL scales each frame up to the screen's pixels (lp_window.m's set_output)
static void set_output(int w, int h) {
  CGSize pts;
  CGFloat backing;
  rs_ios_screen(&pts, &backing);
  int ow, oh;
  if (g_ctx && lp_output_size(w, h, backing, rs_ios_game_scale(backing, pts.height), pts.width, pts.height, &ow, &oh))
    rs_gfx_set_output_size(g_ctx, ow, oh);
}

// The game's window modes are the Mac's (lp_window.m); here every one of them is the whole screen.
void lp_window_style(uint32_t hwnd, uint32_t style) {
  (void)hwnd;
  (void)style;
}
static int g_windowed = 1;  // the device being made is windowed (d3d9_platform_windowed)
void d3d9_platform_windowed(int windowed) { g_windowed = windowed; }
void lp_request_resolution(uint32_t hwnd, int w, int h);  // win32_overrides.c: at the game's next PeekMessage

void d3d9_platform_resize(uint32_t hwnd, int w, int h) {
  (void)hwnd;
  if (any_shape()) lp_game_shape(w, h);
  dispatch_async(dispatch_get_main_queue(), ^{
    if (w == g_bw && h == g_bh) return;
    g_bw = w;
    g_bh = h;
    set_output(w, h);
    fprintf(stderr, "lp: reset: back buffer %dx%d\n", w, h);
  });
}

static void fixed_rate(void) {
  int fps = rsp_fps();
  d3d9_set_fixed_period(fps ? 1000000000ull / (uint64_t)fps : 0);
}

rs_gfx_context *d3d9_platform_context(uint32_t hwnd, int w, int h) {
  if (any_shape()) lp_game_shape(w, h);
  fixed_rate();
  const char *off = getenv("LP_OFFSCREEN");
  if (off && *off && *off != '0') return rs_gfx_create_offscreen(w, h);
  __block CAMetalLayer *layer = nil;
  rs_ios_on_main(^{
    UIView *v = rs_ios_view;
    [g_layer removeFromSuperlayer];
    layer = [CAMetalLayer layer];
    layer.frame = v.bounds;
    layer.contentsScale = v.window.screen.scale ?: UIScreen.mainScreen.scale;
    layer.contentsGravity = kCAGravityResizeAspect;  // another shape than the screen's: letterboxed
    layer.backgroundColor = UIColor.blackColor.CGColor;
    layer.drawableSize = CGSizeMake(w, h);
    if (rsp_fps()) layer.maximumDrawableCount = 2;
    [v.layer insertSublayer:layer atIndex:0];  // under the key bar
    g_layer = layer;
    g_bw = w;
    g_bh = h;
  });
  w32_input_script();
  rs_ios_follow_menus();
  rs_gfx_context *ctx = rs_gfx_create_layer((__bridge void *)layer, w, h);
  if (ctx)
    rs_ios_on_main(^{
      g_ctx = ctx;
      set_output(w, h);
    });
  int dw, dh;
  lp_screen_size(&dw, &dh);
  fprintf(stderr, "lp: window for HWND 0x%x: back buffer %dx%d (screen %dx%d at %d%%): %s\n", hwnd, w, h, dw, dh,
          (int)lround(rsp_metal_scale() * 100), ctx ? "Metal layer" : "no layer context, offscreen");
  // The whole screen: a windowed device of another size (the Mac copy's Rocksmith.ini says 1280x720) takes the
  // screen's, as a window the Mac's player resizes does; the game then keeps it in Rocksmith.ini. Its full-screen
  // modes are the desktop's size already.
  if (ctx && any_shape() && g_windowed && (w != dw || h != dh)) {
    lp_request_resolution(hwnd, dw, dh);
    fprintf(stderr, "lp: %dx%d asked for as the game's resolution: the screen's shape\n", dw, dh);
  }
  return ctx ? ctx : rs_gfx_create_offscreen(w, h);
}

void rs_ios_view_loaded(UIView *v) { (void)v; }  // the layer comes with the game's device (above)

void rs_ios_layout(UIView *v) {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  g_layer.frame = v.bounds;
  [CATransaction commit];
}

// --- input -------------------------------------------------------------------------------------
void rs_ios_mouse(UIView *v, CGPoint p) {
  CGSize s = v.bounds.size;
  int32_t x, y;
  double k;
  if (!g_bw || !g_bh) return;
  lp_view_to_pixels(p.x, p.y, s.width, s.height, g_bw, g_bh, &x, &y, &k);
  w32_input_view_height(g_bh);
  w32_input_mouse_move(x, y, 0, 0);
}
void rs_ios_button(int button, int down) { w32_input_mouse_button(button, down); }
void rs_ios_wheel(int steps) { w32_input_mouse_wheel(120 * steps); }
void rs_ios_key(int mac_code, int down, uint32_t ch) { w32_input_key(mac_code, down, ch); }
void rs_ios_focus(int active) { w32_input_focus(active); }
void rs_ios_release_all(void) { w32_input_release_all(); }
// In the background iOS lets no GPU work run: the frames keep the display's pace without the layer.
void rs_ios_background(int on) { d3d9_set_hidden_period(on ? 1000000000ull / 60 : 0); }
