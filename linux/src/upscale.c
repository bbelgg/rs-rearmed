// The render scale and low-latency presentation on Linux: the Mac's switches (the installer's Picture group), done by
// the shell around the game's frame.
//
// RS_METAL_SCALE=N (50 to 200; shims/platform/include/rsp_scale.h): the game renders at N% of the window's size in
// each direction (the engine is told that size: rsp_set_render_scale).
// - Below 100 it draws into the bottom left of the back buffer, and this scales that part up to the whole window
//   before the overlay is drawn, so the mods' text stays sharp. Less GPU work for a softer picture.
//   RS_METAL_UPSCALE=0 scales it bilinearly, as the Mac does without MetalFX; else with a Catmull-Rom (bicubic)
//   filter, sharper than bilinear, in nine bilinear taps, its overshoot clamped.
// - Above 100 (supersampling) it draws into a texture of that size that stands in for the window (libRSSystemGL's
//   rs_system_gl_screen, linux/gl/picture_gl.c), and this scales it down to the window before the overlay: each
//   pixel the mean of its footprint in linear light, from four bilinear samples at the middles of the footprint's
//   quarters (at 2:1 exactly its four pixels), as the Mac's rsm_downscale_fs. A cleaner picture for more GPU work.
//
// RS_METAL_SHARPEN=N (0 to 100; Adv Display Settings' Sharpening, at once): the frame shown is sharpened by N%, after
// any scaling and before the overlay, with the Mac's filter (rsm_sharpen_fs): each pixel moved away from its four
// neighbours' mean by N/200, kept within their range, so an edge gets steeper and never rings.
//
// rsl_fit_run draws a texture into a rectangle of the window with the same filters (Learn & Play's back buffer,
// letterboxed in its window): Catmull-Rom up (bilinear with RS_METAL_UPSCALE=0), down in linear light, and pixel for
// pixel at its own size. An HDR frame of either program (hdr.c) goes through it at any render scale.
//
// RS_METAL_DRAWABLES=2, with vertical sync: after each swap the shell waits for the GPU to finish that frame before it
// starts the next, so no frame is queued behind the one on its way to the screen and the next one is made from
// input that much newer (the Mac: two drawables in place of three). Without it, or 3, the driver's own queue.
//
// With vertical sync on Wayland, the frame goes to the GPU before the swap (rsl_before_swap), whatever the switches.
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gl_pass.h"
#include "rsl.h"
#include "rsp_scale.h"

static double g_fit = 1.0;  // RS_RESOLUTION's part of it, in full screen (shell.c)
double rsl_render_scale(void) { return rsp_metal_scale() * g_fit; }

void rsl_render_fit(double fit, int opengl) {
  g_fit = fit;
  // (the OpenGL library tells the picture's own textures by the size the game draws at)
  void (*tell)(double) = opengl ? (void (*)(double))rsl_gl_lib_fn("rs_system_gl_fit") : NULL;
  if (tell) tell(fit);
}

static int upscale_bilinear(void) {
  const char *e = getenv("RS_METAL_UPSCALE");
  return e && *e == '0';
}

static const char *k_bicubic =
    "#version 120\n"
    "uniform sampler2D u_frame;\n"
    "uniform vec2 u_size;\n"  // the game's picture in pixels
    "varying vec2 v_uv;\n"
    // Catmull-Rom in nine bilinear taps (the middle two of each row and column in one tap)
    "void main() {\n"
    "  vec2 p = v_uv * u_size;\n"
    "  vec2 t1 = floor(p - 0.5) + 0.5;\n"
    "  vec2 f = p - t1;\n"
    "  vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));\n"
    "  vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);\n"
    "  vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));\n"
    "  vec2 w3 = f * f * (-0.5 + 0.5 * f);\n"
    "  vec2 w12 = w1 + w2;\n"
    "  vec2 t0 = (t1 - 1.0) / u_size, t3 = (t1 + 2.0) / u_size, t12 = (t1 + w2 / w12) / u_size;\n"
    "  vec3 c = texture2D(u_frame, vec2(t0.x, t0.y)).rgb * w0.x * w0.y\n"
    "         + texture2D(u_frame, vec2(t12.x, t0.y)).rgb * w12.x * w0.y\n"
    "         + texture2D(u_frame, vec2(t3.x, t0.y)).rgb * w3.x * w0.y\n"
    "         + texture2D(u_frame, vec2(t0.x, t12.y)).rgb * w0.x * w12.y\n"
    "         + texture2D(u_frame, vec2(t12.x, t12.y)).rgb * w12.x * w12.y\n"
    "         + texture2D(u_frame, vec2(t3.x, t12.y)).rgb * w3.x * w12.y\n"
    "         + texture2D(u_frame, vec2(t0.x, t3.y)).rgb * w0.x * w3.y\n"
    "         + texture2D(u_frame, vec2(t12.x, t3.y)).rgb * w12.x * w3.y\n"
    "         + texture2D(u_frame, vec2(t3.x, t3.y)).rgb * w3.x * w3.y;\n"
    "  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n"
    "}\n";

