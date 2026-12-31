// OpenGL ES 3 in the driver's place (RS_GL_ES=1): libRSSystemGL.so is Apple's OpenGL 2.1 to libRSOpenGL, and here what
// that needs and OpenGL ES has not is made from what it has. An experiment for the Android port: a phone has OpenGL ES
// 3.x and no desktop OpenGL. rs_system_gl_find (system_gl.c) asks here first, so the picture's options, the render API
// and the shell's passes go through the same functions as on Mesa's desktop OpenGL.
//
//   GLSL 1.20                   gles_shader.c, as the shader is given
//   the alpha test              a second program with a discard, linked the first time a draw needs it
//   attributes in BGRA order    the same: a program whose vertex shader reads them .bgra
//   BGRA and RGB pixels, luminance, alpha and intensity   RGBA8, R8 or RG8 with the texture's own swizzle, so the
//                               bytes are uploaded as they are; converted where the texture is drawn into as well
//   S3TC where the driver has none (or RS_GL_ES_S3TC=0)   ETC2, or RGBA8 (RS_GL_ES_TEX=rgba8), as they are uploaded
//   GL_TEXTURE_LOD_BIAS         the same: a program whose texture calls take it
//   glMapBuffer, glGetTexImage, glClearDepth, glDrawBuffer, the direct state queries, quads
//   a draw that samples its own target   a copy of the target, taken where picture_gl.c asks for a texture barrier
//
// A program the driver refuses is said once, with the names of its sources (their hashes, as LP_SHADER_LOG=<dir> writes
// them) and the driver's message, and what it would draw is left out.
//
// env: RS_GL_ES=1; RS_GL_ES_S3TC=0 refuses the driver's S3TC; RS_GL_ES_TEX=etc2|rgba8; RS_GL_ES_LOG=1 what it met, at
// the end; RS_GL_ES_DEBUG=1 the driver's own messages (KHR_debug). To try a poorer driver: RS_GL_ES_30=1 no more than
// OpenGL ES 3.0, RS_GL_ES_STRICT=1 no extension, RS_GL_ES_UNIFORMS=N vertex uniform vectors, RS_GL_ES_FAIL=N each Nth
// program refused.
#include "gles.h"

#include <EGL/egl.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>

int rs_gles_on(void) {
#ifdef __ANDROID__
  return 1;  // (there is no other)
#else
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_GL_ES");
    on = e && *e == '1';
  }
  return on;
#endif
}

