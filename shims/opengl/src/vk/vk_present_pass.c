// Vulkan core: the passes over a finished picture: the render scale, sharpening, a mod's colour grade. The filters are
// the OpenGL shell's own (linux/src/upscale.c, picture_grade.c), so that a picture is the same with either renderer.
//
// One text makes them all: what a pass does (RSM_FIT_*, RSM_SHOW_*) is put before it as names, so each shader has only
// its own work in it. The last pass, into the window, does all that is left at once; between two of its steps it rounds
// to 8 bits, as the textures between OpenGL's passes do. A pass in the middle of a frame (the scaled picture under the
// mods' overlay, a picture of a run) goes into the frame's list like a draw of the game's.
#include "vk_present.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rsp_hdr.h"

// --- The shaders -----------------------------------------------------------------------------------------
const char rsm_show_vs[] =
    "#version 450\nvoid main() {\n"
    "  gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);\n}\n";

static const char kShow[] =
    "layout(location = 0) out vec4 color;\n"
    "vec3 pixel(ivec2 p) { return texelFetch(frame, clamp(p, ivec2(0), textureSize(frame, 0) - 1), 0).rgb; }\n"
    "vec3 between(vec2 uv) { return textureLod(frame, uv, 0.0).rgb; }\n"
    "vec3 eight(vec3 c) { return floor(clamp(c, 0.0, 1.0) * 255.0 + 0.5) / 255.0; }\n"
    // D: a pixel's middle from the picture's corner, in the target's pixels
    "vec3 fitted(vec2 d) {\n"
    "#if FIT == 0\n"
    "  return pixel(ivec2(d));\n"
    "#elif FIT == 1\n"
    "  return between(d / rect.zw);\n"
    "#elif FIT == 2\n"  // Catmull-Rom in nine bilinear taps (the middle two of each row and column in one tap)
    "  vec2 size = vec2(textureSize(frame, 0)), p = d / rect.zw * size;\n"
    "  vec2 t1 = floor(p - 0.5) + 0.5, f = p - t1;\n"
    "  vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);\n"
    "  vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f), w12 = w1 + w2;\n"
    "  vec2 t0 = (t1 - 1.0) / size, t3 = (t1 + 2.0) / size, t12 = (t1 + w2 / w12) / size;\n"
    "  vec3 c = between(vec2(t0.x, t0.y)) * w0.x * w0.y + between(vec2(t12.x, t0.y)) * w12.x * w0.y\n"
    "         + between(vec2(t3.x, t0.y)) * w3.x * w0.y + between(vec2(t0.x, t12.y)) * w0.x * w12.y\n"
    "         + between(vec2(t12.x, t12.y)) * w12.x * w12.y + between(vec2(t3.x, t12.y)) * w3.x * w12.y\n"
    "         + between(vec2(t0.x, t3.y)) * w0.x * w3.y + between(vec2(t12.x, t3.y)) * w12.x * w3.y\n"
    "         + between(vec2(t3.x, t3.y)) * w3.x * w3.y;\n"
    "#ifdef LIGHT\n"
    "  return max(c, 0.0);\n"
    "#else\n"
    "  return clamp(c, 0.0, 1.0);\n"
    "#endif\n"
    "#else\n"  // the mean of what a pixel covers, in linear light, from four bilinear samples
    "  vec2 px = 1.0 / rect.zw, uv = d * px, q = px * 0.25;\n"
    "  vec3 c = pow(between(uv - q), vec3(2.2)) + pow(between(uv + q), vec3(2.2))\n"
    "         + pow(between(uv + vec2(q.x, -q.y)), vec3(2.2)) + pow(between(uv + vec2(-q.x, q.y)), vec3(2.2));\n"
    "  return pow(c * 0.25, vec3(1.0 / 2.2));\n"
    "#endif\n"
    "}\n"
    "void main() {\n"
    "  vec2 d = gl_FragCoord.xy - rect.xy;\n"
    "#ifdef TURNED\n"
    "  d.y = rect.w - d.y;\n"
    "#endif\n"
    "  vec3 c = vec3(0.0);\n"
    "  if (all(greaterThan(d, vec2(0.0))) && all(lessThan(d, rect.zw))) {\n"
    "    c = fitted(d);\n"
    "#ifdef SHARPEN\n"  // each pixel away from its four neighbours' mean, within their range
    "    ivec2 p = ivec2(d);\n"
    "    vec3 n = pixel(p + ivec2(0, 1)), s = pixel(p - ivec2(0, 1));\n"
    "    vec3 e = pixel(p + ivec2(1, 0)), w = pixel(p - ivec2(1, 0));\n"
    "    vec3 lo = min(c, min(min(n, s), min(e, w))), hi = max(c, max(max(n, s), max(e, w)));\n"
    "    c = clamp(c + k * (4.0 * c - n - s - e - w), lo, hi);\n"
    "#endif\n"
    "  }\n"
    "#ifdef GRADE\n"  // through the cube, its corners at the colours' ends
    "  float side = float(textureSize(cube, 0).x);\n"
    "#ifdef LIGHT\n"  // (a colour above white is looked up at white, and as far above it as it was)
    "  float most = max(max(c.r, c.g), max(c.b, 1.0));\n"
    "  c = textureLod(cube, c / most * ((side - 1.0) / side) + 0.5 / side, 0.0).rgb * most;\n"
    "#else\n"
    "  c = textureLod(cube, eight(c) * ((side - 1.0) / side) + 0.5 / side, 0.0).rgb;\n"
    "#endif\n"
    "#endif\n"
    "#ifdef SIGNAL\n"  // rsp_hdr.h's end: encoded for the screen
    "  c = clamp(rsp_hdr_signal(c, room, scale, kind) + rsp_hdr_noise(gl_FragCoord.x, gl_FragCoord.y) * least, 0.0, 1.0);\n"
    "#endif\n"
    "  color = vec4(c, 1.0);\n"
    "}\n";