static const char *k_downscale =
    "#version 120\n"
    "uniform sampler2D u_frame;\n"
    "uniform vec2 u_px;\n"      // one pixel of the window, in the texture's coordinates
    "uniform vec2 u_origin;\n"  // the corner of the window's rectangle it fills (0: the whole window)
    "void main() {\n"
    "  vec2 uv = (gl_FragCoord.xy - u_origin) * u_px, q = u_px * 0.25;\n"
    "  vec3 c = pow(texture2D(u_frame, uv - q).rgb, vec3(2.2)) + pow(texture2D(u_frame, uv + q).rgb, vec3(2.2))\n"
    "         + pow(texture2D(u_frame, uv + vec2(q.x, -q.y)).rgb, vec3(2.2))\n"
    "         + pow(texture2D(u_frame, uv + vec2(-q.x, q.y)).rgb, vec3(2.2));\n"
    "  gl_FragColor = vec4(pow(c * 0.25, vec3(1.0 / 2.2)), 1.0);\n"
    "}\n";

static const char *k_sharpen =
    "#version 120\n"
    "uniform sampler2D u_frame;\n"
    "uniform vec2 u_px;\n"
    "uniform float u_k;\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "  vec3 c = texture2D(u_frame, v_uv).rgb;\n"
    "  vec3 n = texture2D(u_frame, v_uv + vec2(0.0, u_px.y)).rgb, s = texture2D(u_frame, v_uv - vec2(0.0, u_px.y)).rgb;\n"
    "  vec3 e = texture2D(u_frame, v_uv + vec2(u_px.x, 0.0)).rgb, w = texture2D(u_frame, v_uv - vec2(u_px.x, 0.0)).rgb;\n"
    "  vec3 lo = min(c, min(min(n, s), min(e, w))), hi = max(c, max(max(n, s), max(e, w)));\n"
    "  gl_FragColor = vec4(clamp(c + u_k * (4.0 * c - n - s - e - w), lo, hi), 1.0);\n"
    "}\n";

static const char *k_bilinear =
    "#version 120\n"
    "uniform sampler2D u_frame;\n"
    "varying vec2 v_uv;\n"
    "void main() { gl_FragColor = vec4(texture2D(u_frame, v_uv).rgb, 1.0); }\n";

void rsl_upscale_run(int width, int height) {
  static int ready = -1;
  static GLuint program;
  static GLint u_size;
  double scale = rsl_render_scale();
  if (scale >= 1.0 || width <= 0 || height <= 0) return;
  // the engine's size, as rsp_set_display_mode makes it (rsp_engine.c: to_engine)
  int ew = (int)lround(width * scale), eh = (int)lround(height * scale);
  if (ew <= 0 || eh <= 0 || (ew == width && eh == height)) return;
  if (ready < 0 && !rsl_gl_calls("render scale")) ready = 0;
  if (!ready) return;
  rsl_gl_saved s;
  rsl_gl_save(&s);
  if (ready < 0) {
    int bilinear = upscale_bilinear();
    program = rsl_gl_program("render scale", bilinear ? k_bilinear : k_bicubic);
    ready = program != 0;
    if (ready) {
      p_glUseProgram(program);
      p_glUniform1i(p_glGetUniformLocation(program, "u_frame"), RSL_UNIT_FRAME);
      u_size = p_glGetUniformLocation(program, "u_size");
    }
    fprintf(stderr, "[rs-rearmed] render scale %.0f%% (%s): %dx%d to %dx%d, %s\n", scale * 100,
            g_fit < 1.0 ? "RS_RESOLUTION" : "RS_METAL_SCALE", ew, eh, width, height,
            !ready ? "not to be had" : bilinear ? "bilinear (RS_METAL_UPSCALE=0)" : "bicubic");
  }
  if (ready) {
    rsl_gl_copy_frame(ew, eh, GL_LINEAR);  // (the nine taps are bilinear ones)
    p_glUseProgram(program);
    if (u_size >= 0) p_glUniform2f(u_size, (float)ew, (float)eh);
    rsl_gl_draw_over(width, height);
  }
  rsl_gl_restore(&s);
}

