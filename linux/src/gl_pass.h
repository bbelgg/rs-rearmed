// What the shell's own passes over the shown frame share (gl_pass.c): OpenGL's calls found by name through SDL (the
// shell links no OpenGL headers), the game's state the passes touch saved and written back, a program from two
// shaders, one triangle over the whole frame, and a texture holding a copy of the back buffer. The passes:
// picture_grade.c (a mod's colour cube) and upscale.c (the render scale's frame to the window's size); and hdr.c, whose
// frame in half floats the others draw into in the window's place (rsl_gl_target).
#ifndef RSL_GL_PASS_H
#define RSL_GL_PASS_H

#include <stddef.h>

typedef unsigned GLenum, GLuint;
typedef int GLint, GLsizei;
typedef unsigned char GLboolean;
typedef float GLfloat;
typedef char GLchar;
typedef ptrdiff_t GLsizeiptr;
typedef struct __GLsync *GLsync;
typedef unsigned long long GLuint64;

enum {
  GL_TEXTURE_2D = 0x0DE1, GL_TEXTURE_3D = 0x806F, GL_TEXTURE0 = 0x84C0, GL_ACTIVE_TEXTURE = 0x84E0,
  GL_TEXTURE_BINDING_2D = 0x8069, GL_TEXTURE_BINDING_3D = 0x806A, GL_TEXTURE_MIN_FILTER = 0x2801,
  GL_TEXTURE_MAG_FILTER = 0x2800, GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803, GL_TEXTURE_WRAP_R = 0x8072,
  GL_NEAREST = 0x2600, GL_LINEAR = 0x2601, GL_CLAMP_TO_EDGE = 0x812F, GL_RGBA = 0x1908, GL_RGBA8 = 0x8058,
  GL_RGBA16F = 0x881A, GL_FLOAT = 0x1406, GL_UNSIGNED_BYTE = 0x1401, GL_FRAMEBUFFER = 0x8D40,
  GL_READ_FRAMEBUFFER = 0x8CA8, GL_DRAW_FRAMEBUFFER = 0x8CA9, GL_READ_FRAMEBUFFER_BINDING = 0x8CAA,
  GL_DRAW_FRAMEBUFFER_BINDING = 0x8CA6, GL_READ_BUFFER = 0x0C02, GL_DRAW_BUFFER = 0x0C01, GL_BACK = 0x0405,
  GL_CURRENT_PROGRAM = 0x8B8D, GL_VERTEX_ARRAY_BINDING = 0x85B5, GL_ARRAY_BUFFER = 0x8892,
  GL_ARRAY_BUFFER_BINDING = 0x8894, GL_STATIC_DRAW = 0x88E4, GL_PIXEL_UNPACK_BUFFER = 0x88EC,
  GL_PIXEL_UNPACK_BUFFER_BINDING = 0x88EF, GL_UNPACK_ALIGNMENT = 0x0CF5, GL_UNPACK_ROW_LENGTH = 0x0CF2,
  GL_UNPACK_IMAGE_HEIGHT = 0x806E, GL_VIEWPORT = 0x0BA2, GL_BLEND = 0x0BE2, GL_DEPTH_TEST = 0x0B71,
  GL_SCISSOR_TEST = 0x0C11, GL_CULL_FACE = 0x0B44, GL_STENCIL_TEST = 0x0B90, GL_ALPHA_TEST = 0x0BC0,
  GL_FRAMEBUFFER_SRGB = 0x8DB9, GL_COLOR_WRITEMASK = 0x0C23, GL_POLYGON_MODE = 0x0B40, GL_FRONT_AND_BACK = 0x0408,
  GL_FILL = 0x1B02, GL_TRIANGLES = 0x0004, GL_VERTEX_SHADER = 0x8B31, GL_FRAGMENT_SHADER = 0x8B30,
  GL_COMPILE_STATUS = 0x8B81, GL_LINK_STATUS = 0x8B82, GL_TRUE = 1, GL_FALSE = 0,
  GL_COLOR_BUFFER_BIT = 0x4000, GL_COLOR_ATTACHMENT0 = 0x8CE0,
  GL_SYNC_GPU_COMMANDS_COMPLETE = 0x9117, GL_SYNC_FLUSH_COMMANDS_BIT = 0x1, GL_TIMEOUT_EXPIRED = 0x911B,
};

