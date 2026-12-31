// The Vulkan renderer's window (Linux; rs_gfx_create_window, src/vk/vk_present.c), on an SDL window of the test's own:
// with SDL_VIDEODRIVER=offscreen on a surface with no display, else on whatever desktop there is. Each step draws
// framebuffer 0 with OpenGL's calls, presents it, and reads the frame back as shown (rs_gfx_read_shown):
//
//   vk_window_test [STEP...]   "N passed, 0 failed"; without a step all of them but those that need a display to see
//
//   picture  four colours upright, at the size of the window and fitted into another, with black bars; and the same
//            picture presented from a texture (rs_gfx_present_texture), its rows either way round
//   scene    the render scale up and down, with something drawn over it at the window's size; sharpening; a grade
//   resize   the window's size changed as it draws; hidden, shown; vertical sync off and on; a second context
//   seen     what the X server has in the window, against the pictures read back (X11 alone; the other steps look at pictures
//            that are drawn again for that)
//   trouble  the errors a window's calls come back with (vk_poor.c makes them): frames go on after each
//   covered  a window no one sees, which the program isn't told: no frame comes on the screen for some seconds
//            (vk_poor.c has such a screen, RS_POOR_SCREEN). The program's frames go on meanwhile, and are shown again
//            after, though each waits for the graphics card, as a game's do. BEHIND=0: with low-latency presentation.
//            HOLDS=1: the desktop's presents hold the program, as rs_gfx_window::holds says
//   pace     200 frames with the wait for the screen, and what the driver says of them (needs a display)
//   full     into full screen and back, minimised and back (needs a desktop)
//   follow   FOLLOW seconds (20) of frames, for someone or a script to move the window, cover it, minimise it, or give it
//            another screen or scale meanwhile: every tenth frame has to be right at the size it has then
#include "gl_api.h"
#include "rs_gfx.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<X11/Xutil.h>)
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#define HAVE_X11 1
#endif

