// Offscreen context through rs_gfx.h, same GL calls on every backend
// (RS_GL_BACKEND=gl|metal, vulkan on Linux): clear framebuffer 0, draw a triangle with a GLSL
// 1.20 program from a VBO, read the pixels back and check them exactly. Then
// rs_gl_current_program across binds, links, deletes and context switches,
// framebuffer 0 after deleting the bound framebuffer, the render API for mods, and (off the Mac) a draw that
// samples the texture it draws into, in a core profile and in the legacy one, and draws that leave that texture
// bound to a unit they don't sample (GLSL, an ARB fragment program, fixed function). On Linux also buffers whose contents
// stay in the caller's memory (rs_gfx_buffer_memory).
//
//   gfx_offscreen_test        prints "N passed, 0 failed"
#include "gl_api.h"
#include "rs_gfx.h"
#include "../../include/rs_render.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef __APPLE__
#include <dlfcn.h>
#include <link.h>
#endif

#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_TRIANGLES 0x0004
#define GL_FLOAT 0x1406
#define GL_ARRAY_BUFFER 0x8892
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_FRAMEBUFFER 0x8D40
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_VIEWPORT 0x0BA2
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_NEAREST 0x2600
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_ACTIVE_TEXTURE 0x84E0
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#define GL_PIXEL_UNPACK_BUFFER_BINDING 0x88EF
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_FRAGMENT_PROGRAM_ARB 0x8804
#define GL_PROGRAM_FORMAT_ASCII_ARB 0x8875
#define GL_PROGRAM_ERROR_POSITION_ARB 0x864B
#define GL_EXTENSIONS 0x1F03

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

static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        printf("shader: %s\n", log);
    }
    check(ok, "shader compiles");
    return s;
}

static const char kVS[] =
    "#version 120\n"
    "attribute vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char kFS[] =
    "#version 120\n"
    "uniform vec4 color;\n"
    "void main() { gl_FragColor = color; }\n";

static int px_eq(const unsigned char *p, unsigned r, unsigned g, unsigned b, unsigned a);

static GLuint link_program(void) {
    GLuint prog = glCreateProgram();
    GLuint vs = shader(GL_VERTEX_SHADER, kVS), fs = shader(GL_FRAGMENT_SHADER, kFS);
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "pos");
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

static void *other_thread(void *arg) {
    *(int *)arg = rs_gl_current_program();
    return NULL;
}

// rs_gl_current_program: exact or -1, per context.
static void current_program(rs_gfx_context *ctx) {
    rs_gfx_make_current(ctx);
    glGetError();
    GLuint a = link_program(), b = link_program();
    glUseProgram(a);
    check(rs_gl_current_program() == (int)a, "current program: a");
    glUseProgram(b);
    check(rs_gl_current_program() == (int)b, "current program: b");
    glUseProgram(0);
    check(rs_gl_current_program() == 0, "current program: 0");

    // Binds that can fail (GL keeps the old program): unknown.
    GLuint unlinked = glCreateProgram();
    glUseProgram(unlinked);
    check(rs_gl_current_program() == -1, "current program: unlinked is unknown");
    glGetError();
    glUseProgram(a);
    glUseProgram(4000);  // never created
    check(rs_gl_current_program() == -1, "current program: bad name is unknown");
    glGetError();

    // Relinking the current program, deleting it.
    glUseProgram(a);
    glLinkProgram(a);
    check(rs_gl_current_program() == -1, "current program: relinked is unknown");
    glUseProgram(a);
    check(rs_gl_current_program() == (int)a, "current program: a again after relink");
    glDeleteProgram(a);
    check(rs_gl_current_program() == -1, "current program: deleted is unknown");
    glUseProgram(a);  // a deleted name
    check(rs_gl_current_program() == -1, "current program: deleted name stays unknown");
    glUseProgram(b);
    check(rs_gl_current_program() == (int)b, "current program: b after the delete");

    // Another context: its own state, also when switched to behind rs_gfx's back.
    rs_gfx_context *ctx2 = rs_gfx_create_offscreen(8, 8);
    check(ctx2 != NULL, "second context");
    rs_gfx_make_current(ctx2);
    check(rs_gl_current_program() == -1, "current program: unknown in a new context");
    glUseProgram(b);  // a name of the first context's namespace
    check(rs_gl_current_program() == -1, "current program: another group's name is unknown");
    glGetError();
    glUseProgram(0);
    check(rs_gl_current_program() == 0, "current program: 0 in the second context");
    rs_gfx_make_current(ctx);
    check(rs_gl_current_program() == (int)b, "current program: b back in the first");
    CGLSetCurrentContext(rs_gfx_cgl(ctx2));
    check(rs_gl_current_program() == 0, "current program: CGLSetCurrentContext switch");
    CGLSetCurrentContext(NULL);
    check(rs_gl_current_program() == -1, "current program: no context");
    rs_gfx_make_current(ctx);
    rs_gfx_destroy(ctx2);
    check(rs_gl_current_program() == (int)b, "current program: kept over another's destroy");

    int other = 0;
    pthread_t t;
    pthread_create(&t, NULL, other_thread, &other);
    pthread_join(t, NULL);
    check(other == -1, "current program: another thread without a context");

    glUseProgram(0);
    glDeleteProgram(b);
    glDeleteProgram(unlinked);
    check(glGetError() == 0, "current program: no GL error left");
}

