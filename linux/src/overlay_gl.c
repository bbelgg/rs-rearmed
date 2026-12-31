// The overlay's OpenGL calls as a table (overlay_gl.h).
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <stdio.h>

#define RSL_OVERLAY_GL_NAMES  // (the calls by their own names here)
#include "overlay_gl.h"
#include "rsl.h"

rsl_overlay_gl_calls rsl_overlay_gl = {
#define X(name) name,
  RSL_OVERLAY_GL(X)
#undef X
};

int rsl_overlay_through(void *(*find)(const char *name)) {
  rsl_overlay_gl_calls t;
#define X(name)                                                                                      \
  if (!(t.name = (__typeof__(t.name))find(#name))) {                                                 \
    fprintf(stderr, "[rs-rearmed] the renderer has no %s: the mods' overlay isn't drawn\n", #name); \
    return 0;                                                                                        \
  }
  RSL_OVERLAY_GL(X)
#undef X
  rsl_overlay_gl = t;
  return 1;
}
