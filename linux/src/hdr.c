// An HDR frame's way into the window (hdr.h): the game's finished frame, in half floats, scaled to the window's size,
// sharpened, with the mods' overlay and colour grade over it, then encoded for the screen as the window is described
// (hdr_window.c). The passes are the ordinary frame's own (upscale.c, picture_grade.c), drawn into a frame of ours in
// place of the window (gl_pass.c's target), and the last one is rsp_hdr.h's end. What happens in the game's frame, the
// lift of its stage and the values kept above white, is libRSSystemGL's (linux/gl/hdr_gl.c).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "gl_pass.h"
#include "hdr.h"
#include "rsl.h"
#include "rsl_sdl.h"
#include "rsp_platform.h"

static void (*g_gl_frame)(float top);        // libRSSystemGL's: a frame begins, its stage lifted up to TOP
static GLuint (*g_gl_screen)(int w, int h);  // and its framebuffer 0 of our own (supersampling's, linux/gl/picture_gl.c)
static void (*g_gl_hold)(int held);

void rsl_hdr_gl_start(void) {
  void (*level)(int) = (void (*)(int))rsl_gl_lib_fn("rs_system_gl_hdr");
  g_gl_frame = (void (*)(float))rsl_gl_lib_fn("rs_system_gl_hdr_frame");
  g_gl_screen = (GLuint(*)(int, int))rsl_gl_lib_fn("rs_system_gl_screen");
  g_gl_hold = (void (*)(int))rsl_gl_lib_fn("rs_system_gl_screen_hold");
  if (level) level(rsl_hdr_level() == RSL_HDR_GLOW ? 2 : 1);
  else fprintf(stderr, "%s HDR: not to be had with this OpenGL library\n", rsl_sdl_tag);
}

// --- the frame the passes draw into ---
static GLuint g_fbo, g_tex;  // ours, of the window's size, half floats
static int g_w, g_h;
static GLuint g_over;        // a framebuffer over the game's own texture, where that is the window's size already

static GLuint half_float(int w, int h) {
  if (!g_tex) p_glGenTextures(1, &g_tex);
  p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_FRAME);
  p_glBindTexture(GL_TEXTURE_2D, g_tex);
  if (w != g_w || h != g_h) {
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, NULL);
    g_w = w, g_h = h;
  }
  return g_tex;
}

static GLuint over(GLuint *fbo, GLuint tex) {
  if (!*fbo) p_glGenFramebuffers(1, fbo);
  p_glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
  p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  return *fbo;
}

// The last pass: TEX, of the window's size, encoded into the window
static void into_window(GLuint tex, int w, int h, const rsl_hdr_out *out) {
  static GLuint program;
  static GLint u_room, u_scale, u_step, u_kind;
  static int made;
  rsl_gl_saved s;
  rsl_gl_save(&s);
  if (!made++) {
    program = rsl_gl_program("HDR", RSP_HDR_END_FS);
    if (program) {
      p_glUseProgram(program);
      p_glUniform1i(p_glGetUniformLocation(program, "u_frame"), RSL_UNIT_FRAME);
      u_room = p_glGetUniformLocation(program, "u_room");
      u_scale = p_glGetUniformLocation(program, "u_scale");
      u_step = p_glGetUniformLocation(program, "u_step");
      u_kind = p_glGetUniformLocation(program, "u_kind");
    }
  }
  if (program) {
    p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_FRAME);
    p_glBindTexture(GL_TEXTURE_2D, tex);
    p_glUseProgram(program);
    p_glUniform1f(u_room, out->plan.room);
    p_glUniform1f(u_scale, out->scale);
    p_glUniform1f(u_step, out->step);
    p_glUniform1f(u_kind, (GLfloat)out->kind);
    rsl_gl_draw_over(w, h);
  }
  rsl_gl_restore(&s);
}

static const rsl_hdr_out *g_out;  // where the frame being made goes

// The lift that the game's next frame gets: none where the screen shows no more than white
static void next_frame(void) {
  g_out = rsl_hdr_next();
  if (g_gl_frame) g_gl_frame(g_out->kind == RSP_HDR_ORDINARY ? 1 : g_out->plan.top);
}

void rsl_hdr_show(unsigned tex, int bw, int bh, const int r[4], int w, int h) {
  if (!tex || w <= 0 || h <= 0 || !rsl_gl_calls("HDR")) return;
  if (!g_out) g_out = rsl_hdr_next();
  int whole = bw == w && bh == h && !r[0] && !r[1] && r[2] == w && r[3] == h;
  rsl_gl_saved s;
  rsl_gl_save(&s);
  GLuint frame = whole ? tex : half_float(w, h), fbo = over(whole ? &g_over : &g_fbo, frame);
  if (!whole) {
    p_glDisable(GL_SCISSOR_TEST);
    p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p_glClearColor(0, 0, 0, 1);
    p_glClear(GL_COLOR_BUFFER_BIT);  // the bars
  }
  rsl_gl_restore(&s);
  rsl_gl_target(fbo);
  if (!whole) rsl_fit_run(tex, bw, bh, r, w, h);
  rsl_sharpen_run(w, h);
#ifndef RC_GUEST32  // (Learn & Play's overlay is drawn at Present, into the game's frame: win-x86/shims/d3d9)
  if (rsp_overlay_active()) {
    rsp_overlay_set_target(fbo);
    rsp_overlay_run(w, h);
    rsp_overlay_set_target(0);
  }
#endif
  rsl_picture_grade_run(w, h);
  rsl_gl_target(0);
  into_window(frame, w, h, g_out);
}

// --- the Mac game's frame ---
static int g_ew, g_eh;     // the size the engine renders at (rsp_engine.c: to_engine)
static GLuint g_game_tex;  // its frame

void rsl_hdr_begin(int w, int h) {
  next_frame();
  if (!g_gl_screen || !g_gl_hold || w <= 0 || h <= 0) return;
  double scale = rsl_render_scale();
  g_ew = (int)lround(w * scale), g_eh = (int)lround(h * scale);
  g_game_tex = g_gl_screen(g_ew, g_eh);
  g_gl_hold(0);
}

void rsl_hdr_end(int w, int h) {
  if (!g_game_tex) return;
  g_gl_hold(1);
  const int r[4] = {0, 0, w, h};
  rsl_hdr_show(g_game_tex, g_ew, g_eh, r, w, h);
}

// (Learn & Play's presenting thread, once a frame is shown: the next one's)
void rsl_hdr_after_show(void) { next_frame(); }