// --- the driver's functions ---
static void *driver(const char *name) {
  static void *lib;
  if (!lib && !(lib = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL)))
    lib = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
  void *p = lib ? dlsym(lib, name) : NULL;
  return p ? p : (void *)eglGetProcAddress(name);
}
#define FN(name)                                  \
  static __typeof__(name) *name##_;                \
  if (!name##_) name##_ = (__typeof__(name##_))driver(#name)

static int env_is(const char *name, const char *value) {
  const char *e = getenv(name);
  return e && !strcmp(e, value);
}

static int has(const char *ext) {
  if (env_is("RS_GL_ES_STRICT", "1")) return 0;
  FN(glGetStringi);
  FN(glGetIntegerv);
  GLint n = 0;
  glGetIntegerv_(GL_NUM_EXTENSIONS, &n);
  for (GLint i = 0; i < n; i++)
    if (!strcmp((const char *)glGetStringi_(GL_EXTENSIONS, (GLuint)i), ext)) return 1;
  return 0;
}

// what was met and isn't done, once each; and counts for RS_GL_ES_LOG
__attribute__((format(printf, 2, 3))) static void once(unsigned key, const char *f, ...) {
  static unsigned seen[256];
  static int n;
  for (int i = 0; i < n; i++)
    if (seen[i] == key) return;
  if (n < 256) seen[n++] = key;
  char t[512];
  va_list ap;
  va_start(ap, f);
  vsnprintf(t, sizeof t, f, ap);
  va_end(ap);
  fprintf(stderr, "[rs-gles] %s\n", t);
}
static struct {
  unsigned long draws, alpha_draws, bgra_draws, bias_draws, own_copies, programs, variants, converted, bc, quads,
      blocks, block_draws;
  uint64_t bc_bytes, bc_out, bc_ns, conv_ns;
} count;
static uint64_t g_mem_in_most, g_mem_out_most, g_mem_bc_most;
static void report(void) {
  fprintf(stderr, "[rs-gles] textures held at most: %.1f MB as asked (S3TC %.1f MB), %.1f MB in the driver's formats\n",
          g_mem_in_most / 1e6, g_mem_bc_most / 1e6, g_mem_out_most / 1e6);
  fprintf(stderr,
          "[rs-gles] draws %lu: %lu with the alpha test, %lu with BGRA attributes, %lu with a LOD bias, %lu quads; "
          "%lu programs, %lu more for the draw state, %lu with a uniform block (%lu draws); own-target copies %lu\n",
          count.draws, count.alpha_draws, count.bgra_draws, count.bias_draws, count.quads, count.programs,
          count.variants, count.blocks, count.block_draws, count.own_copies);
  fprintf(stderr,
          "[rs-gles] pixels converted in %lu uploads (%.1f ms); S3TC images %lu: %.1f MB to %.1f MB in %.1f ms\n",
          count.converted, count.conv_ns / 1e6, count.bc, count.bc_bytes / 1e6, count.bc_out / 1e6, count.bc_ns / 1e6);
}
#include <time.h>
static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

static void debug_message(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei n, const GLchar *m,
                          const void *u) {
  (void)source, (void)id, (void)n, (void)u;
  if (type == GL_DEBUG_TYPE_ERROR) {
    unsigned h = 5381;
    for (const char *p = m; *p; p++) h = h * 33 + (unsigned char)*p;
    once(h | 1, "KHR_debug error (severity 0x%x): %.400s", severity, m);
  }
}

static struct { int s3tc, etc2, ready, es31, border, aniso, floats; } drv;
static void ready(void) {
  if (drv.ready) return;
  drv.ready = 1;
  drv.s3tc = !env_is("RS_GL_ES_S3TC", "0") && has("GL_EXT_texture_compression_s3tc");
  GLint major = 0, minor = 0;
  FN(glGetIntegerv);
  glGetIntegerv_(GL_MAJOR_VERSION, &major), glGetIntegerv_(GL_MINOR_VERSION, &minor);
  int v = env_is("RS_GL_ES_30", "1") ? 30 : major * 10 + minor;
  drv.es31 = v >= 31;  // (glProgramUniform)
  drv.border = v >= 32 || has("GL_EXT_texture_border_clamp") || has("GL_OES_texture_border_clamp");
  drv.aniso = has("GL_EXT_texture_filter_anisotropic");
  drv.floats = v >= 32 || has("GL_EXT_color_buffer_float");
  drv.etc2 = env_is("RS_GL_ES_TEX", "etc2");  // (a quarter of RGBA8's memory, but slow to make, and a little is lost)
  FN(glGetString);
  fprintf(stderr, "[rs-gles] %s, %s; S3TC textures %s\n", (const char *)glGetString_(GL_VERSION),
          (const char *)glGetString_(GL_RENDERER),
          drv.s3tc   ? "as they are"
          : drv.etc2 ? "as ETC2"
                     : "as RGBA8");
  GLint n[4] = {0};
  glGetIntegerv_(GL_MAX_VERTEX_UNIFORM_VECTORS, &n[0]), glGetIntegerv_(GL_MAX_FRAGMENT_UNIFORM_VECTORS, &n[1]);
  glGetIntegerv_(GL_MAX_VARYING_VECTORS, &n[2]), glGetIntegerv_(GL_MAX_SAMPLES, &n[3]);
  fprintf(stderr, "[rs-gles] uniform vectors %d and %d, varyings %d, samples %d%s%s%s\n", n[0], n[1], n[2], n[3],
          drv.border ? "" : "; no border clamp (the edge's instead)", drv.aniso ? "" : "; no anisotropic filtering",
          drv.floats ? "" : "; no drawing into float textures");
  if (env_is("RS_GL_ES_LOG", "1")) atexit(report);
  if (env_is("RS_GL_ES_DEBUG", "1")) {
    void (*cb)(GLDEBUGPROC, const void *) = (void (*)(GLDEBUGPROC, const void *))driver("glDebugMessageCallback");
    if (!cb) cb = (void (*)(GLDEBUGPROC, const void *))driver("glDebugMessageCallbackKHR");
    FN(glEnable);
    if (cb) cb((GLDEBUGPROC)debug_message, NULL), glEnable_(GL_DEBUG_OUTPUT), glEnable_(GL_DEBUG_OUTPUT_SYNCHRONOUS);
  }
}

// --- records by name ---
typedef struct {
  void *p;
  GLuint n;
} table;
static void *rec(table *t, GLuint id, size_t size) {
  if (id >= t->n) {
    GLuint n = id + 256;
    char *q = realloc(t->p, n * size);
    if (!q) abort();
    memset(q + t->n * size, 0, (n - t->n) * size);
    t->p = q, t->n = n;
  }
  return (char *)t->p + id * size;
}

// --- textures ---
static int s3tc_block(GLenum internal);
enum { SW_RGBA, SW_BGRA, SW_RGB1, SW_BGR1, SW_ALPHA, SW_LUM, SW_LUMA, SW_INT };
typedef struct {
  GLenum target, internal, format, type;  // as the driver has it (internal 0: nothing yet)
  GLint asked;                            // as asked for
  unsigned char base;                     // SW_RGBA, SW_RGB1, SW_ALPHA..: what the asked format's channels are
  unsigned char order;                    // 0 no data yet, 1 RGBA, 2 the bytes are BGRA and the swizzle turns them
  unsigned char drawn;                    // attached to a framebuffer
  unsigned char swizzle, genmip;
  GLint min, mag;                         // the filters asked for (0: not yet), and whether they are held to nearest
  unsigned char nearest;
  float bias;
  int w, h;
  GLenum etc;  // S3TC as ETC2: the format of all its images
  uint32_t in[6][15],
      out[6][15];  // the bytes of each face and level, as asked and as the driver has them (for the log)
} tex;
static table g_tex;
static uint64_t g_mem_in, g_mem_out, g_mem_bc;
static void held(tex *t, GLenum target, GLint level, uint64_t in, uint64_t out, int bc) {
  int f = target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z
              ? (int)(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X)
              : 0;
  if (!t || level < 0 || level > 14) return;
  g_mem_in += in - t->in[f][level], g_mem_out += out - t->out[f][level];
  if (bc) g_mem_bc += in - t->in[f][level];
  t->in[f][level] = (uint32_t)in, t->out[f][level] = (uint32_t)out;
  if (g_mem_in > g_mem_in_most) g_mem_in_most = g_mem_in;
  if (g_mem_out > g_mem_out_most) g_mem_out_most = g_mem_out;
  if (g_mem_bc > g_mem_bc_most) g_mem_bc_most = g_mem_bc;
}
static void let_go(tex *t) {
  for (int f = 0; f < 6; f++)
    for (int l = 0; l < 15; l++) {
      g_mem_in -= t->in[f][l], g_mem_out -= t->out[f][l];
      if (!t->internal || s3tc_block((GLenum)t->asked)) g_mem_bc -= t->in[f][l];
    }
}
static GLenum g_unit;  // from 0
static int g_biased;   // a texture has had a LOD bias
static struct { GLuint t2d, cube, t1d; } g_bound[48];
static tex *tex_of(GLuint t) { return rec(&g_tex, t, sizeof(tex)); }
static GLuint *bound(GLenum target) {
  switch (target) {
    case GL_TEXTURE_2D: return &g_bound[g_unit].t2d;
    case GL_TEXTURE_1D: return &g_bound[g_unit].t1d;
    case GL_TEXTURE_3D: return NULL;
    default: return &g_bound[g_unit].cube;
  }
}
static GLenum es_target(GLenum t) { return t == GL_TEXTURE_1D ? GL_TEXTURE_2D : t; }
static tex *tex_at(GLenum target) {
  GLuint *b = bound(target);
  return b ? tex_of(*b) : NULL;
}

static void es_glActiveTexture(GLenum unit) {
  FN(glActiveTexture);
  g_unit = unit - GL_TEXTURE0 < 48 ? unit - GL_TEXTURE0 : 47;
  glActiveTexture_(unit);
}
static void es_glBindTexture(GLenum target, GLuint t) {
  FN(glBindTexture);
  GLuint *b = bound(target);
  if (b) *b = t;
  if (t) tex_of(t)->target = target;
  glBindTexture_(es_target(target), t);
}
static void es_glDeleteTextures(GLsizei n, const GLuint *list) {
  FN(glDeleteTextures);
  for (GLsizei i = 0; i < n; i++)
    if (list[i]) {
      let_go(tex_of(list[i]));
      memset(tex_of(list[i]), 0, sizeof(tex));
      for (int u = 0; u < 48; u++) {
        if (g_bound[u].t2d == list[i]) g_bound[u].t2d = 0;
        if (g_bound[u].cube == list[i]) g_bound[u].cube = 0;
        if (g_bound[u].t1d == list[i]) g_bound[u].t1d = 0;
      }
    }
  glDeleteTextures_(n, list);
}

static void set_swizzle(tex *t, GLenum target) {
  int want = t->base == SW_RGBA && t->order == 2 ? SW_BGRA : t->base == SW_RGB1 && t->order == 2 ? SW_BGR1 : t->base;
  if (t->swizzle == want) return;
  t->swizzle = (unsigned char)want;
  static const GLint k[8][4] = {
      [SW_RGBA] = {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA}, [SW_BGRA] = {GL_BLUE, GL_GREEN, GL_RED, GL_ALPHA},
      [SW_RGB1] = {GL_RED, GL_GREEN, GL_BLUE, GL_ONE},   [SW_BGR1] = {GL_BLUE, GL_GREEN, GL_RED, GL_ONE},
      [SW_ALPHA] = {GL_ZERO, GL_ZERO, GL_ZERO, GL_RED},  [SW_LUM] = {GL_RED, GL_RED, GL_RED, GL_ONE},
      [SW_LUMA] = {GL_RED, GL_RED, GL_RED, GL_GREEN},    [SW_INT] = {GL_RED, GL_RED, GL_RED, GL_RED}};
  FN(glTexParameteri);
  for (int i = 0; i < 4; i++) glTexParameteri_(target, (GLenum)(GL_TEXTURE_SWIZZLE_R + i), k[want][i]);
}

static GLenum param_target(GLenum image_target) {
  return image_target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && image_target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z
             ? GL_TEXTURE_CUBE_MAP
             : es_target(image_target);
}

// A depth texture filtered linearly without a comparison is incomplete in OpenGL ES (it reads as black, and everything
// is in the shadow); so is one of 32-bit floats without OES_texture_float_linear. Mesa samples them all the same.
static int no_linear(const tex *t) {
  static int float_linear = -1;
  if (float_linear < 0) float_linear = has("GL_OES_texture_float_linear");
  switch (t->internal) {
    case GL_DEPTH_COMPONENT16:
    case GL_DEPTH_COMPONENT24:
    case GL_DEPTH_COMPONENT32F:
    case GL_DEPTH24_STENCIL8: return 1;
    case GL_R32F: case GL_RG32F: case GL_RGBA32F: return !float_linear;
  }
  return 0;
}
static void filters(tex *t, GLenum target) {
  FN(glTexParameteri);
  int hold = no_linear(t);
  if (!hold && !t->nearest) return;
  t->nearest = (unsigned char)hold;
  GLint min = t->min ? t->min : GL_NEAREST_MIPMAP_LINEAR, mag = t->mag ? t->mag : GL_LINEAR;
  if (hold && ((min != GL_NEAREST && min != GL_NEAREST_MIPMAP_NEAREST) || mag != GL_NEAREST)) {
    once(0x11000 | (t->internal & 0xfff), "a %dx%d texture of format 0x%x, filtered 0x%x and 0x%x: nearest", t->w, t->h,
         t->internal, min, mag);
    min = min == GL_LINEAR ? GL_NEAREST : min == GL_NEAREST ? min : GL_NEAREST_MIPMAP_NEAREST, mag = GL_NEAREST;
  }
  glTexParameteri_(target, GL_TEXTURE_MIN_FILTER, min);
  glTexParameteri_(target, GL_TEXTURE_MAG_FILTER, mag);
}

static void es_glTexParameterf(GLenum target, GLenum pname, GLfloat v);
static void es_glTexParameteri(GLenum target, GLenum pname, GLint v) {
  FN(glTexParameteri);
  ready();
  switch (pname) {
    case GL_TEXTURE_MIN_FILTER: case GL_TEXTURE_MAG_FILTER: {
      tex *t = tex_at(target);
      if (!t) break;
      if (pname == GL_TEXTURE_MIN_FILTER) t->min = v;
      else t->mag = v;
      if (!no_linear(t)) break;
      filters(t, es_target(target));
      return;
    }
    case GL_TEXTURE_WRAP_S: case GL_TEXTURE_WRAP_T: case GL_TEXTURE_WRAP_R:
      if (v == GL_CLAMP) v = GL_CLAMP_TO_EDGE;
      if (v == GL_CLAMP_TO_BORDER && !drv.border) v = GL_CLAMP_TO_EDGE;
      break;
    case GL_TEXTURE_LOD_BIAS: case GL_TEXTURE_MAX_ANISOTROPY_EXT: es_glTexParameterf(target, pname, (GLfloat)v); return;
    case GL_GENERATE_MIPMAP: {
      tex *t = tex_at(target);
      if (t) t->genmip = v != 0;
      if (v) once(0x10000 | (unsigned)pname, "GL_GENERATE_MIPMAP");
      return;
    }
    case GL_DEPTH_TEXTURE_MODE: case GL_TEXTURE_PRIORITY:
      once(0x10000 | (unsigned)pname, "texture parameter 0x%x = 0x%x: left out", pname, v);
      return;
  }
  glTexParameteri_(es_target(target), pname, v);
}
static void es_glTexParameterf(GLenum target, GLenum pname, GLfloat v) {
  FN(glTexParameterf);
  ready();
  if (pname == GL_TEXTURE_LOD_BIAS) {
    tex *t = tex_at(target);
    if (t) t->bias = v;
    if (v != 0) g_biased = 1;
    return;
  }
  if (pname == GL_TEXTURE_MIN_FILTER || pname == GL_TEXTURE_MAG_FILTER || pname == GL_TEXTURE_WRAP_S ||
      pname == GL_TEXTURE_WRAP_T) {
    es_glTexParameteri(target, pname, (GLint)v);
    return;
  }
  if (pname == GL_TEXTURE_MAX_ANISOTROPY_EXT && !drv.aniso) return;
  glTexParameterf_(es_target(target), pname, v);
}

// The sized format a texture gets for the one asked, with what its channels are; 0 for one not known
static GLenum sized(GLint internal, GLenum *format, GLenum *type, unsigned char *base) {
  *base = SW_RGBA, *format = GL_RGBA, *type = GL_UNSIGNED_BYTE;
  switch (internal) {
    case 4: case GL_RGBA: case GL_RGBA8: case GL_BGRA: case GL_RGBA4: case GL_RGB5_A1: return GL_RGBA8;
    case 3:
    case GL_RGB:
    case GL_RGB8:
    case GL_RGB5:
    case GL_RGB4:
    case GL_RGB565:
    case GL_R3_G3_B2: *base = SW_RGB1; return GL_RGBA8;
    case GL_ALPHA: case GL_ALPHA8: *base = SW_ALPHA, *format = GL_RED; return GL_R8;
    case 1: case GL_LUMINANCE: case GL_LUMINANCE8: *base = SW_LUM, *format = GL_RED; return GL_R8;
    case 2: case GL_LUMINANCE_ALPHA: case GL_LUMINANCE8_ALPHA8: *base = SW_LUMA, *format = GL_RG; return GL_RG8;
    case GL_INTENSITY: case GL_INTENSITY8: *base = SW_INT, *format = GL_RED; return GL_R8;
    case GL_RED: case GL_R8: *format = GL_RED; return GL_R8;
    case GL_RG: case GL_RG8: *format = GL_RG; return GL_RG8;
    case GL_SRGB: case GL_SRGB8: *base = SW_RGB1; return GL_SRGB8_ALPHA8;
    case GL_SRGB_ALPHA: case GL_SRGB8_ALPHA8: return GL_SRGB8_ALPHA8;
    case GL_RGB10_A2: *type = GL_UNSIGNED_INT_2_10_10_10_REV; return GL_RGB10_A2;
    case GL_RGB16F: *base = SW_RGB1;  // fall through
    case GL_RGBA16F: *type = GL_HALF_FLOAT; return GL_RGBA16F;
    case GL_RGB32F: *base = SW_RGB1;  // fall through
    case GL_RGBA32F: *type = GL_FLOAT; return GL_RGBA32F;
    case GL_R16F: *format = GL_RED, *type = GL_HALF_FLOAT; return GL_R16F;
    case GL_RG16F: *format = GL_RG, *type = GL_HALF_FLOAT; return GL_RG16F;
    case GL_R32F: *format = GL_RED, *type = GL_FLOAT; return GL_R32F;
    case GL_RG32F: *format = GL_RG, *type = GL_FLOAT; return GL_RG32F;
    case GL_R11F_G11F_B10F: *format = GL_RGB, *type = GL_FLOAT; return GL_R11F_G11F_B10F;
    case GL_DEPTH_COMPONENT: case GL_DEPTH_COMPONENT24: case GL_DEPTH_COMPONENT32:
      *format = GL_DEPTH_COMPONENT, *type = GL_UNSIGNED_INT, *base = SW_LUM; return GL_DEPTH_COMPONENT24;
    case GL_DEPTH_COMPONENT16:
      *format = GL_DEPTH_COMPONENT, *type = GL_UNSIGNED_SHORT, *base = SW_LUM;
      return GL_DEPTH_COMPONENT16;
    case GL_DEPTH_COMPONENT32F:
      *format = GL_DEPTH_COMPONENT, *type = GL_FLOAT, *base = SW_LUM;
      return GL_DEPTH_COMPONENT32F;
    case GL_DEPTH_STENCIL:
    case GL_DEPTH24_STENCIL8:
      *format = GL_DEPTH_STENCIL, *type = GL_UNSIGNED_INT_24_8, *base = SW_LUM;
      return GL_DEPTH24_STENCIL8;
  }
  return 0;
}

size_t rs_gles_pixel_bytes(GLenum format, GLenum type) {
  size_t n = 4;
  switch (format) {
    case GL_RED: case GL_ALPHA: case GL_LUMINANCE: case GL_DEPTH_COMPONENT: case GL_INTENSITY: n = 1; break;
    case GL_RG: case GL_LUMINANCE_ALPHA: n = 2; break;
    case GL_RGB: case GL_BGR: n = 3; break;
  }
  switch (type) {
    case GL_UNSIGNED_BYTE: case GL_BYTE: return n;
    case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT: return n * 2;
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT: return n * 4;
    case GL_UNSIGNED_SHORT_5_6_5: case GL_UNSIGNED_SHORT_5_6_5_REV: case GL_UNSIGNED_SHORT_4_4_4_4:
    case GL_UNSIGNED_SHORT_4_4_4_4_REV: case GL_UNSIGNED_SHORT_5_5_5_1: case GL_UNSIGNED_SHORT_1_5_5_5_REV: return 2;
    case GL_FLOAT_32_UNSIGNED_INT_24_8_REV: return 8;
  }
  return 4;  // the packed 32-bit ones
}

static float half(uint16_t h) {
  int e = h >> 10 & 31, m = h & 1023;
  float v = e ? (e == 31 ? 65504.0f : (float)(m + 1024) * 0x1p-25f * (float)(1u << e)) : (float)m * 0x1p-24f;
  return h >> 15 ? -v : v;
}
// A pixel in the client's memory as RGBA bytes
static void pixel(const uint8_t *s, GLenum format, GLenum type, uint8_t o[4]) {
  uint32_t v = 0;
  uint8_t bytes[4];
  o[3] = 255;
  switch (type) {
    case GL_FLOAT: case GL_HALF_FLOAT: case GL_UNSIGNED_SHORT: {
      int n = (int)(rs_gles_pixel_bytes(format, GL_UNSIGNED_BYTE));
      for (int i = 0; i < n; i++) {
        float f = 0;
        uint16_t w = 0;
        if (type == GL_FLOAT) memcpy(&f, s + 4 * i, 4);
        else memcpy(&w, s + 2 * i, 2), f = type == GL_HALF_FLOAT ? half(w) : (float)w / 65535.0f;
        bytes[i] = (uint8_t)((f < 0 ? 0 : f > 1 ? 1 : f) * 255.0f + 0.5f);
      }
      s = bytes;
      break;
    }
    case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV: {
      memcpy(&v, s, 4);
      uint8_t c[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
      if (type == GL_UNSIGNED_INT_8_8_8_8_REV)
        c[0] = (uint8_t)v, c[1] = (uint8_t)(v >> 8), c[2] = (uint8_t)(v >> 16), c[3] = (uint8_t)(v >> 24);
      o[0] = c[format == GL_BGRA ? 2 : 0], o[1] = c[1], o[2] = c[format == GL_BGRA ? 0 : 2], o[3] = c[3];
      return;
    }
    case GL_UNSIGNED_SHORT_5_6_5:
      v = s[0] | s[1] << 8;
      o[0] = (uint8_t)((v >> 11) * 255 / 31), o[1] = (uint8_t)((v >> 5 & 63) * 255 / 63),
      o[2] = (uint8_t)((v & 31) * 255 / 31);
      return;
    case GL_UNSIGNED_SHORT_1_5_5_5_REV:  // BGRA: ARGB1555
      v = s[0] | s[1] << 8;
      o[0] = (uint8_t)((v >> 10 & 31) * 255 / 31), o[1] = (uint8_t)((v >> 5 & 31) * 255 / 31),
      o[2] = (uint8_t)((v & 31) * 255 / 31);
      o[3] = v >> 15 ? 255 : 0;
      return;
    case GL_UNSIGNED_SHORT_4_4_4_4_REV:
      v = s[0] | s[1] << 8;
      o[0] = (uint8_t)((v >> 8 & 15) * 17), o[1] = (uint8_t)((v >> 4 & 15) * 17), o[2] = (uint8_t)((v & 15) * 17),
      o[3] = (uint8_t)((v >> 12) * 17);
      return;
  }
  switch (format) {
    case GL_RGBA: memcpy(o, s, 4); return;
    case GL_BGRA: o[0] = s[2], o[1] = s[1], o[2] = s[0], o[3] = s[3]; return;
    case GL_RGB: o[0] = s[0], o[1] = s[1], o[2] = s[2]; return;
    case GL_BGR: o[0] = s[2], o[1] = s[1], o[2] = s[0]; return;
    case GL_ALPHA: o[0] = o[1] = o[2] = 0, o[3] = s[0]; return;
    case GL_RED: o[0] = s[0], o[1] = o[2] = 0; return;
    case GL_LUMINANCE: o[0] = o[1] = o[2] = s[0]; return;
    case GL_LUMINANCE_ALPHA: o[0] = o[1] = o[2] = s[0], o[3] = s[1]; return;
    case GL_RG: o[0] = s[0], o[1] = s[1], o[2] = 0; return;
  }
}

typedef struct {
  GLint buffer, align, row;
} unpack;
static unpack unpack_state(void) {
  FN(glGetIntegerv);
  unpack u;
  glGetIntegerv_(GL_PIXEL_UNPACK_BUFFER_BINDING, &u.buffer);
  glGetIntegerv_(GL_UNPACK_ALIGNMENT, &u.align);
  glGetIntegerv_(GL_UNPACK_ROW_LENGTH, &u.row);
  return u;
}

// The client's pixels in the texture's own format: as they are, or a copy (malloc'd) with rows of W pixels, alignment 1
static void *pixels_for(tex *t, GLenum image_target, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *data,
                        GLenum *f, GLenum *ty) {
  *f = t->format, *ty = t->type;
  if (!data) return NULL;
  int bytes8 = t->internal == GL_RGBA8 || t->internal == GL_SRGB8_ALPHA8;
  int little = type == GL_UNSIGNED_BYTE || type == GL_UNSIGNED_INT_8_8_8_8_REV;  // (the bytes in the format's order)
  if (bytes8 && little && (format == GL_RGBA || format == GL_BGRA)) {
    int order = format == GL_BGRA ? 2 : 1;
    if (!t->order) {
      t->order = (unsigned char)(t->drawn ? 1 : order);
      set_swizzle(t, param_target(image_target));
    }
    if (t->order == order) return NULL;
  } else if (!bytes8) {
    GLenum same = format == GL_ALPHA || format == GL_LUMINANCE || format == GL_INTENSITY ? GL_RED
                  : format == GL_LUMINANCE_ALPHA                                         ? GL_RG
                                                                                         : format;
    int bytes = t->type == GL_UNSIGNED_BYTE;
    if (same == t->format && (!bytes || type == GL_UNSIGNED_BYTE)) {  // (floats to half floats is the driver's)
      *ty = type;
      return NULL;
    }
    if (rs_gles_pixel_bytes(t->format, t->type) > 2 || t->type != GL_UNSIGNED_BYTE) {
      once(0x20000 | format, "pixels of format 0x%x, type 0x%x into 0x%x: not done", format, type, t->internal);
      return NULL;
    }
  }
  if (!t->order) t->order = 1, set_swizzle(t, param_target(image_target));
  unpack u = unpack_state();
  if (u.buffer) {
    once(0x20001, "pixels to convert in an unpack buffer: not done");
    return NULL;
  }
  uint64_t t0 = now_ns();
  size_t px = rs_gles_pixel_bytes(format, type),
         pitch = ((size_t)(u.row ? u.row : w) * px + (size_t)u.align - 1) / (size_t)u.align * (size_t)u.align;
  size_t out = bytes8 ? 4 : t->format == GL_RG ? 2 : 1;
  uint8_t *o = malloc((size_t)w * (size_t)h * out + 4), *d = o;
  for (int y = 0; y < h; y++) {
    const uint8_t *s = (const uint8_t *)data + (size_t)y * pitch;
    for (int x = 0; x < w; x++, s += px, d += out) {
      uint8_t c[4];
      pixel(s, format, type, c);
      if (bytes8) {
        if (t->order == 2) d[0] = c[2], d[1] = c[1], d[2] = c[0], d[3] = c[3];
        else memcpy(d, c, 4);
      } else if (t->base == SW_ALPHA) d[0] = c[3];
      else d[0] = c[0], out == 2 ? d[1] = c[t->base == SW_LUMA ? 3 : 1] : 0;
    }
  }
  count.converted++, count.conv_ns += now_ns() - t0;
  return o;
}

// The copy's rows have no padding: the pixel store for it, and back
static unpack tight(void) {
  FN(glPixelStorei);
  unpack u = unpack_state();
  if (u.align != 1) glPixelStorei_(GL_UNPACK_ALIGNMENT, 1);
  if (u.row) glPixelStorei_(GL_UNPACK_ROW_LENGTH, 0);
  return u;
}
static void loose(unpack u) {
  FN(glPixelStorei);
  if (u.align != 1) glPixelStorei_(GL_UNPACK_ALIGNMENT, u.align);
  if (u.row) glPixelStorei_(GL_UNPACK_ROW_LENGTH, u.row);
}

static void es_glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border,
                            GLenum format, GLenum type, const void *data) {
  FN(glTexImage2D);
  ready();
  tex *t = tex_at(target);
  GLenum f, ty;
  unsigned char base;
  GLenum si = sized(internal, &f, &ty, &base);
  if (!si || !t) {
    once(0x30000 | (unsigned)internal,
         "glTexImage2D of internal format 0x%x (0x%x, 0x%x): given to the driver as it is", internal, format, type);
    glTexImage2D_(es_target(target), level, internal, w, h, border, format, type, data);
    return;
  }
  if (level == 0) {
    if (t->internal != si || t->asked != internal) t->order = 0;
    t->w = w, t->h = h;
  }
  t->internal = si, t->format = f, t->type = ty, t->base = base, t->asked = internal;
  if (env_is("RS_GL_ES_LOG", "1"))
    once(0x100000 ^ (unsigned)internal * 31 ^ format * 7 ^ type,
         "texture format 0x%x from 0x%x, 0x%x: 0x%x (first %dx%d)", internal, format, type, si, w, h);
  if (level == 0) filters(t, param_target(target));
  if (type == GL_FLOAT && ty == GL_UNSIGNED_BYTE)
    once(0x31000 | (unsigned)internal, "glTexImage2D of internal format 0x%x with floats (0x%x, %dx%d, data %p): bytes",
         internal, format, w, h, data);
  set_swizzle(t, param_target(target));
  void *copy = pixels_for(t, target, w, h, format, type, data, &f, &ty);
  unpack u = {0};
  if (copy) u = tight();
  glTexImage2D_(es_target(target), level, (GLint)si, w, h, 0, f, ty, copy ? copy : data);
  uint64_t took = (uint64_t)w * (uint64_t)h * rs_gles_pixel_bytes(t->format, t->type);
  held(t, target, level, took, took, 0);
  if (copy) loose(u);
  free(copy);
}

static void es_glTexImage1D(GLenum target, GLint level, GLint internal, GLsizei w, GLint border, GLenum format,
                            GLenum type, const void *data) {
  es_glTexImage2D(target, level, internal, w, 1, border, format, type, data);
}

static void es_glTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format,
                               GLenum type, const void *data) {
  FN(glTexSubImage2D);
  tex *t = tex_at(target);
  if (!t || !t->internal) {
    glTexSubImage2D_(es_target(target), level, x, y, w, h, format, type, data);
    return;
  }
  GLenum f, ty;
  void *copy = pixels_for(t, target, w, h, format, type, data, &f, &ty);
  unpack u = {0};
  if (copy) u = tight();
  glTexSubImage2D_(es_target(target), level, x, y, w, h, f, ty, copy ? copy : data);
  if (copy) loose(u);
  free(copy);
}

