// The render API's drawing in the highways' scenes (rs_render.h, version 2; src/rs_scene.c), offscreen, on either
// backend: this test is the app and the game (rs_scene.h). It clears, has a highway begin, draws a "note" that leaves
// its depth and a "string" that doesn't, has the highway end, and reads the pixels back.
//
//   scene_test        prints "N passed, 0 failed"
#include "gl_api.h"
#include "rs_gfx.h"
#include "rs_scene.h"
#include "../../include/rs_render.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_TRIANGLES 0x0004
#define GL_FLOAT 0x1406
#define GL_ARRAY_BUFFER 0x8892
#define GL_ARRAY_BUFFER_BINDING 0x8894
#define GL_STATIC_DRAW 0x88E4
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_LINK_STATUS 0x8B82
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FRAMEBUFFER 0x8D40
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_ATTACHMENT 0x8D20
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_NEAREST 0x2600
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_ACTIVE_TEXTURE 0x84E0
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_VIEWPORT 0x0BA2
#define GL_SCISSOR_BOX 0x0C10
#define GL_SCISSOR_TEST 0x0C11
#define GL_DEPTH_TEST 0x0B71
#define GL_DEPTH_FUNC 0x0B74
#define GL_DEPTH_WRITEMASK 0x0B72
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_BLEND 0x0BE2
#define GL_BLEND_SRC_RGB 0x80C9
#define GL_BLEND_DST_RGB 0x80C8
#define GL_BLEND_SRC_ALPHA 0x80CB
#define GL_BLEND_DST_ALPHA 0x80CA
#define GL_BLEND_EQUATION_RGB 0x8009
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_CULL_FACE 0x0B44
#define GL_STENCIL_TEST 0x0B90
#define GL_ALPHA_TEST 0x0BC0
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_LESS 0x0201
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_ONE 1

enum { W = 96, H = 64 };
static int passed, failed;
static void check(int ok, const char *what) {
    if (ok) {
        passed++;
    } else {
        failed++;
        printf("FAIL %s\n", what);
    }
}

// --- the app: it only says that this game's highways are known ---
static rs_scene_run_fn g_run;
static int g_starts;
__attribute__((visibility("default"), used)) int rs_scene_start(rs_scene_run_fn run) {
    g_run = run;
    g_starts++;
    return 0;
}

// --- the camera: at (0, 0, 10), looking down z, 90 degrees high, near 1, far 100, with Direct3D's depth in the clip
// space, as the game's own is ---
static rs_scene_view camera(int player, float flip) {
    rs_scene_view v = {.player = player, .eye = {0, 0, 10}, .right = {1, 0, 0}, .up = {0, 1, 0}};
    const float n = 1, f = 100, k = f / (f - n);
    const float m[16] = {(float)H / W, 0, 0, 0, 0, flip, 0, 0, 0, 0, -k, -1, 0, 0, 10 * k - n * k, 10};
    memcpy(v.to_clip, m, sizeof m);
    return v;
}

