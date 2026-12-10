// Metal core: context, command buffers, transient memory, rs_gfx, CGL, strings
// and errors (docs/mac/METAL.md "Metal core").
#include "mtl_internal.h"

#include <ImageIO/ImageIO.h>
#include <mach/mach_time.h>
#include <pthread.h>
#if __has_include(<MetalFX/MetalFX.h>)
#import <MetalFX/MetalFX.h>
#endif
#import <QuartzCore/CATransaction.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

__thread __unsafe_unretained RSMContext *rsm_tls;

void rsm_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("[rs-mtl] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

void rsm_error(RSMContext *ctx, GLenum e) {
    if (ctx && ctx->error == GL_NO_ERROR)
        ctx->error = e;
}

void rsm_bad_enum(RSMContext *ctx, const char *fn, GLenum v) {
    static int verbose = -1;
    static _Atomic int logged;
    if (verbose < 0) {
        const char *e = getenv("RS_GL_VERBOSE");
        verbose = e && *e && *e != '0';
    }
    if (verbose && logged++ < 32)
        rsm_log("%s: unhandled enum 0x%04x", fn, v);
    rsm_error(ctx, GL_INVALID_ENUM);
}

// --- Name tables ---------------------------------------------------------------
GLuint rsm_names_alloc(rsm_names *t) {
    GLuint n = t->next ? t->next : 1;
    while (n < t->cap && t->objs[n])
        n++;
    t->next = n + 1;
    return n;
}

void rsm_names_set(rsm_names *t, GLuint n, id obj) {
    if (!n)
        return;
    if (n >= t->cap) {
        if (!obj)
            return;
        // A name far past any the tables hand out (an id never set, bound as it is) is not given a table that
        // reaches it: the doubling would not end for one of 2^31 up, and below that be gigabytes. The object is
        // not kept, and the name stays unbound.
        if (n >= RSM_NAMES_MAX)
            return;
        uint32_t cap = t->cap ? t->cap : 64;
        while (cap <= n)
            cap *= 2;
        void **objs = realloc(t->objs, cap * sizeof(void *));
        if (!objs)
            return;
        t->objs = objs;
        memset(t->objs + t->cap, 0, (cap - t->cap) * sizeof(void *));
        t->cap = cap;
    }
    void *old = t->objs[n];
    t->objs[n] = obj ? (void *)CFBridgingRetain(obj) : NULL;
    if (old)
        CFRelease(old);
    if (!obj && n < t->next)
        t->next = n;
}

void rsm_names_clear(rsm_names *t) {
    for (uint32_t i = 0; i < t->cap; i++)
        if (t->objs[i])
            CFRelease(t->objs[i]);
    free(t->objs);
    memset(t, 0, sizeof *t);
}

// --- Hash map ---------------------------------------------------------------------
uint64_t rsm_hash(const void *p, size_t n) {
    const uint8_t *b = p;
    uint64_t h = 1469598103934665603ull;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, b + i, 8);
        h = (h ^ v) * 1099511628211ull;
        h ^= h >> 29;
    }
    for (; i < n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    h ^= h >> 32;
    return h ? h : 1;
}

void rsm_map_init(rsm_map *m, uint32_t key_size) {
    memset(m, 0, sizeof *m);
    m->key_size = key_size;
}

static void rsm_map_grow(rsm_map *m) {
    rsm_map n = *m;
    n.cap = m->cap ? m->cap * 2 : 64;
    n.count = 0;
    n.keys = calloc(n.cap, m->key_size);
    n.hashes = calloc(n.cap, sizeof(uint64_t));
    n.vals = calloc(n.cap, sizeof(void *));
    for (uint32_t i = 0; i < m->cap; i++) {
        if (!m->hashes[i])
            continue;
        uint32_t j = (uint32_t)m->hashes[i] & (n.cap - 1);
        while (n.hashes[j])
            j = (j + 1) & (n.cap - 1);
        n.hashes[j] = m->hashes[i];
        memcpy(n.keys + (size_t)j * m->key_size, m->keys + (size_t)i * m->key_size, m->key_size);
        n.vals[j] = m->vals[i];
        n.count++;
    }
    free(m->keys);
    free(m->hashes);
    free(m->vals);
    *m = n;
}

void *rsm_map_get_(rsm_map *m, const void *key) {
    if (!m->cap)
        return NULL;
    uint64_t h = rsm_hash(key, m->key_size);
    for (uint32_t j = (uint32_t)h & (m->cap - 1);; j = (j + 1) & (m->cap - 1)) {
        if (!m->hashes[j])
            return NULL;
        if (m->hashes[j] == h && !memcmp(m->keys + (size_t)j * m->key_size, key, m->key_size))
            return m->vals[j];
    }
}

void rsm_map_put(rsm_map *m, const void *key, id val) {
    if ((m->count + 1) * 4 >= m->cap * 3)
        rsm_map_grow(m);
    uint64_t h = rsm_hash(key, m->key_size);
    uint32_t j = (uint32_t)h & (m->cap - 1);
    for (; m->hashes[j]; j = (j + 1) & (m->cap - 1)) {
        if (m->hashes[j] == h && !memcmp(m->keys + (size_t)j * m->key_size, key, m->key_size)) {
            CFRelease(m->vals[j]);
            m->vals[j] = (void *)CFBridgingRetain(val);
            return;
        }
    }
    m->hashes[j] = h;
    memcpy(m->keys + (size_t)j * m->key_size, key, m->key_size);
    m->vals[j] = (void *)CFBridgingRetain(val);
    m->count++;
}