// Deleting the bound framebuffer leaves framebuffer 0 bound and usable.
static void delete_bound_framebuffer(void) {
    GLuint fb = 0;
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glDeleteFramebuffers(1, &fb);
    GLint draw = -1, read = -1;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    check(draw == 0 && read == 0, "framebuffer 0 bound after deleting the bound one");
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
          "framebuffer 0 complete after deleting the bound one");
    GLfloat f = -1;
    GLboolean bo = 1;
    glGetFloatv(GL_FRAMEBUFFER_BINDING, &f);
    glGetBooleanv(GL_FRAMEBUFFER_BINDING, &bo);
    check(f == 0 && bo == 0, "framebuffer 0 through glGetFloatv / glGetBooleanv");
    glClearColor(1.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    unsigned char p[4] = {0};
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    check(px_eq(p, 255, 255, 0, 255), "framebuffer 0 draws after deleting the bound one");
    check(glGetError() == 0, "no GL error deleting the bound framebuffer");
}

static int px_eq(const unsigned char *p, unsigned r, unsigned g, unsigned b, unsigned a) {
    return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

static const char kTexFS[] =
    "#version 120\n"
    "uniform sampler2D tex;\n"
    "void main() { gl_FragColor = texture2D(tex, vec2(0.5, 0.5)); }\n";

static GLuint new_texture(const unsigned char *rgba) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return t;
}

// Clears to blue, draws a quad of the bound texture over framebuffer 0 and reads a pixel
static void draw_texture(unsigned char *out) {
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
}

typedef struct {
    rs_tex_rule *rule;
    const unsigned char *rgba;
    int result;
} replace_args;

static void *replace_thread(void *arg) {
    replace_args *a = arg;
    a->result = rs_render_replace(a->rule, 1, 1, a->rgba);
    return NULL;
}

