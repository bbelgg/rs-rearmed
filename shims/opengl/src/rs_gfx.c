// rs_gfx.h for every backend. Metal: every call goes to the Metal core's
// rsmtl_gfx_* (src/metal/; weak no-op defaults below). Vulkan (Linux): to the
// functions libRSVulkan.so handed over (src/vk/). GL: CGL contexts.
//
// A GL offscreen context is a CGL context with a legacy (2.1) pixel format and
// no drawable. Without a drawable it has no usable default framebuffer, so it
// owns an FBO (RGBA8 colour + depth 24 / stencil 8 renderbuffers, w x h) that
// stands in for framebuffer 0: rs_gfx_make_current binds it, and the wrappers
// for glBindFramebuffer(*, 0) and the framebuffer binding queries (rsgl.c) map
// 0 to it while the context is current, so glReadPixels after binding 0 reads
// it. Everything here calls the system framework directly (not the wrappers).
#include "rs_gfx.h"
#include "rs_hash.h"
#include "rs_tex_who.h"
#include "rsmtl_gfx.h"

#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#define RS_EXPORT __attribute__((visibility("default")))
#define RSMTL_WEAK __attribute__((weak, visibility("hidden")))

// --- Metal core hooks (strong definitions in src/metal/) -------------------------
RSMTL_WEAK rs_gfx_context *rsmtl_gfx_create_offscreen(int w, int h) {
    (void)w, (void)h;
    fprintf(stderr, "[rs-gl] metal: unimplemented rs_gfx_create_offscreen\n");
    return NULL;
}
RSMTL_WEAK rs_gfx_context *rsmtl_gfx_create_layer(void *layer, int w, int h) {
    (void)layer, (void)w, (void)h;
    fprintf(stderr, "[rs-gl] metal: unimplemented rs_gfx_create_layer\n");
    return NULL;
}
RSMTL_WEAK void rsmtl_gfx_destroy(rs_gfx_context *ctx) { (void)ctx; }
RSMTL_WEAK void rsmtl_gfx_make_current(rs_gfx_context *ctx) { (void)ctx; }
RSMTL_WEAK rs_gfx_context *rsmtl_gfx_current(void) { return NULL; }
RSMTL_WEAK void rsmtl_gfx_resize(rs_gfx_context *ctx, int w, int h) { (void)ctx, (void)w, (void)h; }
RSMTL_WEAK void rsmtl_gfx_present(rs_gfx_context *ctx) { (void)ctx; }
RSMTL_WEAK void rsmtl_gfx_set_output_size(rs_gfx_context *ctx, int w, int h) { (void)ctx, (void)w, (void)h; }
RSMTL_WEAK int rsmtl_gfx_set_switch(const char *name, const char *value) { return (void)name, (void)value, 0; }
RSMTL_WEAK void rsmtl_gfx_lock(rs_gfx_context *ctx) { (void)ctx; }
RSMTL_WEAK void rsmtl_gfx_unlock(rs_gfx_context *ctx) { (void)ctx; }
RSMTL_WEAK CGLContextObj rsmtl_gfx_cgl(rs_gfx_context *ctx) { (void)ctx; return NULL; }
RSMTL_WEAK int rsmtl_gfx_prepare(rs_gfx_context *ctx, double max_seconds) { (void)ctx, (void)max_seconds; return 0; }
RSMTL_WEAK int rsmtl_gfx_flush_cache(double max_seconds) { (void)max_seconds; return 0; }
RSMTL_WEAK rs_tex_rule *rsmtl_render_match(int w, int h, uint64_t hash) { (void)w, (void)h, (void)hash; return NULL; }
RSMTL_WEAK int rsmtl_render_replace(rs_tex_rule *rule, int w, int h, const void *rgba) {
    (void)rule, (void)w, (void)h, (void)rgba;
    return -1;
}
RSMTL_WEAK int rsmtl_render_hide(rs_tex_rule *rule, int on) { (void)rule, (void)on; return -1; }
RSMTL_WEAK int rsmtl_gfx_prepare_progress(rs_gfx_context *ctx, int *done, int *total) {
    (void)ctx;
    if (done) *done = 0;
    if (total) *total = 0;
    return 0;
}