// --- low-latency presentation ---
static int g_low_latency = -1;  // -1: as the process started (RS_METAL_DRAWABLES); Adv Display Settings sets it

int rsl_low_latency(void) {
  if (g_low_latency < 0) {
    const char *e = getenv("RS_METAL_DRAWABLES");
    g_low_latency = e && atoi(e) == 2;
    if (g_low_latency) fprintf(stderr, "[rs-rearmed] low-latency presentation (RS_METAL_DRAWABLES=2): each frame finished before the next\n");
  }
  return g_low_latency;
}

// A function of libRSSystemGL's (linux/gl/picture_gl.c), the library the renderer's library loaded, beside this
// program; NULL without it, and before it is loaded.
void *rsl_gl_lib_fn(const char *name) {
  static void *lib;
  if (!lib) {
#ifdef __ANDROID__
    lib =
        dlopen("libRSSystemGL.so", RTLD_NOW | RTLD_LOCAL);  // (the app's library folder: the process is Android's own)
#else
    char exe[4096], path[4200];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
      exe[n] = 0;
      char *slash = strrchr(exe, '/');
      if (slash) *slash = 0;
      snprintf(path, sizeof path, "%s/libRSSystemGL.so", exe);
      lib = dlopen(path, RTLD_NOW | RTLD_NOLOAD);  // (only the one already loaded; until it is, asked again)
    }
#endif
  }
  return lib ? dlsym(lib, name) : NULL;
}

// A switch of libRSSystemGL's (anti-aliasing, texture filtering) changed as the game runs. 1 when taken.
int rsl_gl_set_switch(const char *name, const char *value) {
  static int (*set)(const char *, const char *);
  static int tried;
  if (!tried++) {
    set = (int (*)(const char *, const char *))rsl_gl_lib_fn("rs_system_gl_set_switch");
    if (!set) fprintf(stderr, "[rs-rearmed] the OpenGL library takes no switch as the game runs\n");
  }
  return set ? set(name, value) : 0;
}

// --- supersampling ---
static GLuint (*g_screen_fn)(int, int);
static void (*g_hold_fn)(int);
static GLuint g_screen_tex;  // the game's frame at the render size, 0 none

static int supersample_ready(void) {
  static int ready = -1;
  if (ready < 0) {
    g_screen_fn = (GLuint(*)(int, int))rsl_gl_lib_fn("rs_system_gl_screen");
    g_hold_fn = (void (*)(int))rsl_gl_lib_fn("rs_system_gl_screen_hold");
    ready = g_screen_fn && g_hold_fn && rsl_gl_calls("supersampling");
    if (!ready) fprintf(stderr, "[rs-rearmed] supersampling: not to be had with this OpenGL library\n");
  }
  return ready;
}

void rsl_supersample_begin(int width, int height) {
  double scale = rsl_render_scale();
  if (scale <= 1.0 || width <= 0 || height <= 0 || !supersample_ready()) return;
  // the engine's size, as rsp_set_display_mode makes it (rsp_engine.c: to_engine)
  int ew = (int)lround(width * scale), eh = (int)lround(height * scale);
  static int said;
  GLuint tex = g_screen_fn(ew, eh);
  if (tex && !said++)
    fprintf(stderr, "[rs-rearmed] render scale %.0f%% (RS_METAL_SCALE): %dx%d scaled down to %dx%d (supersampling)\n",
            scale * 100, ew, eh, width, height);
  g_screen_tex = tex;
  g_hold_fn(0);
}