char *rsm_show_glsl(unsigned what, bool in_list) {
    // (in the list: the sets every draw has, the arguments as a fragment shader's uniform block)
    const char *signal = what & RSM_SHOW_SIGNAL ? " float room, scale, least, kind;" : "";
    size_t size = sizeof kShow + sizeof RSP_HDR_GLSL RSP_HDR_SIGNAL_GLSL + 1024;
    char *all = malloc(size);
    if (!all)
        return NULL;
    int n = snprintf(all, size, "#version 450\n#define FIT %u\n%s%s%s%s%s", what & RSM_FIT,
                     what & RSM_SHOW_SHARPEN ? "#define SHARPEN\n" : "", what & RSM_SHOW_GRADE ? "#define GRADE\n" : "",
                     what & RSM_SHOW_TURNED ? "#define TURNED\n" : "", what & RSM_SHOW_LIGHT ? "#define LIGHT\n" : "",
                     what & RSM_SHOW_SIGNAL ? "#define SIGNAL\n" RSP_HDR_GLSL RSP_HDR_SIGNAL_GLSL : "");
    n += snprintf(all + n, size - (size_t)n, "layout(set = %d, binding = 0) uniform sampler2D frame;\n", in_list);
    if (what & RSM_SHOW_GRADE)
        n += snprintf(all + n, size - (size_t)n, "layout(set = %d, binding = 1) uniform sampler3D cube;\n", in_list);
    snprintf(all + n, size - (size_t)n, "layout(%s) uniform rs_show { vec4 rect; float k;%s };\n%s",
             in_list ? "set = 0, binding = 1" : "push_constant", signal, kShow);
    return all;
}