static const rs_core_gfx metal_core = {
    rsmtl_gfx_create_offscreen, rsmtl_gfx_create_layer, rsmtl_gfx_destroy, rsmtl_gfx_make_current, rsmtl_gfx_current,
    rsmtl_gfx_resize, rsmtl_gfx_set_output_size, rsmtl_gfx_set_switch, rsmtl_gfx_present, rsmtl_gfx_lock,
    rsmtl_gfx_unlock, rsmtl_gfx_cgl, rsmtl_gfx_prepare, rsmtl_gfx_prepare_progress, rsmtl_gfx_flush_cache,
    rsmtl_render_match, rsmtl_render_replace, rsmtl_render_hide, NULL,
#ifdef __linux__
    NULL, NULL, NULL, NULL, NULL, NULL, NULL,  // (the window calls are the Vulkan core's: a layer is Metal's window)
    NULL,
#endif
};

// The renderer in use when it isn't OpenGL; NULL on OpenGL.
static const rs_core_gfx *core(void) {
    rs_gfx_backend_t b = rs_gfx_backend();
#ifdef __linux__
    if (b == RS_GFX_VULKAN)
        return rs_vk_gfx();
#endif
    return b == RS_GFX_METAL ? &metal_core : NULL;
}

#ifdef __linux__
int rs_gl_ctx_any(void);  // rsgl.c: a context has been made, so the backend stays
#endif

static const char kSystemGL[] = "/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL";

// --- The render API for mods (rs_render.h) ---------------------------------------------
// The Metal core's; on GL the system library's own where it has one: Linux's libRSSystemGL does
// (linux/gl/render_gl.c, rs_system_gl_render_*), Apple's OpenGL has none, so a Mac's GL has no API.
typedef struct {
    rs_tex_rule *(*match)(int, int, uint64_t);
    int (*replace)(rs_tex_rule *, int, int, const void *);
    int (*hide)(rs_tex_rule *, int);
} gl_render_api;
static gl_render_api gl_render;

static void gl_render_load(void) {
    void *h = dlopen(kSystemGL, RTLD_NOW | RTLD_LOCAL);
    if (!h)
        return;
    gl_render_api a;
    *(void **)&a.match = dlsym(h, "rs_system_gl_render_match");
    *(void **)&a.replace = dlsym(h, "rs_system_gl_render_replace");
    *(void **)&a.hide = dlsym(h, "rs_system_gl_render_hide");
    if (a.match && a.replace && a.hide)
        gl_render = a;
}

// The system library's, on GL; NULL on another renderer or without one.
static const gl_render_api *gl_render_get(void) {
    if (core())
        return NULL;
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, gl_render_load);
    return gl_render.match ? &gl_render : NULL;
}

RS_EXPORT int rs_render_api_version(void) {
    const rs_core_gfx *m = core();
    return (m ? m->render_match != NULL : gl_render_get() != NULL) ? RS_RENDER_API_VERSION : 0;
}
#ifndef __linux__
RS_EXPORT rs_tex_rule *rs_render_match(int w, int h, uint64_t hash) {
    const rs_core_gfx *m = core();
    const gl_render_api *gl = gl_render_get();
    rs_tex_who(w, h, hash, __builtin_return_address(0));
    return m ? (m->render_match ? m->render_match(w, h, hash) : NULL) : gl ? gl->match(w, h, hash) : NULL;
}
RS_EXPORT int rs_render_replace(rs_tex_rule *rule, int w, int h, const void *rgba) {
    const rs_core_gfx *m = core();
    const gl_render_api *gl = gl_render_get();
    return m && m->render_replace ? m->render_replace(rule, w, h, rgba) : gl ? gl->replace(rule, w, h, rgba) : -1;
}
RS_EXPORT int rs_render_hide(rs_tex_rule *rule, int on) {
    const rs_core_gfx *m = core();
    const gl_render_api *gl = gl_render_get();
    return m && m->render_hide ? m->render_hide(rule, on) : gl ? gl->hide(rule, on) : -1;
}
#else
// A mod takes its rules in its constructor, and the renderer can still change after that (rs_gfx_select: Learn & Play's
// setting, read later; a window Vulkan can't have). So the handle a mod has is ours. It knows the rule in the renderer
// that draws, and what the mod gave it last, which goes along to another renderer. Once a context of rs_gfx.h's is made
// the renderer stays, and no copy of the pixels is kept (the Mac game's OpenGL window is SDL's: there the last one is).
enum { MAX_RULES = 64 };  // as each renderer has
struct rs_tex_rule {
    int w, h;
    uint64_t hash;
    gl_render_api api;  // the renderer the rule is in,
    rs_tex_rule *in;    // and its own there
    int given, new_w, new_h, hide;
    void *rgba;
};
static rs_tex_rule g_rules[MAX_RULES];
static int g_nrules;
static pthread_mutex_t g_rules_mu = PTHREAD_MUTEX_INITIALIZER;

