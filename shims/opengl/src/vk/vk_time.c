// Vulkan core: what a frame's passes cost: the graphics card's time, and the megabytes of pictures they bring in from memory
// and write back, which is what a chip that draws in tiles has to do for them. All of it on the lists' thread.
//
//   RS_METAL_PASS_TIMES=FILE  as the Metal core has it (metal/mtl_draw.m), a line for each pass by its place in the frame,
//                             written again every 64 frames:
//     pass N: seen in F frames, WxH xS format, depth, loaded or cleared or neither, draws, ms, MB loaded, MB stored
//   RS_METAL_CACHE_STATS=1    the megabytes alone, as a context goes
//
// The megabytes are counted from what the passes are told (vk_rules.c), so they are the same on every card. "As asked" is
// what it would be without those rules: whatever isn't cleared is loaded, and everything is stored. Depth and stencil
// count as 4 bytes a pixel together. At a fixed frame rate a card's clock follows the load: read the times as shares.
#include "vk_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { RSM_PLACES = 64, RSM_TIMES_WRITE = 64 };

typedef struct {
    int place;
    uint32_t w, h, samples, fmt, draws;
    bool depth;
    VkAttachmentLoadOp load;
    double in, out;  // bytes
} rsm_time_pass;
typedef struct {
    VkQueryPool pool;
    rsm_time_pass pass[RSM_PLACES];
    uint32_t n;
} rsm_time_slot;
typedef struct rsm_times {
    const char *file;  // NULL: only the megabytes
    double tick;       // ns
    rsm_time_slot slot[RSM_SLOTS], *now;
    int place;  // of the next pass in its frame
    bool any;   // the frame has a pass
    uint64_t frames, passes, passes_asked;
    double asked, in, out;
    struct {
        uint64_t seen;
        double ms, in, out, draws;
        rsm_time_pass last;
    } sum[RSM_PLACES];
} rsm_times;

static bool env_on(const char *name) {
    const char *e = getenv(name);
    return e && *e && *e != '0';
}

static void rsm_times_write(const rsm_times *t) {
    FILE *f = t->file ? fopen(t->file, "w") : NULL;
    if (!f)
        return;
    double fr = t->frames ? (double)t->frames : 1, all = 0;
    for (int i = 0; i < RSM_PLACES; i++)
        all += t->sum[i].ms;
    fprintf(f,
            "frames sampled %llu, the passes %.3f ms a frame; pictures drawn into: %.1f MB loaded and %.1f MB stored a "
            "frame in %.1f passes (as asked %.1f MB in %.1f)\n",
            (unsigned long long)t->frames, all / fr, t->in / fr / 1e6, t->out / fr / 1e6, (double)t->passes / fr,
            t->asked / fr / 1e6, (double)t->passes_asked / fr);
    for (int i = 0; i < RSM_PLACES; i++) {
        const rsm_time_pass *p = &t->sum[i].last;
        double n = (double)t->sum[i].seen;
        if (n)
            fprintf(f, "pass %d: seen %.0f, %ux%u x%u fmt %u%s %s, draws %.1f, %.3f ms, %.2f MB in, %.2f MB out\n", i,
                    n, p->w, p->h, p->samples, p->fmt, p->depth ? " depth" : "",
                    p->load == VK_ATTACHMENT_LOAD_OP_LOAD    ? "loaded"
                    : p->load == VK_ATTACHMENT_LOAD_OP_CLEAR ? "cleared"
                                                             : "neither",
                    t->sum[i].draws / n, t->sum[i].ms / fr, t->sum[i].in / n / 1e6, t->sum[i].out / n / 1e6);
    }
    fclose(f);
}

static void rsm_times_read(rsm_times *t, rsm_time_slot *s) {
    uint64_t at[2 * RSM_PLACES];
    if (s->n && s->pool &&
        !vk.vkGetQueryPoolResults(rsv.dev, s->pool, 0, 2 * s->n, sizeof at, at, 8, VK_QUERY_RESULT_64_BIT))
        for (uint32_t i = 0; i < s->n; i++)
            if (at[2 * i + 1] > at[2 * i])
                t->sum[s->pass[i].place].ms += (double)(at[2 * i + 1] - at[2 * i]) * t->tick / 1e6;
    s->n = 0;
}

static rsm_times *rsm_times_open(void) {
    const char *file = getenv("RS_METAL_PASS_TIMES");
    file = file && *file ? file : NULL;
    if (!file && !env_on("RS_METAL_CACHE_STATS"))
        return NULL;
    rsm_times *t = calloc(1, sizeof *t);
    if (!t)
        abort();
    t->file = file;
    t->tick = rsv.props.limits.timestampPeriod;
    VkQueryPoolCreateInfo ci = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP,
                                .queryCount = 2 * RSM_PLACES};
    for (int i = 0; file && rsv.props.limits.timestampComputeAndGraphics && i < RSM_SLOTS; i++)
        if (vk.vkCreateQueryPool(rsv.dev, &ci, NULL, &t->slot[i].pool))
            t->slot[i].pool = VK_NULL_HANDLE;
    return t;
}

static void rsm_times_frame(rsm_times *t) {  // one is over, if it had a pass at all
    if (!t->any)
        return;
    t->any = false;
    t->place = 0;
    if (++t->frames % RSM_TIMES_WRITE == 0)
        rsm_times_write(t);
}

