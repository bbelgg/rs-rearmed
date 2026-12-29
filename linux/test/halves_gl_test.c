// The uploads linux/gl/halves_gl.c gives in halves, on any driver, with no game and no window: after a draw whose
// fragment program samples units 0 and 2 and not 1, textures of every shape are given whole and read back. On a
// Raspberry Pi's V3D it ends in the driver with RS_GL_HALVES=0. `make -C linux check-gl` runs it with 1 (every upload,
// so on a PC too) and as it is by default.
#define GL_GLEXT_PROTOTYPES
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/gl.h>
#include <GL/glext.h>

#include "rs_gfx.h"

static int passed, failed;
static void check(int ok, const char *what, int w, int h) {
  passed += ok, failed += !ok;
  if (!ok) printf("FAIL %s, %d by %d\n", what, w, h);
}

static void draw(void) { glDrawArrays(GL_TRIANGLES, 0, 3); }

static GLuint one_level(void) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  return t;
}

static unsigned char *pixels(int n, int seed) {
  unsigned char *p = malloc((size_t)n * 4);
  for (int i = 0; i < n * 4; i++) p[i] = (unsigned char)(i * 7 + i / 251 + seed);
  return p;
}

static int holds(const unsigned char *want, int n) {
  unsigned char *got = calloc((size_t)n, 4);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, got);
  const int same = !memcmp(got, want, (size_t)n * 4);
  free(got);
  return same;
}

static void plain(int w, int h) {
  one_level();
  unsigned char *a = pixels(w * h, 1), *b = pixels(w * h, 90), *wide = pixels((w + 3) * (h + 2), 5);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, a);
  check(holds(a, w * h), "a picture", w, h);
  draw();
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, b);
  check(holds(b, w * h), "another in its place", w, h);
  draw();
  if (w * h > 1) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, a);
  check(w * h == 1 || holds(a, w * h), "all of it as a sub-image", w, h);
  // part of a larger picture, by the unpack state, which stays as it was
  glPixelStorei(GL_UNPACK_ROW_LENGTH, w + 3);
  glPixelStorei(GL_UNPACK_SKIP_ROWS, 2);
  glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
  for (int y = 0; y < h; y++) memcpy(b + y * w * 4, wide + ((y + 2) * (w + 3) + 1) * 4, (size_t)w * 4);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, wide);
  GLint row, rows, skip;
  glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row), glGetIntegerv(GL_UNPACK_SKIP_ROWS, &rows);
  glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skip);
  check(row == w + 3 && rows == 2 && skip == 1, "the unpack state", w, h);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0), glPixelStorei(GL_UNPACK_SKIP_ROWS, 0), glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
  check(holds(b, w * h), "a part of a larger picture", w, h);
  free(a), free(b), free(wide);
}

// DXT1 blocks of one colour each, of eight that every decoder gives alike
static void blocks(int w, int h) {
  const int across = (w + 3) / 4, down = (h + 3) / 4, n = across * down;
  unsigned char *data = calloc((size_t)n, 8), *want = malloc((size_t)(w * h) * 4);
  one_level();
  for (int turn = 0; turn < 2; turn++) {
    for (int i = 0; i < n; i++) {
      const int k = (i * 3 + i / 8 + turn * 5 + 1) % 8;
      const unsigned c = (k & 1 ? 0xf800u : 0) | (k & 2 ? 0x07e0u : 0) | (k & 4 ? 0x001fu : 0);
      data[i * 8] = data[i * 8 + 2] = (unsigned char)c, data[i * 8 + 1] = data[i * 8 + 3] = (unsigned char)(c >> 8);
      for (int y = i / across * 4; y < h && y < i / across * 4 + 4; y++)
        for (int x = i % across * 4; x < w && x < i % across * 4 + 4; x++)
          for (int j = 0; j < 4; j++) want[(y * w + x) * 4 + j] = j == 3 || k >> j & 1 ? 255 : 0;
    }
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, w, h, 0, n * 8, data);
    check(holds(want, w * h), turn ? "blocks in their place" : "blocks", w, h);
    draw();
  }
  GLint filter = 0;
  glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &filter);
  check(filter == GL_NEAREST, "the filter", w, h);
  free(data), free(want);
}

int main(void) {
  const char *e = getenv("RS_GL_HALVES");
  rs_gfx_context *c = rs_gfx_create_offscreen(64, 48);
  if (!c) return printf("no context\n"), 1;
  rs_gfx_make_current(c);
  static const char text[] = "!!ARBfp1.0\nTEMP a, b;\nTEX a, {0.5}, texture[0], 2D;\nTEX b, {0.5}, texture[2], 2D;\n"
                             "ADD result.color, a, b;\nEND\n";
  static const char vertex[] = "!!ARBvp1.0\nMOV result.position, vertex.attrib[0];\nEND\n";
  static const float corners[] = {-1, -1, 3, -1, -1, 3};
  GLuint p[2], buffer;
  glGenBuffers(1, &buffer), glBindBuffer(GL_ARRAY_BUFFER, buffer);
  glBufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STATIC_DRAW);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL), glEnableVertexAttribArray(0);
  glGenProgramsARB(2, p);
  for (int i = 0; i < 2; i++) {
    const GLenum target = i ? GL_FRAGMENT_PROGRAM_ARB : GL_VERTEX_PROGRAM_ARB;
    glBindProgramARB(target, p[i]);
    glProgramStringARB(target, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(i ? text : vertex), i ? text : vertex);
    glEnable(target);
  }
  const unsigned char some[16] = {1, 2, 3, 4};
  for (int u = 2; u >= 0; u -= 2) {
    glActiveTexture(GL_TEXTURE0 + (GLenum)u);
    one_level();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, some);
  }
  draw();
  static const int plains[][2] = {{64, 64}, {7, 5}, {1, 9}, {9, 1}, {2, 1}, {256, 128}};
  static const int dxt[][2] = {{64, 64}, {4, 4}, {8, 4}, {4, 8}, {2, 2}, {4, 12}, {20, 4}, {256, 128}, {10, 6}};
  for (size_t i = 0; i < sizeof plains / sizeof *plains; i++) plain(plains[i][0], plains[i][1]);
  for (size_t i = 0; i < sizeof dxt / sizeof *dxt; i++) blocks(dxt[i][0], dxt[i][1]);
  check(!glGetError(), "no OpenGL error", 0, 0);
  printf("RS_GL_HALVES=%s: %d passed, %d failed\n", e ? e : "", passed, failed);
  return failed != 0;
}
