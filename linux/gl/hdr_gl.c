// HDR inside the game's frame (RS_HDR=auto; docs/linux/DESIGN.md, "HDR"), in libRSSystemGL: the rest of it is
// the shell's (linux/src/hdr.c, hdr_window.c), which says here which level there is and when a frame begins.
//
// Both games make their picture in the same steps: the stage, in textures of the render size; its post effects; one
// opaque draw of all of it into the back buffer; and over that the note highway, the notes, the lyrics and the menus.
// So the draw that puts the stage into the back buffer is where the stage is finished and nothing of the rest is there:
// what it drew is lifted there (rsp_hdr.h's lift), and the rest is drawn over it as it is, at ordinary white.
// picture_gl.c finds that draw (rs_picture_gl_hdr_draw). A lesson's video is a picture on the stage, whose hands and
// guitars would shine: a stage with one on it is not lifted, and the lift is back half a second after it.
//
// The back buffer has half floats, so that the lifted stage fits in it, and lights the highway adds to it go on above
// white. The game's own textures and shaders are as they were.
#include "hdr_gl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rsp_hdr.h"

#define EXPORT __attribute__((visibility("default")))

void *rs_system_gl_find(const char *name);
#define MESA_FN(var, type, name)  \
  static __typeof__(type) var;     \
  if (!var) var = (__typeof__(type))rs_system_gl_find(name)

int rs_hdr_gl;
static float g_top = 1;          // this frame's lift, 1 none
static int g_over;               // its stage is finished
static int g_video;              // and had a video on it
static float g_share = 1;        // of the lift there is: none with a video, then more with each frame
static unsigned long g_frames, g_lifts;  // the frames with a lift to be had, and those that got it

// The shell's: the level, before the game makes a texture (0 again: for the tests)
EXPORT void rs_system_gl_hdr(int level) {
  rs_hdr_gl = level != 0;
  rs_picture_gl_hdr_cut();
}

// The shell's: a frame of the game's begins, whose stage is lifted up to TOP times its light
EXPORT void rs_system_gl_hdr_frame(float top) {
  g_share = g_video ? 0 : g_share < 1 - 1.0f / 32 ? g_share + 1.0f / 32 : 1;
  g_top = 1 + (top - 1) * g_share, g_over = g_video = 0;
  rs_picture_gl_hdr_cut();
  if (g_top > 1.001f && ++g_frames == 3600 && !g_lifts)  // (the log's word on why nothing is brighter)
    fprintf(stderr, "[rs-gl] HDR: no stage found to lift in %lu frames\n", g_frames);
}

// For the tests: how many frames' stages have been lifted
EXPORT unsigned long rs_system_gl_hdr_lifts(void) { return g_lifts; }

int rs_hdr_gl_over(void) { return g_over; }
void rs_hdr_gl_video(void) { g_video = 1, g_top = 1; }

void rs_hdr_gl_cut(int on) {
  static int is;  // (the driver's default: a target of 8 bits cuts, a float one doesn't)
  if (on == is) return;
  MESA_FN(clamp, void (*)(GLenum, GLenum), "glClampColor");
  clamp(GL_CLAMP_FRAGMENT_COLOR, on ? GL_TRUE : GL_FIXED_ONLY);
  is = on;
}

// --- textures of ours, each with a framebuffer over it ---
typedef struct {
  GLuint tex, fbo;
  int w, h;
  GLint internal;
} own;