// --- the game ---
static GLuint g_prog, g_vbo;
static GLint g_clip, g_color;
static void game_start(void) {
    static const char *vs = "#version 120\nattribute vec3 pos;\nuniform mat4 clip;\n"
                            "void main() { gl_Position = clip * vec4(pos, 1.0); }\n";
    static const char *fs = "#version 120\nuniform vec4 color;\nvoid main() { gl_FragColor = color; }\n";
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(v, 1, &vs, NULL), glCompileShader(v);
    glShaderSource(f, 1, &fs, NULL), glCompileShader(f);
    g_prog = glCreateProgram();
    glAttachShader(g_prog, v), glAttachShader(g_prog, f);
    glBindAttribLocation(g_prog, 0, "pos");
    glLinkProgram(g_prog);
    GLint ok = 0;
    glGetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    check(ok, "the game's program links");
    g_clip = glGetUniformLocation(g_prog, "clip"), g_color = glGetUniformLocation(g_prog, "color");
    glGenBuffers(1, &g_vbo);
}
static void game_quad(const rs_scene_view *v, float x0, float y0, float x1, float y1, float z, const float rgba[4], int depth) {
    const float p[18] = {x0, y0, z, x1, y0, z, x1, y1, z, x0, y0, z, x1, y1, z, x0, y1, z};
    glUseProgram(g_prog);
    glUniformMatrix4fv(g_clip, 1, 0, v->to_clip);
    glUniform4fv(g_color, 1, rgba);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof p, p, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, 0, 0, NULL);
    glEnableVertexAttribArray(0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask((GLboolean)depth);
    glDisable(GL_BLEND);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

static unsigned char g_px[W * H * 4];
static int g_flip = 1;
// The pixel at x, y of the camera's plane z = 0, which is 20 high
static const unsigned char *at(float x, float y) {
    int px = (int)((x / 10 * H / W + 1) / 2 * W), py = (int)((y / 10 * (float)g_flip + 1) / 2 * H);
    return g_px + (py * W + px) * 4;
}
static int is(float x, float y, int r, int g, int b) {
    const unsigned char *p = at(x, y);
    const int ok = abs(p[0] - r) <= 2 && abs(p[1] - g) <= 2 && abs(p[2] - b) <= 2;
    if (!ok)
        printf("  at %g, %g: %d %d %d, not %d %d %d\n", (double)x, (double)y, p[0], p[1], p[2], r, g, b);
    return ok;
}

// --- the mod ---
static void (*g_draw)(rs_scene_frame *f);
static int g_calls, g_second;
static rs_scene_frame g_last;
static void mod(rs_scene_frame *f, void *user) {
    check(user == &g_calls, "the mod's own pointer comes back");
    g_calls++, g_last = *f;
    if (g_draw)
        g_draw(f);
}
static void second(rs_scene_frame *f, void *user) { (void)f, (void)user, g_second = g_calls; }

static int face(rs_scene_frame *f, rs_scene_image *image, float x0, float y0, float x1, float y1, float z, uint32_t rgba, uint32_t flags) {
    const float c[4][3] = {{x0, y1, z}, {x1, y1, z}, {x1, y0, z}, {x0, y0, z}};
    return rs_scene_quad(f, image, (const float (*)[3])c, NULL, (const uint32_t[4]){rgba, rgba, rgba, rgba}, flags);
}

static const float RED[4] = {1, 0, 0, 1}, WHITE[4] = {1, 1, 1, 1};
// One frame of a highway: the note is x -4 to 4, y -4 to 4 at z 0; the string y 7 to 8 at z 0, all the way across
static void highway(const rs_scene_view *v) {
    glClearColor(0, 0, 0.2f, 1);
    glDepthMask(1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    g_run(v, 0);
    game_quad(v, -12, 7, 12, 8, 0, WHITE, 0);
    game_quad(v, -4, -4, 4, 4, 0, RED, 1);
    g_run(v, 1);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, g_px);
}

// (a quad at another z covers more or less of the picture than its numbers say: these are wide enough either way)
static void draw_behind(rs_scene_frame *f) { check(!face(f, NULL, -20, -20, 20, 20, -2, 0x00ff00ff, RS_SCENE_DEPTH), "a quad behind"); }
static void draw_front(rs_scene_frame *f) { check(!face(f, NULL, 0, -20, 20, 20, 2, 0x00ff00ff, RS_SCENE_DEPTH), "a quad in front"); }
static void draw_over(rs_scene_frame *f) { check(!face(f, NULL, 0, -20, 20, 20, -2, 0x00ff00ff, 0), "a quad over all"); }
static void draw_under(rs_scene_frame *f) { check(!face(f, NULL, 0, -20, 20, 20, 2, 0x00ff00ff, RS_SCENE_UNDER), "a quad under all"); }
static void draw_through(rs_scene_frame *f) {  // from behind the note at its left to in front of it at its right
    const float c[4][3] = {{-8, 2, -4}, {8, 2, 4}, {8, -2, 4}, {-8, -2, -4}};
    const uint32_t green[4] = {0x00ff00ff, 0x00ff00ff, 0x00ff00ff, 0x00ff00ff};
    check(!rs_scene_quad(f, NULL, (const float (*)[3])c, NULL, green, RS_SCENE_DEPTH), "a quad through the note");
}
static void draw_blends(rs_scene_frame *f) {
    face(f, NULL, -4, 0, 0, 4, 0, 0x00ff0080, 0);
    face(f, NULL, 0, 0, 4, 4, 0, 0x00ff0080, RS_SCENE_ADD);
    face(f, NULL, -4, -4, 4, 0, 0, 0x0000ffff, 0);
    face(f, NULL, -4, -4, 0, 0, 0, 0x00ff00ff, 0);  // the later of two is over the other
}
static void draw_two_deep(rs_scene_frame *f) {
    face(f, NULL, -20, -20, 20, 20, 2, 0x00ff00ff, RS_SCENE_DEPTH);
    face(f, NULL, -20, -20, 20, 20, -2, 0x0000ffff, RS_SCENE_DEPTH);
}
static rs_scene_image *g_image;
static void draw_image(rs_scene_frame *f) {
    static const unsigned char px[16] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 0, 0, 0, 0};
    if (!g_image) {
        g_image = rs_scene_image_create(f, 2, 2);
        check(g_image != NULL, "an image is made");
        int w = 0, h = 0;
        rs_scene_image_size(g_image, &w, &h);
        check(w == 2 && h == 2, "its size");
        check(!rs_scene_image_update(f, g_image, px, 0), "its pixels");
        check(rs_scene_image_update(f, g_image, px, 4) == -1, "a row too short for it is refused");
    }
    face(f, g_image, -8, -8, 8, 8, 0, 0xffffffff, 0);
}
static void draw_image_gone(rs_scene_frame *f) {
    face(f, g_image, -8, -8, 8, 8, 0, 0xffffffff, 0);
    rs_scene_image_destroy(f, g_image);
    check(face(f, g_image, -8, -8, 8, 8, 0, 0xffffffff, 0) == -1, "an image that is gone is refused");
    g_image = NULL;
}
static void draw_line(rs_scene_frame *f) {
    check(!rs_scene_line(f, (const float[3]){-8, 0, 0}, (const float[3]){8, 0, 0}, 2, 0x00ff00ff, 0), "a line");
    check(!rs_scene_line(f, (const float[3]){0, 0, 0}, (const float[3]){0, 0, 0}, 2, 0xffffffff, 0), "a line of no length");
}
static void draw_wrong(rs_scene_frame *f) {
    check(face(f, NULL, 0, 0, NAN, 1, 0, 0xffffffff, 0) == -1, "a place that is no number is refused");
    check(face(f, NULL, 0, 0, 1, 1, 0, 0xffffffff, 8) == -1, "an unknown flag is refused");
    check(rs_scene_line(f, (const float[3]){0}, (const float[3]){1}, -1, 0xffffffff, 0) == -1, "a line's width below nothing");
    check(rs_scene_image_create(f, 0, 4) == NULL && rs_scene_image_create(f, 5000, 4) == NULL, "an image's size out of range");
}
static void draw_too_many(rs_scene_frame *f) {
    int fine = 0;
    for (int i = 0; i < RS_SCENE_MOST_QUADS + 5; i++)
        fine += !face(f, NULL, -4, -4, 4, 4, 0, i == RS_SCENE_MOST_QUADS - 1 ? 0x00ff00ff : 0x0000ffff, 0);
    check(fine == RS_SCENE_MOST_QUADS, "only so many quads a frame");
}
static void draw_small(rs_scene_frame *f) { face(f, NULL, -4, -4, 4, 4, 0, 0x00ff00ff, 0); }