unsigned rsm_fit(int w, int h, int tw, int th, bool top, bool turned, rsm_show_args *a) {
    static _Atomic int bilinear = -1;  // (asked by the game's thread and the lists')
    if (bilinear < 0) {
        const char *e = getenv("RS_METAL_UPSCALE");
        bilinear = e && *e == '0';
    }
    int fw = tw, fh = th;
    if ((long long)tw * h <= (long long)th * w)  // the target is narrower: bars above and below
        fh = (int)(((long long)tw * h * 2 + w) / (2LL * w));
    else  // wider: bars left and right
        fw = (int)(((long long)th * w * 2 + h) / (2LL * h));
    fw = fw < 1 ? 1 : fw;
    fh = fh < 1 ? 1 : fh;
    int x = (tw - fw) / 2, y = (th - fh) / 2;  // (from the bottom, as OpenGL's shell has it)
    a->rect[0] = (float)x;
    a->rect[1] = (float)(top ? th - y - fh : y);
    a->rect[2] = (float)fw;
    a->rect[3] = (float)fh;
    return (turned ? RSM_SHOW_TURNED : 0) | (fw == w && fh == h ? RSM_FIT_SAME
                                             : fw < w || fh < h ? RSM_FIT_DOWN
                                             : bilinear         ? RSM_FIT_BILINEAR
                                                                : RSM_FIT_BICUBIC);
}

// --- RS_METAL_SHARPEN=N, 0-100: the picture sharpened by N%, after any scaling ----------------------------
static _Atomic int rsm_sharpen_v = -1;  // its percent: as the process started, or as rsm_show_switch last set it

static int rsm_sharpen_value(const char *e) {
    int n = e && *e ? atoi(e) : 0;
    return n < 0 ? 0 : n > 100 ? 100 : n;
}

float rsm_sharpen(void) {
    int n = atomic_load(&rsm_sharpen_v);
    if (n < 0) {
        int was = -1, v = rsm_sharpen_value(getenv("RS_METAL_SHARPEN"));
        if (atomic_compare_exchange_strong(&rsm_sharpen_v, &was, v) && v)
            rsm_log("sharpening %d%% (RS_METAL_SHARPEN)", v);
        n = atomic_load(&rsm_sharpen_v);
    }
    return (float)n / 200.0f;
}

int rsm_show_switch(const char *name, const char *value) {
    if (strcmp(name, "RS_METAL_SHARPEN"))
        return 0;
    int n = rsm_sharpen_value(value);
    if (atomic_exchange(&rsm_sharpen_v, n) != n)
        rsm_log("sharpening %d%% (RS_METAL_SHARPEN)", n);
    return 1;
}

// --- What a context has for them ------------------------------------------------------------------------------
bool rsm_show_open(RSMContext *ctx) {
    if (ctx->show)
        return true;
    rsm_show *s = calloc(1, sizeof *s);
    if (!s)
        return false;
    RSMTexture t = {.p = {GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_NONE,
                          GL_LEQUAL, 1, -1000, 1000, 0, 0, 0}};
    rsm_texture_sampler(ctx, &t);
    s->nearest = t.sampler;
    t.p.min_filter = t.p.mag_filter = GL_LINEAR;
    rsm_texture_sampler(ctx, &t);
    s->linear = t.sampler;
    ctx->show = s;
    return true;
}

// The game's own framebuffer 0 again
void rsm_scene_over(RSMContext *ctx) {
    rsm_show *s = ctx->show;
    if (!s || !s->game_color)
        return;
    rsm_end_pass(ctx);
    ctx->def_color = s->game_color;
    ctx->def_ds = s->game_ds;
    ctx->w = s->game_w;
    ctx->h = s->game_h;
    s->game_color = s->game_ds = NULL;
    ctx->fb_dirty = true;
}

void rsm_show_resized(RSMContext *ctx) {
    rsm_scene_over(ctx);
    if (ctx->show)
        ctx->show->last = NULL;
}

