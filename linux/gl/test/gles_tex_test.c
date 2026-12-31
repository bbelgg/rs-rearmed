// S3TC textures of every kind on OpenGL ES (gl/gles.c), as the driver has them or decoded (RS_GL_ES_S3TC=0): each mip
// level of textures whose sides are and are not powers of two, drawn at its own size and read back, against the
// decoder's texels; and a part of a level replaced (glCompressedTexSubImage2D).
//
//   gles_tex_test LIBRSSYSTEMGL
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#include "../gles.h"

static void *(*find)(const char *);
#define F(n) __typeof__(n) *n##_ = (__typeof__(n##_))find(#n)
static int passed, failed;
static void check(int ok, const char *what, unsigned format, int w, int h, int level, int off) {
  if (ok) passed++;
  else failed++, printf("FAIL %s: format 0x%x, %dx%d, level %d: %d of 255 off\n", what, format, w, h, level, off);
}

int main(int argc, char **argv) {
  void *lib = argc > 1 ? dlopen(argv[1], RTLD_NOW) : NULL;
  if (!lib) return fprintf(stderr, "%s\n", dlerror()), 2;
  find = (void *(*)(const char *))dlsym(lib, "rs_system_gl_find");
  int (*choose)(const int *, void **, int *) = (int (*)(const int *, void **, int *))dlsym(lib, "CGLChoosePixelFormat");
  int (*create)(void *, void *, void **) = (int (*)(void *, void *, void **))dlsym(lib, "CGLCreateContext");
  int (*current)(void *) = (int (*)(void *))dlsym(lib, "CGLSetCurrentContext");
  void *pf, *ctx;
  int n, none = 0;
  if (choose(&none, &pf, &n) || create(pf, NULL, &ctx) || current(ctx)) return fprintf(stderr, "no context\n"), 2;
  F(glCreateShader);
  F(glShaderSource);
  F(glCompileShader);
  F(glCreateProgram);
  F(glAttachShader);
  F(glBindAttribLocation);
  F(glLinkProgram);
  F(glUseProgram);
  F(glGetUniformLocation);
  F(glUniform1f);
  F(glGenTextures);
  F(glBindTexture);
  F(glTexParameteri);
  F(glTexImage2D);
  F(glCompressedTexImage2D);
  F(glCompressedTexSubImage2D);
  F(glGenFramebuffers);
  F(glBindFramebuffer);
  F(glDeleteTextures);
  F(glFramebufferTexture2D); F(glViewport); F(glGenBuffers); F(glBindBuffer); F(glBufferData); F(glVertexAttribPointer);
  F(glEnableVertexAttribArray); F(glDrawArrays); F(glReadPixels); F(glGetError); F(glPixelStorei);
  const char *src[2] = {
      "#version 120\nattribute vec4 p;\nvarying vec2 uv;\nvoid main() { uv = p.xy * 0.5 + 0.5; gl_Position = p; }\n",
      "#version 120\n#extension GL_ARB_shader_texture_lod : enable\nvarying vec2 uv;\nuniform sampler2D t;\nuniform "
      "float l;\n"
      "void main() { gl_FragColor = texture2DLod(t, uv, l); }\n"};
  GLuint prog = glCreateProgram_(), out, fb, vb;
  for (int k = 0; k < 2; k++) {
    GLuint s = glCreateShader_(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
    glShaderSource_(s, 1, &src[k], NULL), glCompileShader_(s), glAttachShader_(prog, s);
  }
  glBindAttribLocation_(prog, 0, "p"), glLinkProgram_(prog), glUseProgram_(prog);
  GLint at = glGetUniformLocation_(prog, "l");
  static const float tri[6] = {-1, -1, 3, -1, -1, 3};
  glGenBuffers_(1, &vb), glBindBuffer_(GL_ARRAY_BUFFER, vb),
      glBufferData_(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
  glVertexAttribPointer_(0, 2, GL_FLOAT, GL_FALSE, 0, NULL), glEnableVertexAttribArray_(0);
  glGenTextures_(1, &out), glBindTexture_(GL_TEXTURE_2D, out);
  glTexImage2D_(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers_(1, &fb), glBindFramebuffer_(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, out, 0);
  const char *off = getenv("RS_GL_ES_S3TC");
  int most = off && *off == '0' ? 0 : 9;  // (a driver's own decoder may round the colours between otherwise)
  glPixelStorei_(GL_UNPACK_ALIGNMENT, 8), glPixelStorei_(GL_UNPACK_ROW_LENGTH, 100);  // (nothing to a compressed image)

  const char *kind = getenv("RS_GL_ES_TEX");
  if (kind && !strcmp(kind, "etc2")) {  // (which is lossy: only that a texture is whole, and which levels are clear)
    static const uint8_t opaque[8] = {0xFF, 0xFF, 0, 0}, clear[8] = {0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    for (int first = 0; first < 2; first++) {  // FIRST: the level with a transparent block is the first, or the second
      GLuint t;
      glGenTextures_(1, &t), glBindTexture_(GL_TEXTURE_2D, t);
      glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
      glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 2);
      for (int l = 0; l < 3; l++)
        glCompressedTexImage2D_(GL_TEXTURE_2D, l, 0x83F1, 4 >> l, 4 >> l, 0, 8, l == !first ? clear : opaque);
      for (int l = 0; l < 3; l++) {
        uint8_t got[4];
        glViewport_(0, 0, 1, 1), glUniform1f_(at, (float)l), glDrawArrays_(GL_TRIANGLES, 0, 3);
        glReadPixels_(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, got);
        int white = got[0] > 240 && got[1] > 240 && got[2] > 240 && got[3] == 255;
        check(l == !first ? !got[0] && (first ? !got[3] : 1) : white, "a level of an ETC2 texture",
              0x83F1, 4 >> l, 4 >> l, l, got[0]);
      }
      glDeleteTextures_(1, &t);
    }
    GLenum e = glGetError_();
    check(!e, "an OpenGL error", e, 0, 0, 0, 0);
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
  }

  static const unsigned formats[4] = {0x83F0, 0x83F1, 0x83F2, 0x83F3};
  static const int sizes[5][2] = {{64, 64}, {32, 8}, {12, 20}, {60, 28}, {4, 64}};
  srand(1);
  for (int f = 0; f < 4; f++)
    for (int z = 0; z < 5; z++) {
      int w = sizes[z][0], h = sizes[z][1], levels = 1;
      while (w >> levels || h >> levels) levels++;
      GLuint t;
      glGenTextures_(1, &t), glBindTexture_(GL_TEXTURE_2D, t);
      glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
      glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri_(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
      static uint8_t blocks[12][4096], want[64 * 64 * 4], got[64 * 64 * 4];
      for (int round = 0; round < 2; round++) {
        for (int l = 0; l < levels; l++) {
          int lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1, unit = f < 2 ? 8 : 16, bw = (lw + 3) / 4,
              bh = (lh + 3) / 4;
          if (!round) {
            for (int i = 0; i < bw * bh * unit; i++) blocks[l][i] = (uint8_t)rand();
            glCompressedTexImage2D_(GL_TEXTURE_2D, l, formats[f], lw, lh, 0, bw * bh * unit, blocks[l]);
          } else if (lw >= 8 && lh >= 8) {  // its lower right block again
            uint8_t *b = blocks[l] + ((bh - 1) * bw + bw - 1) * unit;
            for (int i = 0; i < unit; i++) b[i] = (uint8_t)rand();
            glCompressedTexSubImage2D_(GL_TEXTURE_2D, l, (bw - 1) * 4, (bh - 1) * 4, lw - (bw - 1) * 4,
                                       lh - (bh - 1) * 4, formats[f], unit, b);
          }
        }
        for (int l = 0; l < levels; l++) {
          int lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1, worst = 0;
          glViewport_(0, 0, lw, lh), glUniform1f_(at, (float)l), glDrawArrays_(GL_TRIANGLES, 0, 3);
          glReadPixels_(0, 0, lw, lh, GL_RGBA, GL_UNSIGNED_BYTE, got);
          rs_gles_s3tc_rgba(formats[f], blocks[l], lw, lh, want);
          for (int i = 0; i < lw * lh * 4; i++) {
            if (f == 0 && i % 4 == 3)
              continue;  // (DXT1 without alpha: opaque or not, drivers differ on its fourth colour)
            int d = abs(got[i] - want[i]);
            worst = d > worst ? d : worst;
          }
          check(worst <= most, round ? "a part replaced" : "a level", formats[f], lw, lh, l, worst);
        }
      }
      glDeleteTextures_(1, &t);
    }
  GLenum e = glGetError_();
  check(!e, "an OpenGL error", e, 0, 0, 0, 0);
  printf("%d passed, %d failed\n", passed, failed);
  return failed != 0;
}