static int own_make(own *o, int w, int h, GLint internal, GLint filter) {
  if (o->fbo && o->w == w && o->h == h && o->internal == internal) return 1;
  MESA_FN(gen_tex, void (*)(GLsizei, GLuint *), "glGenTextures");
  MESA_FN(bind_tex, void (*)(GLenum, GLuint), "glBindTexture");
  MESA_FN(image, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), "glTexImage2D");
  MESA_FN(param, void (*)(GLenum, GLenum, GLint), "glTexParameteri");
  MESA_FN(gen_fb, void (*)(GLsizei, GLuint *), "glGenFramebuffers");
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  MESA_FN(attach, void (*)(GLenum, GLenum, GLenum, GLuint, GLint), "glFramebufferTexture2D");
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  MESA_FN(bind_buffer, void (*)(GLenum, GLuint), "glBindBuffer");
  GLint tex_was = 0, fb_was = 0, pbo = 0;
  get_integerv(GL_TEXTURE_BINDING_2D, &tex_was);
  get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb_was);
  get_integerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &pbo);
  if (pbo) bind_buffer(GL_PIXEL_UNPACK_BUFFER, 0);
  if (!o->tex) gen_tex(1, &o->tex);
  bind_tex(GL_TEXTURE_2D, o->tex);
  image(GL_TEXTURE_2D, 0, internal, w, h, 0, GL_RGBA, internal == GL_RGBA8 ? GL_UNSIGNED_BYTE : GL_HALF_FLOAT, NULL);
  param(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  param(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  param(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  param(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  bind_tex(GL_TEXTURE_2D, (GLuint)tex_was);
  if (pbo) bind_buffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)pbo);
  if (!o->fbo) gen_fb(1, &o->fbo);
  bind_fb(GL_DRAW_FRAMEBUFFER, o->fbo);
  attach(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o->tex, 0);
  bind_fb(GL_DRAW_FRAMEBUFFER, (GLuint)fb_was);
  o->w = w, o->h = h, o->internal = internal;
  return 1;
}

static own g_stage;           // the stage as the game finished it
static own g_mean[3];         // its largest channels' mean, over 8 x 8 pixels, 8 x 8 of those, and a sixth of its height

// The colours of the framebuffer FROM into INTO, both W x H, with no scissor test on
static void copy(GLuint from, GLuint into, int w, int h) {
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  MESA_FN(blit, void (*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum), "glBlitFramebuffer");
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  GLint read = 0;
  get_integerv(GL_READ_FRAMEBUFFER_BINDING, &read);
  bind_fb(GL_READ_FRAMEBUFFER, from);
  bind_fb(GL_DRAW_FRAMEBUFFER, into);
  blit(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  bind_fb(GL_READ_FRAMEBUFFER, (GLuint)read);
}

// --- the lift ---
static GLuint program(const char *fragment) {
  MESA_FN(create_shader, GLuint(*)(GLenum), "glCreateShader");
  MESA_FN(source, void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *), "glShaderSource");
  MESA_FN(compile, void (*)(GLuint), "glCompileShader");
  MESA_FN(create, GLuint(*)(void), "glCreateProgram");
  MESA_FN(attach, void (*)(GLuint, GLuint), "glAttachShader");
  MESA_FN(link, void (*)(GLuint), "glLinkProgram");
  MESA_FN(get, void (*)(GLuint, GLenum, GLint *), "glGetProgramiv");
  MESA_FN(get_log, void (*)(GLuint, GLsizei, GLsizei *, GLchar *), "glGetProgramInfoLog");
  MESA_FN(delete_shader, void (*)(GLuint), "glDeleteShader");
  static const char *vertex =
      "#version 120\nvarying vec2 v_uv;\n"
      "void main() { v_uv = gl_Vertex.xy * 0.5 + 0.5; gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); }\n";
  GLuint vs = create_shader(GL_VERTEX_SHADER), fs = create_shader(GL_FRAGMENT_SHADER), p = create();
  source(vs, 1, &vertex, NULL), compile(vs);
  source(fs, 1, &fragment, NULL), compile(fs);
  attach(p, vs), attach(p, fs), link(p);
  delete_shader(vs), delete_shader(fs);
  GLint ok = 0;
  get(p, GL_LINK_STATUS, &ok);
  if (ok) return p;
  char log[1024] = "";
  get_log(p, sizeof log, NULL, log);
  fprintf(stderr, "[rs-gl] HDR: a shader is not to be had: %s\n", log);
  return 0;
}

// One triangle over all of FBO. (In immediate mode: no vertex array or buffer of the game's is touched.)
static void over(GLuint fbo, int w, int h) {
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  MESA_FN(viewport, void (*)(GLint, GLint, GLsizei, GLsizei), "glViewport");
  MESA_FN(begin, void (*)(GLenum), "glBegin");
  MESA_FN(vertex, void (*)(GLfloat, GLfloat), "glVertex2f");
  MESA_FN(end, void (*)(void), "glEnd");
  bind_fb(GL_DRAW_FRAMEBUFFER, fbo);
  viewport(0, 0, w, h);
  begin(GL_TRIANGLES);
  vertex(-1, -1), vertex(3, -1), vertex(-1, 3);
  end();
}

static struct {
  GLuint fbo;
  int w, h, alone, lift;
} g_now;  // the stage being ended

void rs_hdr_gl_lift_begin(GLuint fbo, int w, int h, int alone) {
  g_now.fbo = fbo, g_now.w = w, g_now.h = h, g_now.alone = alone, g_now.lift = g_top > 1.001f;
  if (!g_now.lift) return;
  // (The stage ends at white, so 10 bits hold it, for half the memory's work; a copy needs FBO's own format, for its
  // samples to be resolved. The mean samples it between its pixels.)
  own_make(&g_stage, w, h, alone ? GL_RGB10_A2 : GL_RGBA16F, GL_LINEAR);
  if (!alone) return;
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  bind_fb(GL_DRAW_FRAMEBUFFER, g_stage.fbo);
}

void rs_hdr_gl_lift_end(void) {
  static GLuint mean, lift;
  static GLint u_step, u_first, u_top, u_noise, u_size;
  static int made;
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  MESA_FN(use, void (*)(GLuint), "glUseProgram");
  MESA_FN(location, GLint (*)(GLuint, const GLchar *), "glGetUniformLocation");
  MESA_FN(uniform1i, void (*)(GLint, GLint), "glUniform1i");
  MESA_FN(uniform1f, void (*)(GLint, GLfloat), "glUniform1f");
  MESA_FN(uniform2f, void (*)(GLint, GLfloat, GLfloat), "glUniform2f");
  MESA_FN(active, void (*)(GLenum), "glActiveTexture");
  MESA_FN(bind_tex, void (*)(GLenum, GLuint), "glBindTexture");
  MESA_FN(push, void (*)(GLbitfield), "glPushAttrib");
  MESA_FN(pop, void (*)(void), "glPopAttrib");
  MESA_FN(disable, void (*)(GLenum), "glDisable");
  MESA_FN(polygon, void (*)(GLenum, GLenum), "glPolygonMode");
  GLuint fbo = g_now.fbo;
  int w = g_now.w, h = g_now.h;
  g_over = 1;
  if (!g_now.lift) return;
  push(GL_ENABLE_BIT | GL_VIEWPORT_BIT | GL_POLYGON_BIT);
  disable(GL_BLEND), disable(GL_DEPTH_TEST), disable(GL_STENCIL_TEST), disable(GL_SCISSOR_TEST);
  disable(GL_ALPHA_TEST), disable(GL_CULL_FACE), disable(GL_FRAMEBUFFER_SRGB);
  polygon(GL_FRONT_AND_BACK, GL_FILL);
  if (!g_now.alone) copy(fbo, g_stage.fbo, w, h);
  rs_hdr_gl_cut(0);  // (what is lifted goes above 1)
  if (!made++) {
    mean = program(RSP_HDR_MEAN_FS), lift = program(RSP_HDR_LIFT_FS);
    u_step = location(mean, "u_step"), u_first = location(mean, "u_first");
    u_top = location(lift, "u_top"), u_noise = location(lift, "u_noise"), u_size = location(lift, "u_mean_size");
    use(lift);
    uniform1i(location(lift, "u_mean"), 1);
  }
  if (mean && lift) {
    // The wide mean, whose pixels are as large as a lamp of the stage and its surroundings: with smaller ones a large
    // lamp's middle counted as a bright part of the picture, and was darker than its rim. In three draws, so that each
    // takes in every pixel of the one before.
    GLuint from = g_stage.tex;
    int size[3][2] = {{(w + 7) / 8, (h + 7) / 8}, {(w + 63) / 64, (h + 63) / 64}, {(w * 6 + h / 2) / h, 6}};
    use(mean);
    active(GL_TEXTURE0);
    for (int k = 0; k < 3; k++) {
      own_make(&g_mean[k], size[k][0], size[k][1], GL_R16F, GL_LINEAR);
      bind_tex(GL_TEXTURE_2D, from);
      uniform1f(u_first, k == 0);
      uniform2f(u_step, 0.25f / (float)size[k][0], 0.25f / (float)size[k][1]);
      over(g_mean[k].fbo, size[k][0], size[k][1]);
      from = g_mean[k].tex;
    }
    use(lift);
    bind_tex(GL_TEXTURE_2D, g_stage.tex);
    active(GL_TEXTURE1);
    bind_tex(GL_TEXTURE_2D, g_mean[2].tex);
    uniform1f(u_top, g_top);
    uniform1f(u_noise, 1.0f / 255);
    uniform2f(u_size, (float)size[2][0], (float)size[2][1]);
    over(fbo, w, h);
  } else if (g_now.alone) {
    copy(g_stage.fbo, fbo, w, h);  // (no shader to be had: the stage as it is)
  }
  bind_fb(GL_DRAW_FRAMEBUFFER, fbo);
  pop();
  rs_picture_gl_hdr_cut();
  if (!g_lifts++ && mean && lift)
    fprintf(stderr, "[rs-gl] HDR: the stage found (%dx%d) and lifted, up to %.2f times its light\n", w, h, g_top);
}