void rsm_map_free(rsm_map *m) {
    for (uint32_t i = 0; i < m->cap; i++)
        if (m->hashes[i])
            CFRelease(m->vals[i]);
    free(m->keys);
    free(m->hashes);
    free(m->vals);
    uint32_t ks = m->key_size;
    memset(m, 0, sizeof *m);
    m->key_size = ks;
}

// --- Object classes ----------------------------------------------------------------
@implementation RSMBuffer
@end
@implementation RSMTexture
@end
@implementation RSMRenderbuffer
@end
@implementation RSMFramebuffer
@end
@implementation RSMVertexArray
@end
@implementation RSMShader
@end

@implementation RSMContext
@end

// --- Command buffers ------------------------------------------------------------
id<MTLCommandBuffer> rsm_cmd(RSMContext *ctx) {
    if (!ctx->cmd) {
        ctx->cmd = [ctx->queue commandBuffer];
        ctx->cmd.label = [NSString stringWithFormat:@"rsgl %llu", (unsigned long long)ctx->serial];
    }
    return ctx->cmd;
}

static void rsm_note_completed(RSMContext *ctx, uint64_t s) {
    uint64_t cur = atomic_load(&ctx->completed);
    while (cur < s && !atomic_compare_exchange_weak(&ctx->completed, &cur, s)) {
    }
}

// With RS_GL_FRAMETIMES (nsgl_hook.m's log), what only Metal knows about a frame: 'P', the time a drawable
// went on the screen (flags 1: it never did), and 'U', a command buffer's time on the GPU from its start to
// its end (flags 1: the frame's last, the one with the present). The handlers run on Metal's own queues.
void rs_gl_frametime_mark(int kind, uint64_t t0, uint64_t t1, uint64_t x, unsigned flags);
#if !TARGET_OS_OSX
// iOS has no nsgl_hook.m (it hooks the Mac game's NSOpenGL), so no log to write to: the marks go nowhere
void rs_gl_frametime_mark(int kind, uint64_t t0, uint64_t t1, uint64_t x, unsigned flags) {
    (void)kind, (void)t0, (void)t1, (void)x, (void)flags;
}
#endif
static bool rsm_ft_on(void) {
    static int on = -1;  // idempotent
    if (on < 0) {
        const char *e = getenv("RS_GL_FRAMETIMES");
        on = e && *e;
    }
    return on;
}
static uint64_t rsm_ft_ticks(CFTimeInterval seconds) {  // CACurrentMediaTime's seconds in mach ticks
    static mach_timebase_info_data_t tb;
    if (!tb.denom)
        mach_timebase_info(&tb);
    return (uint64_t)(seconds * 1e9 * tb.denom / tb.numer);
}

#if TARGET_OS_IPHONE
// The app in the background (iOS ends an app that submits GPU work there): rs_gl_background(1), from the app when it
// goes there, holds every thread that would commit a command buffer (a game's loading thread uploading a texture)
// until rs_gl_background(0). Taking the lock, it also waits for a commit under way. The frame is the shell's to stop.
static pthread_mutex_t rsm_bg_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t rsm_bg_cv = PTHREAD_COND_INITIALIZER;
static bool rsm_bg;
void rs_gl_background(int on) {
    pthread_mutex_lock(&rsm_bg_mu);
    rsm_bg = on != 0;
    if (!on)
        pthread_cond_broadcast(&rsm_bg_cv);
    pthread_mutex_unlock(&rsm_bg_mu);
}
static void rsm_gpu_commit(id<MTLCommandBuffer> cb) {
    pthread_mutex_lock(&rsm_bg_mu);
    if (rsm_bg) {
        rsm_log("a command buffer waits for the app to come back from the background");
        while (rsm_bg)
            pthread_cond_wait(&rsm_bg_cv, &rsm_bg_mu);
    }
    [cb commit];
    pthread_mutex_unlock(&rsm_bg_mu);
}
#else
static void rsm_gpu_commit(id<MTLCommandBuffer> cb) { [cb commit]; }
#endif

static void rsm_commit_ex(RSMContext *ctx, bool wait, bool present) {
    rsm_end_pass(ctx);
    if (ctx->cmd) {
        uint64_t s = ctx->serial;
        id<MTLCommandBuffer> cb = ctx->cmd;
        dispatch_semaphore_t sem = present ? ctx->frames : NULL;
        __weak RSMContext *wctx = ctx;
        [cb addCompletedHandler:^(id<MTLCommandBuffer> b) {
          if (rsm_ft_on() && b.GPUEndTime > 0)
              rs_gl_frametime_mark('U', rsm_ft_ticks(b.GPUStartTime), rsm_ft_ticks(b.GPUEndTime), 0, present);
          RSMContext *c = wctx;
          if (c)
              rsm_note_completed(c, s);
          if (sem)
              dispatch_semaphore_signal(sem);
        }];
        if (present)
            dispatch_semaphore_wait(ctx->frames, DISPATCH_TIME_FOREVER);
        rsm_gpu_commit(cb);
        ctx->last_cmd = cb;
        ctx->cmd = nil;
        ctx->serial++;
        if (wait) {
            [cb waitUntilCompleted];
            rsm_note_completed(ctx, s);
            if (cb.status == MTLCommandBufferStatusError)
                rsm_log("command buffer failed: %s", cb.error.localizedDescription.UTF8String);
        }
    } else if (wait && ctx->last_cmd) {
        [ctx->last_cmd waitUntilCompleted];
        rsm_note_completed(ctx, ctx->serial - 1);
    }
}

void rsm_commit(RSMContext *ctx, bool wait) { rsm_commit_ex(ctx, wait, false); }

