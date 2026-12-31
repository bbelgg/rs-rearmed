// Vulkan core: the list of a frame, as the game's calls make it.
//
// A list is steps in GL's order: passes, each with its draws, and copies that have to stand where they are. In front of
// them all go the uploads into what the list hadn't used yet, so that no pass is broken up for one. When the frame is
// shown (or flushed, or read back) the list is handed to a thread that makes commands of it (vk_record.c), and the
// game's goes on with the next one.
#include "vk_internal.h"

#include <stdlib.h>
#include <string.h>

void rsm_grow_(void **v, uint32_t *cap, size_t size) {
    *cap = *cap ? *cap * 2 : 64;
    *v = realloc(*v, *cap * size);
    if (!*v)
        abort();
}

// --- MSAA ---------------------------------------------------------------------------------------
// As metal/mtl_draw.m has it, and says why: the games draw their 3D scene into screen-sized textures with a depth
// buffer. A pass on such targets draws into twins of them with several samples, and resolves into the game's own as it
// ends. A twin keeps its samples between passes; one that is out of date (its target got something without it) is used
// again only from a clear, and until then the pass draws without. Nor does it keep them from one frame to the next, as
// frames begin with a clear: storing them would be the largest thing a chip that draws in tiles does. One that doesn't
// goes on without, once, and from then on they are kept.
//
// A first draw over all of a target is as good as a clear of its colours. Learn & Play clears its back buffer only
// while it starts. After that each frame draws the finished stage over all of it, with the stage's depth still there,
// and then the highway and the texts. As that pass begins its colours' samples are out of date, and the draw comes only
// then: so the pass is noted (late), and takes its twins with that draw (vk_draw.c).
//
// RS_METAL_MSAA=N: 1 (off, the default on Linux), 2, 4 or 8. Framebuffer 0 has none, as on Linux's OpenGL
// (linux/gl/picture_gl.c): what goes there is the finished scene, and texts.
static _Atomic int rsm_msaa_asked = -1;  // as the process started, or as rsm_set_msaa last set it; -1 before it is read

static int rsm_msaa_value(const char *e) {
    int n = e && *e ? atoi(e) : 1;
    return n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1;
}
void rsm_set_msaa(const char *v) { atomic_store(&rsm_msaa_asked, rsm_msaa_value(v)); }

static int rsm_msaa_samples(void) {
    static _Atomic int said = -1;
    int n = atomic_load(&rsm_msaa_asked);
    if (n < 0) {
        int was = -1;
        atomic_compare_exchange_strong(&rsm_msaa_asked, &was, rsm_msaa_value(getenv("RS_METAL_MSAA")));
        n = atomic_load(&rsm_msaa_asked);
    }
    const VkPhysicalDeviceLimits *l = &rsv.props.limits;
    while (n > 1 && !(l->framebufferColorSampleCounts & l->framebufferDepthSampleCounts &
                      l->framebufferStencilSampleCounts & (unsigned)n))
        n >>= 1;
    if (atomic_exchange(&said, n) != n && n > 1)
        rsm_log("MSAA %dx on the game's screen-sized targets with depth (RS_METAL_MSAA)", n);
    return n;
}

int rsm_samples(bool shape) { return shape ? rsm_msaa_samples() : 1; }

static RSMImage *rsm_twin(RSMContext *ctx, RSMImage *im, int samples) {
    if (im->twin && im->twin->samples == samples)
        return im->twin;
    rsm_image_release(ctx, im->twin);
    im->twin_of = 0;
    return im->twin = samples > 1 ? rsm_image_twin(ctx, im, samples) : NULL;
}

// What was drawn into it last are an earlier frame's samples, and they weren't kept
static bool rsm_twin_gone(const RSMContext *ctx, const RSMImage *im) {
    return im->twin_of && im->twin_of != ctx->frame + 1 && !im->twin_kept;
}

// P, with nothing drawn in it yet, draws into the twins of its targets.
void rsm_take_twins(RSMContext *ctx, rsm_pass *p) {
    p->keep_ms = p->color->twin_kept || p->depth->twin_kept;
    p->color_ms = p->color->twin;
    p->depth_ms = p->depth->twin;
    p->color_ms_view = rsm_image_attached(ctx, p->color_ms, 0, 0)->view;
    p->depth_ms_view = rsm_image_attached(ctx, p->depth_ms, 0, 0)->view;
    ctx->pass_samples = p->color_ms->samples;
    p->color->twin_of = p->depth->twin_of = ctx->frame + 1;
}

