// Vulkan core: textures: their parameters and samplers, storage, uploads, reads (metal/mtl_objects.m's counterpart).
#include "vk_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static size_t rsm_unpack_bytes(RSMContext *ctx, GLenum format, GLenum type, int w, int h) {
    return rsm_image_bytes(format, type, w, h, ctx->unpack_row_length, ctx->unpack_alignment, ctx->unpack_skip_rows,
                           ctx->unpack_skip_pixels);
}

// --- Textures ---------------------------------------------------------------------
static RSMTexture *rsm_texture(RSMContext *ctx, GLuint name) {
    RSMTexture *t = rsm_get(&ctx->textures, name);
    if (!t && name) {
        t = rsm_new(sizeof *t, RSM_TEXTURE);
        t->p = (rsm_texparams){GL_NEAREST_MIPMAP_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT, GL_REPEAT,
                               GL_NONE, GL_LEQUAL, 1, -1000, 1000, 0, 0, 1000};
        rsm_names_set(&ctx->textures, name, t);
        rsm_release(t);  // (the table's now)
        t = rsm_get(&ctx->textures, name);
    }
    return t;
}

void rsm_texture_free(RSMTexture *t) {
    if (t->video)
        rsm_hdr_no_video(rsm_tls, t);
    rsm_image_release(rsm_tls, t->img);
}

void rsmtl_glGenTextures(GLsizei n, GLuint *textures) {
    RSM_CTX()
    if (n < 0) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    for (GLsizei i = 0; i < n; i++) {
        textures[i] = rsm_names_alloc(&ctx->textures);
        rsm_texture(ctx, textures[i]);
    }
}

void rsmtl_glDeleteTextures(GLsizei n, const GLuint *textures) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        GLuint t = textures[i];
        if (!t || !rsm_get(&ctx->textures, t))
            continue;
        for (int u = 0; u < RSM_MAX_UNITS; u++) {
            if (ctx->tex2d[u] == t)
                ctx->tex2d[u] = 0;
            if (ctx->texcube[u] == t)
                ctx->texcube[u] = 0;
        }
        rsm_detach(ctx, rsm_get(&ctx->textures, t));
        rsm_names_set(&ctx->textures, t, NULL);
    }
}

GLboolean rsmtl_glIsTexture(GLuint texture) {
    RSM_CTX(GL_FALSE)
    RSMTexture *t = rsm_get(&ctx->textures, texture);
    return t && t->bound;
}

void rsmtl_glActiveTexture(GLenum texture) {
    RSM_CTX()
    if (texture < GL_TEXTURE0 || texture >= GL_TEXTURE0 + RSM_MAX_UNITS) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    ctx->active_unit = (int)(texture - GL_TEXTURE0);
}

