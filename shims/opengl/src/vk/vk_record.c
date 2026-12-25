// Vulkan core: how a finished list becomes commands: on a thread of its own, one a context ("rs.vk.lists").
//
// The game's thread makes the lists (vk_pass.c) and hands them over; this one takes them in that order, records each
// into a command buffer and gives it to the GPU. That is half of what a frame costs the processor, and the game's
// thread has other things to do. Before each step all its barriers go in one call, never inside a pass: on a tile-based
// chip a barrier ends the pass.
//
// What a pass loads and stores is decided first, with every step of the list known (rsm_rules, vk_rules.c).
//
// What belongs to which thread: a slot, with its list and its memory, is this thread's from rsm_hand_list until the
// list is with the GPU, and nobody's then until the GPU is done with it. Where an image stands (RSMImage::now) is this
// thread's alone. Everything else is the game's.
//
//   RS_VK_ONE_THREAD=1  a test's: the lists become commands where they are handed over, on the caller's thread
#include "vk_internal.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- Commands: barriers ---------------------------------------------------------------------------
enum { RSM_BARRIERS = 128 };
typedef struct {
    VkCommandBuffer cb;
    VkImageMemoryBarrier2 im[RSM_BARRIERS];
    uint32_t n_im;
    VkMemoryBarrier2 mem;
    bool has_mem;
} rsm_barriers;

static void rsm_barriers_go(rsm_barriers *b) {
    if (!b->n_im && !b->has_mem)
        return;
    VkDependencyInfo d = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = b->has_mem,
                          .pMemoryBarriers = &b->mem, .imageMemoryBarrierCount = b->n_im,
                          .pImageMemoryBarriers = b->im};
    vk.vkCmdPipelineBarrier2(b->cb, &d);
    b->n_im = 0;
    b->has_mem = false;
}

static const VkAccessFlags2 kWrites = VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                                      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

// The next step uses im this way.
static void rsm_want(rsm_barriers *b, RSMImage *im, VkImageLayout layout, VkPipelineStageFlags2 stage,
                     VkAccessFlags2 access) {
    bool wrote = im->now.access & kWrites, writes = access & kWrites;
    if (im->now.layout == layout && !wrote && !writes && (im->now.stage & stage) == stage &&
        (im->now.access & access) == access)
        return;
    const VkImageMemoryBarrier2 *last = b->n_im ? &b->im[b->n_im - 1] : NULL;
    if (last && last->image == im->img && last->newLayout == layout && last->dstStageMask == stage &&
        last->dstAccessMask == access)
        return;  // (the levels of a texture, all uploaded at once: they wait for the same)
    if (b->n_im == RSM_BARRIERS)
        rsm_barriers_go(b);
    b->im[b->n_im++] = (VkImageMemoryBarrier2){
        VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = im->now.stage,
        .srcAccessMask = im->now.access & kWrites,
        .dstStageMask = stage,
        .dstAccessMask = access,
        .oldLayout = im->now.layout,
        .newLayout = layout,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = im->img,
        .subresourceRange = {im->aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS}};
    if (im->now.layout == layout && !wrote && !writes) {  // one more reader
        im->now.stage |= stage;
        im->now.access |= access;
    } else {
        im->now.layout = layout;
        im->now.stage = stage;
        im->now.access = access;
    }
}
static void rsm_want_transfer(rsm_barriers *b, RSMImage *im, bool write) {
    rsm_want(b, im, write ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
             VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
             write ? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_TRANSFER_READ_BIT);
}