static int passed, failed;
static void check(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void check(int ok, const char *fmt, ...) {
    char what[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    ok ? passed++ : failed++;
    if (!ok || getenv("SAY"))
        printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

// --- the window, as a program hands it to the renderer ---
static SDL_Window *win;
static int shown;
static const char *const *extensions(void *user, unsigned *n) {
    (void)user;
    Uint32 k = 0;
    const char *const *e = SDL_Vulkan_GetInstanceExtensions(&k);
    *n = k;
    return e;
}
static int surface(void *user, void *instance, uint64_t *s) {
    VkSurfaceKHR k = 0;
    if (!SDL_Vulkan_CreateSurface(user, (VkInstance)instance, NULL, &k)) {
        printf("no surface: %s\n", SDL_GetError());
        return 0;
    }
    memcpy(s, &k, sizeof k);
    return 1;
}
static void size(void *user, int *w, int *h) { SDL_GetWindowSizeInPixels(user, w, h); }
static void presented(void *user) { (void)user, shown++; }

static void events(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
    }
}

static rs_gfx_context *context(int w, int h) {
    rs_gfx_window g = {win, extensions, surface, size, presented};
    g.holds = getenv("HOLDS") != NULL;
    return rs_gfx_create_window(&g, w, h);
}

// --- frames ---
static void rect(int x, int y, int w, int h, float r, float g, float b) {
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, w, h);
    glClearColor(r, g, b, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}

// Framebuffer 0's quadrants: bottom left red, bottom right green, top left blue, top right white
static void quarters(int w, int h) {
    static const float c[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    for (int q = 0; q < 4; q++)
        rect(q & 1 ? w / 2 : 0, q & 2 ? h / 2 : 0, w - w / 2, h - h / 2, c[q][0], c[q][1], c[q][2]);
}

static unsigned char *px;
static int pw, ph;
static int is(int x, int y, int r, int g, int b) {  // the picture's pixel, from the top left
    const unsigned char *p = px + ((size_t)y * (size_t)pw + (size_t)x) * 3;
    return px && x >= 0 && y >= 0 && x < pw && y < ph && abs(p[0] - r) <= 2 && abs(p[1] - g) <= 2 && abs(p[2] - b) <= 2;
}
static void show(rs_gfx_context *c) {
    rs_gfx_present(c);
    free(px);
    px = rs_gfx_read_shown(c, &pw, &ph);
    const char *dir = getenv("PICTURES");
    if (dir && px) {
        static int n;
        char path[1024];
        snprintf(path, sizeof path, "%s/%03d.ppm", dir, n++);
        FILE *f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", pw, ph);
            fwrite(px, 3, (size_t)pw * (size_t)ph, f);
            fclose(f);
        }
    }
    rs_gfx_wait(c, 1, 100000000, NULL);
    events();
}

// The four colours in the rectangle X, Y, W, H (from the top left) of the picture
static int four(int x, int y, int w, int h) {
    return is(x + w / 4, y + h * 3 / 4, 255, 0, 0) && is(x + w * 3 / 4, y + h * 3 / 4, 0, 255, 0) &&
           is(x + w / 4, y + h / 4, 0, 0, 255) && is(x + w * 3 / 4, y + h / 4, 255, 255, 255);
}

// Some blocks of colour, from the top row down (TOP) or, as OpenGL has them, from the bottom
static void blocks(int w, int h, int top) {
    rect(0, 0, w, h, 0.5f, 0.5f, 0.5f);
    for (int i = 0; i < 40; i++) {
        int bw = w / (3 + i % 7), bh = h / (4 + i % 5), x = (i * 97) % (w - bw), y = (i * 61) % (h - bh);
        rect(x, top ? h - y - bh : y, bw, bh, (float)(i % 4) / 3, (float)(i % 5) / 4, (float)(i % 6) / 5);
    }
}

// A picture of W x H presented from a texture is the one framebuffer 0 gives
static void textures(rs_gfx_context *c, int w, int h, const char *sharpen) {
    GLuint tex = 0, fbo = 0;
    rs_gfx_set_switch("RS_METAL_SHARPEN", sharpen);
    rs_gfx_resize(c, w, h);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    blocks(w, h, 0);
    show(c);
    unsigned char *want = px;
    int ww = pw, wh = ph;
    px = NULL;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    for (int top = 0; top < 2; top++) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        blocks(w, h, top);
        int took = rs_gfx_present_texture(c, tex, top), most = 255;
        px = rs_gfx_read_shown(c, &pw, &ph);
        if (took && px && want && pw == ww && ph == wh) {
            most = 0;
            for (size_t i = 0; i < (size_t)pw * (size_t)ph * 3; i++)
                most = abs(px[i] - want[i]) > most ? abs(px[i] - want[i]) : most;
        }
        check(most <= 1, "%dx%d from a texture, sharpened %s, %s: at most %d apart", w, h, sharpen,
              top ? "from the top" : "from the bottom", most);
        rs_gfx_wait(c, 1, 100000000, NULL);
        free(px);
        px = NULL;
    }
    free(want);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    px = rs_gfx_read_shown(c, &pw, &ph);  // (one that was fitted first, to be sharpened, is a picture of its own)
    check(!px == (!atoi(sharpen) || (w == ww && h == wh)), "and no picture of it once the texture is gone");
    check(!rs_gfx_present_texture(c, tex, 1), "nor a frame");
    rs_gfx_set_switch("RS_METAL_SHARPEN", "0");
}

static void picture(rs_gfx_context *c) {
    int w, h;
    size(win, &w, &h);
    rs_gfx_resize(c, w, h);
    int before = shown;
    quarters(w, h);
    show(c);
    check(pw == w && ph == h, "the picture is the window's %dx%d (%dx%d)", w, h, pw, ph);
    check(four(0, 0, w, h), "four colours, upright");
    check(is(0, h - 1, 255, 0, 0) && is(w - 1, 0, 255, 255, 255), "to the corners");
    check(shown == before + 1, "the program is told of the frame");
    // fitted: up, in another shape
    rs_gfx_resize(c, h / 2, h / 2);
    quarters(h / 2, h / 2);
    show(c);
    check(four((w - h) / 2, 0, h, h), "a square picture, %d, in the middle of the window", h / 2);
    check(is(2, h / 2, 0, 0, 0) && is(w - 3, h / 2, 0, 0, 0), "black bars beside it");
    rs_gfx_resize(c, w * 2, h);
    quarters(w * 2, h);
    show(c);
    check(four(0, h / 4, w, h / 2) && is(w / 2, 2, 0, 0, 0) && is(w / 2, h - 3, 0, 0, 0),
          "a wide one, scaled down, with bars above and below");
    rs_gfx_resize(c, w, h);
    textures(c, w, h, "0");
    textures(c, w, h, "60");
    textures(c, w * 3 / 4, h, "0");
    textures(c, w, h / 2 + 1, "60");
    textures(c, w * 3 / 2, h * 3 / 2, "30");
    rs_gfx_resize(c, w, h);
}

static void scene(rs_gfx_context *c) {
    int w, h;
    size(win, &w, &h);
    static const struct {
        double scale;
        const char *what;
    } s[] = {{0.5, "half"}, {0.75, "three quarters"}, {1, "the whole"}, {1.5, "half as much again"}, {2, "twice"}};
    for (size_t i = 0; i < sizeof s / sizeof *s; i++) {
        int ew = (int)lround(w * s[i].scale), eh = (int)lround(h * s[i].scale);
        rs_gfx_resize(c, ew, eh);
        quarters(ew, eh);
        rs_gfx_scene_end(c, w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        rect(w - 40, h - 30, 40, 30, 1, 0, 1);  // (over it, at the window's own size: top right)
        unsigned char over[4] = {0};
        glReadPixels(w - 20, h - 15, 1, 1, 0x1908, 0x1401, over);
        check(over[0] == 255 && !over[1] && over[2] == 255, "%s: what was drawn over the picture reads back",
              s[i].what);
        glReadPixels(w / 4, h / 4, 1, 1, 0x1908, 0x1401, over);
        check(over[0] >= 253 && over[1] <= 2 && over[2] <= 2, "%s: and so does the scaled picture", s[i].what);
        show(c);
        check(pw == w && ph == h && four(0, 0, w, h), "%s: scaled to the window", s[i].what);
        check(is(w - 20, 15, 255, 0, 255) && is(w - 60, 15, 255, 255, 255), "%s: the overlay on it", s[i].what);
        // the game's own framebuffer 0 is back for the next frame, at its own size
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        rect(0, 0, ew, eh, 0, 1, 0);
        glReadPixels(ew - 1, eh - 1, 1, 1, 0x1908, 0x1401, over);
        check(!over[0] && over[1] == 255, "%s: the next frame draws at the game's size", s[i].what);
        rs_gfx_present(c);
    }
    rs_gfx_resize(c, w, h);
    // sharpening: at an edge between greys the pixels beside it move apart, and none leaves its neighbours' range
    for (int on = 0; on < 2; on++) {
        check(rs_gfx_set_switch("RS_METAL_SHARPEN", on ? "100" : ""), "RS_METAL_SHARPEN is taken as the frames go on");
        for (int scaled = 0; scaled < 2; scaled++) {
            int ew = scaled ? w / 2 : w, eh = scaled ? h / 2 : h;
            rs_gfx_resize(c, ew, eh);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            rect(0, 0, ew, eh, 0.4f, 0.4f, 0.4f);
            rect(ew / 2, 0, ew - ew / 2, eh, 0.6f, 0.6f, 0.6f);
            rect(ew / 4, 0, 1, eh, 0.5f, 0.5f, 0.5f);
            show(c);
            int lo = 255, hi = 0;
            for (int x = w / 8; px && x < w * 7 / 8; x++) {
                int v = px[((size_t)(h / 2) * (size_t)pw + (size_t)x) * 3];
                lo = v < lo ? v : lo;
                hi = v > hi ? v : hi;
            }
            check(lo >= 95 && hi <= 160, "sharpening %d, %s: %d to %d", on * 100, scaled ? "scaled" : "as it is", lo,
                  hi);
        }
    }
    rs_gfx_set_switch("RS_METAL_SHARPEN", "");
    rs_gfx_resize(c, w, h);
    // a grade that turns the colours over, in the picture and in the bars
    enum { N = 16 };
    float *cube = malloc(sizeof(float) * N * N * N * 4), *q = cube;
    for (int b = 0; b < N; b++)
        for (int g = 0; g < N; g++)
            for (int r = 0; r < N; r++, q += 4)
                q[0] = 1 - (float)r / (N - 1), q[1] = 1 - (float)g / (N - 1), q[2] = 1 - (float)b / (N - 1), q[3] = 1;
    check(!rs_gfx_grade(c, cube, N), "a colour grade");
    check(rs_gfx_grade(c, cube, 65) == -1, "none of 65 a side");
    free(cube);
    rs_gfx_resize(c, h, h);
    quarters(h, h);
    show(c);
    int x = (w - h) / 2;
    check(is(x + h / 4, h * 3 / 4, 0, 255, 255) && is(x + h * 3 / 4, h * 3 / 4, 255, 0, 255) &&
              is(x + h / 4, h / 4, 255, 255, 0) && is(x + h * 3 / 4, h / 4, 0, 0, 0) && is(2, h / 2, 255, 255, 255),
          "each colour through the cube");
    check(!rs_gfx_grade(c, NULL, 0), "and none again");
    quarters(h, h);
    show(c);
    check(four(x, 0, h, h), "as it was before");
    rs_gfx_resize(c, w, h);
}

static void resize(rs_gfx_context *c) {
    static const int sizes[][2] = {{800, 600}, {640, 360}, {1000, 400}, {322, 511}, {1280, 720}, {640, 360}};
    int w, h;
    for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        SDL_SetWindowSize(win, sizes[i][0], sizes[i][1]);
        SDL_SyncWindow(win);
        events();
        for (int k = 0; k < 3; k++) {  // (first at the size before, as a game is told of the new one a frame later)
            if (k == 1) {
                size(win, &w, &h);
                rs_gfx_resize(c, w, h);
            }
            int fw = k ? w : 640, fh = k ? h : 360;
            if (!k)
                rs_gfx_resize(c, 640, 360);
            quarters(fw, fh);
            show(c);
        }
        size(win, &w, &h);
        check(pw == w && ph == h && four(0, 0, w, h), "%dx%d asked for: %dx%d drawn", sizes[i][0], sizes[i][1], pw, ph);
    }
    size(win, &w, &h);
    // hidden: frames are drawn and shown to no one, and pictures of them can still be had
    rs_gfx_window_state(c, 1, 1);
    rs_gfx_screen was = {0}, now = {0};
    rs_gfx_wait(c, 0, 0, &was);
    for (int i = 0; i < 5; i++) {
        quarters(w, h);
        show(c);
    }
    rs_gfx_wait(c, 0, 0, &now);
    check(now.sent == was.sent && four(0, 0, w, h), "hidden: five frames drawn, none handed to the desktop");
    rs_gfx_window_state(c, 1, 0);
    quarters(w, h);
    show(c);
    rs_gfx_wait(c, 0, 100000000, &now);
    check(now.sent == was.sent + 1, "seen again: the next one is");
    for (int v = 0; v < 2; v++) {
        rs_gfx_window_state(c, v, 0);
        for (int i = 0; i < 5; i++) {
            quarters(w, h);
            show(c);
        }
        check(four(0, 0, w, h), "vertical sync %s", v ? "on again" : "off");
    }
    // a second context with the same window, as a game that makes its device again has it
    rs_gfx_context *d = context(w, h);
    check(d != NULL && d != c, "a second context with the same window");
    if (d) {
        quarters(w, h);
        show(d);
        check(four(0, 0, w, h), "it shows in it");
        rs_gfx_destroy(d);
        rs_gfx_make_current(c);
        quarters(w, h);
        show(c);
        check(four(0, 0, w, h), "and the first one still does");
    }
}

// --- What is really in the window. The last pass draws there, and show()'s picture is another drawing of the same
#ifdef HAVE_X11
// How far the window's pixels are from PX at most, 255 when they can't be had
static int window_apart(Display *d, Window x, __typeof__(XGetImage) *get) {
    XImage *im = get(d, x, 0, 0, (unsigned)pw, (unsigned)ph, AllPlanes, ZPixmap);
    int most = im && im->bits_per_pixel == 32 && px ? 0 : 255;
    for (int y = 0; most < 255 && y < ph; y++)
        for (int k = 0; k < pw; k++) {
            uint32_t v = ((const uint32_t *)(const void *)(im->data + (size_t)y * (size_t)im->bytes_per_line))[k];
            for (int i = 0; i < 3; i++) {
                int a = abs((int)(v >> (16 - 8 * i) & 255) - px[((size_t)y * (size_t)pw + (size_t)k) * 3 + (size_t)i]);
                most = a > most ? a : most;
            }
        }
    if (im)
        XDestroyImage(im);
    return most;
}
#endif

static void seen(rs_gfx_context *c) {
#ifdef HAVE_X11
    SDL_PropertiesID props = SDL_GetWindowProperties(win);
    Display *d = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
    Window x = (Window)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    void *lib = dlopen("libX11.so.6", RTLD_NOW);
    __typeof__(XGetImage) *get = lib ? (__typeof__(XGetImage) *)dlsym(lib, "XGetImage") : NULL;
    check(d && x && get, "a window of the X server's");
    if (!d || !x || !get)
        return;
    static const struct {
        const char *what, *sharpen;
        int w, h;  // of 12
        int grade, texture;
    } s[] = {{"as it is", "0", 12, 12, 0, 0},
             {"smaller, with bars", "0", 6, 9, 0, 0},
             {"larger", "0", 18, 18, 0, 0},
             {"sharpened", "60", 12, 12, 0, 0},
             {"smaller and sharpened", "60", 9, 9, 0, 0},
             {"graded", "0", 12, 12, 1, 0},
             {"all of it", "60", 9, 6, 1, 0},
             {"from a texture, from the top", "0", 12, 12, 0, 1},
             {"from a texture, with bars", "60", 8, 12, 1, 1}};
    enum { N = 8 };
    float *cube = malloc(sizeof(float) * N * N * N * 4), *q = cube;
    for (int b = 0; b < N; b++)
        for (int g = 0; g < N; g++)
            for (int r = 0; r < N; r++, q += 4)
                q[0] = (float)g / (N - 1), q[1] = (float)b / (N - 1) * 0.8f, q[2] = (float)r / (N - 1), q[3] = 1;
    int w, h;
    size(win, &w, &h);
    for (size_t i = 0; i < sizeof s / sizeof *s; i++) {
        const int gw = w * s[i].w / 12, gh = h * s[i].h / 12;
        GLuint tex = 0, fbo = 0;
        rs_gfx_set_switch("RS_METAL_SHARPEN", s[i].sharpen);
        rs_gfx_grade(c, s[i].grade ? cube : NULL, s[i].grade ? N : 0);
        rs_gfx_resize(c, gw, gh);
        glGenFramebuffers(1, &fbo);
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, gw, gh, 0, GL_BGRA, GL_UNSIGNED_BYTE, NULL);
        glBindFramebuffer(GL_FRAMEBUFFER, s[i].texture ? fbo : 0);
        if (s[i].texture)
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        blocks(gw, gh, s[i].texture);
        if (!s[i].texture)
            rs_gfx_present(c);
        else
            check(rs_gfx_present_texture(c, tex, 1), "%s: presented", s[i].what);
        free(px);
        px = rs_gfx_read_shown(c, &pw, &ph);
        rs_gfx_wait(c, 0, 100000000, NULL);
        // (the frame is with the X server a moment after the renderer is done with it)
        int apart = 255;
        for (int k = 0; k < 100 && (apart = window_apart(d, x, get)) > 1; k++) {
            SDL_Delay(20);
            events();
        }
        check(apart <= 1, "%s: the window's own pixels are at most %d from the picture read back", s[i].what, apart);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
    }
    free(cube);
    rs_gfx_set_switch("RS_METAL_SHARPEN", "");
    rs_gfx_grade(c, NULL, 0);
    rs_gfx_resize(c, w, h);
#else
    (void)c;
    printf("     built without X11's headers: the window's own pixels aren't looked at\n");
#endif
}