static gl_render_api render_api(void) {
    const rs_core_gfx *m = core();
    const gl_render_api *gl = gl_render_get();
    return m ? (gl_render_api){m->render_match, m->render_replace, m->render_hide} : gl ? *gl : (gl_render_api){0};
}

RS_EXPORT rs_tex_rule *rs_render_match(int w, int h, uint64_t hash) {
    rs_tex_rule *r = NULL;
    pthread_mutex_lock(&g_rules_mu);
    for (int i = 0; i < g_nrules && !r; i++)
        if (g_rules[i].w == w && g_rules[i].h == h && g_rules[i].hash == hash)
            r = &g_rules[i];
    if (!r && g_nrules < MAX_RULES) {
        gl_render_api api = render_api();
        rs_tex_rule *in = api.match ? api.match(w, h, hash) : NULL;
        if (in) {
            r = &g_rules[g_nrules++];
            *r = (rs_tex_rule){.w = w, .h = h, .hash = hash, .api = api, .in = in};
        }
    }
    pthread_mutex_unlock(&g_rules_mu);
    return r;
}

RS_EXPORT int rs_render_replace(rs_tex_rule *r, int w, int h, const void *rgba) {
    if (!r)
        return -1;
    pthread_mutex_lock(&g_rules_mu);
    int bad = r->in ? r->api.replace(r->in, w, h, rgba) : -1;
    if (!bad) {
        free(r->rgba);
        r->rgba = NULL;
        r->given = 0;
        size_t n = (size_t)w * (size_t)h * 4;
        if (rgba && !rs_gl_ctx_any() && (r->rgba = malloc(n))) {
            memcpy(r->rgba, rgba, n);
            r->given = 1, r->new_w = w, r->new_h = h;
        }
    }
    pthread_mutex_unlock(&g_rules_mu);
    return bad;
}

RS_EXPORT int rs_render_hide(rs_tex_rule *r, int on) {
    if (!r)
        return -1;
    pthread_mutex_lock(&g_rules_mu);
    int bad = r->in ? r->api.hide(r->in, on) : -1;
    if (!bad)
        r->hide = on != 0;
    pthread_mutex_unlock(&g_rules_mu);
    return bad;
}

// The backend has changed (rs_gfx_select): the mods' rules go to the one that draws now.
void rs_render_moved(void) {
    pthread_mutex_lock(&g_rules_mu);
    gl_render_api api = render_api();
    for (int i = 0; i < g_nrules; i++) {
        rs_tex_rule *r = &g_rules[i];
        r->api = api;
        r->in = api.match ? api.match(r->w, r->h, r->hash) : NULL;
        if (!r->in)
            continue;
        api.replace(r->in, r->new_w, r->new_h, r->given ? r->rgba : NULL);
        api.hide(r->in, r->hide);
    }
    pthread_mutex_unlock(&g_rules_mu);
}
#endif
RS_EXPORT uint64_t rs_render_hash(const void *data, size_t bytes) { return rs_hash(data, bytes); }

// --- GL ----------------------------------------------------------------------------
struct rs_gfx_context {
    CGLContextObj cgl;
    int w, h;
    GLuint fbo, color, depth_stencil;
    int viewport_set;
#ifdef __linux__
    // rs_gfx_create_current's: the caller's context (not ours to destroy), its colour the texture `color`, shown by
    // the caller at present
    void (*show)(void *user, unsigned tex, int w, int h);
    void *user;
#endif
};

static __thread rs_gfx_context *rs_gfx_cur;

