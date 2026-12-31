// Vulkan core: the finished picture and the window it is shown in. vk_present.c has the window: its swapchain, the last
// pass into it, the present, and the wait for the screen. vk_present_pass.c has the passes over the picture: the render
// scale, sharpening, a mod's colour grade.
//
// The two know nothing of GL but framebuffer 0's image: what is shown is an RSMImage, whoever drew it.
#pragma once
#include "vk_internal.h"

// --- The passes (vk_present_pass.c) --------------------------------------------------------------------------
// What a pass does on the way from the picture to its target; its shader is put together from this
enum {
    RSM_FIT_SAME,      // pixel for pixel
    RSM_FIT_BILINEAR,  // up, with RS_METAL_UPSCALE=0
    RSM_FIT_BICUBIC,   // up
    RSM_FIT_DOWN,      // down, in linear light
    RSM_FIT = 3,
    RSM_SHOW_SHARPEN = 4,
    RSM_SHOW_GRADE = 8,
    RSM_SHOW_TURNED = 16,  // the target's rows run the other way than the picture's
    RSM_SHOW_LIGHT = 32,   // HDR: the picture's values go on above white
    RSM_SHOW_SIGNAL = 64,  // and are encoded for the screen at the end (rsp_hdr.h)
    RSM_SHOW_WHATS = 128,
};
typedef struct {    // as the shader has it
    float rect[4];  // where in the target the picture goes: x, y, w, h, from the target's first row; black around it
    float k;        // sharpening: how far a pixel moves away from its neighbours' mean, 0 to 0.5
    float room, scale, least, kind;  // RSM_SHOW_SIGNAL: rsp_hdr.h's end, and the step between two of the target's values
} rsm_show_args;

// A W x H picture in a TW x TH target, as Learn & Play's lp_letterbox has it: the rectangle, and how it is scaled to it.
// TOP: the target's rows run from the top, as a window's do; TURNED: the picture's don't run the same way
unsigned rsm_fit(int w, int h, int tw, int th, bool top, bool turned, rsm_show_args *a);
char *rsm_show_glsl(unsigned what, bool in_list);  // the fragment shader's text, malloc'd
extern const char rsm_show_vs[];                   // the triangle over all of the target

// What a context has besides, once it has a window or a scaled picture (RSMContext::show)
struct rsm_window;
typedef struct rsm_show {
    struct rsm_window *win;               // NULL: none, its frames go nowhere
    rsm_module *vs, *fs[RSM_SHOW_WHATS];  // of the passes that go into the list
    rsm_sampler nearest, linear;
    // Pictures of the window's size: the scaled one, on its way there, and one fitted to be sharpened
    RSMImage *full, *part, *fitted;
    // The game's framebuffer 0, while the scaled picture stands for it (rsmtl_gfx_scene_end to the frame's end)
    RSMImage *game_color, *game_ds;
    int game_w, game_h;
    bool sharpened;  // this frame's picture has been
    RSMImage *cube;  // the colour grade's; NULL: none
    // The frame presented last, for a picture of it
    RSMImage *last;
    unsigned last_what;
    rsm_show_args last_args;
    int last_w, last_h;
    bool last_top;  // its rows run from the top
    rs_gfx_hdr hdr;  // where the frame being made goes on an HDR screen
    uint64_t begun;  // when the game's frame began: the end of the last wait for the screen
} rsm_show;

bool rsm_show_open(RSMContext *ctx);  // ctx->show, if it isn't there
void rsm_show_close(RSMContext *ctx);
void rsm_show_resized(RSMContext *ctx);                    // framebuffer 0 is about to be made again
void rsm_scene_over(RSMContext *ctx);                      // the end of a frame: framebuffer 0 is the game's own again
float rsm_sharpen(void);                                   // RS_METAL_SHARPEN's k
int rsm_show_switch(const char *name, const char *value);  // rs_gfx_set_switch: 1 when it was one of these
// The list draws FROM into TO, all of it
void rsm_show_pass(RSMContext *ctx, RSMImage *to, RSMImage *from, unsigned what, const rsm_show_args *a);
// An image of that size in *IM, made again when it had another
bool rsm_show_image(RSMContext *ctx, RSMImage **im, int w, int h, VkFormat fmt);
static inline VkFormat rsm_show_format(const RSMContext *ctx) {  // of a picture on its way to the window
    return ctx->hdr ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
}

void rsmtl_gfx_scene_end(rs_gfx_context *c, int w, int h);
int rsmtl_gfx_grade(rs_gfx_context *c, const float *cube, int size);
unsigned char *rsmtl_gfx_read_shown(rs_gfx_context *c, int *w, int *h);

// --- The window (vk_present.c) ---------------------------------------------------------------------------------
// The frame is done: its list goes to the GPU, and its picture to the window; its rows run from the top, or as GL has
// them, from the bottom
void rsm_present(RSMContext *ctx, RSMImage *pic, bool top);
void rsm_show_gone(RSMContext *ctx, const RSMImage *im);  // an image is about to go
void rsm_window_close(RSMContext *ctx);  // the context's part in it
// What it needs of the lists' thread for the colour grade: SIZE cubed texels from a buffer, which goes, into a 3D image
void rsm_cube_upload(RSMContext *ctx, RSMImage *cube, VkBuffer from, void *mem, int size);

int rsmtl_gfx_present_texture(rs_gfx_context *c, unsigned tex, int top_down);  // (vk_context.c)
rs_gfx_context *rsmtl_gfx_create_window(const rs_gfx_window *win, int w, int h, char *why, size_t n);
void rsmtl_gfx_window_state(rs_gfx_context *c, int vsync, int hidden);
void rsmtl_gfx_wait(rs_gfx_context *c, int behind, uint64_t limit_ns, rs_gfx_screen *out);