// rs_render.h: what a rule does to draws, and to the uploads that follow it.
static void render_api(void) {
    static const unsigned char red[16] = {255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255};
    static const unsigned char white[16] = {255, 255, 255, 255, 255, 255, 255, 255,
                                            255, 255, 255, 255, 255, 255, 255, 255};
    static const unsigned char green[4] = {0, 255, 0, 255}, yellow[4] = {255, 255, 0, 255};
#ifdef __APPLE__
    // Apple's OpenGL has none (Linux's OpenGL library has: linux/gl/render_gl.c)
    if (rs_gfx_backend() != RS_GFX_METAL) {
        check(rs_render_api_version() == 0, "render API: no version on GL");
        check(rs_render_match(2, 2, 1) == NULL, "render API: no rules on GL");
        return;
    }
#endif
    check(rs_render_api_version() == RS_RENDER_API_VERSION, "render API: version");
    uint64_t hash = rs_render_hash(red, sizeof red);
    check(rs_render_hash(white, sizeof white) != hash, "render API: hash tells contents apart");
    rs_tex_rule *rule = rs_render_match(2, 2, hash);
    check(rule != NULL, "render API: a rule");
    check(rs_render_match(2, 2, hash) == rule, "render API: the same rule for the same texture");
    check(rs_render_match(4, 2, hash) != rule, "render API: another size is another rule");
    check(rs_render_replace(NULL, 1, 1, green) == -1, "render API: no rule");
    check(rs_render_replace(rule, 0, 1, green) == -1, "render API: size out of range");
    check(rs_render_hide(NULL, 1) == -1, "render API: hide with no rule");

    GLuint prog = glCreateProgram();
    GLuint vs = shader(GL_VERTEX_SHADER, kVS), fs = shader(GL_FRAGMENT_SHADER, kTexFS);
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "pos");
    glLinkProgram(prog);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "tex"), 0);
    static const GLfloat quad[] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, (const void *)0);
    glEnableVertexAttribArray(0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);

    unsigned char px[4];
    GLuint own = new_texture(red), other = new_texture(white);
    glBindTexture(GL_TEXTURE_2D, own);
    draw_texture(px);
    check(px_eq(px, 255, 0, 0, 255), "render API: a rule alone changes nothing");

    rs_render_replace(rule, 1, 1, green);
    // The pixels made into a texture at the draw: the game's unpack state is its own after it
    GLuint pbo;
    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    draw_texture(px);
    check(px_eq(px, 0, 255, 0, 255), "render API: replaced");
    GLint got = -1, active = -1, unpack = -1;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &got);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
    check(got == 1 && unpack == (GLint)pbo, "render API: the unpack state kept");
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glDeleteBuffers(1, &pbo);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &got);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    check(got == (GLint)own && active == GL_TEXTURE0, "render API: the game's binding kept");

    // On another unit than the active one; a filter between mipmaps on a texture that has none
    glUniform1i(glGetUniformLocation(prog, "tex"), 1);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, own);
    glActiveTexture(GL_TEXTURE0);
    draw_texture(px);
    check(px_eq(px, 0, 255, 0, 255), "render API: replaced on another unit");
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    check(active == GL_TEXTURE0, "render API: the active unit kept");
    glActiveTexture(GL_TEXTURE1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glActiveTexture(GL_TEXTURE0);
    draw_texture(px);
    check(px_eq(px, 0, 255, 0, 255), "render API: drawn without mip levels");
    glActiveTexture(GL_TEXTURE1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &got);
    check(got == (GLint)own, "render API: the other unit's binding kept");
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(glGetUniformLocation(prog, "tex"), 0);

    glBindTexture(GL_TEXTURE_2D, other);
    draw_texture(px);
    check(px_eq(px, 255, 255, 255, 255), "render API: another content is left alone");
    glBindTexture(GL_TEXTURE_2D, own);

    pthread_t th;
    replace_args a = {rule, yellow, -1};
    pthread_create(&th, NULL, replace_thread, &a);
    pthread_join(th, NULL);
    check(a.result == 0, "render API: replaced from another thread");
    draw_texture(px);
    check(px_eq(px, 255, 255, 0, 255), "render API: the new pixels are drawn");

    rs_render_hide(rule, 1);
    draw_texture(px);
    check(px_eq(px, 0, 0, 255, 255), "render API: hidden");
    rs_render_hide(rule, 0);
    draw_texture(px);
    check(px_eq(px, 255, 255, 0, 255), "render API: shown again");

    rs_render_replace(rule, 0, 0, NULL);
    draw_texture(px);
    check(px_eq(px, 255, 0, 0, 255), "render API: back to the game's texture");

    // Learn & Play's upload: the level defined empty, then filled
    rs_render_replace(rule, 1, 1, green);
    GLuint filled = new_texture(NULL);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, red);
    draw_texture(px);
    check(px_eq(px, 0, 255, 0, 255), "render API: a level filled by a sub-image");
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, white);
    draw_texture(px);
    check(px_eq(px, 255, 0, 0, 255) || px_eq(px, 255, 255, 255, 255), "render API: part of a level ends the rule");

    // Another upload to the texture
    glBindTexture(GL_TEXTURE_2D, own);
    draw_texture(px);
    check(px_eq(px, 0, 255, 0, 255), "render API: still replaced before an upload");
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    draw_texture(px);
    check(px_eq(px, 255, 255, 255, 255), "render API: another upload ends the rule");
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    draw_texture(px);
    check(px_eq(px, 0, 255, 0, 255), "render API: the first content again finds it");
    rs_render_replace(rule, 0, 0, NULL);

    // A compressed upload: its blocks, a 4x4 DXT1 one of solid red
    static const unsigned char block[8] = {0x00, 0xF8, 0x00, 0xF8, 0, 0, 0, 0};
    rs_tex_rule *dxt = rs_render_match(4, 4, rs_render_hash(block, sizeof block));
    rs_render_replace(dxt, 1, 1, green);
    GLuint packed;
    glGenTextures(1, &packed);
    glBindTexture(GL_TEXTURE_2D, packed);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 4, 4, 0, sizeof block, block);
    draw_texture(px);
    check(px_eq(px, 0, 255, 0, 255), "render API: a compressed texture replaced");
    rs_render_replace(dxt, 0, 0, NULL);
    draw_texture(px);
    check(px_eq(px, 255, 0, 0, 255), "render API: a compressed texture back");
    glDeleteTextures(1, &packed);

    glDeleteTextures(1, &own);
    glDeleteTextures(1, &other);
    glDeleteTextures(1, &filled);
    glDeleteBuffers(1, &vbo);
    glUseProgram(0);
    glDeleteProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    check(glGetError() == 0, "render API: no GL error");
}