// Nobody has put anything into an image yet: it is black, and not whatever its memory had before. (S3TC can't be
// cleared, and no pass draws it.) RS_VK_POISON: magenta. false: there is something in it
static bool rsm_blank(rsm_barriers *b, RSMImage *im) {
    if (im->now.layout != VK_IMAGE_LAYOUT_UNDEFINED || rsm_fmt_compressed(im->fmt) || im->drawn_only)
        return false;
    const bool poison = rsm_poison(), color = im->aspect == VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageSubresourceRange all = {im->aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    const VkClearColorValue none = {.float32 = {poison, 0, poison, poison}};
    const VkClearDepthStencilValue flat = {poison ? 0.5f : 0, 0};
    rsm_want_transfer(b, im, true);
    rsm_barriers_go(b);
    if (color)
        vk.vkCmdClearColorImage(b->cb, im->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &none, 1, &all);
    else
        vk.vkCmdClearDepthStencilImage(b->cb, im->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &flat, 1, &all);
    return true;
}
static void rsm_look(rsm_barriers *b, RSMImage *im) {  // somebody is about to
    if (rsm_blank(b, im) && rsm_poison())
        rsm_log("a texture of %dx%d (format %d) is looked at that nobody has put anything into", im->w, im->h, im->fmt);
}
static void rsm_want_copy(rsm_barriers *b, const rsm_copy *c) {
    RSMImage *im = c->dst;
    const int w = im->w >> c->level, h = im->h >> c->level;
    if (c->kind == RSM_C_UPLOAD && (c->x || c->y || c->w < w || c->h < h))  // (a letter into a new page of them, say)
        rsm_blank(b, im);
    rsm_want_transfer(b, im, true);
}

// --- Commands: copies -------------------------------------------------------------------------------
// Every level of a slice from the one before, each halved by a linear blit. The whole image stands in TRANSFER_DST, as
// for any copy into it, and does so again at the end; between, a level is read once it is written.
static void rsm_do_mips(VkCommandBuffer cb, const rsm_copy *c) {
    VkImageMemoryBarrier2 b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                               .srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                               .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                               .dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                               .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
                               .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .image = c->dst->img,
                               .subresourceRange = {c->aspect, 0, 1, (uint32_t)c->slice, 1}};
    VkDependencyInfo d = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &b};
    VkImageBlit r = {.srcSubresource = {c->aspect, 0, (uint32_t)c->slice, 1},
                     .dstSubresource = {c->aspect, 0, (uint32_t)c->slice, 1},
                     .srcOffsets[1].z = 1,
                     .dstOffsets[1].z = 1};
    for (int l = 1, w = c->w, h = c->h; l < c->level; l++) {
        b.subresourceRange.baseMipLevel = r.srcSubresource.mipLevel = (uint32_t)l - 1;
        vk.vkCmdPipelineBarrier2(cb, &d);
        r.dstSubresource.mipLevel = (uint32_t)l;
        r.srcOffsets[1].x = w, r.srcOffsets[1].y = h;
        w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1;
        r.dstOffsets[1].x = w, r.dstOffsets[1].y = h;
        vk.vkCmdBlitImage(cb, c->dst->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, c->dst->img,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r, c->x ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    }
    b.subresourceRange.baseMipLevel = 0;
    b.subresourceRange.levelCount = (uint32_t)c->level - 1;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.srcAccessMask = 0, b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    vk.vkCmdPipelineBarrier2(cb, &d);
}

static void rsm_do_copy(VkCommandBuffer cb, const rsm_copy *c) {
    VkImageSubresourceLayers l = {c->aspect, (uint32_t)c->level, (uint32_t)c->slice, 1};
    VkOffset3D at = {c->x, c->y, 0};
    VkExtent3D size = {(uint32_t)c->w, (uint32_t)c->h, 1};
    VkBufferImageCopy bi = {.bufferOffset = c->off, .imageSubresource = l, .imageOffset = at, .imageExtent = size};
    switch (c->kind) {
    case RSM_C_UPLOAD:
        vk.vkCmdCopyBufferToImage(cb, c->buf, c->dst->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bi);
        c->dst->now.has = RSM_CONTENT | RSM_STENCIL, c->dst->now.gone = 0;
        break;
    case RSM_C_READ:
        vk.vkCmdCopyImageToBuffer(cb, c->src->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, c->buf, 1, &bi);
        break;
    case RSM_C_IMAGE: {
        VkImageCopy ic = {l, at, l, at, size};
        vk.vkCmdCopyImage(cb, c->src->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, c->dst->img,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ic);
        c->dst->now.has = RSM_CONTENT | RSM_STENCIL, c->dst->now.gone = 0;
        break;
    }
    case RSM_C_MIPS: rsm_do_mips(cb, c); break;
    case RSM_C_BUFFER: {
        VkBufferCopy bc = {c->off, 0, c->size};
        vk.vkCmdCopyBuffer(cb, c->buf, c->to, 1, &bc);
        break;
    }
    }
}

static void rsm_do_front(rsm_barriers *b, const rsm_list *l) {
    bool buffers = false;
    for (uint32_t i = 0; i < l->front.n;) {
        uint32_t end = i;
        for (; end < l->front.n && l->front.v[end].batch == l->front.v[i].batch; end++)
            if (l->front.v[end].dst)
                rsm_want_copy(b, &l->front.v[end]);
        rsm_barriers_go(b);
        for (; i < end; i++) {
            rsm_do_copy(b->cb, &l->front.v[i]);
            buffers |= l->front.v[i].kind == RSM_C_BUFFER;
        }
    }
    if (buffers) {  // (into buffers no list before has used)
        b->has_mem = true;
        b->mem = (VkMemoryBarrier2){
            VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
            .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT,
            .dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT};
    }
}

static RSMImage *rsm_hand_spare(const RSMContext *ctx, const RSMImage *of);

