// HDR inside the game's frame (RS_HDR=auto and glow; docs/linux/DESIGN.md, "HDR"), in libRSSystemGL: the rest of it is
// the shell's (linux/src/hdr.c, hdr_window.c), which says here which level there is and when a frame begins.
//
// Both games make their picture in the same steps: the stage, in textures of the render size; its post effects; one
// opaque draw of all of it into the back buffer; and over that the note highway, the notes, the lyrics and the menus.
// So the draw that puts the stage into the back buffer is where the stage is finished and nothing of the rest is there:
// what it drew is lifted there (rsp_hdr.h's lift), and the rest is drawn over it as it is, at ordinary white.
// picture_gl.c finds that draw (rs_picture_gl_hdr_draw). A lesson's video is a picture on the stage, whose hands and
// guitars would shine: a stage with one on it is not lifted, and the lift is back half a second after it.
//
//   Auto HDR (1): the back buffer has half floats, so that the lifted stage fits in it, and lights the highway adds to
//   it go on above white. The game's own textures and shaders are as they were.
//
//   Real glow (2): the textures the stage is drawn into have half floats too (picture_gl.c, attached for the first time),
//   and nothing on it is cut off at white. A target of 8 bits cut what a shader wrote to 0 to 1, which some of the game's
//   shaders count on: they write alphas up to 24 and colours below 0, which blending over them would spread. So every
//   fragment program ends here with its colour not below 0 and its alpha between 0 and 1. What is drawn over the
//   finished stage is Auto HDR's.
#include "hdr_gl.h"

#include <ctype.h>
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
  rs_hdr_gl = level < 0 ? 0 : level > 2 ? 2 : level;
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
static own g_cut;             // a scene cut off at white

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

