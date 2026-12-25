// Vulkan core: images: what a texture, a renderbuffer and the default framebuffer keep their pixels in. Always in the
// driver's own layout ("optimal"), never rows in memory, which a tile-based chip reads slowly.
#include "vk_present.h"

#include <stdlib.h>
#include <string.h>

// DRAWN_ONLY: nothing samples it or copies from it or to it
static RSMImage *rsm_image_make(VkFormat fmt, int w, int h, int levels, int slices, int samples, bool drawn_only) {
    bool ds = rsm_fmt_depth_stencil(fmt);
    VkImageUsageFlags drawn = ds ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
                              : rsv_format_can(fmt, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)
                                  ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
                                  : 0;
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                            .flags = slices == 6 ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0,
                            .imageType = VK_IMAGE_TYPE_2D,
                            .format = fmt,
                            .extent = {(uint32_t)w, (uint32_t)h, 1},
                            .mipLevels = (uint32_t)levels,
                            .arrayLayers = (uint32_t)slices,
                            .samples = (VkSampleCountFlagBits)samples,
                            .tiling = VK_IMAGE_TILING_OPTIMAL,
                            .usage = drawn_only ? drawn | (rsv.lazy ? VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT : 0)
                                                : drawn | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                                      VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    RSMImage *im = calloc(1, sizeof *im);
    if (!im || !rsv_image_new(&ci, &im->img, &im->mem)) {
        free(im);
        return NULL;
    }
    im->fmt = fmt;
    im->aspect = !ds                           ? VK_IMAGE_ASPECT_COLOR_BIT
                 : fmt == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                 : fmt == VK_FORMAT_S8_UINT    ? VK_IMAGE_ASPECT_STENCIL_BIT
                                               : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    im->w = w;
    im->h = h;
    im->levels = levels;
    im->slices = slices;
    im->samples = samples;
    im->drawn_only = drawn_only;
    im->now.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    im->now.stage = VK_PIPELINE_STAGE_2_NONE;
    return im;
}

RSMImage *rsm_image_new(RSMContext *ctx, VkFormat fmt, int w, int h, int levels, bool cube) {
    RSMImage *im = rsm_image_make(fmt, w, h, levels, cube ? 6 : 1, 1, false);
    if (!im && !ctx->in_pass) {
        rsm_room(ctx);
        im = rsm_image_make(fmt, w, h, levels, cube ? 6 : 1, 1, false);
    }
    if (!im)
        rsm_no_room("a picture of %dx%d (format %d, %d levels)", w, h, fmt, levels);
    return im;
}
RSMImage *rsm_image_twin(RSMContext *ctx, const RSMImage *of, int samples) {
    (void)ctx;
    return rsm_image_make(of->fmt, of->w, of->h, 1, 1, samples, true);
}

RSMImage *rsm_image_spare(const RSMImage *of) {
    RSMImage *im = rsm_image_make(of->fmt, of->w, of->h, 1, 1, of->samples, true);
    VkImageViewCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                .format = of->fmt, .subresourceRange = {of->aspect, 0, 1, 0, 1}};
    rsm_view *v = im ? calloc(1, sizeof *v) : NULL;
    if (v)
        ci.image = im->img;
    if (!v || vk.vkCreateImageView(rsv.dev, &ci, NULL, &v->view))
        abort();
    im->views = v;
    im->n_views = 1;
    return im;
}

// The depth of a renderbuffer (Learn & Play's Direct3D layer has the scene's in one) or of framebuffer 0. Nobody here ever
// reads one back, and a driver may compress depth better that can't be sampled or copied. AMD's does: a highway frame
// takes the graphics chip 3 to 6% less. So it is made for drawing alone, and glReadPixels makes it one that can be read
// (rsm_image_open).
RSMImage *rsm_image_depth(RSMContext *ctx, VkFormat fmt, int w, int h) {
    RSMImage *im = rsm_image_make(fmt, w, h, 1, 1, 1, !ctx->reads_depth);
    if (!im && !ctx->in_pass) {
        rsm_room(ctx);
        im = rsm_image_make(fmt, w, h, 1, 1, 1, !ctx->reads_depth);
    }
    if (!im)
        rsm_no_room("a depth buffer of %dx%d", w, h);
    return im;
}

// IM, made for drawing alone, is to be read: another image takes its place, and what the open list draws into it goes
// there. That is all it has if the list clears it before anything else, as frames do. What an earlier list drew can't
// be had any more, once: from now on the context makes them all to be read.
static bool rsm_image_open(RSMContext *ctx, RSMImage *im) {
    ctx->reads_depth = true;
    RSMImage *n = rsm_image_make(im->fmt, im->w, im->h, 1, 1, 1, false);
    if (!n)
        return false;
    rsm_hand_submitted(ctx, ctx->serial - 1);  // (from here on nobody else looks at im: rsm_image::now)
    bool cleared = false;
    for (uint32_t i = 0, met = 0; i < ctx->list.passes.n && !met; i++)
        if (ctx->list.passes.v[i].depth == im)
            met = 1, cleared = ctx->list.passes.v[i].clear & GL_DEPTH_BUFFER_BIT;
    if (!cleared && (im->now.has | im->now.gone) & RSM_CONTENT)
        rsm_log("a depth buffer is read for the first time, and what an earlier frame drew into it isn't there");
    RSMImage was = *im;
    im->img = n->img, im->mem = n->mem, im->views = n->views, im->n_views = n->n_views;
    n->img = was.img, n->mem = was.mem, n->views = was.views, n->n_views = was.n_views;
    im->now = n->now;
    im->sampled = n->sampled;
    im->drawn_only = false;
    for (uint32_t i = 0; i < ctx->list.passes.n; i++)
        if (ctx->list.passes.v[i].depth == im)
            ctx->list.passes.v[i].depth_view = rsm_image_attached(ctx, im, 0, 0)->view;
    rsm_image_release(ctx, n);  // (the old one, with the lists that drew into it)
    return true;
}

