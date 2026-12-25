// Vulkan core: the memory of a frame. Whatever the CPU makes for one list (vertices, indices, uniform blocks, uploads)
// is written one after the other into a chunk of memory the GPU reads as it is: no waiting, no renaming, no copy of a
// whole buffer for a part that changed. Three lists have a ring each: one being recorded, two with the GPU at most. And
// what a list still uses when it is deleted goes when the GPU is done with that list.
#include "vk_internal.h"

#include <stdlib.h>
#include <string.h>

// (a frame of either game writes 1 to 3 MB, one that loads a song 60)
enum { RSM_CHUNK_MORE = 16 << 20, RSM_BLOCK_RANGE = 64 << 10 };

typedef struct rsm_retired {
    uint64_t serial, handle;
    void *mem;
    int kind, n;
} rsm_retired;

uint32_t rsm_block_range(void) {
    uint32_t most = rsv.props.limits.maxUniformBufferRange;
    return most < RSM_BLOCK_RANGE ? most : RSM_BLOCK_RANGE;
}

static rsm_chunk *rsm_chunk_new(RSMContext *ctx, size_t size, size_t least) {
    rsm_chunk *c = calloc(1, sizeof *c);
    if (!c)
        return NULL;
    c->size = size > least ? size : least;
    // (a uniform block's descriptor always spans the whole range, so the buffer goes on past what is written)
    c->buf = rsv_buffer_new(c->size + RSM_BLOCK_RANGE,
                            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                            RSV_WRITE, &c->mem, (void **)&c->map);
    if (!c->buf || !c->map) {
        if (c->buf)
            rsv_buffer_free(c->buf, c->mem);
        free(c);
        return NULL;
    }
    c->blocks = ctx->free_blocks.n ? ctx->free_blocks.v[--ctx->free_blocks.n] : rsm_new_set(ctx, ctx->block_layout);
    VkDescriptorBufferInfo b = {c->buf, 0, rsm_block_range()};
    VkWriteDescriptorSet w[2];
    for (uint32_t i = 0; i < 2; i++)
        w[i] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                      .dstSet = c->blocks,
                                      .dstBinding = i,
                                      .descriptorCount = 1,
                                      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                                      .pBufferInfo = &b};
    vk.vkUpdateDescriptorSets(rsv.dev, 2, w, 0, NULL);
    return c;
}

static void rsm_chunk_free(RSMContext *ctx, rsm_chunk *c) {
    *rsm_push(&ctx->free_blocks) = c->blocks;
    rsv_buffer_free(c->buf, c->mem);
    free(c);
}

// What lists that are done have left behind
static void rsm_rest_goes(RSMContext *ctx) {
    rsm_retired_sweep(ctx, false);
    for (int i = 0; i < RSM_SLOTS; i++)
        while (i != ctx->slot && ctx->slots[i].n_chunks > 1)
            rsm_chunk_free(ctx, ctx->slots[i].chunks[--ctx->slots[i].n_chunks]);
}

void rsm_room(RSMContext *ctx) {
    rsm_commit(ctx, true);
    // (and what came after that list: the window's last pass uses a picture of the game's)
    const bool all = rsm_hand_wait(ctx, 10);
    if (all) {
        pthread_mutex_lock(&rsv.queue_mu);
        vk.vkDeviceWaitIdle(rsv.dev);
        pthread_mutex_unlock(&rsv.queue_mu);
    }
    rsm_rest_goes(ctx);
    if (all)  // (the open list is empty now: nobody uses what has been deleted since)
        rsm_retired_sweep(ctx, true);
}