static void trouble(rs_gfx_context *c) {
    int w, h;
    size(win, &w, &h);
    rs_gfx_resize(c, w, h);
    rs_gfx_screen s = {0};
    for (int i = 0; i < 400; i++) {
        quarters(w, h);
        rs_gfx_present(c);
        rs_gfx_wait(c, 1, 100000000, &s);
        events();
        SDL_Delay(5);
    }
    free(px);
    px = rs_gfx_read_shown(c, &pw, &ph);
    check(four(0, 0, w, h), "400 frames");
    check(s.sent > 100 && !s.stalled, "%llu of them handed to the desktop, and it takes them again",
          (unsigned long long)s.sent);
}

static void covered(rs_gfx_context *c) {
    const char *e = getenv("BEHIND");
    int w, h, behind = e ? atoi(e) : 1, frames = 0, stalled = 0;
    size(win, &w, &h);
    rs_gfx_resize(c, w, h);
    rs_gfx_screen s = {0};
    uint64_t t0 = SDL_GetTicksNS(), last = t0, now, most = 0, sent = 0;
    // (5.5 s, and until frames are shown again: a busy PC begins late. The first has the shaders to make)
    for (; last - t0 < 5500000000ull || (s.sent < sent + 20 && last - t0 < 15000000000ull); last = now, frames++) {
        quarters(w, h);
        unsigned char one[4];
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, one);
        rs_gfx_present(c);
        rs_gfx_wait(c, behind, 100000000, &s);
        events();
        if (s.stalled)
            stalled++, sent = s.sent, SDL_Delay(16);
        now = SDL_GetTicksNS();
        most = frames && now - last > most ? now - last : most;
    }
    check(stalled > 10, "%d of %d frames while the desktop took none", stalled, frames);
    check(most < 2500000000ull, "the longest frame %.0f ms", (double)most / 1e6);
    check(!s.stalled && s.sent >= sent + 20, "seen again: %llu more handed to the desktop",
          (unsigned long long)(s.sent - sent));
}