// --- Transient memory -------------------------------------------------------------
enum { RSM_CHUNK = 4 << 20 };

void *rsm_transient(RSMContext *ctx, size_t size, size_t align, __unsafe_unretained id<MTLBuffer> *buf,
                    NSUInteger *off) {
    size_t o = (ctx->chunk_off + align - 1) & ~(align - 1);
    if (!ctx->cur_chunk.buf || o + size > RSM_CHUNK_BUF(ctx->cur_chunk).length) {
        if (ctx->cur_chunk.buf) {
            if (ctx->n_spare == ctx->cap_spare) {
                ctx->cap_spare = ctx->cap_spare ? ctx->cap_spare * 2 : 8;
                ctx->spare = realloc(ctx->spare, ctx->cap_spare * sizeof(rsm_chunk));
            }
            ctx->spare[ctx->n_spare++] = ctx->cur_chunk;
            ctx->cur_chunk.buf = NULL;
        }
        uint64_t done = atomic_load(&ctx->completed);
        for (int i = 0; i < ctx->n_spare; i++) {
            if (ctx->spare[i].serial <= done && RSM_CHUNK_BUF(ctx->spare[i]).length >= size) {
                ctx->cur_chunk = ctx->spare[i];
                ctx->spare[i] = ctx->spare[--ctx->n_spare];
                break;
            }
        }
        if (!ctx->cur_chunk.buf) {
            id<MTLBuffer> b = [ctx->dev newBufferWithLength:size > RSM_CHUNK ? size : RSM_CHUNK
                                                    options:MTLResourceStorageModeShared |
                                                            MTLResourceCPUCacheModeWriteCombined];
            b.label = @"rsgl transient";
            ctx->cur_chunk.buf = (void *)CFBridgingRetain(b);
        }
        o = 0;
    }
    ctx->cur_chunk.serial = ctx->serial;
    ctx->chunk_off = o + size;
    __unsafe_unretained id<MTLBuffer> b = RSM_CHUNK_BUF(ctx->cur_chunk);
    *buf = b;
    *off = o;
    return (uint8_t *)b.contents + o;
}

// Retired buffers wait in a FIFO in serial order; the front ones are the first to be
// free again, so the search stops at the first one still in flight.
enum { RSM_POOL_MAX = 4096 };
static const size_t RSM_POOL_BYTES = 256u << 20;

id<MTLBuffer> rsm_new_buffer(RSMContext *ctx, size_t size) {
    if (!size)
        size = 4;
    uint64_t done = atomic_load(&ctx->completed);
    for (int i = 0; i < ctx->n_pool && ctx->pool[i].serial <= done; i++) {
        if (RSM_CHUNK_BUF(ctx->pool[i]).length == size) {
            id<MTLBuffer> b = CFBridgingRelease(ctx->pool[i].buf);
            ctx->pool_bytes -= size;
            memmove(ctx->pool + i, ctx->pool + i + 1, (size_t)(ctx->n_pool - i - 1) * sizeof(rsm_chunk));
            ctx->n_pool--;
            return b;
        }
    }
    return [ctx->dev newBufferWithLength:size options:ctx->buf_opts];
}

void rsm_retire_buffer(RSMContext *ctx, id<MTLBuffer> b, uint64_t serial) {
    if (!b)
        return;
    while (ctx->n_pool && (ctx->n_pool >= RSM_POOL_MAX || ctx->pool_bytes + b.length > RSM_POOL_BYTES)) {
        // drop the oldest
        ctx->pool_bytes -= RSM_CHUNK_BUF(ctx->pool[0]).length;
        CFRelease(ctx->pool[0].buf);
        memmove(ctx->pool, ctx->pool + 1, (size_t)(ctx->n_pool - 1) * sizeof(rsm_chunk));
        ctx->n_pool--;
    }
    if (ctx->n_pool == ctx->cap_pool) {
        ctx->cap_pool = ctx->cap_pool ? ctx->cap_pool * 2 : 16;
        ctx->pool = realloc(ctx->pool, (size_t)ctx->cap_pool * sizeof(rsm_chunk));
    }
    // Keep the FIFO sorted by serial (a buffer unused for a while may retire with an old one).
    int i = ctx->n_pool;
    while (i > 0 && ctx->pool[i - 1].serial > serial)
        i--;
    memmove(ctx->pool + i + 1, ctx->pool + i, (size_t)(ctx->n_pool - i) * sizeof(rsm_chunk));
    ctx->pool[i] = (rsm_chunk){(void *)CFBridgingRetain(b), serial};
    ctx->n_pool++;
    ctx->pool_bytes += b.length;
}

// --- Contexts -------------------------------------------------------------------
static pthread_mutex_t g_ctx_lock = PTHREAD_MUTEX_INITIALIZER;
static RSMContext *__unsafe_unretained g_ctxs[64];

static bool rsm_known(void *p) {
    bool ok = false;
    pthread_mutex_lock(&g_ctx_lock);
    for (int i = 0; i < 64; i++)
        ok |= (__bridge void *)g_ctxs[i] == p && p;
    pthread_mutex_unlock(&g_ctx_lock);
    return ok;
}

static void rsm_default_fb(RSMContext *ctx) {
    MTLTextureDescriptor *d =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                           width:(NSUInteger)ctx->w
                                                          height:(NSUInteger)ctx->h
                                                       mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    ctx->def_color = [ctx->dev newTextureWithDescriptor:d];
    ctx->def_color.label = @"rsgl default color";
    d.pixelFormat = MTLPixelFormatDepth32Float_Stencil8;
    d.usage = MTLTextureUsageRenderTarget;
    ctx->def_ds = [ctx->dev newTextureWithDescriptor:d];
    ctx->def_ds.label = @"rsgl default depth/stencil";
}

