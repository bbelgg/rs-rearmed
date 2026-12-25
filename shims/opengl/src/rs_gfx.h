// Backend-neutral context and presentation API, exported by libRSOpenGL
// (docs/mac/METAL.md). The shell creates its context through this on Metal;
// tests use the offscreen contexts to run the same GL calls on both backends.
#pragma once
#include <OpenGL/CGLTypes.h>
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { RS_GFX_GL = 0, RS_GFX_METAL = 1 } rs_gfx_backend_t;

// RS_GL_BACKEND=gl|metal, read once when libRSOpenGL loads (default metal; on Linux, which has no Metal, gl).
rs_gfx_backend_t rs_gfx_backend(void);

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
// it is, current. NULL on Metal, or with no context current.
rs_gfx_context *rs_gfx_create_current(int w, int h, void (*show)(void *user, unsigned tex, int w, int h), void *user);
// Such a context's caller draws its frame into a texture of its own (Learn & Play's Direct3D 9 back buffer), TEX of w x h
// with nothing in it yet, and that into the default framebuffer at present: with HDR on (RS_HDR; libRSSystemGL's
// rs_system_gl_hdr) TEX and the default framebuffer hold half floats, values above 1 among them. Multisampling goes by
// it too, in an offscreen context as well: TEX's samples don't wait for a clear (linux/gl/picture_gl.c, fill_twin).
void rs_gfx_back_texture(rs_gfx_context *ctx, unsigned tex, int w, int h);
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
