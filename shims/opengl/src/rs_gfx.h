// Backend-neutral context and presentation API, exported by libRSOpenGL
// (docs/mac/METAL.md). The shell creates its context through this on Metal;
// tests use the offscreen contexts to run the same GL calls on both backends.
#pragma once
#include <OpenGL/CGLTypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { RS_GFX_GL = 0, RS_GFX_METAL = 1, RS_GFX_VULKAN = 2 } rs_gfx_backend_t;

// RS_GL_BACKEND=gl|metal|vulkan, read once when libRSOpenGL loads (default metal; on Linux, which has no Metal, gl).
// Vulkan is Linux's alone: a library of its own (src/vk/), opened only when it is asked for. Without it, or without a
// graphics card it can use, the backend is gl, and the log has a line that says why.
rs_gfx_backend_t rs_gfx_backend(void);
#ifdef __linux__
// The choice made again, by a program that reads its settings after libRSOpenGL has loaded: only while no context has
// been made. Returns the backend in force from then on (gl when Vulkan is asked for and can't be had).
rs_gfx_backend_t rs_gfx_select(rs_gfx_backend_t backend);
#endif

typedef struct rs_gfx_context rs_gfx_context;

// A context with no window. Its default framebuffer (name 0) is w x h RGBA8
// with depth 24 / stencil 8 on both backends. Not current until made current.
rs_gfx_context *rs_gfx_create_offscreen(int w, int h);
// Metal: a context presenting into `layer` (a CAMetalLayer *). GL: NULL.
rs_gfx_context *rs_gfx_create_layer(void *layer, int w, int h);
#ifdef __linux__
// Linux: a context over the one current on the calling thread (a window's, made by the caller: its EGL context, which
// libRSSystemGL answers as a foreign one). Its default framebuffer is w x h RGBA8 with depth 24 / stencil 8, its
// colour a texture, and present calls `show` with the context current, the texture and its size, in place of a flush,
// for the caller to draw it into the window and swap. Current on return. Destroying it leaves the caller's context as
// it is, current. NULL on Metal, or with no context current. With Vulkan chosen the backend becomes gl here, with a line
// in the log: this window is OpenGL's, and Vulkan's is rs_gfx_create_window's.
rs_gfx_context *rs_gfx_create_current(int w, int h, void (*show)(void *user, unsigned tex, int w, int h), void *user);
// Such a context's caller draws its frame into a texture of its own (Learn & Play's Direct3D 9 back buffer), TEX of w x h
// with nothing in it yet, and that into the default framebuffer at present: with HDR on (RS_HDR; libRSSystemGL's
// rs_system_gl_hdr, or the Vulkan renderer's window) TEX and the default framebuffer hold half floats, values above 1
// among them. Multisampling goes by
// it too, in an offscreen context as well: TEX's samples don't wait for a clear (linux/gl/picture_gl.c, fill_twin).
void rs_gfx_back_texture(rs_gfx_context *ctx, unsigned tex, int w, int h);

// --- HDR in a window of the Vulkan renderer's (docs/linux/DESIGN.md, "HDR"): where the frames from now on go, as the
// program knows it from the desktop, in rsp_hdr.h's terms.
typedef struct {
    int kind;                // RSP_HDR_*: how the window's values are read
    float room, scale, top;  // the end's u_room and u_scale, and the lift's u_top
    float white, peak;       // with PQ: ordinary white and the brightest, in the signal's nits
    void *change;            // NULL, or what the desktop has to be told together with the next frame (hdr_change)
} rs_gfx_hdr;
enum { RS_GFX_HDR_OFF, RS_GFX_HDR_AUTO, RS_GFX_HDR_GLOW, RS_GFX_HDR_VIVID };  // RS_HDR's levels
// How a window comes to it: not at all; the graphics driver tells the desktop (its HDR10 swapchain); or the program does,
// and the driver, which then has to leave the window's colours alone, says nothing of them.
enum { RS_GFX_HDR_NO, RS_GFX_HDR_DRIVER, RS_GFX_HDR_PROGRAM };

