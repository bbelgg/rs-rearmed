// The overlay's OpenGL calls in the Mac game's program (shims/platform/src/rsp_overlay.c, which includes this as its
// RSP_OVERLAY_GL), through a table. It holds the system's own functions, as the overlay draws into the window's OpenGL
// context; with the Vulkan renderer there is none, and it holds the renderer's (rsl_overlay_through).
#ifndef RSL_OVERLAY_GL_H
#define RSL_OVERLAY_GL_H

#define RSL_OVERLAY_GL(X)                                                                                           \
  X(glActiveTexture) X(glAttachShader) X(glBindAttribLocation) X(glBindBuffer) X(glBindFramebuffer)                 \
  X(glBindTexture) X(glBindVertexArray) X(glBlendEquation) X(glBlendFunc) X(glBlendFuncSeparate)                    \
  X(glBufferData) X(glColorMask) X(glCompileShader) X(glCreateProgram) X(glCreateShader) X(glDeleteProgram)         \
  X(glDeleteShader) X(glDeleteTextures) X(glDisable) X(glDrawArrays) X(glEnable) X(glEnableVertexAttribArray)       \
  X(glGenBuffers) X(glGenTextures) X(glGenVertexArrays) X(glGetBooleanv) X(glGetIntegerv)                           \
  X(glGetProgramInfoLog) X(glGetProgramiv) X(glGetShaderInfoLog) X(glGetShaderiv) X(glGetString)                    \
  X(glGetUniformLocation) X(glLinkProgram) X(glPixelStorei) X(glPolygonMode) X(glReadPixels) X(glShaderSource)      \
  X(glTexImage2D) X(glTexParameteri) X(glTexSubImage2D) X(glUniform1i) X(glUniform2f) X(glUniform4fv)               \
  X(glUseProgram) X(glVertexAttribPointer) X(glViewport)

typedef struct {
#define X(name) __typeof__(name) *name;
  RSL_OVERLAY_GL(X)
#undef X
} rsl_overlay_gl_calls;
extern rsl_overlay_gl_calls rsl_overlay_gl;

#ifndef RSL_OVERLAY_GL_NAMES
#define glActiveTexture rsl_overlay_gl.glActiveTexture
#define glAttachShader rsl_overlay_gl.glAttachShader
#define glBindAttribLocation rsl_overlay_gl.glBindAttribLocation
#define glBindBuffer rsl_overlay_gl.glBindBuffer
#define glBindFramebuffer rsl_overlay_gl.glBindFramebuffer
#define glBindTexture rsl_overlay_gl.glBindTexture
#define glBindVertexArray rsl_overlay_gl.glBindVertexArray
#define glBlendEquation rsl_overlay_gl.glBlendEquation
#define glBlendFunc rsl_overlay_gl.glBlendFunc
#define glBlendFuncSeparate rsl_overlay_gl.glBlendFuncSeparate
#define glBufferData rsl_overlay_gl.glBufferData
#define glColorMask rsl_overlay_gl.glColorMask
#define glCompileShader rsl_overlay_gl.glCompileShader
#define glCreateProgram rsl_overlay_gl.glCreateProgram
#define glCreateShader rsl_overlay_gl.glCreateShader
#define glDeleteProgram rsl_overlay_gl.glDeleteProgram
#define glDeleteShader rsl_overlay_gl.glDeleteShader
#define glDeleteTextures rsl_overlay_gl.glDeleteTextures
#define glDisable rsl_overlay_gl.glDisable
#define glDrawArrays rsl_overlay_gl.glDrawArrays
#define glEnable rsl_overlay_gl.glEnable
#define glEnableVertexAttribArray rsl_overlay_gl.glEnableVertexAttribArray
#define glGenBuffers rsl_overlay_gl.glGenBuffers
#define glGenTextures rsl_overlay_gl.glGenTextures
#define glGenVertexArrays rsl_overlay_gl.glGenVertexArrays
#define glGetBooleanv rsl_overlay_gl.glGetBooleanv
#define glGetIntegerv rsl_overlay_gl.glGetIntegerv
#define glGetProgramInfoLog rsl_overlay_gl.glGetProgramInfoLog
#define glGetProgramiv rsl_overlay_gl.glGetProgramiv
#define glGetShaderInfoLog rsl_overlay_gl.glGetShaderInfoLog
#define glGetShaderiv rsl_overlay_gl.glGetShaderiv
#define glGetString rsl_overlay_gl.glGetString
#define glGetUniformLocation rsl_overlay_gl.glGetUniformLocation
#define glLinkProgram rsl_overlay_gl.glLinkProgram
#define glPixelStorei rsl_overlay_gl.glPixelStorei
#define glPolygonMode rsl_overlay_gl.glPolygonMode
#define glReadPixels rsl_overlay_gl.glReadPixels
#define glShaderSource rsl_overlay_gl.glShaderSource
#define glTexImage2D rsl_overlay_gl.glTexImage2D
#define glTexParameteri rsl_overlay_gl.glTexParameteri
#define glTexSubImage2D rsl_overlay_gl.glTexSubImage2D
#define glUniform1i rsl_overlay_gl.glUniform1i
#define glUniform2f rsl_overlay_gl.glUniform2f
#define glUniform4fv rsl_overlay_gl.glUniform4fv
#define glUseProgram rsl_overlay_gl.glUseProgram
#define glVertexAttribPointer rsl_overlay_gl.glVertexAttribPointer
#define glViewport rsl_overlay_gl.glViewport
#endif

#endif