void rsmtl_glBindTexture(GLenum target, GLuint texture) {
    RSM_CTX()
    GLuint *slot;
    if (target == GL_TEXTURE_1D)  // a 2D texture of height 1 (the translator's sampler1D)
        target = GL_TEXTURE_2D;
    if (target == GL_TEXTURE_2D)
        slot = &ctx->tex2d[ctx->active_unit];
    else if (target == GL_TEXTURE_CUBE_MAP)
        slot = &ctx->texcube[ctx->active_unit];
    else {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (texture == *slot)  // (a deleted texture leaves its units: this one is there)
        return;
    if (texture) {
        RSMTexture *t = rsm_get(&ctx->textures, texture);
        if (!t && !(t = rsm_texture(ctx, texture)))
            return;
        if (t->target && t->target != target) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
        t->target = target;
        t->bound = true;
    }
    *slot = texture;
}

static RSMTexture *rsm_bound_texture(RSMContext *ctx, GLenum target, int *face) {
    *face = 0;
    if (target == GL_TEXTURE_1D)
        target = GL_TEXTURE_2D;
    GLuint name;
    if (target == GL_TEXTURE_2D)
        name = ctx->tex2d[ctx->active_unit];
    else if (target == GL_TEXTURE_CUBE_MAP)
        name = ctx->texcube[ctx->active_unit];
    else if (target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z) {
        name = ctx->texcube[ctx->active_unit];
        *face = (int)(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
    } else {
        rsm_error(ctx, GL_INVALID_ENUM);
        return NULL;
    }
    RSMTexture *t = rsm_get(&ctx->textures, name);
    if (!t)
        rsm_error(ctx, GL_INVALID_OPERATION);  // texture object 0: not supported
    return t;
}

// --- Texture parameters / samplers ------------------------------------------------------
static void rsm_tex_param(RSMContext *ctx, GLenum target, GLenum pname, float v) {
    int face;
    if (target != GL_TEXTURE_2D && target != GL_TEXTURE_CUBE_MAP && target != GL_TEXTURE_1D) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    rsm_texparams p = t->p;
    GLenum e = v > 0 ? (GLenum)v : 0;
    switch (pname) {
    case GL_TEXTURE_MIN_FILTER: p.min_filter = e; break;
    case GL_TEXTURE_MAG_FILTER: p.mag_filter = e; break;
    case GL_TEXTURE_WRAP_S: p.wrap_s = e; break;
    case GL_TEXTURE_WRAP_T: p.wrap_t = e; break;
    case GL_TEXTURE_WRAP_R: p.wrap_r = e; break;
    case GL_TEXTURE_COMPARE_MODE: p.compare_mode = e; break;
    case GL_TEXTURE_COMPARE_FUNC: p.compare_func = e; break;
    case GL_TEXTURE_MAX_ANISOTROPY_EXT: p.max_aniso = v < 1 ? 1 : v > 16 ? 16 : v; break;
    case GL_TEXTURE_MIN_LOD: p.min_lod = v; break;
    case GL_TEXTURE_MAX_LOD: p.max_lod = v; break;
    case GL_TEXTURE_BASE_LEVEL: p.base_level = (GLint)v; break;
    case GL_TEXTURE_MAX_LEVEL: p.max_level = (GLint)v; break;
    case GL_TEXTURE_LOD_BIAS: p.lod_bias = v; break;
    case GL_GENERATE_MIPMAP: case GL_TEXTURE_PRIORITY:
    case GL_DEPTH_TEXTURE_MODE: case GL_TEXTURE_STORAGE_HINT_APPLE:
        return;  // accepted, and nothing to do
    default:
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (memcmp(&p, &t->p, sizeof p)) {
        t->p = p;
        t->sampler.smp = VK_NULL_HANDLE;
    }
}

void rsmtl_glTexParameteri(GLenum target, GLenum pname, GLint param) {
    RSM_CTX()
    rsm_tex_param(ctx, target, pname, (float)param);
}

void rsmtl_glTexParameterf(GLenum target, GLenum pname, GLfloat param) {
    RSM_CTX()
    rsm_tex_param(ctx, target, pname, param);
}

void rsmtl_glTexParameteriv(GLenum target, GLenum pname, const GLint *params) {
    RSM_CTX()
    if (pname != GL_TEXTURE_BORDER_COLOR)
        rsm_tex_param(ctx, target, pname, (float)params[0]);
}

void rsmtl_glTexParameterfv(GLenum target, GLenum pname, const GLfloat *params) {
    RSM_CTX()
    if (pname != GL_TEXTURE_BORDER_COLOR)
        rsm_tex_param(ctx, target, pname, params[0]);
}

void rsmtl_glGetTexParameteriv(GLenum target, GLenum pname, GLint *params) {
    RSM_CTX()
    int face;
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    switch (pname) {
    case GL_TEXTURE_MIN_FILTER: *params = (GLint)t->p.min_filter; break;
    case GL_TEXTURE_MAG_FILTER: *params = (GLint)t->p.mag_filter; break;
    case GL_TEXTURE_WRAP_S: *params = (GLint)t->p.wrap_s; break;
    case GL_TEXTURE_WRAP_T: *params = (GLint)t->p.wrap_t; break;
    case GL_TEXTURE_WRAP_R: *params = (GLint)t->p.wrap_r; break;
    case GL_TEXTURE_COMPARE_MODE: *params = (GLint)t->p.compare_mode; break;
    case GL_TEXTURE_COMPARE_FUNC: *params = (GLint)t->p.compare_func; break;
    case GL_TEXTURE_MAX_ANISOTROPY_EXT: *params = (GLint)t->p.max_aniso; break;
    case GL_TEXTURE_MIN_LOD: *params = (GLint)t->p.min_lod; break;
    case GL_TEXTURE_MAX_LOD: *params = (GLint)t->p.max_lod; break;
    case GL_TEXTURE_LOD_BIAS: *params = (GLint)t->p.lod_bias; break;
    case GL_TEXTURE_BASE_LEVEL: *params = t->p.base_level; break;
    case GL_TEXTURE_MAX_LEVEL: *params = t->p.max_level; break;
    default: rsm_error(ctx, GL_INVALID_ENUM);
    }
}

void rsmtl_glGetTexParameterfv(GLenum target, GLenum pname, GLfloat *params) {
    RSM_CTX()
    if (pname == GL_TEXTURE_MAX_ANISOTROPY_EXT || pname == GL_TEXTURE_MIN_LOD || pname == GL_TEXTURE_MAX_LOD ||
        pname == GL_TEXTURE_LOD_BIAS) {
        int face;
        RSMTexture *t = rsm_bound_texture(ctx, target, &face);
        if (t)
            *params = pname == GL_TEXTURE_MAX_ANISOTROPY_EXT ? t->p.max_aniso
                      : pname == GL_TEXTURE_MIN_LOD          ? t->p.min_lod
                      : pname == GL_TEXTURE_LOD_BIAS         ? t->p.lod_bias
                                                             : t->p.max_lod;
        return;
    }
    GLint v = 0;
    rsmtl_glGetTexParameteriv(target, pname, &v);
    *params = (GLfloat)v;
}

static VkSamplerAddressMode rsm_wrap(GLenum w) {
    switch (w) {
    case GL_CLAMP_TO_EDGE: case GL_CLAMP: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case GL_MIRRORED_REPEAT: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case GL_CLAMP_TO_BORDER: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    }
    return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

// RS_METAL_ANISO=N (1-16, default 16): the least anisotropy of a trilinear or bilinear mipmapped
// texture, more than the game asks for (1 to 4); 1 keeps the game's own. The note highway and the
// strings are seen at a shallow angle, where plain mipmapping blurs them along their length.
// As the process started, or as rsm_set_aniso last set it: each texture's sampler is then made again (rsm_aniso_gen).
static _Atomic int rsm_aniso_v;  // 0 before it is read
static _Atomic unsigned rsm_aniso_g;

static int rsm_aniso_value(const char *e) {
    int n = e && *e ? atoi(e) : 16;
    return n < 1 ? 1 : n > 16 ? 16 : n;
}

unsigned rsm_aniso_gen(void) { return atomic_load(&rsm_aniso_g); }

void rsm_set_aniso(const char *v) {
    if (atomic_exchange(&rsm_aniso_v, rsm_aniso_value(v)) != rsm_aniso_value(v))
        atomic_fetch_add(&rsm_aniso_g, 1);
}

static int rsm_aniso_min(void) {
    int v = atomic_load(&rsm_aniso_v);
    if (!v) {
        int was = 0;
        atomic_compare_exchange_strong(&rsm_aniso_v, &was, rsm_aniso_value(getenv("RS_METAL_ANISO")));
        v = atomic_load(&rsm_aniso_v);
    }
    return v;
}

void rsm_texture_sampler(RSMContext *ctx, RSMTexture *t) {
    const rsm_texparams *p = &t->p;
    // (its generation before the anisotropy: one changed in between makes this sampler out of date, not current)
    unsigned gen = rsm_aniso_gen();
    // Levels the sampler may use: GL_TEXTURE_MAX_LEVEL, and level 0 only when the
    // min filter has no mipmaps.
    bool mip = p->min_filter != GL_NEAREST && p->min_filter != GL_LINEAR;
    float max_lod = fminf(p->max_lod, (float)(p->max_level - p->base_level));
    float min_lod = fmaxf(p->min_lod, 0);
    if (!mip)
        max_lod = 0;
    int aniso = (int)p->max_aniso;
    if (mip && max_lod > 0 && p->min_filter != GL_NEAREST_MIPMAP_NEAREST && p->min_filter != GL_NEAREST_MIPMAP_LINEAR &&
        aniso < rsm_aniso_min())
        aniso = rsm_aniso_min();
    if (!rsv.aniso || aniso < 1)
        aniso = 1;
    // (the bias in steps of 1/256, as fine as graphics cards have it: the Mac game asks for -0.26, and at -0.25 some of
    // its textures come from another level)
    float most = fminf(rsv.props.limits.maxSamplerLodBias, 7.75f);
    int bias = (int)lrintf(fminf(fmaxf(p->lod_bias, -most), most) * 256);
    uint64_t key = (uint64_t)(p->min_filter & 0xF) | (uint64_t)(p->mag_filter & 0xF) << 4 |
                   (uint64_t)rsm_wrap(p->wrap_s) << 8 | (uint64_t)rsm_wrap(p->wrap_t) << 12 |
                   (uint64_t)rsm_wrap(p->wrap_r) << 16 | (uint64_t)(aniso & 31) << 20 |
                   (uint64_t)(p->compare_mode == GL_COMPARE_R_TO_TEXTURE ? (p->compare_func & 7) + 1 : 0) << 25 |
                   (uint64_t)((int)fminf(fmaxf(min_lod * 4, 0), 255)) << 32 |
                   (uint64_t)((int)fminf(fmaxf(max_lod * 4, 0), 255)) << 40 | (uint64_t)(bias & 0xFFF) << 48;
    uint32_t have = (uint32_t)rsm_map_get(&ctx->samplers, &key);
    if (!have) {
        bool min_linear = p->min_filter == GL_LINEAR || p->min_filter == GL_LINEAR_MIPMAP_NEAREST ||
                          p->min_filter == GL_LINEAR_MIPMAP_LINEAR;
        bool mip_linear = p->min_filter == GL_NEAREST_MIPMAP_LINEAR || p->min_filter == GL_LINEAR_MIPMAP_LINEAR;
        VkSamplerCreateInfo ci = {
            VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .minFilter = min_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
            .magFilter = p->mag_filter == GL_NEAREST ? VK_FILTER_NEAREST : VK_FILTER_LINEAR,
            .mipmapMode = mip_linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
            .addressModeU = rsm_wrap(p->wrap_s),
            .addressModeV = rsm_wrap(p->wrap_t),
            .addressModeW = rsm_wrap(p->wrap_r),
            .mipLodBias = (float)bias / 256,
            .anisotropyEnable = aniso > 1,
            .maxAnisotropy = fminf((float)aniso, rsv.props.limits.maxSamplerAnisotropy),
            .compareEnable = p->compare_mode == GL_COMPARE_R_TO_TEXTURE,
            .compareOp = (VkCompareOp)(p->compare_func - GL_NEVER),
            .minLod = min_lod,
            // (without mipmaps, not 0: Vulkan then takes the magnifying filter for everything)
            .maxLod = !mip ? 0.25f : max_lod < min_lod ? min_lod : max_lod,
            .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK};
        rsm_sampler s = {.uid = ctx->smps.n + 1};
        VkResult r = vk.vkCreateSampler(rsv.dev, &ci, NULL, &s.smp);
        if (r)
            rsm_stop("the graphics card's driver has no memory left for a sampler (%d)", r);
        *rsm_push(&ctx->smps) = s;
        rsm_map_put(&ctx->samplers, &key, have = s.uid);
    }
    t->sampler = ctx->smps.v[have - 1];
    t->sampler_gen = gen;
}

// --- Texture storage ----------------------------------------------------------------
static int rsm_full_levels(int w, int h) {
    int m = w > h ? w : h, n = 1;
    while (m > 1) {
        m >>= 1;
        n++;
    }
    return n;
}

// The same texture with LEVELS levels, and what it had.
static void rsm_tex_grow(RSMContext *ctx, RSMTexture *t, int levels) {
    rsm_end_pass(ctx);  // (a clear still to come on it is something it has)
    RSMImage *old = t->img, *n = rsm_image_new(ctx, t->fmt, t->w, t->h, levels, t->target == GL_TEXTURE_CUBE_MAP);
    if (!n)
        return;
    if ((!old->filled || old->filled == ctx->serial) && old->used != ctx->serial) {
        // All it has is uploads in front of this list: they go into the new one instead
        for (uint32_t i = 0; old->up_serial == ctx->serial && i < ctx->list.front.n; i++)
            if (ctx->list.front.v[i].dst == old)
                ctx->list.front.v[i].dst = n;
        n->filled = old->filled, n->up_serial = old->up_serial, n->up_batch = old->up_batch, n->up_where = old->up_where;
        n->up_x0 = old->up_x0, n->up_y0 = old->up_y0, n->up_x1 = old->up_x1, n->up_y1 = old->up_y1;
    } else {
        for (int l = 0; l < t->levels && l < levels; l++)
            for (int s = 0; s < n->slices && t->defined >> l & 1; s++) {
                rsm_copy c = {.kind = RSM_C_IMAGE, .src = old, .dst = n, .aspect = old->aspect, .level = l, .slice = s,
                              .w = old->w >> l ? old->w >> l : 1, .h = old->h >> l ? old->h >> l : 1};
                rsm_add_copy(ctx, &c);
            }
    }
    rsm_image_release(ctx, old);
    t->img = n;
    t->levels = levels;
    // New storage: a framebuffer with it attached must render into the new image.
    rsm_fb_changed(ctx);
}

// Make storage for (level, w, h) of `fmt`. Level 0 decides the texture; other
// levels grow the mip chain when needed.
static bool rsm_tex_define(RSMContext *ctx, RSMTexture *t, int level, GLenum internal,
                           const rsm_texfmt *f, int w, int h) {
    if (level == 0) {
        t->rule = NULL;  // an upload that follows finds its own
        t->hdr = 0;
        bool same = t->img && t->fmt == f->fmt && t->w == w && t->h == h && t->swz == f->swz;
        if (!same) {
            // Keep the mip chain only for the same size (a format change): a smaller level 0
            // can't hold the old level count.
            int levels = t->img && t->levels > 1 && t->w == w && t->h == h ? t->levels : 1;
            t->fmt = f->fmt;
            t->swz = f->swz;
            t->w = w;
            t->h = h;
            rsm_fb_changed(ctx);  // a render target may be replaced
            rsm_image_release(ctx, t->img);
            t->img = rsm_image_new(ctx, f->fmt, w, h, levels, t->target == GL_TEXTURE_CUBE_MAP);
            t->levels = levels;
            t->defined = 0;
        }
        t->internal = internal;
        t->defined |= 1;
        return t->img != NULL;
    }
    if (!t->img) {
        // A mip level before level 0: size the texture from it.
        rsm_texfmt f0 = *f;
        if (!rsm_tex_define(ctx, t, 0, internal, &f0, w << level, h << level))
            return false;
        t->defined = 0;
    }
    int lw = t->w >> level, lh = t->h >> level;
    if ((lw ? lw : 1) != w || (lh ? lh : 1) != h || f->fmt != t->fmt) {
        rsm_log("mip level %d of a %dx%d texture is %dx%d: ignored", level, t->w, t->h, w, h);
        return false;
    }
    if (level >= t->levels)
        rsm_tex_grow(ctx, t, rsm_full_levels(t->w, t->h));
    t->defined |= 1u << level;
    return level < t->levels;
}

// Write a region: through the ring, in front of the list where it may go (rsm_upload).
static void rsm_tex_write(RSMContext *ctx, RSMTexture *t, int level, int slice, int x, int y, int w, int h,
                          const void *bytes, size_t pitch) {
    if (!t->img || w <= 0 || h <= 0)
        return;
    bool comp = rsm_fmt_compressed(t->fmt);
    size_t rows = comp ? (size_t)(h + 3) / 4 : (size_t)h;
    size_t row = (comp ? ((size_t)w + 3) / 4 : (size_t)w) * rsm_fmt_bytes(t->fmt);
    for (size_t at = 0, n; at < rows; at += n) {  // (all at once)
        VkBuffer b;
        VkDeviceSize off;
        n = rows - at;
        uint8_t *d = rsm_transient_if(ctx, row * n, 16, &b, &off);
        if (!d) {  // (no memory for that: in pieces, through what every list has)
            rsm_room(ctx);
            n = n < RSM_CHUNK / row ? n : RSM_CHUNK / row;
            d = rsm_transient(ctx, row * n, 16, &b, &off);
        }
        for (size_t i = 0; i < n; i++)
            memcpy(d + i * row, (const uint8_t *)bytes + (at + i) * pitch, row);
        const int each = comp ? 4 : 1, y0 = (int)at * each, rest = h - y0;
        rsm_upload(ctx, t->img, level, slice, x, y + y0, w, (int)n * each < rest ? (int)n * each : rest, b, off,
                   row * n);
    }
}

void rsmtl_glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
                        GLint border, GLenum format, GLenum type, const GLvoid *pixels) {
    RSM_CTX()
    int face;
    if (target == GL_TEXTURE_CUBE_MAP) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    // level: 16384 texels have 15 levels; one past them would be a shift past the size's bits (rsm_tex_define)
    if (level < 0 || level > 14 || width < 0 || height < 0 || border != 0 || width > 16384 || height > 16384) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    rsm_texfmt f;
    if (!rsm_choose_format((GLenum)internalformat, format, &f) || f.compressed) {
        rsm_bad_enum(ctx, "glTexImage2D internalformat", (GLenum)internalformat);
        return;
    }
    if (pixels && !rsm_pixel_size(format, type)) {
        rsm_bad_enum(ctx, "glTexImage2D format", format);
        rsm_log("glTexImage2D: type 0x%04x", type);
        return;
    }
    if (!width || !height)
        return;
    if (ctx->pixel_unpack_buffer &&
        !(pixels = rsm_unpack_ptr(ctx, pixels, rsm_unpack_bytes(ctx, format, type, width, height))))
        return;
    if (ctx->hdr && !level && t->target == GL_TEXTURE_2D)
        rsm_hdr_given(ctx, t, format, type, width, height, pixels != NULL);
    if (!rsm_tex_define(ctx, t, level, (GLenum)internalformat, &f, width, height) || !pixels || f.stencil)
        return;
    if (level == 0)
        RSM_TEX_UPLOADED(t, (GLenum)internalformat, format, type, width, height, pixels,
                         rsm_unpack_bytes(ctx, format, type, width, height));
    size_t pitch;
    void *owned;
    const void *src = rsm_unpack(ctx, pixels, width, height, format, type, t->fmt, t->swz, &pitch, &owned);
    rsm_tex_write(ctx, t, level, face, 0, 0, width, height, src, pitch);
    free(owned);
}

void rsmtl_glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width,
                           GLsizei height, GLenum format, GLenum type, const GLvoid *pixels) {
    RSM_CTX()
    int face;
    if (target == GL_TEXTURE_CUBE_MAP) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    if (!t->img || level < 0 || level >= t->levels || !(t->defined & (1u << level))) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    int lw = t->w >> level, lh = t->h >> level;
    lw = lw ? lw : 1;
    lh = lh ? lh : 1;
    if (xoffset < 0 || yoffset < 0 || width < 0 || height < 0 || xoffset + width > lw || yoffset + height > lh) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (rsm_fmt_compressed(t->fmt) || rsm_fmt_depth_stencil(t->fmt) || !rsm_pixel_size(format, type)) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    if (!width || !height)
        return;
    pixels = rsm_unpack_ptr(ctx, pixels, rsm_unpack_bytes(ctx, format, type, width, height));
    if (!pixels)
        return;
    // Learn & Play defines a level empty and fills it here: that is its upload. Part of level 0 is another content.
    if (level == 0 && !xoffset && !yoffset && width == lw && height == lh) {
        if (ctx->hdr && t->target == GL_TEXTURE_2D)
            rsm_hdr_filled(ctx, t);
        RSM_TEX_UPLOADED(t, t->internal, format, type, width, height, pixels,
                         rsm_unpack_bytes(ctx, format, type, width, height));
    } else {
        if (level == 0)
            t->rule = NULL;
        if (rsm_texlog_on)
            rsm_texlog_update(t);
    }
    size_t pitch;
    void *owned;
    const void *src = rsm_unpack(ctx, pixels, width, height, format, type, t->fmt, t->swz, &pitch, &owned);
    rsm_tex_write(ctx, t, level, face, xoffset, yoffset, width, height, src, pitch);
    free(owned);
}

void rsmtl_glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei width,
                                  GLsizei height, GLint border, GLsizei imageSize, const GLvoid *data) {
    RSM_CTX()
    int face;
    if (target == GL_TEXTURE_CUBE_MAP) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    rsm_texfmt f;
    if (!rsm_is_dxt(internalformat) || !rsm_choose_format(internalformat, 0, &f)) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (level < 0 || level > 14 || width <= 0 || height <= 0 || border != 0 || width > 16384 || height > 16384) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    VkFormat bc = f.fmt;
    size_t pitch = (size_t)(width + 3) / 4 * rsm_fmt_bytes(f.fmt);
    size_t need = pitch * (size_t)((height + 3) / 4);
    if ((size_t)imageSize < need) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (ctx->pixel_unpack_buffer && !(data = rsm_unpack_ptr(ctx, data, need)))
        return;
    bool decode = !rsv.bc;
    if (decode) {
        static _Atomic int told;
        if (!told++)
            rsm_log("this graphics card can't sample S3TC textures: they are unpacked, 4 to 8 times as large");
        rsm_bc_as_rgba(&f);
    }
    if (t->video && !level)
        rsm_hdr_no_video(ctx, t);
    if (!rsm_tex_define(ctx, t, level, internalformat, &f, width, height) || !data)
        return;
    if (level == 0)
        RSM_TEX_UPLOADED(t, internalformat, 0, 0, width, height, data, need);
    uint8_t *rgba = decode ? rsm_bc_expand(data, bc, width, height, pitch) : NULL;
    if (!decode)
        rsm_tex_write(ctx, t, level, face, 0, 0, width, height, data, pitch);
    else if (rgba)
        rsm_tex_write(ctx, t, level, face, 0, 0, width, height, rgba, (size_t)width * 4);
    free(rgba);
}

void rsmtl_glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width,
                                     GLsizei height, GLenum format, GLsizei imageSize, const GLvoid *data) {
    RSM_CTX()
    int face;
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    if (level < 0 || xoffset < 0 || yoffset < 0 || width < 0 || height < 0 || imageSize < 0) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    // a DXT texture this GPU can't sample is RGBA8 here, decoded at each upload (rsv.bc)
    rsm_texfmt bcf;
    bool decoded = t->img && !rsm_fmt_compressed(t->fmt) && rsm_is_dxt(t->internal) &&
                   rsm_choose_format(t->internal, 0, &bcf);
    if (!t->img || !(rsm_fmt_compressed(t->fmt) || decoded) || level >= t->levels || !(t->defined & (1u << level)) ||
        (xoffset & 3) || (yoffset & 3)) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    // Inside the level, whole blocks except at its right / top edge.
    int lw = t->w >> level ? t->w >> level : 1, lh = t->h >> level ? t->h >> level : 1;
    if (xoffset + width > lw || yoffset + height > lh || ((width & 3) && xoffset + width != lw) ||
        ((height & 3) && yoffset + height != lh)) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    (void)format;
    VkFormat bc = decoded ? bcf.fmt : t->fmt;
    size_t pitch = (size_t)(width + 3) / 4 * rsm_fmt_bytes(bc);
    size_t need = pitch * (size_t)((height + 3) / 4);
    if ((size_t)imageSize < need) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (!width || !height || !(data = rsm_unpack_ptr(ctx, data, need)))
        return;
    uint8_t *rgba = decoded ? rsm_bc_expand(data, bc, width, height, pitch) : NULL;
    if (!decoded)
        rsm_tex_write(ctx, t, level, face, xoffset, yoffset, width, height, data, pitch);
    else if (rgba)
        rsm_tex_write(ctx, t, level, face, xoffset, yoffset, width, height, rgba, (size_t)width * 4);
    free(rgba);
}