GLuint rs_hdr_gl_cut_copy(GLuint texture, int w, int h) {
  static GLuint from;
  MESA_FN(gen_fb, void (*)(GLsizei, GLuint *), "glGenFramebuffers");
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  MESA_FN(attach, void (*)(GLenum, GLenum, GLenum, GLuint, GLint), "glFramebufferTexture2D");
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  MESA_FN(is_enabled, GLboolean (*)(GLenum), "glIsEnabled");
  MESA_FN(disable, void (*)(GLenum), "glDisable");
  MESA_FN(enable, void (*)(GLenum), "glEnable");
  GLint draw = 0, read = 0;
  if (!own_make(&g_cut, w, h, GL_RGBA8, GL_LINEAR)) return texture;
  get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
  get_integerv(GL_READ_FRAMEBUFFER_BINDING, &read);
  if (!from) gen_fb(1, &from);
  bind_fb(GL_READ_FRAMEBUFFER, from);
  attach(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  GLboolean scissor = is_enabled(GL_SCISSOR_TEST);  // (a blit is scissored)
  if (scissor) disable(GL_SCISSOR_TEST);
  copy(from, g_cut.fbo, w, h);
  if (scissor) enable(GL_SCISSOR_TEST);
  bind_fb(GL_READ_FRAMEBUFFER, (GLuint)read);
  bind_fb(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
  return g_cut.tex;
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
  if (!g_now.lift) {
    if (g_video) rs_hdr_gl_cut(1);  // (nor does a video's picture go above white in Real glow)
    return;
  }
  // (Auto HDR's ends at white, so 10 bits hold it, for half the memory's work; a copy needs FBO's own format, for its
  // samples to be resolved. The mean samples it between its pixels.)
  own_make(&g_stage, w, h, alone && rs_hdr_gl == 1 ? GL_RGB10_A2 : GL_RGBA16F, GL_LINEAR);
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
  if (!g_now.lift) {
    rs_picture_gl_hdr_cut();
    return;
  }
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
    uniform1f(u_noise, rs_hdr_gl == 1 ? 1.0f / 255 : 0);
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

// --- the programs' end (Real glow) ---
// (the most a colour can be, 64, is far past any light of the game's: it keeps an infinity from spreading)

// Past a comment, or a space
static const char *skip(const char *p, const char *end) {
  while (p < end && (isspace((unsigned char)*p) || *p == '#')) {
    if (*p == '#')
      while (p < end && *p != '\n') p++;
    else p++;
  }
  return p;
}

static int name_char(char c) { return isalnum((unsigned char)c) || c == '_' || c == '$'; }

char *rs_hdr_gl_arb(const char *text, int n, int *out) {
  static const char name[] = "rs_hdr_c", result[] = "result.color";
  static const char tail[] =
      "MAX rs_hdr_c.xyz, rs_hdr_c, rs_hdr_k.x;\nMIN rs_hdr_c.xyz, rs_hdr_c, rs_hdr_k.y;\n"
      "MOV_SAT rs_hdr_c.w, rs_hdr_c.w;\nMOV result.color, rs_hdr_c;\n";
  if (n < 10 || memcmp(text, "!!ARBfp1.0", 10)) return NULL;
  const char *end = text + n, *p = skip(text + 10, end), *last = NULL;
  while (end - p > 6 && !memcmp(p, "OPTION", 6)) {  // (the options come first)
    while (p < end && *p != ';') p++;
    if (p < end) p++;
    p = skip(p, end);
  }
  const char *body = p;
  // the end of the program, and how often it names its colour
  int named = 0;
  for (p = body; p < end;) {
    p = skip(p, end);
    if (p >= end) break;
    if (!name_char(*p)) {
      p++;
      continue;
    }
    const char *w = p;
    while (p < end && (name_char(*p) || *p == '.')) p++;
    size_t len = (size_t)(p - w);
    if (len == 3 && !memcmp(w, "END", 3)) {
      last = w;
      break;
    }
    if (len >= sizeof result - 1 && !memcmp(w, result, sizeof result - 1)) {
      // (result.color alone or with a mask: not result.color[n] or .back)
      if (len > sizeof result - 1 && (w[sizeof result - 1] != '.' || !strchr("xyzwrgba", w[sizeof result]) || len > sizeof result + 4))
        return NULL;
      if (p < end && *skip(p, end) == '[') return NULL;
      named++;
    }
  }
  if (!last || !named) return NULL;
  char *made = malloc((size_t)n + 256), *o = made;
  if (!made) return NULL;
  memcpy(o, text, (size_t)(body - text)), o += body - text;
  o += sprintf(o, "\nTEMP rs_hdr_c;\nPARAM rs_hdr_k = { 0, 64, 0, 0 };\n");
  for (p = body; p < last;) {
    if (*p == '#') {  // a comment as it is
      while (p < last && *p != '\n') *o++ = *p++;
      continue;
    }
    if ((size_t)(last - p) >= sizeof result - 1 && !memcmp(p, result, sizeof result - 1) && (p == body || !name_char(p[-1]))) {
      memcpy(o, name, sizeof name - 1), o += sizeof name - 1, p += sizeof result - 1;
      continue;
    }
    *o++ = *p++;
  }
  memcpy(o, tail, sizeof tail - 1), o += sizeof tail - 1;
  memcpy(o, last, (size_t)(end - last)), o += end - last;
  *out = (int)(o - made);
  return made;
}

char *rs_hdr_gl_glsl(int count, const char *const *text, const GLint *length) {
  static const char tail[] =
      "\nvoid main() {\n  rs_hdr_main();\n"
      "  gl_FragColor = vec4(min(max(gl_FragColor.rgb, 0.0), 64.0), clamp(gl_FragColor.a, 0.0, 1.0));\n}\n";
  size_t n = 0;
  for (int i = 0; i < count; i++) n += length && length[i] >= 0 ? (size_t)length[i] : strlen(text[i]);
  char *whole = malloc(n + 1), *made = NULL;
  if (!whole) return NULL;
  size_t o = 0;
  for (int i = 0; i < count; i++) {
    size_t l = length && length[i] >= 0 ? (size_t)length[i] : strlen(text[i]);
    memcpy(whole + o, text[i], l), o += l;
  }
  whole[n] = 0;
  // `main`, the one place it is a function's name outside a comment; and nothing written but gl_FragColor
  char *at = NULL;
  int colour = 0, more = 0;
  for (char *p = whole; *p;) {
    if (p[0] == '/' && p[1] == '/') {
      while (*p && *p != '\n') p++;
    } else if (p[0] == '/' && p[1] == '*') {
      char *e = strstr(p + 2, "*/");
      p = e ? e + 2 : p + strlen(p);
    } else if (isalpha((unsigned char)*p) || *p == '_') {
      char *w = p;
      while (isalnum((unsigned char)*p) || *p == '_') p++;
      size_t len = (size_t)(p - w);
      if (len == 4 && !memcmp(w, "main", 4)) more += at != NULL, at = w;
      else if (len == 12 && !memcmp(w, "gl_FragColor", 12)) colour = 1;
      else if (len == 11 && !memcmp(w, "gl_FragData", 11)) more++;
    } else {
      p++;
    }
  }
  if (at && colour && !more && (made = malloc(n + sizeof tail + 8))) {
    size_t before = (size_t)(at - whole);
    memcpy(made, whole, before);
    o = before + (size_t)sprintf(made + before, "rs_hdr_");
    memcpy(made + o, whole + before, n - before), o += n - before;
    memcpy(made + o, tail, sizeof tail);
  }
  free(whole);
  return made;
}