static void rsm_init_state(RSMContext *ctx) {
    ctx->blend_src_rgb = ctx->blend_src_a = GL_ONE;
    ctx->blend_dst_rgb = ctx->blend_dst_a = GL_ZERO;
    ctx->blend_eq_rgb = ctx->blend_eq_a = GL_FUNC_ADD;
    for (int i = 0; i < 4; i++)
        ctx->color_mask[i] = true;
    ctx->depth_mask = true;
    ctx->depth_func = GL_LESS;
    for (int f = 0; f < 2; f++)
        ctx->stencil[f] = (rsm_stencil_face){GL_ALWAYS, 0, ~0u, GL_KEEP, GL_KEEP, GL_KEEP, ~0u};
    ctx->viewport[2] = ctx->scissor[2] = ctx->w;
    ctx->viewport[3] = ctx->scissor[3] = ctx->h;
    ctx->depth_range[1] = 1;
    ctx->cull_mode = GL_BACK;
    ctx->front_face = GL_CCW;
    ctx->polygon_mode[0] = ctx->polygon_mode[1] = GL_FILL;
    ctx->alpha_func = GL_ALWAYS;
    ctx->clear_depth = 1;
    ctx->dither = true;
    for (int i = 0; i < RSM_MAX_ATTRIBS; i++)
        ctx->vattr[i][3] = 1;
    ctx->unpack_alignment = ctx->pack_alignment = 4;
    ctx->fb_dirty = true;
    ctx->dirty = RSM_DIRTY_ALL;
}

// The game's colours are sRGB, as the screens it was made for. An untagged layer goes to the display as it is,
// so a wide-gamut (P3) screen, such as a Mac's own, showed them more saturated than meant. Tagged sRGB, macOS
// matches them to the display. RS_METAL_COLORS=vivid leaves the layer untagged: the look before.
// As the process started, or as rsmtl_gfx_set_switch last set it (the next present sets the layer's then).
static _Atomic int rsm_vivid = -1;
static _Atomic unsigned rsm_colors_g;

static int rsm_vivid_value(const char *e) { return e && !strcmp(e, "vivid"); }

static void rsm_layer_colors(CAMetalLayer *layer) {
    int v = atomic_load(&rsm_vivid);
    if (v < 0) {
        int was = -1;
        atomic_compare_exchange_strong(&rsm_vivid, &was, rsm_vivid_value(getenv("RS_METAL_COLORS")));
        v = atomic_load(&rsm_vivid);
    }
    CGColorSpaceRef cs = v ? NULL : CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    layer.colorspace = cs;
    [CATransaction commit];
    if (cs)
        CGColorSpaceRelease(cs);
}

int rsmtl_gfx_set_switch(const char *name, const char *value) {
    if (!strcmp(name, "RS_METAL_SHARPEN"))
        rsm_set_sharpen(value);
    else if (!strcmp(name, "RS_METAL_MSAA"))
        rsm_set_msaa(value);
    else if (!strcmp(name, "RS_METAL_ANISO"))
        rsm_set_aniso(value);
    else if (!strcmp(name, "RS_METAL_COLORS")) {
        atomic_store(&rsm_vivid, rsm_vivid_value(value));
        atomic_fetch_add(&rsm_colors_g, 1);
    } else
        return 0;
    rsm_log("%s=%s from now on", name, *value ? value : "(its default)");
    return 1;
}

static RSMContext *rsm_create(int w, int h, CAMetalLayer *layer) {
    id<MTLDevice> dev = layer && layer.device ? layer.device : MTLCreateSystemDefaultDevice();
    if (!dev) {
        rsm_log("no Metal device");
        return nil;
    }
    RSMContext *ctx = [RSMContext new];
    ctx->dev = dev;
    ctx->queue = [dev newCommandQueueWithMaxCommandBufferCount:64];
    ctx->serial = 1;
    ctx->frames = dispatch_semaphore_create(RSM_FRAMES_IN_FLIGHT);
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&ctx->lock, &a);
    pthread_mutexattr_destroy(&a);
    bool unified = dev.hasUnifiedMemory;
    ctx->buf_opts = unified ? MTLResourceStorageModeShared : RSM_BUF_MANAGED;
    ctx->tex_storage = unified ? MTLStorageModeShared : RSM_TEX_MANAGED;
    ctx->w = w > 0 ? w : 1;
    ctx->h = h > 0 ? h : 1;
    ctx->layer = layer;
    if (layer) {
        layer.device = dev;
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.framebufferOnly = YES;
        layer.drawableSize = CGSizeMake(ctx->w, ctx->h);
        rsm_layer_colors(layer);
    }
    rsm_default_fb(ctx);
    ctx->vao0 = [RSMVertexArray new];
    ctx->vao = ctx->vao0;
    rsm_map_init(&ctx->ds_states, sizeof(uint64_t));
    rsm_map_init(&ctx->samplers, sizeof(uint64_t));
    rsm_map_init(&ctx->clear_pipelines, sizeof(uint64_t));
    rsm_init_state(ctx);
    rsm_cache_context_created(ctx);
    rsm_draw_init(ctx);
    pthread_mutex_lock(&g_ctx_lock);
    for (int i = 0; i < 64; i++)
        if (!g_ctxs[i]) {
            g_ctxs[i] = ctx;
            break;
        }
    pthread_mutex_unlock(&g_ctx_lock);
    return ctx;
}

