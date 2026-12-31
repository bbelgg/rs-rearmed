// Textures, surfaces, vertex / index buffers, declarations, shaders, queries, state blocks and
// the swap chain (d3d9_internal.h).
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <dirent.h>
#include <dlfcn.h>
#endif

#include "d3d9_internal.h"
#ifdef __linux__
#include "rs_gfx.h"
#endif

void d3d9_state_copy(d3d9_state *dst, const d3d9_state *src, const d3d9_state_mask *m);
void d3d9_state_release(d3d9_state *s);
void d3d9_dev_state_changed(d3d9_device *d);
uint32_t d3d9_dev_present(d3d9_device *d);
d3d9_surface *d3d9_texture_level(d3d9_texture *t, int face, int level);

static const uint8_t IID_IUnknown[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46};
static const uint8_t IID_Resource[16] = {0x5D, 0xC0, 0xEE, 0x05, 0x7D, 0x8F, 0x62, 0x43, 0xB9, 0x99, 0xD1, 0xBA, 0xF3, 0x57, 0xC7, 0x04};
static const uint8_t IID_BaseTexture[16] = {0x7E, 0xA8, 0x0C, 0x58, 0x3C, 0x1D, 0x54, 0x4d, 0x99, 0x1D, 0xB7, 0xD3, 0xE3, 0xC2, 0x98, 0xCE};
static const uint8_t IID_Texture[16] = {0x27, 0x12, 0xC3, 0x85, 0xE5, 0x3D, 0x00, 0x4f, 0x9B, 0x3A, 0xF1, 0x1A, 0xC3, 0x8C, 0x18, 0xB5};
static const uint8_t IID_CubeTexture[16] = {0x81, 0x2F, 0xF3, 0xFF, 0x53, 0xD9, 0x3a, 0x47, 0x92, 0x23, 0x93, 0xD6, 0x52, 0xAB, 0xA9, 0x3F};
static const uint8_t IID_Surface[16] = {0x3A, 0xAF, 0xFB, 0x0C, 0xE5, 0x9F, 0x9a, 0x42, 0x99, 0xB3, 0xA2, 0x79, 0x6A, 0xF8, 0xB8, 0x9B};
static const uint8_t IID_VertexBuffer[16] = {0xB5, 0xB1, 0x4B, 0xB6, 0x70, 0xFD, 0xf6, 0x4d, 0xBF, 0x91, 0x19, 0xD0, 0xA1, 0x24, 0x55, 0xE3};
static const uint8_t IID_IndexBuffer[16] = {0x5E, 0xD6, 0x9D, 0x7C, 0xDF, 0xD3, 0x29, 0x45, 0xAC, 0xEE, 0x78, 0x58, 0x30, 0xAC, 0xDE, 0x35};

// Every resource struct starts with d3d9_obj then the device pointer.
typedef struct {
    d3d9_obj o;
    d3d9_device *dev;
} res;

static res *res_of(uint32_t g) {
    d3d9_obj *o = d3d9_obj_get(g, -1);
    return o && o->kind >= D3D9K_TEXTURE ? (res *)o : 0;
}

// --- shared IUnknown / IDirect3DResource9 methods ------------------------------------------
static int iid_is(uint32_t g, const uint8_t *iid) { return !memcmp(RC32_H(g), iid, 16); }

static uint64_t r_qi(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    res *r = res_of(a[0]);
    if (!r || !a[2]) return D3DERR_INVALIDCALL;
    int ok = iid_is(a[1], IID_IUnknown);
    switch (r->o.kind) {
    case D3D9K_TEXTURE: ok |= iid_is(a[1], IID_Resource) | iid_is(a[1], IID_BaseTexture) | iid_is(a[1], IID_Texture); break;
    case D3D9K_CUBE: ok |= iid_is(a[1], IID_Resource) | iid_is(a[1], IID_BaseTexture) | iid_is(a[1], IID_CubeTexture); break;
    case D3D9K_SURFACE: ok |= iid_is(a[1], IID_Resource) | iid_is(a[1], IID_Surface); break;
    case D3D9K_VB: ok |= iid_is(a[1], IID_Resource) | iid_is(a[1], IID_VertexBuffer); break;
    case D3D9K_IB: ok |= iid_is(a[1], IID_Resource) | iid_is(a[1], IID_IndexBuffer); break;
    default: break;  // IUnknown only for the rest
    }
    if (!ok) {
        d3d9_wr32(a[2], 0);
        return E_NOINTERFACE_;
    }
    d3d9_obj_addref(&r->o);
    d3d9_wr32(a[2], a[0]);
    return D3D_OK;
}
static uint64_t r_addref(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    res *r = res_of(a[0]);
    return r ? d3d9_obj_addref(&r->o) : 0;
}
static uint64_t r_release(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    res *r = res_of(a[0]);
    if (!r) return 0;
    d3d9_device *d = r->dev;
    d3d9_dev_lock(d);  // destroy deletes GL objects
    uint32_t n = d3d9_obj_release(&r->o);
    d3d9_dev_unlock(d);
    return n;
}
static uint64_t r_get_device(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    res *r = res_of(a[0]);
    if (!r || !a[1]) return D3DERR_INVALIDCALL;
    d3d9_obj_addref(&r->dev->o);
    d3d9_wr32(a[1], r->dev->o.guest);
    return D3D_OK;
}
static uint64_t r_set_private(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; (void)a; d3d9_log_once("d3d9: SetPrivateData ignored\n"); return D3D_OK; }
static uint64_t r_get_private(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; (void)a; return D3DERR_NOTFOUND; }
static uint64_t r_ok(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; (void)a; return D3D_OK; }
static uint64_t r_zero(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; (void)a; return 0; }
static uint64_t r_type(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    res *r = res_of(a[0]);
    if (!r) return 0;
    switch (r->o.kind) {
    case D3D9K_SURFACE: return RTYPE_SURFACE;
    case D3D9K_TEXTURE: return RTYPE_TEXTURE;
    case D3D9K_CUBE: return RTYPE_CUBETEXTURE;
    case D3D9K_VB: return RTYPE_VERTEXBUFFER;
    case D3D9K_IB: return RTYPE_INDEXBUFFER;
    }
    return 0;
}

#define RESOURCE_SLOTS(I)                                     \
    {I "::QueryInterface", 3, 0, r_qi},                          \
    {I "::AddRef", 1, 0, r_addref},                              \
    {I "::Release", 1, 0, r_release},                            \
    {I "::GetDevice", 2, 0, r_get_device},                       \
    {I "::SetPrivateData", 5, 0, r_set_private},                 \
    {I "::GetPrivateData", 4, 0, r_get_private},                 \
    {I "::FreePrivateData", 2, 0, r_ok},                         \
    {I "::SetPriority", 2, 0, r_zero},                           \
    {I "::GetPriority", 1, 0, r_zero},                           \
    {I "::PreLoad", 1, 0, r_ok},                                 \
    {I "::GetType", 1, 0, r_type}

// --- formats --------------------------------------------------------------------------------
void d3d9_tex_format(uint32_t fmt, GLint *internal, GLenum *format, GLenum *type, int *convert) {
    *convert = 0;
    *type = GL_UNSIGNED_BYTE;
    switch (fmt) {
    case FMT_A8R8G8B8: *internal = GL_RGBA8; *format = GL_BGRA; return;
    case FMT_X8R8G8B8: *internal = GL_RGBA8; *format = GL_BGRA; *convert = 1; return;
    case FMT_A8B8G8R8: *internal = GL_RGBA8; *format = GL_RGBA; return;
    case FMT_X8B8G8R8: *internal = GL_RGBA8; *format = GL_RGBA; *convert = 1; return;
    case FMT_R5G6B5: case FMT_X1R5G5B5: case FMT_A1R5G5B5: case FMT_A4R4G4B4: case FMT_X4R4G4B4:
        *internal = GL_RGBA8; *format = GL_RGBA; *convert = 1; return;
    case FMT_A8: *internal = GL_ALPHA; *format = GL_ALPHA; return;
    case FMT_L8: *internal = GL_LUMINANCE; *format = GL_LUMINANCE; return;
    case FMT_A8L8: *internal = GL_LUMINANCE_ALPHA; *format = GL_LUMINANCE_ALPHA; return;
    case FMT_A16B16G16R16F: *internal = GL_RGBA16F; *format = GL_RGBA; *type = GL_HALF_FLOAT; return;
    case FMT_R32F: *internal = GL_R32F; *format = GL_RED; *type = GL_FLOAT; return;
    case FMT_DXT1: *internal = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT; *format = 0; return;
    case FMT_DXT2: case FMT_DXT3: *internal = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT; *format = 0; return;
    case FMT_DXT4: case FMT_DXT5: *internal = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT; *format = 0; return;
    }
    *internal = 0;
    *format = 0;
}

uint32_t d3d9_pitch(uint32_t fmt, uint32_t w) {
    if (d3d9_format_is_block(fmt)) return ((w + 3) / 4) * (fmt == FMT_DXT1 ? 8 : 16);
    uint32_t bpp = (uint32_t)d3d9_format_bpp(fmt);
    if (!bpp) bpp = 32;
    return (w * bpp / 8 + 3) & ~3u;
}
uint32_t d3d9_level_size(uint32_t fmt, uint32_t w, uint32_t h) {
    uint32_t rows = d3d9_format_is_block(fmt) ? (h + 3) / 4 : h;
    return d3d9_pitch(fmt, w) * (rows ? rows : 1);
}

static uint8_t expand(uint32_t v, int bits) { return (uint8_t)(bits ? (v * 255 + ((1u << bits) - 1) / 2) / ((1u << bits) - 1) : 255); }

void *d3d9_convert_rows(uint32_t fmt, const uint8_t *src, uint32_t pitch, uint32_t w, uint32_t h) {
    uint8_t *out = malloc((size_t)w * h * 4 + 4);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *s = src + (size_t)y * pitch;
        uint8_t *o = out + (size_t)y * w * 4;
        for (uint32_t x = 0; x < w; x++, o += 4) {
            uint16_t p;
            switch (fmt) {
            case FMT_X8R8G8B8: case FMT_X8B8G8R8:
                memcpy(o, s + 4 * x, 3);
                o[3] = 255;
                break;
            case FMT_R5G6B5:
                memcpy(&p, s + 2 * x, 2);
                o[0] = expand(p >> 11, 5); o[1] = expand((p >> 5) & 63, 6); o[2] = expand(p & 31, 5); o[3] = 255;
                break;
            case FMT_X1R5G5B5: case FMT_A1R5G5B5:
                memcpy(&p, s + 2 * x, 2);
                o[0] = expand((p >> 10) & 31, 5); o[1] = expand((p >> 5) & 31, 5); o[2] = expand(p & 31, 5);
                o[3] = fmt == FMT_X1R5G5B5 || (p >> 15) ? 255 : 0;
                break;
            case FMT_A4R4G4B4: case FMT_X4R4G4B4:
                memcpy(&p, s + 2 * x, 2);
                o[0] = expand((p >> 8) & 15, 4); o[1] = expand((p >> 4) & 15, 4); o[2] = expand(p & 15, 4);
                o[3] = fmt == FMT_X4R4G4B4 ? 255 : expand(p >> 12, 4);
                break;
            }
        }
    }
    return out;
}

// --- surfaces --------------------------------------------------------------------------------
uint32_t d3d9_surface_ensure_mem(d3d9_surface *s) {
    if (!s->mem) {
        s->pitch = d3d9_pitch(s->format, s->width);
        s->mem_size = d3d9_level_size(s->format, s->width, s->height);
        s->mem = w32_galloc(s->mem_size);
    }
    return s->mem;
}

static GLenum surf_target(d3d9_surface *s) {
    return s->container && s->container->cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)s->face : GL_TEXTURE_2D;
}