// --- Commands: passes --------------------------------------------------------------------------------
typedef struct {
    VkCommandBuffer cb;
    VkPipeline pipe;
    int layout;  // of the pipeline: its number of textures
    VkDescriptorSet blocks, textures;
    uint32_t block_off[2], dyn;
    float alpha_ref;
    bool has_ref, has_dyn, has_blocks;
    rsm_bind binds[RSM_MAX_ATTRIBS];
    VkBuffer index;
    VkDeviceSize index_off;
    VkIndexType index_type;
    rsm_dyn now;
} rsm_state;

static void rsm_do_dyn(rsm_state *s, const rsm_dyn *d) {
    const rsm_dyn *o = s->has_dyn ? &s->now : NULL;
    if (!o || memcmp(o->viewport, d->viewport, sizeof d->viewport)) {
        const float *v = d->viewport;
        VkViewport vp = {v[0], v[1], v[2], v[3], v[4], v[5]};
        vk.vkCmdSetViewport(s->cb, 0, 1, &vp);
    }
    if (!o || memcmp(o->scissor, d->scissor, sizeof d->scissor)) {
        VkRect2D r = {{d->scissor[0], d->scissor[1]}, {(uint32_t)d->scissor[2], (uint32_t)d->scissor[3]}};
        vk.vkCmdSetScissor(s->cb, 0, 1, &r);
    }
    if (!o || memcmp(o->blend_color, d->blend_color, sizeof d->blend_color))
        vk.vkCmdSetBlendConstants(s->cb, d->blend_color);
    if (!o || o->stencil_ref[0] != d->stencil_ref[0] || o->stencil_ref[1] != d->stencil_ref[1]) {
        vk.vkCmdSetStencilReference(s->cb, VK_STENCIL_FACE_FRONT_BIT, d->stencil_ref[0]);
        vk.vkCmdSetStencilReference(s->cb, VK_STENCIL_FACE_BACK_BIT, d->stencil_ref[1]);
    }
    if (rsv.eds && (!o || o->raster != d->raster)) {
        vk.vkCmdSetCullMode(s->cb, d->raster & 3u);
        vk.vkCmdSetFrontFace(s->cb, d->raster & 4u ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
    }
    if (!o || o->ds != d->ds) {
        uint64_t k = d->ds;
        VkStencilOpState st[2] = {rsm_stencil_state(k, 0), rsm_stencil_state(k, 1)};
        for (int f = 0; f < 2; f++) {
            VkStencilFaceFlags face = f ? VK_STENCIL_FACE_BACK_BIT : VK_STENCIL_FACE_FRONT_BIT;
            vk.vkCmdSetStencilCompareMask(s->cb, face, st[f].compareMask);
            vk.vkCmdSetStencilWriteMask(s->cb, face, st[f].writeMask);
            if (rsv.eds)
                vk.vkCmdSetStencilOp(s->cb, face, st[f].failOp, st[f].passOp, st[f].depthFailOp, st[f].compareOp);
        }
        if (rsv.eds) {
            vk.vkCmdSetDepthTestEnable(s->cb, (k & 7) != VK_COMPARE_OP_ALWAYS || (k >> 3 & 1));
            vk.vkCmdSetDepthWriteEnable(s->cb, k >> 3 & 1);
            vk.vkCmdSetDepthCompareOp(s->cb, (VkCompareOp)(k & 7));
            vk.vkCmdSetStencilTestEnable(s->cb, k >> 4 & 1);
        }
    }
    s->now = *d;
    s->has_dyn = true;
}

static void rsm_do_draw(const RSMContext *ctx, rsm_state *s, const rsm_list *l, const rsm_entry *e) {
    if (s->pipe != e->d.pipe)
        vk.vkCmdBindPipeline(s->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s->pipe = e->d.pipe);
    if (!s->has_dyn || s->dyn != e->d.dyn)
        rsm_do_dyn(s, &l->dyns.v[s->dyn = e->d.dyn]);
    VkPipelineLayout pl = ctx->layout[e->n_tex];
    // (set 0 and the push constants are the same in every layout: a pipeline with another number of textures keeps
    // them)
    if (!s->has_blocks || s->blocks != e->d.blocks || memcmp(s->block_off, e->d.block_off, sizeof s->block_off)) {
        vk.vkCmdBindDescriptorSets(s->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, RSV_SET_BLOCKS, 1, &e->d.blocks, 2,
                                   e->d.block_off);
        s->blocks = e->d.blocks;
        memcpy(s->block_off, e->d.block_off, sizeof s->block_off);
        s->has_blocks = true;
    }
    if (e->n_tex && (s->textures != e->d.textures || s->layout != e->n_tex)) {
        vk.vkCmdBindDescriptorSets(s->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, RSV_SET_TEXTURES, 1, &e->d.textures, 0,
                                   NULL);
        s->textures = e->d.textures;
        s->layout = e->n_tex;
    }
    if (!s->has_ref || s->alpha_ref != e->d.alpha_ref) {
        s->alpha_ref = e->d.alpha_ref;
        s->has_ref = true;
        vk.vkCmdPushConstants(s->cb, pl, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &s->alpha_ref);
    }
    const rsm_bind *b = &l->binds.v[e->d.binds];
    for (uint32_t i = 0; i < e->n_binds;) {  // the runs that changed
        if (s->binds[i].buf == b[i].buf && s->binds[i].off == b[i].off) {
            i++;
            continue;
        }
        VkBuffer buf[RSM_MAX_ATTRIBS];
        VkDeviceSize off[RSM_MAX_ATTRIBS];
        uint32_t n = 0;
        for (; i + n < e->n_binds && (s->binds[i + n].buf != b[i + n].buf || s->binds[i + n].off != b[i + n].off);
             n++) {
            s->binds[i + n] = b[i + n];
            buf[n] = b[i + n].buf;
            off[n] = b[i + n].off;
        }
        vk.vkCmdBindVertexBuffers(s->cb, i, n, buf, off);
        i += n;
    }
    if (!e->indexed) {
        vk.vkCmdDraw(s->cb, e->d.count, e->d.instances, (uint32_t)e->d.vertex, 0);
        return;
    }
    // One binding of the buffer serves every draw from it whose indices lie a whole number of them further on
    uint32_t is = e->d.index_type == VK_INDEX_TYPE_UINT32 ? 4 : 2, first = 0;
    if (s->index == e->d.index && s->index_type == e->d.index_type && e->d.index_off >= s->index_off &&
        (e->d.index_off - s->index_off) % is == 0 && (e->d.index_off - s->index_off) / is < 1u << 24) {
        first = (uint32_t)((e->d.index_off - s->index_off) / is);
    } else {
        vk.vkCmdBindIndexBuffer(s->cb, e->d.index, e->d.index_off, e->d.index_type);
        s->index = e->d.index;
        s->index_off = e->d.index_off;
        s->index_type = e->d.index_type;
    }
    vk.vkCmdDrawIndexed(s->cb, e->d.count, e->d.instances, first, e->d.vertex, 0);
}

static void rsm_do_clear(const RSMContext *ctx, rsm_state *s, const rsm_pass *p, const rsm_entry *e) {
    if (e->kind == RSM_E_CLEAR) {
        VkClearAttachment a[2];
        uint32_t n = 0;
        if (e->c.what & GL_COLOR_BUFFER_BIT) {
            a[n] = (VkClearAttachment){.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT};
            memcpy(a[n++].clearValue.color.float32, e->c.color, sizeof e->c.color);
        }
        if (e->c.what & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT))
            a[n++] =
                (VkClearAttachment){.aspectMask = (e->c.what & GL_DEPTH_BUFFER_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
                                                  (e->c.what & GL_STENCIL_BUFFER_BIT ? VK_IMAGE_ASPECT_STENCIL_BIT : 0),
                                    .clearValue.depthStencil = {e->c.depth, e->c.stencil}};
        if (!n)  // (the pass begins with it instead: vk_rules.c)
            return;
        VkClearRect r = {{{e->c.rect[0], e->c.rect[1]}, {(uint32_t)e->c.rect[2], (uint32_t)e->c.rect[3]}}, 0, 1};
        vk.vkCmdClearAttachments(s->cb, n, a, 1, &r);
        return;
    }
    // Some of the colours or of the stencil's bits alone: a triangle over the whole target, through the mask
    rsm_dyn d = {.viewport = {0, 0, (float)p->w, (float)p->h, 0, 1},
                 .stencil_ref = {(uint8_t)e->c.stencil, (uint8_t)e->c.stencil},
                 .ds = e->c.ds};
    memcpy(d.scissor, e->c.rect, sizeof d.scissor);
    vk.vkCmdBindPipeline(s->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s->pipe = e->c.pipe);
    rsm_do_dyn(s, &d);
    s->dyn = UINT32_MAX;
    vk.vkCmdPushConstants(s->cb, ctx->layout[0], VK_SHADER_STAGE_FRAGMENT_BIT, 16, 16, e->c.color);
    vk.vkCmdDraw(s->cb, 3, 1, 0, 0);
}

// Something is wanted that was dropped: the rules' one guess (vk_rules.c) was wrong for this image.
static void rsm_missed(RSMImage *im) {
    if (im->now.keep)
        return;
    im->now.keep = true;
    rsm_log("a depth buffer of %dx%d is wanted that the frame before had dropped: it is kept from now on", im->w,
            im->h);
}

// How a target is attached: as the rules have it (vk_rules.c), but for what isn't there to be loaded. That is cleared,
// which costs no more than leaving it to chance and looks the same everywhere.
static void rsm_ops(const rsm_pass *p, RSMImage *im, int k, VkRenderingAttachmentInfo *a) {
    const uint8_t what = k == RSM_STENCILS ? RSM_STENCIL : RSM_CONTENT;
    static const float magenta[4] = {1, 0, 1, 1};
    VkClearValue *v = &a->clearValue;
    const bool drop = p->load[k] == VK_ATTACHMENT_LOAD_OP_DONT_CARE && rsm_poison();
    a->loadOp = p->load[k];
    a->storeOp = p->store[k];
    if (a->loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && !(im->now.has & what)) {
        a->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        if (k == RSM_DEPTHS)
            v->depthStencil.depth = im->now.gone & what ? 1 : 0;
        if (im->now.gone & what)
            rsm_missed(im);
    } else if (a->loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR || drop) {
        a->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        if (k == RSM_COLORS)
            memcpy(v->color.float32, drop ? magenta : p->clear_color, sizeof magenta);
        else if (k == RSM_DEPTHS)
            v->depthStencil.depth = drop ? 0.5f : p->clear_depth;
        else
            v->depthStencil.stencil = drop ? 0x55 : p->clear_stencil;
    }
}

// After a pass, or in place of one there is nothing left of: what is still there of an image. WRITTEN: the pass stored it.
static void rsm_left(RSMImage *im, int k, bool written, bool dropped) {
    const uint8_t what = k == RSM_STENCILS ? RSM_STENCIL : RSM_CONTENT;
    if (dropped) {
        im->now.gone |= written ? what : im->now.has & what;
        im->now.has &= (uint8_t)~what;
    } else if (written) {
        im->now.has |= what;
        im->now.gone &= (uint8_t)~what;
    }
}

static const VkPipelineStageFlags2 kDepthStages =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
static const VkAccessFlags2 kDepthAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                           VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                            kColorAccess =
                                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;

// RS_VK_POISON: what is dropped of an image is painted, so that whoever needs it after all is seen to
static void rsm_paint(rsm_barriers *b, RSMImage *im, VkImageView view, int w, int h, int k) {
    VkRenderingAttachmentInfo a = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view,
                                   .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
    if (k == RSM_COLORS) {
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.clearValue.color = (VkClearColorValue){.float32 = {1, 0, 1, 1}};
        rsm_want(b, im, a.imageLayout, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, kColorAccess);
    } else {
        a.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        a.clearValue.depthStencil = (VkClearDepthStencilValue){0.5f, 0x55};
        rsm_want(b, im, a.imageLayout, kDepthStages, kDepthAccess);
    }
    rsm_barriers_go(b);
    VkRenderingInfo r = {VK_STRUCTURE_TYPE_RENDERING_INFO,
                         .renderArea = {{0, 0}, {(uint32_t)w, (uint32_t)h}},
                         .layerCount = 1,
                         .colorAttachmentCount = k == RSM_COLORS,
                         .pColorAttachments = &a,
                         .pDepthAttachment = k == RSM_DEPTHS ? &a : NULL,
                         .pStencilAttachment = k == RSM_STENCILS ? &a : NULL};
    vk.vkCmdBeginRendering(b->cb, &r);
    vk.vkCmdEndRendering(b->cb);
}

// RS_VK_POISON: a depth buffer no draw of the pass is to use is another one in its place, painted
static bool rsm_stand_in(const RSMContext *ctx, rsm_barriers *b, const RSMImage *of, VkRenderingAttachmentInfo *d,
                         VkRenderingAttachmentInfo *st) {
    RSMImage *im = rsm_hand_spare(ctx, of);
    if (!im)
        return false;
    rsm_want(b, im, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, kDepthStages, kDepthAccess);
    d->imageView = st->imageView = im->views[0].view;
    d->loadOp = st->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    d->storeOp = st->storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    d->clearValue.depthStencil = st->clearValue.depthStencil = (VkClearDepthStencilValue){0.5f, 0x55};
    return true;
}

// And one of the two alone has no stand-in: so nobody's state may ask for it
static void rsm_leaves(const rsm_pass *p, uint64_t ds) {
    const bool depth = p->load[RSM_DEPTHS] == VK_ATTACHMENT_LOAD_OP_NONE_EXT,
               stencil = p->load[RSM_STENCILS] == VK_ATTACHMENT_LOAD_OP_NONE_EXT;
    if ((depth && ((ds & 7) != VK_COMPARE_OP_ALWAYS || ds >> 3 & 1)) || (stencil && ds >> 4 & 1))
        rsm_log("RS_VK_POISON: a draw uses the %s of a pass that leaves it alone",
                stencil && ds >> 4 & 1 ? "stencil" : "depth");
}

static void rsm_after_pass(rsm_barriers *b, const rsm_pass *p) {
    for (int k = 0; k < 3; k++) {
        RSMImage *im = k == RSM_COLORS ? p->color : p->depth, *ms = k == RSM_COLORS ? p->color_ms : p->depth_ms;
        if (!im || (k == RSM_DEPTHS && !(im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)) ||
            (k == RSM_STENCILS && !(im->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)))
            continue;
        const bool stored = !p->gone && p->store[k] == VK_ATTACHMENT_STORE_OP_STORE,
                   resolved = !p->gone && ms && p->resolve[k != RSM_COLORS];
        VkImageView view = k == RSM_COLORS ? p->color_view : p->depth_view,
                    ms_view = k == RSM_COLORS ? p->color_ms_view : p->depth_ms_view;
        const bool drop = p->drop >> k & 1, drop_im = ms && p->drop >> (3 + k) & 1;
        rsm_left(ms ? ms : im, k, stored, drop);
        if (ms)
            rsm_left(im, k, resolved, drop_im);
        if (!rsm_poison())
            continue;
        if (drop)
            rsm_paint(b, ms ? ms : im, ms ? ms_view : view, p->w, p->h, k);
        if (drop_im)
            rsm_paint(b, im, view, p->w, p->h, k);
    }
}

static void rsm_do_pass(RSMContext *ctx, rsm_barriers *b, rsm_state *s, const rsm_list *l, const rsm_pass *p) {
    for (uint32_t i = 0; i < p->n_sampled; i++) {
        RSMImage *im = l->sampled.v[p->sampled + i];
        if (im->now.gone)
            rsm_missed(im);
        rsm_look(b, im);
        rsm_want(b, im, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    VkRenderingAttachmentInfo c = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, d = c, st = c;
    const VkImageLayout col = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        dep = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const VkPipelineStageFlags2 cs = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (p->color) {
        c.imageView = p->color_view;
        c.imageLayout = col;
        if (p->color_ms) {
            c.imageView = p->color_ms_view;
            rsm_want(b, p->color_ms, col, cs, kColorAccess);
        }
        if (p->color_ms && p->resolve[0]) {
            c.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            c.resolveImageView = p->color_view;
            c.resolveImageLayout = col;
        }
        rsm_ops(p, p->color_ms ? p->color_ms : p->color, RSM_COLORS, &c);
        if (!p->color_ms || p->resolve[0])
            rsm_want(b, p->color, col, cs, kColorAccess);
    }
    bool stencil = p->depth && p->depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT;
    if (p->depth) {
        const bool unused = p->load[RSM_DEPTHS] == VK_ATTACHMENT_LOAD_OP_NONE_EXT &&
                            (!stencil || p->load[RSM_STENCILS] == VK_ATTACHMENT_LOAD_OP_NONE_EXT);
        VkPipelineStageFlags2 ds = kDepthStages;
        VkAccessFlags2 da = kDepthAccess;
        RSMImage *im = p->depth_ms ? p->depth_ms : p->depth;
        d.imageView = p->depth_ms ? p->depth_ms_view : p->depth_view;
        d.imageLayout = dep;
        if (p->depth_ms && p->resolve[1]) {
            // (resolved in the colours' stage and with their accesses, whatever it is: Vulkan's rule)
            ds |= cs;
            da |= kColorAccess;
            d.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
            d.resolveImageView = p->depth_view;
            d.resolveImageLayout = dep;
            rsm_want(b, p->depth, dep, ds, da);
        }
        st = d;
        if (!unused || !rsm_poison() || !rsm_stand_in(ctx, b, im, &d, &st)) {
            rsm_ops(p, im, RSM_DEPTHS, &d);
            if (stencil)
                rsm_ops(p, im, RSM_STENCILS, &st);
            if (!unused || im->now.layout != dep)  // (nobody touches it: nothing to wait for)
                rsm_want(b, im, dep, ds, da);
        }
    }
    rsm_barriers_go(b);
    VkRenderingInfo r = {VK_STRUCTURE_TYPE_RENDERING_INFO,
                         .renderArea = {{0, 0}, {(uint32_t)p->w, (uint32_t)p->h}},
                         .layerCount = 1,
                         .colorAttachmentCount = p->color ? 1 : 0,
                         .pColorAttachments = &c,
                         .pDepthAttachment = p->depth && p->depth->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? &d : NULL,
                         .pStencilAttachment = stencil ? &st : NULL};
    rsm_times_begin(ctx, b->cb, p, r.colorAttachmentCount ? &c : NULL, r.pDepthAttachment, r.pStencilAttachment);
    vk.vkCmdBeginRendering(b->cb, &r);
    for (uint32_t i = 0; i < p->count; i++) {
        const rsm_entry *e = &l->entries.v[p->first + i];
        if (rsm_poison() && e->kind != RSM_E_CLEAR)
            rsm_leaves(p, e->kind == RSM_E_DRAW ? l->dyns.v[e->d.dyn].ds : e->c.ds);
        if (e->kind == RSM_E_DRAW)
            rsm_do_draw(ctx, s, l, e);
        else
            rsm_do_clear(ctx, s, p, e);
    }
    vk.vkCmdEndRendering(b->cb);
    rsm_times_end(ctx, b->cb);
}

// --- A list ----------------------------------------------------------------------------------------------
static void rsm_do_list(RSMContext *ctx, rsm_slot *slot) {
    const rsm_list *l = &slot->list;
    vk.vkResetCommandPool(rsv.dev, slot->pool, 0);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                   .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    vk.vkBeginCommandBuffer(slot->cb, &bi);
    rsm_times_list(ctx, (int)(slot - ctx->slots), slot->cb, l);
    rsm_rules(&slot->list);
    rsm_barriers b = {.cb = slot->cb};
    rsm_state s = {.cb = slot->cb, .layout = -1};
    rsm_do_front(&b, l);
    for (uint32_t i = 0; i < l->steps.n; i++) {
        const rsm_step *st = &l->steps.v[i];
        if (st->pass) {
            const rsm_pass *p = &l->passes.v[st->at];
            if (!p->gone)
                rsm_do_pass(ctx, &b, &s, l, p);
            if (!p->joined)
                rsm_after_pass(&b, p);
            continue;
        }
        const rsm_copy *c = &l->copies.v[st->at];
        if (c->src) {
            rsm_look(&b, c->src);
            rsm_want_transfer(&b, c->src, false);
        }
        if (c->dst)
            rsm_want_copy(&b, c);
        rsm_barriers_go(&b);
        rsm_do_copy(b.cb, c);
        if (c->kind == RSM_C_READ) {
            b.has_mem = true;
            b.mem = (VkMemoryBarrier2){VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                                       .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                       .dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT,
                                       .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT};
        }
    }
    rsm_barriers_go(&b);
    VkResult r = vk.vkEndCommandBuffer(slot->cb);  // (whatever went wrong since its beginning)
    if (r)
        rsm_stop("the graphics card's driver has no memory left for a frame's commands (%d)", r);
    rsm_ring_flush(slot);
    VkCommandBufferSubmitInfo ci = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = slot->cb};
    VkSemaphoreSubmitInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = ctx->timeline,
                                .value = slot->serial, .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT};
    VkSubmitInfo2 su = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = &ci,
                        .signalSemaphoreInfoCount = 1, .pSignalSemaphoreInfos = &si};
    rsm_submit(&su);
}