static int s3tc_block(GLenum internal) {
  switch (internal) {
    case GL_COMPRESSED_RGB_S3TC_DXT1_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT: case GL_COMPRESSED_SRGB_S3TC_DXT1_EXT:
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT: return 8;
    case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
    case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT:
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT: return 16;
  }
  return 0;
}
static int s3tc_srgb(GLenum internal) {
  return internal >= GL_COMPRESSED_SRGB_S3TC_DXT1_EXT && internal <= GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT;
}

static void es_glCompressedTexImage2D(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h, GLint border,
                                      GLsizei size, const void *data) {
  FN(glCompressedTexImage2D);
  FN(glTexImage2D);
  ready();
  tex *t = tex_at(target);
  if (t) {
    // (made anew, not only filled again: its first image may take another ETC2 format than the last one's)
    if (level == 0 && (target == GL_TEXTURE_2D || target == GL_TEXTURE_CUBE_MAP_POSITIVE_X) &&
        (t->asked != (GLint)internal || t->w != w || t->h != h))
      t->etc = 0;
    t->internal = 0, t->asked = (GLint)internal, t->base = SW_RGBA, t->order = 1;
    if (level == 0) t->w = w, t->h = h;
    set_swizzle(t, param_target(target));
  }
  int block = s3tc_block(internal);
  count.bc += block != 0, count.bc_bytes += block ? (uint64_t)size : 0;
  if (!block || drv.s3tc) {
    count.bc_out += (uint64_t)size;
    held(t, target, level, (uint64_t)size, (uint64_t)size, block != 0);
    glCompressedTexImage2D_(es_target(target), level, internal, w, h, border, size, data);
    return;
  }
  uint64_t t0 = now_ns();
  unpack u = unpack_state();
  if (u.buffer) {
    once(0x20001, "pixels to convert in an unpack buffer: not done");
    return;
  }
  uint8_t *out = data ? malloc((size_t)(w + 3) / 4 * ((size_t)(h + 3) / 4) * 64 + 16) : NULL;
  if (drv.etc2) {
    unsigned etc = t ? t->etc : 0;
    rs_gles_s3tc_etc2(internal, data, w, h, out, &etc);
    if (t) t->etc = etc;
    if (s3tc_srgb(internal)) once(0x40000, "S3TC in sRGB as ETC2: not done");
    GLsizei n = (w + 3) / 4 * ((h + 3) / 4) * (etc == GL_COMPRESSED_RGBA8_ETC2_EAC ? 16 : 8);
    count.bc_out += (uint64_t)n, count.bc_ns += now_ns() - t0;
    held(t, target, level, (uint64_t)size, (uint64_t)n, 1);
    glCompressedTexImage2D_(es_target(target), level, etc, w, h, 0, n, out);
  } else {
    if (data) rs_gles_s3tc_rgba(internal, data, w, h, out);
    count.bc_out += (uint64_t)w * (uint64_t)h * 4, count.bc_ns += now_ns() - t0;
    held(t, target, level, (uint64_t)size, (uint64_t)w * (uint64_t)h * 4, 1);
    if (data) u = tight();
    if (t)
      t->internal = s3tc_srgb(internal) ? GL_SRGB8_ALPHA8 : GL_RGBA8, t->format = GL_RGBA, t->type = GL_UNSIGNED_BYTE;
    glTexImage2D_(es_target(target), level, s3tc_srgb(internal) ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA,
                  GL_UNSIGNED_BYTE, out);
    if (data) loose(u);
  }
  free(out);
}
static void es_glCompressedTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                                         GLenum format, GLsizei size, const void *data) {
  FN(glCompressedTexSubImage2D);
  FN(glTexSubImage2D);
  ready();
  int block = s3tc_block(format);
  if (!block || drv.s3tc) {
    glCompressedTexSubImage2D_(es_target(target), level, x, y, w, h, format, size, data);
    return;
  }
  if (drv.etc2) {  // (the part's blocks may take the other ETC2 format than the texture's)
    once(0x40001, "glCompressedTexSubImage2D into ETC2: not done");
    return;
  }
  unpack u = tight();
  if (u.buffer) {
    loose(u), once(0x20001, "pixels to convert in an unpack buffer: not done");
    return;
  }
  uint8_t *out = malloc((size_t)w * (size_t)h * 4 + 4);
  rs_gles_s3tc_rgba(format, data, w, h, out);
  glTexSubImage2D_(es_target(target), level, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out);
  loose(u);
  free(out);
}