rs_gfx_context *rsmtl_gfx_create_offscreen(int w, int h) {
    @autoreleasepool {
        RSMContext *ctx = rsm_create(w, h, nil);
        return ctx ? (rs_gfx_context *)CFBridgingRetain(ctx) : NULL;
    }
}

rs_gfx_context *rsmtl_gfx_create_layer(void *layer, int w, int h) {
    @autoreleasepool {
        RSMContext *ctx = rsm_create(w, h, (__bridge CAMetalLayer *)layer);
        return ctx ? (rs_gfx_context *)CFBridgingRetain(ctx) : NULL;
    }
}

void rsmtl_gfx_destroy(rs_gfx_context *c) {
    if (!c)
        return;
    @autoreleasepool {
        RSMContext *ctx = (__bridge RSMContext *)c;
        RSMContext *prev = rsm_tls;
        rsm_tls = ctx;
        rsm_commit(ctx, true);
        rsm_tls = prev == ctx ? nil : prev;
        pthread_mutex_lock(&g_ctx_lock);
        for (int i = 0; i < 64; i++)
            if (g_ctxs[i] == ctx)
                g_ctxs[i] = nil;
        pthread_mutex_unlock(&g_ctx_lock);
        rsm_names_clear(&ctx->buffers);
        rsm_names_clear(&ctx->textures);
        rsm_names_clear(&ctx->renderbuffers);
        rsm_names_clear(&ctx->framebuffers);
        rsm_names_clear(&ctx->vaos);
        rsm_names_clear(&ctx->objects);
        rsm_map_free(&ctx->ds_states);
        rsm_map_free(&ctx->samplers);
        rsm_map_free(&ctx->clear_pipelines);
        if (ctx->cur_chunk.buf)
            CFRelease(ctx->cur_chunk.buf);
        for (int i = 0; i < ctx->n_spare; i++)
            CFRelease(ctx->spare[i].buf);
        for (int i = 0; i < ctx->n_pool; i++)
            CFRelease(ctx->pool[i].buf);
        free(ctx->spare);
        free(ctx->pool);
        ctx->prog = nil;
        rsm_cache_context_destroyed(ctx);
        CFRelease(c);
    }
}

int rsmtl_gfx_prepare(rs_gfx_context *c, double max_seconds) {
    if (!c)
        return -1;
    @autoreleasepool {
        return rsm_cache_prepare((__bridge RSMContext *)c, max_seconds);
    }
}

int rsmtl_gfx_prepare_progress(rs_gfx_context *c, int *done, int *total) {
    if (!c) {
        if (done)
            *done = 0;
        if (total)
            *total = 0;
        return -1;
    }
    return rsm_cache_progress((__bridge RSMContext *)c, done, total);
}

int rsmtl_gfx_flush_cache(double max_seconds) {
    @autoreleasepool {
        return rsm_cache_flush(max_seconds);
    }
}

void rsmtl_gfx_make_current(rs_gfx_context *c) { rsm_tls = (__bridge RSMContext *)c; }

rs_gfx_context *rsmtl_gfx_current(void) { return (__bridge rs_gfx_context *)rsm_tls; }

// The drawable's size: the output size when it is larger than the framebuffer (upscaled) or smaller (downscaled:
// supersampling), else the framebuffer's.
static bool rsm_upscaling(RSMContext *ctx) { return ctx->out_w > ctx->w && ctx->out_h > ctx->h; }
static bool rsm_downscaling(RSMContext *ctx) {
    return ctx->out_w > 0 && ctx->out_h > 0 && ctx->out_w < ctx->w && ctx->out_h < ctx->h;
}
static CGSize rsm_out_size(RSMContext *ctx) {
    return rsm_upscaling(ctx) || rsm_downscaling(ctx) ? CGSizeMake(ctx->out_w, ctx->out_h) : CGSizeMake(ctx->w, ctx->h);
}

void rsmtl_gfx_set_output_size(rs_gfx_context *c, int w, int h) {
    RSMContext *ctx = (__bridge RSMContext *)c;
    if (!ctx || !ctx->layer || (w == ctx->out_w && h == ctx->out_h))
        return;
    pthread_mutex_lock(&ctx->lock);
    ctx->out_w = w > 0 ? w : 0;
    ctx->out_h = h > 0 ? h : 0;
    ctx->fx_scaler = nil;
    ctx->fx_out = nil;
    ctx->fx_tried = false;
    ctx->layer.drawableSize = rsm_out_size(ctx);
    pthread_mutex_unlock(&ctx->lock);
}

static id<MTLSamplerState> rsm_linear_sampler(RSMContext *ctx) {
    if (!ctx->linear_sampler) {
        MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear;
        ctx->linear_sampler = [ctx->dev newSamplerStateWithDescriptor:sd];
    }
    return ctx->linear_sampler;
}