// The pass about to begin draws into twins where it can: into *P.
static void rsm_pass_twins(RSMContext *ctx, rsm_pass *p) {
    // (the shape was decided as the targets were bound; the count may have changed since)
    int n = ctx->pass_msaa_shape ? rsm_msaa_samples() : 1;
    const unsigned c = p->clear, all = GL_DEPTH_BUFFER_BIT | (ctx->pass_has_stencil ? GL_STENCIL_BUFFER_BIT : 0);
    if (ctx->pass_msaa_shape && c & GL_COLOR_BUFFER_BIT && (c & all) == all)
        p->color->scene = true;
    ctx->pass_samples = 1;
    if (n > 1) {
        RSMImage *mc = rsm_twin(ctx, p->color, n), *md = rsm_twin(ctx, p->depth, n);
        const bool cleared = c & GL_COLOR_BUFFER_BIT, gone = (c & all) != all && rsm_twin_gone(ctx, p->depth);
        p->missed = !cleared && rsm_twin_gone(ctx, p->color);  // (kept from now on, unless a draw covers it: below)
        p->depth->twin_kept |= gone;
        const bool colors = cleared || (p->color->twin_of && !p->missed),
                   depth = (c & all) == all || (p->depth->twin_of && !gone);
        if (!mc || !md) {
            rsm_log("the graphics card has no memory left for MSAA: it is off");
            rsm_set_msaa("1");
        } else if (colors && depth) {
            rsm_take_twins(ctx, p);
        } else if (depth && p->color->scene) {
            p->late = true;
        }
    } else if (ctx->pass_msaa_shape) {
        rsm_twin(ctx, p->color, 1), rsm_twin(ctx, p->depth, 1);  // (switched off: their memory goes)
    }
    if (p->color)
        p->color->twin_of = ctx->pass_samples > 1 ? ctx->frame + 1 : 0;
    if (p->depth)
        p->depth->twin_of = ctx->pass_samples > 1 ? ctx->frame + 1 : 0;
}

// --- What a pass draws into -----------------------------------------------------------------
// The draw framebuffer's attachments, into ctx->pass_*.
void rsm_pass_targets(RSMContext *ctx) {
    ctx->pass_color = ctx->pass_depth = NULL;
    ctx->pass_color_level = ctx->pass_color_slice = 0;
    if (!ctx->draw_fb) {
        ctx->pass_color = ctx->def_color;
        ctx->pass_depth = ctx->def_ds;
    } else {
        RSMFramebuffer *fb = rsm_get(&ctx->framebuffers, ctx->draw_fb);
        RSMImage *im;
        int l, s;
        if (fb && rsm_attachment_image(&fb->att[RSM_ATT_COLOR0], &im, &l, &s) &&
            im->aspect == VK_IMAGE_ASPECT_COLOR_BIT) {
            ctx->pass_color = im;
            ctx->pass_color_level = l;
            ctx->pass_color_slice = s;
        }
        // (depth and stencil are one image wherever there are both: GL's packed formats)
        if (fb && rsm_attachment_image(&fb->att[RSM_ATT_DEPTH], &im, &l, &s) &&
            im->aspect != VK_IMAGE_ASPECT_COLOR_BIT && !l)
            ctx->pass_depth = im;
        else if (fb && rsm_attachment_image(&fb->att[RSM_ATT_STENCIL], &im, &l, &s) &&
                 im->aspect & VK_IMAGE_ASPECT_STENCIL_BIT && !l)
            ctx->pass_depth = im;
    }
    ctx->pass_color_fmt = ctx->pass_color ? ctx->pass_color->fmt : VK_FORMAT_UNDEFINED;
    ctx->pass_depth_fmt = ctx->pass_depth ? ctx->pass_depth->fmt : VK_FORMAT_UNDEFINED;
    ctx->pass_has_stencil = ctx->pass_depth && ctx->pass_depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT;
    int w = 1 << 30, h = 1 << 30;
    if (ctx->pass_color) {
        w = ctx->pass_color->w >> ctx->pass_color_level;
        h = ctx->pass_color->h >> ctx->pass_color_level;
        w = w ? w : 1;
        h = h ? h : 1;
    }
    if (ctx->pass_depth) {
        w = ctx->pass_depth->w < w ? ctx->pass_depth->w : w;
        h = ctx->pass_depth->h < h ? ctx->pass_depth->h : h;
    }
    ctx->pass_w = w == 1 << 30 ? 0 : w;
    ctx->pass_h = h == 1 << 30 ? 0 : h;
    const RSMImage *c = ctx->pass_color, *d = ctx->pass_depth;
    ctx->pass_msaa_shape = ctx->draw_fb && c && d && d->aspect & VK_IMAGE_ASPECT_DEPTH_BIT && !ctx->pass_color_level &&
                           c->slices == 1 && c->w == ctx->w && c->h == ctx->h && d->w == c->w && d->h == c->h;
    ctx->pass_cut = ctx->hdr ? rsm_hdr_cut(ctx) : 0;
    ctx->fb_dirty = false;
    ctx->dirty |= RSM_DIRTY_ALL;
}