static void *elsewhere(void *f) {
    int *bad = calloc(1, sizeof *bad);
    *bad = face(f, NULL, 0, 0, 1, 1, 0, 0xffffffff, 0) != -1 || rs_scene_image_create(f, 2, 2) != NULL;
    return bad;
}
static void draw_elsewhere(rs_scene_frame *f) {
    pthread_t t;
    void *bad = NULL;
    pthread_create(&t, NULL, elsewhere, f);
    pthread_join(t, &bad);
    check(!*(int *)bad, "another thread draws nothing");
    free(bad);
}

// The state that the game set, as it finds it after its highway
typedef struct { GLint i[22]; GLboolean b[12]; } state;
static state now(void) {
    static const GLenum in[] = {GL_CURRENT_PROGRAM, GL_ARRAY_BUFFER_BINDING, GL_ACTIVE_TEXTURE, GL_TEXTURE_BINDING_2D,
        GL_FRAMEBUFFER_BINDING, GL_DEPTH_FUNC, GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA,
        GL_BLEND_EQUATION_RGB, GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH};
    static const GLenum bn[] = {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_ALPHA_TEST, GL_SCISSOR_TEST,
        GL_DEPTH_WRITEMASK};
    state s;
    memset(&s, 0, sizeof s);
    for (int k = 0; k < 13; k++)
        glGetIntegerv(in[k], &s.i[k]);
    glGetIntegerv(GL_VIEWPORT, s.i + 13);
    glGetIntegerv(GL_SCISSOR_BOX, s.i + 17);
    for (int k = 0; k < 7; k++)
        glGetBooleanv(bn[k], &s.b[k]);
    glGetBooleanv(GL_COLOR_WRITEMASK, s.b + 7);
    return s;
}
static void state_kept(const rs_scene_view *v) {
    GLuint t[2];
    glGenTextures(2, t);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, t[0]);
    glActiveTexture(GL_TEXTURE1), glBindTexture(GL_TEXTURE_2D, t[1]);
    glUseProgram(g_prog);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnable(GL_BLEND), glEnable(GL_CULL_FACE), glEnable(GL_ALPHA_TEST), glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS), glDepthMask(1), glColorMask(1, 0, 1, 0);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA), glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2), glPixelStorei(GL_UNPACK_ROW_LENGTH, 7);
    const state was = now();
    g_draw = draw_image;
    g_run(v, 0);
    const state between = now();
    g_run(v, 1);
    const state is_ = now();
    check(!memcmp(&was, &between, sizeof was), "the game's state is as it was when the highway begins");
    check(!memcmp(&was, &is_, sizeof was), "and when it has ended");
    GLint bound = 0;
    glActiveTexture(GL_TEXTURE0), glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    check((GLuint)bound == t[0], "the first unit's texture too");
    glBindTexture(GL_TEXTURE_2D, 0), glActiveTexture(GL_TEXTURE1), glBindTexture(GL_TEXTURE_2D, 0), glActiveTexture(GL_TEXTURE0);
    glDeleteTextures(2, t);
    glDisable(GL_BLEND), glDisable(GL_CULL_FACE), glDisable(GL_ALPHA_TEST);
    glDepthFunc(0x0203), glDepthMask(1), glColorMask(1, 1, 1, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4), glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