static void turn(GLuint name, tex *t);
static void es_glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) {
  FN(glFramebufferTexture2D);
  if (texture) {
    tex *t = tex_of(texture);
    t->drawn = 1;
    if (t->order == 2 && t->target == GL_TEXTURE_2D)
      once(0x50000, "a texture with BGRA bytes in it is drawn into: turned"), turn(texture, t);
    if (t->base == SW_LUM || t->base == SW_ALPHA) {
      if (t->format != GL_DEPTH_COMPONENT && t->format != GL_DEPTH_STENCIL)
        once(0x50001, "a luminance or alpha texture is drawn into");
    }
  }
  glFramebufferTexture2D_(target, attachment, es_target(textarget), texture, level);
}

// A texture whose bytes are BGRA is about to be drawn into, and what is drawn is RGBA: its bytes turned
static void turn(GLuint name, tex *t) {
  FN(glGenFramebuffers);
  FN(glBindFramebuffer);
  FN(glDeleteFramebuffers);
  FN(glFramebufferTexture2D);
  FN(glCheckFramebufferStatus);
  FN(glGetIntegerv);
  FN(glReadPixels);
  FN(glTexSubImage2D);
  FN(glBindTexture);
  GLint was = 0;
  GLuint fb;
  glGetIntegerv_(GL_READ_FRAMEBUFFER_BINDING, &was);
  glGenFramebuffers_(1, &fb);
  glBindFramebuffer_(GL_READ_FRAMEBUFFER, fb);
  glBindTexture_(GL_TEXTURE_2D, name);
  for (int l = 0; l < 15 && t->out[0][l]; l++) {
    int w = t->w >> l ? t->w >> l : 1, h = t->h >> l ? t->h >> l : 1;
    glFramebufferTexture2D_(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, name, l);
    if (glCheckFramebufferStatus_(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) break;
    uint8_t *p = malloc((size_t)w * (size_t)h * 4);
    glReadPixels_(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p);
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
      uint8_t c = p[4 * i];
      p[4 * i] = p[4 * i + 2], p[4 * i + 2] = c;
    }
    glTexSubImage2D_(GL_TEXTURE_2D, l, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p);
    free(p);
  }
  t->order = 1;
  set_swizzle(t, GL_TEXTURE_2D);
  glBindTexture_(GL_TEXTURE_2D, g_bound[g_unit].t2d);
  glBindFramebuffer_(GL_READ_FRAMEBUFFER, (GLuint)was);
  glDeleteFramebuffers_(1, &fb);
}

// A texture's sizes and format, from its record: OpenGL ES 3.0 has no query of them
static void level_query(const tex *t, GLint level, GLenum pname, GLint *v) {
  int w = t->w >> level, h = t->h >> level;
  switch (pname) {
    case GL_TEXTURE_WIDTH: *v = w || !t->w ? w : 1; return;
    case GL_TEXTURE_HEIGHT: *v = h || !t->h ? h : 1; return;
    case GL_TEXTURE_INTERNAL_FORMAT: *v = t->asked; return;
  }
  once(0x60000 | pname, "glGetTexLevelParameteriv of 0x%x: not done", pname);
}
static void es_glGetTextureLevelParameteriv(GLuint texture, GLint level, GLenum pname, GLint *v) {
  level_query(tex_of(texture), level, pname, v);
}
static void es_glGetTexLevelParameteriv(GLenum target, GLint level, GLenum pname, GLint *v) {
  const tex *t = tex_at(target);
  if (t) level_query(t, level, pname, v);
}
// A query of a renderbuffer by its name: bound for it
static void es_glGetNamedRenderbufferParameteriv(GLuint rb, GLenum pname, GLint *v) {
  FN(glBindRenderbuffer);
  FN(glGetIntegerv);
  FN(glGetRenderbufferParameteriv);
  GLint was = 0;
  glGetIntegerv_(GL_RENDERBUFFER_BINDING, &was);
  glBindRenderbuffer_(GL_RENDERBUFFER, rb);
  glGetRenderbufferParameteriv_(GL_RENDERBUFFER, pname, v);
  glBindRenderbuffer_(GL_RENDERBUFFER, (GLuint)was);
}

