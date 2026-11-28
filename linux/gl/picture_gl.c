// The picture's options that are the Metal renderer's on the Mac, on Mesa (libRSSystemGL.so, beside system_gl.c):
// the same switches, read as the process starts, and the same rules as shims/opengl/src/metal's.
//
//   RS_METAL_ANISO=N (1-16, default 16): the least anisotropic filtering of a texture the game filters linearly
//   between mipmaps (trilinear or bilinear mipmapped), more than the game's own 1 to 4; 1 keeps the game's. The
//   note highway and the strings are seen at a shallow angle, where plain mipmapping blurs them along their length.
//
// RS_GL_FBO_LOG=1 logs the framebuffers the game makes and what is attached to them (a look at the game's targets).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <GL/gl.h>
#include <GL/glext.h>

#define EXPORT __attribute__((visibility("default")))

void *rs_system_gl_find(const char *name);
// A function of Mesa's, found once
#define MESA_FN(var, type, name)  \
  static __typeof__(type) var;     \
  if (!var) var = (__typeof__(type))rs_system_gl_find(name)

#ifndef GL_TEXTURE_MAX_ANISOTROPY
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#endif

// --- anisotropic filtering ---
static int aniso_min(void) {
  static int v = -1;
  if (v < 0) {
    MESA_FN(get_floatv, void (*)(GLenum, GLfloat *), "glGetFloatv");
    const char *e = getenv("RS_METAL_ANISO");
    int n = e && *e ? atoi(e) : 16;
    v = n < 1 ? 1 : n > 16 ? 16 : n;
    float most = 1;
    get_floatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &most);
    if (most >= 1 && v > most) v = (int)most;
    if (v > 1) fprintf(stderr, "[rs-gl] anisotropic filtering: at least %dx on mipmapped textures (RS_METAL_ANISO)\n", v);
  }
  return v;
}

static int linear_mipmapped(GLint f) { return f == GL_LINEAR_MIPMAP_LINEAR || f == GL_LINEAR_MIPMAP_NEAREST; }
static int aniso_target(GLenum t) { return t == GL_TEXTURE_2D || t == GL_TEXTURE_CUBE_MAP; }

// The min filter set: a linearly mipmapped texture is raised to the least anisotropy, if it has less
EXPORT void glTexParameteri(GLenum target, GLenum pname, GLint param) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLint), "glTexParameteri");
  real(target, pname, param);
  if (pname != GL_TEXTURE_MIN_FILTER || !aniso_target(target) || !linear_mipmapped(param) || aniso_min() <= 1) return;
  MESA_FN(get_param, void (*)(GLenum, GLenum, GLfloat *), "glGetTexParameterfv");
  MESA_FN(set_param, void (*)(GLenum, GLenum, GLfloat), "glTexParameterf");
  float now = 1;
  get_param(target, GL_TEXTURE_MAX_ANISOTROPY, &now);
  if (now < (float)aniso_min()) set_param(target, GL_TEXTURE_MAX_ANISOTROPY, (float)aniso_min());
}

// The game's own anisotropy: no less than the least, on a linearly mipmapped texture
EXPORT void glTexParameterf(GLenum target, GLenum pname, GLfloat param) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLfloat), "glTexParameterf");
  if (pname == GL_TEXTURE_MAX_ANISOTROPY && aniso_target(target) && aniso_min() > 1) {
    MESA_FN(get_param, void (*)(GLenum, GLenum, GLint *), "glGetTexParameteriv");
    GLint min_filter = 0;
    get_param(target, GL_TEXTURE_MIN_FILTER, &min_filter);
    if (linear_mipmapped(min_filter)) param = fmaxf(param, (float)aniso_min());
  }
  real(target, pname, param);
}

// --- a look at the game's targets (RS_GL_FBO_LOG=1) ---
static int fbo_log(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_GL_FBO_LOG");
    on = e && *e == '1';
  }
  return on;
}

static void fbo_say(const char *what, GLuint fbo, GLenum attachment, GLuint object, int is_texture) {
  static int told;
  if (!fbo_log() || told++ > 300) return;
  GLint w = 0, h = 0, fmt = 0;
  if (object && is_texture) {
    MESA_FN(get_level, void (*)(GLuint, GLint, GLenum, GLint *), "glGetTextureLevelParameteriv");
    get_level(object, 0, GL_TEXTURE_WIDTH, &w);
    get_level(object, 0, GL_TEXTURE_HEIGHT, &h);
    get_level(object, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
  } else if (object) {
    MESA_FN(get_rb, void (*)(GLuint, GLenum, GLint *), "glGetNamedRenderbufferParameteriv");
    get_rb(object, GL_RENDERBUFFER_WIDTH, &w);
    get_rb(object, GL_RENDERBUFFER_HEIGHT, &h);
    get_rb(object, GL_RENDERBUFFER_INTERNAL_FORMAT, &fmt);
  }
  fprintf(stderr, "[rs-gl] fbo %u: %s 0x%x <- %s %u, %d x %d, format 0x%x\n", fbo, what, attachment,
          is_texture ? "texture" : "renderbuffer", object, w, h, fmt);
}

static GLuint bound_fbo(void) {
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  GLint b = 0;
  get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &b);
  return (GLuint)b;
}

EXPORT void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLenum, GLuint, GLint), "glFramebufferTexture2D");
  real(target, attachment, textarget, texture, level);
  if (fbo_log()) fbo_say(level ? "texture level" : "texture", bound_fbo(), attachment, texture, 1);
}

EXPORT void glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLenum, GLuint), "glFramebufferRenderbuffer");
  real(target, attachment, rbtarget, rb);
  if (fbo_log()) fbo_say("renderbuffer", bound_fbo(), attachment, rb, 0);
}
