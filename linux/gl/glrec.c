// RS_GL_RECORD=FILE: every OpenGL call that draws, as libRSSystemGL hands it to the driver, into FILE (gen_glrec.py;
// test/glreplay.c draws it again). A developer's tool. The file holds the game's textures and shaders: keep it here.
#include <EGL/egl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>

#include "gles.h"
#include "glrec.h"

void *rs_system_gl_driver(const char *name);  // system_gl.c: the driver's own, or the OpenGL ES layer's
#define rec_driver rs_system_gl_driver

static FILE *rec_f;
static pthread_mutex_t rec_mu = PTHREAD_MUTEX_INITIALIZER;

static void rec_bytes(const void *p, size_t n) { fwrite(p, 1, n, rec_f); }
static void rec_u32(uint32_t v) { rec_bytes(&v, 4); }
static void rec_u64(uint64_t v) { rec_bytes(&v, 8); }
static void rec_f32(float v) { rec_bytes(&v, 4); }
static void rec_f64(double v) { rec_bytes(&v, 8); }
// a blob: its length (2^32-1: a NULL pointer), the bytes, to a multiple of 4
static void rec_blob(const void *p, size_t n) {
  if (!p) {
    rec_u32(0xffffffffu);
    return;
  }
  rec_u32((uint32_t)n);
  rec_bytes(p, n);
  static const char zero[4];
  if (n & 3) rec_bytes(zero, 4 - (n & 3));
}
static GLint rec_get(GLenum what) {
  static void (*get)(GLenum, GLint *);
  if (!get) get = (void (*)(GLenum, GLint *))rec_driver("glGetIntegerv");
  GLint v = 0;
  get(what, &v);
  return v;
}
// a pointer that may be an offset into a bound buffer: 0 and the offset, or 1 and the blob
static void rec_offset(const void *p) { rec_u32(0), rec_u64((uint64_t)(uintptr_t)p); }
static void rec_index(const void *p, GLsizei count, GLenum type) {
  if (rec_get(GL_ELEMENT_ARRAY_BUFFER_BINDING)) rec_offset(p);
  else rec_u32(1), rec_blob(p, (size_t)count * (type == GL_UNSIGNED_INT ? 4 : type == GL_UNSIGNED_SHORT ? 2 : 1));
}
static void rec_attrib(const void *p) {
  static int said;
  if (p && !rec_get(GL_ARRAY_BUFFER_BINDING) && !said++)
    fprintf(stderr, "[rs-gl] record: a vertex array in the program's memory: not recorded\n");
  rec_offset(p);
}
static void rec_image(const void *p, GLsizei w, GLsizei h, GLsizei d, GLenum format, GLenum type) {
  if (rec_get(GL_PIXEL_UNPACK_BUFFER_BINDING)) {
    rec_offset(p);
    return;
  }
  size_t align = (size_t)rec_get(GL_UNPACK_ALIGNMENT), row = (size_t)rec_get(GL_UNPACK_ROW_LENGTH);
  size_t px = rs_gles_pixel_bytes(format, type);
  size_t pitch = ((row ? row : (size_t)w) * px + align - 1) / align * align;
  rec_u32(1);
  rec_blob(p, h > 0 && d > 0 && w > 0 ? pitch * ((size_t)h * (size_t)d - 1) + (size_t)w * px : 0);
}

static void rec_context(void);

static void *map_p[2];
static uint64_t map_at[2], map_n[2];
static uint32_t map_access[2], map_whole[2];
static int map_slot(GLenum target) { return target == GL_ELEMENT_ARRAY_BUFFER; }

static void rec_glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length);
static void *rec_glMapBuffer(GLenum target, GLenum access);
static void *rec_glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access);
static GLboolean rec_glUnmapBuffer(GLenum target);

#include "glrec_record.inc"

static void rec_context(void) {
  static EGLContext last;
  static EGLint lw, lh;
  EGLContext c = eglGetCurrentContext();
  if (c != last) {
    last = c;
    rec_u32(R_CONTEXT), rec_u64((uint64_t)(uintptr_t)c);
    EGLint w = 0, h = 0;
    eglQuerySurface(eglGetCurrentDisplay(), eglGetCurrentSurface(EGL_DRAW), EGL_WIDTH, &w);
    eglQuerySurface(eglGetCurrentDisplay(), eglGetCurrentSurface(EGL_DRAW), EGL_HEIGHT, &h);
    if (w != lw || h != lh) rec_u32(R_WINDOW), rec_u32((uint32_t)(lw = w)), rec_u32((uint32_t)(lh = h));
  }
}