static struct {
    CGLError (*ChoosePixelFormat)(const CGLPixelFormatAttribute *, CGLPixelFormatObj *, GLint *);
    CGLError (*DestroyPixelFormat)(CGLPixelFormatObj);
    CGLError (*CreateContext)(CGLPixelFormatObj, CGLContextObj, CGLContextObj *);
    CGLError (*DestroyContext)(CGLContextObj);
    CGLError (*SetCurrentContext)(CGLContextObj);
    CGLContextObj (*GetCurrentContext)(void);
    CGLError (*LockContext)(CGLContextObj);
    CGLError (*UnlockContext)(CGLContextObj);
    void (*GenFramebuffers)(GLsizei, GLuint *);
    void (*DeleteFramebuffers)(GLsizei, const GLuint *);
    void (*BindFramebuffer)(GLenum, GLuint);
    void (*GenRenderbuffers)(GLsizei, GLuint *);
    void (*DeleteRenderbuffers)(GLsizei, const GLuint *);
    void (*BindRenderbuffer)(GLenum, GLuint);
    void (*RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
    void (*FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
    GLenum (*CheckFramebufferStatus)(GLenum);
    void (*GetIntegerv)(GLenum, GLint *);
    void (*Viewport)(GLint, GLint, GLsizei, GLsizei);
    void (*Flush)(void);
#ifdef __linux__
    void (*GenTextures)(GLsizei, GLuint *);
    void (*DeleteTextures)(GLsizei, const GLuint *);
    void (*BindTexture)(GLenum, GLuint);
    void (*TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
    void (*TexParameteri)(GLenum, GLenum, GLint);
    void (*FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
    void (*ActiveTexture)(GLenum);
    void (*back_buffer)(unsigned fbo, int w, int h);  // libRSSystemGL's own (NULL without it)
    int (*switch_default)(const char *name);           // the same
    int (*back_format)(void);                           // and its two for HDR: what the default framebuffer holds
    void (*back_texture)(unsigned tex, int w, int h);
#endif
} sys;
static int sys_ok;

static void sys_load(void) {
    void *h = dlopen(kSystemGL, RTLD_NOW | RTLD_LOCAL);
    if (!h)
        return;
    int ok = 1;
#define S(field, name) ok &= (*(void **)&sys.field = dlsym(h, name)) != NULL
    S(ChoosePixelFormat, "CGLChoosePixelFormat");
    S(DestroyPixelFormat, "CGLDestroyPixelFormat");
    S(CreateContext, "CGLCreateContext");
    S(DestroyContext, "CGLDestroyContext");
    S(SetCurrentContext, "CGLSetCurrentContext");
    S(GetCurrentContext, "CGLGetCurrentContext");
    S(LockContext, "CGLLockContext");
    S(UnlockContext, "CGLUnlockContext");
    S(GenFramebuffers, "glGenFramebuffers");
    S(DeleteFramebuffers, "glDeleteFramebuffers");
    S(BindFramebuffer, "glBindFramebuffer");
    S(GenRenderbuffers, "glGenRenderbuffers");
    S(DeleteRenderbuffers, "glDeleteRenderbuffers");
    S(BindRenderbuffer, "glBindRenderbuffer");
    S(RenderbufferStorage, "glRenderbufferStorage");
    S(FramebufferRenderbuffer, "glFramebufferRenderbuffer");
    S(CheckFramebufferStatus, "glCheckFramebufferStatus");
    S(GetIntegerv, "glGetIntegerv");
    S(Viewport, "glViewport");
    S(Flush, "glFlush");
#ifdef __linux__
    S(GenTextures, "glGenTextures");
    S(DeleteTextures, "glDeleteTextures");
    S(BindTexture, "glBindTexture");
    S(TexImage2D, "glTexImage2D");
    S(TexParameteri, "glTexParameteri");
    S(FramebufferTexture2D, "glFramebufferTexture2D");
    S(ActiveTexture, "glActiveTexture");
    *(void **)&sys.back_buffer = dlsym(h, "rs_system_gl_back_buffer");
    *(void **)&sys.switch_default = dlsym(h, "rs_system_gl_default");
    *(void **)&sys.back_format = dlsym(h, "rs_system_gl_back_format");
    *(void **)&sys.back_texture = dlsym(h, "rs_system_gl_back_texture");
#endif
#undef S
    sys_ok = ok;
}

static int sys_get(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, sys_load);
    if (!sys_ok)
        fprintf(stderr, "[rs-gl] rs_gfx: system OpenGL not available\n");
    return sys_ok;
}

// Used by the rsgl.c wrappers: the FBO standing in for framebuffer 0, or 0.
GLuint rs_gfx_gl_fbo(void) {
    rs_gfx_context *c = rs_gfx_cur;
    return c && c->fbo && sys.GetCurrentContext() == c->cgl ? c->fbo : 0;
}

#ifdef __linux__
// rs_gfx_create_current's storage: the colour a texture the caller can draw from (the unit it is bound on is put
// back as it was), the depth and stencil a renderbuffer.
static int gl_storage_tex(rs_gfx_context *c) {
    GLint fb = 0, rb = 0, unit = 0, tex = 0;
    sys.GetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    sys.GetIntegerv(GL_RENDERBUFFER_BINDING, &rb);
    sys.GetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    sys.GetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    if (!c->fbo) {
        sys.GenFramebuffers(1, &c->fbo);
        sys.GenTextures(1, &c->color);
        sys.GenRenderbuffers(1, &c->depth_stencil);
    }
    sys.BindTexture(GL_TEXTURE_2D, c->color);
    sys.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    sys.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    sys.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    sys.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    sys.TexImage2D(GL_TEXTURE_2D, 0, sys.back_format ? sys.back_format() : GL_RGBA8, c->w, c->h, 0, GL_RGBA,
                   GL_UNSIGNED_BYTE, NULL);
    sys.BindTexture(GL_TEXTURE_2D, (GLuint)tex);
    sys.ActiveTexture((GLenum)unit);
    sys.BindRenderbuffer(GL_RENDERBUFFER, c->depth_stencil);
    sys.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, c->w, c->h);
    // (the size the caller renders at: libRSSystemGL's multisampling, linux/gl/picture_gl.c, goes by it)
    if (sys.back_buffer) sys.back_buffer(c->fbo, c->w, c->h);
    sys.BindFramebuffer(GL_FRAMEBUFFER, c->fbo);
    sys.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->color, 0);
    sys.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, c->depth_stencil);
    sys.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, c->depth_stencil);
    GLenum st = sys.CheckFramebufferStatus(GL_FRAMEBUFFER);
    sys.BindRenderbuffer(GL_RENDERBUFFER, (GLuint)rb);
    sys.BindFramebuffer(GL_FRAMEBUFFER, fb ? (GLuint)fb : c->fbo);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "[rs-gl] rs_gfx: default framebuffer %dx%d incomplete (0x%04x)\n", c->w, c->h, st);
        return 0;
    }
    return 1;
}
#endif