// A draw that samples the texture it draws into reads what was drawn to it before the draw: the games' tuner blurs
// the glow of its peg in place that way, twice a frame. GL leaves it undefined; Linux's OpenGL library has a texture
// barrier before such a draw (linux/gl/picture_gl.c), without which a GPU that keeps a pass in tile memory (Mesa's
// asahi on an Apple M1) reads the texture as the pass before left it. A draw that leaves the texture bound to a unit
// it doesn't sample has none (the library counts them for this test). On the Mac the Metal core has its own rule for
// it, with its own test (metal_core_test.c, case_own_target), and Apple's OpenGL is left to itself.
static const char kTurnFS[] =
    "#version 120\n"
    "uniform sampler2D tex;\n"
    "void main() { vec4 c = texture2D(tex, gl_FragCoord.xy / 32.0); gl_FragColor = vec4(c.b, c.r, c.g, c.a); }\n";

// The same, from the second of two samplers of an array (both used, the first with no weight)
static const char kTurnsFS[] =
    "#version 120\n"
    "uniform sampler2D texs[2];\n"
    "void main() {\n"
    "  vec4 c = texture2D(texs[1], gl_FragCoord.xy / 32.0) + 0.0 * texture2D(texs[0], vec2(0.5));\n"
    "  gl_FragColor = vec4(c.b, c.r, c.g, c.a);\n"
    "}\n";

static void own_pixel(int x, int y, unsigned r, unsigned g, unsigned b, const char *what) {
    unsigned char p[4] = {0x5A, 0x5A, 0x5A, 0x5A};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    int ok = p[0] + 1 >= r && p[0] <= r + 1 && p[1] + 1 >= g && p[1] <= g + 1 && p[2] + 1 >= b && p[2] <= b + 1;
    if (!ok)
        printf("%s: pixel %d,%d = %u,%u,%u,%u, want %u,%u,%u\n", what, x, y, p[0], p[1], p[2], p[3], r, g, b);
    check(ok, what);
}

#ifndef __APPLE__
// Linux's OpenGL library's count of the draws that sampled their own target, each with its barrier (its
// rs_system_gl_own_target_draws, for the tests): the library libRSOpenGL loaded, found among the process's
static int system_gl_path(struct dl_phdr_info *info, size_t size, void *out) {
    (void)size;
    const char *slash = info->dlpi_name ? strrchr(info->dlpi_name, '/') : NULL;
    if (!slash || strcmp(slash, "/libRSSystemGL.so"))
        return 0;
    snprintf(out, 4096, "%s", info->dlpi_name);
    return 1;
}

static long own_draws(void) {
    static unsigned long (*count)(void);
    if (!count) {
        char path[4096] = "";
        void *lib = dl_iterate_phdr(system_gl_path, path) ? dlopen(path, RTLD_NOW | RTLD_NOLOAD) : NULL;
        if (lib)
            *(void **)&count = dlsym(lib, "rs_system_gl_own_target_draws");
    }
    return count ? (long)count() : -1;
}
#endif

// A 1x1 texture of one colour, sampled without mipmaps
static GLuint one_texel(const unsigned char *rgba) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glBindTexture(GL_TEXTURE_2D, 0);
    return t;
}

// The turn of kTurnFS as an ARB fragment program, sampling texture[0]; the unit in its comment isn't one it samples
static const char kArbTurn[] =
    "!!ARBfp1.0\n"
    "# texture[1] here is a comment\n"
    "PARAM k = {0.03125, 0.03125, 0, 1};\n"
    "TEMP t, c;\n"
    "MUL t, fragment.position, k;\n"
    "TEX c, t, texture[0], 2D;\n"
    "MOV result.color, c.zxyw;\n"
    "END\n";