void rsmtl_glGenerateMipmap(GLenum target) {
    RSM_CTX()
    int face;
    if (target != GL_TEXTURE_2D && target != GL_TEXTURE_CUBE_MAP) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t || !t->img) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    int full = rsm_full_levels(t->w, t->h);
    if (t->levels < full)
        rsm_tex_grow(ctx, t, full);
    const VkFormatFeatureFlags blit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    if (full > 1 && t->levels == full && rsv_format_can(t->fmt, blit) && !rsm_fmt_depth_stencil(t->fmt)) {
        for (int s = 0; s < t->img->slices; s++) {
            rsm_copy c = {.kind = RSM_C_MIPS, .dst = t->img, .aspect = t->img->aspect, .level = full, .slice = s,
                          .w = t->w, .h = t->h,
                          .x = !rsv_format_can(t->fmt, VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)};
            rsm_add_copy(ctx, &c);
        }
    }
    t->defined = (1u << full) - 1;
}

void rsmtl_glGetTexLevelParameteriv(GLenum target, GLint level, GLenum pname, GLint *params) {
    RSM_CTX()
    int face;
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    bool def = t->img && level >= 0 && level < t->levels && (t->defined & (1u << level));
    int lw = def ? (t->w >> level ? t->w >> level : 1) : 0;
    int lh = def ? (t->h >> level ? t->h >> level : 1) : 0;
    // (a DXT texture says so also where the card has no such format and it is kept as RGBA8)
    rsm_texfmt bc;
    bool comp = def && rsm_is_dxt(t->internal) && rsm_choose_format(t->internal, 0, &bc);
    int ch = 0, depth = 0, stencil = 0;
    if (def) {
        switch (t->fmt) {
        case VK_FORMAT_D32_SFLOAT: depth = 32; break;
        case VK_FORMAT_D32_SFLOAT_S8_UINT: case VK_FORMAT_D24_UNORM_S8_UINT: depth = 32; stencil = 8; break;
        case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R16_SFLOAT: case VK_FORMAT_R16G16_SFLOAT: ch = 16; break;
        case VK_FORMAT_R32G32B32A32_SFLOAT: case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: ch = 32; break;
        default: ch = 8;
        }
    }
    switch (pname) {
    case GL_TEXTURE_WIDTH: *params = lw; break;
    case GL_TEXTURE_HEIGHT: *params = lh; break;
    case GL_TEXTURE_DEPTH: *params = def ? 1 : 0; break;
    case GL_TEXTURE_BORDER: *params = 0; break;
    case GL_TEXTURE_INTERNAL_FORMAT: *params = def ? (GLint)t->internal : 1; break;
    case GL_TEXTURE_COMPRESSED: *params = comp; break;
    case GL_TEXTURE_COMPRESSED_IMAGE_SIZE:
        if (!comp) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
        *params = (GLint)((size_t)((lw + 3) / 4) * (size_t)((lh + 3) / 4) * rsm_fmt_bytes(bc.fmt));
        break;
    case GL_TEXTURE_RED_SIZE: case GL_TEXTURE_GREEN_SIZE: case GL_TEXTURE_BLUE_SIZE:
    case GL_TEXTURE_ALPHA_SIZE: case GL_TEXTURE_LUMINANCE_SIZE: case GL_TEXTURE_INTENSITY_SIZE:
        if (def && t->fmt == VK_FORMAT_B10G11R11_UFLOAT_PACK32)
            ch = pname == GL_TEXTURE_RED_SIZE || pname == GL_TEXTURE_GREEN_SIZE ? 11
                 : pname == GL_TEXTURE_BLUE_SIZE                                ? 10
                                                                                : 0;
        *params = ch; break;
    case GL_TEXTURE_DEPTH_SIZE: *params = depth; break;
    case GL_TEXTURE_STENCIL_SIZE_EXT: *params = stencil; break;
    default: rsm_error(ctx, GL_INVALID_ENUM);
    }
}