static void rec_glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length) {
  static __typeof__(glShaderSource) *real;
  if (!real) real = (__typeof__(real))rec_driver("glShaderSource");
  pthread_mutex_lock(&rec_mu);
  rec_context();
  real(shader, count, string, length);
  size_t n = 0;
  for (GLsizei i = 0; i < count; i++) n += length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
  char *all = malloc(n + 1);
  n = 0;
  for (GLsizei i = 0; i < count; i++) {
    size_t k = length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
    memcpy(all + n, string[i], k), n += k;
  }
  all[n] = 0;
  rec_u32(R_glShaderSource), rec_u32(shader), rec_blob(all, n + 1);
  free(all);
  pthread_mutex_unlock(&rec_mu);
}

static void *mapped(GLenum target, void *p, uint64_t at, uint64_t n, uint32_t access, uint32_t whole) {
  int s = map_slot(target);
  map_p[s] = p, map_at[s] = at, map_n[s] = n, map_access[s] = access, map_whole[s] = whole;
  return p;
}
static void *rec_glMapBuffer(GLenum target, GLenum access) {
  static __typeof__(glMapBuffer) *real;
  static __typeof__(glGetBufferParameteriv) *param;
  if (!real) real = (__typeof__(real))rec_driver("glMapBuffer");
  if (!param) param = (__typeof__(param))rec_driver("glGetBufferParameteriv");
  GLint n = 0;
  param(target, GL_BUFFER_SIZE, &n);
  return mapped(target, real(target, access), 0, (uint64_t)n, access, 1);
}
static void *rec_glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) {
  static __typeof__(glMapBufferRange) *real;
  if (!real) real = (__typeof__(real))rec_driver("glMapBufferRange");
  return mapped(target, real(target, offset, length, access), (uint64_t)offset, (uint64_t)length, access, 0);
}
static GLboolean rec_glUnmapBuffer(GLenum target) {
  static __typeof__(glUnmapBuffer) *real;
  if (!real) real = (__typeof__(real))rec_driver("glUnmapBuffer");
  int s = map_slot(target);
  pthread_mutex_lock(&rec_mu);
  rec_context();
  int writes = map_whole[s] ? map_access[s] != GL_READ_ONLY : (map_access[s] & GL_MAP_WRITE_BIT) != 0;
  if (map_p[s] && writes) {
    rec_u32(R_glUnmapBuffer), rec_u32(target), rec_u32(map_whole[s]), rec_u32(map_access[s]), rec_u64(map_at[s]);
    rec_blob(map_p[s], map_n[s]);
  }
  map_p[s] = NULL;
  pthread_mutex_unlock(&rec_mu);
  return real(target);
}

int rs_glrec_on(void) {
  const char *e = getenv("RS_GL_RECORD");
  return e && *e;
}

void *rs_glrec_find(const char *name) {
  static pthread_mutex_t once = PTHREAD_MUTEX_INITIALIZER;
  static int on = -1;
  pthread_mutex_lock(&once);
  if (on < 0) {
    const char *e = getenv("RS_GL_RECORD");
    on = rs_glrec_on() && (rec_f = fopen(e, "wb"));
    if (on) {
      setvbuf(rec_f, NULL, _IOFBF, 1 << 22);
      fprintf(stderr, "[rs-gl] recording the OpenGL calls to %s\n", e);
    }
  }
  pthread_mutex_unlock(&once);
  if (!on) return NULL;
  for (size_t i = 0; i < sizeof k_rec / sizeof *k_rec; i++)
    if (!strcmp(k_rec[i].name, name)) return k_rec[i].fn;
  // (a call that changes something and isn't recorded would be missing from the replay)
  if (strncmp(name, "glGet", 5) && strncmp(name, "glIs", 4) && strncmp(name, "glCheck", 7))
    fprintf(stderr, "[rs-gl] record: %s is not recorded\n", name);
  return NULL;
}

void rs_glrec_frame(void) {
  if (!rec_f) return;
  pthread_mutex_lock(&rec_mu);
  rec_context();
  rec_u32(R_FRAME);
  fflush(rec_f);
  pthread_mutex_unlock(&rec_mu);
}
