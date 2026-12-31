// Vulkan core: renderbuffers, framebuffer objects and glReadPixels (the last part of metal/mtl_objects.m's
// counterpart).
#include "vk_internal.h"

#include <stdlib.h>

// --- Renderbuffers -------------------------------------------------------------------
static RSMRenderbuffer *rsm_renderbuffer(RSMContext *ctx, GLuint name) {
    RSMRenderbuffer *r = rsm_get(&ctx->renderbuffers, name);
    if (!r && name) {
        r = rsm_new(sizeof *r, RSM_RENDERBUFFER);
        rsm_names_set(&ctx->renderbuffers, name, r);
        rsm_release(r);  // (the table's now)
        r = rsm_get(&ctx->renderbuffers, name);
    }
    return r;
}

void rsm_renderbuffer_free(RSMRenderbuffer *r) { rsm_image_release(rsm_tls, r->img); }

void rsm_framebuffer_free(RSMFramebuffer *fb) {
    for (int i = 0; i < RSM_ATT_COUNT; i++)
        rsm_release(fb->att[i].obj);
}

static void rsm_attachment_set(rsm_attachment *to, rsm_attachment a) {
    rsm_retain(a.obj);
    rsm_release(to->obj);
    *to = a;
}

// A deleted texture or renderbuffer leaves the framebuffers that are bound; others keep it (GL's rules).
void rsm_detach(RSMContext *ctx, void *obj) {
    GLuint fbs[2] = {ctx->draw_fb, ctx->read_fb};
    for (int k = 0; k < 2; k++) {
        RSMFramebuffer *fb = rsm_get(&ctx->framebuffers, fbs[k]);
        for (int a = 0; fb && a < RSM_ATT_COUNT; a++)
            if (fb->att[a].obj == obj) {
                rsm_attachment_set(&fb->att[a], (rsm_attachment){0});
                if (fbs[k] == ctx->draw_fb)
                    rsm_fb_changed(ctx);
            }
    }
}

void rsmtl_glGenRenderbuffers(GLsizei n, GLuint *renderbuffers) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        renderbuffers[i] = rsm_names_alloc(&ctx->renderbuffers);
        rsm_renderbuffer(ctx, renderbuffers[i]);
    }
}

void rsmtl_glDeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        GLuint r = renderbuffers[i];
        if (!r || !rsm_get(&ctx->renderbuffers, r))
            continue;
        if (ctx->renderbuffer == r)
            ctx->renderbuffer = 0;
        rsm_detach(ctx, rsm_get(&ctx->renderbuffers, r));
        rsm_names_set(&ctx->renderbuffers, r, NULL);
    }
}