// (Re)allocate the default framebuffer's storage. ctx must be current.
static int gl_storage(rs_gfx_context *c) {
#ifdef __linux__
    if (c->show)
        return gl_storage_tex(c);
#endif
    GLint fb = 0, rb = 0;
    sys.GetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    sys.GetIntegerv(GL_RENDERBUFFER_BINDING, &rb);
    if (!c->fbo) {
        sys.GenFramebuffers(1, &c->fbo);
        sys.GenRenderbuffers(1, &c->color);
        sys.GenRenderbuffers(1, &c->depth_stencil);
    }
    sys.BindRenderbuffer(GL_RENDERBUFFER, c->color);
    sys.RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, c->w, c->h);
    sys.BindRenderbuffer(GL_RENDERBUFFER, c->depth_stencil);
    sys.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, c->w, c->h);
#ifdef __linux__
    if (sys.back_buffer) sys.back_buffer(c->fbo, c->w, c->h);  // (as gl_storage_tex)
#endif
    sys.BindFramebuffer(GL_FRAMEBUFFER, c->fbo);
    sys.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, c->color);
    sys.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, c->depth_stencil);
    sys.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, c->depth_stencil);
    GLenum st = sys.CheckFramebufferStatus(GL_FRAMEBUFFER);
    sys.BindRenderbuffer(GL_RENDERBUFFER, (GLuint)rb);
    // Framebuffer 0 stays "0" (our FBO) when it was bound before.
    sys.BindFramebuffer(GL_FRAMEBUFFER, fb ? (GLuint)fb : c->fbo);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "[rs-gl] rs_gfx: default framebuffer %dx%d incomplete (0x%04x)\n", c->w, c->h, st);
        return 0;
    }
    return 1;
}

// Run f with ctx current on this thread, then restore what was current.
static int with_current(rs_gfx_context *c, int (*f)(rs_gfx_context *)) {
    CGLContextObj prev = sys.GetCurrentContext();
    if (prev != c->cgl)
        sys.SetCurrentContext(c->cgl);
    int r = f(c);
    if (prev != c->cgl)
        sys.SetCurrentContext(prev);
    return r;
}

static int gl_flush(rs_gfx_context *c) {
    (void)c;
    sys.Flush();
    return 1;
}

static int gl_delete(rs_gfx_context *c) {
#ifdef __linux__
    if (c->show) {
        sys.DeleteFramebuffers(1, &c->fbo);
        sys.DeleteTextures(1, &c->color);
        sys.DeleteRenderbuffers(1, &c->depth_stencil);
        return 1;
    }
#endif
    sys.DeleteFramebuffers(1, &c->fbo);
    GLuint rbs[2] = {c->color, c->depth_stencil};
    sys.DeleteRenderbuffers(2, rbs);
    return 1;
}