void rsm_show_close(RSMContext *ctx) {
    rsm_show *s = ctx->show;
    if (!s)
        return;
    rsm_scene_over(ctx);
    rsm_window_close(ctx);
    rsm_image_release(ctx, s->full);
    rsm_image_release(ctx, s->part);
    rsm_image_release(ctx, s->fitted);
    rsm_image_release(ctx, s->cube);
    rsm_module_free(s->vs);
    for (int i = 0; i < RSM_SHOW_WHATS; i++)
        rsm_module_free(s->fs[i]);
    free(s);
    ctx->show = NULL;
}

bool rsm_show_image(RSMContext *ctx, RSMImage **im, int w, int h, VkFormat fmt) {
    if (*im && (*im)->w == w && (*im)->h == h && (*im)->fmt == fmt)
        return true;
    rsm_image_release(ctx, *im);
    return (*im = rsm_image_new(ctx, fmt, w, h, 1, false)) != NULL;
}

// --- A pass in the list -------------------------------------------------------------------------------------
static rsm_module *rsm_show_module(RSMContext *ctx, unsigned what) {
    rsm_show *s = ctx->show;
    if (!s->vs)
        s->vs = rsm_module_own(ctx, rsm_show_vs, false);
    if (!s->fs[what]) {
        char *text = rsm_show_glsl(what, true);
        if (!text)
            abort();
        s->fs[what] = rsm_module_own(ctx, text, true);
        free(text);
    }
    return s->fs[what];
}