void rsm_image_to(VkCommandBuffer cb, RSMImage *im, VkImageLayout layout, VkPipelineStageFlags2 stage,
                  VkAccessFlags2 access) {
    rsm_barriers b = {.cb = cb};
    if (!(access & kWrites))
        rsm_look(&b, im);
    rsm_want(&b, im, layout, stage, access);
    rsm_barriers_go(&b);
}

void rsm_submit(const VkSubmitInfo2 *si) {
    pthread_mutex_lock(&rsv.queue_mu);
    VkResult r = vk.vkQueueSubmit2(rsv.queue, 1, si, VK_NULL_HANDLE);
    pthread_mutex_unlock(&rsv.queue_mu);
    if (r)
        rsm_stop(r == VK_ERROR_DEVICE_LOST ? "the graphics card was lost" : "the graphics card takes no more work (%d)",
                 r);
}

// --- The thread -------------------------------------------------------------------------------------------
enum { RSM_HANDED = 16 };  // (the game's thread is RSM_FRAMES_IN_FLIGHT lists ahead at most, each with a job or two)
typedef struct {
    rsm_slot *slot;  // a list, or else a job
    rsm_job fn;
    void *arg;
} rsm_handed;
struct rsm_hand {
    pthread_t thread;
    bool on;  // else all is done where it is handed over
    pthread_mutex_t mu;
    pthread_cond_t more, less;
    rsm_handed q[RSM_HANDED];
    unsigned put, done;  // so many handed over, so many done
    bool quit;
    _Atomic uint64_t submitted;  // the serial of the last list that is with the GPU
    RSMImage *spare[8];          // RS_VK_POISON's (rsm_stand_in)
};