// Upload rows (D3D layout of s->format) into the GL texture behind s.
static void upload_rows(d3d9_surface *s, const uint8_t *src, uint32_t pitch) {
    GLuint tex = s->container ? s->container->tex : s->tex;
    if (!tex) return;
    GLint internal;
    GLenum format, type;
    int convert;
    d3d9_tex_format(s->format, &internal, &format, &type, &convert);
    if (!internal) {
        d3d9_log_once("d3d9: texture format 0x%x not supported (upload skipped)\n", s->format);
        return;
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(s->container && s->container->cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, tex);
    GLenum target = surf_target(s);
    if (!format) {
        glCompressedTexImage2D(target, s->level, (GLenum)internal, (GLsizei)s->width, (GLsizei)s->height, 0,
                               (GLsizei)d3d9_level_size(s->format, s->width, s->height), src);
        return;
    }
    void *tmp = 0;
    if (convert) {
        tmp = d3d9_convert_rows(s->format, src, pitch, s->width, s->height);
        src = tmp;
    }
    glTexSubImage2D(target, s->level, 0, 0, (GLsizei)s->width, (GLsizei)s->height, format, type, src);
    free(tmp);
    if (s->container && (s->container->usage & USAGE_AUTOGENMIPMAP)) s->container->dirty_mips = 1;
}

void d3d9_surface_upload_mem(d3d9_surface *s) {
    if (s->mem) upload_rows(s, RC32_H(s->mem), s->pitch);
}

// GPU -> rows in the surface's D3D format (8-bit RGBA family only).
void d3d9_surface_read(d3d9_surface *s, uint8_t *dst, uint32_t pitch) {
    d3d9_device *d = s->dev;
    if (!(s->format == FMT_A8R8G8B8 || s->format == FMT_X8R8G8B8 || s->format == FMT_A8B8G8R8 || s->format == FMT_X8B8G8R8)) {
        d3d9_log_once("d3d9: reading back format 0x%x is not supported\n", s->format);
        return;
    }
    d3d9_dev_bind_target(d, s, 0);
    uint8_t *tmp = malloc((size_t)s->width * s->height * 4);
    glReadPixels(0, 0, (GLsizei)s->width, (GLsizei)s->height, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
    int bgr = s->format == FMT_A8R8G8B8 || s->format == FMT_X8R8G8B8;
    for (uint32_t y = 0; y < s->height; y++) {  // GL row y is D3D row y (d3d9_internal.h)
        const uint8_t *i = tmp + (size_t)y * s->width * 4;
        uint8_t *o = dst + (size_t)y * pitch;
        for (uint32_t x = 0; x < s->width; x++, i += 4, o += 4) {
            o[0] = bgr ? i[2] : i[0];
            o[1] = i[1];
            o[2] = bgr ? i[0] : i[2];
            o[3] = i[3];
        }
    }
    free(tmp);
    d->fbo_dirty = 1;
}

static d3d9_surface *surf_of(uint32_t g) { return (d3d9_surface *)d3d9_obj_get(g, D3D9K_SURFACE); }

static uint64_t s_get_container(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_surface *s = surf_of(a[0]);
    if (!s || !a[2]) return D3DERR_INVALIDCALL;
    if (s->container) {
        uint32_t qa[3] = {s->container->o.guest, a[1], a[2]};
        return r_qi(c, 0, qa);
    }
    // a standalone surface's container is the device
    d3d9_obj_addref(&s->dev->o);
    d3d9_wr32(a[2], s->dev->o.guest);
    return D3D_OK;
}

static void surface_desc(d3d9_surface *s, uint32_t g) {
    uint32_t desc[8] = {s->format, RTYPE_SURFACE, s->usage, s->pool, s->ms, 0, s->width, s->height};
    memcpy(RC32_H(g), desc, 32);
}

static uint64_t s_get_desc(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_surface *s = surf_of(a[0]);
    if (!s || !a[1]) return D3DERR_INVALIDCALL;
    surface_desc(s, a[1]);
    return D3D_OK;
}

static uint32_t surface_lock(d3d9_surface *s, uint32_t locked, uint32_t rect, uint32_t flags) {
    if (!locked) return D3DERR_INVALIDCALL;
    if (s->rb) {
        d3d9_log_once("d3d9: locking a depth stencil surface is not supported\n");
        return D3DERR_INVALIDCALL;
    }
    if (s->locked) return D3DERR_INVALIDCALL;
    d3d9_dev_lock(s->dev);
    uint32_t m = d3d9_surface_ensure_mem(s);
    if (!m) {
        d3d9_dev_unlock(s->dev);
        return E_OUTOFMEMORY_;
    }
    // a render target's contents live on the GPU
    if (s->tex && !s->container && !(flags & LOCK_DISCARD)) d3d9_surface_read(s, RC32_H(m), s->pitch);
    uint32_t r[4] = {0, 0, s->width, s->height};
    if (rect) memcpy(r, RC32_H(rect), 16);
    memcpy(s->lock_rect, r, 16);
    uint32_t off;
    if (d3d9_format_is_block(s->format)) off = r[1] / 4 * s->pitch + r[0] / 4 * (s->format == FMT_DXT1 ? 8 : 16);
    else off = r[1] * s->pitch + r[0] * (uint32_t)d3d9_format_bpp(s->format) / 8;
    d3d9_wr32(locked, s->pitch);
    d3d9_wr32(locked + 4, m + off);
    s->locked = 1;
    s->lock_ro = (flags & LOCK_READONLY) != 0;
    d3d9_dev_unlock(s->dev);
    return D3D_OK;
}

static uint32_t surface_unlock(d3d9_surface *s) {
    if (!s->locked) return D3DERR_INVALIDCALL;
    s->locked = 0;
    if (s->lock_ro) return D3D_OK;
    if (s->tex || s->container) {
        d3d9_dev_lock(s->dev);
        d3d9_surface_upload_mem(s);
        d3d9_dev_unlock(s->dev);
    }
    return D3D_OK;
}

static uint64_t s_lock(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_surface *s = surf_of(a[0]);
    return s ? surface_lock(s, a[1], a[2], a[3]) : D3DERR_INVALIDCALL;
}
static uint64_t s_unlock(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_surface *s = surf_of(a[0]);
    return s ? surface_unlock(s) : D3DERR_INVALIDCALL;
}

static const d3d9_slot surface_slots[] = {
    RESOURCE_SLOTS("IDirect3DSurface9"),
    {"IDirect3DSurface9::GetContainer", 3, 0, s_get_container},
    {"IDirect3DSurface9::GetDesc", 2, 0, s_get_desc},
    {"IDirect3DSurface9::LockRect", 4, 0, s_lock},
    {"IDirect3DSurface9::UnlockRect", 1, 0, s_unlock},
    {"IDirect3DSurface9::GetDC", 2, 0},
    {"IDirect3DSurface9::ReleaseDC", 2, 0},
};

static void surface_free(d3d9_surface *s) {
    if (s->tex) glDeleteTextures(1, &s->tex);
    if (s->rb) glDeleteRenderbuffers(1, &s->rb);
    if (s->mem) w32_gfree(s->mem, s->mem_size);
}
static void surface_destroy(d3d9_obj *o) {
    surface_free((d3d9_surface *)o);
    free(o);
}

d3d9_surface *d3d9_surface_new(d3d9_device *d, uint32_t w, uint32_t h, uint32_t fmt, uint32_t usage, uint32_t pool,
                               uint32_t ms) {
    if (!w || !h) return 0;
    d3d9_surface *s = calloc(1, sizeof *s);
    s->o.kind = D3D9K_SURFACE;
    s->o.destroy = surface_destroy;
    s->dev = d;
    s->format = fmt;
    s->usage = usage;
    s->pool = pool;
    s->width = w;
    s->height = h;
    s->ms = ms;
    if (usage & USAGE_DEPTHSTENCIL) {
        glGenRenderbuffers(1, &s->rb);
        glBindRenderbuffer(GL_RENDERBUFFER, s->rb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, (GLsizei)w, (GLsizei)h);
    } else if (usage & USAGE_RENDERTARGET) {
        GLint internal;
        GLenum format, type;
        int convert;
        d3d9_tex_format(fmt, &internal, &format, &type, &convert);
        if (!internal || !format) {
            d3d9_log_once("d3d9: render target format 0x%x not supported (RGBA8 used)\n", fmt);
            internal = GL_RGBA8, format = GL_RGBA, type = GL_UNSIGNED_BYTE;
        }
        glGenTextures(1, &s->tex);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, s->tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, internal, (GLsizei)w, (GLsizei)h, 0, format, type, 0);
    }
    uint32_t vt = d3d9_vtable(surface_slots, (int)(sizeof surface_slots / sizeof surface_slots[0]));
    if (!d3d9_obj_publish(&s->o, vt)) {
        surface_free(s);
        free(s);
        return 0;
    }
    return s;
}

// --- textures --------------------------------------------------------------------------------
static d3d9_texture *tex_of(uint32_t g) {
    d3d9_obj *o = d3d9_obj_get(g, -1);
    return o && (o->kind == D3D9K_TEXTURE || o->kind == D3D9K_CUBE) ? (d3d9_texture *)o : 0;
}

d3d9_surface *d3d9_texture_level(d3d9_texture *t, int face, int level) {
    if (face < 0 || face >= (t->cube ? 6 : 1) || level < 0 || (uint32_t)level >= t->levels) return 0;
    d3d9_surface *s = t->surf[face][level];
    if (s) return s;
    s = calloc(1, sizeof *s);
    s->o.kind = D3D9K_SURFACE;
    s->dev = t->dev;
    s->format = t->format;
    s->usage = t->usage;
    s->pool = t->pool;
    s->width = t->width >> level ? t->width >> level : 1;
    s->height = t->height >> level ? t->height >> level : 1;
    s->container = t;
    s->level = level;
    s->face = face;
    uint32_t vt = d3d9_vtable(surface_slots, (int)(sizeof surface_slots / sizeof surface_slots[0]));
    if (!d3d9_obj_publish(&s->o, vt)) {
        free(s);
        return 0;
    }
    s->o.ref = 0;
    s->o.fwd = &t->o;  // a level shares its texture's reference count
    t->surf[face][level] = s;
    return s;
}

void d3d9_texture_apply_sampler(d3d9_texture *t, const uint32_t *ss) {
    GLenum tg = t->target;
    if (t->dirty_mips) {
        glGenerateMipmap(tg);
        t->dirty_mips = 0;
    }
    static const GLint wrap[] = {GL_REPEAT, GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER, GL_MIRRORED_REPEAT};
    GLint ws = wrap[ss[SS_ADDRESSU] <= 5 ? ss[SS_ADDRESSU] : 1], wt = wrap[ss[SS_ADDRESSV] <= 5 ? ss[SS_ADDRESSV] : 1];
    uint32_t mag = ss[SS_MAGFILTER], min = ss[SS_MINFILTER], mip = ss[SS_MIPFILTER];
    int has_mips = t->levels > 1 || (t->usage & USAGE_AUTOGENMIPMAP);
    GLint gmag = mag == 1 ? GL_NEAREST : GL_LINEAR;
    int lin = min != 1;
    GLint gmin;
    if (!has_mips || mip == 0) gmin = lin ? GL_LINEAR : GL_NEAREST;
    else if (mip == 1) gmin = lin ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
    else gmin = lin ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
    float aniso = (min == 3 || mag == 3) ? (float)(ss[SS_MAXANISOTROPY] ? ss[SS_MAXANISOTROPY] : 1) : 1.0f;
    float bias = d3d9_f32(ss[SS_MIPMAPLODBIAS]);
    if (ws != t->s_wrap_s) { glTexParameteri(tg, GL_TEXTURE_WRAP_S, ws); t->s_wrap_s = ws; }
    if (wt != t->s_wrap_t) { glTexParameteri(tg, GL_TEXTURE_WRAP_T, wt); t->s_wrap_t = wt; }
    if (gmin != t->s_min) { glTexParameteri(tg, GL_TEXTURE_MIN_FILTER, gmin); t->s_min = gmin; }
    if (gmag != t->s_mag) { glTexParameteri(tg, GL_TEXTURE_MAG_FILTER, gmag); t->s_mag = gmag; }
    if (aniso != t->s_aniso) { glTexParameterf(tg, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso); t->s_aniso = aniso; }
    if (bias != t->s_bias) { glTexParameterf(tg, GL_TEXTURE_LOD_BIAS, bias); t->s_bias = bias; }
    if (ss[SS_MAXMIPLEVEL]) d3d9_log_once("d3d9: D3DSAMP_MAXMIPLEVEL is not supported\n");
}

static uint64_t t_get_lod(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; d3d9_texture *t = tex_of(a[0]); return t ? t->lod : 0; }
static uint64_t t_set_lod(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_texture *t = tex_of(a[0]);
    if (!t) return 0;
    uint32_t old = t->lod;
    t->lod = a[1];
    if (a[1]) d3d9_log_once("d3d9: SetLOD is not supported\n");
    return old;
}
static uint64_t t_level_count(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_texture *t = tex_of(a[0]);
    return t ? (t->usage & USAGE_AUTOGENMIPMAP ? 1 : t->levels) : 0;
}
static uint64_t t_get_filter(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; (void)a; return 2; }  // D3DTEXF_LINEAR
static uint64_t t_gen_mips(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_texture *t = tex_of(a[0]);
    if (t && (t->usage & USAGE_AUTOGENMIPMAP)) t->dirty_mips = 1;
    return D3D_OK;
}
static uint64_t t_level_desc(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_texture *t = tex_of(a[0]);
    d3d9_surface *s = t ? d3d9_texture_level(t, 0, (int)a[1]) : 0;
    if (!s || !a[2]) return D3DERR_INVALIDCALL;
    surface_desc(s, a[2]);
    return D3D_OK;
}
static uint64_t t_get_surface(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    // texture: Level, ppSurfaceLevel; cube: FaceType, Level, ppCubeMapSurface
    d3d9_texture *t = tex_of(a[0]);
    if (!t) return D3DERR_INVALIDCALL;
    int face = t->cube ? (int)a[1] : 0, level = (int)a[t->cube ? 2 : 1];
    uint32_t out = a[t->cube ? 3 : 2];
    d3d9_surface *s = d3d9_texture_level(t, face, level);
    if (!s || !out) return D3DERR_INVALIDCALL;
    d3d9_obj_addref(&s->o);
    d3d9_wr32(out, s->o.guest);
    return D3D_OK;
}
static uint64_t t_lock(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    // texture: Level, pLockedRect, pRect, Flags; cube: FaceType, Level, pLockedRect, pRect, Flags
    d3d9_texture *t = tex_of(a[0]);
    if (!t) return D3DERR_INVALIDCALL;
    int k = t->cube ? 2 : 1;
    d3d9_surface *s = d3d9_texture_level(t, t->cube ? (int)a[1] : 0, (int)a[k]);
    return s ? surface_lock(s, a[k + 1], a[k + 2], a[k + 3]) : D3DERR_INVALIDCALL;
}
static uint64_t t_unlock(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_texture *t = tex_of(a[0]);
    if (!t) return D3DERR_INVALIDCALL;
    d3d9_surface *s = d3d9_texture_level(t, t->cube ? (int)a[1] : 0, (int)a[t->cube ? 2 : 1]);
    return s ? surface_unlock(s) : D3DERR_INVALIDCALL;
}

#define TEXTURE_SLOTS(I)                                       \
    RESOURCE_SLOTS(I),                                         \
    {I "::SetLOD", 2, 0, t_set_lod},                              \
    {I "::GetLOD", 1, 0, t_get_lod},                              \
    {I "::GetLevelCount", 1, 0, t_level_count},                   \
    {I "::SetAutoGenFilterType", 2, 0, r_ok},                     \
    {I "::GetAutoGenFilterType", 1, 0, t_get_filter},             \
    {I "::GenerateMipSubLevels", 1, 0, t_gen_mips},               \
    {I "::GetLevelDesc", 3, 0, t_level_desc}

static const d3d9_slot texture_slots[] = {
    TEXTURE_SLOTS("IDirect3DTexture9"),
    {"IDirect3DTexture9::GetSurfaceLevel", 3, 0, t_get_surface},
    {"IDirect3DTexture9::LockRect", 5, 0, t_lock},
    {"IDirect3DTexture9::UnlockRect", 2, 0, t_unlock},
    {"IDirect3DTexture9::AddDirtyRect", 2, 0, r_ok},
};
static const d3d9_slot cube_slots[] = {
    TEXTURE_SLOTS("IDirect3DCubeTexture9"),
    {"IDirect3DCubeTexture9::GetCubeMapSurface", 4, 0, t_get_surface},
    {"IDirect3DCubeTexture9::LockRect", 6, 0, t_lock},
    {"IDirect3DCubeTexture9::UnlockRect", 3, 0, t_unlock},
    {"IDirect3DCubeTexture9::AddDirtyRect", 3, 0, r_ok},
};

static void texture_destroy(d3d9_obj *o) {
    d3d9_texture *t = (d3d9_texture *)o;
    for (int f = 0; f < 6; f++)
        for (int l = 0; l < 16; l++) {
            d3d9_surface *s = t->surf[f][l];
            if (!s) continue;
            d3d9_obj_kill(&s->o);
            if (s->mem) w32_gfree(s->mem, s->mem_size);
            free(s);
        }
    if (t->tex) glDeleteTextures(1, &t->tex);
    free(t);
}

uint32_t d3d9_create_texture(d3d9_device *d, const uint32_t *a, int cube, uint32_t *unused) {
    (void)unused;
    // texture: Width, Height, Levels, Usage, Format, Pool, ppTexture, pSharedHandle
    // cube:    EdgeLength, Levels, Usage, Format, Pool, ppCubeTexture, pSharedHandle
    uint32_t w, h, levels, usage, fmt, pool, out;
    if (cube) { w = h = a[1]; levels = a[2]; usage = a[3]; fmt = a[4]; pool = a[5]; out = a[6]; }
    else { w = a[1]; h = a[2]; levels = a[3]; usage = a[4]; fmt = a[5]; pool = a[6]; out = a[7]; }
    if (!out || !w || !h) return D3DERR_INVALIDCALL;
    d3d9_wr32(out, 0);
    GLint internal;
    GLenum format, type;
    int convert;
    d3d9_tex_format(fmt, &internal, &format, &type, &convert);
    if (!internal) {
        fprintf(stderr, "d3d9: CreateTexture: format 0x%x not supported\n", fmt);
        return D3DERR_INVALIDCALL;
    }
    uint32_t full = 1;
    while ((w >> full) || (h >> full)) full++;
    if (!levels || levels > full) levels = full;
    if (usage & USAGE_AUTOGENMIPMAP) levels = full;
    if (levels > 16) levels = 16;
    d3d9_texture *t = calloc(1, sizeof *t);
    t->o.kind = cube ? D3D9K_CUBE : D3D9K_TEXTURE;
    t->o.destroy = texture_destroy;
    t->dev = d;
    t->cube = cube;
    t->format = fmt;
    t->usage = usage;
    t->pool = pool;
    t->width = w;
    t->height = h;
    t->levels = levels;
    t->target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    t->s_wrap_s = t->s_wrap_t = t->s_min = t->s_mag = -1;
    t->s_aniso = t->s_bias = -1;
    glGenTextures(1, &t->tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(t->target, t->tex);
    glTexParameteri(t->target, GL_TEXTURE_MAX_LEVEL, (GLint)levels - 1);
    for (int f = 0; f < (cube ? 6 : 1); f++) {
        GLenum tg = cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f : GL_TEXTURE_2D;
        for (uint32_t l = 0; l < levels; l++) {
            uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1;
            if (format) {
                glTexImage2D(tg, (GLint)l, internal, (GLsizei)lw, (GLsizei)lh, 0, format, type, 0);
            } else {
                uint32_t n = d3d9_level_size(fmt, lw, lh);
                void *z = calloc(1, n);
                glCompressedTexImage2D(tg, (GLint)l, (GLenum)internal, (GLsizei)lw, (GLsizei)lh, 0, (GLsizei)n, z);
                free(z);
            }
        }
    }
    const d3d9_slot *slots = cube ? cube_slots : texture_slots;
    int n = cube ? (int)(sizeof cube_slots / sizeof cube_slots[0]) : (int)(sizeof texture_slots / sizeof texture_slots[0]);
    if (!d3d9_obj_publish(&t->o, d3d9_vtable(slots, n))) {
        glDeleteTextures(1, &t->tex);
        free(t);
        return E_OUTOFMEMORY_;
    }
    d3d9_wr32(out, t->o.guest);
    return D3D_OK;
}

// --- vertex and index buffers ----------------------------------------------------------------
static d3d9_buffer *buf_of(uint32_t g) {
    d3d9_obj *o = d3d9_obj_get(g, -1);
    return o && (o->kind == D3D9K_VB || o->kind == D3D9K_IB) ? (d3d9_buffer *)o : 0;
}

#ifdef __linux__
static void aside_back(d3d9_buffer *b, uint32_t flags);
#endif
// Lock and Unlock with the device held, for the methods below and for d3d9_buffer_fill: SIZE bytes from OFF
static void buffer_lock(d3d9_buffer *b, uint32_t off, uint32_t size, uint32_t flags) {
    D3D9_WATCH(D3D9W_LOCK, b->o.guest, flags, off, size == b->size ? 0 : size, 0, 0);
#ifdef __linux__
    if (b->aside_hi > b->aside_lo) aside_back(b, flags);
#endif
    if (!b->locks || off < b->dirty_lo) b->dirty_lo = off;
    if (!b->locks || off + size > b->dirty_hi) b->dirty_hi = off + size;
    if (flags & LOCK_READONLY) {
        if (!b->locks) b->dirty_lo = b->dirty_hi = 0;
    }
    if ((flags & LOCK_DISCARD) && (b->usage & USAGE_DYNAMIC)) b->discard = 1;
#ifdef __linux__
    if (!(flags & (LOCK_READONLY | LOCK_NOOVERWRITE | LOCK_DISCARD))) b->plain = 1;
#endif
    b->locks++;
}

static uint64_t b_lock(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    // OffsetToLock, SizeToLock, ppbData, Flags
    d3d9_buffer *b = buf_of(a[0]);
    if (!b || !a[3] || a[1] > b->size) return D3DERR_INVALIDCALL;
    uint32_t off = a[1], size = a[2] ? a[2] : b->size - off;
    if (size > b->size - off) size = b->size - off;
    d3d9_dev_lock(b->dev);
    buffer_lock(b, off, size, a[4]);
    d3d9_dev_unlock(b->dev);
    d3d9_wr32(a[3], b->mem + off);
    return D3D_OK;
}

// Dynamic buffers upload at the draw. The game locks its dynamic vertex buffer (1 MB) whole
// (offset 0, size 0) about 2,900 times a second in a song, with NOOVERWRITE, and appends a few
// vertices each time: uploading the locked range at each Unlock copied 2.7 GB/s, a fifth of the
// game thread's time. Unlock now only notes the range as pending; a draw uploads the part of it
// that it reads (d3d9_buffer_sync: the vertex range of the draw, from the index data for an
// indexed one). The guest copy is always complete, so what a draw sees is what the buffer held
// when it was issued, as in D3D9. LP_D3D9_EAGER=1 uploads at Unlock, as before.
static int lazy_on(void) {
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("LP_D3D9_EAGER");
        on = !(e && *e == '1');
    }
    return on;
}

#ifdef __linux__
// On Linux that upload maps the buffer unsynchronized: its bytes are written without waiting for the GPU. What a draw
// issued before a glBufferSubData reads must not change, and Mesa's driver for the Raspberry Pi 5's GPU (v3d, which
// renders a frame in tiles once it has all its draws) keeps to that by sending the frame's draws so far to the GPU and
// waiting for them. In a song on a Pi 5 the slowest calls of a frame were DrawIndexedPrimitive, 6-9 ms each: about
// 16 ms of a 43 ms frame at 640x360, and 46 ms of a 105 ms frame at 1920x1080.
//
// Why no draw sees a byte change under it: NOOVERWRITE is the game's promise that the lock writes no byte that a draw
// since the last lock without NOOVERWRITE reads. A draw is given the guest copy's values of the bytes it reads
// (uploaded at it, or earlier and not written since). So while every lock that wrote since the buffer's storage was
// made had NOOVERWRITE, each byte that a draw still on the GPU reads holds the same value in the guest copy, and an
// upload, a copy of the guest copy, writes that value again: any range may go unsynchronized, the pending range's hull
// with bytes not written since, a range uploaded again after the next lock (the clean ranges are forgotten at each
// Unlock), the bytes past a draw's last vertex. A DISCARD gives new storage (b_unlock's glBufferData), which no draw
// has read. A lock with neither flag (plain) may rewrite bytes that earlier draws read, as D3D9 has them run first,
// so from its Unlock the buffer's uploads are glBufferSubData (waits) until a DISCARD, not only until its bytes are
// uploaded: glBufferSubData is ordered after the earlier draws but needn't wait for them (a driver may write a copy),
// and a NOOVERWRITE lock after the plain one may write what they read.
//
// That promise rests on the game knowing which draws the GPU is done with, and D3D9's way of telling it is an event
// query: a ring buffer may wait for an event and then write over its start with NOOVERWRITE, not DISCARD. So with
// these uploads an event is answered only once the GPU has reached it, a GLsync made at its Issue (q_issue); with
// glBufferSubData GL's order keeps such a write after the draws before it, and events are answered at once, as before.
//
// Where Mesa runs its own thread for the context (glthread: by default with AMD's radeonsi and with zink, and with
// RS_GL_MTENGINE=1 where the driver can), a map waits for that thread to catch up, where glBufferSubData is handed to
// it, and those drivers copy a glBufferSubData into a busy buffer rather than wait: on an AMD Renoir, 300 uploads a
// frame, each after 300 other calls, took 3.2 ms a frame mapped and 0.4 ms with glBufferSubData. So there the uploads
// stay glBufferSubData. LP_D3D9_UNSYNC=0: glBufferSubData always, as before; =1: unsynchronized, glthread or not. The
// device's release logs how many uploads went each way (d3d9_buffer_uploads) and how many events waited for the GPU.
//
// All that is OpenGL's. The Vulkan renderer takes the bytes a draw reads as the draw is issued, and never waits for the
// GPU to do so: whatever LP_D3D9_UNSYNC says, nothing is unsynchronized there, and an event is answered at once. It takes
// them from the guest copy itself (shared: rs_gfx_buffer_memory, d3d9_create_buffer). So an Unlock's glBufferSubData
// copies nothing and only says what has changed, and no draw has to work out what it reads.
#define GL_MAP_READ_BIT 0x0001
#define GL_MAP_WRITE_BIT 0x0002
#define GL_MAP_INVALIDATE_RANGE_BIT 0x0004
#define GL_MAP_UNSYNCHRONIZED_BIT 0x0020
#define GL_SYNC_FLUSH_COMMANDS_BIT 0x0001
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#define GL_ALREADY_SIGNALED 0x911A
#define GL_TIMEOUT_EXPIRED 0x911B
#define GL_CONDITION_SATISFIED 0x911C
#define GL_WAIT_FAILED 0x911D
typedef void *(*map_range_fn)(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access);

uint64_t d3d9_buffer_uploads[2][2], d3d9_events[2];

// glFenceSync, glClientWaitSync and glDeleteSync (core since OpenGL 3.2), for event queries
static struct {
    void *(*fence)(GLenum condition, GLbitfield flags);
    GLenum (*wait)(void *sync, GLbitfield flags, uint64_t timeout);
    void (*del)(void *sync);
} sync_gl;

// Whether Mesa runs its own thread for this process's OpenGL: its glthread is named gl0, after the process's name and
// a colon where there is room ("rs2014_lp:gl0"), and is made with the context.
static int mesa_glthread(void) {
    DIR *d = opendir("/proc/self/task");
    struct dirent *e;
    int found = 0;
    while (d && !found && (e = readdir(d))) {
        char path[64], name[32];
        snprintf(path, sizeof path, "/proc/self/task/%s/comm", e->d_name);
        FILE *f = e->d_name[0] != '.' ? fopen(path, "r") : 0;
        if (!f) continue;
        if (fgets(name, sizeof name, f)) {
            size_t n = strcspn(name, "\n");
            found = (n == 3 || (n > 3 && name[n - 4] == ':')) && !strncmp(name + n - 3, "gl0", 3);
        }
        fclose(f);
    }
    if (d) closedir(d);
    return found;
}

// Mesa's functions that libRSOpenGL's table (the game's OpenGL, which the layer's other calls go through) hasn't, found
// where libRSSystemGL finds the table's (linux/gl/system_gl.c: libglvnd's libOpenGL, else libGL), or by its
// own way to the driver where that isn't those (OpenGL ES, a recording).
static void *mesas(const char *name) {
    void *ours = dlopen("/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL", RTLD_NOW | RTLD_LOCAL);
    int (*through)(void) = ours ? (int (*)(void))dlsym(ours, "rs_system_gl_through") : 0;
    void *(*find)(const char *) = through && through() ? (void *(*)(const char *))dlsym(ours, "rs_system_gl_find") : 0;
    if (find) return find(name);
    void *lib = dlopen("libOpenGL.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    return lib ? dlsym(lib, name) : 0;
}

// glMapBufferRange, with the sync calls. NULL when the uploads are glBufferSubData, so also without the sync calls.
// Decided at the first upload or event, with the context made.
static void (*buffer_storage(void))(GLenum, GLsizeiptr, const void *, GLbitfield);
static map_range_fn map_range(void) {
    static map_range_fn fn;
    static int looked;  // (under the device lock)
    if (looked) return fn;
    looked = 1;
    const char *e = getenv("LP_D3D9_UNSYNC"), *why = 0;
    if (rs_gfx_backend() != RS_GFX_GL) why = "the renderer isn't OpenGL";
    else if (e && *e == '0') why = "LP_D3D9_UNSYNC=0";
    else if (!(e && *e == '1') && mesa_glthread()) why = "Mesa runs its own thread; LP_D3D9_UNSYNC=1: unsynchronized";
    if (!why) {
        fn = (map_range_fn)mesas("glMapBufferRange");
        if (fn) {
            sync_gl.fence = (void *(*)(GLenum, GLbitfield))mesas("glFenceSync");
            sync_gl.wait = (GLenum(*)(void *, GLbitfield, uint64_t))mesas("glClientWaitSync");
            sync_gl.del = (void (*)(void *))mesas("glDeleteSync");
            if (!sync_gl.fence || !sync_gl.wait || !sync_gl.del) fn = 0;
        }
        why = fn ? 0 : "no glMapBufferRange or glFenceSync";
    }
    if (why) fprintf(stderr, "d3d9: dynamic buffers upload at the draw with glBufferSubData (%s)\n", why);
    else fputs("d3d9: dynamic buffers upload at the draw unsynchronized (LP_D3D9_UNSYNC=0: with glBufferSubData)\n",
               stderr);
    return fn;
}

int d3d9_buffer_unsync(void) { return map_range() != 0; }
int d3d9_buffer_mapped(void) { return buffer_storage() != 0; }

// Whether an event query waits for the GPU: where dynamic buffers upload at the draw unsynchronized.
static int events_fenced(void) { return lazy_on() && map_range(); }

// LP_D3D9_MAPPED=1 (Android's default; 0: not): a dynamic buffer's storage stays mapped (GL_ARB_buffer_storage, or
// GL_EXT_buffer_storage), so an unsynchronized upload is a copy and no call of the driver. The main menu uploads about
// 120 times a frame and its "are you sure" 20, and on a Galaxy S25 Ultra the menu was the slower by far, where a PC
// takes the same time for both. A DISCARD takes another of the buffer's storages, one the GPU is done with, and so does
// a lock that may write over what earlier draws read (neither DISCARD nor NOOVERWRITE), with all of the guest's copy to
// be written again: Mesa's glBufferSubData doesn't keep such storage as those draws have it.
static void (*buffer_storage(void))(GLenum, GLsizeiptr, const void *, GLbitfield) {
    static void (*fn)(GLenum, GLsizeiptr, const void *, GLbitfield);
    static int looked;
    if (looked) return fn;
    looked = 1;
#ifdef __ANDROID__
    int want = 1;
#else
    int want = 0;
#endif
    const char *e = getenv("LP_D3D9_MAPPED");
    if (e && *e) want = *e != '0';
    // (what looks at a buffer's contents as the driver's calls give them would miss such a copy: a recording of the
    // calls, and the tile rules, which a VideoCore has)
    const unsigned char *(*string)(GLenum) = (const unsigned char *(*)(GLenum))mesas("glGetString");
    const char *tiles = getenv("RS_GL_TILES"), *chip = string ? (const char *)string(0x1F01 /* GL_RENDERER */) : 0;
    int seen = getenv("RS_GL_RECORD") != 0;
    if (tiles && *tiles) seen |= strcmp(tiles, "0") != 0;
    else if (chip) seen |= strstr(chip, "V3D") || strstr(chip, "VideoCore");
    if (!want || seen || !lazy_on() || !map_range()) return 0;
    const unsigned char *(*name)(GLenum, GLuint) = (const unsigned char *(*)(GLenum, GLuint))mesas("glGetStringi");
    void (*many)(GLenum, GLint *) = (void (*)(GLenum, GLint *))mesas("glGetIntegerv");  // (the table's counts Apple's)
    GLint n = 0;
    const char *call = 0;
    if (many) many(0x821D /* GL_NUM_EXTENSIONS */, &n);
    for (GLint i = 0; name && i < n && !call; i++) {
        const char *x = (const char *)name(0x1F03 /* GL_EXTENSIONS */, (GLuint)i);
        if (x && !strcmp(x, "GL_EXT_buffer_storage")) call = "glBufferStorageEXT";
        else if (x && !strcmp(x, "GL_ARB_buffer_storage")) call = "glBufferStorage";
    }
    // (from EGL, which every context here is made with: an extension's function is in no library by name)
    void *egl = call ? dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL) : 0;
    if (call && !egl) egl = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
    void *(*proc)(const char *) = egl ? (void *(*)(const char *))dlsym(egl, "eglGetProcAddress") : 0;
    if (proc) fn = (void (*)(GLenum, GLsizeiptr, const void *, GLbitfield))proc(call);
    fprintf(stderr, "d3d9: dynamic buffers %s\n", fn ? "stay mapped (LP_D3D9_MAPPED=0: mapped for each upload)"
                                                     : "are mapped for each upload: no GL_EXT_buffer_storage");
    return fn;
}

// One more storage for b, now its own, with FIRST in it (NULL: undefined); 0 when there can't be
static int store_make(d3d9_buffer *b, const void *first) {
    enum { MAP = 0x0002 | 0x0040 | 0x0080, DYNAMIC = 0x0100 };  // write, persistent, coherent; glBufferSubData too
    GLenum tg = b->is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
    int k = b->stores;
    if (k == 16) return 0;
    GLuint name = 0;
    glGenBuffers(1, &name);
    glBindBuffer(tg, name);
    buffer_storage()(tg, (GLsizeiptr)b->size, first, MAP | DYNAMIC);
    void *m = map_range()(tg, 0, (GLsizeiptr)b->size, MAP);
    if (!m) {
        d3d9_log_once("d3d9: a buffer's storage can't stay mapped (0x%x)\n", glGetError());
        glDeleteBuffers(1, &name);
        return 0;
    }
    b->store[k].buf = name, b->store[k].map = m, b->store[k].fence = 0;
    b->stores++, b->at = k, b->buf = name;
    return 1;
}

// A DISCARD: a storage that the GPU is done with, a new one, or, with sixteen in use, the one left the longest ago,
// which it waits for. (Asked without a flush: the frames' ends flush.)
static uint64_t store_most, store_waits;
static void store_next(d3d9_buffer *b) {
    static uint64_t left;
    b->store[b->at].fence = sync_gl.fence(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    b->store[b->at].left = ++left;
    int k = -1, oldest = -1;
    for (int i = 1; i < b->stores && k < 0; i++) {
        int j = (b->at + i) % b->stores;
        void *f = b->store[j].fence;
        GLenum how = f ? sync_gl.wait(f, 0, 0) : GL_ALREADY_SIGNALED;
        if (how == GL_ALREADY_SIGNALED || how == GL_CONDITION_SATISFIED) k = j;
        else if (oldest < 0 || b->store[j].left < b->store[oldest].left) oldest = j;
    }
    if (k < 0 && store_make(b, 0)) {
        if ((uint64_t)b->stores > store_most) store_most = (uint64_t)b->stores;
        return;
    }
    if (k < 0) {
        k = oldest < 0 ? b->at : oldest;
        store_waits++;
        GLenum how = sync_gl.wait(b->store[k].fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000);
        if (how != GL_ALREADY_SIGNALED && how != GL_CONDITION_SATISFIED) glFinish();
    }
    if (b->store[k].fence) sync_gl.del(b->store[k].fence);
    b->store[k].fence = 0;
    b->at = k, b->buf = b->store[k].buf;
}

// New storage for all of b, whose contents are undefined from here (b bound, where it isn't mapped)
static void storage_new(d3d9_buffer *b) {
    if (b->stores) store_next(b);
    glBindBuffer(b->is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER, b->buf);
    if (!b->stores)
        glBufferData(b->is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER, (GLsizeiptr)b->size, 0, GL_DYNAMIC_DRAW);
}

// n bytes from src into the buffer bound to tg at lo, unsynchronized; 0 when not (then glBufferSubData)
static int write_unsync(GLenum tg, uint32_t lo, uint32_t n, const void *src) {
    map_range_fn map = map_range();
    void *p = map ? map(tg, (GLintptr)lo, (GLsizeiptr)n, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT |
                                                         GL_MAP_UNSYNCHRONIZED_BIT)
                  : 0;
    if (!p) {
        if (map) d3d9_log_once("d3d9: glMapBufferRange failed (0x%x): an upload with glBufferSubData\n", glGetError());
        return 0;
    }
    memcpy(p, src, n);
    return glUnmapBuffer(tg);  // GL_FALSE: the store was lost while mapped (which Mesa never says)
}

// A fill's bytes go to the GPU's copy alone, straight from where the game has them (d3d9_buffer_fill), and only those
// that a draw reads: from the start through 45 s of a song the game sent 23.9 GB of vertices, and its draws read 1.5 of
// them. It has room for 65,536 vertices, say, in a stream that holds two or three thousand, and copies the room.
// LP_D3D9_FILL=0: all of them, through the guest's copy too, as a Lock and an Unlock have them. =all: all of them, once.
// =check: as without it, and every draw's reads are held to what the buffer was sent (d3d9_buffer_read).
uint64_t d3d9_buffer_fills[2][2], d3d9_buffer_left[2][2], d3d9_buffer_checks[3];
enum { FILL_TWICE, FILL_ALL, FILL_READ, FILL_CHECKED };
static int fill_once(void) {
    static int how = -1;
    if (how < 0) {
        const char *e = getenv("LP_D3D9_FILL");
        how = !e || !*e ? FILL_READ : *e == '0' ? FILL_TWICE : *e == 'a' ? FILL_ALL : *e == 'c' ? FILL_CHECKED : FILL_READ;
    }
    return how;
}
static void sent(d3d9_buffer *b, uint32_t lo, uint32_t hi, int is) {
    if (!b->sent && !(b->sent = calloc(1, b->size))) return;
    memset(b->sent + lo, is ? 1 : 2, hi - lo);
}
static void checks_said(void) {
    fprintf(stderr, "d3d9: fills checked: %llu reads of draws, %llu of bytes that were not sent; %llu pieces copied late "
                    "had changed\n",
            (unsigned long long)d3d9_buffer_checks[0], (unsigned long long)d3d9_buffer_checks[1],
            (unsigned long long)d3d9_buffer_checks[2]);
}
void d3d9_buffer_read(d3d9_buffer *b, uint64_t lo, uint64_t hi) {
    if (!b->sent || lo >= hi || hi > b->size) return;
    if (memchr(b->sent + lo, 2, hi - lo)) {
        d3d9_buffer_checks[1]++;
        d3d9_log_once("d3d9: a draw reads bytes that no fill sent (a buffer of %u, from %u)\n", b->size, (uint32_t)lo);
    }
    uint64_t n = ++d3d9_buffer_checks[0];
    if (n >= 1024 && !(n & (n - 1))) checks_said();
}

// A Lock of a buffer that fills went into past the guest's copy: the copy gets them back first, for the guest to read,
// and for the uploads after its Unlock, which are of the copy. The game fills some buffers and locks others, so this is
// for what might come. A DISCARD's contents are undefined.
static void aside_back(d3d9_buffer *b, uint32_t flags) {
    uint32_t lo = b->aside_lo, hi = b->aside_hi;
    b->aside_lo = b->aside_hi = 0;
    if (b->src) {  // the game has all of it still; what is pending goes on from the guest's copy
        memcpy(RC32_H(b->mem), b->src, b->size);
        b->src = 0;
        return;
    }
    if ((flags & LOCK_DISCARD) && (b->usage & USAGE_DYNAMIC)) return;
    static map_range_fn map;
    if (!map) map = (map_range_fn)mesas("glMapBufferRange");
    glBindBuffer(GL_ARRAY_BUFFER, b->buf);
    GLuint copy = 0;
    if (b->stores) {  // (its storage stays mapped, to be written: a copy of the bytes is read)
        void (*copies)(GLenum, GLenum, GLintptr, GLintptr, GLsizeiptr) =
            (void (*)(GLenum, GLenum, GLintptr, GLintptr, GLsizeiptr))mesas("glCopyBufferSubData");
        glGenBuffers(1, &copy);
        glBindBuffer(0x8F37 /* GL_COPY_WRITE_BUFFER */, copy);
        glBufferData(0x8F37, (GLsizeiptr)b->size, 0, 0x88E1 /* GL_STREAM_READ */);
        if (copies) copies(GL_ARRAY_BUFFER, 0x8F37, (GLintptr)lo, (GLintptr)lo, (GLsizeiptr)(hi - lo));
        glBindBuffer(0x8F37, 0);
        glBindBuffer(GL_ARRAY_BUFFER, copy);
    }
    const void *p = map ? map(GL_ARRAY_BUFFER, (GLintptr)lo, (GLsizeiptr)(hi - lo), GL_MAP_READ_BIT) : 0;
    d3d9_log_once("d3d9: a filled buffer locked: its bytes read back%s\n", p ? "" : ": glMapBufferRange failed");
    if (p) {
        memcpy(RC32_H(b->mem + lo), p, hi - lo);
        glUnmapBuffer(GL_ARRAY_BUFFER);
    }
    if (copy) glDeleteBuffers(1, &copy);
}

void d3d9_buffer_log_uploads(void) {
    uint64_t(*u)[2] = d3d9_buffer_uploads;
    if (u[0][0] || u[1][0])
        fprintf(stderr, "d3d9: dynamic buffers' uploads at draws: %llu unsynchronized (%.1f MB), %llu with "
                        "glBufferSubData (%.1f MB)\n",
                (unsigned long long)u[0][0], (double)u[0][1] / 1048576, (unsigned long long)u[1][0],
                (double)u[1][1] / 1048576);
    if (store_most)
        fprintf(stderr, "d3d9: buffers that stay mapped: at most %llu storages for one, %llu waits for the GPU\n",
                (unsigned long long)store_most, (unsigned long long)store_waits);
    u = d3d9_buffer_fills;
    if (u[0][0] || u[1][0])
        fprintf(stderr, "d3d9: buffers filled at once: %llu unsynchronized (%.1f MB), %llu with glBufferSubData (%.1f "
                        "MB)\n",
                (unsigned long long)u[0][0], (double)u[0][1] / 1048576, (unsigned long long)u[1][0],
                (double)u[1][1] / 1048576);
    u = d3d9_buffer_left;
    if (u[0][0] || u[1][0])
        fprintf(stderr, "d3d9: and of what no draw reads left out: %.1f MB in %llu of them; %llu static ones (%.1f MB) "
                        "copied as the draws read them\n",
                (double)u[0][1] / 1048576, (unsigned long long)u[0][0], (unsigned long long)u[1][0],
                (double)u[1][1] / 1048576);
    if (d3d9_buffer_checks[0]) checks_said();
    if (d3d9_events[0])
        fprintf(stderr, "d3d9: event queries: %llu waited for the GPU, %llu answers of not yet\n",
                (unsigned long long)d3d9_events[0], (unsigned long long)d3d9_events[1]);
}
#endif

void d3d9_buffer_sync(d3d9_buffer *b, uint64_t lo, uint64_t hi) {
#ifdef __linux__
    if (b->src) {  // (what draws read of it, for the next time)
        uint32_t end = hi < b->size ? (uint32_t)hi : b->size;
        if (b->took_hi <= b->took_lo) b->took_lo = (uint32_t)lo, b->took_hi = end;
        if (lo < b->took_lo) b->took_lo = (uint32_t)lo;
        if (end > b->took_hi) b->took_hi = end;
    }
#endif
    if (hi > b->pend_hi) hi = b->pend_hi;
    if (lo < b->pend_lo) lo = b->pend_lo;
    if (lo >= hi) return;
    for (int k = 0; k < b->nclean && k < 8; k++)
        if (lo >= b->clean_lo[k] && hi <= b->clean_hi[k]) return;
    GLenum tg = b->is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
#ifdef __linux__
    int still = b->stores && !b->waits;  // (its storage stays mapped: no call)
    if (!still) glBindBuffer(tg, b->buf);
    const void *src = b->src ? b->src + lo : (const uint8_t *)RC32_H(b->mem + (uint32_t)lo);
    if (b->src && b->sent) d3d9_buffer_checks[2] += memcmp(src, RC32_H(b->mem + (uint32_t)lo), hi - lo) != 0;
    int sub = !still && (b->waits || !write_unsync(tg, (uint32_t)lo, (uint32_t)(hi - lo), src));
    if (still) memcpy(b->store[b->at].map + lo, src, hi - lo);
    if (sub) glBufferSubData(tg, (GLintptr)lo, (GLsizeiptr)(hi - lo), src);
    d3d9_buffer_uploads[sub][0]++;
    d3d9_buffer_uploads[sub][1] += hi - lo;
#else
    glBindBuffer(tg, b->buf);
    glBufferSubData(tg, (GLintptr)lo, (GLsizeiptr)(hi - lo), RC32_H(b->mem + (uint32_t)lo));
#endif
    if (lo == b->pend_lo && hi == b->pend_hi) b->pend_lo = b->pend_hi = 0;
    else if (lo == b->pend_lo) b->pend_lo = (uint32_t)hi;
    else if (hi == b->pend_hi) b->pend_hi = (uint32_t)lo;
    else {  // from the middle: pending stays, the range is clean until the next lock
        int k = b->nclean++ & 7;
        b->clean_lo[k] = (uint32_t)lo;
        b->clean_hi[k] = (uint32_t)hi;
    }
}

// Whether an Unlock leaves the upload to the draws (lazy_on): not of a buffer the renderer reads in the guest's copy.
static int uploads_at_draws(const d3d9_buffer *b) {
#ifdef __linux__
    if (b->shared) return 0;
#endif
    return (b->usage & USAGE_DYNAMIC) && lazy_on();
}

static void buffer_unlock(d3d9_buffer *b) {
    D3D9_WATCH(D3D9W_UNLOCK, b->o.guest, 0, 0, 0, 0, 0);
    if (b->seen && b->dirty_hi > b->dirty_lo) {  // written: the vertex ranges of its draws are no longer known
        free(b->seen);
        b->seen = 0;
    }
#ifdef __linux__
    if (b->sent && b->dirty_hi > b->dirty_lo) sent(b, b->dirty_lo, b->dirty_hi, 1);
#endif
    if (b->locks > 0 && --b->locks == 0 && b->dirty_hi > b->dirty_lo && uploads_at_draws(b)) {
        if (b->discard) {  // new storage; the old contents are undefined
#ifdef __linux__
            storage_new(b);
#else
            GLenum tg = b->is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
            glBindBuffer(tg, b->buf);
            glBufferData(tg, (GLsizeiptr)b->size, 0, GL_DYNAMIC_DRAW);
#endif
            b->pend_lo = 0;
            b->pend_hi = b->size;
        } else if (b->pend_hi > b->pend_lo) {
            if (b->dirty_lo < b->pend_lo) b->pend_lo = b->dirty_lo;
            if (b->dirty_hi > b->pend_hi) b->pend_hi = b->dirty_hi;
        } else {
            b->pend_lo = b->dirty_lo;
            b->pend_hi = b->dirty_hi;
        }
#ifdef __linux__
        if (b->stores && b->plain && !b->discard) storage_new(b), b->pend_lo = 0, b->pend_hi = b->size;
        else b->waits = !b->discard && (b->waits || b->plain);
#endif
        b->nclean = 0;
        b->dirty_lo = b->dirty_hi = 0;
        b->discard = 0;
    } else if (b->locks == 0 && b->dirty_hi > b->dirty_lo) {
        GLenum tg = b->is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
        glBindBuffer(tg, b->buf);
        // DISCARD: the rest of the buffer is undefined, so the GL buffer may take new storage
        // without copying the old (a sub-range write into storage the GPU still reads copies the
        // whole buffer first)
        if (b->discard) glBufferData(tg, (GLsizeiptr)b->size, 0, GL_DYNAMIC_DRAW);
        glBufferSubData(tg, (GLintptr)b->dirty_lo, (GLsizeiptr)(b->dirty_hi - b->dirty_lo), RC32_H(b->mem + b->dirty_lo));
#ifdef __linux__
        // (what d3d9_buffer_from still owes lies over these bytes too, and a draw before may read them: in its turn)
        if (b->pend_hi > b->pend_lo) b->waits = 1;
#endif
        b->dirty_lo = b->dirty_hi = 0;
        b->discard = 0;
    }
#ifdef __linux__
    if (!b->locks) b->plain = 0;
#endif
}

static uint64_t b_unlock(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_buffer *b = buf_of(a[0]);
    if (!b) return D3DERR_INVALIDCALL;
    d3d9_dev_lock(b->dev);
    buffer_unlock(b);
    d3d9_dev_unlock(b->dev);
    return D3D_OK;
}

int d3d9_buffer_from(d3d9_buffer *b, const void *src, uint32_t n) {
#ifdef __linux__
    enum { SMALL = 16384 };  // (not worth new storage each time)
    if (b->shared || b->locks || b->is_index || (b->usage & USAGE_DYNAMIC) || n != b->size || n < SMALL ||
        fill_once() < FILL_READ || !lazy_on())
        return 0;
    if (!b->from_before) return b->from_before = 1, 0;  // (most are written once: all of it then, and nothing pending)
    // New storage, as what was there is written over: no draw has read it, so nothing waits for the GPU. What draws read
    // of the last goes at once, and a little more, as it may have grown.
    uint32_t lo = b->took_lo, hi = b->took_hi, more = (hi - lo) / 4;
    glBindBuffer(GL_ARRAY_BUFFER, b->buf);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)b->size, 0, GL_DYNAMIC_DRAW);
    b->src = src;
    b->pend_lo = b->aside_lo = 0;
    b->pend_hi = b->aside_hi = b->size;
    b->nclean = b->waits = 0;
    if (fill_once() == FILL_CHECKED) {
        memcpy(RC32_H(b->mem), src, n);
        sent(b, 0, n, 1);
    }
    if (hi > lo) d3d9_buffer_sync(b, lo, more < b->size - hi ? hi + more : b->size);
    b->took_lo = b->took_hi = 0;
    d3d9_buffer_left[1][0]++;
    d3d9_buffer_left[1][1] += n;
    return 1;
#else
    (void)b, (void)src, (void)n;
    return 0;
#endif
}