#define RSL_GL_CALLS(X)                                                                                           \
  X(void, glGetIntegerv, (GLenum, GLint *))                                                                       \
  X(void, glGetBooleanv, (GLenum, GLboolean *))                                                                   \
  X(void, glEnable, (GLenum))                                                                                     \
  X(void, glDisable, (GLenum))                                                                                    \
  X(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean))                                              \
  X(void, glPolygonMode, (GLenum, GLenum))                                                                        \
  X(void, glViewport, (GLint, GLint, GLsizei, GLsizei))                                                           \
  X(void, glActiveTexture, (GLenum))                                                                              \
  X(void, glGenTextures, (GLsizei, GLuint *))                                                                     \
  X(void, glBindTexture, (GLenum, GLuint))                                                                        \
  X(void, glTexParameteri, (GLenum, GLenum, GLint))                                                               \
  X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))            \
  X(void, glTexImage3D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))   \
  X(void, glCopyTexSubImage2D, (GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei))                     \
  X(void, glPixelStorei, (GLenum, GLint))                                                                         \
  X(void, glBindFramebuffer, (GLenum, GLuint))                                                                    \
  X(void, glGenFramebuffers, (GLsizei, GLuint *))                                                                 \
  X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))                                        \
  X(void, glReadBuffer, (GLenum))                                                                                 \
  X(void, glDrawBuffer, (GLenum))                                                                                 \
  X(void, glGenVertexArrays, (GLsizei, GLuint *))                                                                 \
  X(void, glBindVertexArray, (GLuint))                                                                            \
  X(void, glGenBuffers, (GLsizei, GLuint *))                                                                      \
  X(void, glBindBuffer, (GLenum, GLuint))                                                                         \
  X(void, glBufferData, (GLenum, GLsizeiptr, const void *, GLenum))                                               \
  X(void, glEnableVertexAttribArray, (GLuint))                                                                    \
  X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))                       \
  X(void, glDrawArrays, (GLenum, GLint, GLsizei))                                                                 \
  X(GLuint, glCreateShader, (GLenum))                                                                             \
  X(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))                                \
  X(void, glCompileShader, (GLuint))                                                                              \
  X(void, glGetShaderiv, (GLuint, GLenum, GLint *))                                                               \
  X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *))                                             \
  X(void, glDeleteShader, (GLuint))                                                                               \
  X(GLuint, glCreateProgram, (void))                                                                              \
  X(void, glAttachShader, (GLuint, GLuint))                                                                       \
  X(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *))                                                 \
  X(void, glLinkProgram, (GLuint))                                                                                \
  X(void, glGetProgramiv, (GLuint, GLenum, GLint *))                                                              \
  X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *))                                            \
  X(void, glUseProgram, (GLuint))                                                                                 \
  X(GLint, glGetUniformLocation, (GLuint, const GLchar *))                                                        \
  X(void, glUniform1i, (GLint, GLint))                                                                            \
  X(void, glUniform1f, (GLint, GLfloat))                                                                          \
  X(void, glUniform2f, (GLint, GLfloat, GLfloat))                                                                 \
  X(void, glUniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))                                               \
  X(GLsync, glFenceSync, (GLenum, GLenum))                                                                        \
  X(GLenum, glClientWaitSync, (GLsync, GLenum, GLuint64))                                                         \
  X(void, glDeleteSync, (GLsync))                                                                                \
  X(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat))                                                     \
  X(void, glClear, (GLenum))                                                                                      \
  X(void, glFlush, (void))

#define RSL_GL_DECLARE(ret, name, args) extern ret(*p_##name) args;
RSL_GL_CALLS(RSL_GL_DECLARE)

// Texture units of the passes' own, so the game's are left as they are
#define RSL_UNIT_FRAME 14
#define RSL_UNIT_CUBE 15

void *rsl_gl_proc(const char *name);     // an OpenGL call by its name
void *rsl_gl_lib_fn(const char *name);   // a function of libRSSystemGL.so, once it is loaded (upscale.c)

// The calls, found once; 0 when this OpenGL lacks one (said once, with WHO's name)
int rsl_gl_calls(const char *who);

// The game's state the passes touch
typedef struct {
  GLint draw_fb, read_fb, read_buf, draw_buf, program, vao, array_buf, active, unit_frame, unit_cube, unpack_buf;
  GLint unpack_align, unpack_row, unpack_height, viewport[4], polygon[2];
  GLboolean blend, depth, scissor, cull, stencil, alpha, srgb, mask[4];
} rsl_gl_saved;
void rsl_gl_save(rsl_gl_saved *s);     // also binds framebuffer 0 (or rsl_gl_target's)
void rsl_gl_restore(const rsl_gl_saved *s);

// The framebuffer the passes draw into and copy from in the place of the window's, 0 (HDR's, hdr.c: half floats, whose
// values go on above 1); 0 the window's again
void rsl_gl_target(GLuint fbo);

// A program of a vertex shader that gives v_uv over the frame (0 to 1) and FRAGMENT (GLSL 1.20); 0 on failure
GLuint rsl_gl_program(const char *who, const char *fragment);
// The same for a pass that is drawn into rsl_gl_target's framebuffer too, the values above 1 kept there: with one set,
// the text CUT of FRAGMENT is KEPT
GLuint rsl_gl_program_kept(const char *who, const char *fragment, const char *cut, const char *kept);
// Draws the triangle over the frame, into framebuffer 0's back buffer at W x H, with blending, depth, the scissor
// and the like off (the program bound by the caller)
void rsl_gl_draw_over(int w, int h);
// The same into the rectangle at (X, Y) (from the bottom left) of W x H pixels of framebuffer 0's back buffer: v_uv
// goes from 0 to 1 over it
void rsl_gl_draw_into(int x, int y, int w, int h);
// Copies the back buffer's (0, 0, W, H) to the frame texture (unit RSL_UNIT_FRAME, bound there; FILTER for
// sampling it), made again at a new size
void rsl_gl_copy_frame(int w, int h, GLint filter);

#endif