static RSMImage *rsm_hand_spare(const RSMContext *ctx, const RSMImage *of) {
    RSMImage **s = ctx->hand->spare;
    for (int i = 0; i < 8; i++) {
        if (!s[i])
            s[i] = rsm_image_spare(of);
        if (!s[i] || (s[i]->w == of->w && s[i]->h == of->h && s[i]->fmt == of->fmt && s[i]->samples == of->samples))
            return s[i];
    }
    return NULL;
}

static void rsm_do_handed(RSMContext *ctx, const rsm_handed *w) {
    if (!w->slot) {
        w->fn(ctx, w->arg);
        return;
    }
    uint64_t serial = w->slot->serial;
    rsm_do_list(ctx, w->slot);
    atomic_store_explicit(&ctx->hand->submitted, serial, memory_order_release);  // (the slot isn't touched any more)
}

static void *rsm_hand_main(void *arg) {
    RSMContext *ctx = arg;
    struct rsm_hand *h = ctx->hand;
    pthread_setname_np(pthread_self(), "rs.vk.lists");
    pthread_mutex_lock(&h->mu);
    for (;;) {
        while (h->put == h->done && !h->quit)
            pthread_cond_wait(&h->more, &h->mu);
        if (h->put == h->done)
            break;
        rsm_handed w = h->q[h->done % RSM_HANDED];
        pthread_mutex_unlock(&h->mu);
        rsm_do_handed(ctx, &w);
        rsm_end_after_me();
        pthread_mutex_lock(&h->mu);
        h->done++;
        pthread_cond_broadcast(&h->less);
    }
    pthread_mutex_unlock(&h->mu);
    return NULL;
}

