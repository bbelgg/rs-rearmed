// The Metal core's side of rs_gfx.h (docs/mac/METAL.md). With
// RS_GL_BACKEND=metal every rs_gfx_* call goes to the rsmtl_gfx_* of the same
// signature. rs_gfx.c has weak defaults (NULL / no-op); src/metal/ defines the
// real ones. Internal to libRSOpenGL (hidden).
#pragma once
#include "rs_gfx.h"
#include "../../include/rs_render.h"

#ifdef __cplusplus
extern "C" {
#endif

rs_gfx_context *rsmtl_gfx_create_offscreen(int w, int h);
rs_gfx_context *rsmtl_gfx_create_layer(void *layer, int w, int h);
void rsmtl_gfx_destroy(rs_gfx_context *ctx);
void rsmtl_gfx_make_current(rs_gfx_context *ctx);
rs_gfx_context *rsmtl_gfx_current(void);
void rsmtl_gfx_resize(rs_gfx_context *ctx, int w, int h);
void rsmtl_gfx_set_output_size(rs_gfx_context *ctx, int w, int h);
int rsmtl_gfx_set_switch(const char *name, const char *value);
void rsmtl_gfx_present(rs_gfx_context *ctx);
void rsmtl_gfx_lock(rs_gfx_context *ctx);
void rsmtl_gfx_unlock(rs_gfx_context *ctx);
CGLContextObj rsmtl_gfx_cgl(rs_gfx_context *ctx);
int rsmtl_gfx_prepare(rs_gfx_context *ctx, double max_seconds);
int rsmtl_gfx_prepare_progress(rs_gfx_context *ctx, int *done, int *total);
int rsmtl_gfx_flush_cache(double max_seconds);
rs_tex_rule *rsmtl_render_match(int w, int h, uint64_t hash);
int rsmtl_render_replace(rs_tex_rule *rule, int w, int h, const void *rgba);
int rsmtl_render_hide(rs_tex_rule *rule, int on);
int rsmtl_gfx_buffer_memory(unsigned buffer, const void *mem, size_t size);  // (the Vulkan core's alone)

// rsgl.c: the generated weak rsmtl_<name> stubs report through this.
void rsmtl_unimplemented(int idx, const char *name);

// A renderer that isn't OpenGL, as rs_gfx.c calls it: the Metal core's functions above, or the Vulkan core's, which
// libRSVulkan.so hands over (vk/rsvk.h). Both have the names above, each inside its own library. The render_* may be
// NULL: that renderer has no render API.
typedef struct {
    rs_gfx_context *(*create_offscreen)(int w, int h);
    rs_gfx_context *(*create_layer)(void *layer, int w, int h);
    void (*destroy)(rs_gfx_context *ctx);
    void (*make_current)(rs_gfx_context *ctx);
    rs_gfx_context *(*current)(void);
    void (*resize)(rs_gfx_context *ctx, int w, int h);
    void (*set_output_size)(rs_gfx_context *ctx, int w, int h);
    int (*set_switch)(const char *name, const char *value);
    void (*present)(rs_gfx_context *ctx);
    void (*lock)(rs_gfx_context *ctx);
    void (*unlock)(rs_gfx_context *ctx);
    CGLContextObj (*cgl)(rs_gfx_context *ctx);
    int (*prepare)(rs_gfx_context *ctx, double max_seconds);
    int (*prepare_progress)(rs_gfx_context *ctx, int *done, int *total);
    int (*flush_cache)(double max_seconds);
    rs_tex_rule *(*render_match)(int w, int h, uint64_t hash);
    int (*render_replace)(rs_tex_rule *rule, int w, int h, const void *rgba);
    int (*render_hide)(rs_tex_rule *rule, int on);
    int (*buffer_memory)(unsigned buffer, const void *mem, size_t size);  // NULL: it always copies
#ifdef __linux__
    // A window of its own (rs_gfx.h). create_window: WHY says what is missing, as the end of a sentence
    rs_gfx_context *(*create_window)(const rs_gfx_window *win, int w, int h, char *why, size_t n);
    void (*window_state)(rs_gfx_context *ctx, int vsync, int hidden);
    void (*scene_end)(rs_gfx_context *ctx, int w, int h);
    int (*grade)(rs_gfx_context *ctx, const float *cube, int size);
    unsigned char *(*read_shown)(rs_gfx_context *ctx, int *w, int *h);
    void (*wait)(rs_gfx_context *ctx, int behind, uint64_t limit_ns, rs_gfx_screen *out);
    int (*present_texture)(rs_gfx_context *ctx, unsigned tex, int top_down);
    void (*back_texture)(rs_gfx_context *ctx, unsigned tex, int w, int h);
#endif
} rs_core_gfx;
#ifdef __linux__
const rs_core_gfx *rs_vk_gfx(void);  // rsgl.c: the Vulkan core's, while it is the backend
#endif

#ifdef __cplusplus
}
#endif