// Upscaling at present: MetalFX's spatial scaler from the framebuffer to the output size, into fx_out, which the
// present then draws into the drawable (y flip). RS_METAL_UPSCALE=0, or no MetalFX (before macOS 13, a GPU it
// doesn't support): the present draws the framebuffer with a bilinear sampler instead. Made once per size.
static void rsm_upscale_setup(RSMContext *ctx) {
    ctx->fx_tried = true;
    rsm_linear_sampler(ctx);
    const char *e = getenv("RS_METAL_UPSCALE");
    if (e && *e == '0')
        return;
#if RSM_HAVE_METALFX
    if (@available(macOS 13.0, *)) {
        if (![MTLFXSpatialScalerDescriptor supportsDevice:ctx->dev])
            return;
        MTLFXSpatialScalerDescriptor *d = [MTLFXSpatialScalerDescriptor new];
        d.inputWidth = (NSUInteger)ctx->w;
        d.inputHeight = (NSUInteger)ctx->h;
        d.outputWidth = (NSUInteger)ctx->out_w;
        d.outputHeight = (NSUInteger)ctx->out_h;
        d.colorTextureFormat = ctx->def_color.pixelFormat;
        d.outputTextureFormat = ctx->def_color.pixelFormat;
        d.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;  // sRGB-encoded 8 bits
        id<MTLFXSpatialScaler> s = [d newSpatialScalerWithDevice:ctx->dev];
        if (!s)
            return;
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:d.outputTextureFormat
                                                                                      width:d.outputWidth
                                                                                     height:d.outputHeight
                                                                                  mipmapped:NO];
        td.usage = s.outputTextureUsage | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModePrivate;
        ctx->fx_out = [ctx->dev newTextureWithDescriptor:td];
        if (!ctx->fx_out)
            return;
        ctx->fx_out.label = @"rsgl upscaled frame";
        s.inputContentWidth = d.inputWidth;
        s.inputContentHeight = d.inputHeight;
        ctx->fx_scaler = s;
        // The first few sizes, not only the first: a new window's output changes as it reaches its screen and goes
        // full screen.
        static int told;
        if (told++ < 4)
            rsm_log("upscaling %dx%d to %dx%d with MetalFX (RS_METAL_UPSCALE)", ctx->w, ctx->h, ctx->out_w, ctx->out_h);
    }
#endif
}

// Downscaling at present (supersampling: RS_METAL_SCALE above the screen's pixels): the framebuffer scaled down into
// fx_out at the output size (rsm_downscale_draw), which the present then draws into the drawable as it draws an
// upscaled frame, sharpening after the scale as there. Made once per size (fx_tried, which a new output or framebuffer
// size clears); without it, or for a drawable of another size (one asked for before the size changed), a bilinear
// sample.
static void rsm_downscale(RSMContext *ctx, id<MTLTexture> drawable) {
    id<MTLSamplerState> smp = rsm_linear_sampler(ctx);
    if (!ctx->fx_tried) {
        ctx->fx_tried = true;
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:ctx->def_color.pixelFormat
                                                                                      width:(NSUInteger)ctx->out_w
                                                                                     height:(NSUInteger)ctx->out_h
                                                                                  mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModePrivate;
        ctx->fx_out = [ctx->dev newTextureWithDescriptor:td];
        static int told;
        if (!ctx->fx_out) {
            rsm_log("downscaling %dx%d to %dx%d: no texture for it, a bilinear sample instead", ctx->w, ctx->h,
                    ctx->out_w, ctx->out_h);
        } else {
            ctx->fx_out.label = @"rsgl downscaled frame";
            if (told++ < 4)
                rsm_log("downscaling %dx%d to %dx%d at present (RS_METAL_SCALE: supersampling)", ctx->w, ctx->h,
                        ctx->out_w, ctx->out_h);
        }
    }
    id<MTLTexture> out = ctx->fx_out;
    if (out && out.width == drawable.width && out.height == drawable.height &&
        rsm_downscale_draw(ctx, out, ctx->def_color, smp))
        rsm_present_draw(ctx, drawable, out, ctx->present_sampler);
    else
        rsm_present_draw(ctx, drawable, ctx->def_color, smp);
}

// Present into the drawable: the framebuffer as it is, upscaled or downscaled.
static void rsm_present_frame(RSMContext *ctx, id<MTLTexture> drawable) {
    if (rsm_downscaling(ctx) && drawable.width != ctx->def_color.width) {
        rsm_downscale(ctx, drawable);
        return;
    }
    if (!rsm_upscaling(ctx) || drawable.width == ctx->def_color.width) {
        rsm_present_draw(ctx, drawable, ctx->def_color, ctx->present_sampler);
        return;
    }
    if (!ctx->fx_tried)
        rsm_upscale_setup(ctx);
#if RSM_HAVE_METALFX
    if (@available(macOS 13.0, *)) {
        id<MTLFXSpatialScaler> s = ctx->fx_scaler;
        if (s && ctx->fx_out.width == drawable.width && ctx->fx_out.height == drawable.height) {
            s.colorTexture = ctx->def_color;
            s.outputTexture = ctx->fx_out;
            [s encodeToCommandBuffer:rsm_cmd(ctx)];
            rsm_present_draw(ctx, drawable, ctx->fx_out, ctx->present_sampler);
            return;
        }
    }
#endif
    rsm_present_draw(ctx, drawable, ctx->def_color, ctx->linear_sampler);
}

void rsmtl_gfx_resize(rs_gfx_context *c, int w, int h) {
    RSMContext *ctx = (__bridge RSMContext *)c;
    if (!ctx || w <= 0 || h <= 0 || (w == ctx->w && h == ctx->h))
        return;
    @autoreleasepool {
        RSMContext *prev = rsm_tls;
        rsm_tls = ctx;
        rsm_end_pass(ctx);
        rsm_tls = prev;
        ctx->w = w;
        ctx->h = h;
        rsm_default_fb(ctx);
        ctx->fx_scaler = nil;  // made again for the new input size
        ctx->fx_out = nil;
        ctx->fx_tried = false;
        if (ctx->layer)
            ctx->layer.drawableSize = rsm_out_size(ctx);
        if (!ctx->draw_fb)
            ctx->fb_dirty = true;
    }
}

// RS_GL_SNAPSHOT_DIR=<dir>: the default framebuffer as PNG every RS_GL_SNAPSHOT_SECS
// (default 5) seconds at present, as nsgl_hook.m does for GL's flushBuffer; none once
// <dir>/stop exists (checked when one is due). The frame's command buffer copies the
// pixels into a buffer; the PNG is written on a background queue after it completes, so
// the render thread doesn't wait for the GPU or the encoder.
static dispatch_queue_t g_snap_queue;

