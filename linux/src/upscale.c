// The render scale and low-latency presentation on Linux: the Mac's switches (the installer's Picture group), done by
// the shell around the game's frame.
//
// RS_METAL_SCALE=N (50 to 100; shims/platform/include/rsp_scale.h): the game renders at N% of the window's size in
// each direction (the engine is told that size: rsp_set_render_scale), into the bottom left of the back buffer, and
// this scales that part up to the whole window before the overlay is drawn, so the mods' text stays sharp. Less GPU
// work for a softer picture. RS_METAL_UPSCALE=0 scales it bilinearly, as the Mac does without MetalFX; else with a
// Catmull-Rom (bicubic) filter, sharper than bilinear, in nine bilinear taps, its overshoot clamped.
//
// RS_METAL_DRAWABLES=2, with vertical sync: after each swap the shell waits for the GPU to finish that frame before it
// starts the next, so no frame is queued behind the one on its way to the screen and the next one is made from
// input that much newer (the Mac: two drawables in place of three). Without it, or 3, the driver's own queue.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "gl_pass.h"
#include "rsl.h"
#include "rsp_scale.h"

double rsl_render_scale(void) { return rsp_metal_scale(); }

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
    fprintf(stderr, "[rs-rearmed] render scale %.0f%% (RS_METAL_SCALE): %dx%d to %dx%d, %s\n", scale * 100, ew, eh,
            width, height, !ready ? "not to be had" : bilinear ? "bilinear (RS_METAL_UPSCALE=0)" : "bicubic");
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
static int low_latency(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_METAL_DRAWABLES");
    on = e && atoi(e) == 2;
    if (on) fprintf(stderr, "[rs-rearmed] low-latency presentation (RS_METAL_DRAWABLES=2): each frame finished before the next\n");
  }
  return on;
}

void rsl_after_swap(int vsync) {
  if (!vsync || !low_latency() || !rsl_gl_calls("low-latency presentation")) return;
  GLsync fence = p_glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (!fence) return;
  p_glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000ull);  // at most 100 ms: a stall never blocks for long
  p_glDeleteSync(fence);
}
