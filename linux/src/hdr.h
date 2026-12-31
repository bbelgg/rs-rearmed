// HDR (RS_HDR, off by default): the window as the desktop is told of it (hdr_window.c), and the frame's way into it
// (hdr.c), for both Linux programs. The mathematics are shims/platform/include/rsp_hdr.h's; what of it happens inside
// the game's frame is libRSSystemGL's (linux/gl/hdr_gl.c). docs/linux/DESIGN.md, "HDR".
//
//   RS_HDR=vivid  the window as it is without HDR, described as being in the screen's own colours: more saturated on a
//                 wide-colour screen, no brighter (the Mac's RS_METAL_COLORS=vivid, which counts for it here where
//                 RS_HDR isn't set)
//   RS_HDR=auto   the game's picture as made for an ordinary screen, its brightest parts spread into the HDR range
//   RS_HDR=glow   and the values its lights and glows add up to kept above white, where an ordinary picture is cut off
//   RS_HDR_WHITE  ordinary white in nits (50 to 1000), else the desktop's
//   RS_HDR_PEAK   the brightest in nits (100 to 10000), else the screen's as the desktop says, else 1000
// and for tests: RS_HDR_TEST=WHITE,PEAK a screen as the desktop would tell of it, in place of the desktop's own;
// RS_HDR_BITS=10, 16 or 8 the window's format, in place of the first to be had.
//
// It needs a desktop on Wayland that offers color-management-v1. Without one, or with a screen that shows no more than
// white, the picture is the ordinary one, and the log says why.
#ifndef RSL_HDR_H
#define RSL_HDR_H

#include <SDL3/SDL.h>

#include "rs_gfx.h"
#include "rsp_hdr.h"

enum { RSL_HDR_OFF, RSL_HDR_VIVID, RSL_HDR_AUTO, RSL_HDR_GLOW };

// The level asked for (RS_HDR), read once
int rsl_hdr_asked(void);
// Before SDL_Init: with a level asked for in a Wayland session, SDL's window is Wayland's own where it can be, as
// Xwayland has no HDR
void rsl_hdr_prefer_wayland(void);
// The window for the level asked for, and for the desktop there is: SDL_CreateWindow's arguments, its OpenGL attributes
// set here. The first of the formats an HDR one can have (10 bits, half floats, 8 bits) with its context in *CONTEXT, or
// the ordinary one, whose context is left to the caller (NULL).
SDL_Window *rsl_hdr_create_window(const char *title, int w, int h, SDL_WindowFlags flags, SDL_GLContext *context);
// Once its context is made and the window is shown (KWin tells one that isn't of an ordinary screen): what the desktop
// says of the screen, the window's description, and the log's line
void rsl_hdr_start(SDL_Window *window);
// The frame's own thread: whether the game's frames go through hdr.c's passes (Auto HDR and Real glow, in force)
int rsl_hdr_on(void);
// The level in force: RSL_HDR_AUTO, RSL_HDR_GLOW, or RSL_HDR_OFF (vivid too: its frames are the ordinary ones)
int rsl_hdr_level(void);
// The window's going full screen and back (any thread)
void rsl_hdr_fullscreen(int on);

// How the frame being made goes into the window
typedef struct {
  rsp_hdr_plan plan;
  int kind;     // RSP_HDR_ORDINARY, RSP_HDR_PQ or RSP_HDR_GAMMA
  float scale;  // the end shader's u_scale
  float step;   // and u_step
  float end;    // with a gamma: the light its largest value stands for, in nits on the screen
} rsl_hdr_out;
// What the desktop has said since the last frame taken in: where this frame goes. Between frames alone.
const rsl_hdr_out *rsl_hdr_next(void);
// The player's white and peak in nits from the next frame on, 0 the desktop's (the test picture's)
void rsl_hdr_set(float white, float peak);
// What the desktop says of the screen
rsp_hdr_screen rsl_hdr_desk(void);
// The window's format: 10, 16 (half floats) or 8 bits
int rsl_hdr_bits(void);
// What the window's values are, in words for a test's picture (linux/test/hdr_look.py reads them)
const char *rsl_hdr_values(char *text, size_t n);
// Just before the swap: the window's description, where it is another than the last frame's
void rsl_hdr_before_swap(void);

// The Vulkan renderer's window (vk_window.c): what the renderer has to know of it before it opens, the level that can be
// had on this desktop among it; and once it has its context, rsl_hdr_start's part. From then on the renderer asks
void rsl_hdr_vk_window(rs_gfx_window *win);
void rsl_hdr_vk_start(SDL_Window *window);
// Whether the desktop is a Wayland one without a queue for frames (rs_gfx_window::holds), or can't be asked: with HDR
// or without. 0 where SDL goes through anything but Wayland
int rsl_wayland_holds(void);

// --- hdr.c ---
// Tells libRSSystemGL of the level, before the game makes a texture
void rsl_hdr_gl_start(void);
// Before the game's frame (the Mac game's; W x H the window's size): its framebuffer 0 is a half-float one of its own
void rsl_hdr_begin(int w, int h);
// After it: the frame into the window, sharpened, with the mods' overlay and colour grade at ordinary white
void rsl_hdr_end(int w, int h);
// The same for a frame that is a texture already (Learn & Play's: TEX of BW x BH into the rectangle R of the window), and
// after its swap, where the next one goes
void rsl_hdr_show(unsigned tex, int bw, int bh, const int r[4], int w, int h);
void rsl_hdr_after_show(void);

#endif