static void own_target(void) {
#ifdef __APPLE__
    return;
#else
    GLuint color, fbo;
    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 32, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, 0x8CE0 /* GL_COLOR_ATTACHMENT0 */, GL_TEXTURE_2D, color, 0);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "own target: framebuffer complete");
    GLuint solid = link_program();
    GLuint turn = glCreateProgram();
    GLuint vs = shader(GL_VERTEX_SHADER, kVS), fs = shader(GL_FRAGMENT_SHADER, kTurnFS);
    glAttachShader(turn, vs);
    glAttachShader(turn, fs);
    glBindAttribLocation(turn, 0, "pos");
    glLinkProgram(turn);
    // the whole target, its left half, its right half
    static const GLfloat quads[] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1,  -1, -1, 0, -1, 0, 1, -1, -1, 0, 1, -1, 1,
                                    0, -1, 1, -1, 1, 1, 0, -1, 1, 1, 0, 1};
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quads, quads, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, (const void *)0);
    glEnableVertexAttribArray(0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, 32, 32);
    glActiveTexture(GL_TEXTURE0);
    // The tuner's frame, three times: a clear, red drawn on one half, then two draws over the whole target that
    // read it (red, then green, then blue). The second reads what the first wrote, and nothing is left of the frame
    // before: its red was on the other half. Each of those two draws has its barrier.
    long start = own_draws();
    for (int frame = 0; frame < 3; frame++) {
        int left = !(frame & 1);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(solid);
        glUniform4fv(glGetUniformLocation(solid, "color"), 1, (const GLfloat[]){1, 0, 0, 1});
        glDrawArrays(GL_TRIANGLES, left ? 6 : 12, 6);
        glUseProgram(turn);
        glUniform1i(glGetUniformLocation(turn, "tex"), 0);
        glBindTexture(GL_TEXTURE_2D, color);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        own_pixel(left ? 8 : 24, 16, 0, 0, 255, "own target: this frame's red, read and written twice");
        own_pixel(left ? 24 : 8, 16, 0, 0, 0, "own target: nothing of the frame before");
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    long want = start + 6;
    check(own_draws() == want, "own target: a barrier before each draw that samples it");
    // The texture bound first, on another unit, and the framebuffer after it; a clear with no draw after it is what
    // the draw reads.
    GLint tex = glGetUniformLocation(turn, "tex");
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, color);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(tex, 1);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glClearColor(0.5f, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    own_pixel(16, 16, 0, 128, 0, "own target: the clear before the draw, on another unit");
    check(own_draws() == ++want, "own target: the barrier, on another unit");
    // Left bound on a unit the draw doesn't sample (as Learn & Play leaves its targets): no such draw, and no barrier.
    // The program samples unit 0, which has a green texel; then unit 1 again, set as an array of one.
    static const unsigned char green[4] = {0, 255, 0, 255};
    GLuint other = one_texel(green);
    glBindTexture(GL_TEXTURE_2D, other);
    glUniform1i(tex, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    own_pixel(16, 16, 0, 0, 255, "own target: left on a unit the program doesn't sample, drawn");
    check(own_draws() == want, "own target: no barrier for a unit the program doesn't sample");
    glUniform1iv(tex, 1, (const GLint[]){1});
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    own_pixel(16, 16, 0, 128, 0, "own target: sampled again (glUniform1iv)");
    check(own_draws() == ++want, "own target: the barrier again (glUniform1iv)");
    // An array of samplers, set as a whole and by its element's own location
    GLuint turns = glCreateProgram();
    GLuint fs2 = shader(GL_FRAGMENT_SHADER, kTurnsFS);
    glAttachShader(turns, vs);
    glAttachShader(turns, fs2);
    glBindAttribLocation(turns, 0, "pos");
    glLinkProgram(turns);
    glUseProgram(turns);
    glUniform1iv(glGetUniformLocation(turns, "texs[0]"), 2, (const GLint[]){2, 0});
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    own_pixel(16, 16, 0, 0, 255, "own target: an array of samplers on other units, drawn");
    check(own_draws() == want, "own target: no barrier for an array of samplers on other units");
    glUniform1i(glGetUniformLocation(turns, "texs[1]"), 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    own_pixel(16, 16, 0, 128, 0, "own target: an array's element on its unit");
    check(own_draws() == ++want, "own target: the barrier for an array's element on its unit");
    // A program with no sampler, the target bound on unit 0: none
    glBindTexture(GL_TEXTURE_2D, color);
    glUseProgram(solid);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    own_pixel(16, 16, 255, 0, 0, "own target: a program with no sampler, drawn");
    check(own_draws() == want, "own target: no barrier for a program with no sampler");
    // Fixed function: GL_TEXTURE_2D on unit 0, the target there, is a draw that samples it (its one texel, at the
    // current coordinate 0,0, times the current colour, white); off, it is not
    glUseProgram(0);
    if (getenv("RS_GL_ES")) {  // (Linux's OpenGL ES layer: OpenGL ES has no fixed function, and no game draws with it)
        printf("own target, fixed function: skipped, OpenGL ES has none\n");
    } else {
        glDrawArrays(GL_TRIANGLES, 0, 6);
        own_pixel(16, 16, 255, 255, 255, "own target: fixed function, no texture on, drawn");
        check(own_draws() == want, "own target: fixed function, no barrier with no texture on");
        glEnable(GL_TEXTURE_2D);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glDisable(GL_TEXTURE_2D);
        own_pixel(16, 16, 128, 0, 0, "own target: fixed function, GL_TEXTURE_2D on, the clear before");
        check(own_draws() == ++want, "own target: fixed function, the barrier with GL_TEXTURE_2D on");
    }
    // An ARB fragment program (the Cg library's arb backend): the units its text samples, texture[0] here
    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    if (ext && strstr(ext, "GL_ARB_fragment_program")) {
        GLuint fp;
        GLint at = 0;
        glGenProgramsARB(1, &fp);
        glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, fp);
        glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(kArbTurn), kArbTurn);
        glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &at);
        check(at == -1, "own target: the ARB fragment program loads");
        glEnable(GL_FRAGMENT_PROGRAM_ARB);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        own_pixel(16, 16, 0, 128, 0, "own target: an ARB program, the clear before");
        check(own_draws() == ++want, "own target: an ARB program, the barrier for its texture[0]");
        glActiveTexture(GL_TEXTURE1);  // the target on unit 1, which it doesn't sample, and the green texel on 0
        glBindTexture(GL_TEXTURE_2D, color);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, other);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        own_pixel(16, 16, 0, 0, 255, "own target: an ARB program, the target on a unit it doesn't sample, drawn");
        check(own_draws() == want, "own target: an ARB program, no barrier for a unit it doesn't sample");
        glDisable(GL_FRAGMENT_PROGRAM_ARB);
        glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, 0);
        glDeleteProgramsARB(1, &fp);
    } else {
        printf("own target, ARB program: skipped, the driver has no GL_ARB_fragment_program\n");
    }
    check(glGetError() == 0, "own target: no GL error");
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W / 2, H / 2);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &other);
    glDeleteBuffers(1, &vbo);
    glUseProgram(0);
    glDeleteProgram(solid);
    glDeleteProgram(turn);
    glDeleteProgram(turns);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glDeleteShader(fs2);