static rs_gfx_context *gl_create_offscreen(int w, int h) {
    if (!sys_get() || w <= 0 || h <= 0)
        return NULL;
    // Legacy profile (no kCGLPFAOpenGLProfile), like the game's context.
    CGLPixelFormatAttribute attrs[] = {
        kCGLPFAAccelerated, kCGLPFAColorSize, 24, kCGLPFAAlphaSize, 8,
        kCGLPFADepthSize, 24, kCGLPFAStencilSize, 8, 0};
    CGLPixelFormatObj pf = NULL;
    GLint npf = 0;
    if (sys.ChoosePixelFormat(attrs, &pf, &npf) || !pf) {
        fprintf(stderr, "[rs-gl] rs_gfx: no pixel format\n");
        return NULL;
    }
    rs_gfx_context *c = calloc(1, sizeof *c);
    CGLError e = sys.CreateContext(pf, NULL, &c->cgl);
    sys.DestroyPixelFormat(pf);
    if (e || !c->cgl) {
        fprintf(stderr, "[rs-gl] rs_gfx: CGLCreateContext failed (%d)\n", e);
        free(c);
        return NULL;
    }
    c->w = w;
    c->h = h;
    if (!with_current(c, gl_storage)) {
        with_current(c, gl_delete);
        sys.DestroyContext(c->cgl);
        free(c);
        return NULL;
    }
    return c;
}

// --- API ---------------------------------------------------------------------------
// rsgl.c: rs_gl_current_program's per-context state (a new context shares nothing).
void rs_gl_ctx_created(void *ctx, int new_group);
void rs_gl_ctx_destroyed(void *ctx);

static rs_gfx_context *created(rs_gfx_context *c) {
    if (c)
        rs_gl_ctx_created(rs_gfx_cgl(c), 1);
    return c;
}

RS_EXPORT rs_gfx_context *rs_gfx_create_offscreen(int w, int h) {
    const rs_core_gfx *m = core();
    return created(m ? m->create_offscreen(w, h) : gl_create_offscreen(w, h));
}

RS_EXPORT rs_gfx_context *rs_gfx_create_layer(void *layer, int w, int h) {
    const rs_core_gfx *m = core();
    return created(m ? m->create_layer(layer, w, h) : NULL);
}

RS_EXPORT void rs_gfx_destroy(rs_gfx_context *c) {
    const rs_core_gfx *m = core();
    if (c)
        rs_gl_ctx_destroyed(rs_gfx_cgl(c));
    if (m) {
        m->destroy(c);
        return;
    }
    if (!c)
        return;
#ifdef __linux__
    if (c->show) {  // the caller's context: its storage goes, the context stays as it is
        if (rs_gfx_cur == c)
            rs_gfx_cur = NULL;
        with_current(c, gl_delete);
        free(c);
        return;
    }
#endif
    if (rs_gfx_cur == c)
        rs_gfx_make_current(NULL);
    with_current(c, gl_delete);
    sys.DestroyContext(c->cgl);
    free(c);
}

RS_EXPORT void rs_gfx_make_current(rs_gfx_context *c) {
    const rs_core_gfx *m = core();
    if (m) {
        m->make_current(c);
        return;
    }
    if (!sys_get())
        return;
    rs_gfx_cur = c;
    sys.SetCurrentContext(c ? c->cgl : NULL);
    if (!c)
        return;
    if (!c->viewport_set) {  // what a first makeCurrent with a drawable does
        c->viewport_set = 1;
        sys.BindFramebuffer(GL_FRAMEBUFFER, c->fbo);
        sys.Viewport(0, 0, c->w, c->h);
    }
}

RS_EXPORT rs_gfx_context *rs_gfx_current(void) {
    const rs_core_gfx *m = core();
    return m ? m->current() : rs_gfx_cur;
}

RS_EXPORT void rs_gfx_resize(rs_gfx_context *c, int w, int h) {
    const rs_core_gfx *m = core();
    if (m) {
        m->resize(c, w, h);
        return;
    }
    if (!c || w <= 0 || h <= 0 || (w == c->w && h == c->h))
        return;
    c->w = w;
    c->h = h;
    with_current(c, gl_storage);
}

RS_EXPORT void rs_gfx_set_output_size(rs_gfx_context *c, int w, int h) {
    const rs_core_gfx *m = core();
    if (m)
        m->set_output_size(c, w, h);
}

RS_EXPORT int rs_gfx_set_switch(const char *name, const char *value) {
    const rs_core_gfx *m = core();
    return m && name ? m->set_switch(name, value ? value : "") : 0;
}

#ifdef __linux__
RS_EXPORT int rs_gfx_switch_default(const char *name) {
    return !core() && sys_get() && sys.switch_default ? sys.switch_default(name) : 0;
}

static int gl_show(rs_gfx_context *c) {
    c->show(c->user, c->color, c->w, c->h);
    return 1;
}

