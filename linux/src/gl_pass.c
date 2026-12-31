// What the shell's passes over the shown frame share (gl_pass.h).
#include "gl_pass.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RSL_GL_DEFINE(ret, name, args) ret(*p_##name) args;
RSL_GL_CALLS(RSL_GL_DEFINE)

// An OpenGL call by its name: the driver's, or libRSSystemGL's in its place where that has to see it (OpenGL ES, a
// recording: linux/gl/system_gl.c)
void *rsl_gl_proc(const char *name) {
  static void *(*find)(const char *);
  static int known;
  if (!known) {  // (asked again until the library is loaded: rsl_gl_lib_fn)
    int (*through)(void) = (int (*)(void))rsl_gl_lib_fn("rs_system_gl_through");
    if (through && (known = 1) && through()) find = (void *(*)(const char *))rsl_gl_lib_fn("rs_system_gl_find");
  }
  return find ? find(name) : (void *)SDL_GL_GetProcAddress(name);
}

int rsl_gl_calls(const char *who) {
  static int ready = -1;
  if (ready >= 0) return ready;
#define LOAD(ret, name, args) p_##name = (ret(*) args)rsl_gl_proc(#name);
  RSL_GL_CALLS(LOAD)
#define CHECK(ret, name, args)                                                                  \
  if (!p_##name) {                                                                              \
    fprintf(stderr, "[rs-rearmed] %s: no %s in this OpenGL: the frame is left alone\n", who, #name); \
    return ready = 0;                                                                           \
  }
  RSL_GL_CALLS(CHECK)
  return ready = 1;
}

static GLuint g_target;  // the framebuffer the passes draw into: 0 the window's

void rsl_gl_target(GLuint fbo) { g_target = fbo; }

void rsl_gl_save(rsl_gl_saved *s) {
  p_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s->draw_fb);
  p_glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &s->read_fb);
  p_glGetIntegerv(GL_CURRENT_PROGRAM, &s->program);
  p_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &s->vao);
  p_glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->array_buf);
  p_glGetIntegerv(GL_ACTIVE_TEXTURE, &s->active);
  p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_FRAME);
  p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &s->unit_frame);
  p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_CUBE);
  p_glGetIntegerv(GL_TEXTURE_BINDING_3D, &s->unit_cube);
  p_glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &s->unpack_buf);
  p_glGetIntegerv(GL_UNPACK_ALIGNMENT, &s->unpack_align);
  p_glGetIntegerv(GL_UNPACK_ROW_LENGTH, &s->unpack_row);
  p_glGetIntegerv(GL_UNPACK_IMAGE_HEIGHT, &s->unpack_height);
  p_glGetIntegerv(GL_VIEWPORT, s->viewport);
  p_glGetIntegerv(GL_POLYGON_MODE, s->polygon);
  p_glGetBooleanv(GL_BLEND, &s->blend);
  p_glGetBooleanv(GL_DEPTH_TEST, &s->depth);
  p_glGetBooleanv(GL_SCISSOR_TEST, &s->scissor);
  p_glGetBooleanv(GL_CULL_FACE, &s->cull);
  p_glGetBooleanv(GL_STENCIL_TEST, &s->stencil);
  p_glGetBooleanv(GL_ALPHA_TEST, &s->alpha);  // fixed-function, but it applies to a GLSL program's output too
  p_glGetBooleanv(GL_FRAMEBUFFER_SRGB, &s->srgb);
  p_glGetBooleanv(GL_COLOR_WRITEMASK, s->mask);
  // the window's own read and draw buffers, which belong to framebuffer 0
  p_glBindFramebuffer(GL_FRAMEBUFFER, g_target);
  p_glGetIntegerv(GL_READ_BUFFER, &s->read_buf);
  p_glGetIntegerv(GL_DRAW_BUFFER, &s->draw_buf);
  p_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
  p_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  p_glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  p_glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
}

static void enable(GLenum cap, GLboolean on) { (on ? p_glEnable : p_glDisable)(cap); }

void rsl_gl_restore(const rsl_gl_saved *s) {
  p_glBindFramebuffer(GL_FRAMEBUFFER, g_target);
  p_glReadBuffer((GLenum)s->read_buf);
  p_glDrawBuffer((GLenum)s->draw_buf);
  p_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)s->read_fb);
  p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)s->draw_fb);
  p_glUseProgram((GLuint)s->program);
  p_glBindVertexArray((GLuint)s->vao);
  p_glBindBuffer(GL_ARRAY_BUFFER, (GLuint)s->array_buf);
  p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_FRAME);
  p_glBindTexture(GL_TEXTURE_2D, (GLuint)s->unit_frame);
  p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_CUBE);
  p_glBindTexture(GL_TEXTURE_3D, (GLuint)s->unit_cube);
  p_glActiveTexture((GLenum)s->active);
  p_glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)s->unpack_buf);
  p_glPixelStorei(GL_UNPACK_ALIGNMENT, s->unpack_align);
  p_glPixelStorei(GL_UNPACK_ROW_LENGTH, s->unpack_row);
  p_glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, s->unpack_height);
  p_glViewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
  p_glPolygonMode(GL_FRONT_AND_BACK, (GLenum)s->polygon[0]);
  enable(GL_BLEND, s->blend);
  enable(GL_DEPTH_TEST, s->depth);
  enable(GL_SCISSOR_TEST, s->scissor);
  enable(GL_CULL_FACE, s->cull);
  enable(GL_STENCIL_TEST, s->stencil);
  enable(GL_ALPHA_TEST, s->alpha);
  enable(GL_FRAMEBUFFER_SRGB, s->srgb);
  p_glColorMask(s->mask[0], s->mask[1], s->mask[2], s->mask[3]);
}