void rsmtl_glBindRenderbuffer(GLenum target, GLuint renderbuffer) {
    RSM_CTX()
    if (target != GL_RENDERBUFFER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMRenderbuffer *r = rsm_renderbuffer(ctx, renderbuffer);
    if (r)
        r->bound = true;
    ctx->renderbuffer = renderbuffer;
}

GLboolean rsmtl_glIsRenderbuffer(GLuint renderbuffer) {
    RSM_CTX(GL_FALSE)
    RSMRenderbuffer *r = rsm_get(&ctx->renderbuffers, renderbuffer);
    return r && r->bound;
}

void rsmtl_glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height) {
    RSM_CTX()
    if (target != GL_RENDERBUFFER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMRenderbuffer *r = rsm_get(&ctx->renderbuffers, ctx->renderbuffer);
    if (!r) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    rsm_texfmt f;
    if (!rsm_choose_format(internalformat, GL_RGBA, &f) || f.compressed) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (width < 0 || height < 0 || width > 16384 || height > 16384) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    rsm_fb_changed(ctx);
    rsm_image_release(ctx, r->img);
    r->internal = internalformat;
    r->w = width;
    r->h = height;
    r->img = !width || !height                ? NULL
             : rsm_fmt_depth_stencil(f.fmt) ? rsm_image_depth(ctx, f.fmt, width, height)
                                              : rsm_image_new(ctx, f.fmt, width, height, 1, false);
}

void rsmtl_glGetRenderbufferParameteriv(GLenum target, GLenum pname, GLint *params) {
    RSM_CTX()
    RSMRenderbuffer *r = rsm_get(&ctx->renderbuffers, ctx->renderbuffer);
    if (target != GL_RENDERBUFFER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (!r) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    VkFormat f = r->img ? r->img->fmt : VK_FORMAT_UNDEFINED;
    bool col = r->img && !rsm_fmt_depth_stencil(f);
    switch (pname) {
    case GL_RENDERBUFFER_WIDTH: *params = r->w; break;
    case GL_RENDERBUFFER_HEIGHT: *params = r->h; break;
    case GL_RENDERBUFFER_INTERNAL_FORMAT: *params = r->internal ? (GLint)r->internal : GL_RGBA; break;
    case GL_RENDERBUFFER_RED_SIZE: case GL_RENDERBUFFER_GREEN_SIZE: case GL_RENDERBUFFER_BLUE_SIZE:
    case GL_RENDERBUFFER_ALPHA_SIZE:
        *params = col ? 8 : 0; break;
    case GL_RENDERBUFFER_DEPTH_SIZE:
        *params = f == VK_FORMAT_D32_SFLOAT || f == rsv.depth_stencil ? 32 : 0; break;
    case GL_RENDERBUFFER_STENCIL_SIZE:
        *params = f == VK_FORMAT_S8_UINT || f == rsv.depth_stencil ? 8 : 0; break;
    case GL_RENDERBUFFER_SAMPLES: *params = 0; break;
    default: rsm_error(ctx, GL_INVALID_ENUM);
    }
}

// --- Framebuffers ---------------------------------------------------------------------
static RSMFramebuffer *rsm_framebuffer(RSMContext *ctx, GLuint name) {
    RSMFramebuffer *fb = rsm_get(&ctx->framebuffers, name);
    if (!fb && name) {
        fb = rsm_new(sizeof *fb, RSM_FRAMEBUFFER);
        rsm_names_set(&ctx->framebuffers, name, fb);
        rsm_release(fb);
        fb = rsm_get(&ctx->framebuffers, name);
    }
    return fb;
}

void rsmtl_glGenFramebuffers(GLsizei n, GLuint *framebuffers) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        framebuffers[i] = rsm_names_alloc(&ctx->framebuffers);
        rsm_framebuffer(ctx, framebuffers[i]);
    }
}

void rsmtl_glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        GLuint f = framebuffers[i];
        if (!f || !rsm_get(&ctx->framebuffers, f))
            continue;
        if (ctx->draw_fb == f) {
            rsm_end_pass(ctx);
            ctx->draw_fb = 0;
            ctx->fb_dirty = true;
        }
        if (ctx->read_fb == f)
            ctx->read_fb = 0;
        rsm_names_set(&ctx->framebuffers, f, NULL);
    }
}