// --- A window the renderer shows its frames in itself: Vulkan's way. OpenGL has rs_gfx_create_current.
// What the renderer asks of the program's window (SDL's calls stay in the program), on the thread that calls the renderer.
typedef struct {
    void *user;  // the window's: a second context with the same one shows in the same window
    // the instance extensions a surface on it needs (VK_KHR_surface, ...); NULL: none to be had
    const char *const *(*extensions)(void *user, unsigned *n);
    // a new surface (VkSurfaceKHR) of INSTANCE (VkInstance) on it; 0: not now
    int (*surface)(void *user, void *instance, uint64_t *surface);
    void (*size)(void *user, int *w, int *h);  // its size in pixels; 0 x 0 while it has none
    // or NULL: a frame is done, shown or not, on the thread that presents: the place for a picture (rs_gfx_read_shown)
    void (*presented)(void *user);
    // HDR: RS_GFX_HDR_*, and 0 leaves the rest unused. With one, on the thread that presents but for hdr_change:
    int hdr;
    int hdr_bits;   // the window's format has to have so many bits a colour; 0: the best to be had
    int hdr_alone;  // for tests: there is no desktop to be told anything
    void (*hdr_way)(void *user, int way, int bits);      // once, before the first frame: RS_GFX_HDR_NO ...
    void (*hdr_next)(void *user, rs_gfx_hdr *next);      // before each of the game's frames
    void (*hdr_change)(void *user, void *change);        // just before the frame goes to the desktop, on another thread
    // The desktop has no queue for frames (Wayland without wp_fifo_manager_v1): with vertical sync the driver's present
    // waits until the one before it has been shown, behind a window no one sees for good
    int holds;
} rs_gfx_window;
// A context whose frames are shown in WIN. Framebuffer 0 is W x H, and present fits it into the window, whatever size
// that has by then: with the render scale's filters, black bars where the shape is another, and RS_METAL_SHARPEN.
// Current on return. NULL when it can't be had: the log has one line that says why, and the backend is gl from then on,
// for the program to make its window again. NULL on OpenGL and Metal.
rs_gfx_context *rs_gfx_create_window(const rs_gfx_window *win, int w, int h);
// How its frames are shown from the next one on, from any thread. VSYNC: each waits for the screen's refresh, else the
// newest is shown. HIDDEN: no one can see the window: frames are drawn and not handed to the desktop, which may hold
// the caller until the window is seen again.
void rs_gfx_window_state(rs_gfx_context *ctx, int vsync, int hidden);
// The game's picture is done, before anything that is drawn over it at the window's own size (the mods' overlay): from
// here to the end of the frame framebuffer 0 is W x H, with the picture scaled to it and sharpened. (A frame without
// this call is fitted and sharpened as it is presented.)
void rs_gfx_scene_end(rs_gfx_context *ctx, int w, int h);
// A present of the texture TEX (GL_TEXTURE_2D, one level, a colour format) in place of framebuffer 0, for a caller that
// has its picture in one: nothing is copied. TOP_DOWN: its first row is the picture's top, as Direct3D has it, and not
// the bottom. 0: nothing done (another kind of texture, a frame rs_gfx_scene_end was called for, OpenGL's window): the
// caller draws it into framebuffer 0 and calls rs_gfx_present.
int rs_gfx_present_texture(rs_gfx_context *ctx, unsigned tex, int top_down);
// A colour grade over all of the frame, as rs_picture_grade has it (linux/src/picture_grade.c): SIZE cubed RGBA floats,
// red fastest; NULL takes it away. On the thread that presents, before the present it is for. 0, or -1.
int rs_gfx_grade(rs_gfx_context *ctx, const float *cube, int size);
// The frame presented last, as shown: rows from the top, 3 bytes a pixel, for the caller to free; NULL: none. On the
// thread that presents, before it draws the next frame. In a window with Auto HDR or Real glow the values are the
// signal's, 16 bits each (uint16_t).
unsigned char *rs_gfx_read_shown(rs_gfx_context *ctx, int *w, int *h);