static void pictures(float flip) {
    g_flip = flip < 0 ? -1 : 1;
    const rs_scene_view v = camera(0, flip);
    g_draw = NULL;
    highway(&v);
    check(is(0, 0, 255, 0, 0) && is(7, 7.5f, 255, 255, 255) && is(7, 0, 0, 0, 51), "the highway alone");
    g_draw = draw_behind;
    highway(&v);
    check(is(0, 0, 255, 0, 0), "depth: the note hides what is behind it");
    check(is(7, 0, 0, 255, 0), "depth: beside the note it is seen");
    check(is(7, 7.5f, 0, 255, 0), "depth: a string leaves no depth, and what is behind it is over it");
    g_draw = draw_front;
    highway(&v);
    check(is(2, 2, 0, 255, 0) && is(-2, 2, 255, 0, 0), "depth: what is in front hides the note");
    g_draw = draw_through;
    highway(&v);
    check(is(-2, 0, 255, 0, 0) && is(2, 0, 0, 255, 0), "depth: a quad through the note is cut where it goes in");
    g_draw = draw_over;
    highway(&v);
    check(is(2, 2, 0, 255, 0) && is(-2, 2, 255, 0, 0), "without depth: over a note that is nearer");
    g_draw = draw_under;
    highway(&v);
    check(is(2, 2, 255, 0, 0) && is(7, 7.5f, 255, 255, 255) && is(7, 0, 0, 255, 0) && is(-7, 0, 0, 0, 51),
          "under: the note and the string are over it");
    g_draw = draw_blends;
    highway(&v);
    check(is(-2, 2, 127, 128, 0), "half of a colour over the note");
    check(is(2, 2, 255, 128, 0), "light on the note");
    check(is(2, -2, 0, 0, 255) && is(-2, -2, 0, 255, 0), "of two quads the later is on top");
    g_draw = draw_two_deep;
    highway(&v);
    check(is(7, 0, 0, 0, 255) && is(0, 0, 0, 255, 0), "quads leave no depth: a later one is over a nearer one, not over the note");
    g_draw = draw_image;
    highway(&v);
    check(is(-6.5f, 6.5f, 255, 0, 0) && is(6.5f, 6.5f, 0, 255, 0) && is(-6.5f, -6.5f, 0, 0, 255), "an image, its top row first");
    check(is(6.5f, -6.5f, 0, 0, 51), "and clear where it is clear");
    g_draw = draw_line;
    highway(&v);
    check(is(6, 0.6f, 0, 255, 0) && is(6, -0.6f, 0, 255, 0) && is(6, 1.6f, 0, 0, 51) && is(6, -1.6f, 0, 0, 51), "a line is as wide as asked");
}