void rsmtl_glBindFramebuffer(GLenum target, GLuint framebuffer) {
    RSM_CTX()
    if (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER && target != GL_READ_FRAMEBUFFER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (framebuffer) {
        RSMFramebuffer *fb = rsm_framebuffer(ctx, framebuffer);
        if (!fb)
            return;
        fb->bound = true;
    }
    if (target != GL_READ_FRAMEBUFFER && ctx->draw_fb != framebuffer) {
        rsm_end_pass(ctx);
        ctx->draw_fb = framebuffer;
        ctx->fb_dirty = true;
    }
    if (target != GL_DRAW_FRAMEBUFFER)
        ctx->read_fb = framebuffer;
}

GLboolean rsmtl_glIsFramebuffer(GLuint framebuffer) {
    RSM_CTX(GL_FALSE)
    RSMFramebuffer *fb = rsm_get(&ctx->framebuffers, framebuffer);
    return fb && fb->bound;
}

static RSMFramebuffer *rsm_target_fb(RSMContext *ctx, GLenum target, GLuint *name) {
    if (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER && target != GL_READ_FRAMEBUFFER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return NULL;
    }
    *name = target == GL_READ_FRAMEBUFFER ? ctx->read_fb : ctx->draw_fb;
    RSMFramebuffer *fb = rsm_get(&ctx->framebuffers, *name);
    if (!fb)
        rsm_error(ctx, GL_INVALID_OPERATION);
    return fb;
}

static int rsm_attachment_index(GLenum attachment, int *second) {
    *second = -1;
    switch (attachment) {
    case GL_COLOR_ATTACHMENT0: return RSM_ATT_COLOR0;
    case GL_DEPTH_ATTACHMENT: return RSM_ATT_DEPTH;
    case GL_STENCIL_ATTACHMENT: return RSM_ATT_STENCIL;
    case GL_DEPTH_STENCIL_ATTACHMENT: *second = RSM_ATT_STENCIL; return RSM_ATT_DEPTH;
    }
    if (attachment > GL_COLOR_ATTACHMENT0 && attachment <= GL_COLOR_ATTACHMENT15)
        return -2;  // accepted, never drawn to (no glDrawBuffers)
    return -1;
}

static void rsm_attach(RSMContext *ctx, GLenum target, GLenum attachment, rsm_attachment a) {
    GLuint name;
    RSMFramebuffer *fb = rsm_target_fb(ctx, target, &name);
    if (!fb)
        return;
    int second, i = rsm_attachment_index(attachment, &second);
    if (i == -1) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    if (i == -2)
        return;
    rsm_attachment_set(&fb->att[i], a);
    if (second >= 0)
        rsm_attachment_set(&fb->att[second], a);
    if (name == ctx->draw_fb)
        rsm_fb_changed(ctx);
}

void rsmtl_glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) {
    RSM_CTX()
    rsm_attachment a = {0};
    if (texture) {
        RSMTexture *t = rsm_get(&ctx->textures, texture);
        if (!t) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
        int face = 0;
        if (textarget >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && textarget <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z)
            face = (int)(textarget - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
        else if (textarget != GL_TEXTURE_2D) {
            rsm_error(ctx, GL_INVALID_ENUM);
            return;
        }
        if (level < 0 || level > 14) {
            rsm_error(ctx, GL_INVALID_VALUE);
            return;
        }
        a = (rsm_attachment){GL_TEXTURE, texture, level, face, t};
        if (ctx->hdr && attachment == GL_COLOR_ATTACHMENT0 && textarget == GL_TEXTURE_2D && !level)
            rsm_hdr_target(ctx, t);
    }
    rsm_attach(ctx, target, attachment, a);
}

void rsmtl_glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget,
                                     GLuint renderbuffer) {
    RSM_CTX()
    if (renderbuffertarget != GL_RENDERBUFFER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    rsm_attachment a = {0};
    if (renderbuffer) {
        RSMRenderbuffer *r = rsm_get(&ctx->renderbuffers, renderbuffer);
        if (!r) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
        a = (rsm_attachment){GL_RENDERBUFFER, renderbuffer, 0, 0, r};
    }
    rsm_attach(ctx, target, attachment, a);
}

bool rsm_attachment_image(const rsm_attachment *a, RSMImage **im, int *level, int *slice) {
    *im = NULL;
    *level = *slice = 0;
    if (a->type == GL_TEXTURE) {
        RSMTexture *t = a->obj;
        if (!t || !t->img || a->level < 0 || a->level >= t->levels)
            return false;
        *im = t->img;
        *level = a->level;
        *slice = a->face;
        t->defined |= 1u << a->level;
        return true;
    }
    if (a->type == GL_RENDERBUFFER) {
        *im = ((RSMRenderbuffer *)a->obj)->img;
        return *im != NULL;
    }
    return false;
}

GLenum rsmtl_glCheckFramebufferStatus(GLenum target) {
    RSM_CTX(0)
    if (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER && target != GL_READ_FRAMEBUFFER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return 0;
    }
    GLuint name = target == GL_READ_FRAMEBUFFER ? ctx->read_fb : ctx->draw_fb;
    if (!name)
        return GL_FRAMEBUFFER_COMPLETE;
    RSMFramebuffer *fb = rsm_get(&ctx->framebuffers, name);
    int n = 0;
    for (int i = 0; fb && i < RSM_ATT_COUNT; i++) {
        if (!fb->att[i].type)
            continue;
        RSMImage *im;
        int l, s;
        if (!rsm_attachment_image(&fb->att[i], &im, &l, &s))
            return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
        VkFormat f = im->fmt;
        bool ds = rsm_fmt_depth_stencil(f);
        if ((i == RSM_ATT_COLOR0 && (ds || rsm_fmt_compressed(f))) ||
            (i == RSM_ATT_DEPTH && f != VK_FORMAT_D32_SFLOAT && f != rsv.depth_stencil) ||
            (i == RSM_ATT_STENCIL && f != rsv.depth_stencil))
            return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
        n++;
    }
    return n ? GL_FRAMEBUFFER_COMPLETE : GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT;
}

void rsmtl_glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint *params) {
    RSM_CTX()
    GLuint name = target == GL_READ_FRAMEBUFFER ? ctx->read_fb : ctx->draw_fb;
    if (!name) {
        // Default framebuffer.
        if (pname == GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE)
            *params = GL_FRAMEBUFFER_DEFAULT;
        else
            rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    RSMFramebuffer *fb = rsm_target_fb(ctx, target, &name);
    if (!fb)
        return;
    int second, i = rsm_attachment_index(attachment, &second);
    if (i == -1) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    rsm_attachment a = i >= 0 ? fb->att[i] : (rsm_attachment){0};
    switch (pname) {
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE: *params = a.type ? (GLint)a.type : GL_NONE; break;
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME: *params = (GLint)a.name; break;
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL: *params = a.level; break;
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE:
        *params = a.face ? (GLint)(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)a.face) : 0; break;
    default:
        if (!a.type)
            rsm_error(ctx, GL_INVALID_ENUM);
        else
            *params = 0;
    }
}