// Where the open list has room for SIZE bytes; NULL: nowhere, and there is no memory for another chunk
static rsm_chunk *rsm_chunk_with(RSMContext *ctx, size_t size, size_t align) {
    rsm_slot *s = &ctx->slots[ctx->slot];
    for (; s->cur < s->n_chunks; s->cur++) {
        rsm_chunk *c = s->chunks[s->cur];
        if (((c->off + align - 1) & ~(align - 1)) + size <= c->size)
            return c;
    }
    rsm_chunk *c = rsm_chunk_new(ctx, size, s->n_chunks ? RSM_CHUNK_MORE : RSM_CHUNK);
    if (!c) {  // (within a draw, say: this list can't be handed over, but those before it can be waited for)
        s->cur = s->n_chunks ? s->n_chunks - 1 : 0;
        rsm_wait(ctx, ctx->serial - 1);
        rsm_rest_goes(ctx);
        if (!(c = rsm_chunk_new(ctx, size, 0)))
            return NULL;
    }
    if (s->n_chunks == s->cap_chunks) {
        s->cap_chunks = s->cap_chunks ? s->cap_chunks * 2 : 4;
        s->chunks = realloc(s->chunks, (size_t)s->cap_chunks * sizeof *s->chunks);
    }
    s->cur = s->n_chunks;
    return s->chunks[s->n_chunks++] = c;
}

void *rsm_transient_if(RSMContext *ctx, size_t size, size_t align, VkBuffer *buf, VkDeviceSize *off) {
    rsm_chunk *c = rsm_chunk_with(ctx, size, align);
    if (!c)
        return NULL;
    size_t o = (c->off + align - 1) & ~(align - 1);
    c->off = o + size;
    *buf = c->buf;
    *off = o;
    return c->map + o;
}

static const char kNoFrame[] = "the graphics card has no memory left for a frame";
void *rsm_transient(RSMContext *ctx, size_t size, size_t align, VkBuffer *buf, VkDeviceSize *off) {
    void *p = rsm_transient_if(ctx, size, align, buf, off);
    if (!p)
        rsm_stop(kNoFrame);
    return p;
}

void *rsm_transient_block(RSMContext *ctx, size_t size, rsm_chunk **chunk, uint32_t *off) {
    size_t align = (size_t)rsv.props.limits.minUniformBufferOffsetAlignment;
    rsm_chunk *c = rsm_chunk_with(ctx, size, align);
    if (!c)
        rsm_stop(kNoFrame);
    size_t o = (c->off + align - 1) & ~(align - 1);
    c->off = o + size;
    *chunk = c;
    *off = (uint32_t)o;
    return c->map + o;
}

void rsm_ring_flush(const rsm_slot *s) {
    for (int i = 0; i < s->n_chunks; i++)
        if (s->chunks[i]->off)
            rsv_buffer_written(s->chunks[i]->mem, 0, s->chunks[i]->off);
}

bool rsm_done(RSMContext *ctx, uint64_t serial) {
    if (serial > ctx->completed) {
        // (a list is done when the lists' thread is done with it too, which may be a moment after the GPU)
        uint64_t with_gpu = rsm_hand_last(ctx);
        vk.vkGetSemaphoreCounterValue(rsv.dev, ctx->timeline, &ctx->completed);
        ctx->completed = with_gpu < ctx->completed ? with_gpu : ctx->completed;
    }
    return serial <= ctx->completed;
}

void rsm_wait(RSMContext *ctx, uint64_t serial) {
    if (serial > ctx->completed)
        rsm_hand_submitted(ctx, serial);
    if (rsm_done(ctx, serial))
        return;
    VkSemaphoreWaitInfo w = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &ctx->timeline,
                             .pValues = &serial};
    VkResult r = vk.vkWaitSemaphores(rsv.dev, &w, 10ull * 1000 * 1000 * 1000);
    if (r)  // (a card that is gone doesn't come back: the pictures are gone with it)
        rsm_stop(r == VK_ERROR_DEVICE_LOST ? "the graphics card was lost"
                 : r == VK_TIMEOUT         ? "the graphics card has stopped answering"
                                           : "the graphics card has stopped answering (%d)",
                 r);
    ctx->completed = serial;
}

