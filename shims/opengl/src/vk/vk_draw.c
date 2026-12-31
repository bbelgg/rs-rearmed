// Vulkan core: from GL's state to an entry of the list: draws and glClear (metal/mtl_draw.m's counterpart).
#include "vk_internal.h"

#include <stdlib.h>
#include <string.h>

// --- State: rsm_dyn ---------------------------------------------------------------------------
// raster: VkCullModeFlags in bits 0-1, bit 2: the front is clockwise.
// ds: bits 0-2 the depth test's function, 3 depth is written, 4 the stencil test is on; from 5 and from 33 a face's
// stencil: function, fail, depth fail, pass (3 bits each), read and write mask (8 bits each).
static uint64_t rsm_sop(GLenum op) {
    switch (op) {
    case GL_ZERO: return VK_STENCIL_OP_ZERO;
    case GL_REPLACE: return VK_STENCIL_OP_REPLACE;
    case GL_INCR: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case GL_DECR: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case GL_INVERT: return VK_STENCIL_OP_INVERT;
    case GL_INCR_WRAP: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case GL_DECR_WRAP: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    }
    return VK_STENCIL_OP_KEEP;
}

static uint64_t rsm_ds_key(RSMContext *ctx) {
    bool depth = ctx->depth_test && ctx->pass_depth && ctx->pass_depth->aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
    uint64_t key = depth ? (uint64_t)(ctx->depth_func - GL_NEVER) : VK_COMPARE_OP_ALWAYS;
    key |= (uint64_t)(depth && ctx->depth_mask) << 3;
    if (ctx->stencil_test && ctx->pass_has_stencil) {
        key |= 1u << 4;
        for (int f = 0; f < 2; f++) {
            const rsm_stencil_face *s = &ctx->stencil[f];
            uint64_t k = (uint64_t)(s->func - GL_NEVER) | rsm_sop(s->fail) << 3 | rsm_sop(s->zfail) << 6 |
                         rsm_sop(s->zpass) << 9 | (uint64_t)(s->mask & 0xFF) << 12 |
                         (uint64_t)(s->writemask & 0xFF) << 20;
            key |= k << (5 + 28 * f);
        }
    }
    return key;
}

static bool rsm_scissor(RSMContext *ctx, int r[4]) {  // what of the target may be written; false: nothing
    int x0 = 0, y0 = 0, x1 = ctx->pass_w, y1 = ctx->pass_h;
    if (ctx->scissor_test) {
        x0 = ctx->scissor[0] > 0 ? ctx->scissor[0] : 0;
        y0 = ctx->scissor[1] > 0 ? ctx->scissor[1] : 0;
        int64_t sx1 = (int64_t)ctx->scissor[0] + ctx->scissor[2], sy1 = (int64_t)ctx->scissor[1] + ctx->scissor[3];
        x1 = sx1 < x1 ? (int)sx1 : x1;
        y1 = sy1 < y1 ? (int)sy1 : y1;
    }
    r[0] = x0;
    r[1] = y0;
    r[2] = x1 - x0;
    r[3] = y1 - y0;
    return x1 > x0 && y1 > y0;
}

static uint8_t rsm_raster(const RSMContext *ctx) {
    // (an image's rows run from GL's bottom: seen from Vulkan, which counts them from the top, every triangle turns the
    // other way)
    unsigned cull = !ctx->cull || ctx->cull_mode == GL_FRONT_AND_BACK ? VK_CULL_MODE_NONE
                    : ctx->cull_mode == GL_FRONT                      ? VK_CULL_MODE_FRONT_BIT
                                                                      : VK_CULL_MODE_BACK_BIT;
    return (uint8_t)(cull | (ctx->front_face == GL_CCW ? 4u : 0));
}

// The state the next entry draws with, in the list's dyns. false: the draw can touch no pixel.
static bool rsm_apply_dynamic(RSMContext *ctx) {
    if (ctx->dyn_valid && !(ctx->dirty & RSM_DIRTY_DYN))
        return !ctx->skip_raster;
    rsm_dyn d;
    memset(&d, 0, sizeof d);
    ctx->skip_raster = !rsm_scissor(ctx, d.scissor) || ctx->viewport[2] <= 0 || ctx->viewport[3] <= 0;
    for (int i = 0; i < 4; i++)
        d.viewport[i] = (float)ctx->viewport[i];
    d.viewport[4] = ctx->depth_range[0];
    d.viewport[5] = ctx->depth_range[1];
    memcpy(d.blend_color, ctx->blend_color, sizeof d.blend_color);
    for (int f = 0; f < 2; f++) {  // GL clamps the reference to [0, 2^bits - 1]
        GLint r = ctx->stencil[f].ref;
        d.stencil_ref[f] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
    }
    d.raster = rsm_raster(ctx);
    d.ds = rsm_ds_key(ctx);
    ctx->dirty &= ~(unsigned)RSM_DIRTY_DYN;
    rsm_list *l = &ctx->list;
    if (!l->dyns.n || memcmp(&l->dyns.v[l->dyns.n - 1], &d, sizeof d))
        *rsm_push(&l->dyns) = d;
    ctx->cur_dyn = l->dyns.n - 1;
    ctx->dyn_valid = true;
    return !ctx->skip_raster;
}