static void rsm_snapshot_write(const uint8_t *px, int w, int h, NSString *path) {
    // GL rows are bottom-up; PNG is top-down
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef bc = CGBitmapContextCreate(NULL, (size_t)w, (size_t)h, 8, (size_t)w * 4, cs,
                                            (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
    if (bc) {
        uint8_t *dst = CGBitmapContextGetData(bc);
        for (int y = 0; y < h; y++)
            memcpy(dst + (size_t)y * (size_t)w * 4, px + (size_t)(h - 1 - y) * (size_t)w * 4, (size_t)w * 4);
        CGImageRef img = CGBitmapContextCreateImage(bc);
        CGImageDestinationRef d = CGImageDestinationCreateWithURL(
            (__bridge CFURLRef)[NSURL fileURLWithPath:path], CFSTR("public.png"), 1, NULL);
        if (d && img) {
            CGImageDestinationAddImage(d, img, NULL);
            CGImageDestinationFinalize(d);
        }
        if (d)
            CFRelease(d);
        if (img)
            CGImageRelease(img);
        CGContextRelease(bc);
    }
    CGColorSpaceRelease(cs);
}

static void rsm_snapshot_drain(void) {
    if (g_snap_queue)
        dispatch_sync(g_snap_queue, ^{});  // PNGs already queued
}

static void rsm_snapshot(RSMContext *ctx) {
    static const char *dir;
    static double every = 5, last;
    static int init;
    static unsigned long seq;
    if (!init) {
        init = 1;
        dir = getenv("RS_GL_SNAPSHOT_DIR");
        const char *secs = getenv("RS_GL_SNAPSHOT_SECS");
        if (secs && atof(secs) > 0)
            every = atof(secs);
        if (dir) {
            g_snap_queue = dispatch_queue_create(
                "rs.metal.snapshot", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
            atexit(rsm_snapshot_drain);
        }
    }
    if (!dir)
        return;
    double now = CFAbsoluteTimeGetCurrent();
    if (now - last < every)
        return;
    last = now;
    char stop[1024];
    snprintf(stop, sizeof stop, "%s/stop", dir);
    if (!access(stop, F_OK)) {
        dir = NULL;
        return;
    }
    int w = (int)ctx->def_color.width, h = (int)ctx->def_color.height;
    size_t row = (size_t)w * 4;
    id<MTLBuffer> buf = [ctx->dev newBufferWithLength:row * (size_t)h options:MTLResourceStorageModeShared];
    if (!buf)
        return;
    rsm_end_pass(ctx);  // pending clears land first
    id<MTLCommandBuffer> cb = rsm_cmd(ctx);
    id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
    [b copyFromTexture:ctx->def_color sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
              sourceSize:MTLSizeMake((NSUInteger)w, (NSUInteger)h, 1) toBuffer:buf destinationOffset:0
    destinationBytesPerRow:row destinationBytesPerImage:row * (size_t)h];
    [b endEncoding];
    NSString *path = [NSString stringWithFormat:@"%s/metal_%06lu.png", dir, seq++];
    dispatch_queue_t q = g_snap_queue;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
      if (done.status != MTLCommandBufferStatusCompleted)
          return;
      dispatch_async(q, ^{
        @autoreleasepool {
            rsm_snapshot_write(buf.contents, w, h, path);
        }
      });
    }];
}

void rsmtl_gfx_present(rs_gfx_context *c) {
    RSMContext *ctx = (__bridge RSMContext *)c;
    if (!ctx)
        return;
    @autoreleasepool {
        RSMContext *prev = rsm_tls;
        rsm_tls = ctx;
        rsm_snapshot(ctx);
        rsm_end_pass(ctx);
        rsm_texlog_frame();
        if (ctx->layer && ctx->colors_gen != atomic_load(&rsm_colors_g)) {
            ctx->colors_gen = atomic_load(&rsm_colors_g);
            rsm_layer_colors(ctx->layer);
        }
        if (ctx->layer) {
            id<CAMetalDrawable> d = [ctx->layer nextDrawable];
            if (d) {
                rsm_present_frame(ctx, d.texture);
#if !TARGET_OS_SIMULATOR  // the iOS simulator's drawables say nothing of when they were shown
                if (rsm_ft_on())
                    [d addPresentedHandler:^(id<MTLDrawable> shown) {
                      uint64_t t = shown.presentedTime > 0 ? rsm_ft_ticks(shown.presentedTime) : 0;
                      rs_gl_frametime_mark('P', t ? t : mach_absolute_time(), t ? t : mach_absolute_time(), 0, !t);
                    }];
#endif
                [rsm_cmd(ctx) presentDrawable:d];
            }
        }
        rsm_pt_frame(ctx, rsm_cmd(ctx));
        rsm_commit_ex(ctx, false, true);
        // The next frame starts with a fresh pass on the default framebuffer.
        ctx->fb_dirty = true;
        rsm_tls = prev;
    }
}

void rsmtl_gfx_lock(rs_gfx_context *c) {
    if (c)
        pthread_mutex_lock(&((__bridge RSMContext *)c)->lock);
}

void rsmtl_gfx_unlock(rs_gfx_context *c) {
    if (c)
        pthread_mutex_unlock(&((__bridge RSMContext *)c)->lock);
}

CGLContextObj rsmtl_gfx_cgl(rs_gfx_context *c) { return (CGLContextObj)c; }

// --- CGL ---------------------------------------------------------------------------
CGLError rsmtl_CGLLockContext(CGLContextObj c) {
    void *p = rsm_known(c) ? (void *)c : (__bridge void *)rsm_tls;
    if (!p)
        return kCGLBadContext;
    pthread_mutex_lock(&((__bridge RSMContext *)p)->lock);
    return kCGLNoError;
}

CGLError rsmtl_CGLUnlockContext(CGLContextObj c) {
    void *p = rsm_known(c) ? (void *)c : (__bridge void *)rsm_tls;
    if (!p)
        return kCGLBadContext;
    pthread_mutex_unlock(&((__bridge RSMContext *)p)->lock);
    return kCGLNoError;
}

CGLContextObj rsmtl_CGLGetCurrentContext(void) { return (CGLContextObj)(__bridge void *)rsm_tls; }

CGLError rsmtl_CGLSetCurrentContext(CGLContextObj c) {
    if (c && !rsm_known(c))
        return kCGLBadContext;
    rsm_tls = (__bridge RSMContext *)(void *)c;
    return kCGLNoError;
}

CGLError rsmtl_CGLFlushDrawable(CGLContextObj c) {
    void *p = rsm_known(c) ? (void *)c : (__bridge void *)rsm_tls;
    if (!p)
        return kCGLBadContext;
    rsmtl_gfx_present((rs_gfx_context *)p);
    return kCGLNoError;
}

// --- Errors, strings, sync ----------------------------------------------------------
GLenum rsmtl_glGetError(void) {
    RSM_CTX(GL_NO_ERROR)
    GLenum e = ctx->error;
    ctx->error = GL_NO_ERROR;
    return e;
}

// Apple's legacy 2.1 list (Apple M2, macOS 26), less what the Metal core doesn't
// provide (ARB assembly programs, fixed-function extras, geometry shaders, ...).
// The game checks EXT_bgra and EXT_texture_compression_s3tc; Scaleform checks
// GL_ARB_get_program_binary, which Apple doesn't list either.
static const char *const kExtensions[] = {
    "GL_ARB_color_buffer_float", "GL_ARB_depth_buffer_float", "GL_ARB_depth_texture",
    "GL_ARB_draw_elements_base_vertex", "GL_ARB_draw_instanced", "GL_ARB_fragment_shader",
    "GL_ARB_framebuffer_object", "GL_ARB_half_float_pixel", "GL_ARB_half_float_vertex",
    "GL_ARB_instanced_arrays", "GL_ARB_multitexture", "GL_ARB_shader_objects",
    "GL_ARB_shading_language_100", "GL_ARB_texture_border_clamp", "GL_ARB_texture_compression",
    "GL_ARB_texture_cube_map", "GL_ARB_texture_float", "GL_ARB_texture_mirrored_repeat",
    "GL_ARB_texture_non_power_of_two", "GL_ARB_texture_rg", "GL_ARB_vertex_array_bgra",
    "GL_ARB_vertex_buffer_object", "GL_ARB_vertex_shader", "GL_EXT_abgr", "GL_EXT_bgra",
    "GL_EXT_blend_color", "GL_EXT_blend_equation_separate", "GL_EXT_blend_func_separate",
    "GL_EXT_blend_minmax", "GL_EXT_blend_subtract", "GL_EXT_framebuffer_object",
    "GL_EXT_packed_depth_stencil", "GL_EXT_stencil_two_side", "GL_EXT_stencil_wrap",
    "GL_EXT_texture_compression_dxt1", "GL_EXT_texture_compression_s3tc",
    "GL_EXT_texture_filter_anisotropic", "GL_EXT_vertex_array_bgra", "GL_APPLE_packed_pixels",
    "GL_APPLE_vertex_array_object", "GL_ATI_separate_stencil", "GL_SGIS_generate_mipmap",
    "GL_SGIS_texture_edge_clamp", "GL_SGIS_texture_lod",
};
enum { RSM_N_EXT = sizeof kExtensions / sizeof kExtensions[0] };

int rsm_num_extensions(void) { return RSM_N_EXT; }

const GLubyte *rsmtl_glGetString(GLenum name) {
    RSM_CTX(NULL)
    static char renderer[128], extensions[4096];
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      snprintf(renderer, sizeof renderer, "%s", ctx->dev.name.UTF8String);
      size_t o = 0;
      for (int i = 0; i < RSM_N_EXT; i++)
          o += (size_t)snprintf(extensions + o, sizeof extensions - o, "%s ", kExtensions[i]);
    });
    switch (name) {
    case GL_VENDOR: return (const GLubyte *)"Apple";
    case GL_RENDERER: return (const GLubyte *)renderer;
    case GL_VERSION: return (const GLubyte *)"2.1 Metal - RS Re-ARMed";
    case GL_SHADING_LANGUAGE_VERSION: return (const GLubyte *)"1.20";
    case GL_EXTENSIONS: return (const GLubyte *)extensions;
    }
    rsm_error(ctx, GL_INVALID_ENUM);
    return NULL;
}

const GLubyte *rsmtl_glGetStringi(GLenum name, GLuint index) {
    RSM_CTX(NULL)
    if (name != GL_EXTENSIONS) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return NULL;
    }
    if (index >= RSM_N_EXT) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return NULL;
    }
    return (const GLubyte *)kExtensions[index];
}

void rsmtl_glFlush(void) {
    RSM_CTX()
    @autoreleasepool {
        rsm_commit(ctx, false);
    }
}

void rsmtl_glFinish(void) {
    RSM_CTX()
    @autoreleasepool {
        rsm_commit(ctx, true);
    }
}