RS_EXPORT rs_gfx_context *rs_gfx_create_current(int w, int h, void (*show)(void *, unsigned, int, int), void *user) {
    if (rs_gfx_backend() == RS_GFX_VULKAN) {  // (a program that knows OpenGL's window alone)
        fprintf(stderr, "[rs-gl] renderer: OpenGL (Vulkan was chosen, but the window is OpenGL's)\n");
        rs_gfx_select(RS_GFX_GL);
    }
    if (core() || !show || w <= 0 || h <= 0 || !sys_get())
        return NULL;
    CGLContextObj cur = sys.GetCurrentContext();
    if (!cur)
        return NULL;
    rs_gfx_context *c = calloc(1, sizeof *c);
    if (!c)
        return NULL;
    c->cgl = cur;
    c->w = w;
    c->h = h;
    c->show = show;
    c->user = user;
    if (!gl_storage(c)) {
        gl_delete(c);
        free(c);
        return NULL;
    }
    rs_gfx_make_current(c);
    return created(c);
}

RS_EXPORT void rs_gfx_back_texture(rs_gfx_context *c, unsigned tex, int w, int h) {
    const rs_core_gfx *m = core();
    if (m && m->back_texture && c)
        m->back_texture(c, tex, w, h);
    else if (!m && c && sys.back_texture)
        sys.back_texture(tex, w, h);
}
#endif

#ifdef __linux__
RS_EXPORT int rs_gfx_buffer_memory(unsigned buffer, const void *mem, size_t size) {
    const rs_core_gfx *m = core();
    return m && m->buffer_memory ? m->buffer_memory(buffer, mem, size) : 0;
}

RS_EXPORT rs_gfx_context *rs_gfx_create_window(const rs_gfx_window *win, int w, int h) {
    const rs_core_gfx *m = core();
    if (!m || !m->create_window || !win || w <= 0 || h <= 0)
        return NULL;
    char why[512] = "";
    rs_gfx_context *c = m->create_window(win, w, h, why, sizeof why);
    if (!c) {
        fprintf(stderr, "[rs-gl] renderer: OpenGL (Vulkan was chosen, but %s)\n",
                *why ? why : "it can't draw into this window");
        rs_gfx_select(RS_GFX_GL);
        return NULL;
    }
    m->make_current(c);
    return created(c);
}

RS_EXPORT void rs_gfx_window_state(rs_gfx_context *c, int vsync, int hidden) {
    const rs_core_gfx *m = core();
    if (m && m->window_state && c)
        m->window_state(c, vsync, hidden);
}

RS_EXPORT void rs_gfx_scene_end(rs_gfx_context *c, int w, int h) {
    const rs_core_gfx *m = core();
    if (m && m->scene_end && c && w > 0 && h > 0)
        m->scene_end(c, w, h);
}

RS_EXPORT int rs_gfx_grade(rs_gfx_context *c, const float *cube, int size) {
    const rs_core_gfx *m = core();
    return m && m->grade && c ? m->grade(c, cube, size) : -1;
}

RS_EXPORT unsigned char *rs_gfx_read_shown(rs_gfx_context *c, int *w, int *h) {
    const rs_core_gfx *m = core();
    return m && m->read_shown && c ? m->read_shown(c, w, h) : NULL;
}

RS_EXPORT int rs_gfx_present_texture(rs_gfx_context *c, unsigned tex, int top_down) {
    const rs_core_gfx *m = core();
    return m && m->present_texture && c && m->present_texture(c, tex, top_down);
}

RS_EXPORT void rs_gfx_wait(rs_gfx_context *c, int behind, uint64_t limit_ns, rs_gfx_screen *out) {
    const rs_core_gfx *m = core();
    if (out)
        *out = (rs_gfx_screen){0};
    if (m && m->wait && c)
        m->wait(c, behind, limit_ns, out);
}
#endif

RS_EXPORT void rs_gfx_present(rs_gfx_context *c) {
    const rs_core_gfx *m = core();
    if (m) {
        m->present(c);
        return;
    }
#ifdef __linux__
    if (c && c->show) {
        with_current(c, gl_show);
        return;
    }
#endif
    if (c)
        with_current(c, gl_flush);
}

RS_EXPORT void rs_gfx_lock(rs_gfx_context *c) {
    const rs_core_gfx *m = core();
    if (m)
        m->lock(c);
    else if (c)
        sys.LockContext(c->cgl);
}

RS_EXPORT void rs_gfx_unlock(rs_gfx_context *c) {
    const rs_core_gfx *m = core();
    if (m)
        m->unlock(c);
    else if (c)
        sys.UnlockContext(c->cgl);
}