void rsl_supersample_end(int width, int height) {
  static GLuint program;
  static GLint u_px;
  static int made;
  if (!g_screen_tex || width <= 0 || height <= 0) return;
  g_hold_fn(1);  // (the window is the game's 0 again, for this pass, the overlay and the grade)
  rsl_gl_saved s;
  rsl_gl_save(&s);
  if (!made++) {
    program = rsl_gl_program("supersampling", k_downscale);
    if (program) {
      p_glUseProgram(program);
      p_glUniform1i(p_glGetUniformLocation(program, "u_frame"), RSL_UNIT_FRAME);
      u_px = p_glGetUniformLocation(program, "u_px");
    }
  }
  if (program) {
    p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_FRAME);
    p_glBindTexture(GL_TEXTURE_2D, g_screen_tex);
    p_glUseProgram(program);
    p_glUniform2f(u_px, 1.0f / (float)width, 1.0f / (float)height);
    rsl_gl_draw_over(width, height);
  }
  rsl_gl_restore(&s);
}

// --- a texture fitted to a rectangle of the window ---
void rsl_fit_run(unsigned tex, int bw, int bh, const int r[4], int ww, int wh) {
  enum { UP, DOWN, SAME };
  static GLuint program[3];
  static GLint u_size, u_px, u_origin;
  static int made;
  if (!tex || bw <= 0 || bh <= 0 || r[2] <= 0 || r[3] <= 0 || ww <= 0 || wh <= 0 || !rsl_gl_calls("picture")) return;
  rsl_gl_saved s;
  rsl_gl_save(&s);
  if (!made++) {
    program[UP] = upscale_bilinear() ? rsl_gl_program("picture", k_bilinear)
                                     : rsl_gl_program_kept("picture", k_bicubic, "clamp(c, 0.0, 1.0)", "max(c, 0.0)");
    program[DOWN] = rsl_gl_program("picture", k_downscale);
    program[SAME] = rsl_gl_program("picture", k_bilinear);
    for (int k = 0; k < 3; k++)
      if (program[k]) {
        p_glUseProgram(program[k]);
        p_glUniform1i(p_glGetUniformLocation(program[k], "u_frame"), RSL_UNIT_FRAME);
      }
    u_size = program[UP] ? p_glGetUniformLocation(program[UP], "u_size") : -1;
    u_px = program[DOWN] ? p_glGetUniformLocation(program[DOWN], "u_px") : -1;
    u_origin = program[DOWN] ? p_glGetUniformLocation(program[DOWN], "u_origin") : -1;
  }
  int kind = r[2] == bw && r[3] == bh ? SAME : r[2] < bw || r[3] < bh ? DOWN : UP;
  if (program[kind]) {
    p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_FRAME);
    p_glBindTexture(GL_TEXTURE_2D, tex);
    GLint filter = kind == SAME ? GL_NEAREST : GL_LINEAR;  // (the nine taps up and the four down are bilinear ones)
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p_glUseProgram(program[kind]);
    if (kind == UP && u_size >= 0) p_glUniform2f(u_size, (float)bw, (float)bh);
    if (kind == DOWN) {
      p_glUniform2f(u_px, 1.0f / (float)r[2], 1.0f / (float)r[3]);
      p_glUniform2f(u_origin, (float)r[0], (float)r[1]);
    }
    rsl_gl_draw_into(r[0], r[1], r[2], r[3]);
  }
  rsl_gl_restore(&s);
}

// --- sharpening ---
static int g_sharpen = -1;  // percent: as the process started (RS_METAL_SHARPEN); Adv Display Settings sets it

static int sharpen_value(const char *e) {
  int n = e && *e ? atoi(e) : 0;
  return n < 0 ? 0 : n > 100 ? 100 : n;
}

void rsl_set_sharpen(const char *value) {  // (the game's thread, as the frames are)
  int n = sharpen_value(value);
  if (n != g_sharpen) fprintf(stderr, "[rs-rearmed] sharpening %d%% (RS_METAL_SHARPEN), from the next frame on\n", n);
  g_sharpen = n;
}

