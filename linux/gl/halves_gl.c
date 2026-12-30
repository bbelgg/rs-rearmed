// Uploads in two halves on a Raspberry Pi (libRSSystemGL.so, beside render_gl.c), around a fault of Mesa's v3d. When a
// texture of one level is given whole, v3d takes new memory for it and goes through the textures the last draw had, to
// point them at it (v3d_resource.c: rebind_sampler_views). It takes for granted that there is one at every place up to
// the last, and a fragment program that samples units 0 and 2 leaves none at 1: v3d reads through a null pointer. The
// Mac game's songs do that as they start. Mesa's main branch still has it on 2026-12-29.
//
// A part of a texture never gets there. So after a draw whose units have such a gap (picture_gl.c knows them), an
// upload of a level 0 is given as its upper and its lower half. A single block of 4 by 4 can't be halved: it is given
// levels below it first, which its filter then never asks for. (A texture of one pixel is left as it is: the games make
// theirs as they start.)
//
// Only on V3D, and only after such a draw: in halves an upload has to wait for the draws that still read the texture.
// RS_GL_HALVES=1: every upload, on any chip (the tests); 0: none.
#include <stdlib.h>

#include "tile_gl.h"

void *rs_system_gl_find(const char *name);  // system_gl.c
#define MESA_FN(var, type, name)  \
  static __typeof__(type) var;     \
  if (!var) var = (__typeof__(type))rs_system_gl_find(name)

int rs_halves_on = -1;  // -1: not decided yet (needs a context); 0 off
static int g_all, g_gap;

void rs_halves_draw(void) {
  if (rs_halves_on < 0) {
    MESA_FN(get_string, const GLubyte *(*)(GLenum), "glGetString");
    if (!get_string(GL_RENDERER)) return;  // no context yet
    const char *e = getenv("RS_GL_HALVES");
    g_all = e && atoi(e) > 0;
    rs_halves_on = e && *e ? g_all : rs_picture_gl_videocore();
    if (!rs_halves_on) return;
  }
  g_gap = rs_picture_gl_gap();
}

// Whether an upload of LEVEL to TARGET is to be in halves: from the game's memory, not from a buffer
static int wanted(GLenum target, GLint level, GLsizei w, GLsizei h, const void *data) {
  if (rs_halves_on <= 0 || !(g_gap || g_all) || target != GL_TEXTURE_2D || level || !data || w < 1 || h < 1) return 0;
  MESA_FN(get_integer, void (*)(GLenum, GLint *), "glGetIntegerv");
  GLint buffer = 0;
  get_integer(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
  return !buffer;
}

// The pixels of a w by h sub-image at X, Y in two parts: by rows, or a single row by its pixels
static void halves(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *data) {
  MESA_FN(sub, void (*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *), "glTexSubImage2D");
  MESA_FN(get_integer, void (*)(GLenum, GLint *), "glGetIntegerv");
  MESA_FN(store, void (*)(GLenum, GLint), "glPixelStorei");
  const GLenum name = h > 1 ? GL_UNPACK_SKIP_ROWS : GL_UNPACK_SKIP_PIXELS;
  const GLsizei a = (h > 1 ? h : w) / 2;
  GLint skip = 0, row = 0;
  get_integer(name, &skip);
  get_integer(GL_UNPACK_ROW_LENGTH, &row);
  sub(GL_TEXTURE_2D, 0, x, y, h > 1 ? w : a, h > 1 ? a : 1, format, type, data);
  store(name, skip + a);
  if (h > 1) {
    sub(GL_TEXTURE_2D, 0, x, y + a, w, h - a, format, type, data);
  } else {
    if (!row) store(GL_UNPACK_ROW_LENGTH, w);
    sub(GL_TEXTURE_2D, 0, x + a, y, w - a, 1, format, type, data);
    if (!row) store(GL_UNPACK_ROW_LENGTH, 0);
  }
  store(name, skip);
}

int rs_halves_image(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format,
                    GLenum type, const void *data) {
  if ((w < 2 && h < 2) || !wanted(target, level, w, h, data)) return 0;
  MESA_FN(real, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), "glTexImage2D");
  real(target, level, internal, w, h, border, format, type, NULL);
  halves(0, 0, w, h, format, type, data);
  return 1;
}

int rs_halves_sub_image(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type,
                        const void *data) {
  if (x || y || (w < 2 && h < 2) || !wanted(target, level, w, h, data)) return 0;
  halves(x, y, w, h, format, type, data);
  return 1;
}

int rs_halves_compressed(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h, GLint border, GLsizei size,
                         const void *data) {
  if (!wanted(target, level, w, h, data)) return 0;
  MESA_FN(real, void (*)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *), "glCompressedTexImage2D");
  MESA_FN(sub, void (*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLsizei, const void *),
          "glCompressedTexSubImage2D");
  const GLsizei across = (w + 3) / 4, down = (h + 3) / 4;  // in blocks of 4 by 4, of SIZE / (across * down) bytes
  if (size <= 0 || size % (across * down)) return 0;
  const GLsizei block = size / (across * down);
  if (block != 8 && block != 16) return 0;
  if (across * down == 1) {
    // Mesa takes room for the levels below a new picture's when its filter asks for them. New is one of another size
    // than the texture had, so it is 16 by 16 in between.
    MESA_FN(get, void (*)(GLenum, GLenum, GLint *), "glGetTexParameteriv");
    MESA_FN(set, void (*)(GLenum, GLenum, GLint), "glTexParameteri");
    GLint filter = GL_NEAREST_MIPMAP_LINEAR;
    get(target, GL_TEXTURE_MIN_FILTER, &filter);
    set(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    real(target, level, internal, 16, 16, border, 16 * block, NULL);
    real(target, level, internal, w, h, border, size, NULL);
    set(target, GL_TEXTURE_MIN_FILTER, filter);
    real(target, level, internal, w, h, border, size, data);
    return 1;
  }
  real(target, level, internal, w, h, border, size, NULL);
  const int rows = down > 1;
  const GLsizei a = (rows ? down : across) / 2, bytes = a * (rows ? across : 1) * block;
  sub(target, 0, 0, 0, rows ? w : 4 * a, rows ? 4 * a : h, internal, bytes, data);
  sub(target, 0, rows ? 0 : 4 * a, rows ? 4 * a : 0, rows ? w : w - 4 * a, rows ? h - 4 * a : h, internal, size - bytes,
      (const char *)data + bytes);
  return 1;
}