static rsm_entry *rsm_new_entry(RSMContext *ctx, int kind) {  // of the open pass
    rsm_entry *e = rsm_push(&ctx->list.entries);
    memset(e, 0, sizeof *e);
    e->kind = (uint8_t)kind;
    ctx->list.passes.v[ctx->list.passes.n - 1].count++;
    return e;
}

// --- glClear ---------------------------------------------------------------------------------
static unsigned rsm_color_mask(const RSMContext *ctx) {
    return (ctx->color_mask[0] ? VK_COLOR_COMPONENT_R_BIT : 0u) | (ctx->color_mask[1] ? VK_COLOR_COMPONENT_G_BIT : 0u) |
           (ctx->color_mask[2] ? VK_COLOR_COMPONENT_B_BIT : 0u) | (ctx->color_mask[3] ? VK_COLOR_COMPONENT_A_BIT : 0u);
}

// A clear of part of the target, or of some of its colours, or after a draw of the pass.
static void rsm_clear_part(RSMContext *ctx, unsigned mask) {
    int rect[4];
    if (!rsm_begin_pass(ctx) || !rsm_scissor(ctx, rect))
        return;
    unsigned cm = rsm_color_mask(ctx), rest = mask;
    if (mask & GL_COLOR_BUFFER_BIT && cm != 15) {
        rest &= ~(unsigned)GL_COLOR_BUFFER_BIT;
        VkPipeline pipe = cm ? rsm_clear_pipeline(ctx, cm, VK_COMPARE_OP_ALWAYS) : VK_NULL_HANDLE;
        if (pipe) {
            rsm_entry *e = rsm_new_entry(ctx, RSM_E_CLEAR_QUAD);
            e->c.pipe = pipe;
            e->c.ds = VK_COMPARE_OP_ALWAYS;
            memcpy(e->c.color, ctx->clear_color, sizeof e->c.color);
            memcpy(e->c.rect, rect, sizeof rect);
        }
    }
    if (!ctx->depth_mask)
        rest &= ~(unsigned)GL_DEPTH_BUFFER_BIT;
    // (glClear goes by the front's write mask, whichever way the triangle faces)
    uint64_t bits = ctx->stencil[0].writemask & 0xFF;
    if (rest & GL_STENCIL_BUFFER_BIT && bits != 0xFF) {
        rest &= ~(unsigned)GL_STENCIL_BUFFER_BIT;
        const uint64_t put = VK_COMPARE_OP_ALWAYS | VK_STENCIL_OP_REPLACE << 3 | VK_STENCIL_OP_REPLACE << 6 |
                             VK_STENCIL_OP_REPLACE << 9 | 0xFF << 12 | bits << 20;
        uint64_t ds = VK_COMPARE_OP_ALWAYS | 1u << 4 | put << 5 | put << 33;
        VkPipeline pipe = bits ? rsm_clear_pipeline(ctx, 0, ds) : VK_NULL_HANDLE;
        if (pipe) {
            rsm_entry *e = rsm_new_entry(ctx, RSM_E_CLEAR_QUAD);
            e->c.pipe = pipe;
            e->c.ds = ds;
            e->c.stencil = (uint32_t)ctx->clear_stencil & 0xFF;
            memcpy(e->c.rect, rect, sizeof rect);
        }
    }
    if (!rest)
        return;
    rsm_entry *e = rsm_new_entry(ctx, RSM_E_CLEAR);
    e->c.what = rest;
    memcpy(e->c.color, ctx->clear_color, sizeof e->c.color);
    e->c.depth = (float)ctx->clear_depth;
    e->c.stencil = (uint32_t)ctx->clear_stencil & 0xFF;
    memcpy(e->c.rect, rect, sizeof rect);
}

