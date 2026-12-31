// Vulkan core: contexts, name tables, maps, rs_gfx, CGL, strings and errors (metal/mtl_context.m's counterpart).
#include "vk_present.h"
#include "rs_hash.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

__thread RSMContext *rsm_tls;

void rsm_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("[rs-vk] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

double rsm_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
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

// --- Objects ----------------------------------------------------------------------
void *rsm_new(size_t size, int kind) {
    rsm_obj *o = calloc(1, size);
    if (!o)
        abort();
    o->refs = 1;
    o->kind = kind;
    return o;
}

void *rsm_retain(void *obj) {
    if (obj)
        ((rsm_obj *)obj)->refs++;
    return obj;
}

void rsm_release(void *obj) {
    rsm_obj *o = obj;
    if (!o || --o->refs)
        return;
    switch (o->kind) {
    case RSM_BUFFER: rsm_buffer_free(obj); break;
    case RSM_TEXTURE: rsm_texture_free(obj); break;
    case RSM_RENDERBUFFER: rsm_renderbuffer_free(obj); break;
    case RSM_FRAMEBUFFER: rsm_framebuffer_free(obj); break;
    case RSM_VERTEX_ARRAY: rsm_vertex_array_free(obj); break;
    case RSM_SHADER: rsm_shader_free(obj); break;
    case RSM_PROGRAM: rsm_program_free(obj); break;
    }
    free(obj);
}

// --- Name tables ---------------------------------------------------------------
GLuint rsm_names_alloc(rsm_names *t) {
    GLuint n = t->next ? t->next : 1;
    while (n < t->cap && t->objs[n])
        n++;
    t->next = n + 1;
    return n;
}

void rsm_names_set(rsm_names *t, GLuint n, void *obj) {
    if (!n)
        return;
    if (n >= t->cap) {
        // (a name far past any the tables hand out is not given a table that reaches it: as mtl_context.m has it)
        if (!obj || n >= RSM_NAMES_MAX)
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
    rsm_assign(&t->objs[n], obj);
    if (!obj && n < t->next)
        t->next = n;
}

void rsm_names_clear(rsm_names *t) {
    for (uint32_t i = 0; i < t->cap; i++)
        rsm_release(t->objs[i]);
    free(t->objs);
    memset(t, 0, sizeof *t);
}

// --- Hash map ---------------------------------------------------------------------
uint64_t rsm_hash(const void *p, size_t n) { return rs_hash(p, n); }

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
    n.vals = calloc(n.cap, sizeof(uint64_t));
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

uint64_t rsm_map_get(rsm_map *m, const void *key) {
    if (!m->cap)
        return 0;
    uint64_t h = rsm_hash(key, m->key_size);
    for (uint32_t j = (uint32_t)h & (m->cap - 1);; j = (j + 1) & (m->cap - 1)) {
        if (!m->hashes[j])
            return 0;
        if (m->hashes[j] == h && !memcmp(m->keys + (size_t)j * m->key_size, key, m->key_size))
            return m->vals[j];
    }
}

void rsm_map_put(rsm_map *m, const void *key, uint64_t val) {
    if ((m->count + 1) * 4 >= m->cap * 3)
        rsm_map_grow(m);
    uint64_t h = rsm_hash(key, m->key_size);
    uint32_t j = (uint32_t)h & (m->cap - 1);
    for (; m->hashes[j]; j = (j + 1) & (m->cap - 1))
        if (m->hashes[j] == h && !memcmp(m->keys + (size_t)j * m->key_size, key, m->key_size)) {
            m->vals[j] = val;
            return;
        }
    m->hashes[j] = h;
    memcpy(m->keys + (size_t)j * m->key_size, key, m->key_size);
    m->vals[j] = val;
    m->count++;
}

void rsm_map_free(rsm_map *m) {
    free(m->keys);
    free(m->hashes);
    free(m->vals);
    rsm_map_init(m, m->key_size);
}

// --- Contexts -------------------------------------------------------------------
static pthread_mutex_t g_ctx_lock = PTHREAD_MUTEX_INITIALIZER;
static RSMContext *g_ctxs[64];

static bool rsm_known(void *p) {
    bool ok = false;
    pthread_mutex_lock(&g_ctx_lock);
    for (int i = 0; i < 64; i++)
        ok |= p && (void *)g_ctxs[i] == p;
    pthread_mutex_unlock(&g_ctx_lock);
    return ok;
}
static int rsm_know(RSMContext *was, RSMContext *now) {  // how many there are then
    int n = 0;
    pthread_mutex_lock(&g_ctx_lock);
    for (int i = 0; i < 64; i++) {
        if (g_ctxs[i] == was) {
            g_ctxs[i] = now;
            was = (RSMContext *)&n;  // (the first alone)
        }
        n += g_ctxs[i] != NULL;
    }
    pthread_mutex_unlock(&g_ctx_lock);
    return n;
}

bool rsm_contexts_rest(double most) {
    bool all = true;
    for (int i = 0; i < 64; i++) {
        pthread_mutex_lock(&g_ctx_lock);
        RSMContext *ctx = g_ctxs[i];
        pthread_mutex_unlock(&g_ctx_lock);
        if (ctx && ctx->hand)
            all &= rsm_hand_wait(ctx, most);
    }
    return all;
}

int rsm_contexts(void) {
    int n = 0;
    pthread_mutex_lock(&g_ctx_lock);
    for (int i = 0; i < 64; i++)
        n += g_ctxs[i] != NULL;
    pthread_mutex_unlock(&g_ctx_lock);
    return n;
}

static bool rsm_default_fb(RSMContext *ctx) {
    rsm_image_release(ctx, ctx->def_color);
    rsm_image_release(ctx, ctx->def_ds);
    ctx->def_color = rsm_image_new(ctx, ctx->hdr ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM, ctx->w,
                                   ctx->h, 1, false);
    ctx->def_ds = rsm_image_depth(ctx, rsv.depth_stencil, ctx->w, ctx->h);
    ctx->fb_dirty = true;
    return ctx->def_color && ctx->def_ds;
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

RSMContext *rsm_context_new(int w, int h) {
    char why[256];
    if ((!rsv.dev && !rsv_host_open(why, sizeof why)) || !rsv_mem_open())
        return NULL;
    RSMContext *ctx = calloc(1, sizeof *ctx);
    if (!ctx)
        return NULL;
    ctx->serial = 1;
    ctx->w = w > 0 ? w : 1;
    ctx->h = h > 0 ? h : 1;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&ctx->lock, &a);
    pthread_mutexattr_destroy(&a);
    ctx->vao0 = ctx->vao = rsm_new(sizeof(RSMVertexArray), RSM_VERTEX_ARRAY);
    rsm_init_state(ctx);
    if (!rsm_pipes_open(ctx) || !rsm_ring_open(ctx) || !rsm_hdr_open(ctx) || !rsm_default_fb(ctx)) {
        rsm_log("no context of %d x %d: the graphics card is out of memory", ctx->w, ctx->h);
        rsmtl_gfx_destroy((rs_gfx_context *)ctx);
        return NULL;
    }
    rsm_know(NULL, ctx);
    return ctx;
}

void rsm_context_told(void) {
    static _Atomic int told;
    if (!told++)
        fprintf(stderr, "[rs-gl] renderer: %s\n", rsv.name);
}

rs_gfx_context *rsmtl_gfx_create_offscreen(int w, int h) {
    RSMContext *ctx = rsm_context_new(w, h);
    if (ctx)
        rsm_context_told();
    return (rs_gfx_context *)ctx;
}

void rsmtl_gfx_destroy(rs_gfx_context *c) {
    RSMContext *ctx = (RSMContext *)c;
    if (!ctx)
        return;
    RSMContext *prev = rsm_tls;
    rsm_tls = ctx;
    if (ctx->hand)
        rsm_commit(ctx, true);
    rsm_show_close(ctx);
    int left = rsm_know(ctx, NULL);
    if (rsm_stats()) {
        const rsm_shader_counts *c = &ctx->shaders;
        rsm_log("%d pipelines made in %.1f ms, the slowest in %.1f; %d of them in play, in %.1f ms; %u shaders, %llu "
                "frames", ctx->n_pipelines, ctx->pipeline_ms, ctx->pipeline_most, ctx->n_in_play, ctx->in_play_ms,
                ctx->modules.count, (unsigned long long)ctx->frame);
        rsm_log("shaders: %d from the disk, %d made (%d files no good), %.1f ms by the helpers; %d draws waited, %.1f ms, "
                "the longest %.1f; %d links in %.1f ms", c->kept, c->made, c->damaged, c->ms, c->waits, c->waited_ms,
                c->waited_most, c->links, c->links_ms);
        size_t now[RSV_M_KINDS], most[RSV_M_KINDS];
        rsv_mem_use(now, most);
        rsm_log("memory, MB at most (now): %zu (%zu) from the driver, for images %zu (%zu), buffers %zu (%zu) and the "
                "frames %zu "
                "(%zu); copies of buffers %zu (%zu)",
                most[RSV_M_DRIVER] >> 20, now[RSV_M_DRIVER] >> 20, most[RSV_M_IMAGES] >> 20, now[RSV_M_IMAGES] >> 20,
                most[RSV_M_BUFFERS] >> 20, now[RSV_M_BUFFERS] >> 20, most[RSV_M_FRAMES] >> 20, now[RSV_M_FRAMES] >> 20,
                most[RSV_M_COPIES] >> 20, now[RSV_M_COPIES] >> 20);
    }
    rsm_assign(&ctx->prog, NULL);
    rsm_names_clear(&ctx->framebuffers);
    rsm_names_clear(&ctx->vaos);
    rsm_names_clear(&ctx->objects);
    rsm_names_clear(&ctx->buffers);
    rsm_names_clear(&ctx->textures);
    rsm_names_clear(&ctx->renderbuffers);
    rsm_release(ctx->vao0);
    rsm_image_release(ctx, ctx->def_color);
    rsm_image_release(ctx, ctx->def_ds);
    rsm_image_release(ctx, ctx->own_copy);
    rsm_hdr_close(ctx);
    rsm_render_close(ctx);
    rsm_image_release(ctx, ctx->dummy_tex);
    rsm_image_release(ctx, ctx->dummy_cube);
    rsm_retired_sweep(ctx, true);
    rsm_ring_close(ctx);
    rsm_pipes_close(ctx);
    rsm_tls = prev == ctx ? NULL : prev;
    pthread_mutex_destroy(&ctx->lock);
    free(ctx);
    // With the validation layer the device goes with the last context, and the layer names whatever was never freed.
    // (Else it stays, until the process ends.)
    const char *stats = getenv("RS_VK_VALIDATE");
    if (!left && stats && *stats && *stats != '0') {
        rsv_mem_close();
        rsv_host_close();
    }
}

void rsmtl_gfx_make_current(rs_gfx_context *c) { rsm_tls = (RSMContext *)c; }
rs_gfx_context *rsmtl_gfx_current(void) { return (rs_gfx_context *)rsm_tls; }

void rsmtl_gfx_resize(rs_gfx_context *c, int w, int h) {
    RSMContext *ctx = (RSMContext *)c;
    if (!ctx || w <= 0 || h <= 0 || (w == ctx->w && h == ctx->h))
        return;
    rsm_end_pass(ctx);
    rsm_show_resized(ctx);
    ctx->w = w;
    ctx->h = h;
    if (!rsm_default_fb(ctx))
        rsm_stop("the graphics card has no memory left for the window's picture");
}

static void rsm_frame_end(RSMContext *ctx, RSMImage *pic, bool top) {
    rsm_texlog_frame();
    ctx->list.whole = true;
    if (ctx->show)
        rsm_present(ctx, pic, top);
    else
        rsm_commit(ctx, false);
    ctx->list.whole = false;  // (one with nothing in it wasn't handed over)
    ctx->list.begins = true;
    ctx->frame++;
    ctx->fb_dirty = true;  // the next frame starts with a pass of its own
}

void rsmtl_gfx_present(rs_gfx_context *c) {
    RSMContext *ctx = (RSMContext *)c;
    if (ctx)
        rsm_frame_end(ctx, ctx->def_color, false);
}

int rsmtl_gfx_present_texture(rs_gfx_context *c, unsigned tex, int top_down) {
    RSMContext *ctx = (RSMContext *)c;
    RSMTexture *t = ctx && ctx->show && !ctx->show->game_color ? rsm_get(&ctx->textures, tex) : NULL;
    if (!t || !t->img || t->target != GL_TEXTURE_2D || t->img->levels != 1 || rsm_fmt_compressed(t->img->fmt) ||
        rsm_fmt_depth_stencil(t->img->fmt) || (t->swz != RSM_SWZ_NONE && t->swz != RSM_SWZ_RGB1))
        return 0;
    rsm_frame_end(ctx, t->img, top_down);
    return 1;
}

int rsmtl_gfx_set_switch(const char *name, const char *value) {
    if (!strcmp(name, "RS_METAL_MSAA"))
        rsm_set_msaa(value);
    else if (!strcmp(name, "RS_METAL_ANISO"))
        rsm_set_aniso(value);
    else
        return rsm_show_switch(name, value);
    rsm_log("%s=%s from now on", name, *value ? value : "(its default)");
    return 1;
}

void rsmtl_gfx_lock(rs_gfx_context *c) {
    if (c)
        pthread_mutex_lock(&((RSMContext *)c)->lock);
}
void rsmtl_gfx_unlock(rs_gfx_context *c) {
    if (c)
        pthread_mutex_unlock(&((RSMContext *)c)->lock);
}
CGLContextObj rsmtl_gfx_cgl(rs_gfx_context *c) { return (CGLContextObj)c; }

// --- CGL ---------------------------------------------------------------------------
static RSMContext *rsm_cgl(CGLContextObj c) { return rsm_known((void *)c) ? (RSMContext *)c : rsm_tls; }

CGLError rsmtl_CGLLockContext(CGLContextObj c) {
    RSMContext *ctx = rsm_cgl(c);
    if (!ctx)
        return kCGLBadContext;
    pthread_mutex_lock(&ctx->lock);
    return kCGLNoError;
}
CGLError rsmtl_CGLUnlockContext(CGLContextObj c) {
    RSMContext *ctx = rsm_cgl(c);
    if (!ctx)
        return kCGLBadContext;
    pthread_mutex_unlock(&ctx->lock);
    return kCGLNoError;
}
CGLContextObj rsmtl_CGLGetCurrentContext(void) { return (CGLContextObj)rsm_tls; }
CGLError rsmtl_CGLSetCurrentContext(CGLContextObj c) {
    if (c && !rsm_known((void *)c))
        return kCGLBadContext;
    rsm_tls = (RSMContext *)c;
    return kCGLNoError;
}

// --- Errors, strings, sync ----------------------------------------------------------
GLenum rsmtl_glGetError(void) {
    RSM_CTX(GL_NO_ERROR)
    GLenum e = ctx->error;
    ctx->error = GL_NO_ERROR;
    return e;
}

// Word for word the Metal core's answers (mtl_context.m), so that both games take the paths they take on the Mac.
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

static char g_extensions[4096];
static void rsm_join_extensions(void) {
    size_t o = 0;
    for (int i = 0; i < RSM_N_EXT; i++)
        o += (size_t)snprintf(g_extensions + o, sizeof g_extensions - o, "%s ", kExtensions[i]);
}

const GLubyte *rsmtl_glGetString(GLenum name) {
    RSM_CTX(NULL)
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    switch (name) {
    case GL_VENDOR: return (const GLubyte *)"Apple";
    case GL_RENDERER: return (const GLubyte *)rsv.props.deviceName;
    case GL_VERSION: return (const GLubyte *)"2.1 Metal - RS Re-ARMed";
    case GL_SHADING_LANGUAGE_VERSION: return (const GLubyte *)"1.20";
    case GL_EXTENSIONS:
        pthread_once(&once, rsm_join_extensions);
        return (const GLubyte *)g_extensions;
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
    rsm_commit(ctx, false);
}

void rsmtl_glFinish(void) {
    RSM_CTX()
    rsm_commit(ctx, true);
}