typedef struct {
    uint64_t sent, seen;  // the number of the frame handed to the desktop last, and of the last one known to be shown
    uint64_t seen_at;     // when that one came on the screen (CLOCK_MONOTONIC, ns); 0: before this call, so not known
    int told;             // the driver tells when a frame is on the screen (VK_KHR_present_wait); else SEEN is what the
                          // graphics card has finished
    int stalled;          // the desktop takes no frames: the window can't be seen
    int idle;             // the graphics card had finished every frame when the wait ended
    uint64_t free_at;     // BEHIND 2: since when it had nothing left to do but the frame handed over last (as seen_at); 0: not known
    uint64_t queued;      // and how long that frame's drawing had to wait for that, ns; 0: it could begin at once
} rs_gfx_screen;
// The wait for the screen: after a present, on its thread, before the game begins its next frame, so that what the game
// reads then, its keys and its clock, is as new as it can be; and outside any lock of the caller's. Until the frame
// presented last is on the screen (BEHIND 0), or the one before it (1: the processor and the graphics card have a refresh
// each), or the one before that (2: and one to spare, for a PC that is late now and then); at most LIMIT_NS. OUT may be
// NULL.
// BEHIND | RS_GFX_LOOK: only looked for that long. A frame that hasn't come by then says nothing of the desktop.
#define RS_GFX_LOOK 0x100
void rs_gfx_wait(rs_gfx_context *ctx, int behind, uint64_t limit_ns, rs_gfx_screen *out);
#endif
void rs_gfx_destroy(rs_gfx_context *ctx);