#endif
}

// The same draw in a core profile, as a context asked for with kCGLOGLPVersion_3_2_Core is made: run before
// own_target, as the library looks for its barrier once, at the first such draw. A core profile has no extension
// list in one string; the look leaves no GL error behind for the caller's next glGetError. Skipped where the driver
// makes no such context (the Raspberry Pi 5's V3D has OpenGL 3.1).
static const char kCoreVS[] =
    "#version 150\n"
    "in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char kCoreSolidFS[] =
    "#version 150\n"
    "uniform vec4 color;\n"
    "out vec4 frag;\n"
    "void main() { frag = color; }\n";
static const char kCoreTurnFS[] =
    "#version 150\n"
    "uniform sampler2D tex;\n"
    "out vec4 frag;\n"
    "void main() { vec4 c = texture(tex, gl_FragCoord.xy / 32.0); frag = vec4(c.b, c.r, c.g, c.a); }\n";

static GLuint core_program(const char *fs_src) {
    GLuint p = glCreateProgram();
    GLuint vs = shader(GL_VERTEX_SHADER, kCoreVS), fs = shader(GL_FRAGMENT_SHADER, fs_src);
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "pos");
    glBindFragDataLocation(p, 0, "frag");
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

static void own_target_core(rs_gfx_context *ctx) {
#ifdef __APPLE__
    (void)ctx;
#else
    CGLPixelFormatAttribute attrs[] = {kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core,
                                       kCGLPFAColorSize, 24, kCGLPFAAlphaSize, 8, 0};
    CGLPixelFormatObj pf = NULL;
    GLint npf = 0;
    CGLContextObj core = NULL;
    if (CGLChoosePixelFormat(attrs, &pf, &npf) || !pf || CGLCreateContext(pf, NULL, &core) || !core ||
        CGLSetCurrentContext(core)) {
        if (pf)
            CGLDestroyPixelFormat(pf);
        if (core)
            CGLDestroyContext(core);
        CGLSetCurrentContext(rs_gfx_cgl(ctx));
        printf("own target, core profile: skipped, the driver makes no 3.2 core profile context\n");
        return;
    }
    CGLDestroyPixelFormat(pf);
    GLuint color, fbo, vao, vbo;
    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 32, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, 0x8CE0 /* GL_COLOR_ATTACHMENT0 */, GL_TEXTURE_2D, color, 0);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
          "own target, core profile: framebuffer complete");
    GLuint solid = core_program(kCoreSolidFS), turn = core_program(kCoreTurnFS);
    static const GLfloat quads[] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1,
                                    -1, -1, 0, -1, 0, 1, -1, -1, 0, 1, -1, 1};
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quads, quads, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, (const void *)0);
    glEnableVertexAttribArray(0);
    glViewport(0, 0, 32, 32);
    glActiveTexture(GL_TEXTURE0);
    check(glGetError() == 0, "own target, core profile: no GL error before the draws");
    // red on the left half, then the two draws over the whole target that read it
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(solid);
    glUniform4fv(glGetUniformLocation(solid, "color"), 1, (const GLfloat[]){1, 0, 0, 1});
    glDrawArrays(GL_TRIANGLES, 6, 6);
    glUseProgram(turn);
    glUniform1i(glGetUniformLocation(turn, "tex"), 0);
    glBindTexture(GL_TEXTURE_2D, color);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    check(glGetError() == 0, "own target, core profile: no GL error after the draws");
    own_pixel(8, 16, 0, 0, 255, "own target, core profile: the red, read and written twice");
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &color);
    glDeleteProgram(solid);
    glDeleteProgram(turn);
    CGLSetCurrentContext(rs_gfx_cgl(ctx));
    CGLDestroyContext(core);