static void rsm_hand_over(RSMContext *ctx, rsm_handed w) {
    struct rsm_hand *h = ctx->hand;
    if (!h->on) {
        rsm_do_handed(ctx, &w);
        return;
    }
    pthread_mutex_lock(&h->mu);
    while (h->put - h->done == RSM_HANDED)
        pthread_cond_wait(&h->less, &h->mu);
    h->q[h->put++ % RSM_HANDED] = w;
    pthread_cond_signal(&h->more);
    pthread_mutex_unlock(&h->mu);
}
void rsm_hand_list(RSMContext *ctx, rsm_slot *slot) { rsm_hand_over(ctx, (rsm_handed){.slot = slot}); }
void rsm_hand_job(RSMContext *ctx, rsm_job fn, void *arg) { rsm_hand_over(ctx, (rsm_handed){.fn = fn, .arg = arg}); }

bool rsm_hand_wait(RSMContext *ctx, double most) {
    struct rsm_hand *h = ctx->hand;
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += most > 0 ? (time_t)most : 1000000;
    pthread_mutex_lock(&h->mu);
    unsigned all = h->put;
    while ((int)(all - h->done) > 0)
        if (pthread_cond_clockwait(&h->less, &h->mu, CLOCK_MONOTONIC, &until))
            break;
    bool done = (int)(all - h->done) <= 0;
    pthread_mutex_unlock(&h->mu);
    return done;
}

