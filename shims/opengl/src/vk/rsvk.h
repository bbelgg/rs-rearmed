// What libRSVulkan.so gives libRSOpenGL (docs/linux/DESIGN.md, "The Vulkan renderer"): one function, rsvk_open, and the
// table it returns. The library is opened when Vulkan is chosen and at no other time (rsgl.c), so whoever plays on
// OpenGL has none of it in memory, and a library that is missing or won't load is one more reason for OpenGL.
#pragma once
#include "rsmtl_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RSVK_VERSION 4  // of this table: both libraries are built together, and a mixed pair is refused

typedef struct {
    void *const *gl;  // the renderer's function for every entry of gl_api.inc, by RS_GL_IDX_<name>
    const rs_core_gfx *gfx;
    void (*close)(void);  // the device and the instance go: only with no context made
} rsvk_api;

// Opens the system's Vulkan and the graphics card, and checks the card for what the renderer needs. NULL when it can't
// be used, with the reason in WHY as the end of a sentence ("there is no libvulkan.so.1"). N_GL: the caller's
// RS_GL_COUNT.
const rsvk_api *rsvk_open(int version, int n_gl, char *why, size_t why_size);

#ifdef __cplusplus
}
#endif