static void framebuffer(void) {  // Learn & Play's back buffer: a texture, whose first row is the top
    GLuint fb, tex, ds;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenRenderbuffers(1, &ds);
    glBindRenderbuffer(GL_RENDERBUFFER, ds);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, ds);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "a target of the test's own");
    pictures(-1);
    GLint bound = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
    check((GLuint)bound == fb, "it stays the target");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    glDeleteRenderbuffers(1, &ds);
    glDeleteTextures(1, &tex);
}

int main(void) {
    rs_gfx_context *ctx = rs_gfx_create_offscreen(W, H);
    check(ctx != NULL, "a context");
    if (!ctx)
        return 1;
    rs_gfx_make_current(ctx);
    glViewport(0, 0, W, H);
    game_start();
    check(rs_render_api_version() == (rs_gfx_backend() == RS_GFX_METAL ? 2 : 0), "the API's version");
    check(rs_scene_on_draw(NULL, NULL) == -1, "no function");
    check(!rs_scene_on_draw(mod, &g_calls) && g_starts == 1 && g_run, "the app starts when the first mod asks");
    check(!rs_scene_on_draw(second, NULL) && g_starts == 1, "and only once");
    if (!g_run)
        return 1;
    rs_scene_view v = camera(0, 1);
    pictures(1);
    check(g_second == g_calls, "two mods, in the order they asked");
    check(g_last.size == sizeof g_last && g_last.player == 0 && g_last.eye[2] == 10 && g_last.right[0] == 1 && g_last.up[1] == 1 &&
          g_last.index == (uint32_t)g_calls - 1, "what a frame says");
    check(face(&g_last, NULL, 0, 0, 1, 1, 0, 0xffffffff, 0) == -1, "nothing is drawn outside the function");
    framebuffer();
    g_flip = 1;

    // Two highways, each in its part of the picture, and the second with a box of its own
    g_draw = draw_small;
    glClearColor(0, 0, 0.2f, 1), glDepthMask(1), glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const int calls = g_calls;
    glViewport(0, 0, W / 2, H);
    g_run(&v, 0), g_run(&v, 1);
    v.player = 1;
    glViewport(W / 2, 0, W / 2, H);
    glEnable(GL_SCISSOR_TEST), glScissor(W / 2, 0, W / 4, H);
    g_run(&v, 0);
    check(g_last.player == 1 && g_last.index == 0, "each player's frames are counted");
    v.player = 0, g_run(&v, 1);  // (another's end is not this one's)
    v.player = 1, g_run(&v, 1);
    glDisable(GL_SCISSOR_TEST), glViewport(0, 0, W, H);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, g_px);
    #define PX(x) (g_px + (H / 2 * W + (x)) * 4)
    check(g_calls == calls + 2 && PX(W / 4)[1] == 255 && PX(W / 2 + W / 4 - 2)[1] == 255, "two highways side by side");
    check(PX(W / 2 + W / 4 + 2)[1] == 0 && PX(W / 2 - 2)[1] == 0, "the game's box and part of the screen hold");
    v.player = 7;
    g_run(&v, 0), g_run(&v, 1);
    check(g_calls == calls + 2, "a player there is none of");

    v = camera(0, 1);
    state_kept(&v);
    highway(&v);
    check(is(-6.5f, 6.5f, 255, 0, 0), "the game's drawing after it all is right");
    g_draw = draw_image_gone;
    highway(&v);
    check(is(-6.5f, 6.5f, 255, 0, 0), "an image destroyed after its quad is drawn once more");
    g_draw = draw_wrong, highway(&v);
    g_draw = draw_elsewhere, highway(&v);
    g_draw = draw_too_many, highway(&v);
    check(is(0, 0, 0, 255, 0), "the last quad that there was room for is drawn");
    g_draw = NULL;
    int places = 2;
    while (places < 40 && !rs_scene_on_draw(second, NULL))
        places++;
    check(places == RS_SCENE_MOST_FUNCTIONS, "only so many functions");
    check(glGetError() == 0, "no GL error");
    rs_gfx_make_current(NULL);
    rs_gfx_destroy(ctx);
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