int d3d9_buffer_fill(d3d9_buffer *b, uint32_t off, const void *src, uint32_t n, uint32_t flags, uint32_t lo,
                     uint32_t hi) {
    if (b->locks || off > b->size || n > b->size - off || (flags & LOCK_READONLY)) return 0;
    if (hi > n) hi = n;
    if (lo > hi) lo = hi;
#ifdef __linux__
    if (fill_once() < FILL_READ) lo = 0, hi = n;
    int dynamic = (b->usage & USAGE_DYNAMIC) != 0;
    if (b->shared) {  // the renderer reads the guest's copy: that gets them, and it is told which
        GLenum tg = b->is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
        free(b->seen);
        b->seen = 0;
        glBindBuffer(tg, b->buf);
        if (dynamic && (flags & LOCK_DISCARD)) glBufferData(tg, (GLsizeiptr)b->size, 0, GL_DYNAMIC_DRAW);
        if (hi == lo) return 1;
        memcpy(RC32_H(b->mem + off + lo), (const uint8_t *)src + lo, hi - lo);
        glBufferSubData(tg, (GLintptr)(off + lo), (GLsizeiptr)(hi - lo), RC32_H(b->mem + off + lo));
        return 1;
    }
    // (a storage that stays mapped, and a fill over what earlier draws may read: as a Lock and an Unlock have it,
    // above)
    int anew = b->stores && !(flags & (LOCK_DISCARD | LOCK_NOOVERWRITE));
    if (!b->is_index && fill_once() && (!dynamic || lazy_on()) && !anew) {
        glBindBuffer(GL_ARRAY_BUFFER, b->buf);
        if (dynamic && (flags & LOCK_DISCARD)) {  // new storage; what was there is undefined, in the guest's copy too
            storage_new(b);
            b->aside_lo = b->aside_hi = 0;
            b->waits = 0;
        } else {
            // what locks wrote before, or d3d9_buffer_from owes, unless all of it is written now
            if (b->pend_hi > b->pend_lo && (off || n < b->size)) d3d9_buffer_sync(b, 0, b->size);
            b->src = 0;  // (the guest's copy stays aside, all of it)
            if (dynamic && !(flags & LOCK_NOOVERWRITE)) b->waits = 1;
        }
        b->pend_lo = b->pend_hi = 0;
        b->nclean = 0;
        if (fill_once() == FILL_CHECKED) sent(b, off, off + n, 0), sent(b, off + lo, off + hi, 1);
        if (n > hi - lo) {
            d3d9_buffer_left[0][0]++;
            d3d9_buffer_left[0][1] += n - (hi - lo);
            off += lo, src = (const uint8_t *)src + lo, n = hi - lo;
            if (!n) return 1;
        }
        int still = b->stores && !b->waits;
        if (still) memcpy(b->store[b->at].map + off, src, n);
        int sub = !still && (!dynamic || b->waits || !write_unsync(GL_ARRAY_BUFFER, off, n, src));
        if (sub) glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)off, (GLsizeiptr)n, src);
        d3d9_buffer_fills[sub][0]++;
        d3d9_buffer_fills[sub][1] += n;
        if (b->aside_hi <= b->aside_lo) b->aside_lo = off, b->aside_hi = off + n;
        if (off < b->aside_lo) b->aside_lo = off;
        if (off + n > b->aside_hi) b->aside_hi = off + n;
        return 1;
    }