void rsmtl_glClear(GLbitfield mask) {
    RSM_CTX()
    if (mask & ~(GLbitfield)(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (!ctx->in_pass && ctx->fb_dirty)
        rsm_pass_targets(ctx);
    if (!ctx->pass_color)
        mask &= ~(GLbitfield)GL_COLOR_BUFFER_BIT;
    if (!ctx->pass_depth || !(ctx->pass_depth->aspect & VK_IMAGE_ASPECT_DEPTH_BIT))
        mask &= ~(GLbitfield)GL_DEPTH_BUFFER_BIT;
    if (!ctx->pass_has_stencil)
        mask &= ~(GLbitfield)GL_STENCIL_BUFFER_BIT;
    if (!mask)
        return;
    int r[4];
    bool full = rsm_scissor(ctx, r) && r[2] == ctx->pass_w && r[3] == ctx->pass_h;
    unsigned part = mask;
    if (!ctx->in_pass && full) {
        // Before the first draw of the pass: it begins with them cleared.
        if (mask & GL_COLOR_BUFFER_BIT && rsm_color_mask(ctx) == 15) {
            ctx->pending_clear |= GL_COLOR_BUFFER_BIT;
            memcpy(ctx->pending_color, ctx->clear_color, sizeof ctx->pending_color);
            part &= ~(unsigned)GL_COLOR_BUFFER_BIT;
        }
        if (mask & GL_DEPTH_BUFFER_BIT && ctx->depth_mask) {
            ctx->pending_clear |= GL_DEPTH_BUFFER_BIT;
            ctx->pending_depth = ctx->clear_depth;
        }
        part &= ~(unsigned)GL_DEPTH_BUFFER_BIT;  // (masked: nothing to write)
        if (mask & GL_STENCIL_BUFFER_BIT && (ctx->stencil[0].writemask & 0xFF) == 0xFF) {
            ctx->pending_clear |= GL_STENCIL_BUFFER_BIT;
            ctx->pending_stencil = ctx->clear_stencil;
            part &= ~(unsigned)GL_STENCIL_BUFFER_BIT;
        }
    }
    if (part)
        rsm_clear_part(ctx, part);
}

// --- Pipeline key -------------------------------------------------------------------------------
typedef struct {
    VkPrimitiveTopology topology;
    bool convert;  // needs generated indices (fan, loop, quads, polygon)
    bool tri;
} rsm_prim;

static uint8_t rsm_blend_factor(GLenum f) {
    switch (f) {
    case GL_ZERO: return VK_BLEND_FACTOR_ZERO;
    case GL_ONE: return VK_BLEND_FACTOR_ONE;
    case GL_SRC_COLOR: return VK_BLEND_FACTOR_SRC_COLOR;
    case GL_ONE_MINUS_SRC_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case GL_DST_COLOR: return VK_BLEND_FACTOR_DST_COLOR;
    case GL_ONE_MINUS_DST_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case GL_SRC_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
    case GL_ONE_MINUS_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case GL_DST_ALPHA: return VK_BLEND_FACTOR_DST_ALPHA;
    case GL_ONE_MINUS_DST_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case GL_CONSTANT_COLOR: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case GL_ONE_MINUS_CONSTANT_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case GL_CONSTANT_ALPHA: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case GL_ONE_MINUS_CONSTANT_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    case GL_SRC_ALPHA_SATURATE: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    }
    return VK_BLEND_FACTOR_ONE;
}

static uint8_t rsm_blend_op(GLenum e) {
    switch (e) {
    case GL_FUNC_SUBTRACT: return VK_BLEND_OP_SUBTRACT;
    case GL_FUNC_REVERSE_SUBTRACT: return VK_BLEND_OP_REVERSE_SUBTRACT;
    case GL_MIN: return VK_BLEND_OP_MIN;
    case GL_MAX: return VK_BLEND_OP_MAX;
    }
    return VK_BLEND_OP_ADD;
}

// The attribute that feeds place I of the program, as the draw reads it. false: a constant.
typedef struct {
    const rsm_attrib *a;
    size_t bytes, packed, stride;  // of an element: as it lies there, in a copy, and from one to the next
    uint32_t pad;
    uint8_t fmt;
    bool copy;                     // spread out one by one into the ring
} rsm_input;
static bool rsm_input_of(RSMContext *ctx, const RSMProgram *p, int i, rsm_input *in) {
    const rsm_attrib *a = &ctx->vao->a[p->attrib_index[i]];
    in->a = a;
    in->fmt = a->enabled ? rsm_vfmt(a->size, a->type, a->normalized, &in->bytes, &in->packed, &in->pad) : 0;
    if (!in->fmt || (a->bo ? !a->bo->data : !a->ptr))
        return false;
    in->stride = a->stride ? (size_t)a->stride : in->bytes;
    // Vulkan wants a number at a multiple of its size, and a chip that isn't a PC's means it. The Mac game's menus and
    // texts have vertices of 21 and 17 bytes. And a format of three small numbers, and an attribute that changes only
    // every so many instances, are made here as well.
    in->copy = !a->bo || ((uintptr_t)a->ptr & 3) || (in->stride & 3) || in->pad || a->divisor > 1;
    return true;
}

static bool rsm_lines(const RSMContext *ctx, const rsm_prim *pr) {
    return pr->tri && ctx->polygon_mode[0] != GL_FILL && rsv.lines;
}

static void rsm_build_pkey(RSMContext *ctx, const RSMProgram *p, const rsm_prim *pr, rsm_pkey *k) {
    memset(k, 0, sizeof *k);
    k->vs = p->vs->uid;
    k->fs = p->fs->uid;
    for (int i = 0; i < p->n_attribs; i++) {
        rsm_input in;
        size_t dummy;
        uint32_t pad;
        if (!rsm_input_of(ctx, p, i, &in)) {
            k->fmt[i] =
                rsm_vfmt(4, GL_FLOAT, false, &dummy, &dummy, &pad);  // (a stride of 0: the same for every vertex)
            continue;
        }
        k->fmt[i] = in.fmt;
        k->stride[i] = (uint16_t)(in.copy ? in.packed : in.stride);
        k->instanced |= (uint16_t)((in.a->divisor != 0) << i);
    }
    k->topology = (uint8_t)pr->topology;
    k->lines = rsm_lines(ctx, pr);
    k->n_tex = (uint8_t)p->n_tex;
    k->color_fmt = ctx->pass_color_fmt;
    k->depth_fmt = ctx->pass_depth_fmt;
    k->samples = (uint8_t)ctx->pass_samples;
    k->cut = ctx->pass_cut;
    k->color_mask = (uint8_t)rsm_color_mask(ctx);
    k->alpha_func = ctx->alpha_test ? (uint8_t)(ctx->alpha_func - GL_NEVER) : 7;
    if (ctx->blend && ctx->pass_color &&
        (ctx->pass_color_fmt == VK_FORMAT_R8G8B8A8_UNORM || ctx->pass_color_fmt == VK_FORMAT_B8G8R8A8_UNORM ||
         rsv_format_can(ctx->pass_color_fmt, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT))) {
        k->blend = 1;
        k->src_rgb = rsm_blend_factor(ctx->blend_src_rgb);
        k->dst_rgb = rsm_blend_factor(ctx->blend_dst_rgb);
        k->src_a = rsm_blend_factor(ctx->blend_src_a);
        k->dst_a = rsm_blend_factor(ctx->blend_dst_a);
        k->eq_rgb = rsm_blend_op(ctx->blend_eq_rgb);
        k->eq_a = rsm_blend_op(ctx->blend_eq_a);
    }
    if (!rsv.eds) {
        k->raster = rsm_raster(ctx);
        k->ds = rsm_ds_key(ctx);
    }
}

// --- Draws ----------------------------------------------------------------------------------
static bool rsm_primitive(GLenum mode, rsm_prim *p) {
    p->convert = false;
    p->tri = true;
    switch (mode) {
    case GL_POINTS: p->topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; p->tri = false; return true;
    case GL_LINES: p->topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; p->tri = false; return true;
    case GL_LINE_STRIP: p->topology = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; p->tri = false; return true;
    case GL_LINE_LOOP: p->topology = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; p->tri = false; p->convert = true; return true;
    case GL_TRIANGLES: p->topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return true;
    case GL_TRIANGLE_STRIP: case GL_QUAD_STRIP: p->topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; return true;
    case GL_TRIANGLE_FAN: case GL_QUADS: case GL_POLYGON:
        p->topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; p->convert = true; return true;
    }
    return false;
}

static inline uint32_t rsm_index(const void *src, GLenum type, size_t i) {
    switch (type) {
    case GL_UNSIGNED_BYTE: return ((const uint8_t *)src)[i];
    case GL_UNSIGNED_SHORT: return ((const uint16_t *)src)[i];
    default: return ((const uint32_t *)src)[i];
    }
}

static size_t rsm_index_size(GLenum type) { return type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4; }

typedef struct {
    VkBuffer buf;
    VkDeviceSize off;
    VkIndexType type;
    uint32_t count;
} rsm_indices;

// Lines and triangles in place of a loop, a fan, quads or a polygon, with 32-bit indices. false: nothing to draw.
static bool rsm_convert(RSMContext *ctx, GLenum mode, GLint first, size_t n, GLenum itype, const void *isrc,
                        rsm_indices *out) {
    size_t most = mode == GL_LINE_LOOP ? n + 1 : mode == GL_QUADS ? n / 4 * 6 : n >= 3 ? (n - 2) * 3 : 0, o = 0;
    if (!most)
        return false;
    uint32_t *d = rsm_transient(ctx, most * 4, 4, &out->buf, &out->off);
#define IDX(k) (isrc ? rsm_index(isrc, itype, (k)) : (uint32_t)first + (uint32_t)(k))
    if (mode == GL_LINE_LOOP) {
        for (size_t k = 0; k < n; k++)
            d[o++] = IDX(k);
        d[o++] = IDX(0);
    } else if (mode == GL_QUADS) {
        for (size_t q = 0; q + 3 < n; q += 4) {
            uint32_t a = IDX(q), b = IDX(q + 1), c = IDX(q + 2), e = IDX(q + 3);
            uint32_t two[6] = {a, b, c, a, c, e};
            memcpy(d + o, two, sizeof two);
            o += 6;
        }
    } else {
        for (size_t k = 1; k + 1 < n; k++) {
            uint32_t one[3] = {IDX(0), IDX(k), IDX(k + 1)};
            memcpy(d + o, one, sizeof one);
            o += 3;
        }
    }
#undef IDX
    out->type = VK_INDEX_TYPE_UINT32;
    out->count = (uint32_t)o;
    return true;
}

// The buffers behind the program's inputs, for vertices LO to HI and INSTANCES. *base: the vertex every binding begins
// at.
static bool rsm_streams(RSMContext *ctx, const RSMProgram *p, uint32_t lo, uint32_t hi, uint32_t instances,
                        rsm_bind *bind, uint32_t *base) {
    struct {
        RSMBuffer *b;
        size_t lo, hi;
        VkBuffer buf;
        VkDeviceSize off;
    } part[RSM_MAX_ATTRIBS];
    int n_part = 0, which[RSM_MAX_ATTRIBS];
    size_t at[RSM_MAX_ATTRIBS], per_vertex[RSM_MAX_ATTRIBS];
    bool all_gpu = true;
    for (int i = 0; i < p->n_attribs; i++) {
        rsm_input in;
        which[i] = -1;
        per_vertex[i] = 0;
        if (!rsm_input_of(ctx, p, i, &in)) {
            memcpy(rsm_transient(ctx, 16, 16, &bind[i].buf, &bind[i].off), ctx->vattr[p->attrib_index[i]], 16);
            continue;
        }
        const rsm_attrib *a = in.a;
        uint32_t from = a->divisor ? 0 : lo;
        size_t n = a->divisor ? (instances + a->divisor - 1) / a->divisor : (size_t)hi - lo + 1;
        size_t start = (a->bo ? (size_t)a->ptr : 0) + (size_t)from * in.stride,
               end = start + (n - 1) * in.stride + in.bytes;
        if (n * in.stride > 256u << 20)
            return false;  // (indices that are no indices)
        if (!in.copy) {
            // Attributes of one vertex are one part of their buffer
            at[i] = start;
            per_vertex[i] = a->divisor ? 0 : in.stride;
            int k = 0;
            while (k < n_part &&
                   !(part[k].b == a->bo && start <= part[k].hi + in.stride && part[k].lo <= end + in.stride))
                k++;
            if (k == n_part) {
                part[n_part].b = a->bo;
                part[n_part].lo = start;
                part[n_part++].hi = end;
            } else {
                part[k].lo = start < part[k].lo ? start : part[k].lo;
                part[k].hi = end > part[k].hi ? end : part[k].hi;
            }
            which[i] = k;
            continue;
        }
        all_gpu &= a->divisor != 0;
        size_t count = a->divisor > 1 ? instances : n;
        uint8_t *d = rsm_transient(ctx, count * in.packed, 4, &bind[i].buf, &bind[i].off);
        const uint8_t *src = a->bo ? a->bo->data : a->ptr;
        size_t size = a->bo ? a->bo->size : SIZE_MAX;
        for (size_t v = 0; v < count; v++, d += in.packed) {
            size_t o = start + (a->divisor > 1 ? v / a->divisor : v) * in.stride;
            uint32_t four[4] = {0};
            if (o + in.bytes <= size)
                memcpy(four, src + o, in.bytes);
            if (in.pad)
                memcpy((uint8_t *)four + in.bytes, &in.pad, in.bytes / 3);
            memcpy(d, four, in.packed);
        }
    }
    for (int k = 0; k < n_part; k++) {
        rsm_buffer_part(ctx, part[k].b, part[k].lo, part[k].hi, &part[k].buf, &part[k].off);
        all_gpu &= part[k].buf == part[k].b->gpu;
    }
    *base = all_gpu ? 0 : lo;
    for (int i = 0; i < p->n_attribs; i++)
        if (which[i] >= 0) {
            bind[i].buf = part[which[i]].buf;
            bind[i].off =
                part[which[i]].off + (at[i] - part[which[i]].lo) - (all_gpu ? (VkDeviceSize)lo * per_vertex[i] : 0);
        }
    return true;
}

// The program's two uniform blocks, in the ring: once for as long as they stay as they are.
void rsm_blocks(RSMContext *ctx, RSMProgram *p) {
    bool all = p->block_serial != ctx->serial;
    if (!all && !p->vs_dirty && !p->fs_dirty)
        return;
    const uint8_t *block[2] = {p->vs_block, p->fs_block};
    int size[2] = {p->vs_size, p->fs_size};
    bool dirty[2] = {all || p->vs_dirty, all || p->fs_dirty};
    if (dirty[0] != dirty[1]) {  // one of them, if there is room where the other is
        rsm_chunk *c;
        uint32_t off;
        int st = dirty[1];
        void *d = rsm_transient_block(ctx, (size_t)(size[st] ? size[st] : 16), &c, &off);
        memcpy(d, block[st], (size_t)size[st]);
        dirty[!st] = c != p->block_chunk;
        p->block_chunk = c;
        p->block_off[st] = off;
        dirty[st] = false;
        if (dirty[!st])
            dirty[st] = true;
    }
    if (dirty[0] || dirty[1]) {
        size_t align = (size_t)rsv.props.limits.minUniformBufferOffsetAlignment;
        size_t second = ((size_t)size[0] + align - 1) & ~(align - 1);
        uint8_t *d = rsm_transient_block(ctx, second + (size_t)size[1] + 16, &p->block_chunk, &p->block_off[0]);
        memcpy(d, block[0], (size_t)size[0]);
        memcpy(d + second, block[1], (size_t)size[1]);
        p->block_off[1] = p->block_off[0] + (uint32_t)second;
    }
    p->block_serial = ctx->serial;
    p->vs_dirty = p->fs_dirty = false;
}

// --- Textures of a draw -----------------------------------------------------------------------
static RSMImage *rsm_dummy(RSMContext *ctx, bool cube) {
    RSMImage **im = cube ? &ctx->dummy_cube : &ctx->dummy_tex;
    if (*im)
        return *im;
    if (!(*im = rsm_image_new(ctx, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, cube)))
        rsm_stop("the graphics card has no memory left for a single pixel");
    static const uint8_t black[4] = {0, 0, 0, 255};  // an incomplete GL texture samples (0,0,0,1)
    for (int s = 0; s < (*im)->slices; s++) {
        VkBuffer b;
        VkDeviceSize off;
        memcpy(rsm_transient(ctx, 4, 4, &b, &off), black, 4);
        rsm_upload(ctx, *im, 0, s, 0, 0, 1, 1, b, off, 4);
    }
    return *im;
}

// A draw that samples the texture it draws into (the tuner blurs its peg's glow so) samples a copy of it as it is by
// then: a chip that draws in tiles has this pass' pixels in the tile alone. metal/mtl_draw.m says more.
static bool rsm_own_target_copy(RSMContext *ctx) {
    RSMImage *src = ctx->pass_color, *c = ctx->own_copy;
    if (!c || c->w != src->w || c->h != src->h || c->fmt != src->fmt) {
        rsm_image_release(ctx, c);
        c = ctx->own_copy = rsm_image_new(ctx, src->fmt, src->w, src->h, 1, false);
        if (!c)
            return false;
    }
    rsm_end_pass(ctx);  // (and a clear still to come is done)
    rsm_copy k = {
        .kind = RSM_C_IMAGE, .src = src, .dst = c, .aspect = VK_IMAGE_ASPECT_COLOR_BIT, .w = src->w, .h = src->h};
    rsm_add_copy(ctx, &k);
    ctx->own_for = src;
    return true;
}

// The set of the draw's textures. AGAIN: a copy of its target had to be made first, which ended the pass, and the draw
// starts anew. HIDDEN: a mod doesn't want it drawn
enum { RSM_T_SET, RSM_T_AGAIN, RSM_T_HIDDEN };
static int rsm_textures(RSMContext *ctx, const RSMProgram *p, VkDescriptorSet *set) {
    uint32_t key[2 * RSM_MAX_UNITS];
    VkDescriptorImageInfo info[RSM_MAX_UNITS];
    for (int i = 0; i < p->n_tex; i++) {
        int unit = p->int_values[p->tex_loc[i]];
        bool cube = p->tex_cube[i];
        RSMTexture *t = unit < 0 || unit >= RSM_MAX_UNITS
                            ? NULL
                            : rsm_get(&ctx->textures, cube ? ctx->texcube[unit] : ctx->tex2d[unit]);
        RSMImage *im = t ? t->img : NULL, *cut = NULL;
        rsm_sampler of_cut;
        if (ctx->hdr && !cube && (cut = rsm_hdr_instead(ctx, unit, &of_cut)))
            im = cut;
        if (im && im == ctx->pass_color) {
            if (cube || t->levels > 1 || ctx->pass_color_level || ctx->pass_color_slice) {
                static int told;
                if (!told++)
                    rsm_log("a draw samples another level of the texture it draws into: not yet, it samples black");
                im = NULL;
            } else if (ctx->own_for == im) {
                im = ctx->own_copy;
            } else if (rsm_own_target_copy(ctx)) {
                return RSM_T_AGAIN;
            } else {
                im = NULL;
            }
        } else if (im && im == ctx->pass_depth) {
            im = NULL;
        }
        int swz = t && t->img ? t->swz : RSM_SWZ_NONE;
        if (t && t->rule) {
            bool hide = false;
            RSMImage *instead = rsm_rule_image(ctx, t->rule, &hide);
            if (hide)
                return RSM_T_HIDDEN;
            if (instead) {
                im = instead;
                swz = RSM_SWZ_NONE;
            }
        }
        if (!im)
            im = rsm_dummy(ctx, cube);
        if (t && t->img && (!t->sampler.smp || t->sampler_gen != rsm_aniso_gen()))
            rsm_texture_sampler(ctx, t);
        const rsm_view *v = rsm_image_sampled(ctx, im, swz);
        rsm_sampler s = cut ? of_cut : t && t->img ? t->sampler : ctx->dummy_smp;
        if (!s.smp) {
            RSMTexture none = {.p = {GL_NEAREST, GL_NEAREST, GL_REPEAT, GL_REPEAT, GL_REPEAT, GL_NONE, GL_LEQUAL, 1,
                                     -1000, 1000, 0, 0, 0}};
            rsm_texture_sampler(ctx, &none);
            s = ctx->dummy_smp = none.sampler;
        }
        key[2 * i] = v->uid;
        key[2 * i + 1] = s.uid;
        info[i] = (VkDescriptorImageInfo){s.smp, v->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        rsm_use_sampled(ctx, im);
    }
    if (!ctx->cur_set || ctx->set_n != p->n_tex || memcmp(ctx->set_key, key, (size_t)p->n_tex * 8)) {
        ctx->cur_set = rsm_texture_set(ctx, key, info, p->n_tex);
        ctx->set_n = p->n_tex;
        memcpy(ctx->set_key, key, (size_t)p->n_tex * 8);
    }
    *set = ctx->cur_set;
    return RSM_T_SET;
}

// The pass' first draw is about to be put in: does it write every pixel, whatever was there?
static bool rsm_first_covers(RSMContext *ctx, RSMProgram *p, const rsm_prim *pr, GLenum mode, GLint first,
                             GLsizei count, GLenum itype, const void *isrc) {
    const rsm_pkey *k = &ctx->cur_pkey;
    const rsm_dyn *d = &ctx->list.dyns.v[ctx->cur_dyn];
    if (count < 3 || count > 6 || !pr->tri || !ctx->pass_color || k->color_mask != 15 || k->alpha_func != 7 ||
        k->lines || p->fs->refl->discards || (d->ds & 7) != VK_COMPARE_OP_ALWAYS || d->ds >> 4 & 1 || d->scissor[0] ||
        d->scissor[1] || d->scissor[2] != ctx->pass_w || d->scissor[3] != ctx->pass_h || d->viewport[0] != 0 ||
        d->viewport[1] != 0 || ctx->viewport[2] != ctx->pass_w || ctx->viewport[3] != ctx->pass_h ||
        (k->blend && !(k->src_rgb == VK_BLEND_FACTOR_ONE && k->src_a == VK_BLEND_FACTOR_ONE && !k->dst_rgb &&
                       !k->dst_a && !k->eq_rgb && !k->eq_a)))
        return false;
    uint32_t index[6];
    for (GLsizei i = 0; i < count; i++)
        index[i] = isrc ? rsm_index(isrc, itype, (size_t)i) : (uint32_t)first + (uint32_t)i;
    return rsm_covers(ctx, p, mode, index, count);
}

// The pipeline: the last draw's, unless something its key is made of has changed since.
static bool rsm_draw_pipeline(RSMContext *ctx, RSMProgram *p, const rsm_prim *pr) {
    const unsigned key_bits = RSM_DIRTY_PIPELINE | RSM_DIRTY_VERTEX;
    if (ctx->cur_pkey_valid && ctx->cur_prog_uid == p->uid && !(ctx->dirty & key_bits) && rsv.eds &&
        ctx->cur_pkey.topology == pr->topology && ctx->cur_pkey.color_fmt == (uint32_t)ctx->pass_color_fmt &&
        ctx->cur_pkey.depth_fmt == (uint32_t)ctx->pass_depth_fmt && ctx->cur_pkey.lines == rsm_lines(ctx, pr) &&
        ctx->cur_pkey.samples == ctx->pass_samples && ctx->cur_pkey.cut == ctx->pass_cut)
        return true;
    rsm_pkey k;
    rsm_build_pkey(ctx, p, pr, &k);
    if (!ctx->cur_pkey_valid || memcmp(&k, &ctx->cur_pkey, sizeof k)) {
        ctx->cur_pkey_valid = false;
        ctx->cur_pipeline = rsm_pipeline(ctx, p, &k);
        if (!ctx->cur_pipeline)
            return false;
        ctx->cur_pkey = k;
        ctx->cur_pkey_valid = true;
    }
    ctx->cur_prog_uid = p->uid;
    ctx->dirty &= ~key_bits;
    return true;
}

static void rsm_draw_now(RSMContext *ctx, GLenum mode, GLint first, GLsizei count, GLenum itype, const void *indices,
                         GLsizei instances, bool indexed) {
    rsm_prim pr;
    if (!rsm_primitive(mode, &pr) ||
        (indexed && itype != GL_UNSIGNED_BYTE && itype != GL_UNSIGNED_SHORT && itype != GL_UNSIGNED_INT)) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (count < 0 || instances < 0 || first < 0) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    RSMProgram *p = ctx->prog;
    if (!count || !instances || !p || !p->linked)
        return;
    if (mode == GL_QUAD_STRIP)
        count &= ~1;
    if (pr.tri && ctx->cull && ctx->cull_mode == GL_FRONT_AND_BACK)
        return;
    // Indices, and the vertices they are of.
    const uint8_t *isrc = NULL;
    RSMBuffer *eb = indexed ? ctx->vao->element_obj : NULL;
    size_t is = rsm_index_size(itype);
    uint32_t vmin = (uint32_t)first, vmax = (uint32_t)first + (uint32_t)count - 1;
    if (indexed) {
        if (eb && (!eb->data || (size_t)indices + (size_t)count * is > eb->size)) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
        if (!eb && !indices)
            return;
        isrc = eb ? eb->data + (size_t)indices : indices;
        rsm_buffer_range(eb, isrc, (size_t)indices, (uint32_t)count, itype, &vmin, &vmax);
    }
    if (!rsm_begin_pass(ctx) || !rsm_apply_dynamic(ctx))
        return;
    // (first: a copy of the target has to go before everything the draw puts in the list)
    VkDescriptorSet textures = VK_NULL_HANDLE;
    int got = p->n_tex ? rsm_textures(ctx, p, &textures) : RSM_T_SET;
    if (got == RSM_T_AGAIN) {
        rsm_draw_now(ctx, mode, first, count, itype, indices, instances, indexed);
        ctx->own_for = NULL;
    }
    if (got != RSM_T_SET)
        return;

    if (!rsm_draw_pipeline(ctx, p, &pr))
        return;

    rsm_indices ix = {.count = (uint32_t)count};
    if (pr.convert) {
        if (!rsm_convert(ctx, mode, first, (size_t)count, itype, isrc, &ix))
            return;
    } else if (indexed && (!eb || itype == GL_UNSIGNED_BYTE || (size_t)indices % is)) {
        size_t to = is == 1 ? 2 : is;
        uint8_t *d = rsm_transient(ctx, (size_t)count * to, 4, &ix.buf, &ix.off);
        if (is == 1)
            for (GLsizei k = 0; k < count; k++)
                ((uint16_t *)d)[k] = isrc[k];
        else
            memcpy(d, isrc, (size_t)count * is);
        ix.type = to == 4 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
    } else if (indexed) {
        rsm_buffer_part(ctx, eb, (size_t)indices, (size_t)indices + (size_t)count * is, &ix.buf, &ix.off);
        ix.type = is == 4 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
    }
    rsm_bind bind[RSM_MAX_ATTRIBS];
    uint32_t base;
    if (!rsm_streams(ctx, p, vmin, vmax, (uint32_t)instances, bind, &base))
        return;
    rsm_blocks(ctx, p);
    rsm_pass *pass = &ctx->list.passes.v[ctx->list.passes.n - 1];
    if (!pass->count && !(pass->clear & GL_COLOR_BUFFER_BIT)) {
        pass->covered = rsm_first_covers(ctx, p, &pr, mode, first, count, itype, isrc);
        if (pass->covered && pass->late) {  // (its samples are as good as cleared then: vk_pass.c)
            ctx->pass_samples = pass->color->twin->samples;
            if (rsm_draw_pipeline(ctx, p, &pr))
                rsm_take_twins(ctx, pass);
            else if (ctx->pass_samples = 1, !rsm_draw_pipeline(ctx, p, &pr))
                return;
        }
    }

    rsm_entry *e = rsm_new_entry(ctx, RSM_E_DRAW);
    e->indexed = indexed || pr.convert;
    e->n_binds = (uint8_t)p->n_attribs;
    e->n_tex = (uint8_t)p->n_tex;
    e->d.pipe = ctx->cur_pipeline;
    e->d.blocks = p->block_chunk->blocks;
    memcpy(e->d.block_off, p->block_off, sizeof e->d.block_off);
    e->d.textures = textures;
    e->d.alpha_ref = ctx->alpha_ref;
    e->d.binds = ctx->list.binds.n;
    for (int i = 0; i < p->n_attribs; i++)
        *rsm_push(&ctx->list.binds) = bind[i];
    e->d.index = ix.buf;
    e->d.index_off = ix.off;
    e->d.index_type = ix.type;
    e->d.count = ix.count;
    e->d.instances = (uint32_t)instances;
    e->d.vertex = e->indexed ? -(int32_t)base : (int32_t)(vmin - base);
    e->d.dyn = ctx->cur_dyn;
}

static inline void rsm_draw(RSMContext *ctx, GLenum mode, GLint first, GLsizei count, GLenum itype, const void *indices,
                            GLsizei instances, bool indexed) {
    bool ours = __builtin_expect(ctx->hdr != NULL, 0) && rsm_hdr_draw(ctx, count);
    rsm_draw_now(ctx, mode, first, count, itype, indices, instances, indexed);
    if (ours)
        rsm_hdr_drawn(ctx);
}

void rsmtl_glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    RSM_CTX()
    rsm_draw(ctx, mode, first, count, 0, NULL, 1, false);
}

void rsmtl_glDrawElements(GLenum mode, GLsizei count, GLenum type, const GLvoid *indices) {
    RSM_CTX()
    rsm_draw(ctx, mode, 0, count, type, indices, 1, true);
}

void rsmtl_glDrawArraysInstancedARB(GLenum mode, GLint first, GLsizei count, GLsizei primcount) {
    RSM_CTX()
    rsm_draw(ctx, mode, first, count, 0, NULL, primcount, false);
}

void rsmtl_glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const GLvoid *indices,
                                   GLsizei instancecount) {
    RSM_CTX()
    rsm_draw(ctx, mode, 0, count, type, indices, instancecount, true);
}

void rsmtl_glDrawElementsInstancedARB(GLenum mode, GLsizei count, GLenum type, const GLvoid *indices,
                                      GLsizei primcount) {
    RSM_CTX()
    rsm_draw(ctx, mode, 0, count, type, indices, primcount, true);
}