static const char *k_vertex =
    "#version 120\n"
    "attribute vec2 a_pos;\n"
    "varying vec2 v_uv;\n"
    "void main() { v_uv = a_pos * 0.5 + 0.5; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";

static GLuint shader(const char *who, GLenum kind, const char *src) {
  GLuint s = p_glCreateShader(kind);
  GLint ok = 0;
  p_glShaderSource(s, 1, &src, NULL);
  p_glCompileShader(s);
  p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024] = "";
    p_glGetShaderInfoLog(s, sizeof log, NULL, log);
    fprintf(stderr, "[rs-rearmed] %s: a shader did not compile: %s\n", who, log);
    p_glDeleteShader(s);
    return 0;
  }
  return s;
}

GLuint rsl_gl_program(const char *who, const char *fragment) {
  GLuint vs = shader(who, GL_VERTEX_SHADER, k_vertex), fs = vs ? shader(who, GL_FRAGMENT_SHADER, fragment) : 0;
  if (!vs || !fs) return 0;
  GLuint p = p_glCreateProgram();
  p_glAttachShader(p, vs);
  p_glAttachShader(p, fs);
  p_glBindAttribLocation(p, 0, "a_pos");
  p_glLinkProgram(p);
  p_glDeleteShader(vs);
  p_glDeleteShader(fs);
  GLint ok = 0;
  p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[1024] = "";
    p_glGetProgramInfoLog(p, sizeof log, NULL, log);
    fprintf(stderr, "[rs-rearmed] %s: the program did not link: %s\n", who, log);
    return 0;
  }
  return p;
}

GLuint rsl_gl_program_kept(const char *who, const char *fragment, const char *cut, const char *kept) {
  const char *at = g_target ? strstr(fragment, cut) : NULL;
  if (!at) return rsl_gl_program(who, fragment);
  size_t n = strlen(fragment) + strlen(kept) + 1;
  char *text = malloc(n);
  if (!text) return 0;
  snprintf(text, n, "%.*s%s%s", (int)(at - fragment), fragment, kept, at + strlen(cut));
  GLuint p = rsl_gl_program(who, text);
  free(text);
  return p;
}

// The triangle over the frame: its corners at (-1, -1), (3, -1), (-1, 3)
static GLuint triangle(void) {
  static GLuint vao;
  if (vao) return vao;
  static const GLfloat tri[6] = {-1, -1, 3, -1, -1, 3};
  GLuint vbo;
  p_glGenVertexArrays(1, &vao);
  p_glBindVertexArray(vao);
  p_glGenBuffers(1, &vbo);
  p_glBindBuffer(GL_ARRAY_BUFFER, vbo);
  p_glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
  p_glEnableVertexAttribArray(0);
  p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
  return vao;
}

void rsl_gl_draw_over(int w, int h) { rsl_gl_draw_into(0, 0, w, h); }

void rsl_gl_draw_into(int x, int y, int w, int h) {
  p_glBindVertexArray(triangle());
  if (!g_target) {
    p_glReadBuffer(GL_BACK);
    p_glDrawBuffer(GL_BACK);
  }
  p_glViewport(x, y, w, h);
  p_glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
  p_glDisable(GL_BLEND);
  p_glDisable(GL_DEPTH_TEST);
  p_glDisable(GL_SCISSOR_TEST);
  p_glDisable(GL_CULL_FACE);
  p_glDisable(GL_STENCIL_TEST);
  p_glDisable(GL_ALPHA_TEST);
  p_glDisable(GL_FRAMEBUFFER_SRGB);
  p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  p_glDrawArrays(GL_TRIANGLES, 0, 3);
}

void rsl_gl_copy_frame(int w, int h, GLint filter) {
  static GLuint tex;
  static int tw, th;
  static GLint tf = -1;
  static GLint format;
  GLint want = g_target ? GL_RGBA16F : GL_RGBA8;
  if (!tex) p_glGenTextures(1, &tex);
  p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_FRAME);
  p_glBindTexture(GL_TEXTURE_2D, tex);
  if (w != tw || h != th || want != format) {
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p_glTexImage2D(GL_TEXTURE_2D, 0, want, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    tw = w, th = h, format = want;
  }
  if (filter != tf) {
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    tf = filter;
  }
  if (!g_target) p_glReadBuffer(GL_BACK);
  p_glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
}