#endif
}

#ifndef __APPLE__
// A buffer whose contents stay in the caller's memory (rs_gfx_buffer_memory), as Learn & Play's Direct3D layer keeps them.
// The same calls on OpenGL, which takes none of it and copies: both draw what the memory had when the draw was issued.
static void tri_at(GLfloat *v, float x) {  // a triangle over all rows in the middle of a quarter
    const GLfloat t[] = {x + 0.05f, -1.0f, x + 0.45f, -1.0f, x + 0.25f, 3.0f};
    memcpy(v, t, sizeof t);
}
static void bar(int quarter, int there, const char *what) {
    unsigned char p[4] = {0};
    glReadPixels(W / 8 + quarter * W / 4, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    check(there ? px_eq(p, 255, 0, 0, 255) : px_eq(p, 0, 0, 0, 255), what);
}
static void buffer_memory(void) {
    static GLfloat mem[24], other[6], was[24];
    GLuint buf, p = glCreateProgram(), vs = shader(GL_VERTEX_SHADER, kVS), fs = shader(GL_FRAGMENT_SHADER, kFS);
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "pos");
    glLinkProgram(p);
    glUseProgram(p);
    glUniform4fv(glGetUniformLocation(p, "color"), 1, (const GLfloat[]){1.0f, 0.0f, 0.0f, 1.0f});
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    rs_gfx_resize(rs_gfx_current(), W, H);
    glViewport(0, 0, W, H);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glGenBuffers(1, &buf);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, sizeof mem, NULL, GL_DYNAMIC_DRAW);
    check(!rs_gfx_buffer_memory(buf, mem, sizeof mem - 4), "buffer memory: of another size, refused");
    check(!rs_gfx_buffer_memory(0, mem, sizeof mem), "buffer memory: of no buffer, refused");
    int taken = rs_gfx_buffer_memory(buf, mem, sizeof mem);
    check(taken == (rs_gfx_backend() == RS_GFX_VULKAN), "buffer memory: taken by the renderer that can");
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, (const void *)0);
    glEnableVertexAttribArray(0);

    tri_at(mem, -1.0f);  // written, said, drawn; then written over with nothing said, as the next Lock may
    glBufferSubData(GL_ARRAY_BUFFER, 0, 24, mem);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    tri_at(mem, 0.5f);
    tri_at(mem + 6, -0.5f);  // and the next one appended
    glBufferSubData(GL_ARRAY_BUFFER, 24, 24, mem + 6);
    glDrawArrays(GL_TRIANGLES, 3, 3);
    bar(0, 1, "buffer memory: a draw has what was there when it was issued");
    bar(1, 1, "buffer memory: a part that was written");
    bar(3, 0, "buffer memory: and not what came later");

    glClear(GL_COLOR_BUFFER_BIT);
    glBufferData(GL_ARRAY_BUFFER, sizeof mem, NULL, GL_DYNAMIC_DRAW);  // as a DISCARD does
    tri_at(mem + 12, 0.0f);
    glBufferSubData(GL_ARRAY_BUFFER, 48, 24, mem + 12);
    glDrawArrays(GL_TRIANGLES, 6, 3);
    bar(2, 1, "buffer memory: kept with new storage of the same size");

    // bytes from elsewhere go into the buffer, and the caller's memory is never written
    glClear(GL_COLOR_BUFFER_BIT);
    memcpy(was, mem, sizeof mem);
    tri_at(other, 0.5f);
    glBufferSubData(GL_ARRAY_BUFFER, 72, 24, other);
    glDrawArrays(GL_TRIANGLES, 9, 3);
    glDrawArrays(GL_TRIANGLES, 6, 3);
    bar(3, 1, "buffer memory: bytes from elsewhere");
    bar(2, 1, "buffer memory: and what was there before");
    check(!memcmp(was, mem, sizeof mem), "buffer memory: the caller's memory is as it was");

    glDeleteBuffers(1, &buf);
    glDeleteProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    check(glGetError() == 0, "buffer memory: no GL error");
}
#endif