#endif
    buffer_lock(b, 0, b->size, flags);
    memcpy(RC32_H(b->mem + off + lo), (const uint8_t *)src + lo, hi - lo);
    buffer_unlock(b);
    return 1;
}

static uint64_t b_desc(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_buffer *b = buf_of(a[0]);
    if (!b || !a[1]) return D3DERR_INVALIDCALL;
    if (b->is_index) {
        uint32_t desc[5] = {b->format, RTYPE_INDEXBUFFER, b->usage, b->pool, b->size};
        memcpy(RC32_H(a[1]), desc, 20);
    } else {
        uint32_t desc[6] = {0x64 /* D3DFMT_VERTEXDATA */, RTYPE_VERTEXBUFFER, b->usage, b->pool, b->size, b->fvf};
        memcpy(RC32_H(a[1]), desc, 24);
    }
    return D3D_OK;
}

W32_IN(b_lock, 5) W32_IN(b_unlock, 1)  // (in every frame, as the device's: d3d9_device.c)

static const d3d9_slot vb_slots[] = {
    RESOURCE_SLOTS("IDirect3DVertexBuffer9"),
    W32_SLOT("IDirect3DVertexBuffer9::Lock", 5, b_lock),
    W32_SLOT("IDirect3DVertexBuffer9::Unlock", 1, b_unlock),
    {"IDirect3DVertexBuffer9::GetDesc", 2, 0, b_desc},
};
static const d3d9_slot ib_slots[] = {
    RESOURCE_SLOTS("IDirect3DIndexBuffer9"),
    W32_SLOT("IDirect3DIndexBuffer9::Lock", 5, b_lock),
    W32_SLOT("IDirect3DIndexBuffer9::Unlock", 1, b_unlock),
    {"IDirect3DIndexBuffer9::GetDesc", 2, 0, b_desc},
};