void rsm_show_pass(RSMContext *ctx, RSMImage *to, RSMImage *from, unsigned what, const rsm_show_args *a) {
    rsm_show *s = ctx->show;
    rsm_module *fs = rsm_show_module(ctx, what);
    rsm_target_only(ctx, to);
    if (!rsm_begin_pass(ctx))
        return;
    bool grade = what & RSM_SHOW_GRADE && s->cube;
    rsm_pkey k = {.vs = s->vs->uid,
                  .fs = fs->uid,
                  .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                  .n_tex = grade ? 2 : 1,
                  .color_fmt = to->fmt,
                  .color_mask = 15,
                  .alpha_func = 7,
                  .samples = 1,
                  .ds = VK_COMPARE_OP_ALWAYS};
    RSMProgram p = {.vs = s->vs, .fs = fs};
    VkPipeline pipe = rsm_pipeline(ctx, &p, &k);
    if (!pipe)  // (the picture would stay black)
        rsm_stop("a pass over the game's picture couldn't be made");
    const rsm_view *v = rsm_image_sampled(ctx, from, RSM_SWZ_NONE),
                   *c = grade ? rsm_image_sampled(ctx, s->cube, RSM_SWZ_NONE) : NULL;
    if (v && (c || !grade)) {
        const rsm_sampler *smp = (what & RSM_FIT) == RSM_FIT_SAME ? &s->nearest : &s->linear;
        uint32_t key[4] = {v->uid, smp->uid, c ? c->uid : 0, s->linear.uid};
        VkDescriptorImageInfo info[2] = {
            {smp->smp, v->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {s->linear.smp, c ? c->view : VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        rsm_use_sampled(ctx, from);
        if (c)
            rsm_use_sampled(ctx, s->cube);
        rsm_list *l = &ctx->list;
        rsm_dyn *d = rsm_push(&l->dyns);
        *d = (rsm_dyn){.viewport = {0, 0, (float)to->w, (float)to->h, 0, 1},
                       .scissor = {0, 0, to->w, to->h},
                       .ds = VK_COMPARE_OP_ALWAYS};
        rsm_chunk *chunk;
        uint32_t off;
        memcpy(rsm_transient_block(ctx, sizeof *a, &chunk, &off), a, sizeof *a);
        rsm_entry *e = rsm_push(&l->entries);
        memset(e, 0, sizeof *e);
        e->kind = RSM_E_DRAW;
        e->n_tex = k.n_tex;
        e->d.pipe = pipe;
        e->d.blocks = chunk->blocks;
        e->d.block_off[0] = e->d.block_off[1] = off;
        e->d.textures = rsm_texture_set(ctx, key, info, k.n_tex);
        e->d.binds = l->binds.n;
        e->d.count = 3;
        e->d.instances = 1;
        e->d.dyn = l->dyns.n - 1;
        l->passes.v[l->passes.n - 1].count++;
    }
    rsm_end_pass(ctx);
    ctx->dyn_valid = false;
    ctx->fb_dirty = true;  // (the game's targets again)
}

// --- The render scale, and sharpening under the mods' overlay ----------------------------------------------------
void rsmtl_gfx_scene_end(rs_gfx_context *c, int w, int h) {
    RSMContext *ctx = (RSMContext *)c;
    float k = rsm_sharpen();
    if (!rsm_show_open(ctx) || ctx->show->game_color)
        return;
    rsm_show *s = ctx->show;
    s->sharpened = true;
    bool same = ctx->w == w && ctx->h == h;
    if (same && k <= 0)
        return;
    rsm_show_args a = {.k = k}, over = {{0, 0, (float)w, (float)h}, k};
    unsigned what = rsm_fit(ctx->w, ctx->h, w, h, false, false, &a);
    if (!same)  // (all of the target: a frame between two sizes of the window is stretched for that moment)
        memcpy(a.rect, over.rect, sizeof a.rect);
    const VkFormat fmt = rsm_show_format(ctx);
    if (!rsm_show_image(ctx, &s->full, w, h, fmt) || (!same && k > 0 && !rsm_show_image(ctx, &s->part, w, h, fmt)))
        return;
    const unsigned light = ctx->hdr ? RSM_SHOW_LIGHT : 0;
    static int told_w, told_h;
    if (!same && (told_w != w || told_h != h)) {
        rsm_log("render scale: %dx%d to %dx%d, %s", ctx->w, ctx->h, w, h,
                (what & RSM_FIT) == RSM_FIT_DOWN       ? "scaled down (supersampling)"
                : (what & RSM_FIT) == RSM_FIT_BILINEAR ? "bilinear (RS_METAL_UPSCALE=0)"
                                                       : "bicubic");
        told_w = w, told_h = h;
    }
    RSMImage *from = ctx->def_color;
    if (!same) {
        rsm_show_pass(ctx, k > 0 ? s->part : s->full, from, (what & RSM_FIT) | light, &a);
        from = s->part;
    }
    if (k > 0)
        rsm_show_pass(ctx, s->full, from, RSM_FIT_SAME | RSM_SHOW_SHARPEN | light, &over);
    s->game_color = ctx->def_color;
    s->game_ds = ctx->def_ds;
    s->game_w = ctx->w;
    s->game_h = ctx->h;
    ctx->def_color = s->full;
    ctx->def_ds = NULL;  // (what is drawn over the picture has no depth to be behind)
    ctx->w = w;
    ctx->h = h;
    ctx->fb_dirty = true;
}

// --- A mod's colour grade --------------------------------------------------------------------------------------
int rsmtl_gfx_grade(rs_gfx_context *c, const float *cube, int size) {
    RSMContext *ctx = (RSMContext *)c;
    if (!rsm_show_open(ctx) || (cube && (size < 2 || size > 64)))
        return -1;
    rsm_show *s = ctx->show;
    rsm_image_release(ctx, s->cube);
    s->cube = NULL;
    if (!cube)
        return 0;
    // As 16-bit floats, which every card can filter in three dimensions
    size_t bytes = (size_t)size * (size_t)size * (size_t)size * 8, pitch;
    void *mem, *map, *owned = NULL;
    GLint was[4] = {ctx->unpack_alignment, ctx->unpack_row_length, ctx->unpack_skip_rows, ctx->unpack_skip_pixels};
    ctx->unpack_alignment = 4;
    ctx->unpack_row_length = ctx->unpack_skip_rows = ctx->unpack_skip_pixels = 0;
    const uint8_t *half = rsm_unpack(ctx, cube, size, size * size, GL_RGBA, GL_FLOAT, VK_FORMAT_R16G16B16A16_SFLOAT,
                                     RSM_SWZ_NONE, &pitch, &owned);
    ctx->unpack_alignment = was[0], ctx->unpack_row_length = was[1];
    ctx->unpack_skip_rows = was[2], ctx->unpack_skip_pixels = was[3];
    VkBuffer b = half ? rsv_buffer_new(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, RSV_WRITE, &mem, &map) : VK_NULL_HANDLE;
    RSMImage *im = b && map ? calloc(1, sizeof *im) : NULL;
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                            .imageType = VK_IMAGE_TYPE_3D,
                            .format = VK_FORMAT_R16G16B16A16_SFLOAT,
                            .extent = {(uint32_t)size, (uint32_t)size, (uint32_t)size},
                            .mipLevels = 1,
                            .arrayLayers = 1,
                            .samples = VK_SAMPLE_COUNT_1_BIT,
                            .tiling = VK_IMAGE_TILING_OPTIMAL,
                            .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    rsm_view v = {.key = RSM_SWZ_NONE, .uid = ctx->next_view + 1};
    if (im && rsv_image_new(&ci, &im->img, &im->mem)) {
        VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im->img,
                                    .viewType = VK_IMAGE_VIEW_TYPE_3D, .format = ci.format,
                                    .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        if (!vk.vkCreateImageView(rsv.dev, &vi, NULL, &v.view) && (im->views = malloc(sizeof v))) {
            ctx->next_view++;
            im->views[im->n_views++] = v;
            im->fmt = ci.format;
            im->aspect = VK_IMAGE_ASPECT_COLOR_BIT;
            im->w = im->h = size;
            im->levels = im->slices = 1;
            for (int row = 0; row < size * size; row++)
                memcpy((uint8_t *)map + (size_t)row * (size_t)size * 8, half + (size_t)row * pitch, (size_t)size * 8);
            rsv_buffer_written(mem, 0, bytes);
            rsm_cube_upload(ctx, s->cube = im, b, mem, size);
            free(owned);
            return 0;
        }
        rsv_image_free(im->img, im->mem);
    }
    rsm_log("no room for the colour grade's cube (%d)", size);
    if (b)
        rsv_buffer_free(b, mem);
    free(im);
    free(owned);
    return -1;
}

// --- A picture of the frame as shown --------------------------------------------------------------------------------
unsigned char *rsmtl_gfx_read_shown(rs_gfx_context *c, int *w, int *h) {
    RSMContext *ctx = (RSMContext *)c;
    rsm_show *s = ctx->show;
    if (!s || !s->last || s->last_w <= 0 || s->last_h <= 0)
        return NULL;
    RSMImage *im = NULL;
    rsm_show_args a = s->last_args;
    unsigned what =
        rsm_fit(s->last->w, s->last->h, s->last_w, s->last_h, true, !s->last_top, &a) | (s->last_what & ~(unsigned)RSM_FIT);
    const bool wide = what & RSM_SHOW_SIGNAL;
    if (!rsm_show_image(ctx, &im, s->last_w, s->last_h, wide ? VK_FORMAT_R32G32B32A32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM))
        return NULL;
    rsm_show_pass(ctx, im, s->last, what, &a);
    size_t bpp;
    uint8_t *rgba = rsm_read_image(ctx, im, VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 0, 0, im->w, im->h, &bpp);
    size_t n = (size_t)im->w * (size_t)im->h;
    if (wide)  // (as 16 bits, in place)
        for (size_t i = 0; rgba && i < n * 3; i++) {
            float v;
            memcpy(&v, rgba + (i / 3 * 4 + i % 3) * 4, 4);
            uint16_t u = (uint16_t)(v * 65535 + 0.5f);
            memcpy(rgba + i * 2, &u, 2);
        }
    else
        for (size_t i = 1; rgba && i < n; i++)  // (three bytes a pixel, in place)
            memmove(rgba + i * 3, rgba + i * 4, 3);
    *w = im->w;
    *h = im->h;
    rsm_image_release(ctx, im);
    return rgba;
}