int main(void) {
    static const char *const names[] = {"gl", "metal", "vulkan"};
    const char *be = names[rs_gfx_backend()];
    printf("backend %s\n", be);
    rs_gfx_context *ctx = rs_gfx_create_offscreen(W, H);
    check(ctx != NULL, "rs_gfx_create_offscreen");
    if (!ctx) {
        printf("%d passed, %d failed\n", passed, failed);
        return 1;
    }
    check(rs_gfx_current() == NULL, "not current before make_current");
    // Safe load: GL does nothing; Metal without a disk cache (not an app bundle) has nothing to warm.
    check(rs_gfx_prepare(ctx, 1.0) == 0, "rs_gfx_prepare with nothing to warm");
    check(rs_gfx_prepare(NULL, 1.0) == (rs_gfx_backend() == RS_GFX_METAL ? -1 : 0), "rs_gfx_prepare(NULL)");
    rs_gfx_make_current(ctx);
    check(rs_gfx_current() == ctx, "rs_gfx_current");
    check(rs_gl_current_program() == -1, "current program: unknown before any bind");
    check(rs_gfx_cgl(ctx) != NULL, "rs_gfx_cgl");
    rs_gfx_lock(ctx);

    glGetError();
    GLint fb = -1, vp[4] = {0};
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    check(fb == 0, "framebuffer 0 is bound");
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "framebuffer 0 complete");
    glGetIntegerv(GL_VIEWPORT, vp);
    check(vp[0] == 0 && vp[1] == 0 && vp[2] == W && vp[3] == H, "initial viewport is w x h");

    GLuint prog = glCreateProgram();
    GLuint vs = shader(GL_VERTEX_SHADER, kVS), fs = shader(GL_FRAGMENT_SHADER, kFS);
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "pos");
    glLinkProgram(prog);
    GLint linked = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    check(linked, "program links");
    glUseProgram(prog);
    glUniform4fv(glGetUniformLocation(prog, "color"), 1, (const GLfloat[]){1.0f, 0.0f, 0.0f, 1.0f});

    // Triangle in the bottom-left corner: (-1,-1), (0,-1), (-1,1).
    const GLfloat tri[] = {-1.0f, -1.0f, 0.0f, -1.0f, -1.0f, 1.0f};
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, (const void *)0);
    glEnableVertexAttribArray(0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    check(glGetError() == 0, "no GL error drawing");

    static unsigned char px[W * H * 4];
    memset(px, 0x55, sizeof px);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
    check(glGetError() == 0, "no GL error reading");
    rs_gfx_present(ctx);

    // Row 0 is the bottom. The hypotenuse is 2x + y + 1 = 0 in NDC: pixel centres
    // clearly inside are red, clearly outside blue (the edge itself is skipped).
    int bad = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            double s = 2 * ((x + 0.5) / W * 2 - 1) + ((y + 0.5) / H * 2 - 1) + 1;
            const unsigned char *p = px + (y * W + x) * 4;
            if (s < -0.15) {
                if (!px_eq(p, 255, 0, 0, 255) && bad++ < 4)
                    printf("pixel %d,%d = %u,%u,%u,%u, want red\n", x, y, p[0], p[1], p[2], p[3]);
            } else if (s > 0.15) {
                if (!px_eq(p, 0, 0, 255, 255) && bad++ < 4)
                    printf("pixel %d,%d = %u,%u,%u,%u, want blue\n", x, y, p[0], p[1], p[2], p[3]);
            }
        }
    check(bad == 0, "pixels");
    check(px_eq(px, 255, 0, 0, 255), "bottom-left red");
    check(px_eq(px + ((H - 1) * W + W - 1) * 4, 0, 0, 255, 255), "top-right blue");

    // Resize: the default framebuffer follows.
    rs_gfx_resize(ctx, W / 2, H / 2);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W / 2, H / 2);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    memset(px, 0x55, sizeof px);
    glReadPixels(0, 0, W / 2, H / 2, GL_RGBA, GL_UNSIGNED_BYTE, px);
    check(px_eq(px, 0, 255, 0, 255) && px_eq(px + ((H / 2) * (W / 2) - 1) * 4, 0, 255, 0, 255),
          "resized framebuffer 0");
    check(glGetError() == 0, "no GL error after resize");

    delete_bound_framebuffer();
    current_program(ctx);
    render_api();
#ifndef __APPLE__
    buffer_memory();
#endif
    // (its barriers are Mesa's and libRSSystemGL's: the Vulkan core has metal_core_test.c's case_own_target, as Metal's has)
    if (rs_gfx_backend() != RS_GFX_VULKAN) {
        own_target_core(ctx);
        own_target();
    }

    // Untracked: bound all the same, and nobody is told which.
    rs_gl_untrack_programs();
    rs_gfx_make_current(ctx);
    glUseProgram(prog);
    GLint now = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &now);
    check((GLuint)now == prog, "untracked program: bound");
    check(rs_gl_current_program() == -1, "untracked program: unknown");
    glUseProgram(0);

    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    rs_gfx_unlock(ctx);
    rs_gfx_make_current(NULL);
    check(rs_gfx_current() == NULL, "make_current(NULL)");
    rs_gfx_destroy(ctx);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
