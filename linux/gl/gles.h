// The OpenGL ES 3 layer of libRSSystemGL (gles.c): what the renderer's OpenGL calls and OpenGL ES has not, or says
// otherwise, over an OpenGL ES 3 context. Experimental, for the Android port: Android's library always has it and uses
// it; Linux's has it only when built with GLES=1 (linux/Makefile), for the tests, and uses it with RS_GL_ES=1.
#ifndef RS_GLES_H
#define RS_GLES_H

#include <stddef.h>
#include <stdint.h>

#if defined(__ANDROID__) || defined(RS_GLES)
int rs_gles_on(void);
void *rs_gles_find(const char *name);       // the layer's function of that name; NULL: the driver's own does
#else
static inline int rs_gles_on(void) { return 0; }
static inline void *rs_gles_find(const char *name) { return (void)name, NULL; }
#endif
int rs_gles_lib(const char *name, void **p);  // the driver's OpenGL ES function

// What a program's shaders are made for besides their source
typedef struct {
  unsigned alpha_func;  // the alpha test's (GL_NEVER..), 0 none
  int bias;             // the fragment shader's texture calls take a LOD bias: a uniform rs_b_<sampler> each
  const char *bgra;     // the attributes given in BGRA order, each with a space after it; NULL none
} rs_gles_variant;
// A vertex shader's array of vec4 that takes it over MOST uniform vectors: its name and length (0: none). It goes into
// a uniform block, rs_block (an Adreno has 256 vectors; Direct3D's skinned shaders name all 256 constants and one of
// ours)
int rs_gles_block(const char *glsl120, int most, char name[64]);
void rs_gles_block_over(int most);  // the limit rs_gles_convert goes by (0: none)
char *rs_gles_convert(const char *glsl120, int fragment, const rs_gles_variant *v);  // malloc'd
const char *rs_gles_es_name(const char *name);  // a uniform's or attribute's name as the converted source has it

size_t rs_gles_pixel_bytes(unsigned format, unsigned type);  // of a pixel of data in OpenGL's format and type

// S3TC blocks decoded: W x H texels of RGBA8 (gles_tex.c), and encoded again as ETC2/EAC
void rs_gles_s3tc_rgba(unsigned internal, const uint8_t *blocks, int w, int h, uint8_t *rgba);
// ETC: the ETC2 format, 0 for the one the blocks need; the levels and faces of a texture have to have the same one
void rs_gles_s3tc_etc2(unsigned internal, const uint8_t *blocks, int w, int h, uint8_t *out, unsigned *etc_internal);
#endif
