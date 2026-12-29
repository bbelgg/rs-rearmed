// rs_gfx_create_current (Linux): a context over the window's own, as Learn & Play's window makes it
// (linux/lp/lp_window.c). On an SDL window's OpenGL context (SDL_VIDEODRIVER=offscreen in the check: no display):
// framebuffer 0 of the game's OpenGL is the context's FBO and not the window's, present hands its texture to the
// caller with the context current, a resize makes it again at the new size, and destroying it leaves the window's
// context current and usable. RS_GL_BACKEND is not set: OpenGL is libRSOpenGL's default on Linux.
//
//   gfx_current_test        prints "N passed, 0 failed"
#include "gl_api.h"
#include "rs_gfx.h"

#include <EGL/egl.h>
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FRAMEBUFFER 0x8D40
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_TEXTURE_2D 0x0DE1
#define GL_PACK_ALIGNMENT 0x0D05

enum { W = 64, H = 48 };

static int passed, failed;
static void check(int ok, const char *what) {
    if (ok)
        passed++;
    else {
        failed++;
        printf("FAIL %s\n", what);
    }
}

// The driver's own calls, past libRSOpenGL's mapping of framebuffer 0
static struct {
    void (*BindFramebuffer)(GLenum, GLuint);
    void (*ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
    void (*Clear)(GLbitfield);
    void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
    void (*GenFramebuffers)(GLsizei, GLuint *);
    void (*DeleteFramebuffers)(GLsizei, const GLuint *);
    void (*FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
    void (*PixelStorei)(GLenum, GLint);
    GLenum (*GetError)(void);
} drv;

static int is(const unsigned char *p, int r, int g, int b) {
    return abs(p[0] - r) <= 2 && abs(p[1] - g) <= 2 && abs(p[2] - b) <= 2;
}

static SDL_GLContext g_window_ctx;
static struct {
    int calls, w, h, current, green;
    unsigned tex;
} shown;

static void show(void *user, unsigned tex, int w, int h) {
    (void)user;
    shown.calls++;
    shown.tex = tex;
    shown.w = w;
    shown.h = h;
    shown.current = SDL_GL_GetCurrentContext() == g_window_ctx;
    static unsigned char px[W * H * 4];
    memset(px, 0, sizeof px);
    drv.PixelStorei(GL_PACK_ALIGNMENT, 1);
    GLuint fb = 0;  // (not glGetTexImage, which OpenGL ES has not)
    drv.GenFramebuffers(1, &fb);
    drv.BindFramebuffer(GL_FRAMEBUFFER, fb);
    drv.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    drv.ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    drv.BindFramebuffer(GL_FRAMEBUFFER, 0);
    drv.DeleteFramebuffers(1, &fb);
    shown.green = is(px, 0, 255, 0) && is(px + ((size_t)w * h - 1) * 4, 0, 255, 0);
}

int main(void) {
    setenv("SDL_VIDEODRIVER", "offscreen", 0);
    SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("FAIL no video: %s\n", SDL_GetError());
        return 1;
    }
    const char *es = getenv("RS_GL_ES");  // (Linux's OpenGL ES layer: a context it can be on)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                        es && *es == '1' ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    if (es && *es == '1') SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_Window *win = SDL_CreateWindow("gfx_current_test", W, H, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    g_window_ctx = win ? SDL_GL_CreateContext(win) : NULL;
    if (!g_window_ctx || !SDL_GL_MakeCurrent(win, g_window_ctx)) {
        printf("FAIL no OpenGL context: %s\n", SDL_GetError());
        return 1;
    }
#define D(field, name) *(void **)&drv.field = SDL_GL_GetProcAddress(name)
    D(BindFramebuffer, "glBindFramebuffer");
    D(ClearColor, "glClearColor");
    D(Clear, "glClear");
    D(ReadPixels, "glReadPixels");
    D(GenFramebuffers, "glGenFramebuffers");
    D(DeleteFramebuffers, "glDeleteFramebuffers");
    D(FramebufferTexture2D, "glFramebufferTexture2D");
    D(PixelStorei, "glPixelStorei");
    D(GetError, "glGetError");
#undef D
    // (with RS_GL_BACKEND=vulkan the window's context makes it OpenGL after all: rs_gfx_create_current)
    check(getenv("RS_GL_BACKEND") || rs_gfx_backend() == RS_GFX_GL, "OpenGL is the default backend");

    // the window's own framebuffer 0, red, before the context is wrapped
    drv.BindFramebuffer(GL_FRAMEBUFFER, 0);
    drv.ClearColor(1, 0, 0, 1);
    drv.Clear(GL_COLOR_BUFFER_BIT);

    check(rs_gfx_create_current(W, H, NULL, NULL) == NULL, "no context without a show function");
    rs_gfx_context *ctx = rs_gfx_create_current(W, H, show, NULL);
    check(ctx != NULL, "a context over the current one");
    if (!ctx) {
        printf("%d passed, %d failed\n", passed, failed);
        return 1;
    }
    check(rs_gfx_current() == ctx, "current on return");

    // the game's framebuffer 0: the context's FBO, green; the window's stays red
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    GLint bound = -1;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
    check(bound == 0, "framebuffer 0 reads back as 0");
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    unsigned char px[4] = {0};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    check(is(px, 0, 255, 0), "a draw to framebuffer 0 lands in the context's FBO");
    drv.BindFramebuffer(GL_FRAMEBUFFER, 0);
    drv.ReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    check(is(px, 255, 0, 0), "the window's framebuffer 0 is not drawn into");

    // present: the texture to the caller, with the context current
    rs_gfx_present(ctx);
    check(shown.calls == 1 && shown.tex && shown.w == W && shown.h == H, "present calls show with the texture and its size");
    check(shown.current, "show runs with the window's context current");
    check(shown.green, "the texture holds the frame");

    // a resize makes the storage again at the new size
    rs_gfx_resize(ctx, W / 2, H / 2);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    rs_gfx_present(ctx);
    check(shown.calls == 2 && shown.w == W / 2 && shown.h == H / 2 && shown.green, "a resize reallocates it");

    // destroyed: the window's context stays current and draws
    rs_gfx_destroy(ctx);
    check(rs_gfx_current() == NULL, "nothing of libRSOpenGL's current after destroy");
    check(SDL_GL_GetCurrentContext() == g_window_ctx, "the window's context is still current");
    drv.GetError();
    drv.BindFramebuffer(GL_FRAMEBUFFER, 0);
    drv.ClearColor(0, 0, 1, 1);
    drv.Clear(GL_COLOR_BUFFER_BIT);
    drv.ReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    check(is(px, 0, 0, 255) && drv.GetError() == 0, "the window's context is usable after destroy");

    // The window gets another surface with its context current (a change to full screen, straight on the screen), and then
    // a thread lets the context go: it is taken up again with the surface it had last, not with the first, which is gone.
    void *gl = dlopen("libRSSystemGL.so", RTLD_NOW | RTLD_NOLOAD);
    void *(*get)(void) = gl ? (void *(*)(void))dlsym(gl, "CGLGetCurrentContext") : NULL;
    int (*set)(void *) = gl ? (int (*)(void *))dlsym(gl, "CGLSetCurrentContext") : NULL;
    check(get && set, "libRSSystemGL's calls");
    if (get && set) {
        void *cgl = get();
        EGLDisplay display = eglGetCurrentDisplay();
        EGLint id = 0, n = 0;
        eglQueryContext(display, eglGetCurrentContext(), EGL_CONFIG_ID, &id);
        const EGLint pick[] = {EGL_CONFIG_ID, id, EGL_NONE}, size[] = {EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
        EGLConfig config;
        eglChooseConfig(display, pick, &config, 1, &n);
        EGLSurface second = n ? eglCreatePbufferSurface(display, config, size) : EGL_NO_SURFACE;
        check(second != EGL_NO_SURFACE && eglMakeCurrent(display, second, second, eglGetCurrentContext()), "a second surface");
        set(NULL);
        check(eglGetCurrentContext() == EGL_NO_CONTEXT, "the context is let go");
        check(set(cgl) == 0 && eglGetCurrentSurface(EGL_DRAW) == second, "taken up with the surface it had last");
        SDL_GL_MakeCurrent(win, NULL);
        eglDestroySurface(display, second);
    }

    SDL_GL_DestroyContext(g_window_ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