// --- reading ---
static void es_glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *out) {
  FN(glReadPixels);
  FN(glGetIntegerv);
  FN(glPixelStorei);
  if ((format == GL_RGBA && (type == GL_UNSIGNED_BYTE || type == GL_FLOAT)) || !out) {
    glReadPixels_(x, y, w, h, format, type, out);
    return;
  }
  if (type != GL_UNSIGNED_BYTE && type != GL_UNSIGNED_INT_8_8_8_8_REV) {
    once(0x60000 | format, "glReadPixels of format 0x%x, type 0x%x: not done", format, type);
    return;
  }
  GLint align = 4;
  glGetIntegerv_(GL_PACK_ALIGNMENT, &align);
  uint8_t *t = malloc((size_t)w * (size_t)h * 4 + 4);
  glPixelStorei_(GL_PACK_ALIGNMENT, 4);
  glReadPixels_(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, t);
  glPixelStorei_(GL_PACK_ALIGNMENT, align);
  size_t px = rs_gles_pixel_bytes(format, type),
         pitch = ((size_t)w * px + (size_t)align - 1) / (size_t)align * (size_t)align;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) {
      const uint8_t *s = t + ((size_t)j * (size_t)w + (size_t)i) * 4;
      uint8_t *d = (uint8_t *)out + (size_t)j * pitch + (size_t)i * px;
      switch (format) {
        case GL_BGRA: d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = s[3]; break;
        case GL_BGR: d[0] = s[2], d[1] = s[1], d[2] = s[0]; break;
        case GL_ALPHA: d[0] = s[3]; break;
        default: memcpy(d, s, px);
      }
    }
  free(t);
}
static void es_glGetTexImage(GLenum target, GLint level, GLenum format, GLenum type, void *out) {
  FN(glGenFramebuffers);
  FN(glBindFramebuffer);
  FN(glDeleteFramebuffers);
  FN(glFramebufferTexture2D);
  FN(glCheckFramebufferStatus);
  FN(glGetIntegerv);
  tex *t = tex_at(target);
  GLuint fb, *b = bound(target);
  GLint was = 0;
  if (!t || !b) return;
  glGetIntegerv_(GL_READ_FRAMEBUFFER_BINDING, &was);
  glGenFramebuffers_(1, &fb);
  glBindFramebuffer_(GL_READ_FRAMEBUFFER, fb);
  glFramebufferTexture2D_(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, es_target(target), *b, level);
  int w = t->w >> level, h = t->h >> level;
  w = w ? w : 1, h = h ? h : 1;
  if (glCheckFramebufferStatus_(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    once(0x60001, "glGetTexImage of a texture that can't be drawn into (0x%x): not done",
         t->internal ? t->internal : (GLenum)t->asked);
  else {
    // (the bytes turned: the reading of BGRA from a texture kept in that order is of RGBA)
    GLenum f = t->order == 2 ? (format == GL_BGRA ? GL_RGBA : format == GL_RGBA ? GL_BGRA : format) : format;
    es_glReadPixels(0, 0, w, h, f, type == GL_UNSIGNED_INT_8_8_8_8_REV ? GL_UNSIGNED_BYTE : type, out);
  }
  glBindFramebuffer_(GL_READ_FRAMEBUFFER, (GLuint)was);
  glDeleteFramebuffers_(1, &fb);
}

// --- shaders and programs ---
typedef struct {
  GLenum type;
  char *src;
} shader;
#define MAX_VAR 24
typedef struct {
  unsigned alpha_func;
  uint32_t bgra;
  GLuint id;        // 0: it did not link
  int bias;
  GLint alpha_ref;  // the uniform
  GLint *bias_loc;  // each sampler's
  float *bias_now;
  GLint *loc;       // by the first program's location
} variant;
typedef struct {
  GLuint vs, fs;  // attached
  char *vsrc, *fsrc;
  variant *v;
  int nv, nloc;
  uint32_t attribs;  // the generic attributes it reads
  struct { GLint loc, unit; int cube; char name[60]; } *s;  // its samplers
  int ns;
  // the array in a uniform block, where there is one (rs_gles_block): its values, and where in the ring they are
  char block[64];
  int blockn, dirty;
  int refused;  // it did not link: nothing is drawn with it
  float *blockv;
  unsigned ring_gen;
  GLintptr ring_at;
} prog;
#define BLOCK_LOC 0x100000  // its elements' locations for the callers
static GLint vertex_uniforms(void) {
  static GLint n = -1;
  if (n < 0) {
    FN(glGetIntegerv);
    const char *e = getenv("RS_GL_ES_UNIFORMS");  // (another GPU's limit, to try: 256)
    glGetIntegerv_(GL_MAX_VERTEX_UNIFORM_VECTORS, &n);
    if (e && atoi(e) > 0 && atoi(e) < n) n = atoi(e);
    rs_gles_block_over(n);
  }
  return n;
}
static table g_shd, g_prg;
static shader *shd_of(GLuint s) { return rec(&g_shd, s, sizeof(shader)); }
static prog *prg_of(GLuint p) { return rec(&g_prg, p, sizeof(prog)); }
static GLuint g_prog, g_used;  // the program in use as asked, and as the driver has it
static int g_alpha_on;
static GLenum g_alpha_func = GL_ALWAYS;
static float g_alpha_ref;
static uint32_t g_attr_bgra, g_attr_on;  // attributes whose array is in BGRA order; enabled (of vertex array 0)

// A source's name in the log, and a program's that the driver refused
static unsigned long long name_of(const char *src) {
  uint64_t h = 0xcbf29ce484222325ull;
  while (src && *src) h = (h ^ (unsigned char)*src++) * 0x100000001b3ull;
  return h;
}
static void refused(GLuint p, const prog *r, const char *how) {
  FN(glGetProgramInfoLog);
  FN(glGetAttachedShaders);
  FN(glGetShaderiv);
  FN(glGetShaderInfoLog);
  char log[1000] = "";
  glGetProgramInfoLog_(p, sizeof log, NULL, log);
  fprintf(stderr, "[rs-gles] a program does not link, what it draws is left out: %016llx.vert, %016llx.frag%s: %s\n",
          name_of(r->vsrc), name_of(r->fsrc), how, log);
  GLuint s[2];
  GLsizei n = 0;
  glGetAttachedShaders_(p, 2, &n, s);
  for (GLsizei i = 0; i < n; i++) {
    GLint ok = 0;
    glGetShaderiv_(s[i], GL_COMPILE_STATUS, &ok);
    if (!ok) glGetShaderInfoLog_(s[i], sizeof log, NULL, log), fprintf(stderr, "[rs-gles]   its shader: %s\n", log);
  }
}
// RS_GL_ES_FAIL=N: a line no compiler takes, in the fragment shader of each Nth program (to try what follows)
static const char *spoilt(char **es) {
  static int n = -1, at;
  if (n < 0) {
    const char *e = getenv("RS_GL_ES_FAIL");
    n = e ? atoi(e) : 0;
  }
  if (n > 0 && ++at % n == 0) *es = strcat(realloc(*es, strlen(*es) + 32), "\n#error RS_GL_ES_FAIL\n");
  return *es;
}

static GLuint es_glCreateShader(GLenum type) {
  FN(glCreateShader);
  GLuint s = glCreateShader_(type);
  shader *r = shd_of(s);
  free(r->src);
  r->src = NULL, r->type = type;
  return s;
}
static void es_glShaderSource(GLuint s, GLsizei n, const GLchar *const *string, const GLint *length) {
  FN(glShaderSource);
  size_t total = 0;
  for (GLsizei i = 0; i < n; i++) total += length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
  char *all = malloc(total + 1), *o = all;
  for (GLsizei i = 0; i < n; i++) {
    size_t k = length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
    memcpy(o, string[i], k), o += k;
  }
  *o = 0;
  shader *r = shd_of(s);
  free(r->src);
  r->src = all;
  vertex_uniforms();
  char *es = rs_gles_convert(all, r->type == GL_FRAGMENT_SHADER, NULL);
  const GLchar *one = r->type == GL_FRAGMENT_SHADER ? spoilt(&es) : es;
  glShaderSource_(s, 1, &one, NULL);
  free(es);
}
static void es_glCompileShader(GLuint s) {
  FN(glCompileShader);
  FN(glGetShaderiv);
  FN(glGetShaderInfoLog);
  glCompileShader_(s);
  if (!env_is("RS_GL_ES_LOG", "1")) return;
  GLint ok = 0;
  glGetShaderiv_(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[600] = "";
    glGetShaderInfoLog_(s, sizeof log, NULL, log);
    fprintf(stderr, "[rs-gles] a shader does not compile: %016llx: %s\n", name_of(shd_of(s)->src), log);
  }
}
static void es_glDeleteShader(GLuint s) {
  FN(glDeleteShader);
  glDeleteShader_(s);  // (its source is kept till its name is used again: a program may be linked with it still)
}
static void es_glAttachShader(GLuint p, GLuint s) {
  FN(glAttachShader);
  glAttachShader_(p, s);
  if (shd_of(s)->type == GL_FRAGMENT_SHADER) prg_of(p)->fs = s;
  else prg_of(p)->vs = s;
}
static void forget_variants(prog *r) {
  FN(glDeleteProgram);
  for (int i = 0; i < r->nv; i++) {
    if (r->v[i].id) glDeleteProgram_(r->v[i].id);
    free(r->v[i].loc), free(r->v[i].bias_loc), free(r->v[i].bias_now);
  }
  free(r->v);
  r->v = NULL, r->nv = 0;
}
static void es_glLinkProgram(GLuint p) {
  FN(glLinkProgram);
  FN(glGetProgramiv);
  FN(glGetActiveAttrib);
  FN(glGetAttribLocation);
  prog *r = prg_of(p);
  forget_variants(r);
  free(r->vsrc), free(r->fsrc);
  r->vsrc = r->fsrc = NULL;
  if (r->vs && shd_of(r->vs)->src) r->vsrc = strdup(shd_of(r->vs)->src);
  if (r->fs && shd_of(r->fs)->src) r->fsrc = strdup(shd_of(r->fs)->src);
  free(r->blockv);
  r->blockv = NULL, r->ring_gen = 0;
  if ((r->blockn = r->vsrc ? rs_gles_block(r->vsrc, vertex_uniforms(), r->block) : 0))
    r->blockv = calloc((size_t)r->blockn, 16), r->dirty = 1, count.blocks++;
  glLinkProgram_(p);
  count.programs++;
  GLint ok = 0, n = 0;
  glGetProgramiv_(p, GL_LINK_STATUS, &ok);
  r->attribs = 0;
  if ((r->refused = !ok)) {
    refused(p, r, "");
    return;
  }
  glGetProgramiv_(p, GL_ACTIVE_ATTRIBUTES, &n);
  for (GLint i = 0; i < n; i++) {
    char name[256];
    GLint size;
    GLenum type;
    glGetActiveAttrib_(p, (GLuint)i, sizeof name, NULL, &size, &type, name);
    GLint l = glGetAttribLocation_(p, name);
    if (l >= 0 && l < 32) r->attribs |= 1u << l;
  }
  FN(glGetActiveUniform);
  FN(glGetUniformLocation);
  glGetProgramiv_(p, GL_ACTIVE_UNIFORMS, &n);
  free(r->s);
  r->s = calloc((size_t)n + 1, sizeof *r->s), r->ns = 0;
  for (GLint i = 0; i < n; i++) {
    char name[256];
    GLint size;
    GLenum type;
    glGetActiveUniform_(p, (GLuint)i, sizeof name, NULL, &size, &type, name);
    if ((type != GL_SAMPLER_2D && type != GL_SAMPLER_CUBE) || size != 1 || strlen(name) > 59) continue;
    r->s[r->ns].loc = glGetUniformLocation_(p, name), r->s[r->ns].cube = type == GL_SAMPLER_CUBE;
    strcpy(r->s[r->ns++].name, name);
  }
}
static void es_glDeleteProgram(GLuint p) {
  FN(glDeleteProgram);
  prog *r = prg_of(p);
  forget_variants(r);
  free(r->vsrc), free(r->fsrc), free(r->s), free(r->blockv);
  memset(r, 0, sizeof *r);
  glDeleteProgram_(p);
}
static void es_glUseProgram(GLuint p) {
  FN(glUseProgram);
  g_prog = p;
  if (g_used != p && !prg_of(p)->refused) glUseProgram_(g_used = p);
}
static GLint es_glGetUniformLocation(GLuint p, const GLchar *name) {
  FN(glGetUniformLocation);
  const prog *r = prg_of(p);
  if (r->refused) return -1;
  size_t n = strlen(r->block);
  if (r->blockn && !strncmp(name, r->block, n) && (!name[n] || name[n] == '[')) {
    int i = name[n] ? atoi(name + n + 1) : 0;
    return i >= 0 && i < r->blockn ? BLOCK_LOC + i : -1;
  }
  return glGetUniformLocation_(p, rs_gles_es_name(name));
}

// The program P's shaders again for ALPHA_FUNC (0 none) and the attributes BGRA: linked, with P's uniforms in it
static variant *make_variant(GLuint p, prog *r, unsigned alpha_func, uint32_t bgra, int bias) {
  FN(glCreateShader);
  FN(glShaderSource);
  FN(glCompileShader);
  FN(glDeleteShader);
  FN(glCreateProgram);
  FN(glAttachShader);
  FN(glBindAttribLocation);
  FN(glLinkProgram);
  FN(glGetProgramiv);
  FN(glGetActiveAttrib);
  FN(glGetAttribLocation);
  FN(glGetActiveUniform);
  FN(glGetUniformLocation);
  FN(glDeleteProgram);
  FN(glGetUniformfv);
  FN(glGetUniformiv);
  FN(glUseProgram);
  FN(glUniform1iv);
  FN(glUniform4fv);
  FN(glUniform3fv);
  FN(glUniform2fv);
  FN(glUniform1fv);
  FN(glUniformMatrix4fv);
  r->v = realloc(r->v, (size_t)(r->nv + 1) * sizeof *r->v);
  variant *v = &r->v[r->nv++];
  *v = (variant){.alpha_func = alpha_func, .bgra = bgra, .bias = bias, .alpha_ref = -1};
  if (!r->vsrc || !r->fsrc) {
    once(0x70000, "a program without its sources (a binary?): not made for the draw state");
    return v;
  }
  char names[2048] = "";
  GLuint q = glCreateProgram_();
  GLint n = 0;
  glGetProgramiv_(p, GL_ACTIVE_ATTRIBUTES, &n);
  for (GLint i = 0; i < n; i++) {
    char name[256];
    GLint size;
    GLenum type;
    glGetActiveAttrib_(p, (GLuint)i, sizeof name, NULL, &size, &type, name);
    GLint l = glGetAttribLocation_(p, name);
    if (l < 0) continue;
    glBindAttribLocation_(q, (GLuint)l, name);
    if (l < 32 && (bgra >> l & 1) && strlen(names) + strlen(name) + 2 < sizeof names) strcat(strcat(names, name), " ");
  }
  rs_gles_variant how = {alpha_func, bias, *names ? names : NULL};
  for (int k = 0; k < 2; k++) {
    char *es = rs_gles_convert(k ? r->fsrc : r->vsrc, k, &how);
    const GLchar *one = k ? spoilt(&es) : es;
    GLuint s = glCreateShader_(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
    glShaderSource_(s, 1, &one, NULL);
    glCompileShader_(s);
    glAttachShader_(q, s);
    glDeleteShader_(s);
    free(es);
  }
  glLinkProgram_(q);
  GLint ok = 0;
  glGetProgramiv_(q, GL_LINK_STATUS, &ok);
  if (!ok) {
    char what[100];
    snprintf(what, sizeof what, ", for the draw state (alpha test 0x%x, BGRA attributes 0x%x, LOD bias %d)", alpha_func,
             bgra, bias);
    refused(q, r, what);
    glDeleteProgram_(q);
    return v;
  }
  count.variants++;
  // the locations and the values the first program has
  glGetProgramiv_(p, GL_ACTIVE_UNIFORMS, &n);
  v->loc = NULL;
  int nloc = 0;
  glUseProgram_(q);
  for (GLint i = 0; i < n; i++) {
    char name[256];
    GLint size;
    GLenum type;
    glGetActiveUniform_(p, (GLuint)i, sizeof name, NULL, &size, &type, name);
    size_t len = strlen(name);
    int array = len > 3 && !strcmp(name + len - 3, "[0]");
    if (array) name[len - 3] = 0;
    for (GLint e = 0; e < size; e++) {
      char el[280];
      snprintf(el, sizeof el, array ? "%s[%d]" : "%s", name, (int)e);
      GLint a = glGetUniformLocation_(p, el), b = glGetUniformLocation_(q, el);
      if (a < 0) continue;
      if (a >= nloc) {
        v->loc = realloc(v->loc, (size_t)(a + 1) * sizeof *v->loc);
        for (; nloc <= a; nloc++) v->loc[nloc] = -1;
      }
      v->loc[a] = b;
      if (b < 0) continue;
      GLfloat f[16];
      GLint u[4];
      switch (type) {
        case GL_FLOAT_VEC4: glGetUniformfv_(p, a, f), glUniform4fv_(b, 1, f); break;
        case GL_FLOAT_VEC3: glGetUniformfv_(p, a, f), glUniform3fv_(b, 1, f); break;
        case GL_FLOAT_VEC2: glGetUniformfv_(p, a, f), glUniform2fv_(b, 1, f); break;
        case GL_FLOAT: glGetUniformfv_(p, a, f), glUniform1fv_(b, 1, f); break;
        case GL_FLOAT_MAT4: glGetUniformfv_(p, a, f), glUniformMatrix4fv_(b, 1, GL_FALSE, f); break;
        case GL_INT: case GL_BOOL: case GL_SAMPLER_2D: case GL_SAMPLER_CUBE: case GL_SAMPLER_3D:
          glGetUniformiv_(p, a, u), glUniform1iv_(b, 1, u); break;
        default: once(0x70000 | type, "a uniform of type 0x%x: not kept for the draw state", type);
      }
    }
  }
  r->nloc = nloc > r->nloc ? nloc : r->nloc;
  v->alpha_ref = glGetUniformLocation_(q, "rs_alpha_ref");
  if (bias) {
    v->bias_loc = calloc((size_t)r->ns + 1, sizeof *v->bias_loc),
    v->bias_now = calloc((size_t)r->ns + 1, sizeof *v->bias_now);
    for (int i = 0; i < r->ns; i++) {
      char name[80];
      snprintf(name, sizeof name, "rs_b_%s", r->s[i].name);
      v->bias_loc[i] = glGetUniformLocation_(q, name);
    }
  }
  v->id = q;
  g_used = q;
  return v;
}

// A uniform of the program in use: it, and what was made from it for the draw state
#define EACH_VARIANT(set, vset)                                           \
  do {                                                                    \
    prog *r_ = prg_of(g_prog);                                            \
    if (r_->refused) break;                                               \
    if (g_used != g_prog) {                                               \
      FN(glUseProgram);                                                   \
      glUseProgram_(g_used = g_prog);                                     \
    }                                                                     \
    set;                                                                  \
    for (int i_ = 0; i_ < r_->nv; i_++) {                                 \
      variant *v_ = &r_->v[i_];                                           \
      if (!v_->id || loc < 0 || loc >= r_->nloc || v_->loc[loc] < 0) continue; \
      GLint l_ = v_->loc[loc];                                            \
      GLuint q_ = v_->id;                                                 \
      vset;                                                               \
    }                                                                     \
  } while (0)
// (OpenGL ES 3.0 has no glProgramUniform: the program put in use for it)
#define IN_VARIANT(set31, set30)                                          \
  do {                                                                    \
    if (drv.es31) set31;                                                  \
    else {                                                                \
      FN(glUseProgram);                                                   \
      glUseProgram_(q_), set30, glUseProgram_(g_prog);                    \
    }                                                                     \
  } while (0)
#define UNIFORM_V(name, type)                                             \
  static void es_gl##name(GLint loc, GLsizei n, const type *v) {          \
    FN(gl##name);                                                         \
    FN(glProgram##name);                                                  \
    EACH_VARIANT(gl##name##_(loc, n, v), IN_VARIANT(glProgram##name##_(q_, l_, n, v), gl##name##_(l_, n, v))); \
  }
UNIFORM_V(Uniform1fv, GLfloat)
UNIFORM_V(Uniform2fv, GLfloat)
UNIFORM_V(Uniform3fv, GLfloat)
static void es_glUniform4fv_all(GLint loc, GLsizei n, const GLfloat *v) {
  FN(glUniform4fv);
  FN(glProgramUniform4fv);
  EACH_VARIANT(glUniform4fv_(loc, n, v), IN_VARIANT(glProgramUniform4fv_(q_, l_, n, v), glUniform4fv_(l_, n, v)));
}
static void es_glUniform4fv(GLint loc, GLsizei n, const GLfloat *v) {
  if (loc >= BLOCK_LOC) {
    prog *r = prg_of(g_prog);
    int i = loc - BLOCK_LOC;
    if (i + n > r->blockn) n = r->blockn - i;
    if (n > 0 && memcmp(r->blockv + 4 * i, v, (size_t)n * 16))
      memcpy(r->blockv + 4 * i, v, (size_t)n * 16), r->dirty = 1;
    return;
  }
  es_glUniform4fv_all(loc, n, v);
}
static void es_glUniform1iv_all(GLint loc, GLsizei n, const GLint *v) {
  FN(glUniform1iv);
  FN(glProgramUniform1iv);
  EACH_VARIANT(glUniform1iv_(loc, n, v), IN_VARIANT(glProgramUniform1iv_(q_, l_, n, v), glUniform1iv_(l_, n, v)));
}
static void es_glUniform1iv(GLint loc, GLsizei n, const GLint *v) {
  prog *r = prg_of(g_prog);
  for (int i = 0; i < r->ns && n > 0; i++)
    if (r->s[i].loc == loc) r->s[i].unit = v[0];
  es_glUniform1iv_all(loc, n, v);
}
static void es_glUniformMatrix4fv(GLint loc, GLsizei n, GLboolean transpose, const GLfloat *v) {
  FN(glUniformMatrix4fv);
  FN(glProgramUniformMatrix4fv);
  EACH_VARIANT(
      glUniformMatrix4fv_(loc, n, transpose, v),
      IN_VARIANT(glProgramUniformMatrix4fv_(q_, l_, n, transpose, v), glUniformMatrix4fv_(l_, n, transpose, v)));
}
static void es_glUniform1f(GLint loc, GLfloat a) { es_glUniform1fv(loc, 1, &a); }
static void es_glUniform2f(GLint loc, GLfloat a, GLfloat b) { es_glUniform2fv(loc, 1, (GLfloat[]){a, b}); }
static void es_glUniform3f(GLint loc, GLfloat a, GLfloat b, GLfloat c) {
  es_glUniform3fv(loc, 1, (GLfloat[]){a, b, c});
}
static void es_glUniform4f(GLint loc, GLfloat a, GLfloat b, GLfloat c, GLfloat d) {
  es_glUniform4fv(loc, 1, (GLfloat[]){a, b, c, d});
}
static void es_glUniform1i(GLint loc, GLint a) { es_glUniform1iv(loc, 1, &a); }

static void es_glBindFragDataLocation(GLuint p, GLuint color, const GLchar *name) {
  (void)p;
  if (color) once(0x70001, "glBindFragDataLocation of %s at %u: not done", name, color);
}

// --- vertex arrays ---
// (the attributes in BGRA order, by vertex array object)
typedef struct {
  uint32_t bgra, on;
} vao;
static table g_vao;
static GLuint g_vao_bound;
static vao *vao_now(void) { return rec(&g_vao, g_vao_bound, sizeof(vao)); }
static void es_glBindVertexArray(GLuint a) {
  FN(glBindVertexArray);
  vao *v = vao_now();
  v->bgra = g_attr_bgra, v->on = g_attr_on;
  g_vao_bound = a;
  v = vao_now();
  g_attr_bgra = v->bgra, g_attr_on = v->on;
  glBindVertexArray_(a);
}
static void es_glDeleteVertexArrays(GLsizei n, const GLuint *list) {
  FN(glDeleteVertexArrays);
  for (GLsizei i = 0; i < n; i++) {
    if (!list[i]) continue;
    if (list[i] == g_vao_bound) g_vao_bound = 0, g_attr_bgra = vao_now()->bgra, g_attr_on = vao_now()->on;
    memset(rec(&g_vao, list[i], sizeof(vao)), 0, sizeof(vao));
  }
  glDeleteVertexArrays_(n, list);
}
static void es_glVertexAttribPointer(GLuint i, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void *p) {
  FN(glVertexAttribPointer);
  uint32_t bit = i < 32 ? 1u << i : 0;
  if (size == GL_BGRA) size = 4, g_attr_bgra |= bit;
  else g_attr_bgra &= ~bit;
  glVertexAttribPointer_(i, size, type, norm, stride, p);
}
static void es_glEnableVertexAttribArray(GLuint i) {
  FN(glEnableVertexAttribArray);
  if (i < 32) g_attr_on |= 1u << i;
  glEnableVertexAttribArray_(i);
}
static void es_glDisableVertexAttribArray(GLuint i) {
  FN(glDisableVertexAttribArray);
  if (i < 32) g_attr_on &= ~(1u << i);
  glDisableVertexAttribArray_(i);
}

// --- a draw that samples the target it draws into (picture_gl.c asks for a texture barrier before it) ---
static GLuint g_own_tex, g_own_copy, g_own_w, g_own_h, g_own_fmt;
static uint64_t g_own_units;
static void es_glTextureBarrier(void) {
  FN(glGetFramebufferAttachmentParameteriv);
  FN(glGenTextures);
  FN(glDeleteTextures);
  FN(glBindTexture);
  FN(glTexStorage2D);
  FN(glTexParameteri);
  FN(glActiveTexture);
  FN(glCopyTexSubImage2D);
  GLint kind = 0, name = 0;
  glGetFramebufferAttachmentParameteriv_(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                         GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &kind);
  if (kind != GL_TEXTURE) return;
  glGetFramebufferAttachmentParameteriv_(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                         GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
  tex *t = tex_of((GLuint)name);
  glActiveTexture_(GL_TEXTURE0);
  static EGLContext of;
  if (of != eglGetCurrentContext()) of = eglGetCurrentContext(), g_own_copy = 0;  // (another context's name)
  if (!g_own_copy || g_own_w != (GLuint)t->w || g_own_h != (GLuint)t->h || g_own_fmt != t->internal) {
    if (g_own_copy) glDeleteTextures_(1, &g_own_copy);
    glGenTextures_(1, &g_own_copy);
    glBindTexture_(GL_TEXTURE_2D, g_own_copy);
    glTexStorage2D_(GL_TEXTURE_2D, 1, t->internal, t->w, t->h);
    g_own_w = (GLuint)t->w, g_own_h = (GLuint)t->h, g_own_fmt = t->internal;
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  glBindTexture_(GL_TEXTURE_2D, g_own_copy);
  glCopyTexSubImage2D_(GL_TEXTURE_2D, 0, 0, 0, 0, 0, t->w, t->h);
  count.own_copies++;
  g_own_tex = (GLuint)name, g_own_units = 1;
  for (int u = 0; u < 32; u++)
    if (g_bound[u].t2d == (GLuint)name) {
      glActiveTexture_((GLenum)(GL_TEXTURE0 + u));
      glBindTexture_(GL_TEXTURE_2D, g_own_copy);
      g_own_units |= (uint64_t)1 << u;
    } else if (u == 0) {
      glBindTexture_(GL_TEXTURE_2D, g_bound[0].t2d);
    }
  glActiveTexture_(GL_TEXTURE0 + g_unit);
}
static void own_after(void) {
  FN(glBindTexture);
  FN(glActiveTexture);
  for (int u = 0; u < 32; u++)
    if (g_own_units >> u & 1)
      glActiveTexture_((GLenum)(GL_TEXTURE0 + u)), glBindTexture_(GL_TEXTURE_2D, g_bound[u].t2d);
  glActiveTexture_(GL_TEXTURE0 + g_unit);
  g_own_units = 0;
}

// --- draws ---
static float bias_of(const prog *r, int i) {
  GLint u = r->s[i].unit;
  return u < 0 || u >= 48 ? 0 : tex_of(r->s[i].cube ? g_bound[u].cube : g_bound[u].t2d)->bias;
}
// The block's values for this draw: written on along a buffer, never over what the GPU may still read
#define RING (1 << 20)
static void block_for(prog *r) {
  FN(glGenBuffers);
  FN(glBindBuffer);
  FN(glBufferData);
  FN(glMapBufferRange);
  FN(glUnmapBuffer);
  FN(glBindBufferRange);
  FN(glGetIntegerv);
  static GLuint ring;
  static GLint align;
  static unsigned gen;
  static GLintptr at, bound_at = -1;
  GLsizeiptr n = (GLsizeiptr)r->blockn * 16;
  if (!ring) glGenBuffers_(1, &ring), glGetIntegerv_(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &align), at = RING;
  if (r->dirty || r->ring_gen != gen) {
    glBindBuffer_(GL_UNIFORM_BUFFER, ring);
    if (at + n > RING) glBufferData_(GL_UNIFORM_BUFFER, RING, NULL, GL_STREAM_DRAW), at = 0, gen++;
    void *p = glMapBufferRange_(GL_UNIFORM_BUFFER, at, n,
                                GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
    if (p) memcpy(p, r->blockv, (size_t)n);
    glUnmapBuffer_(GL_UNIFORM_BUFFER);
    r->ring_at = at, r->ring_gen = gen, r->dirty = 0;
    at = (at + n + align - 1) / align * align;
    bound_at = -1;
  }
  if (bound_at != r->ring_at) glBindBufferRange_(GL_UNIFORM_BUFFER, 0, ring, bound_at = r->ring_at, n);
}
static int before(void) {  // 0: nothing to draw with
  FN(glUseProgram);
  FN(glUniform1f);
  count.draws++;
  static int look = -1;  // RS_GL_ES_DEBUG: what is drawn into, where it is not complete
  if (look < 0) look = env_is("RS_GL_ES_DEBUG", "1");
  if (look) {
    FN(glCheckFramebufferStatus);
    FN(glGetFramebufferAttachmentParameteriv);
    GLenum st = glCheckFramebufferStatus_(GL_DRAW_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
      GLint name[2] = {0}, kind[2] = {0};
      for (int i = 0; i < 2; i++) {
        GLenum at = i ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0;
        glGetFramebufferAttachmentParameteriv_(GL_DRAW_FRAMEBUFFER, at, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
                                               &kind[i]);
        if (kind[i])
          glGetFramebufferAttachmentParameteriv_(GL_DRAW_FRAMEBUFFER, at, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
                                                 &name[i]);
      }
      const tex *c = tex_of(kind[0] == GL_TEXTURE ? (GLuint)name[0] : 0),
                *d = tex_of(kind[1] == GL_TEXTURE ? (GLuint)name[1] : 0);
      once(0xc0000 | (c->internal & 0xffff),
           "drawn into a framebuffer that is not complete (0x%x): colour 0x%x (asked 0x%x) %dx%d, depth 0x%x %dx%d", st,
           c->internal, c->asked, c->w, c->h, d->internal, d->w, d->h);
    }
  }
  if (!g_prog) {
    once(0x80000, "a draw with no GLSL program (fixed function): left out");
    return 0;
  }
  prog *r = prg_of(g_prog);
  if (r->refused) return 0;
  if (r->blockn) block_for(r), count.block_draws++;
  unsigned af = g_alpha_on && g_alpha_func != GL_ALWAYS ? g_alpha_func : 0;
  uint32_t bgra = g_attr_bgra & g_attr_on & r->attribs;
  int bias = 0;
  if (g_biased)
    for (int i = 0; i < r->ns && !bias; i++) bias = bias_of(r, i) != 0;
  if (af) count.alpha_draws++;
  if (bias) count.bias_draws++;
  if (bgra) count.bgra_draws++;
  GLuint want = g_prog;
  if (af || bgra || bias) {
    variant *v = NULL;
    for (int i = 0; i < r->nv && !v; i++)
      if (r->v[i].alpha_func == af && r->v[i].bgra == bgra && r->v[i].bias == bias) v = &r->v[i];
    if (!v) v = make_variant(g_prog, r, af, bgra, bias);
    if (v->id) want = v->id;
    else if (af || bgra) return 0;  // (without its LOD bias alone it can be drawn)
    if (g_used != want) glUseProgram_(g_used = want);
    if (v->id && v->alpha_ref >= 0) glUniform1f_(v->alpha_ref, g_alpha_ref);
    if (v->id && bias)
      for (int i = 0; i < r->ns; i++) {
        float b = bias_of(r, i);
        if (v->bias_loc[i] >= 0 && b != v->bias_now[i]) glUniform1f_(v->bias_loc[i], v->bias_now[i] = b);
      }
    return 1;
  }
  if (g_used != want) glUseProgram_(g_used = want);
  return 1;
}
static void after(void) {
  if (g_own_units) own_after();
}

// GL_QUADS as triangles: the indices of every quad from the first vertex on (its remainder by 4 is in them)
static GLuint g_quads;
static GLsizei g_quads_n;
static GLint g_quads_from;
static void quads(GLint first, GLsizei n, GLsizei instances) {
  FN(glGenBuffers);
  FN(glBindBuffer);
  FN(glBufferData);
  FN(glGetIntegerv);
  FN(glDrawElementsInstanced);
  count.quads++;
  GLint was = 0;
  glGetIntegerv_(GL_ELEMENT_ARRAY_BUFFER_BINDING, &was);
  if (!g_quads) glGenBuffers_(1, &g_quads);
  glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER, g_quads);
  if (first + n > g_quads_n || first % 4 != g_quads_from) {
    g_quads_n = first + n < 4096 ? 4096 : (first + n) * 2, g_quads_from = first % 4;
    uint32_t *ix = malloc((size_t)g_quads_n / 4 * 24 + 24);
    for (uint32_t q = 0; q < (uint32_t)g_quads_n / 4; q++) {
      uint32_t v = q * 4 + (uint32_t)g_quads_from;
      const uint32_t k[6] = {v, v + 1, v + 2, v, v + 2, v + 3};
      memcpy(ix + q * 6, k, sizeof k);
    }
    glBufferData_(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)g_quads_n / 4 * 24, ix, GL_STATIC_DRAW);
    free(ix);
  }
  glDrawElementsInstanced_(GL_TRIANGLES, n / 4 * 6, GL_UNSIGNED_INT, (const void *)(size_t)(first / 4 * 24), instances);
  glBindBuffer_(GL_ELEMENT_ARRAY_BUFFER, (GLuint)was);
}

static GLenum as_triangles(GLenum mode) {
  return mode == GL_POLYGON ? GL_TRIANGLE_FAN : mode == GL_QUAD_STRIP ? GL_TRIANGLE_STRIP : mode;
}
static void es_glDrawArraysInstanced(GLenum mode, GLint first, GLsizei n, GLsizei instances) {
  FN(glDrawArraysInstanced);
  if (before()) {
    if (mode == GL_QUADS) quads(first, n, instances);
    else glDrawArraysInstanced_(as_triangles(mode), first, n, instances);
  }
  after();
}
static void es_glDrawArrays(GLenum mode, GLint first, GLsizei n) {
  FN(glDrawArrays);
  if (before()) {
    if (mode == GL_QUADS) quads(first, n, 1);
    else glDrawArrays_(as_triangles(mode), first, n);
  }
  after();
}
static void es_glDrawElements(GLenum mode, GLsizei n, GLenum type, const void *at) {
  FN(glDrawElements);
  if (mode == GL_QUADS) once(0x80000 | mode, "indexed quads: not done");
  else if (before()) glDrawElements_(as_triangles(mode), n, type, at);
  after();
}
static void es_glDrawElementsInstanced(GLenum mode, GLsizei n, GLenum type, const void *at, GLsizei instances) {
  FN(glDrawElementsInstanced);
  if (mode == GL_QUADS) once(0x80000 | mode, "indexed quads: not done");
  else if (before()) glDrawElementsInstanced_(as_triangles(mode), n, type, at, instances);
  after();
}

// --- state ---
static int cap_known(GLenum cap) {
  switch (cap) {
    case GL_BLEND:
    case GL_CULL_FACE:
    case GL_DEPTH_TEST:
    case GL_DITHER:
    case GL_POLYGON_OFFSET_FILL:
    case GL_SCISSOR_TEST:
    case GL_STENCIL_TEST: case GL_SAMPLE_ALPHA_TO_COVERAGE: case GL_SAMPLE_COVERAGE: case GL_RASTERIZER_DISCARD:
    case GL_PRIMITIVE_RESTART_FIXED_INDEX: case GL_DEBUG_OUTPUT: case GL_DEBUG_OUTPUT_SYNCHRONOUS:
      return 1;
  }
  return 0;
}
static int g_srgb;
static void capability(GLenum cap, int on) {
  FN(glEnable);
  FN(glDisable);
  if (cap == GL_ALPHA_TEST) {
    g_alpha_on = on;
    return;
  }
  if (cap == GL_FRAMEBUFFER_SRGB) {
    if (on && !g_srgb) once(0x90000, "GL_FRAMEBUFFER_SRGB: always on in OpenGL ES, for sRGB targets");
    g_srgb = on;
    return;
  }
  if (!cap_known(cap)) {
    if (on) once(0x90000 | cap, "glEnable(0x%x): left out", cap);
    return;
  }
  (on ? glEnable_ : glDisable_)(cap);
}
static void es_glEnable(GLenum cap) { ready(), capability(cap, 1); }
static void es_glDisable(GLenum cap) { ready(), capability(cap, 0); }
static GLboolean es_glIsEnabled(GLenum cap) {
  FN(glIsEnabled);
  return cap == GL_ALPHA_TEST         ? (GLboolean)g_alpha_on
         : cap == GL_FRAMEBUFFER_SRGB ? (GLboolean)g_srgb
         : cap_known(cap)             ? glIsEnabled_(cap)
                                      : 0;
}
static void es_glAlphaFunc(GLenum func, GLfloat ref) {
  g_alpha_func = func, g_alpha_ref = ref < 0 ? 0 : ref > 1 ? 1 : ref;
}
static GLenum g_polygon = GL_FILL;
static void es_glPolygonMode(GLenum face, GLenum mode) {
  (void)face;
  g_polygon = mode;
  if (mode != GL_FILL) once(0x90001, "glPolygonMode(0x%x): drawn filled", mode);
}
static void es_glClearDepth(GLdouble d) {
  FN(glClearDepthf);
  glClearDepthf_((GLfloat)d);
}
static GLenum g_draw_buffer = GL_BACK;
static void es_glDrawBuffer(GLenum b) {
  FN(glDrawBuffers);
  g_draw_buffer = b;
  glDrawBuffers_(1, &b);
}
static void es_glPointSize(GLfloat s) {
  if (s != 1) once(0x90002, "glPointSize(%g): left out", s);
}
static void es_glPixelStorei(GLenum pname, GLint v) {
  FN(glPixelStorei);
  switch (pname) {
    case GL_UNPACK_SWAP_BYTES:
    case GL_UNPACK_LSB_FIRST:
    case GL_PACK_SWAP_BYTES:
    case GL_PACK_LSB_FIRST:
    case GL_PACK_IMAGE_HEIGHT:
    case GL_PACK_SKIP_IMAGES:
      if (v) once(0xa0000 | pname, "pixel store 0x%x = %d: left out", pname, v);
      return;
  }
  glPixelStorei_(pname, v);
}
// (the pixel store the render API keeps around its uploads, render_gl.c)
static GLint g_store[5];
static const GLenum k_store[5] = {GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS,
                                  GL_PIXEL_UNPACK_BUFFER_BINDING};
static void es_glPushClientAttrib(GLbitfield mask) {
  (void)mask;
  FN(glGetIntegerv);
  for (int i = 0; i < 5; i++) glGetIntegerv_(k_store[i], &g_store[i]);
}
static void es_glPopClientAttrib(void) {
  FN(glPixelStorei);
  FN(glBindBuffer);
  for (int i = 0; i < 4; i++) glPixelStorei_(k_store[i], g_store[i]);
  glBindBuffer_(GL_PIXEL_UNPACK_BUFFER, (GLuint)g_store[4]);
}

static void es_glGetIntegerv(GLenum pname, GLint *v) {
  FN(glGetIntegerv);
  switch (pname) {
    case GL_POLYGON_MODE: v[0] = v[1] = (GLint)g_polygon; return;
    case GL_DRAW_BUFFER: glGetIntegerv_(GL_DRAW_BUFFER0, v); return;
    case GL_CURRENT_PROGRAM: *v = (GLint)g_prog; return;  // (not one made for the draw state)
    case GL_TEXTURE_BINDING_1D: *v = (GLint)g_bound[g_unit].t1d; return;
    case GL_TEXTURE_BINDING_2D: *v = (GLint)g_bound[g_unit].t2d; return;
    case GL_MAX_VARYING_FLOATS: glGetIntegerv_(GL_MAX_VARYING_VECTORS, v), *v *= 4; return;
    case GL_MAX_TEXTURE_UNITS: case GL_MAX_TEXTURE_COORDS: *v = 8; return;
    case GL_MAX_CLIP_PLANES: *v = 6; return;
    case GL_ALPHA_TEST_FUNC: *v = (GLint)g_alpha_func; return;
    case GL_ALPHA_TEST: *v = g_alpha_on; return;
    case GL_FRAMEBUFFER_SRGB: *v = g_srgb; return;
    case GL_DOUBLEBUFFER: *v = 1; return;
    case GL_AUX_BUFFERS: case GL_STEREO: *v = 0; return;
  }
  glGetIntegerv_(pname, v);
}
static void es_glGetBooleanv(GLenum pname, GLboolean *v) {
  FN(glGetBooleanv);
  if (pname == GL_ALPHA_TEST) *v = (GLboolean)g_alpha_on;
  else if (pname == GL_FRAMEBUFFER_SRGB) *v = (GLboolean)g_srgb;
  else glGetBooleanv_(pname, v);
}
static void es_glGetFloatv(GLenum pname, GLfloat *v) {
  FN(glGetFloatv);
  if (pname == GL_ALPHA_TEST_REF) *v = g_alpha_ref;
  else glGetFloatv_(pname, v);
}
// The version as a desktop one's text (picture_gl.c reads the number), the extensions the callers ask for
static const GLubyte *es_glGetString(GLenum name) {
  FN(glGetString);
  static char version[200];
  if (name == GL_VERSION) {
    ready();
    if (!version[0]) snprintf(version, sizeof version, "3.0 (%s)", (const char *)glGetString_(GL_VERSION));
    return (const GLubyte *)version;
  }
  return name == GL_EXTENSIONS ? NULL : glGetString_(name);
}
static const GLubyte *es_glGetStringi(GLenum name, GLuint i) {
  FN(glGetStringi);
  if (name == GL_EXTENSIONS && i == 0)
    return (const GLubyte *)"GL_ARB_texture_barrier";  // (a copy: es_glTextureBarrier)
  return glGetStringi_(name, i);
}

static void *es_glMapBuffer(GLenum target, GLenum access) {
  FN(glMapBufferRange);
  FN(glGetBufferParameteriv);
  GLint n = 0;
  glGetBufferParameteriv_(target, GL_BUFFER_SIZE, &n);
  if (n <= 0) return NULL;
  GLbitfield how = access == GL_READ_ONLY    ? GL_MAP_READ_BIT
                   : access == GL_WRITE_ONLY ? GL_MAP_WRITE_BIT
                                             : GL_MAP_READ_BIT | GL_MAP_WRITE_BIT;
  return glMapBufferRange_(target, 0, n, how);
}

#define E(name) {#name, (void *)es_##name}
static const struct {
  const char *name;
  void *fn;
} k_layer[] = {
    E(glActiveTexture),
    E(glBindTexture),
    E(glDeleteTextures),
    E(glTexParameteri),
    E(glTexParameterf),
    E(glTexImage2D),
    E(glTexImage1D),
    E(glTexSubImage2D),
    E(glCompressedTexImage2D),
    E(glCompressedTexSubImage2D),
    E(glFramebufferTexture2D),
    E(glGetTextureLevelParameteriv),
    E(glGetTexLevelParameteriv),
    E(glGetNamedRenderbufferParameteriv),
    E(glReadPixels),
    E(glGetTexImage),
    E(glCreateShader),
    E(glShaderSource),
    E(glCompileShader),
    E(glDeleteShader),
    E(glAttachShader),
    E(glLinkProgram),
    E(glDeleteProgram),
    E(glUseProgram),
    E(glGetUniformLocation),
    E(glUniform1fv),
    E(glUniform2fv),
    E(glUniform3fv),
    E(glUniform4fv),
    E(glUniform1iv),
    E(glUniformMatrix4fv),
    E(glUniform1f),
    E(glUniform2f),
    E(glUniform3f),
    E(glUniform4f),
    E(glUniform1i),
    E(glBindFragDataLocation),
    E(glBindVertexArray),
    E(glDeleteVertexArrays),
    E(glVertexAttribPointer),
    E(glEnableVertexAttribArray),
    E(glDisableVertexAttribArray),
    E(glTextureBarrier),
    E(glDrawArraysInstanced),
    E(glDrawArrays),
    E(glDrawElements),
    E(glDrawElementsInstanced),
    E(glEnable),
    E(glDisable),
    E(glIsEnabled),
    E(glAlphaFunc),
    E(glPolygonMode),
    E(glClearDepth),
    E(glDrawBuffer),
    E(glPointSize),
    E(glPixelStorei),
    E(glPushClientAttrib),
    E(glPopClientAttrib),
    E(glGetIntegerv),
    E(glGetBooleanv),
    E(glGetFloatv),
    E(glGetString),
    E(glGetStringi),
    E(glMapBuffer),
    {"glDrawArraysInstancedARB", (void *)es_glDrawArraysInstanced},
    {"glDrawElementsInstancedARB", (void *)es_glDrawElementsInstanced},
    {"glTextureBarrierNV", (void *)es_glTextureBarrier},
};

static void missing(void) { once(0xb0000, "a call OpenGL ES has not"); }

void *rs_gles_find(const char *name) {
  if (!rs_gles_on()) return NULL;
  for (size_t i = 0; i < sizeof k_layer / sizeof *k_layer; i++)
    if (!strcmp(k_layer[i].name, name)) return k_layer[i].fn;
  size_t n = strlen(name);
  char core[128];
  snprintf(core, sizeof core, "%.*s", (int)(n < 127 ? n : 127), name);
  if (n > 3 && (!strcmp(name + n - 3, "ARB") || !strcmp(name + n - 3, "EXT"))) core[n - 3] = 0;
  // (dlsym alone: eglGetProcAddress answers a name it does not know)
  static void *lib;
  if (!lib && !(lib = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL)))
    lib = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
  void *p = lib ? dlsym(lib, core) : NULL;
  if (!p) {
    fprintf(stderr, "[rs-gles] OpenGL ES has no %s: calls of it do nothing\n", name);
    p = (void *)missing;
  }
  return p;
}