// One of the core's own pictures in the place of the framebuffer's, till ctx->fb_dirty says it is over.
void rsm_target_only(RSMContext *ctx, RSMImage *im) {
    rsm_end_pass(ctx);
    ctx->pass_color = im;
    ctx->pass_depth = NULL;
    ctx->pass_color_level = ctx->pass_color_slice = 0;
    ctx->pass_color_fmt = im->fmt;
    ctx->pass_depth_fmt = VK_FORMAT_UNDEFINED;
    ctx->pass_has_stencil = ctx->pass_msaa_shape = false;
    ctx->pass_cut = 0;
    ctx->pass_w = im->w;
    ctx->pass_h = im->h;
    ctx->fb_dirty = false;
    ctx->pending_clear = GL_COLOR_BUFFER_BIT;  // (all of it is drawn over: nothing of what was there has to be loaded)
    memset(ctx->pending_color, 0, sizeof ctx->pending_color);
    ctx->dirty |= RSM_DIRTY_ALL;
}

// The list puts something into im, at its place in GL's order.
static void rsm_filled(RSMContext *ctx, RSMImage *im) {
    im->used = ctx->serial;
    if (!im->filled)
        im->filled = ctx->serial;
}

bool rsm_begin_pass(RSMContext *ctx) {
    if (ctx->in_pass)
        return true;
    if (ctx->fb_dirty)
        rsm_pass_targets(ctx);
    if (!ctx->pass_color && !ctx->pass_depth) {
        ctx->pending_clear = 0;
        return false;
    }
    rsm_list *l = &ctx->list;
    *rsm_push(&l->steps) = (rsm_step){true, l->passes.n};
    rsm_pass *p = rsm_push(&l->passes);
    *p = (rsm_pass){.id = ++ctx->pass_ids,
                    .color = ctx->pass_color,
                    .depth = ctx->pass_depth,
                    .w = ctx->pass_w,
                    .h = ctx->pass_h,
                    .clear = ctx->pending_clear,
                    .clear_depth = (float)ctx->pending_depth,
                    .clear_stencil = (uint32_t)ctx->pending_stencil & 0xFF,
                    .first = l->entries.n,
                    .sampled = l->sampled.n};
    memcpy(p->clear_color, ctx->pending_color, sizeof p->clear_color);
    if (p->color) {
        int w = p->color->w >> ctx->pass_color_level, h = p->color->h >> ctx->pass_color_level;
        p->color_view = rsm_image_attached(ctx, p->color, ctx->pass_color_level, ctx->pass_color_slice)->view;
        p->color_whole = p->w == (w ? w : 1) && p->h == (h ? h : 1);
        rsm_filled(ctx, p->color);
    }
    if (p->depth) {
        p->depth_view = rsm_image_attached(ctx, p->depth, 0, 0)->view;
        p->depth_whole = p->w == p->depth->w && p->h == p->depth->h;
        rsm_filled(ctx, p->depth);
    }
    rsm_pass_twins(ctx, p);
    ctx->pending_clear = 0;
    ctx->in_pass = true;
    ctx->dyn_valid = false;
    return true;
}

void rsm_end_pass(RSMContext *ctx) {
    if (!ctx->in_pass && ctx->pending_clear)
        rsm_begin_pass(ctx);  // clears with no draw after them still happen
    if (ctx->in_pass) {
        const rsm_pass *p = &ctx->list.passes.v[ctx->list.passes.n - 1];
        if (p->missed && !(p->covered && p->color->scene))  // (else the next draw over all of it brings them again)
            p->color->twin_kept = true;
    }
    ctx->in_pass = false;
}

