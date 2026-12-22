// The game window's rules (lp_window.m), in plain C so the tests run them without AppKit.
#pragma once
#include <stdint.h>

// RS_FULLSCREEN: "1" full screen, "0" windowed, whatever the game asks; unset or empty: -1, the
// game decides.
int lp_force_mode(const char *env);

// A window style the game sets (SetWindowLong GWL_STYLE) is its full screen: WS_POPUP without a
// caption (Fullscreen=1: 0x90000000; Fullscreen=0: WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX).
int lp_style_full(uint32_t style);

// The mode a new device's window starts in: forced, else full screen for a full-screen device
// (Fullscreen=2: the game's own resolution, never a display mode change here) or a back buffer the
// size of the desktop (Fullscreen=1 makes a windowed device the size of the desktop).
int lp_initial_full(int force, int windowed, int w, int h, int dw, int dh);

// The content size in points of a window showing a w x h back buffer at `scale` pixels per point,
// shrunk (aspect kept, whole points) to fit a vw x vh content area; never below 1x1.
void lp_fit_window(int w, int h, double scale, double vw, double vh, double *ow, double *oh);

// A point in a vw x vh view (points, origin top left) -> the pixel of a w x h back buffer shown
// aspect-fit (letterboxed) in it, clamped to the back buffer; *k is the points per pixel.
void lp_view_to_pixels(double px, double py, double vw, double vh, int w, int h, int32_t *x, int32_t *y,
                       double *k);

// RS_WINDOW_ANY_SHAPE, the Mac edition's switch: on unless it starts with 0, n or f. On, the game
// draws at its back buffer's shape and a resized window becomes its resolution; off, 16:9 with bars.
int lp_any_shape(const char *env);

// The game resolution for a window content area of cw x ch points at `scale` game pixels per point
// (whole pixels, at least 1x1, as the Mac shell's whole points); 1 when it is not the w x h back
// buffer the game has now (bw x bh).
int lp_follow_size(double cw, double ch, double scale, int bw, int bh, int *w, int *h);

// The output libRSOpenGL scales a w x h back buffer to (rs_gfx_set_output_size): the back buffer times the screen's
// backing scale over the game's pixels per point (game_scale: 1, or the backing scale with RS_METAL_RETINA=1, at
// RS_METAL_SCALE), and never more than a screen of sw x sh points has pixels (none given: no cap). Fewer pixels than
// that: scaled up (MetalFX); more (supersampling: RS_METAL_SCALE above 100 on a 1x screen or with RS_METAL_RETINA=1,
// or a back buffer larger than the screen): scaled down. 0 when the back buffer has the pixels already, *ow x *oh the
// back buffer's own then.
int lp_output_size(int w, int h, double backing, double game_scale, double sw, double sh, int *ow, int *oh);

// A w x h back buffer shown aspect-fit (letterboxed) in a window of ww x wh pixels: the rectangle it fills, r = x, y
// (from the bottom left, as OpenGL has them), width, height, centred with whole pixels; the bars are the rest.
// The same shape fills the window; nothing to show (a size of 0) gives the whole window.
void lp_letterbox(int w, int h, int ww, int wh, int r[4]);