static void buffer_destroy(d3d9_obj *o) {
    d3d9_buffer *b = (d3d9_buffer *)o;
#ifdef __linux__
    for (int k = 0; k < b->stores; k++) {  // (deleting one ends its map)
        if (b->store[k].fence) sync_gl.del(b->store[k].fence);
        glDeleteBuffers(1, &b->store[k].buf);
        b->buf = 0;
    }
#endif
    if (b->buf) glDeleteBuffers(1, &b->buf);
    w32_gfree(b->mem, b->size);
    free(b->seen);
#ifdef __linux__
    free(b->sent);
#endif
    free(b);
}

uint32_t d3d9_create_buffer(d3d9_device *d, int is_index, uint32_t len, uint32_t usage, uint32_t fmt_or_fvf,
                            uint32_t pool, uint32_t *out) {
    *out = 0;
    if (!len) return D3DERR_INVALIDCALL;
    d3d9_buffer *b = calloc(1, sizeof *b);
    b->o.kind = is_index ? D3D9K_IB : D3D9K_VB;
    b->o.destroy = buffer_destroy;
    b->dev = d;
    b->is_index = is_index;
    b->size = len;
    b->usage = usage;
    b->pool = pool;
    if (is_index) b->format = fmt_or_fvf == FMT_INDEX32 ? FMT_INDEX32 : FMT_INDEX16;
    else b->fvf = fmt_or_fvf;
    b->mem = w32_galloc(len);
    if (!b->mem) {
        free(b);
        return E_OUTOFMEMORY_;
    }
    GLenum tg = is_index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
    glGenBuffers(1, &b->buf);
    glBindBuffer(tg, b->buf);
    const void *first = 0;
#ifdef __linux__
    first = RC32_H(b->mem);  // (zeros: a fill writes its own bytes alone, and what nobody has written stays the same
                             // in both copies)
#endif
    glBufferData(tg, (GLsizeiptr)len, first, (usage & USAGE_DYNAMIC) ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
#ifdef __linux__
    b->shared = rs_gfx_buffer_memory(b->buf, RC32_H(b->mem), len);
    if (!b->shared && (usage & USAGE_DYNAMIC) && buffer_storage()) {
        GLuint was = b->buf;
        if (store_make(b, first)) glDeleteBuffers(1, &was);
        else glBindBuffer(tg, b->buf = was);
    }
#endif
    const d3d9_slot *slots = is_index ? ib_slots : vb_slots;
    if (!d3d9_obj_publish(&b->o, d3d9_vtable(slots, (int)(sizeof vb_slots / sizeof vb_slots[0])))) {
        buffer_destroy(&b->o);
        return E_OUTOFMEMORY_;
    }
    *out = b->o.guest;
    return D3D_OK;
}

// --- vertex declarations ---------------------------------------------------------------------
static uint64_t decl_get(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    // pElement, pNumElements
    d3d9_decl *dc = (d3d9_decl *)d3d9_obj_get(a[0], D3D9K_DECL);
    if (!dc || !a[2]) return D3DERR_INVALIDCALL;
    if (a[1]) {
        for (int k = 0; k < dc->n; k++) memcpy(RC32_H(a[1] + 8 * k), &dc->e[k], 8);
        static const uint8_t end[8] = {0xFF, 0, 0, 0, DT_UNUSED, 0, 0, 0};
        memcpy(RC32_H(a[1] + 8 * dc->n), end, 8);
    }
    d3d9_wr32(a[2], (uint32_t)dc->n + 1);
    return D3D_OK;
}
static uint64_t obj_get_device(rc_ctx *c, uint32_t self, const uint32_t *a) { return r_get_device(c, self, a); }

static const d3d9_slot decl_slots[] = {
    {"IDirect3DVertexDeclaration9::QueryInterface", 3, 0, r_qi},
    {"IDirect3DVertexDeclaration9::AddRef", 1, 0, r_addref},
    {"IDirect3DVertexDeclaration9::Release", 1, 0, r_release},
    {"IDirect3DVertexDeclaration9::GetDevice", 2, 0, obj_get_device},
    {"IDirect3DVertexDeclaration9::GetDeclaration", 3, 0, decl_get},
};

static d3d9_decl *decl_new(d3d9_device *d) {
    d3d9_decl *dc = calloc(1, sizeof *dc);
    dc->o.kind = D3D9K_DECL;
    dc->o.destroy = (void (*)(d3d9_obj *))free;
    dc->dev = d;
    if (!d3d9_obj_publish(&dc->o, d3d9_vtable(decl_slots, (int)(sizeof decl_slots / sizeof decl_slots[0])))) {
        free(dc);
        return 0;
    }
    return dc;
}

uint32_t d3d9_create_decl(d3d9_device *d, uint32_t elems, uint32_t *out) {
    *out = 0;
    d3d9_decl *dc = decl_new(d);
    if (!dc) return E_OUTOFMEMORY_;
    for (int k = 0; k < 64; k++) {
        d3d9_velem e;
        memcpy(&e, RC32_H(elems + 8 * (uint32_t)k), 8);
        if (e.stream == 0xFF || e.type == DT_UNUSED) break;
        if (e.method != 0) d3d9_log_once("d3d9: vertex element method %u (tessellation) ignored\n", e.method);
        dc->e[dc->n++] = e;
    }
    *out = dc->o.guest;
    return D3D_OK;
}

// FVF declarations, cached per FVF for the device's lifetime.
static struct { uint32_t fvf; d3d9_decl *dc; } fvf_cache[64];
static int nfvf;

d3d9_decl *d3d9_decl_from_fvf(d3d9_device *d, uint32_t fvf) {
    for (int k = 0; k < nfvf; k++)
        if (fvf_cache[k].fvf == fvf && fvf_cache[k].dc->dev == d) return fvf_cache[k].dc;
    d3d9_decl *dc = decl_new(d);
    if (!dc) return 0;
    dc->fvf = fvf;
    uint16_t off = 0;
#define ADD(t, u, i, sz) do { dc->e[dc->n++] = (d3d9_velem){0, off, (t), 0, (u), (i)}; off += (sz); } while (0)
    uint32_t pos = fvf & FVF_POSITION_MASK;
    if (pos == FVF_XYZ) ADD(DT_FLOAT3, DU_POSITION, 0, 12);
    else if (pos == FVF_XYZRHW) ADD(DT_FLOAT4, DU_POSITIONT, 0, 16);
    else if (pos == FVF_XYZW) ADD(DT_FLOAT4, DU_POSITION, 0, 16);
    else if (pos >= FVF_XYZB1 && pos <= 0x00e) {
        int nb = (int)(pos - 0x004) / 2;  // XYZB1 = 6 .. XYZB5 = 14
        ADD(DT_FLOAT3, DU_POSITION, 0, 12);
        int weights = (fvf & 0x1000) ? nb - 1 : nb;  // LASTBETA_UBYTE4 / _D3DCOLOR
        if (weights > 0) ADD((uint8_t)(DT_FLOAT1 + weights - 1), DU_BLENDWEIGHT, 0, (uint16_t)(4 * weights));
        if (fvf & 0x1000) ADD(DT_UBYTE4, DU_BLENDINDICES, 0, 4);
    }
    if (fvf & FVF_NORMAL) ADD(DT_FLOAT3, DU_NORMAL, 0, 12);
    if (fvf & FVF_PSIZE) ADD(DT_FLOAT1, DU_PSIZE, 0, 4);
    if (fvf & FVF_DIFFUSE) ADD(DT_D3DCOLOR, DU_COLOR, 0, 4);
    if (fvf & FVF_SPECULAR) ADD(DT_D3DCOLOR, DU_COLOR, 1, 4);
    int ntex = (int)((fvf >> FVF_TEXCOUNT_SHIFT) & 15);
    for (int k = 0; k < ntex && k < 8; k++) {
        int code = (int)((fvf >> (16 + 2 * k)) & 3);
        int n = code == 0 ? 2 : code == 1 ? 3 : code == 2 ? 4 : 1;
        ADD((uint8_t)(DT_FLOAT1 + n - 1), DU_TEXCOORD, (uint8_t)k, (uint16_t)(4 * n));
    }
#undef ADD
    if (nfvf < 64) fvf_cache[nfvf++] = (typeof(fvf_cache[0])){fvf, dc};
    return dc;
}

// --- shaders --------------------------------------------------------------------------------
static uint64_t sh_get_function(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_obj *o = d3d9_obj_get(a[0], -1);
    if (!o || (o->kind != D3D9K_VS && o->kind != D3D9K_PS) || !a[2]) return D3DERR_INVALIDCALL;
    d3d9_shader *s = (d3d9_shader *)o;
    uint32_t bytes = 4 * d3d9_sm_get_info(s->sm)->ntokens;
    if (a[1]) {
        if (d3d9_rd32(a[2]) < bytes) return D3DERR_INVALIDCALL;
        memcpy(RC32_H(a[1]), d3d9_sm_tokens(s->sm), bytes);
    }
    d3d9_wr32(a[2], bytes);
    return D3D_OK;
}

static const d3d9_slot vs_slots[] = {
    {"IDirect3DVertexShader9::QueryInterface", 3, 0, r_qi},
    {"IDirect3DVertexShader9::AddRef", 1, 0, r_addref},
    {"IDirect3DVertexShader9::Release", 1, 0, r_release},
    {"IDirect3DVertexShader9::GetDevice", 2, 0, obj_get_device},
    {"IDirect3DVertexShader9::GetFunction", 3, 0, sh_get_function},
};
static const d3d9_slot ps_slots[] = {
    {"IDirect3DPixelShader9::QueryInterface", 3, 0, r_qi},
    {"IDirect3DPixelShader9::AddRef", 1, 0, r_addref},
    {"IDirect3DPixelShader9::Release", 1, 0, r_release},
    {"IDirect3DPixelShader9::GetDevice", 2, 0, obj_get_device},
    {"IDirect3DPixelShader9::GetFunction", 3, 0, sh_get_function},
};

static void shader_destroy(d3d9_obj *o) {
    d3d9_shader *s = (d3d9_shader *)o;
    d3d9_sm_free(s->sm);
    free(s->glsl);
    free(s);
}

uint32_t d3d9_create_shader(d3d9_device *d, int ps, uint32_t func, uint32_t *out) {
    *out = 0;
    char err[256] = "";
    // the bytecode ends with its end token; never read past the window
    uint32_t maxtok = (uint32_t)((0x100000000ull - func) / 4);
    if (maxtok > (1u << 20)) maxtok = 1u << 20;
    d3d9_sm *sm = d3d9_sm_parse(RC32_H(func), maxtok, err, sizeof err);
    if (!sm) {
        fprintf(stderr, "d3d9: Create%sShader: %s\n", ps ? "Pixel" : "Vertex", err);
        return D3DERR_INVALIDCALL;
    }
    if (d3d9_sm_get_info(sm)->is_ps != ps) {
        d3d9_sm_free(sm);
        return D3DERR_INVALIDCALL;
    }
    d3d9_shader *s = calloc(1, sizeof *s);
    s->o.kind = ps ? D3D9K_PS : D3D9K_VS;
    s->o.destroy = shader_destroy;
    s->dev = d;
    s->sm = sm;
    s->id = d->next_shader_id++;
    d3d9_shader_log_created(sm);
    // translate now: the pixel shader's GLSL is final; a vertex shader's is checked here and
    // generated again per pixel shader it is linked with
    char *g = d3d9_sm_glsl(sm, 0, err, sizeof err);
    if (!g) {
        const d3d9_sm_info *in = d3d9_sm_get_info(sm);
        fprintf(stderr, "d3d9: %s_%d_%d shader %u not translated (its draws are skipped): %s\n", ps ? "ps" : "vs",
                in->major, in->minor, s->id, err);
        s->failed = 1;
    }
    if (ps) s->glsl = g;
    else free(g);
    if (!d3d9_obj_publish(&s->o, ps ? d3d9_vtable(ps_slots, 5) : d3d9_vtable(vs_slots, 5))) {
        shader_destroy(&s->o);
        return E_OUTOFMEMORY_;
    }
    *out = s->o.guest;
    return D3D_OK;
}

// --- queries ---------------------------------------------------------------------------------
static d3d9_query *query_of(uint32_t g) { return (d3d9_query *)d3d9_obj_get(g, D3D9K_QUERY); }

static uint32_t query_size(uint32_t t) {
    switch (t) {
    case QT_EVENT: case QT_OCCLUSION: case QT_TIMESTAMPDISJOINT: return 4;
    case QT_TIMESTAMP: case QT_TIMESTAMPFREQ: return 8;
    }
    return 0;
}
static uint64_t q_type(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; d3d9_query *q = query_of(a[0]); return q ? q->type : 0; }
static uint64_t q_size(rc_ctx *c, uint32_t self, const uint32_t *a) { (void)c; d3d9_query *q = query_of(a[0]); return q ? query_size(q->type) : 0; }
static uint64_t q_issue(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_query *q = query_of(a[0]);
    if (!q) return D3DERR_INVALIDCALL;
    q->issued = 1;
#ifdef __linux__
    // an event where dynamic buffers upload unsynchronized: reached when the GPU has done the commands before it
    if (q->type == QT_EVENT && (a[1] & ISSUE_END)) {
        d3d9_dev_lock(q->dev);
        if (q->fence) sync_gl.del(q->fence);
        q->fence = events_fenced() ? sync_gl.fence(GL_SYNC_GPU_COMMANDS_COMPLETE, 0) : 0;
        if (q->fence) d3d9_events[0]++;
        d3d9_dev_unlock(q->dev);
    }
#endif
    return D3D_OK;
}
static uint64_t q_get_data(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    // pData, dwSize, dwGetDataFlags. An event is reached at once where GL keeps the order of commands and buffer
    // updates, which the dynamic buffers' unsynchronized uploads don't: there it is reached when its GLsync is (and
    // S_FALSE till then, for a NULL pData too). The counters are plausible constants.
    d3d9_query *q = query_of(a[0]);
    if (!q) return D3DERR_INVALIDCALL;
#ifdef __linux__
    if (q->fence) {  // (read again under the lock; without a fence the context isn't taken)
        d3d9_dev_lock(q->dev);
        int pending = 0;
        if (q->fence) {
            // flushed whatever dwGetDataFlags says, so a loop polling without D3DGETDATA_FLUSH still gets there
            GLenum r = sync_gl.wait(q->fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
            if (r == GL_WAIT_FAILED) d3d9_log_once("d3d9: glClientWaitSync failed (0x%x): an event reached\n", glGetError());
            pending = r == GL_TIMEOUT_EXPIRED;
            if (pending) d3d9_events[1]++;
            else {
                sync_gl.del(q->fence);
                q->fence = 0;
            }
        }
        d3d9_dev_unlock(q->dev);
        if (pending) return S_FALSE_;
    }
#endif
    uint32_t n = query_size(q->type);
    if (!a[1] || !a[2]) return D3D_OK;
    if (a[2] < n) return D3DERR_INVALIDCALL;
    uint64_t v = 0;
    switch (q->type) {
    case QT_EVENT: v = 1; break;
    case QT_OCCLUSION: v = 1; d3d9_log_once("d3d9: occlusion queries always report 1 pixel\n"); break;
    case QT_TIMESTAMP: {
        static mach_timebase_info_data_t tb;
        if (!tb.denom) mach_timebase_info(&tb);
        v = mach_absolute_time() * tb.numer / tb.denom;
        break;
    }
    case QT_TIMESTAMPFREQ: v = 1000000000ull; break;
    case QT_TIMESTAMPDISJOINT: v = 0; break;
    }
    memcpy(RC32_H(a[1]), &v, n);
    return D3D_OK;
}

static const d3d9_slot query_slots[] = {
    {"IDirect3DQuery9::QueryInterface", 3, 0, r_qi},
    {"IDirect3DQuery9::AddRef", 1, 0, r_addref},
    {"IDirect3DQuery9::Release", 1, 0, r_release},
    {"IDirect3DQuery9::GetDevice", 2, 0, obj_get_device},
    {"IDirect3DQuery9::GetType", 1, 0, q_type},
    {"IDirect3DQuery9::GetDataSize", 1, 0, q_size},
    {"IDirect3DQuery9::Issue", 2, 0, q_issue},
    {"IDirect3DQuery9::GetData", 4, 0, q_get_data},
};

static void query_destroy(d3d9_obj *o) {
#ifdef __linux__
    d3d9_query *q = (d3d9_query *)o;
    if (q->fence) sync_gl.del(q->fence);  // (under the device lock: r_release)
#endif
    free(o);
}

uint32_t d3d9_create_query(d3d9_device *d, uint32_t type, uint32_t *out) {
    if (!query_size(type)) {
        d3d9_log_once("d3d9: query type %u not supported\n", type);
        return D3DERR_NOTAVAILABLE;
    }
    if (!out) return D3D_OK;  // a support check
    *out = 0;
    d3d9_query *q = calloc(1, sizeof *q);
    q->o.kind = D3D9K_QUERY;
    q->o.destroy = query_destroy;
    q->dev = d;
    q->type = type;
    if (!d3d9_obj_publish(&q->o, d3d9_vtable(query_slots, 8))) {
        free(q);
        return E_OUTOFMEMORY_;
    }
    *out = q->o.guest;
    return D3D_OK;
}

// --- state blocks ----------------------------------------------------------------------------
static d3d9_stateblock *sb_of(uint32_t g) { return (d3d9_stateblock *)d3d9_obj_get(g, D3D9K_STATEBLOCK); }

static uint64_t sb_capture(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_stateblock *sb = sb_of(a[0]);
    if (!sb) return D3DERR_INVALIDCALL;
    d3d9_dev_lock(sb->dev);
    d3d9_state_copy(&sb->s, &sb->dev->st, &sb->m);
    d3d9_dev_unlock(sb->dev);
    return D3D_OK;
}
static uint64_t sb_apply(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_stateblock *sb = sb_of(a[0]);
    if (!sb) return D3DERR_INVALIDCALL;
    d3d9_device *d = sb->dev;
    d3d9_dev_lock(d);
    d3d9_state_copy(&d->st, &sb->s, &sb->m);
    d3d9_dev_state_changed(d);
    d3d9_dev_unlock(d);
    return D3D_OK;
}

static const d3d9_slot sb_slots[] = {
    {"IDirect3DStateBlock9::QueryInterface", 3, 0, r_qi},
    {"IDirect3DStateBlock9::AddRef", 1, 0, r_addref},
    {"IDirect3DStateBlock9::Release", 1, 0, r_release},
    {"IDirect3DStateBlock9::GetDevice", 2, 0, obj_get_device},
    {"IDirect3DStateBlock9::Capture", 1, 0, sb_capture},
    {"IDirect3DStateBlock9::Apply", 1, 0, sb_apply},
};

static void sb_destroy(d3d9_obj *o) {
    d3d9_stateblock *sb = (d3d9_stateblock *)o;
    d3d9_state_release(&sb->s);
    free(sb);
}

d3d9_stateblock *d3d9_stateblock_new(d3d9_device *d) {
    d3d9_stateblock *sb = calloc(1, sizeof *sb);
    sb->o.kind = D3D9K_STATEBLOCK;
    sb->o.destroy = sb_destroy;
    sb->dev = d;
    for (int k = 0; k < D3D9_MAX_STREAMS; k++) sb->s.vb_freq[k] = 1;
    if (!d3d9_obj_publish(&sb->o, d3d9_vtable(sb_slots, 6))) {
        free(sb);
        return 0;
    }
    return sb;
}

uint32_t d3d9_create_stateblock(d3d9_device *d, uint32_t type, uint32_t *out) {
    *out = 0;
    if (type < SBT_ALL || type > SBT_VERTEXSTATE) return D3DERR_INVALIDCALL;
    d3d9_stateblock *sb = d3d9_stateblock_new(d);
    if (!sb) return E_OUTOFMEMORY_;
    d3d9_state_mask *m = &sb->m;
    // ALL: everything; PIXELSTATE / VERTEXSTATE: render and sampler states plus that stage's
    // shader and constants (D3D's lists are finer; this is a superset of each)
    memset(m->rs, 1, sizeof m->rs);
    memset(m->ss, 1, sizeof m->ss);
    if (type != SBT_VERTEXSTATE) {
        m->ps = 1;
        memset(m->psc, 1, sizeof m->psc);
        memset(m->psi, 1, sizeof m->psi);
        memset(m->psb, 1, sizeof m->psb);
    }
    if (type != SBT_PIXELSTATE) {
        m->vs = m->decl = m->fvf = 1;
        memset(m->vsc, 1, sizeof m->vsc);
        memset(m->vsi, 1, sizeof m->vsi);
        memset(m->vsb, 1, sizeof m->vsb);
    }
    // fixed function: texture stages, transforms, material, lights and clip planes in every type
    memset(m->tss, 1, sizeof m->tss);
    memset(m->xf, 1, sizeof m->xf);
    m->mat = 1;
    memset(m->light, 1, sizeof m->light);
    memset(m->clip, 1, sizeof m->clip);
    if (type == SBT_ALL) {
        memset(m->tex, 1, sizeof m->tex);
        memset(m->vb, 1, sizeof m->vb);
        m->ib = m->viewport = m->scissor = 1;
    }
    d3d9_state_copy(&sb->s, &d->st, m);
    *out = sb->o.guest;
    return D3D_OK;
}

// --- the swap chain --------------------------------------------------------------------------
typedef struct {
    d3d9_obj o;
    d3d9_device *dev;
} d3d9_swapchain;

static d3d9_swapchain *sc_of(uint32_t g) { return (d3d9_swapchain *)d3d9_obj_get(g, D3D9K_SWAPCHAIN); }

static uint64_t sc_present(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_swapchain *s = sc_of(a[0]);
    return s ? d3d9_dev_present(s->dev) : D3DERR_INVALIDCALL;
}
static uint64_t sc_get_backbuffer(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    // iBackBuffer, Type, ppBackBuffer
    d3d9_swapchain *s = sc_of(a[0]);
    if (!s || !a[3] || a[1] != 0 || !s->dev->backbuffer) return D3DERR_INVALIDCALL;
    d3d9_obj_addref(&s->dev->backbuffer->o);
    d3d9_wr32(a[3], s->dev->backbuffer->o.guest);
    return D3D_OK;
}
static uint64_t sc_raster_status(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    if (!a[1]) return D3DERR_INVALIDCALL;
    memset(RC32_H(a[1]), 0, 8);
    return D3D_OK;
}
static uint64_t sc_display_mode(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_swapchain *s = sc_of(a[0]);
    if (!s || !a[1]) return D3DERR_INVALIDCALL;
    uint32_t m[4] = {(uint32_t)s->dev->width, (uint32_t)s->dev->height, 60, FMT_X8R8G8B8};
    memcpy(RC32_H(a[1]), m, 16);
    return D3D_OK;
}
static uint64_t sc_pp(rc_ctx *c, uint32_t self, const uint32_t *a) {
    (void)c;
    d3d9_swapchain *s = sc_of(a[0]);
    if (!s || !a[1]) return D3DERR_INVALIDCALL;
    memcpy(RC32_H(a[1]), s->dev->pp, sizeof s->dev->pp);
    return D3D_OK;
}

static const d3d9_slot sc_slots[] = {
    {"IDirect3DSwapChain9::QueryInterface", 3, 0, r_qi},
    {"IDirect3DSwapChain9::AddRef", 1, 0, r_addref},
    {"IDirect3DSwapChain9::Release", 1, 0, r_release},
    {"IDirect3DSwapChain9::Present", 6, 0, sc_present},
    {"IDirect3DSwapChain9::GetFrontBufferData", 2, 0},
    {"IDirect3DSwapChain9::GetBackBuffer", 4, 0, sc_get_backbuffer},
    {"IDirect3DSwapChain9::GetRasterStatus", 2, 0, sc_raster_status},
    {"IDirect3DSwapChain9::GetDisplayMode", 2, 0, sc_display_mode},
    {"IDirect3DSwapChain9::GetDevice", 2, 0, obj_get_device},
    {"IDirect3DSwapChain9::GetPresentParameters", 2, 0, sc_pp},
};

uint32_t d3d9_swapchain_get(d3d9_device *d) {
    if (!d->swapchain) {
        d3d9_swapchain *s = calloc(1, sizeof *s);
        s->o.kind = D3D9K_SWAPCHAIN;
        s->o.destroy = (void (*)(d3d9_obj *))free;
        s->dev = d;
        if (!d3d9_obj_publish(&s->o, d3d9_vtable(sc_slots, 10))) {
            free(s);
            return 0;
        }
        s->o.ref = 0;
        s->o.fwd = &d->o;  // the implicit swap chain lives as long as the device
        d->swapchain = &s->o;
    }
    d3d9_obj_addref(d->swapchain);
    return d->swapchain->guest;
}