uint64_t rsm_hand_last(RSMContext *ctx) { return atomic_load_explicit(&ctx->hand->submitted, memory_order_acquire); }

void rsm_hand_submitted(RSMContext *ctx, uint64_t serial) {
    struct rsm_hand *h = ctx->hand;
    if (rsm_hand_last(ctx) >= serial)
        return;
    pthread_mutex_lock(&h->mu);
    while (rsm_hand_last(ctx) < serial)
        pthread_cond_wait(&h->less, &h->mu);
    pthread_mutex_unlock(&h->mu);
}

bool rsm_hand_open(RSMContext *ctx) {
    struct rsm_hand *h = ctx->hand = calloc(1, sizeof *h);
    if (!h)
        return false;
    pthread_mutex_init(&h->mu, NULL);
    pthread_cond_init(&h->more, NULL);
    pthread_cond_init(&h->less, NULL);
    const char *e = getenv("RS_VK_ONE_THREAD");
    if (e && *e && *e != '0')
        return true;
    h->on = rsm_start_thread(&h->thread, rsm_hand_main, ctx, false);
    return true;
}

void rsm_hand_close(RSMContext *ctx) {
    struct rsm_hand *h = ctx->hand;
    if (!h)
        return;
    if (h->on) {
        pthread_mutex_lock(&h->mu);
        h->quit = true;
        pthread_cond_signal(&h->more);
        pthread_mutex_unlock(&h->mu);
        pthread_join(h->thread, NULL);
    }
    for (int i = 0; i < 8 && h->spare[i]; i++)
        rsm_image_destroy(h->spare[i]);
    pthread_mutex_destroy(&h->mu);
    pthread_cond_destroy(&h->more);
    pthread_cond_destroy(&h->less);
    free(h);
    ctx->hand = NULL;
}