static void pace(rs_gfx_context *c) {
    int w, h;
    size(win, &w, &h);
    rs_gfx_resize(c, w, h);
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
    double hz = m && m->refresh_rate > 0 ? (double)m->refresh_rate : 60;
    for (int behind = 1; behind >= 0; behind--) {
        rs_gfx_screen s = {0};
        double begun[8] = {0}, sum = 0, most = 0;
        int known = 0;
        uint64_t t0 = 0;
        for (int i = 0; i < 220; i++) {
            if (i == 20)
                t0 = SDL_GetTicksNS();
            quarters(w, h);
            rs_gfx_present(c);
            uint64_t seen = s.seen;
            double t = 0;
            rs_gfx_wait(c, behind, 100000000, &s);
            struct timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            t = (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
            if (s.seen > seen && s.seen_at && begun[s.seen % 8] > 0 && i >= 20) {
                double d = (double)s.seen_at / 1e6 - begun[s.seen % 8];
                sum += d;
                most = d > most ? d : most;
                known++;
            }
            begun[(s.sent + 1) % 8] = t;
            events();
        }
        double fps = 200 / ((double)(SDL_GetTicksNS() - t0) / 1e9);
        printf("behind %d: %.1f frames a second on a screen of %.1f Hz; the driver %s; %d of 200 frames seen come, "
               "%.1f ms after they were begun, %.1f at most\n",
               behind, fps, hz, s.told ? "tells" : "can't tell", known, known ? sum / known : 0, most);
        check(!s.stalled && s.sent >= 220, "the desktop takes every frame");
        if (s.told)
            check(fabs(fps - hz) < hz * 0.05, "a frame a refresh: %.1f of %.1f", fps, hz);
    }
}

static void full(rs_gfx_context *c) {
    int w, h, sw = 0, sh = 0;
    size(win, &sw, &sh);
    for (int i = 0; i < 4; i++) {
        SDL_SetWindowFullscreen(win, !(i & 1));
        SDL_SyncWindow(win);
        for (int k = 0; k < 30; k++) {
            events();
            size(win, &w, &h);
            rs_gfx_resize(c, w, h);
            quarters(w, h);
            show(c);
        }
        check(pw == w && ph == h && four(0, 0, w, h) && ((i & 1) || w > sw), "%s: %dx%d",
              i & 1 ? "a window" : "full screen", w, h);
    }
    SDL_MinimizeWindow(win);
    SDL_SyncWindow(win);
    rs_gfx_screen a = {0}, b = {0};
    rs_gfx_wait(c, 1, 0, &a);
    uint64_t t = SDL_GetTicksNS();
    for (int k = 0; k < 60; k++) {
        quarters(w, h);
        show(c);
        SDL_Delay(16);
    }
    double s = (double)(SDL_GetTicksNS() - t) / 1e9;
    rs_gfx_wait(c, 1, 0, &b);
    // (a wait has a limit of 100 ms, where a desktop takes the frames of such a window slowly or not at all)
    check(s < 9, "minimised, and the renderer not told so: 60 frames in %.1f s, %llu of them handed to the desktop", s,
          (unsigned long long)(b.sent - a.sent));
    SDL_RestoreWindow(win);
    SDL_RaiseWindow(win);
    SDL_SyncWindow(win);
    rs_gfx_wait(c, 1, 0, &a);
    for (int k = 0; k < 120; k++) {
        quarters(w, h);
        show(c);
        SDL_Delay(5);
    }
    rs_gfx_wait(c, 1, 100000000, &b);
    check(b.sent > a.sent + 60, "back again: %llu more frames shown", (unsigned long long)(b.sent - a.sent));
}

static void follow(rs_gfx_context *c) {
    const char *e = getenv("FOLLOW");
    uint64_t t0 = SDL_GetTicksNS(), end = t0 + (uint64_t)(e ? atoi(e) : 20) * 1000000000ull;
    int w = 0, h = 0, frames = 0, looked = 0, wrong = 0, stalled = 0;
    float density = 0, hz = 0;
    rs_gfx_screen s = {0};
    for (uint64_t t; (t = SDL_GetTicksNS()) < end;) {
        events();
        int nw = 0, nh = 0;
        size(win, &nw, &nh);
        const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
        float nd = SDL_GetWindowPixelDensity(win), nhz = m ? m->refresh_rate : 0;
        if (nw != w || nh != h || nd != density || nhz != hz || s.stalled != stalled) {
            printf("%5.1f s: %dx%d, %.2f pixels a point, a screen of %.0f Hz%s; %d frames, %llu of them shown\n",
                   (double)(t - t0) / 1e9, nw, nh, nd, nhz, s.stalled ? ", which takes no frames" : "", frames,
                   (unsigned long long)s.seen);
            w = nw, h = nh, density = nd, hz = nhz, stalled = s.stalled;
        }
        if (w <= 0 || h <= 0 || s.stalled)
            SDL_Delay(16);
        if (w <= 0 || h <= 0)
            continue;
        rs_gfx_resize(c, w, h);
        quarters(w, h);
        rs_gfx_present(c);
        if (!(frames++ % 10)) {
            free(px);
            px = rs_gfx_read_shown(c, &pw, &ph);
            looked++;
            wrong += !(pw == w && ph == h && four(0, 0, w, h));
        }
        rs_gfx_wait(c, 1, 100000000, &s);
    }
    check(looked && !wrong, "%d frames, %llu of them handed to the desktop; %d looked at, %d wrong", frames,
          (unsigned long long)s.sent, looked, wrong);
}

int main(int argc, char **argv) {
    static const struct {
        const char *name;
        void (*run)(rs_gfx_context *);
        int alone;  // only when it is named
    } steps[] = {{"picture", picture, 0}, {"scene", scene, 0}, {"resize", resize, 0}, {"seen", seen, 1},
                 {"trouble", trouble, 1}, {"covered", covered, 1}, {"pace", pace, 1}, {"full", full, 1},
                 {"follow", follow, 1}};
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("FAIL no video: %s\n", SDL_GetError());
        return 1;
    }
    win = SDL_CreateWindow("vk_window_test", 640, 360,
                           SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!win) {
        printf("FAIL no window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_ShowWindow(win);
    events();
    rs_gfx_context *c = context(640, 360);
    if (!c) {
        printf("no window: the backend is %s\n", rs_gfx_backend() == RS_GFX_GL ? "gl" : "not gl");
        return argc > 1 && !strcmp(argv[1], "none") && rs_gfx_backend() == RS_GFX_GL ? 0 : 1;
    }
    printf("the window through %s\n", SDL_GetCurrentVideoDriver());
    check(rs_gfx_current() == c, "current when it is made");
    for (size_t i = 0; i < sizeof steps / sizeof *steps; i++) {
        int want = argc < 2 && !steps[i].alone;
        for (int k = 1; k < argc; k++)
            want |= !strcmp(argv[k], steps[i].name);
        if (want)
            steps[i].run(c);
    }
    check(!glGetError(), "no OpenGL error");
    rs_gfx_destroy(c);
    free(px);
    SDL_DestroyWindow(win);
    SDL_Quit();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