// A list is about to become commands, in the slot I that the GPU is done with; before its passes have their rules
void rsm_times_list(RSMContext *ctx, int i, VkCommandBuffer cb, const rsm_list *l) {
    if (!ctx->times_asked) {
        ctx->times_asked = true;
        ctx->times = rsm_times_open();
    }
    rsm_times *t = ctx->times;
    if (!t)
        return;
    if (l->begins)
        rsm_times_frame(t);
    t->now = &t->slot[i];
    rsm_times_read(t, t->now);
    if (t->now->pool)
        vk.vkCmdResetQueryPool(cb, t->now->pool, 0, 2 * RSM_PLACES);
    for (uint32_t k = 0; k < l->passes.n; k++) {
        const rsm_pass *p = &l->passes.v[k];
        const unsigned ds = GL_DEPTH_BUFFER_BIT |
                            (p->depth && p->depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT ? GL_STENCIL_BUFFER_BIT : 0);
        if (p->color)
            t->asked += (double)rsm_target_bytes(p->color_ms ? p->color_ms : p->color, p->w, p->h, RSM_COLORS) *
                            (p->clear & GL_COLOR_BUFFER_BIT ? 1 : 2) +
                        (p->color_ms ? (double)rsm_target_bytes(p->color, p->w, p->h, RSM_COLORS) : 0);
        if (p->depth)
            t->asked += (double)rsm_target_bytes(p->depth_ms ? p->depth_ms : p->depth, p->w, p->h, RSM_DEPTHS) *
                            ((p->clear & ds) == ds ? 1 : 2) +
                        (p->depth_ms ? (double)rsm_target_bytes(p->depth, p->w, p->h, RSM_DEPTHS) : 0);
    }
    t->passes_asked += l->passes.n;
}

static bool rsm_loads(const VkRenderingAttachmentInfo *a) { return a && a->loadOp == VK_ATTACHMENT_LOAD_OP_LOAD; }
static bool rsm_stores(const VkRenderingAttachmentInfo *a) { return a && a->storeOp == VK_ATTACHMENT_STORE_OP_STORE; }

// A pass begins, its targets attached as C, D and ST say (NULL: it has none)
void rsm_times_begin(RSMContext *ctx, VkCommandBuffer cb, const rsm_pass *p, const VkRenderingAttachmentInfo *c,
                     const VkRenderingAttachmentInfo *d, const VkRenderingAttachmentInfo *st) {
    rsm_times *t = ctx->times;
    if (!t)
        return;
    const RSMImage *im = p->color_ms ? p->color_ms : p->color ? p->color : p->depth_ms ? p->depth_ms : p->depth;
    rsm_time_pass r = {.place = t->place < RSM_PLACES ? t->place : RSM_PLACES - 1,
                       .w = (uint32_t)p->w,
                       .h = (uint32_t)p->h,
                       .samples = (uint32_t)im->samples,
                       .fmt = (uint32_t)im->fmt,
                       .draws = p->count,
                       .depth = p->depth,
                       .load = c   ? c->loadOp
                               : d ? d->loadOp
                                   : st->loadOp};
    if (c && p->load[RSM_COLORS] == VK_ATTACHMENT_LOAD_OP_DONT_CARE)
        r.load = p->load[RSM_COLORS];  // (RS_VK_POISON has made a clear of it)
    if (c) {
        double one = (double)rsm_target_bytes(im, p->w, p->h, RSM_COLORS);
        r.in += rsm_loads(c) ? one : 0;
        r.out += rsm_stores(c) ? one : 0;
        r.out += c->resolveMode ? (double)rsm_target_bytes(p->color, p->w, p->h, RSM_COLORS) : 0;
    }
    if (d || st) {
        double one = (double)rsm_target_bytes(p->depth_ms ? p->depth_ms : p->depth, p->w, p->h, RSM_DEPTHS);
        r.in += rsm_loads(d) || rsm_loads(st) ? one : 0;
        r.out += rsm_stores(d) || rsm_stores(st) ? one : 0;
        r.out += (d ? d : st)->resolveMode ? (double)rsm_target_bytes(p->depth, p->w, p->h, RSM_DEPTHS) : 0;
    }
    t->place++;
    t->any = true;
    t->passes++;
    t->in += r.in, t->out += r.out;
    t->sum[r.place].seen++;
    t->sum[r.place].draws += r.draws;
    t->sum[r.place].in += r.in, t->sum[r.place].out += r.out;
    t->sum[r.place].last = r;
    if (t->now->n == RSM_PLACES)
        return;
    t->now->pass[t->now->n] = r;
    if (t->now->pool)
        vk.vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, t->now->pool, 2 * t->now->n);
}
void rsm_times_end(RSMContext *ctx, VkCommandBuffer cb) {
    rsm_times *t = ctx->times;
    if (!t || t->now->n == RSM_PLACES)
        return;
    if (t->now->pool)
        vk.vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, t->now->pool, 2 * t->now->n + 1);
    t->now->n++;
}

void rsm_times_close(RSMContext *ctx) {  // the GPU is done with every list, and the lists' thread gone
    rsm_times *t = ctx->times;
    if (!t)
        return;
    for (int i = 0; i < RSM_SLOTS; i++) {
        rsm_times_read(t, &t->slot[i]);
        if (t->slot[i].pool)
            vk.vkDestroyQueryPool(rsv.dev, t->slot[i].pool, NULL);
    }
    t->frames += t->any;
    rsm_times_write(t);
    if (t->frames && env_on("RS_METAL_CACHE_STATS"))
        rsm_log(
            "pictures drawn into: %.1f MB loaded and %.1f MB stored a frame in %.1f passes (as asked %.1f MB in %.1f)",
            t->in / (double)t->frames / 1e6, t->out / (double)t->frames / 1e6, (double)t->passes / (double)t->frames,
            t->asked / (double)t->frames / 1e6, (double)t->passes_asked / (double)t->frames);
    free(t);
    ctx->times = NULL;
}