void rsmtl_glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type,
                        GLvoid *pixels) {
    RSM_CTX()
    if (width < 0 || height < 0) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (!rsm_pixel_size(format, type)) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    RSMImage *im;
    int level = 0, slice = 0;
    int ai = format == GL_DEPTH_COMPONENT ? RSM_ATT_DEPTH : format == GL_STENCIL_INDEX ? RSM_ATT_STENCIL
                                                                                       : RSM_ATT_COLOR0;
    if (!ctx->read_fb) {
        im = ai == RSM_ATT_COLOR0 ? ctx->def_color : ctx->def_ds;
        if (!im)  // (over the scaled picture there is no depth: vk_present_pass.c)
            return;
    } else {
        RSMFramebuffer *fb = rsm_get(&ctx->framebuffers, ctx->read_fb);
        if (!fb || !rsm_attachment_image(&fb->att[ai], &im, &level, &slice)) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
    }
    int tw = im->w >> level, th = im->h >> level;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + width > tw ? tw : x + width, y1 = y + height > th ? th : y + height;
    if (x1 <= x0 || y1 <= y0)
        return;
    pixels = rsm_pack_ptr(ctx, pixels,
                          rsm_image_bytes(format, type, width, height, ctx->pack_row_length, ctx->pack_alignment,
                                          ctx->pack_skip_rows, ctx->pack_skip_pixels));
    if (!pixels)
        return;
    VkFormat f = im->fmt;
    VkImageAspectFlags aspect = im->aspect;
    if (f == rsv.depth_stencil) {
        aspect = ai == RSM_ATT_STENCIL ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
        f = ai == RSM_ATT_STENCIL ? VK_FORMAT_S8_UINT
            : f == VK_FORMAT_D32_SFLOAT_S8_UINT ? VK_FORMAT_D32_SFLOAT
                                                : f;
    }
    size_t bpp;
    void *raw = rsm_read_image(ctx, im, aspect, level, slice, x0, y0, x1 - x0, y1 - y0, &bpp);
    // Pack into the caller's rectangle at the clipped offset.
    GLint skip_px = ctx->pack_skip_pixels, skip_rows = ctx->pack_skip_rows, rl = ctx->pack_row_length;
    ctx->pack_skip_pixels += x0 - x;
    ctx->pack_skip_rows += y0 - y;
    if (!rl)
        ctx->pack_row_length = width;
    if (raw)
        rsm_pack_pixels(ctx, raw, f, RSM_SWZ_NONE, x1 - x0, y1 - y0, format, type, pixels);
    ctx->pack_skip_pixels = skip_px;
    ctx->pack_skip_rows = skip_rows;
    ctx->pack_row_length = rl;
    free(raw);
}
