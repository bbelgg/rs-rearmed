// Vulkan core: the rules of the render API for mods (shims/include/rs_render.h; metal/mtl_render.m's counterpart, which
// says how it works). An upload of level 0 finds its rule by size and hash and keeps it on the texture; a draw that samples
// such a texture asks the rule what to do. New pixels, from any thread, wait here for the next draw.
#include "vk_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_RULES = 64, MAX_SIDE = 4096 };

struct rsm_rule {
    int w, h;  // 0: any size
    uint64_t hash;
    _Atomic bool hide;
    bool found;  // logged the first match
    // Under g_mu
    bool pending;       // new pixels, or back to the game's texture (rgba NULL)
    void *rgba;         // the mod's pixels
    int new_w, new_h;
    // The drawing thread's: them as an image, of that context; NULL: the game's texture
    RSMImage *im;
    RSMContext *ctx;
};

static struct rsm_rule g_rules[MAX_RULES];
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
_Atomic int rsm_render_rules;

rs_tex_rule *rsmtl_render_match(int w, int h, uint64_t hash) {
    if (w < 0 || h < 0)
        return NULL;
    struct rsm_rule *r = NULL;
    pthread_mutex_lock(&g_mu);
    int n = atomic_load(&rsm_render_rules);
    for (int i = 0; i < n && !r; i++)
        if (g_rules[i].w == w && g_rules[i].h == h && g_rules[i].hash == hash)
            r = &g_rules[i];
    if (!r && n < MAX_RULES) {
        r = &g_rules[n];
        r->w = w;
        r->h = h;
        r->hash = hash;
        atomic_store(&rsm_render_rules, n + 1);  // the rule is complete: an upload may read it
    }
    pthread_mutex_unlock(&g_mu);
    return (rs_tex_rule *)r;
}

int rsmtl_render_replace(rs_tex_rule *rule, int w, int h, const void *rgba) {
    struct rsm_rule *r = (struct rsm_rule *)rule;
    void *copy = NULL;
    if (!r)
        return -1;
    if (rgba) {
        if (w < 1 || h < 1 || w > MAX_SIDE || h > MAX_SIDE)
            return -1;
        size_t n = (size_t)w * (size_t)h * 4;
        if (!(copy = malloc(n)))
            return -1;
        memcpy(copy, rgba, n);
    }
    pthread_mutex_lock(&g_mu);
    void *old = r->rgba;
    r->rgba = copy;
    r->new_w = w;
    r->new_h = h;
    r->pending = true;
    pthread_mutex_unlock(&g_mu);
    free(old);
    return 0;
}

int rsmtl_render_hide(rs_tex_rule *rule, int on) {
    struct rsm_rule *r = (struct rsm_rule *)rule;
    if (!r)
        return -1;
    atomic_store(&r->hide, on != 0);
    return 0;
}

// The rule of an upload of level 0
static struct rsm_rule *rsm_rule_of(int w, int h, const void *data, size_t bytes) {
    int n = atomic_load(&rsm_render_rules);
    uint64_t hash = 0;  // (never one of rs_hash's)
    for (int i = 0; i < n; i++) {
        struct rsm_rule *r = &g_rules[i];
        if ((r->w || r->h) && (r->w != w || r->h != h))
            continue;
        hash = hash ? hash : rsm_hash(data, bytes);
        if (r->hash != hash)
            continue;
        if (!r->found) {
            r->found = true;
            fprintf(stderr, "[rs-gl] render: a rule found its texture, %dx%d, hash %016llx\n", w, h,
                    (unsigned long long)hash);
        }
        return r;
    }
    return NULL;
}

void rsm_tex_uploaded(RSMTexture *t, GLenum internal, GLenum format, GLenum type, int w, int h, const void *data,
                      size_t bytes) {
    if (rsm_texlog_on)
        rsm_texlog_upload(t, internal, format, type, w, h, data, bytes);
    t->rule = t->target == GL_TEXTURE_2D ? rsm_rule_of(w, h, data, bytes) : NULL;
}

RSMImage *rsm_rule_image(RSMContext *ctx, struct rsm_rule *r, bool *hide) {
    *hide |= atomic_load(&r->hide);
    pthread_mutex_lock(&g_mu);
    if (r->pending || (r->rgba && r->ctx != ctx)) {
        rsm_image_release(r->ctx, r->im);  // (it goes when the graphics card is done with it)
        r->im = NULL;
        r->ctx = ctx;
        r->pending = false;
        VkBuffer b;
        VkDeviceSize off;
        size_t n = (size_t)r->new_w * (size_t)r->new_h * 4;
        void *to = r->rgba ? rsm_transient_if(ctx, n, 16, &b, &off) : NULL;
        if (to && (r->im = rsm_image_new(ctx, VK_FORMAT_R8G8B8A8_UNORM, r->new_w, r->new_h, 1, false))) {
            memcpy(to, r->rgba, n);
            rsm_upload(ctx, r->im, 0, 0, 0, 0, r->new_w, r->new_h, b, off, n);
        }
    }
    RSMImage *im = r->im;
    pthread_mutex_unlock(&g_mu);
    return im;
}

void rsm_render_close(RSMContext *ctx) {
    pthread_mutex_lock(&g_mu);
    for (int i = 0; i < MAX_RULES; i++)
        if (g_rules[i].ctx == ctx) {
            rsm_image_release(ctx, g_rules[i].im);
            g_rules[i].im = NULL;
            g_rules[i].ctx = NULL;
        }
    pthread_mutex_unlock(&g_mu);
}