void rs_gfx_make_current(rs_gfx_context *ctx);  // NULL: none
rs_gfx_context *rs_gfx_current(void);
// Default framebuffer size in pixels (the drawable size for a layer context).
void rs_gfx_resize(rs_gfx_context *ctx, int w, int h);
// Metal layer contexts: the drawable's size, when it is larger than the default framebuffer (a Retina
// screen's backing pixels while the game renders in points). Present scales the frame up to it with
// MetalFX's spatial scaler (macOS 13+; RS_METAL_UPSCALE=0, or without MetalFX: bilinear). Smaller in
// both directions (supersampling: RS_METAL_SCALE above the screen's pixels): present scales it down (rsm_downscale_fs).
// 0 x 0, or neither: the drawable is the framebuffer's size, as before. GL: no-op.
void rs_gfx_set_output_size(rs_gfx_context *ctx, int w, int h);
// A switch changed while the game runs (Adv Display Settings): RS_METAL_SHARPEN, RS_METAL_MSAA,
// RS_METAL_ANISO and RS_METAL_COLORS take VALUE ("" for their default) from the next frame on, for every context.
// Returns 1 for one of those on Metal, 0 for any other (read only as the process starts) and on GL.
int rs_gfx_set_switch(const char *name, const char *value);
#ifdef __linux__
// The default of a switch that depends on the graphics, as its value, for Adv Display Settings' rows: RS_METAL_ANISO's
// (1 on a Raspberry Pi's, else 16). 0 for any other.
int rs_gfx_switch_default(const char *name);
#endif
// End of frame: what flushBuffer does on GL. A layer context presents.
void rs_gfx_present(rs_gfx_context *ctx);
// The CGLLockContext / CGLUnlockContext pair (recursive).
void rs_gfx_lock(rs_gfx_context *ctx);
void rs_gfx_unlock(rs_gfx_context *ctx);
// Safe load: call once, before the game starts loading, from any thread (blocks; the context
// need not be current). Metal: compiles every shader library and pipeline the disk cache's
// manifest lists (libraries linked in earlier runs) on the whole compile pool and waits for them,
// at most max_seconds; on a first run (a small manifest, or the offline shader corpus never
// compiled completely with this cache directory) also the library of every corpus program (a
// few minutes cold; at the timeout those not started are skipped); then throttles the compile pool for the rest of the run, so compiles of
// libraries not known in advance cannot starve the game's loading threads (at most 2 workers at
// utility QoS, or RS_MTL_COMPILE_THREADS; a draw that needs a library at once still compiles it
// on its own thread). Returns 0 when everything is ready (or there was nothing to warm), 1 on
// timeout (the rest goes on in the throttled pool), -1 for no context. GL: no-op, 0.
int rs_gfx_prepare(rs_gfx_context *ctx, double max_seconds);
// rs_gfx_prepare's progress, from any thread: libraries compiled so far and to compile (total can
// grow once, when the corpus warm is decided; both only grow; done <= total). Returns 1 while
// rs_gfx_prepare runs, 0 otherwise (before, after, GL), -1 for no context.
int rs_gfx_prepare_progress(rs_gfx_context *ctx, int *done, int *total);
// Warm-only mode, both editions' --warm-shaders (the installer's shader warm-up: no window, no game;
// docs/mac/METAL.md "Safe load"): an offscreen context opens the disk cache and starts warming its
// manifest; rs_gfx_prepare(max_seconds) compiles that and, by its corpus rule (a small manifest or no
// corpus-warmed record; RS_METAL_CORPUS_WARM overrides), every library of the bundled corpus.
// Metal's own shader cache belongs to the app (bundle identifier and bundle path), so this must run
// in the installed app's executable for the game's later compiles to hit it. Writes to `out`
// "progress F Preparing shaders… N of M" lines (F = N/M, never decreasing) at most every `interval`
// seconds while the counts change, one with F = 1 when it ends (also on a timeout), then a
// "warm-shaders: ..." summary. Returns an exit status: 0 ready (also: nothing to compile), 1 timed
// out (the rest compiles in the game), 2 no Metal context.
int rs_gfx_warm_only(double max_seconds, double interval, FILE *out);
// The progress line's fraction and label as rs_gfx_warm_only prints them: "progress F LABEL" with
// F = max(prev, done/total) (1 when total is 0); returns F.
double rs_gfx_warm_line(char *buf, size_t n, int done, int total, double prev);
// The process is about to end without running atexit handlers (the shell's rsp_exit ends in
// _exit): writes what the Metal disk cache still holds, as exit() would. From any thread, with
// contexts still in use; drops the compiles still queued, so call it last. Waits at most
// max_seconds (a write cut off by the end of the process leaves the previous files). Returns 0
// when done or there is nothing to write, 1 on timeout. GL: no-op, 0.
int rs_gfx_flush_cache(double max_seconds);
// The CGLContextObj the game and CGL calls see: the real one on GL, a token on Metal.
CGLContextObj rs_gfx_cgl(rs_gfx_context *ctx);

#ifdef __linux__
// The contents of a GL buffer of the current context stay in the caller's own memory, all SIZE bytes of it at MEM: a draw
// reads them there, as they are when it is issued. After writing there the caller says so before a draw reads it, by
// glBufferSubData of those very bytes (its data is MEM + its offset), which then copies nothing. It stays so until the
// buffer is deleted or gets another size; glBufferData with no data and the same size leaves it so.
// 1: taken (Vulkan). 0: the buffer is as it was, and GL's calls copy as ever (OpenGL).
int rs_gfx_buffer_memory(unsigned buffer, const void *mem, size_t size);
#endif

// The program glUseProgram last bound in the calling thread's current context
// (0 for none), tracked by libRSOpenGL's wrappers on both backends, so no GL
// query is made. -1 when not known exactly: nothing bound through the shim yet
// in this context, a program that wasn't created and successfully linked
// through the shim, or the bound program was deleted or relinked since. Never
// stale. For the Cg shim (skip a redundant glUseProgram).
int rs_gl_current_program(void);
// For a process that never asks (Learn & Play, whose D3D9 layer keeps track of its own programs): from now on
// glUseProgram goes to the backend with nothing beside it, and the answer is -1. Finding the current context for each
// one costs more than the call itself on Linux.
void rs_gl_untrack_programs(void);

#ifdef __cplusplus
}
#endif