void rsm_ring_next(RSMContext *ctx) {
    ctx->slot = (ctx->slot + 1) % RSM_SLOTS;
    rsm_slot *s = &ctx->slots[ctx->slot];
    if (s->serial)
        rsm_wait(ctx, s->serial);
    while (s->n_chunks > 1 && !s->chunks[s->n_chunks - 1]->off)  // (what one long frame needed goes with the next)
        rsm_chunk_free(ctx, s->chunks[--s->n_chunks]);
    for (int i = 0; i < s->n_chunks; i++) {
        s->chunks[i]->off = 0;
        if (rsm_poison())  // (whoever reads what this frame hasn't written sees it)
            memset(s->chunks[i]->map, 0x7F, s->chunks[i]->size);
    }
    s->cur = 0;
    rsm_retired_sweep(ctx, false);
}

bool rsm_ring_open(RSMContext *ctx) {
    VkSemaphoreTypeCreateInfo t = {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
                                   .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE};
    VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &t};
    if (vk.vkCreateSemaphore(rsv.dev, &si, NULL, &ctx->timeline))
        return false;
    for (int i = 0; i < RSM_SLOTS; i++) {
        rsm_slot *s = &ctx->slots[i];
        VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                      .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, .queueFamilyIndex = rsv.family};
        if (vk.vkCreateCommandPool(rsv.dev, &pi, NULL, &s->pool))
            return false;
        VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = s->pool,
                                          .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
        if (vk.vkAllocateCommandBuffers(rsv.dev, &ai, &s->cb))
            return false;
        // (from the start: whatever else the memory is full of, each list has this much)
        if (!(s->chunks = calloc(s->cap_chunks = 4, sizeof *s->chunks)) ||
            !(s->chunks[0] = rsm_chunk_new(ctx, 0, RSM_CHUNK)))
            return false;
        s->n_chunks = 1;
    }
    return rsm_hand_open(ctx);
}

static void rsm_list_free(rsm_list *l) {
    free(l->front.v), free(l->steps.v), free(l->passes.v), free(l->copies.v), free(l->entries.v);
    free(l->dyns.v), free(l->binds.v), free(l->sampled.v);
    *l = (rsm_list){0};
}

void rsm_ring_close(RSMContext *ctx) {
    rsm_hand_close(ctx);
    rsm_times_close(ctx);
    rsm_list_free(&ctx->list);
    for (int i = 0; i < RSM_SLOTS; i++) {
        rsm_slot *s = &ctx->slots[i];
        rsm_list_free(&s->list);
        while (s->n_chunks)
            rsm_chunk_free(ctx, s->chunks[--s->n_chunks]);
        free(s->chunks);
        if (s->pool)
            vk.vkDestroyCommandPool(rsv.dev, s->pool, NULL);
    }
    if (ctx->timeline)
        vk.vkDestroySemaphore(rsv.dev, ctx->timeline, NULL);
}

// --- What is deleted ------------------------------------------------------------------
void rsm_retire(RSMContext *ctx, int kind, uint64_t handle, void *mem, int n) {
    if (ctx->n_retired == ctx->cap_retired) {
        ctx->cap_retired = ctx->cap_retired ? ctx->cap_retired * 2 : 64;
        ctx->retired = realloc(ctx->retired, (size_t)ctx->cap_retired * sizeof *ctx->retired);
    }
    ctx->retired[ctx->n_retired++] = (rsm_retired){ctx->serial, handle, mem, kind, n};
}

// Those of lists the GPU is done with; all: of every one (the caller has waited)
void rsm_retired_sweep(RSMContext *ctx, bool all) {
    int k = 0;
    rsm_done(ctx, ctx->serial - 1);  // (how far the GPU is: asked once)
    for (int i = 0; i < ctx->n_retired; i++) {  // (in the order of their serials)
        rsm_retired r = ctx->retired[i];
        if (!all && r.serial > ctx->completed) {
            ctx->retired[k++] = r;
            continue;
        }
        switch (r.kind) {
        case RSM_GONE_BUFFER: rsv_buffer_free((VkBuffer)r.handle, r.mem); break;
        case RSM_GONE_IMAGE: rsm_image_destroy(r.mem); break;
        case RSM_GONE_SET: *rsm_push(&ctx->free_sets[r.n]) = (VkDescriptorSet)r.handle; break;
        }
    }
    ctx->n_retired = k;
    if (all) {
        free(ctx->retired);
        ctx->retired = NULL;
        ctx->cap_retired = 0;
    }
}