// --- Reads ---------------------------------------------------------------------------
void rsmtl_glGetTexImage(GLenum target, GLint level, GLenum format, GLenum type, GLvoid *pixels) {
    RSM_CTX()
    int face;
    RSMTexture *t = rsm_bound_texture(ctx, target, &face);
    if (!t)
        return;
    if (!t->img || level < 0 || level >= t->levels) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (!rsm_pixel_size(format, type)) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    int lw = t->w >> level ? t->w >> level : 1, lh = t->h >> level ? t->h >> level : 1;
    pixels = rsm_pack_ptr(ctx, pixels,
                          rsm_image_bytes(format, type, lw, lh, ctx->pack_row_length, ctx->pack_alignment,
                                          ctx->pack_skip_rows, ctx->pack_skip_pixels));
    if (!pixels)
        return;
    VkFormat sf = t->fmt;
    VkImageAspectFlags aspect = t->img->aspect;
    if (sf == rsv.depth_stencil) {
        bool st = format == GL_STENCIL_INDEX;
        aspect = st ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
        sf = st ? VK_FORMAT_S8_UINT : sf == VK_FORMAT_D32_SFLOAT_S8_UINT ? VK_FORMAT_D32_SFLOAT : sf;
    }
    size_t bpp;
    uint8_t *raw = rsm_read_image(ctx, t->img, aspect, level, face, 0, 0, lw, lh, &bpp);
    if (raw && rsm_fmt_compressed(sf)) {
        uint8_t *rgba = rsm_bc_expand(raw, sf, lw, lh, (size_t)(lw + 3) / 4 * bpp);
        free(raw);
        raw = rgba;
        sf = VK_FORMAT_R8G8B8A8_UNORM;
    }
    if (raw)
        rsm_pack_pixels(ctx, raw, sf, t->swz, lw, lh, format, type, pixels);
    free(raw);
}