RS_EXPORT int rs_gfx_prepare(rs_gfx_context *c, double max_seconds) {
    const rs_core_gfx *m = core();
    return m ? m->prepare(c, max_seconds) : 0;
}

RS_EXPORT int rs_gfx_prepare_progress(rs_gfx_context *c, int *done, int *total) {
    const rs_core_gfx *m = core();
    if (m)
        return m->prepare_progress(c, done, total);
    if (done) *done = 0;
    if (total) *total = 0;
    return 0;
}

// --- Warm-only mode ------------------------------------------------------------------
static double warm_now(void) {
    static mach_timebase_info_data_t tb;
    if (!tb.denom)
        mach_timebase_info(&tb);
    return (double)mach_absolute_time() * tb.numer / tb.denom / 1e9;
}

RS_EXPORT double rs_gfx_warm_line(char *buf, size_t n, int done, int total, double prev) {
    double f = total > 0 ? (double)(done < total ? done : total) / total : 1.0;
    if (f < prev)
        f = prev;
    if (total > 0)
        snprintf(buf, n, "progress %.3f Preparing shaders… %d of %d", f, done < total ? done : total, total);
    else
        snprintf(buf, n, "progress %.3f Preparing shaders… nothing to compile", f);
    return f;
}

typedef struct {
    rs_gfx_context *ctx;
    double max_seconds;
    atomic_int done, rc;
} warm_job;

static void *warm_thread(void *arg) {
    warm_job *j = arg;
    atomic_store(&j->rc, rs_gfx_prepare(j->ctx, j->max_seconds));
    atomic_store(&j->done, 1);
    return NULL;
}

RS_EXPORT int rs_gfx_warm_only(double max_seconds, double interval, FILE *out) {
    if (rs_gfx_backend() != RS_GFX_METAL) {
        fprintf(stderr, "[rs-gl] warm-shaders: no Metal backend (RS_GL_BACKEND=metal is needed)\n");
        return 2;
    }
    double t0 = warm_now();
    rs_gfx_context *ctx = rs_gfx_create_offscreen(16, 16);
    if (!ctx) {
        fprintf(stderr, "[rs-gl] warm-shaders: no Metal context (no Metal device?)\n");
        return 2;
    }
    warm_job j = {ctx, max_seconds, 0, 0};
    pthread_t th;
    if (pthread_create(&th, NULL, warm_thread, &j)) {
        rs_gfx_destroy(ctx);
        return 2;
    }
    char line[160];
    double f = 0, last_print = -1;
    int last_done = -1, last_total = -1, done = 0, total = 0;
    useconds_t poll = interval > 0 && interval < 0.1 ? (useconds_t)(interval * 1e6) : 100 * 1000;
    while (!atomic_load(&j.done)) {
        usleep(poll);
        if (rs_gfx_prepare_progress(ctx, &done, &total) != 1)
            continue;  // not started yet, or just finished
        double t = warm_now();
        if ((done == last_done && total == last_total) || (last_print >= 0 && t - last_print < interval))
            continue;
        f = rs_gfx_warm_line(line, sizeof line, done, total, f);
        fprintf(out, "%s\n", line);
        fflush(out);
        last_done = done;
        last_total = total;
        last_print = t;
    }
    pthread_join(th, NULL);
    int rc = atomic_load(&j.rc);
    rs_gfx_prepare_progress(ctx, &done, &total);
    // The step is over either way: F = 1 (on a timeout with the counts reached).
    rs_gfx_warm_line(line, sizeof line, rc == 0 ? total : done, total, 1.0);
    fprintf(out, "%s\n", line);
    rs_gfx_destroy(ctx);  // the last context: the disk cache is written out
    double dt = warm_now() - t0;
    if (rc == 0)
        fprintf(out, "warm-shaders: %d shader libraries ready in %.1f s\n", total, dt);
    else if (rc == 1)
        fprintf(out, "warm-shaders: timed out after %.0f s with %d of %d libraries; the game compiles the rest\n", dt,
                done, total);
    else
        fprintf(out, "warm-shaders: rs_gfx_prepare failed (%d)\n", rc);
    fflush(out);
    return rc == 0 ? 0 : rc == 1 ? 1 : 2;
}

RS_EXPORT int rs_gfx_flush_cache(double max_seconds) {
    const rs_core_gfx *m = core();
    return m ? m->flush_cache(max_seconds) : 0;
}

RS_EXPORT CGLContextObj rs_gfx_cgl(rs_gfx_context *c) {
    const rs_core_gfx *m = core();
    if (m)
        return m->cgl(c);
    return c ? c->cgl : NULL;
}