void rsm_fb_changed(RSMContext *ctx) {
    rsm_end_pass(ctx);
    ctx->fb_dirty = true;
}

// A draw of the open pass samples im.
void rsm_use_sampled(RSMContext *ctx, RSMImage *im) {
    rsm_pass *p = &ctx->list.passes.v[ctx->list.passes.n - 1];
    im->used = ctx->serial;
    if (im->in_pass == p->id)
        return;
    im->in_pass = p->id;
    *rsm_push(&ctx->list.sampled) = im;
    p->n_sampled++;
}

// --- Copies ------------------------------------------------------------------------------------
void rsm_add_copy(RSMContext *ctx, const rsm_copy *c) {
    rsm_end_pass(ctx);
    rsm_list *l = &ctx->list;
    *rsm_push(&l->steps) = (rsm_step){false, l->copies.n};
    *rsm_push(&l->copies) = *c;
    if (c->src)
        c->src->used = ctx->serial;
    if (c->dst) {
        rsm_filled(ctx, c->dst);
        c->dst->twin_of = 0;
    }
}

void rsm_upload(RSMContext *ctx, RSMImage *im, int level, int slice, int x, int y, int w, int h, VkBuffer buf,
                VkDeviceSize off, size_t size) {
    rsm_copy c = {.kind = RSM_C_UPLOAD,
                  .buf = buf,
                  .off = off,
                  .size = size,
                  .dst = im,
                  .aspect = im->aspect,
                  .level = level,
                  .slice = slice,
                  .x = x,
                  .y = y,
                  .w = w,
                  .h = h};
    // A clear still to come on this image goes first, as in GL.
    if (ctx->pending_clear && !ctx->in_pass && (im == ctx->pass_color || im == ctx->pass_depth))
        rsm_end_pass(ctx);
    if (im->used == ctx->serial) {
        rsm_add_copy(ctx, &c);
        return;
    }
    // In front. Copies of one batch may run in any order, so a second one over the same place begins a new batch; and
    // so does a level or a face that comes before the last one, as which came before that isn't kept.
    uint32_t where = (uint32_t)(level << 4 | slice);
    bool here = im->up_serial == ctx->serial && im->up_batch == ctx->list.batch;
    if (here && (where < im->up_where ||
                 (where == im->up_where && x < im->up_x1 && im->up_x0 < x + w && y < im->up_y1 && im->up_y0 < y + h))) {
        ctx->list.batch++;
        here = false;
    }
    if (!here || where != im->up_where) {
        im->up_x0 = im->up_y0 = 1 << 30;
        im->up_x1 = im->up_y1 = 0;
    }
    if (!im->filled)
        im->filled = ctx->serial;
    im->twin_of = 0;
    im->up_serial = ctx->serial;
    im->up_batch = ctx->list.batch;
    im->up_where = where;
    im->up_x0 = x < im->up_x0 ? x : im->up_x0;
    im->up_y0 = y < im->up_y0 ? y : im->up_y0;
    im->up_x1 = x + w > im->up_x1 ? x + w : im->up_x1;
    im->up_y1 = y + h > im->up_y1 ? y + h : im->up_y1;
    c.batch = ctx->list.batch;
    *rsm_push(&ctx->list.front) = c;
}

// --- The end of a list -----------------------------------------------------------------------------
void rsm_commit(RSMContext *ctx, bool wait) {
    rsm_end_pass(ctx);
    if (!ctx->list.steps.n && !ctx->list.front.n) {
        if (wait && ctx->serial > 1)
            rsm_wait(ctx, ctx->serial - 1);
        return;
    }
    // The list goes with the slot, and the one the slot had last, which the GPU is done with, is filled next
    rsm_slot *slot = &ctx->slots[ctx->slot];
    rsm_list l = slot->list;
    slot->list = ctx->list;
    slot->serial = ctx->serial++;
    l.front.n = l.steps.n = l.passes.n = l.copies.n = l.entries.n = l.dyns.n = l.binds.n = l.sampled.n = 0;
    l.batch = 0;
    l.begins = l.whole = false;
    ctx->list = l;
    ctx->dyn_valid = false;
    ctx->cur_set = VK_NULL_HANDLE;
    rsm_hand_list(ctx, slot);
    if (wait)
        rsm_wait(ctx, slot->serial);
    rsm_ring_next(ctx);
}