void rsl_sharpen_run(int width, int height) {
  static GLuint program;
  static GLint u_px, u_k;
  static int made;
  if (g_sharpen < 0) {
    g_sharpen = sharpen_value(getenv("RS_METAL_SHARPEN"));
    if (g_sharpen) fprintf(stderr, "[rs-rearmed] sharpening %d%% (RS_METAL_SHARPEN)\n", g_sharpen);
  }
  if (!g_sharpen || width <= 0 || height <= 0 || !rsl_gl_calls("sharpening")) return;
  rsl_gl_saved s;
  rsl_gl_save(&s);
  if (!made++) {
    program = rsl_gl_program("sharpening", k_sharpen);
    if (program) {
      p_glUseProgram(program);
      p_glUniform1i(p_glGetUniformLocation(program, "u_frame"), RSL_UNIT_FRAME);
      u_px = p_glGetUniformLocation(program, "u_px");
      u_k = p_glGetUniformLocation(program, "u_k");
    }
  }
  if (program) {
    rsl_gl_copy_frame(width, height, GL_NEAREST);
    p_glUseProgram(program);
    p_glUniform2f(u_px, 1.0f / (float)width, 1.0f / (float)height);
    p_glUniform1f(u_k, (float)g_sharpen / 200.0f);
    rsl_gl_draw_over(width, height);
  }
  rsl_gl_restore(&s);
}

void rsl_set_low_latency(int on) {  // (the game's thread, as the frames are)
  g_low_latency = on != 0;
  fprintf(stderr, "[rs-rearmed] low-latency presentation %s, from the next frame on\n", on ? "on" : "off");
}

#ifdef __ANDROID__
int rs_android_waits_now(void);  // android/app/rs_android_pace.c
void rs_android_hud_chip(int waits);
// The frame's end, marked before the swap: a mark made after it can lie behind the wait for the next picture's memory,
// which the screen lets go of at its next refresh, and the processor then waited for that too
static GLsync g_drawn;
#endif
// SDL's swap on Wayland waits for the desktop's frame callback, and only then calls eglSwapBuffers. Until that call Mesa
// keeps the end of the frame's commands, or all of them, to itself: the GPU would idle through the wait and start the
// frame at its end, too late for the next refresh. GNOME 48 then showed each frame for two refreshes, and the half idle
// GPU kept its lowest clock, so it stayed there (30 frames a second at 60 Hz). So the frame is handed over first.
// Elsewhere the swap itself does that before it waits.
void rsl_before_swap(int vsync) {
#ifdef __ANDROID__
  if (vsync && !g_drawn && rsl_low_latency() && rs_android_waits_now() && rsl_gl_calls("low-latency presentation"))
    g_drawn = p_glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
#endif
  static int wayland = -1;
  if (wayland < 0) {
    const char *driver = SDL_GetCurrentVideoDriver();
    wayland = driver && !strcmp(driver, "wayland");
  }
  if (vsync && wayland && rsl_gl_calls("frame hand-over")) p_glFlush();
}

void rsl_after_swap(int vsync) {
#ifdef __ANDROID__
  GLsync fence = g_drawn;
  g_drawn = NULL;
  if (!fence) return;
  rs_android_hud_chip(1);
#else
  if (!vsync || !rsl_low_latency() || !rsl_gl_calls("low-latency presentation")) return;
  GLsync fence = p_glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (!fence) return;
#endif
  p_glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000ull);  // at most 100 ms: a stall never blocks for long
  p_glDeleteSync(fence);
#ifdef __ANDROID__
  rs_android_hud_chip(0);
#endif
}

#ifdef __ANDROID__
void rs_android_hud_show(const char *value);  // android/app/rs_android_app.c
#endif
// A switch of Adv Display Settings changed as the game runs (rsp_live_switch, direct.c; Learn & Play's options menu):
// 1 when it takes effect at once. Low-latency presentation and sharpening are here, and the anti-aliasing and texture
// filtering are libRSSystemGL's (linux/gl/picture_gl.c: rs_system_gl_set_switch); the rest are read as the process
// starts, as their rows say.
int rsl_live_switch(const char *name, const char *value) {
  const char *v = value ? value : "";
  int taken;
  if (!name) return 0;
#ifdef __ANDROID__
  if (!strcmp(name, "RS_HUD")) return rs_android_hud_show(v), 1;
#endif
  if (!strcmp(name, "RS_METAL_DRAWABLES")) {
    rsl_set_low_latency(atoi(v) == 2);
    return 1;
  }
  if (rsl_vk_switch(name, v, &taken)) return taken;  // (the Vulkan renderer sharpens, smooths and filters by itself)
  if (!strcmp(name, "RS_METAL_SHARPEN")) {
    rsl_set_sharpen(v);
    return 1;
  }
  if (!strcmp(name, "RS_METAL_MSAA") || !strcmp(name, "RS_METAL_ANISO")) return rsl_gl_set_switch(name, v);
  return 0;
}