void rsm_image_destroy(RSMImage *im) {
    for (int i = 0; i < im->n_views; i++)
        vk.vkDestroyImageView(rsv.dev, im->views[i].view, NULL);
    free(im->views);
    rsv_image_free(im->img, im->mem);
    free(im);
}

// The list being recorded, and those the GPU has, may still use it: it goes with the last of them.
void rsm_image_release(RSMContext *ctx, RSMImage *im) {
    if (!im)
        return;
    rsm_show_gone(ctx, im);
    rsm_image_release(ctx, im->twin);
    im->twin = NULL;
    rsm_views_gone(ctx, im);
    rsm_retire(ctx, RSM_GONE_IMAGE, 0, im, 0);
}

static VkComponentMapping rsm_swizzle(int swz) {
#define C(r, g, b, a) \
    (VkComponentMapping) { \
        VK_COMPONENT_SWIZZLE_##r, VK_COMPONENT_SWIZZLE_##g, VK_COMPONENT_SWIZZLE_##b, VK_COMPONENT_SWIZZLE_##a \
    }
    switch (swz) {
    case RSM_SWZ_RGB1: return C(R, G, B, ONE);
    case RSM_SWZ_LUM: return C(R, R, R, ONE);
    case RSM_SWZ_ALPHA: return C(ZERO, ZERO, ZERO, R);
    case RSM_SWZ_LUM_ALPHA: return C(R, R, R, G);
    case RSM_SWZ_INTENSITY: return C(R, R, R, R);
    case RSM_SWZ_RED: return C(R, ZERO, ZERO, ONE);
    case RSM_SWZ_RG: return C(R, G, ZERO, ONE);
    }
    return C(R, G, B, A);
#undef C
}

static const rsm_view *rsm_view_there(const RSMImage *im, uint32_t key) {
    for (int i = 0; i < im->n_views; i++)
        if (im->views[i].key == key)
            return &im->views[i];
    return NULL;
}
static const rsm_view *rsm_view_make(RSMContext *ctx, RSMImage *im, uint32_t key, const VkImageViewCreateInfo *ci) {
    rsm_view v = {.key = key, .uid = ++ctx->next_view};
    VkResult r = vk.vkCreateImageView(rsv.dev, ci, NULL, &v.view);
    if (r)
        rsm_stop("the graphics card's driver has no memory left for a picture's view (%d, format %d)", r, im->fmt);
    im->views = realloc(im->views, (size_t)(im->n_views + 1) * sizeof *im->views);
    im->views[im->n_views] = v;
    return &im->views[im->n_views++];
}

// What shaders sample: every level, through the swizzle that makes of the format what GL's internal format is.
const rsm_view *rsm_image_sampled_(RSMContext *ctx, RSMImage *im, int swz) {
    const rsm_view *v = rsm_view_there(im, (uint32_t)swz);
    if (!v) {
        VkImageAspectFlags a = im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : im->aspect;
        VkImageViewCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                    .image = im->img,
                                    .viewType = im->slices == 6 ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D,
                                    .format = im->fmt,
                                    .components = rsm_swizzle(swz),
                                    .subresourceRange = {a, 0, (uint32_t)im->levels, 0, (uint32_t)im->slices}};
        v = rsm_view_make(ctx, im, (uint32_t)swz, &ci);
    }
    im->sampled = *v;
    return &im->sampled;
}

// What a pass draws into: one level of one slice.
const rsm_view *rsm_image_attached(RSMContext *ctx, RSMImage *im, int level, int slice) {
    uint32_t key = 0x100u | (uint32_t)level << 4 | (uint32_t)slice;
    const rsm_view *v = rsm_view_there(im, key);
    if (v)
        return v;
    VkImageViewCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im->img,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = im->fmt,
                                .subresourceRange = {im->aspect, (uint32_t)level, 1, (uint32_t)slice, 1}};
    return rsm_view_make(ctx, im, key, &ci);
}

void *rsm_read_image(RSMContext *ctx, RSMImage *im, VkImageAspectFlags aspect, int level, int slice, int x, int y,
                     int w, int h, size_t *bpp) {
    bool comp = rsm_fmt_compressed(im->fmt);
    size_t tb = aspect == VK_IMAGE_ASPECT_STENCIL_BIT ? 1
                : aspect == VK_IMAGE_ASPECT_DEPTH_BIT ? 4
                                                      : rsm_fmt_bytes(im->fmt);
    size_t row = comp ? (size_t)(w + 3) / 4 * tb : (size_t)w * tb, rows = comp ? (size_t)(h + 3) / 4 : (size_t)h;
    void *mem, *map;
    rsm_end_pass(ctx);
    void *out = calloc(rows, row);
    *bpp = tb;
    if (im->drawn_only && !rsm_image_open(ctx, im))
        return out;
    VkBuffer b = rsv_buffer_new(row * rows, VK_BUFFER_USAGE_TRANSFER_DST_BIT, RSV_READ, &mem, &map);
    if (!b || !out)
        return out;
    rsm_copy c = {.kind = RSM_C_READ,
                  .buf = b,
                  .size = row * rows,
                  .src = im,
                  .aspect = aspect,
                  .level = level,
                  .slice = slice,
                  .x = x,
                  .y = y,
                  .w = w,
                  .h = h};
    rsm_add_copy(ctx, &c);
    rsm_commit(ctx, true);
    rsv_buffer_read(mem, 0, row * rows);
    memcpy(out, map, row * rows);
    rsv_buffer_free(b, mem);
    return out;
}
