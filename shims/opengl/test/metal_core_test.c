// Metal core tests, and on Linux the Vulkan core's: one GL call sequence per case, run through an rs_gfx
// offscreen context on the backend RS_GL_BACKEND selects, with its own checks.
//
//   metal_core_test <case> [--dump FILE]   run on the current backend; FILE gets
//                                          the case's pixels (and other dumps)
//   metal_core_test --compare <case>       run <case> on gl and on metal (vulkan on
//                                          Linux), child processes, and compare the
//                                          dumps
//   metal_core_test --list                 case names
//
// Output ends with "N passed, M failed". Geometry sits on pixel boundaries (or
// off pixel centres), so coverage is the same on both backends and pixels can
// be compared exactly (blending: +-1).
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>

#include "gl_api.h"
#include "rs_gfx.h"

#include <math.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_MAX_VERTEX_UNIFORM_VECTORS 0x8DFB
#define GL_PROGRAM_BINARY_RETRIEVABLE_HINT 0x8257

extern char **environ;

enum { W = 64, H = 64 };

#ifdef __linux__
static const char kCore[] = "vulkan";  // the core beside OpenGL that this system's libRSOpenGL has
#else
static const char kCore[] = "metal";
#endif

static int passed, failed;
static const char *g_backend;

static void check(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void check(int ok, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (ok) {
        passed++;
    } else {
        failed++;
        printf("FAIL [%s] ", g_backend);
        vprintf(fmt, ap);
        printf("\n");
    }
    va_end(ap);
}

static void glok(const char *what) {
    GLenum e = glGetError();
    check(e == GL_NO_ERROR, "%s: glGetError 0x%04x", what, e);
}

// --- Dump ---------------------------------------------------------------------------
static unsigned char *g_dump;
static size_t g_dump_len, g_dump_cap;

static void dump(const void *p, size_t n) {
    if (g_dump_len + n > g_dump_cap) {
        g_dump_cap = (g_dump_len + n) * 2;
        g_dump = realloc(g_dump, g_dump_cap);
    }
    memcpy(g_dump + g_dump_len, p, n);
    g_dump_len += n;
}

static void dump_int(int v) { dump(&v, sizeof v); }

static unsigned char g_px[W * H * 4];

// Read the bound framebuffer (W x H) into g_px and the dump.
static void snap(void) {
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    memset(g_px, 0x5A, sizeof g_px);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, g_px);
    dump(g_px, sizeof g_px);
}

static const unsigned char *px(int x, int y) { return g_px + ((size_t)y * W + (size_t)x) * 4; }

static int near(int a, int b, int tol) { return abs(a - b) <= tol; }

static void check_px(int x, int y, int r, int g, int b, int a, const char *what) {
    const unsigned char *p = px(x, y);
    int ok = near(p[0], r, 1) && near(p[1], g, 1) && near(p[2], b, 1) && (a < 0 || near(p[3], a, 1));
    check(ok, "%s: pixel (%d,%d) = %d,%d,%d,%d want %d,%d,%d,%d", what, x, y, p[0], p[1], p[2], p[3], r, g, b, a);
}

// --- GL helpers -------------------------------------------------------------------------
static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        printf("shader log: %s\n", log);
    }
    check(ok, "shader compiles");
    return s;
}

// Program with attributes bound in order (NULL-terminated list).
static GLuint program(const char *vs, const char *fs, ...) {
    GLuint p = glCreateProgram();
    GLuint v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v);
    glAttachShader(p, f);
    va_list ap;
    va_start(ap, fs);
    const char *a;
    for (GLuint i = 0; (a = va_arg(ap, const char *)); i++)
        glBindAttribLocation(p, i, a);
    va_end(ap);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096] = "";
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        printf("link log: %s\n", log);
    }
    check(ok, "program links");
    glDeleteShader(v);
    glDeleteShader(f);
    glUseProgram(p);
    return p;
}

static void uniform4(GLuint p, const char *name, float r, float g, float b, float a) {
    glUniform4f(glGetUniformLocation(p, name), r, g, b, a);
}

static const char kVS[] =
    "#version 120\n"
    "attribute vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char kVSz[] =
    "#version 120\n"
    "attribute vec3 pos;\n"
    "void main() { gl_Position = vec4(pos, 1.0); }\n";
static const char kFScolor[] =
    "#version 120\n"
    "uniform vec4 color;\n"
    "void main() { gl_FragColor = color; }\n";
static const char kVScol[] =
    "#version 120\n"
    "attribute vec2 pos;\n"
    "attribute vec4 col;\n"
    "varying vec4 v_col;\n"
    "void main() { v_col = col; gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char kFSvcol[] =
    "#version 120\n"
    "varying vec4 v_col;\n"
    "void main() { gl_FragColor = v_col; }\n";
static const char kVStex[] =
    "#version 120\n"
    "attribute vec2 pos;\n"
    "attribute vec2 tc;\n"
    "varying vec2 v_tc;\n"
    "void main() { v_tc = tc; gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char kFStex[] =
    "#version 120\n"
    "uniform sampler2D tex;\n"
    "varying vec2 v_tc;\n"
    "void main() { gl_FragColor = texture2D(tex, v_tc); }\n";

// Pixel rectangle -> NDC quad as a triangle strip (x0,y0 bottom-left, in pixels).
static void rect(float *v, int x0, int y0, int x1, int y1) {
    float l = x0 * 2.0f / W - 1, r = x1 * 2.0f / W - 1, b = y0 * 2.0f / H - 1, t = y1 * 2.0f / H - 1;
    float q[8] = {l, b, r, b, l, t, r, t};
    memcpy(v, q, sizeof q);
}

static GLuint g_vbo;

// Draw a pixel rectangle with the current program (attribute 0 = pos).
static void draw_rect(int x0, int y0, int x1, int y1) {
    float v[8];
    rect(v, x0, y0, x1, y1);
    if (!g_vbo)
        glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// Textured rectangle: pos at 0, tc at 1 (0..1 over the rectangle).
static void draw_tex_rect(int x0, int y0, int x1, int y1) {
    float v[16];
    float p[8];
    rect(p, x0, y0, x1, y1);
    static const float tc[8] = {0, 0, 1, 0, 0, 1, 1, 1};
    for (int i = 0; i < 4; i++) {
        v[i * 4] = p[i * 2];
        v[i * 4 + 1] = p[i * 2 + 1];
        v[i * 4 + 2] = tc[i * 2];
        v[i * 4 + 3] = tc[i * 2 + 1];
    }
    if (!g_vbo)
        glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, 0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (void *)8);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static GLuint texture_rgba(int w, int h, const unsigned char *data, GLenum filter) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)(filter == GL_LINEAR ? GL_LINEAR : GL_NEAREST));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    return t;
}

static void reset_state(void) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glViewport(0, 0, W, H);
}

// --- Cases --------------------------------------------------------------------------------
static void case_clear(void) {
    glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    snap();
    check_px(0, 0, 64, 128, 191, 255, "clear");
    check_px(63, 63, 64, 128, 191, 255, "clear");
    // Scissored clear and masked clear (quad path), and a clear after a draw.
    glEnable(GL_SCISSOR_TEST);
    glScissor(8, 8, 16, 16);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE);
    glClearColor(1, 1, 1, 1);
    glScissor(0, 0, W, H);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    uniform4(p, "color", 0, 0, 1, 1);
    draw_rect(40, 40, 56, 56);
    glEnable(GL_SCISSOR_TEST);
    glScissor(48, 48, 16, 16);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    snap();
    check_px(10, 10, 255, 255, 0, 255, "scissored clear then green-masked clear");
    check_px(2, 2, 64, 255, 191, 255, "green/alpha-masked clear");
    check_px(44, 44, 0, 0, 255, 255, "draw after clears");
    check_px(52, 52, 0, 0, 0, 0, "scissored clear after a draw");
    glok("clear");
}

static void case_triangle(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // Apple's legacy context has APPLE VAOs only (the overlay uses them).
    GLuint vao;
    glGenVertexArraysAPPLE(1, &vao);
    glBindVertexArrayAPPLE(vao);
    GLuint p = program(kVScol, kFSvcol, "pos", "col", NULL);
    (void)p;
    // Interleaved pos + ubyte colour; a triangle, a strip and a fan (diagonals off pixel centres).
    struct V {
        float x, y;
        unsigned char c[4];
    };
    const float e = 1.0f / 256;
    struct V v[] = {
        {-1, -1, {255, 0, 0, 255}}, {0 + e, -1, {255, 0, 0, 255}}, {-1, 0 + e, {255, 0, 0, 255}},
        {0, 0, {0, 255, 0, 255}}, {0.5f, 0, {0, 255, 0, 255}}, {0, 0.5f, {0, 255, 0, 255}}, {0.5f, 0.5f, {0, 255, 0, 255}},
        {0.75f, -0.75f, {0, 0, 255, 255}}, {0.5f, -1, {0, 0, 255, 255}}, {1, -1, {0, 0, 255, 255}},
        {1, -0.5f, {0, 0, 255, 255}}, {0.5f, -0.5f, {0, 0, 255, 255}}, {0.5f, -1, {0, 0, 255, 255}},
    };
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(struct V), 0);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(struct V), (void *)8);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDrawArrays(GL_TRIANGLE_STRIP, 3, 4);
    glDrawArrays(GL_TRIANGLE_FAN, 7, 6);
    glBindVertexArrayAPPLE(0);
    snap();
    check_px(4, 4, 255, 0, 0, 255, "glDrawArrays GL_TRIANGLES");
    check_px(28, 28, 0, 0, 0, 255, "outside the triangle");
    check_px(40, 40, 0, 255, 0, 255, "GL_TRIANGLE_STRIP");
    check_px(56, 8, 0, 0, 255, 255, "GL_TRIANGLE_FAN");
    glDeleteBuffers(1, &vbo);
    glok("triangle");
}

static void case_indexed(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    // Four quads' corners; indices pick them.
    float v[32];
    rect(v, 0, 0, 16, 16);
    rect(v + 8, 16, 0, 32, 16);
    rect(v + 16, 32, 0, 48, 16);
    rect(v + 24, 48, 0, 64, 16);
    GLuint vbo, ibo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    static const GLushort i16[] = {0, 1, 2, 2, 1, 3, 4, 5, 6, 6, 5, 7};
    static const GLuint i32[] = {8, 9, 10, 10, 9, 11};
    static const GLubyte i8[] = {12, 13, 14, 14, 13, 15};
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof i16, i16, GL_STATIC_DRAW);
    uniform4(p, "color", 1, 0, 0, 1);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);
    uniform4(p, "color", 0, 1, 0, 1);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (void *)12);  // offset into the buffer
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    uniform4(p, "color", 0, 0, 1, 1);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, i32);           // client indices
    uniform4(p, "color", 1, 1, 0, 1);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_BYTE, i8);
    // A strip from a ubyte index buffer at an odd offset.
    static const GLubyte strip[] = {99, 0, 1, 2, 3};
    float v2[8];
    rect(v2, 0, 32, 64, 48);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof v2, v2);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof strip, strip, GL_STATIC_DRAW);
    uniform4(p, "color", 1, 0, 1, 1);
    glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, (void *)1);
    snap();
    check_px(8, 8, 255, 0, 0, 255, "ushort indices");
    check_px(24, 8, 0, 255, 0, 255, "ushort indices at an offset");
    check_px(40, 8, 0, 0, 255, 255, "uint client indices");
    check_px(56, 8, 255, 255, 0, 255, "ubyte client indices");
    check_px(30, 40, 255, 0, 255, 255, "ubyte buffer indices at an odd offset");
    check_px(30, 24, 0, 0, 0, 255, "between");
    glok("indexed");
}

static void case_instanced(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    static const char vs[] =
        "#version 120\n"
                "attribute vec2 pos;\n"
        "attribute vec2 off;\n"
        "attribute vec4 col;\n"
        "varying vec4 v_col;\n"
        "void main() {\n"
        "  v_col = col * (off.x == 0.5 || off.x == 1.5 ? 0.5 : 1.0);\n"
        "  gl_Position = vec4(pos + off, 0.0, 1.0);\n"
        "}\n";
    program(vs, kFSvcol, "pos", "off", "col", NULL);
    float quad[8];
    rect(quad, 0, 0, 16, 16);
    static const float offs[] = {0, 0, 0.5f, 0, 1, 0, 1.5f, 0, 0, 1, 0.5f, 1, 1, 1, 1.5f, 1};
    static const unsigned char cols[] = {255, 0, 0, 255, 0, 255, 0, 255};
    static const GLushort idx[] = {0, 1, 2, 2, 1, 3};
    GLuint b[4];
    glGenBuffers(4, b);
    glBindBuffer(GL_ARRAY_BUFFER, b[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, b[1]);
    glBufferData(GL_ARRAY_BUFFER, sizeof offs, offs, GL_STATIC_DRAW);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(1);
    glVertexAttribDivisorARB(1, 1);
    glBindBuffer(GL_ARRAY_BUFFER, b[2]);
    glBufferData(GL_ARRAY_BUFFER, sizeof cols, cols, GL_STATIC_DRAW);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
    glEnableVertexAttribArray(2);
    glVertexAttribDivisorARB(2, 2);  // one colour per two instances
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b[3]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    glDrawArraysInstancedARB(GL_TRIANGLE_STRIP, 0, 4, 4);
    glBindBuffer(GL_ARRAY_BUFFER, b[1]);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void *)32);
    glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, 2);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void *)48);
    glDrawElementsInstancedARB(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, 2);
    glVertexAttribDivisorARB(1, 0);
    glVertexAttribDivisorARB(2, 0);
    snap();
    check_px(8, 8, 255, 0, 0, 255, "instance 0");
    check_px(24, 8, 128, 0, 0, -1, "instance 1");
    check_px(40, 8, 0, 255, 0, 255, "instance 2 (divisor 2 colour)");
    check_px(56, 8, 0, 128, 0, -1, "instance 3");
    check_px(8, 40, 255, 0, 0, 255, "glDrawElementsInstanced 0");
    check_px(24, 40, 128, 0, 0, -1, "glDrawElementsInstanced 1");
    check_px(40, 40, 255, 0, 0, 255, "glDrawElementsInstancedARB 0");
    check_px(56, 40, 128, 0, 0, -1, "glDrawElementsInstancedARB 1");
    glok("instanced");
}

// The same through gl_InstanceIDARB (Scaleform's batched shaders).
static void case_instance_id(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    static const char vs[] =
        "#version 120\n"
        "#extension GL_ARB_draw_instanced : enable\n"
        "attribute vec2 pos;\n"
        "attribute vec2 off;\n"
        "attribute vec4 col;\n"
        "varying vec4 v_col;\n"
        "void main() {\n"
        "  v_col = col * (gl_InstanceIDARB == 1 ? 0.5 : 1.0);\n"
        "  gl_Position = vec4(pos + off, 0.0, 1.0);\n"
        "}\n";
    program(vs, kFSvcol, "pos", "off", "col", NULL);
    float quad[8];
    rect(quad, 0, 0, 16, 16);
    static const float offs[] = {0, 0, 0.5f, 0, 1, 0, 1.5f, 0, 0, 1, 0.5f, 1, 1, 1, 1.5f, 1};
    static const unsigned char cols[] = {255, 0, 0, 255, 0, 255, 0, 255};
    static const GLushort idx[] = {0, 1, 2, 2, 1, 3};
    GLuint b[4];
    glGenBuffers(4, b);
    glBindBuffer(GL_ARRAY_BUFFER, b[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, b[1]);
    glBufferData(GL_ARRAY_BUFFER, sizeof offs, offs, GL_STATIC_DRAW);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(1);
    glVertexAttribDivisorARB(1, 1);
    glBindBuffer(GL_ARRAY_BUFFER, b[2]);
    glBufferData(GL_ARRAY_BUFFER, sizeof cols, cols, GL_STATIC_DRAW);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
    glEnableVertexAttribArray(2);
    glVertexAttribDivisorARB(2, 2);  // one colour per two instances
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b[3]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
    glDrawArraysInstancedARB(GL_TRIANGLE_STRIP, 0, 4, 4);
    glBindBuffer(GL_ARRAY_BUFFER, b[1]);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void *)32);
    glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, 2);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void *)48);
    glDrawElementsInstancedARB(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, 2);
    glVertexAttribDivisorARB(1, 0);
    glVertexAttribDivisorARB(2, 0);
    snap();
    check_px(8, 8, 255, 0, 0, 255, "instance 0");
    check_px(24, 8, 128, 0, 0, -1, "instance 1 (gl_InstanceIDARB)");
    check_px(40, 8, 0, 255, 0, 255, "instance 2 (divisor 2 colour)");
    check_px(56, 8, 0, 255, 0, 255, "instance 3");
    check_px(8, 40, 255, 0, 0, 255, "glDrawElementsInstanced 0");
    check_px(24, 40, 128, 0, 0, -1, "glDrawElementsInstanced 1");
    check_px(40, 40, 255, 0, 0, 255, "glDrawElementsInstancedARB 0");
    check_px(56, 40, 128, 0, 0, -1, "glDrawElementsInstancedARB 1");
    glok("instance id");
}

static void case_client_arrays(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // Generic attributes from client memory, colour as packed ubyte3 (stride 3).
    program(kVScol, kFSvcol, "pos", "col", NULL);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    float pos[8];
    rect(pos, 0, 0, 32, 32);
    static const unsigned char col3[] = {255, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0};
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribPointer(1, 3, GL_UNSIGNED_BYTE, GL_TRUE, 3, col3);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    // Client indices + client vertices starting at a high index.
    float pos2[16] = {0};
    rect(pos2 + 8, 32, 0, 64, 32);
    static const unsigned char col4[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                         0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255};
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos2);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, col4);
    static const GLushort idx[] = {4, 5, 6, 6, 5, 7};
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, idx);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(0);
    // Conventional arrays and built-ins (gl_Vertex, gl_Color, gl_MultiTexCoord0) as the Cg shim uses them.
    static const char vs[] =
        "#version 120\n"
        "varying vec4 v_col;\n"
        "void main() { v_col = gl_Color * gl_MultiTexCoord0.x; gl_Position = gl_Vertex; }\n";
    program(vs, kFSvcol, NULL);
    float pos3[8];
    rect(pos3, 0, 32, 64, 64);
    static const float colf[] = {0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1};
    static const float tc[] = {0.5f, 0.5f, 0.5f, 0.5f};
    glVertexPointer(2, GL_FLOAT, 0, pos3);
    glColorPointer(4, GL_FLOAT, 0, colf);
    glClientActiveTexture(GL_TEXTURE0);
    glTexCoordPointer(1, GL_FLOAT, 0, tc);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    snap();
    check_px(16, 16, 255, 0, 0, 255, "client arrays, ubyte3 colours");
    check_px(48, 16, 0, 255, 0, 255, "client indices into client arrays");
    check_px(32, 48, 0, 0, 128, -1, "conventional arrays + built-ins");
    glok("client arrays");
}

static void case_blend(void) {
    glClearColor(0.5f, 0.5f, 0.5f, 0.5f);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    glEnable(GL_BLEND);
    struct {
        GLenum s, d, eq;
        float c[4];
    } m[] = {
        {GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_ADD, {1, 0, 0, 0.25f}},
        {GL_ONE, GL_ONE, GL_FUNC_ADD, {0.25f, 0.25f, 0, 0}},
        {GL_DST_COLOR, GL_ZERO, GL_FUNC_ADD, {0.5f, 1, 0, 1}},
        {GL_ONE, GL_ONE, GL_FUNC_SUBTRACT, {0.25f, 0, 0.5f, 0}},
        {GL_ONE, GL_ONE, GL_FUNC_REVERSE_SUBTRACT, {0.25f, 0, 0.125f, 0}},
        {GL_ONE, GL_ONE, GL_MIN, {0.25f, 1, 0, 1}},
        {GL_ONE, GL_ONE, GL_MAX, {0.75f, 0, 1, 0}},
        {GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_ALPHA, GL_FUNC_ADD, {1, 1, 1, 1}},
    };
    glBlendColor(0.25f, 0.5f, 0.75f, 0.5f);
    for (int i = 0; i < 8; i++) {
        glBlendFunc(m[i].s, m[i].d);
        glBlendEquation(m[i].eq);
        uniform4(p, "color", m[i].c[0], m[i].c[1], m[i].c[2], m[i].c[3]);
        draw_rect(i * 8, 0, i * 8 + 8, 32);
    }
    // Separate alpha.
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ONE, GL_ZERO, GL_ZERO, GL_ONE);
    uniform4(p, "color", 0, 1, 0, 1);
    draw_rect(0, 32, 32, 64);
    // Overlapping alpha blends.
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    uniform4(p, "color", 0, 0, 1, 0.5f);
    draw_rect(32, 32, 64, 64);
    uniform4(p, "color", 1, 1, 0, 0.5f);
    draw_rect(48, 48, 64, 64);
    glDisable(GL_BLEND);
    snap();
    check_px(4, 4, 160, 96, 96, -1, "SRC_ALPHA / ONE_MINUS_SRC_ALPHA");
    check_px(12, 4, 191, 191, 128, -1, "ONE / ONE");
    check_px(20, 4, 64, 128, 0, -1, "DST_COLOR / ZERO");
    check_px(28, 4, 0, 0, 0, 0, "subtract (clamped)");
    check_px(36, 4, 64, 128, 96, -1, "reverse subtract");
    check_px(44, 4, 64, 128, 0, -1, "min");
    check_px(52, 4, 191, 128, 255, -1, "max");
    check_px(60, 4, 128, 191, 255, -1, "constant colour / alpha");
    check_px(8, 40, 0, 255, 0, 128, "separate alpha keeps destination alpha");
    check_px(56, 56, 159, 159, 96, 128, "two alpha blends");
    glok("blend");
}

static void case_depth(void) {
    glClearColor(0, 0, 0, 1);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    GLuint p = program(kVSz, kFScolor, "pos", NULL);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    float v[12];
    // Near quad (z = -0.5) then a far one (z = 0.5) over it: the far one fails.
    struct {
        int x0, y0, x1, y1;
        float z, c[3];
        GLenum func;
        GLboolean mask;
    } q[] = {
        {0, 0, 32, 32, -0.5f, {1, 0, 0}, GL_LESS, GL_TRUE},
        {16, 16, 48, 48, 0.5f, {0, 1, 0}, GL_LESS, GL_TRUE},
        {32, 0, 64, 32, 0.0f, {0, 0, 1}, GL_LESS, GL_FALSE},  // no depth write
        {40, 8, 56, 24, 0.5f, {1, 1, 0}, GL_LESS, GL_TRUE},   // passes: z of the blue quad wasn't written
        {0, 32, 64, 64, 0.25f, {1, 0, 1}, GL_GREATER, GL_TRUE},
    };
    for (int i = 0; i < 5; i++) {
        float r[8];
        rect(r, q[i].x0, q[i].y0, q[i].x1, q[i].y1);
        for (int k = 0; k < 4; k++) {
            v[k * 3] = r[k * 2];
            v[k * 3 + 1] = r[k * 2 + 1];
            v[k * 3 + 2] = q[i].z;
        }
        if (!g_vbo)
            glGenBuffers(1, &g_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
        glEnableVertexAttribArray(0);
        glDepthFunc(q[i].func);
        glDepthMask(q[i].mask);
        uniform4(p, "color", q[i].c[0], q[i].c[1], q[i].c[2], 1);
        if (i == 4)
            glClear(GL_DEPTH_BUFFER_BIT);  // depth 1.0 again: GL_GREATER now fails everywhere
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    snap();
    check_px(20, 20, 255, 0, 0, 255, "near quad kept");
    check_px(40, 40, 0, 255, 0, 255, "far quad where nothing was near");
    check_px(36, 28, 0, 0, 255, 255, "no-depth-write quad drawn");
    check_px(48, 16, 255, 255, 0, 255, "depth mask off kept the old depth");
    check_px(8, 56, 0, 0, 0, 255, "GL_GREATER against 1.0 fails");
    glok("depth");
}

static void case_stencil(void) {
    glClearColor(0, 0, 0, 1);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    glEnable(GL_STENCIL_TEST);
    // Write 1 where a quad is (colour masked off), then draw where stencil == 1.
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    draw_rect(8, 8, 40, 40);
    // Increment inside a second quad.
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    glStencilFunc(GL_ALWAYS, 0, 0xFF);
    draw_rect(24, 24, 56, 56);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    uniform4(p, "color", 1, 0, 0, 1);
    draw_rect(0, 0, 64, 64);
    glStencilFunc(GL_EQUAL, 2, 0xFF);
    uniform4(p, "color", 0, 1, 0, 1);
    draw_rect(0, 0, 64, 64);
    // Separate front/back: a back-facing (clockwise) quad uses the back function.
    glStencilFuncSeparate(GL_FRONT, GL_NEVER, 0, 0xFF);
    glStencilFuncSeparate(GL_BACK, GL_ALWAYS, 0, 0xFF);
    uniform4(p, "color", 0, 0, 1, 1);
    float v[8];
    rect(v, 0, 56, 16, 64);
    float cw[8] = {v[0], v[1], v[4], v[5], v[2], v[3], v[6], v[7]};  // strip with reversed winding
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof cw, cw, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    draw_rect(48, 0, 64, 8);  // front-facing: GL_NEVER
    // Masked stencil clear: only bit 1 set, so stencil 1 becomes 3.
    glStencilMask(0x02);
    glClearStencil(0xFF);
    glClear(GL_STENCIL_BUFFER_BIT);
    glStencilMask(0xFF);
    glStencilFunc(GL_EQUAL, 3, 0xFF);
    uniform4(p, "color", 1, 1, 1, 1);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 64, 16);
    draw_rect(0, 0, 64, 16);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    snap();
    check_px(12, 30, 255, 0, 0, 255, "stencil == 1");
    check_px(30, 30, 0, 255, 0, 255, "stencil == 2 (incremented)");
    check_px(60, 60, 0, 0, 0, 255, "stencil == 0 fails");
    check_px(4, 60, 0, 0, 255, 255, "back face uses the back function");
    check_px(56, 4, 0, 0, 0, 255, "front face GL_NEVER");
    check_px(12, 12, 255, 255, 255, 255, "masked stencil clear");
    glok("stencil");
}

static void case_scissor(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    glEnable(GL_SCISSOR_TEST);
    glScissor(10, 20, 30, 7);
    uniform4(p, "color", 1, 0, 0, 1);
    draw_rect(0, 0, 64, 64);
    glScissor(-10, 50, 30, 100);  // partly outside
    uniform4(p, "color", 0, 1, 0, 1);
    draw_rect(0, 0, 64, 64);
    glScissor(5, 5, 0, 10);  // empty
    uniform4(p, "color", 0, 0, 1, 1);
    draw_rect(0, 0, 64, 64);
    glDisable(GL_SCISSOR_TEST);
    snap();
    check_px(10, 20, 255, 0, 0, 255, "scissor corner");
    check_px(39, 26, 255, 0, 0, 255, "scissor far corner");
    check_px(40, 26, 0, 0, 0, 255, "outside the scissor");
    check_px(9, 20, 0, 0, 0, 255, "outside the scissor (left)");
    check_px(0, 63, 0, 255, 0, 255, "clipped scissor");
    check_px(6, 6, 0, 0, 0, 255, "empty scissor");
    GLint box[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    check(box[0] == 5 && box[2] == 0, "GL_SCISSOR_BOX");
    glok("scissor");
}

static void case_viewport(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVScol, kFSvcol, "pos", "col", NULL);
    (void)p;
    // Full-viewport quad with corner colours, in three viewports.
    float v[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
    static const unsigned char c[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, v);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, c);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glViewport(0, 0, 32, 32);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glViewport(32, 0, 32, 16);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glViewport(40, 40, 64, 64);  // extends past the target
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glViewport(0, 0, W, H);
    snap();
    check_px(0, 0, 247, 4, 4, -1, "viewport 1 bottom-left = red");
    check_px(31, 31, 247, 251, 251, -1, "viewport 1 top-right = white");
    check_px(0, 31, 0, 4, 251, -1, "viewport 1 top-left = blue");
    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);
    check(vp[2] == W && vp[3] == H, "GL_VIEWPORT");
    glok("viewport");
}

static GLuint make_fbo(GLuint *color, GLuint *ds, int w, int h) {
    glGenTextures(1, color);
    glBindTexture(GL_TEXTURE_2D, *color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenRenderbuffers(1, ds);
    glBindRenderbuffer(GL_RENDERBUFFER, *ds);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, *ds);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, *ds);
    return fbo;
}

static void case_fbo(void) {
    GLuint color, ds;
    GLuint fbo = make_fbo(&color, &ds, W, H);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "FBO complete");
    GLint type = 0, name = 0, rbw = 0, fbb = 0;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &rbw);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbb);
    check(type == GL_TEXTURE && (GLuint)name == ds && rbw == W && (GLuint)fbb == fbo &&
              glIsFramebuffer(fbo) && glIsRenderbuffer(ds),
          "FBO queries (type 0x%x name %d rb w %d binding %d)", type, name, rbw, fbb);
    glClearColor(0, 0, 0.5f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    GLuint p = program(kVSz, kFScolor, "pos", NULL);
    glEnable(GL_DEPTH_TEST);
    float v[12] = {-1, -1, 0, 0.5f, -1, 0, -1, 0.5f, 0, 0.5f, 0.5f, 0};
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    uniform4(p, "color", 1, 0, 0, 1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    for (int i = 0; i < 12; i += 3)
        v[i + 2] = 0.5f;
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    uniform4(p, "color", 0, 1, 0, 1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);  // behind: hidden
    glDisable(GL_DEPTH_TEST);
    // Switch to the default framebuffer and back (load, not clear).
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(1, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    GLuint pc = program(kVS, kFScolor, "pos", NULL);
    uniform4(pc, "color", 1, 1, 1, 1);
    draw_rect(56, 56, 64, 64);
    snap();
    check_px(10, 10, 255, 0, 0, 255, "FBO draw with depth");
    check_px(60, 10, 0, 0, 128, 255, "FBO clear");
    check_px(60, 60, 255, 255, 255, 255, "FBO contents kept across a rebind");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    snap();
    check_px(10, 10, 255, 255, 0, 255, "default framebuffer separate");
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &ds);
    glDeleteTextures(1, &color);
    glok("fbo");
}

// One pass descriptor serves every pass (mtl_draw.m): a pass gets its own attachments and load actions,
// whatever the pass before it had. Colour and depth, then colour only, then depth as well on a smaller target,
// then the first again with no clear: nothing of the passes between may stay.
static void case_pass_targets(void) {
    GLuint c1, ds1, c3, ds3;
    GLuint fbo1 = make_fbo(&c1, &ds1, W, H);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    uniform4(p, "color", 0, 1, 0, 1);
    draw_rect(0, 0, 8, 8);
    GLuint c2 = texture_rgba(W, H, NULL, GL_NEAREST), fbo2;
    glGenFramebuffers(1, &fbo2);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo2);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c2, 0);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "colour-only FBO complete");
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    uniform4(p, "color", 1, 1, 0, 1);
    draw_rect(8, 8, 16, 16);
    GLuint fbo3 = make_fbo(&c3, &ds3, 32, 32);
    glViewport(0, 0, 32, 32);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    draw_rect(0, 0, W, H);
    glViewport(0, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo1);
    uniform4(p, "color", 1, 0, 1, 1);
    draw_rect(16, 16, 24, 24);
    snap();
    check_px(60, 60, 255, 0, 0, 255, "first target kept with no clear");
    check_px(4, 4, 0, 255, 0, 255, "first target's first draw kept");
    check_px(20, 20, 255, 0, 255, 255, "first target drawn again");
    glBindFramebuffer(GL_FRAMEBUFFER, fbo2);
    snap();
    check_px(60, 60, 0, 0, 255, 255, "colour-only target cleared");
    check_px(12, 12, 255, 255, 0, 255, "colour-only target drawn");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo1);
    glDeleteFramebuffers(1, &fbo2);
    glDeleteFramebuffers(1, &fbo3);
    glDeleteRenderbuffers(1, &ds1);
    glDeleteRenderbuffers(1, &ds3);
    glDeleteTextures(1, &c1);
    glDeleteTextures(1, &c2);
    glDeleteTextures(1, &c3);
    glok("pass targets");
}

static void case_render_to_texture(void) {
    GLuint color, ds;
    GLuint fbo = make_fbo(&color, &ds, 32, 32);
    glViewport(0, 0, 32, 32);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    uniform4(p, "color", 1, 0, 0, 1);
    float v[8] = {-1, -1, 0, -1, -1, 0, 0, 0};  // bottom-left quarter of the texture
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint pt = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(pt, "tex"), 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, color);
    draw_tex_rect(0, 0, 64, 64);
    snap();
    check_px(8, 8, 255, 0, 0, 255, "rendered quarter sampled at the bottom-left");
    check_px(56, 56, 0, 0, 255, 255, "rest of the texture");
    // glGetTexImage of the render target: row 0 is the bottom.
    static unsigned char t[32 * 32 * 4];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, t);
    dump(t, sizeof t);
    check(t[0] == 255 && t[2] == 0 && t[(31 * 32 + 31) * 4 + 2] == 255, "glGetTexImage orientation");
    glDeleteFramebuffers(1, &fbo);
    glok("render to texture");
}


// Depth texture in an FBO (a shadow map): render depth, then sample it. (A colour
// attachment too: GL 2.1 without glDrawBuffer(GL_NONE) needs one.)
static void case_depth_texture(void) {
    GLuint dt;
    glGenTextures(1, &dt);
    glBindTexture(GL_TEXTURE_2D, dt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 32, 32, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, dt, 0);
    GLuint ct = texture_rgba(32, 32, NULL, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ct, 0);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "depth texture FBO complete");
    glViewport(0, 0, 32, 32);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    GLuint p = program(kVSz, kFScolor, "pos", NULL);
    uniform4(p, "color", 1, 1, 1, 1);
    float v[12] = {-1, -1, 0, 0, -1, 0, -1, 1, 0, 0, 1, 0};  // left half at z 0 -> depth 0.5
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint pt = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(pt, "tex"), 0);
    glBindTexture(GL_TEXTURE_2D, dt);
    draw_tex_rect(0, 0, 64, 64);
    snap();
    check(near(px(8, 32)[0], 128, 1), "sampled depth 0.5 in red (%d)", px(8, 32)[0]);
    check(near(px(56, 32)[0], 255, 1), "cleared depth 1.0 (%d)", px(56, 32)[0]);
    float d[2] = {0};
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, d);
    glReadPixels(28, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, d + 1);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    check(fabsf(d[0] - 0.5f) < 0.001f && d[1] == 1.0f, "glReadPixels depth (%f, %f)", d[0], d[1]);
    // Green/blue of a sampled depth texture differ between implementations (depth texture mode).
    for (int i = 0; i < W * H; i++)
        g_px[i * 4 + 1] = g_px[i * 4 + 2] = 0;
    g_dump_len = 0;
    dump(g_px, sizeof g_px);
    glDeleteFramebuffers(1, &fbo);
    glok("depth texture");
}


// Cube map: one colour per face, looked up along each axis.
static void case_cube_map(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    static const char vs[] =
        "#version 120\n"
        "attribute vec2 pos;\n"
        "attribute vec3 dir;\n"
        "varying vec3 v_dir;\n"
        "void main() { v_dir = dir; gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char fs[] =
        "#version 120\n"
        "uniform samplerCube cube;\n"
        "varying vec3 v_dir;\n"
        "void main() { gl_FragColor = textureCube(cube, v_dir); }\n";
    GLuint p = program(vs, fs, "pos", "dir", NULL);
    glUniform1i(glGetUniformLocation(p, "cube"), 1);
    GLuint t;
    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_CUBE_MAP, t);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    static const unsigned char faces[6][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255},
                                              {255, 255, 0, 255}, {0, 255, 255, 255}, {255, 0, 255, 255}};
    for (int f = 0; f < 6; f++) {
        unsigned char img[4 * 4 * 4];
        for (int i = 0; i < 16; i++)
            memcpy(img + i * 4, faces[f], 4);
        img[0] = 255;  // one corner texel differs: orientation
        img[1] = img[2] = 255;
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
    }
    glActiveTexture(GL_TEXTURE0);
    static const float dirs[6][3] = {{1, 0.1f, 0.2f}, {-1, 0.1f, 0.2f}, {0.1f, 1, 0.2f},
                                     {0.1f, -1, 0.2f}, {0.1f, 0.2f, 1}, {0.1f, 0.2f, -1}};
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    for (int f = 0; f < 6; f++) {
        float pos[8], dir[12];
        rect(pos, f * 10, 0, f * 10 + 10, 10);
        for (int k = 0; k < 4; k++)
            memcpy(dir + k * 3, dirs[f], sizeof dirs[f]);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, dir);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    // Corner directions: which texel of +Z is the "first" one.
    static const float corners[4][3] = {{-0.9f, -0.9f, 1}, {0.9f, -0.9f, 1}, {-0.9f, 0.9f, 1}, {0.9f, 0.9f, 1}};
    for (int c = 0; c < 4; c++) {
        float pos[8], dir[12];
        rect(pos, c * 10, 20, c * 10 + 10, 30);
        for (int k = 0; k < 4; k++)
            memcpy(dir + k * 3, corners[c], sizeof corners[c]);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, dir);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    snap();
    for (int f = 0; f < 6; f++)
        check_px(f * 10 + 5, 5, faces[f][0], faces[f][1], faces[f][2], 255, "cube face");
    int whites = 0;
    for (int c = 0; c < 4; c++)
        whites += px(c * 10 + 5, 25)[0] == 255 && px(c * 10 + 5, 25)[1] == 255 && px(c * 10 + 5, 25)[2] == 255;
    check(whites == 1, "one corner of +Z is the first texel (%d)", whites);
    glok("cube map");
}

// DXT blocks: colour endpoints and indices chosen to decode exactly.
static void case_dxt(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    // 8x8 texture = 2x2 blocks: red, green, blue, white/black split.
    unsigned char bc1[4][8] = {
        {0x00, 0xF8, 0x00, 0x00, 0, 0, 0, 0},
        {0xE0, 0x07, 0x00, 0x00, 0, 0, 0, 0},
        {0x1F, 0x00, 0x00, 0x00, 0, 0, 0, 0},
        {0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x55, 0x55},  // rows 0-1 white, rows 2-3 black
    };
    GLuint t[3];
    glGenTextures(3, t);
    glBindTexture(GL_TEXTURE_2D, t[0]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 8, 8, 0, sizeof bc1, bc1);
    draw_tex_rect(0, 0, 32, 32);
    // DXT3: explicit alpha 0x8 per texel over red.
    unsigned char bc2[16] = {0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x00, 0xF8, 0x00, 0x00, 0, 0, 0, 0};
    glBindTexture(GL_TEXTURE_2D, t[1]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, 4, 4, 0, sizeof bc2, bc2);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    draw_tex_rect(32, 0, 64, 32);
    // DXT5: alpha endpoints 255/0 with index 1 (= 0) everywhere over green.
    unsigned char bc3[16] = {255, 0, 0x49, 0x92, 0x24, 0x49, 0x92, 0x24, 0xE0, 0x07, 0x00, 0x00, 0, 0, 0, 0};
    glBindTexture(GL_TEXTURE_2D, t[2]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 4, 4, 0, sizeof bc3, bc3);
    draw_tex_rect(0, 32, 32, 64);
    glDisable(GL_BLEND);
    snap();
    check_px(4, 4, 255, 0, 0, 255, "DXT1 block 0");
    check_px(20, 4, 0, 255, 0, 255, "DXT1 block 1");
    check_px(4, 20, 0, 0, 255, 255, "DXT1 block 2");
    check_px(20, 18, 255, 255, 255, 255, "DXT1 block 3 white rows");
    check_px(20, 30, 0, 0, 0, 255, "DXT1 block 3 black rows");
    check_px(40, 8, 136, 0, 0, -1, "DXT3 alpha 8/15");
    check_px(8, 40, 0, 0, 0, -1, "DXT5 alpha 0");
    static unsigned char dec[8 * 8 * 4];
    glBindTexture(GL_TEXTURE_2D, t[0]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, dec);
    dump(dec, sizeof dec);
    check(dec[0] == 255 && dec[1] == 0 && dec[3] == 255, "DXT1 glGetTexImage decodes");
    GLint comp = 0, size = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &comp);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &size);
    check(comp == 1 && size == 32, "compressed level queries (%d, %d)", comp, size);
    glok("dxt");
}

static void case_bgra(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    // 2x2 BGRA: red, green / blue, white.
    static const unsigned char bgra[] = {0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255, 255, 255, 255, 255};
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, bgra);
    draw_tex_rect(0, 0, 32, 32);
    // RGBA sub-image into the BGRA texture.
    static const unsigned char yellow[] = {255, 255, 0, 255};
    glTexSubImage2D(GL_TEXTURE_2D, 0, 1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, yellow);
    draw_tex_rect(32, 0, 64, 32);
    snap();
    check_px(8, 8, 255, 0, 0, 255, "BGRA texel 0");
    check_px(24, 8, 0, 255, 0, 255, "BGRA texel 1");
    check_px(8, 24, 0, 0, 255, 255, "BGRA texel 2");
    check_px(56, 24, 255, 255, 0, 255, "RGBA sub-image into BGRA");
    unsigned char rb[4 * 4];
    glReadPixels(6, 6, 2, 2, GL_BGRA, GL_UNSIGNED_BYTE, rb);
    dump(rb, sizeof rb);
    check(rb[0] == 0 && rb[2] == 255, "glReadPixels as BGRA");
    glok("bgra");
}

static void case_luminance(void) {
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    static const unsigned char l[] = {64}, a[] = {128}, la[] = {200, 100};
    GLuint t[3];
    glGenTextures(3, t);
    const unsigned char *data[3] = {l, a, la};
    GLenum fmt[3] = {GL_LUMINANCE, GL_ALPHA, GL_LUMINANCE_ALPHA};
    for (int i = 0; i < 3; i++) {
        glBindTexture(GL_TEXTURE_2D, t[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)fmt[i], 1, 1, 0, fmt[i], GL_UNSIGNED_BYTE, data[i]);
        draw_tex_rect(i * 16, 0, i * 16 + 16, 16);
    }
    // RGB texture: alpha reads 1.
    static const unsigned char rgb[] = {10, 20, 30};
    GLuint trgb;
    glGenTextures(1, &trgb);
    glBindTexture(GL_TEXTURE_2D, trgb);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    draw_tex_rect(48, 0, 64, 16);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    snap();
    check_px(8, 8, 64, 64, 64, 255, "GL_LUMINANCE");
    check_px(24, 8, 0, 0, 0, 128, "GL_ALPHA");
    check_px(40, 8, 200, 200, 200, 100, "GL_LUMINANCE_ALPHA");
    check_px(56, 8, 10, 20, 30, 255, "GL_RGB alpha is 1");
    glok("luminance");
}

// A sampler1D on a unit of its own, beside a 2D texture on unit 0 (the game's glass effect: a rainbow
// ramp on unit 2): glUniform1i takes it as it takes any sampler.
static void case_texture_1d(void) {
    static const char fs[] =
        "#version 120\n"
        "uniform sampler1D ramp;\n"
        "uniform sampler2D tex;\n"
        "varying vec2 v_tc;\n"
        "void main() { gl_FragColor = texture1D(ramp, v_tc.x) + texture2D(tex, v_tc) * 0.5; }\n";
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, fs, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "ramp"), 2);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    static const unsigned char base[] = {0, 0, 0, 255}, ramp[] = {255, 0, 0, 255, 0, 255, 0, 255};
    GLuint t[2];
    glGenTextures(2, t);
    glBindTexture(GL_TEXTURE_2D, t[0]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, base);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_1D, t[1]);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, ramp);
    glActiveTexture(GL_TEXTURE0);
    draw_tex_rect(0, 0, 32, 16);
    snap();
    check_px(8, 8, 255, 0, 0, 255, "sampler1D first texel");
    check_px(24, 8, 0, 255, 0, 255, "sampler1D second texel");
    glok("texture_1d");
}

static void case_mipmaps(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    // 32x32 with explicit levels of different colours.
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    static unsigned char lv[32 * 32 * 4];
    static const unsigned char cols[6][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255},
                                             {255, 255, 0, 255}, {0, 255, 255, 255}, {255, 0, 255, 255}};
    for (int l = 0, s = 32; s >= 1; l++, s /= 2) {
        for (int i = 0; i < s * s; i++)
            memcpy(lv + i * 4, cols[l], 4);
        glTexImage2D(GL_TEXTURE_2D, l, GL_RGBA, s, s, 0, GL_RGBA, GL_UNSIGNED_BYTE, lv);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    draw_tex_rect(0, 0, 32, 32);  // level 0
    draw_tex_rect(32, 0, 40, 8);  // 32 texels over 8 pixels: level 2
    draw_tex_rect(48, 0, 52, 4);  // level 3
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1);
    draw_tex_rect(56, 0, 60, 4);  // clamped to level 1
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1000);
    // glGenerateMipmap of a 2-colour checker averages to grey.
    GLuint g;
    glGenTextures(1, &g);
    glBindTexture(GL_TEXTURE_2D, g);
    static unsigned char ck[16 * 16 * 4];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            memset(ck + (y * 16 + x) * 4, ((x + y) & 1) ? 255 : 0, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, ck);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    draw_tex_rect(0, 32, 4, 36);
    GLint w2 = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 2, GL_TEXTURE_WIDTH, &w2);
    unsigned char l2[4 * 4 * 4];
    glGetTexImage(GL_TEXTURE_2D, 2, GL_RGBA, GL_UNSIGNED_BYTE, l2);
    snap();
    check_px(16, 16, 255, 0, 0, 255, "level 0");
    check_px(36, 4, 0, 0, 255, 255, "level 2");
    check_px(50, 2, 255, 255, 0, 255, "level 3");
    check_px(58, 2, 0, 255, 0, 255, "GL_TEXTURE_MAX_LEVEL 1");
    check(near(px(2, 34)[0], 128, 2), "generated mip is grey (%d)", px(2, 34)[0]);
    check(w2 == 4 && near(l2[0], 128, 2), "glGetTexLevelParameteriv / glGetTexImage of a generated level (%d, %d)",
          w2, l2[0]);
    glok("mipmaps");
}

#ifdef __linux__
// GL_TEXTURE_LOD_BIAS as the Mac game sets it, no round number, and others: between a black level and a white one, where a
// bias a little off shows. (Linux's alone for now: not tried on a Mac.)
static void case_lod_bias(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    static const struct {
        float bias;
        int grey;
    } t[] = {{0, 0}, {-0.26f, 66}, {0.37f, 94}, {-1.6f, 102}};
    static unsigned char lv[64 * 64 * 4];
    for (int i = 0; i < 4; i++) {
        GLuint tex;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        for (int l = 0, s = 64; s >= 1; l++, s /= 2) {  // black, white, black, ...
            memset(lv, l & 1 ? 255 : 0, sizeof lv);
            glTexImage2D(GL_TEXTURE_2D, l, GL_RGB, s, s, 0, GL_RGBA, GL_UNSIGNED_BYTE, lv);
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, t[i].bias);
        draw_tex_rect(i * 16, 0, i * 16 + 16, 16);  // 4 texels a pixel: level 2 and the bias
    }
    snap();
    for (int i = 0; i < 4; i++)
        check_px(i * 16 + 8, 8, t[i].grey, t[i].grey, t[i].grey, 255, "LOD bias");
    glok("lod bias");
}
#endif

#ifdef __linux__
// A shader that is no GLSL. A renderer may find out after the link has said yes (Vulkan's and Metal's do): the program then
// draws nothing, says so afterwards, and leaves the next one alone. (Linux's alone for now, as above.)
static void case_bad_shader(void) {
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint good = program(kVS, kFScolor, "pos", NULL);
    uniform4(good, "color", 0, 0, 1, 1);
    static const char *const fs = "#version 120\nvoid main() { gl_FragColor = no_such_thing; }\n";
    GLuint bad = glCreateProgram(), v = shader(GL_VERTEX_SHADER, kVS), f = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(f, 1, &fs, NULL);
    glCompileShader(f);
    glAttachShader(bad, v);
    glAttachShader(bad, f);
    glBindAttribLocation(bad, 0, "pos");
    glLinkProgram(bad);
    glUseProgram(bad);  // (OpenGL refuses, and the good one stays: it draws the background)
    draw_rect(0, 0, 32, 64);
    GLint linked = 1;
    glGetProgramiv(bad, GL_LINK_STATUS, &linked);
    check(!linked, "a shader that is no GLSL: the program says so after its first draw");
    while (glGetError())
        ;
    glUseProgram(good);
    uniform4(good, "color", 0, 1, 0, 1);
    draw_rect(32, 0, 64, 64);
    snap();
    check_px(16, 32, 0, 0, 255, 255, "it draws nothing");
    check_px(48, 32, 0, 255, 0, 255, "the next program draws");
    glok("bad shader");
}
#endif

#ifdef __linux__
// Depth and stencil of a renderbuffer, read back in the frame that clears and draws them, and in later ones that add to them.
// (A renderer may keep them in a form nobody can read until somebody asks. Linux's alone for now, as above.)
static void case_depth_read(void) {
    GLuint color, ds;
    make_fbo(&color, &ds, W, H);
    GLuint p = program(kVSz, kFScolor, "pos", NULL);
    uniform4(p, "color", 0, 1, 0, 1);
    glClearColor(0, 0, 0, 1);
    glClearDepth(0.75);
    glClearStencil(7);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    static const float z[3] = {-0.5f, 0.0f, 0.25f};
    for (int i = 0; i < 3; i++) {
        float r[8], v[12], d[4] = {0};
        unsigned char st = 0;
        rect(r, i * 16, 0, i * 16 + 16, 64);
        for (int k = 0; k < 4; k++) {
            v[k * 3] = r[k * 2];
            v[k * 3 + 1] = r[k * 2 + 1];
            v[k * 3 + 2] = z[i];
        }
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, v);
        glEnableVertexAttribArray(0);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        for (int k = 0; k < 4; k++)
            glReadPixels(k * 16 + 8, 8, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, d + k);
        glReadPixels(60, 60, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &st);
        for (int k = 0; k < 4; k++) {
            float want = k <= i ? z[k] * 0.5f + 0.5f : 0.75f;
            check(fabsf(d[k] - want) < 0.001f, "frame %d, depth %d: %.3f, not %.3f", i, k, want, d[k]);
        }
        check(st == 7, "frame %d, stencil: 7, not %d", i, st);
        glFlush();
    }
    glDisable(GL_DEPTH_TEST);
    snap();
    check_px(40, 32, 0, 255, 0, 255, "drawn");
    check_px(56, 32, 0, 0, 0, 255, "not drawn");
    glok("depth read");
}
#endif

#ifdef __linux__
// What a renderer may spare itself, as a chip that draws in tiles wants it told (the Vulkan core: vk_rules.c). Each of these
// comes out wrong where it spares too much. (Linux's alone for now, as above.)
static GLuint small_fbo(GLuint *tex) {  // 16 x 16, colour alone, left bound
    GLuint f;
    *tex = texture_rgba(16, 16, NULL, GL_NEAREST);
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
    return f;
}

static void color_of(GLuint p, float r, float g, float b, float a) {
    glUseProgram(p);
    uniform4(p, "color", r, g, b, a);
}

static void strip(float l, float b, float r, float t) {  // attribute 0
    const float v[8] = {l, b, r, b, l, t, r, t};
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// A second pass over pictures that have something in them: some of its draws cover everything, and others only look like it
static void case_covering(void) {
    enum { N = 16 };
    static const char vsm[] = "#version 120\nuniform vec4 m[5];\nuniform vec4 fix;\nattribute vec4 p;\nvoid main() {\n"
                              "  const vec4 k1 = vec4(1.0, -1.0, 0.0, 5e-1);  // half\n"
                              "  vec4 o0 = vec4(0.0, 0.0, 0.0, 1.0);\n  vec4 r[2];\n"
                              "  o0.x = (vec4(dot(p, m[1]))).x;\n  o0.y = (vec4(dot(p, m[int(2.0)]))).y;\n"
                              "  r[1] = (p).zzzz * m[3] + (-k1.zzzz);\n  o0.z = r[1].z;\n"
                              "  gl_Position = o0;\n  gl_Position.x = o0.x + fix.x * o0.w;\n"
                              "  gl_Position.y = fix.y * o0.w - o0.y / k1.x;\n}\n",
                      fsd[] = "#version 120\nuniform vec4 color;\nvoid main() {\n"
                              "  if (gl_FragCoord.x < 8.0) discard;\n  gl_FragColor = color;\n}\n";
    GLuint tex[N], fbo[N];
    GLuint plain = program(kVS, kFScolor, "pos", NULL), leaves = program(kVS, fsd, "pos", NULL),
           moved = program(vsm, kFScolor, "p", NULL), show = program(kVStex, kFStex, "pos", "tc", NULL);
    glGenBuffers(1, &g_vbo);
    glEnableVertexAttribArray(0);
    glViewport(0, 0, 16, 16);
    for (int i = 0; i < N; i++) {
        fbo[i] = small_fbo(&tex[i]);
        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        color_of(plain, 1, 0, 0, 1);
        strip(0.75f, -1, 1, 1);  // the last two columns
    }
    for (int i = 0; i < N; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        GLuint p = i == 9 ? leaves : i == 12 || i == 13 ? moved : plain;
        color_of(p, 0, 1, 0, 0.25f);
        const float one = i == 13 ? 0.5f : 1;  // (of x alone, after a draw with the same program that covers all)
        if (p == moved) {
            const float m[20] = {9, 9, 9, 9, one, 0, 0, -0.125f, 0, 1, 0, 0.125f, 0, 0, 1, 0, 9, 9, 9, 9};
            glUniform4fv(glGetUniformLocation(p, "m"), 5, m);
            uniform4(p, "fix", 0.125f, 0.125f, 2, -1);
        }
        static const float tri[12] = {-1, -1, 1, 1, 1, -1, 1, 1, -1, -1, -1, 1}, half[12] = {-1, -1, 1, 1, 1, -1, 1, -1, -1, -1, 1, 1},
                           fan[8] = {-1, -1, 1, -1, 1, 1, -1, 1}, large[6] = {-1, -1, 3, -1, -1, 3};
        const float *v = i == 1 ? tri : i == 2 ? fan : i == 3 ? large : i == 14 ? half : NULL;
        if (i == 5) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, 0, 16, 15);
        }
        if (i == 6)
            glColorMask(GL_TRUE, GL_TRUE, GL_FALSE, GL_TRUE);
        if (i == 7) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
        }
        if (i == 8) {
            glEnable(GL_ALPHA_TEST);
            glAlphaFunc(GL_GREATER, 0.5f);
        }
        if (i == 10 || i == 11) {
            glEnable(GL_CULL_FACE);
            glCullFace(i == 10 ? GL_FRONT : GL_BACK);  // (a strip from the left is counter-clockwise: the front)
        }
        if (v) {
            glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
            glBufferData(GL_ARRAY_BUFFER, 48, v == tri || v == half ? v : NULL, GL_STREAM_DRAW);
            if (v == fan || v == large)
                glBufferSubData(GL_ARRAY_BUFFER, 0, v == fan ? sizeof fan : sizeof large, v);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
            glDrawArrays(v == fan ? GL_TRIANGLE_FAN : GL_TRIANGLES, 0, v == fan ? 4 : v == large ? 3 : 6);
        } else if (i == 15) {  // behind everything
            GLuint far = program(kVSz, kFScolor, "pos", NULL);
            const float z[12] = {-1, -1, 2, 1, -1, 2, -1, 1, 2, 1, 1, 2};
            color_of(far, 0, 1, 0, 1);
            glBufferData(GL_ARRAY_BUFFER, sizeof z, z, GL_STREAM_DRAW);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        } else {
            strip(-1, -1, i == 4 ? 0.875f : 1, 1);
        }
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_ALPHA_TEST);
        glDisable(GL_CULL_FACE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(show);
    glUniform1i(glGetUniformLocation(show, "tex"), 0);
    for (int i = 0; i < N; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        draw_tex_rect(i % 4 * 16, i / 4 * 16, i % 4 * 16 + 16, i / 4 * 16 + 16);
    }
    snap();
    for (int i = 0; i < N; i++) {
        static const char *const what[N] = {"a strip", "two triangles", "a fan", "one large triangle", "a column short", "a scissor",
                                            "a colour left out", "blended", "the alpha test", "discard", "the front culled",
                                            "the back culled", "constants that don't halve it", "constants that do",
                                            "one triangle twice", "too far away"};
        // (the pixels at the left, in the last column, and in it at the top)
        const int x = i % 4 * 16, y = i / 4 * 16;
        const int all = i <= 3 || i == 11 || i == 12, none = i == 8 || i == 10 || i == 15;
        if (all || none) {
            check_px(x + 2, y + 8, 0, all * 255, none * 255, all ? 64 : 255, what[i]);
            check_px(x + 15, y + 15, none * 255, all * 255, 0, all ? 64 : 255, what[i]);
        }
        if (i == 4)
            check_px(x + 15, y + 8, 255, 0, 0, 255, what[i]);
        if (i == 5)
            check_px(x + 2, y + 15, 0, 0, 255, 255, what[i]);
        if (i == 6)
            check_px(x + 2, y + 8, 0, 255, 255, 64, what[i]);
        if (i == 7)
            check_px(x + 2, y + 8, 0, 255, 255, 255, what[i]);
        if (i == 9)
            check_px(x + 2, y + 8, 0, 0, 255, 255, what[i]);
        if (i == 13)
            check_px(x + 1, y + 1, 0, 0, 255, 255, what[i]);
        if (i == 14)
            check_px(x + 1, y + 12, 0, 0, 255, 255, what[i]);
    }
    // One whose vertex shader has got another text since it was linked, by which it would cover all: it draws as it was
    static const char *const twice = "#version 120\nattribute vec2 pos;\nvoid main() { gl_Position = vec4(pos * 2.0, 0.0, 1.0); }\n";
    GLuint old = glCreateProgram(), vs = shader(GL_VERTEX_SHADER, kVS), t, f = small_fbo(&t);
    glAttachShader(old, vs);
    glAttachShader(old, shader(GL_FRAGMENT_SHADER, kFScolor));
    glBindAttribLocation(old, 0, "pos");
    glLinkProgram(old);
    glShaderSource(vs, 1, &twice, NULL);
    glViewport(0, 0, 16, 16);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    color_of(old, 0, 1, 0, 1);
    glDisableVertexAttribArray(1);
    strip(-1, -1, 0.5f, 1);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    glUseProgram(show);
    glBindTexture(GL_TEXTURE_2D, t);
    draw_tex_rect(0, 0, 64, 64);
    snap();
    check_px(8, 32, 0, 255, 0, 255, "drawn by the text it was linked from");
    check_px(56, 32, 0, 0, 255, 255, "what was there");
    glDeleteFramebuffers(1, &f);
    glDeleteTextures(1, &t);
    glDeleteFramebuffers(N, fbo);
    glDeleteTextures(N, tex);
    glok("covering");
}

static void draw_rect_z(int x0, int y0, int x1, int y1, float z) {
    float r[8], v[12];
    rect(r, x0, y0, x1, y1);
    for (int k = 0; k < 4; k++) {
        v[k * 3] = r[k * 2];
        v[k * 3 + 1] = r[k * 2 + 1];
        v[k * 3 + 2] = z;
    }
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// Passes that go back and forth between targets in one frame, as the games' do: a clear long before the draws it is for,
// depth that some of the passes leave alone, a clear in the middle of one. And then frames that keep something from one
// to the next, after many that didn't.
static void case_frame_rules(void) {
    GLuint ca, da, cb, tex;
    glGenBuffers(1, &g_vbo);
    glEnableVertexAttribArray(0);
    GLuint a = make_fbo(&ca, &da, W, H), b = small_fbo(&cb), other = small_fbo(&tex);
    GLuint p = program(kVSz, kFScolor, "pos", NULL), show = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(show, "tex"), 0);
    glDepthFunc(GL_LESS);
    // (1) clears alone, with other targets between: they count where something is drawn next, and for who only looks
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glClearColor(1, 0, 0, 1);
    glClearDepth(0.75);
    glClearStencil(3);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, b);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, other);  // (cleared twice, and drawn into in between: only the last is seen)
    glViewport(0, 0, 16, 16);
    glClear(GL_COLOR_BUFFER_BIT);
    color_of(p, 1, 1, 1, 1);
    draw_rect_z(0, 0, 64, 32, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glViewport(0, 0, W, H);
    glEnable(GL_DEPTH_TEST);
    color_of(p, 0, 1, 0, 1);
    draw_rect_z(0, 0, 16, 16, 0.25f);  // depth 0.625: in front of the clear
    draw_rect_z(16, 0, 32, 16, 0.75f);  // 0.875: behind it
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, other);
    glClearColor(0, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // (2) a pass that leaves the depth alone, then one that goes by it, and by the stencil of the clear
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glUseProgram(show);
    glBindTexture(GL_TEXTURE_2D, cb);
    draw_tex_rect(32, 0, 48, 16);
    glBindTexture(GL_TEXTURE_2D, tex);
    glBindFramebuffer(GL_FRAMEBUFFER, b);  // (nothing of it: the next pass is the same one still)
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    draw_tex_rect(48, 0, 64, 16);
    glBindFramebuffer(GL_FRAMEBUFFER, other);
    color_of(p, 1, 1, 1, 1);
    draw_rect_z(0, 0, 8, 8, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_EQUAL, 3, 0xFF);
    color_of(p, 1, 1, 0, 1);
    draw_rect_z(0, 8, 32, 24, 0.375f);  // 0.6875: behind (1)'s first, in front of the clear
    glDisable(GL_STENCIL_TEST);
    // (3) the depth cleared in the middle of a pass, after draws without it, and once more after draws with it
    glBindFramebuffer(GL_FRAMEBUFFER, other);
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glDisable(GL_DEPTH_TEST);
    color_of(p, 0, 0, 1, 1);
    draw_rect_z(0, 32, 64, 48, 0);
    glEnable(GL_DEPTH_TEST);
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);
    color_of(p, 1, 0, 1, 1);
    draw_rect_z(0, 32, 16, 48, -0.25f);  // 0.375
    draw_rect_z(16, 32, 32, 48, 0.25f);  // 0.625
    glClearDepth(1);
    glClear(GL_DEPTH_BUFFER_BIT);
    draw_rect_z(32, 32, 48, 48, 0.25f);
    snap();
    check_px(8, 4, 0, 255, 0, 255, "drawn in front of a clear long before");
    check_px(24, 4, 255, 0, 0, 255, "behind it");
    check_px(40, 8, 0, 0, 255, 255, "a target that was only cleared");
    check_px(56, 8, 0, 255, 255, 255, "a second clear over what was drawn");
    check_px(8, 12, 0, 255, 0, 255, "the depth of two passes before");
    check_px(24, 20, 255, 255, 0, 255, "and of its clear, with the stencil's");
    check_px(8, 40, 255, 0, 255, 255, "depth cleared in the middle of a pass");
    check_px(24, 40, 0, 0, 255, 255, "behind that clear");
    check_px(40, 40, 255, 0, 255, 255, "and cleared again");
    check_px(60, 60, 255, 0, 0, 255, "the first clear");
    // (4) seventy frames that begin with a clear, then frames that go on with the depth of the last. What the first of those
    // has isn't looked at: a renderer may have guessed that nobody would need it. The next ones have to be right.
    for (int i = 0; i < 74; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, a);
        if (i < 70 || i == 72) {
            glClearDepth(1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            color_of(p, 0, 1, 0, 1);
            draw_rect_z(0, 0, 32, 32, 0);
        } else {
            color_of(p, 1, 0, 0, 1);
            draw_rect_z(0, 0, 64, 64, 0.5f);
        }
        rs_gfx_present(rs_gfx_current());
    }
    snap();
    check_px(8, 8, 0, 255, 0, 255, "the depth of the frame before");
    check_px(48, 48, 255, 0, 0, 255, "nothing of it there");
    // (5) the same colours over many frames, never cleared
    for (int i = 0; i < 80; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, b);
        glViewport(0, 0, 16, 16);
        glDisable(GL_DEPTH_TEST);
        color_of(p, 1, 1, 0, 1);
        draw_rect_z(0, 0, 8, 64, 0);
        rs_gfx_present(rs_gfx_current());
    }
    glViewport(0, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glUseProgram(show);
    glBindTexture(GL_TEXTURE_2D, cb);
    draw_tex_rect(0, 0, 64, 64);
    snap();
    check_px(4, 32, 255, 255, 0, 255, "drawn over and over");
    check_px(40, 32, 0, 0, 255, 255, "kept for 80 frames");
    // (6) two passes on one target with a copy of it between them: the second draw's own half shows what the first left
    glBindFramebuffer(GL_FRAMEBUFFER, b);
    glViewport(0, 0, 16, 16);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    color_of(p, 1, 0, 0, 1);
    glDisableVertexAttribArray(1);
    draw_rect_z(0, 0, 32, 64, 0);
    glUseProgram(show);
    draw_tex_rect(32, 0, 64, 64);
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glViewport(0, 0, W, H);
    draw_tex_rect(0, 0, 64, 64);
    snap();
    check_px(8, 32, 255, 0, 0, 255, "the first draw's half");
    check_px(40, 32, 255, 0, 0, 255, "a picture of it in the other half");
    check_px(56, 32, 0, 0, 255, 255, "and of the clear");
    // (7) the depth cleared alone, later the colours alone, and only then a draw that goes by both
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    glDisableVertexAttribArray(1);
    glEnable(GL_DEPTH_TEST);
    glClearDepth(0.25);
    glClear(GL_DEPTH_BUFFER_BIT);
    color_of(p, 1, 1, 1, 1);
    draw_rect_z(0, 0, 8, 8, -1);
    glBindFramebuffer(GL_FRAMEBUFFER, other);
    for (int i = 0; i < 2; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, a);
        glClearDepth(0.625);
        glClearColor(0, 0, 1, 1);
        glClear(i ? GL_COLOR_BUFFER_BIT : GL_DEPTH_BUFFER_BIT);
        glBindFramebuffer(GL_FRAMEBUFFER, other);
        draw_rect_z(0, 0, 8, 8, -1);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, a);
    color_of(p, 0, 1, 0, 1);
    draw_rect_z(0, 0, 32, 64, 0);
    draw_rect_z(32, 0, 64, 64, 0.5f);  // 0.75
    snap();
    check_px(8, 32, 0, 255, 0, 255, "in front of a depth cleared two passes before");
    check_px(48, 32, 0, 0, 255, 255, "behind it, and the colours cleared one pass before");
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &a);
    glDeleteFramebuffers(1, &b);
    glDeleteFramebuffers(1, &other);
    glDeleteRenderbuffers(1, &da);
    glDeleteTextures(1, &ca);
    glDeleteTextures(1, &cb);
    glDeleteTextures(1, &tex);
    glok("frame rules");
}

// Between two passes on one target a pass whose only draw is left out (a mod hides it by its texture: rs_render.h): the two
// can't become one that takes the first's and the second's textures for neighbours. The Vulkan core's validation layer
// speaks where they do, as the last texture is then drawn with before it is ready to be.
struct rs_tex_rule *rs_render_match(int w, int h, uint64_t hash);
int rs_render_hide(struct rs_tex_rule *rule, int on);
uint64_t rs_render_hash(const void *data, size_t bytes);

static void case_draw_left_out(void) {
    enum { S = 24 };
    static const char fs[] = "#version 120\nuniform sampler2D tex;\nuniform sampler2D also;\nvarying vec2 v_tc;\n"
                             "void main() { gl_FragColor = texture2D(tex, v_tc) * 0.5 + texture2D(also, v_tc) * 0.5; }\n";
    static const unsigned char of[4][4] = {{255, 0, 0, 255}, {0, 0, 255, 255}, {0, 255, 0, 255}, {251, 7, 13, 255}};
    unsigned char px[S * S * 4];
    GLuint t[4], cb;
    struct rs_tex_rule *rule = NULL;
    for (int k = 3; k >= 0; k--) {
        for (int i = 0; i < S * S * 4; i++)
            px[i] = of[k][i & 3];
        if (k == 3 && (rule = rs_render_match(S, S, rs_render_hash(px, sizeof px))))  // (before its texture is there)
            check(!rs_render_hide(rule, 1), "the last texture is hidden");
        t[k] = texture_rgba(S, S, px, GL_NEAREST);
    }
    GLuint p = program(kVStex, fs, "pos", "tc", NULL), other = small_fbo(&cb);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    glUniform1i(glGetUniformLocation(p, "also"), 1);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    for (int k = 0; k < 3; k++) {
        glBindFramebuffer(GL_FRAMEBUFFER, k == 1 ? other : 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, k == 1 ? t[3] : t[k]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, t[k]);
        draw_tex_rect(k == 2 ? 32 : 0, 0, k == 2 ? 64 : 32, 64);
    }
    snap();
    check_px(16, 32, 255, 0, 0, 255, "the pass before it");
    check_px(48, 32, 0, 255, 0, 255, "the pass after it");
    if (rule)
        rs_render_hide(rule, 0);
    glok("a draw left out");
}
#endif

static void case_alpha_test(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVScol, kFSvcol, "pos", "col", NULL);
    (void)p;
    // Alpha ramps 0..1 from left to right in four bands, each with another test.
    float v[8];
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    static const unsigned char c[16] = {255, 255, 255, 0, 255, 255, 255, 255, 255, 255, 255, 0, 255, 255, 255, 255};
    glEnable(GL_ALPHA_TEST);
    struct {
        GLenum f;
        float ref;
    } t[] = {{GL_GREATER, 0.5f}, {GL_LESS, 0.25f}, {GL_EQUAL, 1.0f}, {GL_ALWAYS, 0}};
    for (int i = 0; i < 4; i++) {
        rect(v, 0, i * 16, 64, i * 16 + 16);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, v);
        glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, c);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glAlphaFunc(t[i].f, t[i].ref);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    GLint f = 0;
    glGetIntegerv(GL_ALPHA_TEST_FUNC, &f);
    check(f == GL_ALWAYS && glIsEnabled(GL_ALPHA_TEST), "GL_ALPHA_TEST_FUNC reads back");
    glDisable(GL_ALPHA_TEST);
    snap();
    check_px(8, 8, 0, 0, 0, 255, "GREATER 0.5 rejects the left");
    check_px(56, 8, 255, 255, 255, -1, "GREATER 0.5 keeps the right");
    check_px(4, 24, 255, 255, 255, -1, "LESS 0.25 keeps the left");
    check_px(56, 24, 0, 0, 0, 255, "LESS 0.25 rejects the right");
    check_px(30, 40, 0, 0, 0, 255, "EQUAL 1 rejects the middle");
    check_px(30, 56, 255, 255, 255, -1, "ALWAYS");
    glok("alpha test");
}

static void case_polygon_mode(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    uniform4(p, "color", 1, 1, 1, 1);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    draw_rect(8, 8, 56, 56);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    GLint m[2] = {0};
    glGetIntegerv(GL_POLYGON_MODE, m);
    check(m[0] == GL_FILL, "GL_POLYGON_MODE");
    snap();
    // Line rasterisation differs between implementations: interior empty, some edge pixels lit.
    int lit = 0;
    for (int i = 0; i < W * H; i++)
        lit += g_px[i * 4] > 128;
    check(px(32, 20)[0] == 0 && px(20, 40)[0] == 0, "wireframe interior empty");
    check(lit > 100 && lit < 600, "wireframe edges drawn (%d pixels)", lit);
    g_dump_len = 0;  // not compared pixel for pixel
    dump_int(lit > 100 && lit < 600);
    glok("polygon mode");
}

// Several draws in one frame from one buffer rewritten in between: each draw
// must see its own data (renaming of in-flight buffers).
static void case_subdata_in_flight(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    program(kVScol, kFSvcol, "pos", "col", NULL);
    struct V {
        float x, y;
        unsigned char c[4];
    } v[4];
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v * 2, NULL, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(struct V), 0);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(struct V), (void *)8);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    for (int i = 0; i < 16; i++) {
        float r[8];
        rect(r, (i % 4) * 16, (i / 4) * 16, (i % 4) * 16 + 16, (i / 4) * 16 + 16);
        for (int k = 0; k < 4; k++) {
            v[k].x = r[k * 2];
            v[k].y = r[k * 2 + 1];
            v[k].c[0] = (unsigned char)(i * 16);
            v[k].c[1] = (unsigned char)(255 - i * 16);
            v[k].c[2] = (unsigned char)(i & 1 ? 255 : 0);
            v[k].c[3] = 255;
        }
        if (i % 3 == 2)
            glBufferData(GL_ARRAY_BUFFER, sizeof v * 2, NULL, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, (i & 1) * (GLintptr)sizeof v, sizeof v, v);
        glDrawArrays(GL_TRIANGLE_STRIP, (i & 1) * 4, 4);
    }
    snap();
    int bad = 0;
    for (int i = 0; i < 16; i++) {
        const unsigned char *q = px((i % 4) * 16 + 8, (i / 4) * 16 + 8);
        if (q[0] != i * 16 || q[1] != 255 - i * 16 || q[2] != (i & 1 ? 255 : 0))
            bad++;
    }
    check(!bad, "16 draws see 16 versions of the buffer (%d wrong)", bad);
    glDeleteBuffers(1, &vbo);
    glok("subdata in flight");
}

static void case_map_buffer(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, 32, NULL, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    for (int i = 0; i < 2; i++) {
        float *m = glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY);
        check(m != NULL, "glMapBuffer");
        if (m)
            rect(m, i * 32, 0, i * 32 + 32, 32);
        check(glUnmapBuffer(GL_ARRAY_BUFFER) == GL_TRUE, "glUnmapBuffer");
        uniform4(p, "color", i ? 0.0f : 1.0f, i ? 1.0f : 0.0f, 0, 1);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    // Read back through a read-only map.
    const float *r = glMapBuffer(GL_ARRAY_BUFFER, GL_READ_ONLY);
    float expect[8];
    rect(expect, 32, 0, 64, 32);
    check(r && !memcmp(r, expect, sizeof expect), "read-only map sees the data");
    glUnmapBuffer(GL_ARRAY_BUFFER);
    snap();
    check_px(16, 16, 255, 0, 0, 255, "first mapped draw");
    check_px(48, 16, 0, 255, 0, 255, "second mapped draw");
    glok("map buffer");
}

static void case_readback_orientation(void) {
    // Four coloured quadrants, read back whole, as a sub-rectangle, with pack
    // alignment / row length / skip, and partly outside the framebuffer.
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    float c[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    for (int i = 0; i < 4; i++) {
        uniform4(p, "color", c[i][0], c[i][1], c[i][2], 1);
        draw_rect((i & 1) * 32, (i / 2) * 32, (i & 1) * 32 + 32, (i / 2) * 32 + 32);
    }
    snap();
    check_px(0, 0, 255, 0, 0, 255, "row 0 is the bottom");
    check_px(63, 63, 255, 255, 255, 255, "top-right");
    unsigned char sub[3 * 5 * 3 + 16];
    memset(sub, 0xEE, sizeof sub);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(30, 30, 5, 3, GL_RGB, GL_UNSIGNED_BYTE, sub);
    dump(sub, sizeof sub);
    check(sub[0] == 255 && sub[1] == 0 && sub[3 * 4 + 1] == 255 && sub[(2 * 5) * 3 + 2] == 255,
          "GL_RGB sub-rectangle");
    unsigned char rl[10 * 4 * 4];
    memset(rl, 0, sizeof rl);
    glPixelStorei(GL_PACK_ROW_LENGTH, 10);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 2);
    glPixelStorei(GL_PACK_SKIP_ROWS, 1);
    glReadPixels(31, 31, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, rl);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    dump(rl, sizeof rl);
    check(rl[(10 + 2) * 4] == 255 && rl[(10 + 3) * 4 + 1] == 255 && rl[(20 + 2) * 4 + 2] == 255,
          "pack row length / skip");
    unsigned char edge[4 * 4 * 4];
    memset(edge, 0x77, sizeof edge);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(62, 62, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, edge);
    check(edge[0] == 255 && edge[3 * 4] == 0x77, "partly outside: inside pixels read, outside untouched");
    float f[4];
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, f);
    check(f[0] == 1.0f && f[1] == 0.0f, "GL_FLOAT read");
    glok("readback");
}

static void case_tex_subimage(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    static unsigned char d[4 * 4 * 4];
    memset(d, 0, sizeof d);
    GLuint t = texture_rgba(4, 4, d, GL_NEAREST);
    // Update between draws in the same frame: each draw sees its version.
    for (int i = 0; i < 4; i++) {
        unsigned char c[4] = {(unsigned char)(i * 80), 255, (unsigned char)(255 - i * 80), 255};
        unsigned char px4[2 * 2 * 4];
        for (int k = 0; k < 4; k++)
            memcpy(px4 + k * 4, c, 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, (i & 1) * 2, (i / 2) * 2, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, px4);
        draw_tex_rect(i * 16, 0, i * 16 + 16, 16);
    }
    snap();
    check_px(4, 4, 0, 255, 255, 255, "draw 0 sees update 0");
    check_px(16 + 12, 4, 80, 255, 175, 255, "draw 1 sees update 1");
    check_px(16 * 3 + 12, 12, 240, 255, 15, 255, "draw 3 sees all updates");
    check_px(12, 12, 0, 0, 0, 0, "draw 0 doesn't see later updates");
    glDeleteTextures(1, &t);
    glok("tex subimage");
}

static void case_unpack_alignment(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    // 3x2 RGB with 4-byte row alignment (rows of 9 bytes padded to 12).
    static const unsigned char rgb4[] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 0xAA, 0xAA, 0xAA,
                                         255, 255, 0, 0, 255, 255, 255, 0, 255, 0xAA, 0xAA, 0xAA};
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 3, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb4);
    draw_tex_rect(0, 0, 24, 16);
    // Row length + skip: a 2x2 window of a 4x4 RGBA image at (1, 2).
    static unsigned char big[4 * 4 * 4];
    for (int i = 0; i < 16; i++) {
        big[i * 4] = (unsigned char)(i * 16);
        big[i * 4 + 1] = 0;
        big[i * 4 + 2] = 0;
        big[i * 4 + 3] = 255;
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 4);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 2);
    GLuint t2;
    glGenTextures(1, &t2);
    glBindTexture(GL_TEXTURE_2D, t2);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, big);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    draw_tex_rect(32, 0, 48, 16);
    // 565 packed.
    static const unsigned short p565[] = {0xF800, 0x07E0, 0x001F, 0xFFFF};
    GLuint t3;
    glGenTextures(1, &t3);
    glBindTexture(GL_TEXTURE_2D, t3);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 2, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, p565);
    draw_tex_rect(0, 32, 16, 48);
    snap();
    check_px(4, 4, 255, 0, 0, 255, "RGB row 0 texel 0");
    check_px(20, 4, 0, 0, 255, 255, "RGB row 0 texel 2");
    check_px(4, 12, 255, 255, 0, 255, "RGB row 1 after padding");
    check_px(36, 4, 9 * 16, 0, 0, 255, "skip rows/pixels texel (1,2)");
    check_px(44, 12, 14 * 16, 0, 0, 255, "row length texel (2,3)");
    check_px(4, 36, 255, 0, 0, 255, "565 red");
    check_px(12, 44, 255, 255, 255, 255, "565 white");
    glok("unpack");
}

static void case_uniforms(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    static const char vs[] =
        "#version 120\n"
        "attribute vec2 pos;\n"
        "uniform mat4 m;\n"
        "uniform vec4 off[3];\n"
        "void main() { gl_Position = m * vec4(pos, 0.0, 1.0) + off[1]; }\n";
    static const char fs[] =
        "#version 120\n"
        "uniform vec3 c3;\n"
        "uniform float f[2];\n"
        "uniform int sel;\n"
        "uniform bool flag;\n"
        "uniform vec2 c2;\n"
        "uniform sampler2D tex[2];\n"
        "void main() {\n"
        "  vec4 t = sel == 1 ? texture2D(tex[1], vec2(0.5)) : texture2D(tex[0], vec2(0.5));\n"
        "  gl_FragColor = vec4(c3 * f[1] + vec3(c2, 0.0), 1.0) * (flag ? 1.0 : 0.0) + t;\n"
        "}\n";
    GLuint p = program(vs, fs, "pos", NULL);
    // m translates x by +0.5 (row-major, uploaded transposed); off[1] moves y by +0.25.
    static const GLfloat m[16] = {1, 0, 0, 0.5f, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    glUniformMatrix4fv(glGetUniformLocation(p, "m"), 1, GL_TRUE, m);
    GLint loff = glGetUniformLocation(p, "off[1]");
    check(loff >= 0 && loff == glGetUniformLocation(p, "off") + 1, "array element location");
    glUniform4f(loff, 0, 0.25f, 0, 0);
    glUniform3f(glGetUniformLocation(p, "c3"), 1, 0.5f, 0);
    glUniform1fv(glGetUniformLocation(p, "f"), 2, (const GLfloat[]){0, 0.5f});
    glUniform1i(glGetUniformLocation(p, "sel"), 1);
    glUniform1i(glGetUniformLocation(p, "flag"), 1);
    glUniform2fv(glGetUniformLocation(p, "c2"), 1, (const GLfloat[]){0, 0.25f});
    GLint tl = glGetUniformLocation(p, "tex");
    glUniform1iv(tl, 2, (const GLint[]){2, 3});
    static const unsigned char blue[4] = {0, 0, 128, 0}, red[4] = {255, 0, 0, 0};
    glActiveTexture(GL_TEXTURE2);
    texture_rgba(1, 1, red, GL_NEAREST);
    glActiveTexture(GL_TEXTURE3);
    texture_rgba(1, 1, blue, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);
    draw_rect(0, 0, 16, 16);  // lands at x 16..32, y 8..24
    GLfloat back[4] = {0};
    glGetUniformfv(p, loff, back);
    check(back[1] == 0.25f, "glGetUniformfv");
    // A second program with its own values; switch back and forth.
    GLuint p2 = program(kVS, kFScolor, "pos", NULL);
    uniform4(p2, "color", 0, 1, 0, 1);
    draw_rect(48, 48, 64, 64);
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "sel"), 0);  // tex[0] = unit 2 = red
    draw_rect(-16, 32, 0, 48);                        // lands at x 0..16, y 40..56
    snap();
    check_px(24, 16, 128, 128, 128, 255, "uniform types");
    check_px(8, 48, 255, 128, 0, 255, "sampler array element 0");
    check_px(56, 56, 0, 255, 0, 255, "second program");
    check_px(8, 8, 0, 0, 0, 255, "matrix moved the quad");
    glok("uniforms");
}

// glBindAttribLocation after link: no effect until the next link, which uses it (attribute 15:
// the highest vertex buffer index).
static void case_rebind_attrib(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVScol, kFSvcol, "pos", "col", NULL);  // col at 1
    float v[8];
    rect(v, 0, 0, W, H);
    static const unsigned char red[16] = {255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255};
    static const unsigned char green[16] = {0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255};
    GLuint b[3];
    glGenBuffers(3, b);
    glBindBuffer(GL_ARRAY_BUFFER, b[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glBindBuffer(GL_ARRAY_BUFFER, b[1]);
    glBufferData(GL_ARRAY_BUFFER, sizeof red, red, GL_STATIC_DRAW);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
    glBindBuffer(GL_ARRAY_BUFFER, b[2]);
    glBufferData(GL_ARRAY_BUFFER, sizeof green, green, GL_STATIC_DRAW);
    glVertexAttribPointer(15, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(15);
    glViewport(0, 0, W / 2, H);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);  // left half: col from 1 (red)
    glBindAttribLocation(p, 15, "col");
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);  // not linked yet: still red
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    check(ok, "relink");
    glUseProgram(p);
    glViewport(W / 2, 0, W / 2, H);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);  // right half: col from 15, the last one (green)
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(15);
    glViewport(0, 0, W, H);
    snap();
    check_px(W / 4, H / 2, 255, 0, 0, 255, "binding before the relink");
    check_px(3 * W / 4, H / 2, 0, 255, 0, 255, "binding after the relink");
    glok("rebind_attrib");
}

static void case_queries(void) {
    // State round trips; the values go into the dump and must match GL.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO);
    glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
    glDepthFunc(GL_GEQUAL);
    glDepthMask(GL_FALSE);
    glStencilFuncSeparate(GL_BACK, GL_NOTEQUAL, 3, 0x0F);
    glStencilOp(GL_INCR_WRAP, GL_DECR, GL_INVERT);
    glStencilMask(0x33);
    glCullFace(GL_FRONT);
    glFrontFace(GL_CW);
    glEnable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glViewport(1, 2, 30, 40);
    glScissor(3, 4, 5, 6);
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
    glClearColor(0.25f, 0.5f, 0.75f, 1);
    glClearDepth(0.5);
    glClearStencil(7);
    glActiveTexture(GL_TEXTURE3);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glAlphaFunc(GL_LEQUAL, 0.5f);
    static const GLenum q[] = {
        GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB,
        GL_BLEND_EQUATION_ALPHA, GL_DEPTH_FUNC, GL_DEPTH_WRITEMASK, GL_STENCIL_FUNC, GL_STENCIL_BACK_FUNC,
        GL_STENCIL_BACK_REF, GL_STENCIL_BACK_VALUE_MASK, GL_STENCIL_FAIL, GL_STENCIL_PASS_DEPTH_FAIL,
        GL_STENCIL_PASS_DEPTH_PASS, GL_STENCIL_WRITEMASK, GL_STENCIL_BACK_WRITEMASK, GL_CULL_FACE_MODE,
        GL_FRONT_FACE, GL_CULL_FACE, GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_VIEWPORT,
        GL_SCISSOR_BOX, GL_COLOR_WRITEMASK, GL_STENCIL_CLEAR_VALUE, GL_ACTIVE_TEXTURE, GL_UNPACK_ALIGNMENT,
        GL_PACK_ALIGNMENT, GL_ALPHA_TEST_FUNC, GL_TEXTURE_BINDING_2D, GL_ARRAY_BUFFER_BINDING,
        GL_ELEMENT_ARRAY_BUFFER_BINDING, GL_CURRENT_PROGRAM, GL_FRAMEBUFFER_BINDING, GL_RENDERBUFFER_BINDING,
        GL_MAX_TEXTURE_SIZE, GL_MAX_VERTEX_ATTRIBS, GL_MAX_TEXTURE_IMAGE_UNITS, GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS,
        GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, GL_MAX_RENDERBUFFER_SIZE, GL_MAX_VERTEX_UNIFORM_COMPONENTS,
        GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, GL_MAX_VIEWPORT_DIMS,
        GL_RED_BITS, GL_ALPHA_BITS, GL_DEPTH_BITS, GL_STENCIL_BITS,
    };
    for (size_t i = 0; i < sizeof q / sizeof q[0]; i++) {
        GLint v[4] = {-1, -1, -1, -1};
        glGetIntegerv(q[i], v);
        GLenum e = glGetError();
        check(e == 0, "glGetIntegerv(0x%04x)", q[i]);
#ifdef __linux__
        // Mesa has limits of its own. The core's are the Metal core's, those of Apple's OpenGL: here at least as much as
        // the games have there.
        static const struct {
            GLenum name;
            int least;
        } kLeast[] = {{GL_MAX_TEXTURE_IMAGE_UNITS, 16}, {GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, 16},
                      {GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, 16}, {GL_MAX_VERTEX_UNIFORM_COMPONENTS, 4096},
                      {GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, 4096}};
        int own = 0;
        for (size_t k = 0; k < sizeof kLeast / sizeof *kLeast; k++)
            if (kLeast[k].name == q[i]) {
                check(v[0] >= kLeast[k].least, "limit 0x%04x is %d, less than %d", q[i], v[0], kLeast[k].least);
                own = 1;
            }
        if (own)
            continue;
#endif
        for (int k = 0; k < 4; k++)
            dump_int(v[k]);
        // Booleans of names differ: GL's offscreen framebuffer 0 is an FBO.
        GLboolean b[4] = {0};
        if (q[i] != GL_FRAMEBUFFER_BINDING)
            glGetBooleanv(q[i], b);
        dump(b, sizeof b);
    }
    GLfloat f[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, f);
    check(f[0] == 0.25f && f[2] == 0.75f, "GL_COLOR_CLEAR_VALUE");
    dump(f, sizeof f);
    glGetFloatv(GL_DEPTH_CLEAR_VALUE, f);
    check(f[0] == 0.5f, "GL_DEPTH_CLEAR_VALUE");
    glGetFloatv(GL_ALPHA_TEST_REF, f);
    check(f[0] == 0.5f, "GL_ALPHA_TEST_REF");
    // What Apple's legacy context doesn't have (and Mesa's does).
    GLint v = 0;
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_VECTORS, &v);
    int unknown = (int)glGetError();
#ifdef __linux__
    unknown = 0;
#endif
    dump_int(unknown);
    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    check(ext && strstr(ext, "GL_EXT_bgra") && strstr(ext, "GL_EXT_texture_compression_s3tc") &&
              !strstr(ext, "GL_ARB_get_program_binary"),
          "extension string");
    check(!strncmp((const char *)glGetString(GL_VERSION), "2.1", 3), "GL_VERSION 2.1");
    check(!strcmp((const char *)glGetString(GL_SHADING_LANGUAGE_VERSION), "1.20"), "GLSL 1.20");
    glok("queries");
}

static void case_errors(void) {
    // The first error is kept until glGetError; each call below records one.
    GLenum e[16];
    int n = 0;
    glEnable(0x1234);
    e[n++] = glGetError();
    glBlendFunc(GL_ONE, 0x1234);
    e[n++] = glGetError();
    glViewport(0, 0, -1, 4);
    e[n++] = glGetError();
    glUseProgram(9999);
    e[n++] = glGetError();
    glBindBuffer(0x1234, 1);
    e[n++] = glGetError();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBufferData(GL_ARRAY_BUFFER, 4, NULL, GL_STATIC_DRAW);  // nothing bound
    e[n++] = glGetError();
    glClear(0x1);
    e[n++] = glGetError();
    glEnable(0x1234);
    glViewport(0, 0, -1, 4);
    e[n++] = glGetError();  // the first of two
    e[n++] = glGetError();  // then clean
    glPixelStorei(GL_UNPACK_ALIGNMENT, 3);
    e[n++] = glGetError();
    for (int i = 0; i < n; i++) {
        printf("INFO error %d = 0x%04x\n", i, e[i]);
        dump_int((int)e[i]);
    }
    check(e[0] == GL_INVALID_ENUM && e[2] == GL_INVALID_VALUE && e[7] == GL_INVALID_ENUM && e[8] == 0,
          "error model");
}


// GL keeps a deleted shader's name while it is attached and a deleted program's while it
// is current. Scaleform deletes its shaders right after attaching them and attaches them
// again to later programs; a name freed early goes to the next object created.
static void case_object_lifetime(void) {
    GLuint vs = shader(GL_VERTEX_SHADER, kVScol), fs = shader(GL_FRAGMENT_SHADER, kFSvcol);
    GLuint p1 = glCreateProgram();
    glAttachShader(p1, vs);
    glAttachShader(p1, fs);
    glLinkProgram(p1);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLuint p2 = glCreateProgram();
    int distinct = p2 != vs && p2 != fs;
    glAttachShader(p2, vs);
    glAttachShader(p2, fs);
    glLinkProgram(p2);
    GLint deleted = 0, linked = 0;
    glGetShaderiv(vs, GL_DELETE_STATUS, &deleted);
    glGetProgramiv(p2, GL_LINK_STATUS, &linked);
    GLenum e1 = glGetError();
    glUseProgram(p2);
    glDeleteProgram(p2);
    GLint still = 0;
    glGetProgramiv(p2, GL_LINK_STATUS, &still);  // current: the name still works
    GLenum e2 = glGetError();
    glUseProgram(0);
    glDeleteProgram(p1);
    glGetProgramiv(p2, GL_LINK_STATUS, &still);  // no longer current: gone
    GLenum e3 = glGetError();
    GLint dummy;
    glGetShaderiv(vs, GL_DELETE_STATUS, &dummy);  // detached from both: gone
    GLenum e4 = glGetError();
    int r[] = {distinct, deleted, linked, (int)e1, (int)e2, (int)e3, (int)e4};
    for (unsigned i = 0; i < sizeof r / sizeof r[0]; i++)
        dump_int(r[i]);
    check(distinct && deleted && linked && !e1 && !e2, "deleted shader names live while attached (0x%x 0x%x)",
          e1, e2);
    check(e3 == GL_INVALID_VALUE && e4 == GL_INVALID_VALUE, "names freed once unused (0x%x 0x%x)", e3, e4);
}

// The imports no other case calls (program binaries, info logs, CGL, ...).
static void case_api(void) {
    rs_gfx_context *ctx = rs_gfx_current();
    check(CGLLockContext(rs_gfx_cgl(ctx)) == kCGLNoError, "CGLLockContext");
    check(CGLUnlockContext(rs_gfx_cgl(ctx)) == kCGLNoError, "CGLUnlockContext");
    GLuint p = glCreateProgram();
    GLuint vs = shader(GL_VERTEX_SHADER, kVS), fs = shader(GL_FRAGMENT_SHADER, kFScolor);
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "pos");
    glBindFragDataLocation(p, 0, "gl_FragColor_unused");
    glGetError();
    glProgramParameteri(p, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    glGetError();  // Apple's legacy context: may be an error
    glLinkProgram(p);
    char log[256];
    GLsizei n = -1;
    glGetShaderInfoLog(vs, sizeof log, &n, log);
    check(n >= 0, "glGetShaderInfoLog");
    glGetProgramInfoLog(p, sizeof log, &n, log);
    check(n >= 0, "glGetProgramInfoLog");
    // Program binaries: no formats, so a reload fails cleanly.
    static char bin[4096];
    GLsizei got = 0;
    GLenum fmt = 0;
    glGetProgramBinary(p, sizeof bin, &got, &fmt, bin);
    glGetError();
    GLuint p2 = glCreateProgram();
    glProgramBinary(p2, fmt, bin, got);
    glGetError();
    GLint ok2 = 1;
    glGetProgramiv(p2, GL_LINK_STATUS, &ok2);
    check(!ok2, "glProgramBinary without formats leaves the program unlinked");
    glDeleteProgram(p2);
    glDeleteProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    // Texture parameter / string queries.
    GLuint t = texture_rgba(1, 1, (const unsigned char[]){1, 2, 3, 4}, GL_LINEAR);
    GLint mf = 0;
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &mf);
    check(mf == GL_LINEAR, "glGetTexParameteriv");
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLfloat)GL_NEAREST);
    glDeleteTextures(1, &t);
    const GLubyte *e0 = glGetStringi(GL_EXTENSIONS, 0);
    glGetError();  // GL 3 only on Apple's legacy context
    (void)e0;
    GLint rb = 0;
    glGenRenderbuffers(1, (GLuint *)&rb);
    glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
    GLint w = 0;
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w);
    check(w == 4 && glIsRenderbuffer((GLuint)rb), "renderbuffer");
    glDeleteRenderbuffers(1, (GLuint *)&rb);
    GLuint fb;
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE, "empty FBO incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    GLuint vao;
    glGenVertexArrays(1, &vao);
    glGetError();
    glBindVertexArray(0);
    glGetError();
    glDeleteVertexArrays(1, &vao);
    glGetError();
    glUniform2f(-1, 0, 0);
    glUniform1iv(-1, 0, NULL);
    glUniform2fv(-1, 0, NULL);
    glUniform1f(-1, 0);
    glUniform3fv(-1, 0, NULL);
    glUniform4fv(-1, 0, NULL);
    glGetError();
    glStencilFunc(GL_ALWAYS, 0, 0xFF);
    glDrawArraysInstancedARB(GL_TRIANGLES, 0, 0, 1);
    glDrawElementsInstanced(GL_TRIANGLES, 0, GL_UNSIGNED_SHORT, NULL, 1);
    glDrawElementsInstancedARB(GL_TRIANGLES, 0, GL_UNSIGNED_SHORT, NULL, 1);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    snap();
    glok("api");
}

// Level 0 of a mipmapped texture redefined smaller: the old mip count doesn't fit the new size.
static void case_mip_redefine(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    static unsigned char big[64 * 64 * 4], small[16 * 16 * 4];
    memset(big, 255, sizeof big);
    for (int i = 0; i < 16 * 16; i++) {
        small[i * 4] = 0;
        small[i * 4 + 1] = (unsigned char)(i * 3);
        small[i * 4 + 2] = 200;
        small[i * 4 + 3] = 255;
    }
    GLuint t = texture_rgba(64, 64, big, GL_LINEAR_MIPMAP_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, small);
    GLint w = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    dump_int(w);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    draw_tex_rect(0, 0, 64, 64);
    snap();
    check(w == 16, "level 0 is 16 wide (%d)", w);
    check_px(2, 2, 0, 0, 200, 255, "the 16x16 image is sampled");
    glDeleteTextures(1, &t);
    glok("mip redefine");
}

// glGenerateMipmap on a texture attached to the bound framebuffer, then more drawing into it.
static void case_fbo_mipmap(void) {
    GLuint color, ds;
    GLuint fbo = make_fbo(&color, &ds, 32, 32);
    glViewport(0, 0, 32, 32);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindTexture(GL_TEXTURE_2D, color);
    glGenerateMipmap(GL_TEXTURE_2D);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    uniform4(p, "color", 0, 1, 0, 1);
    float v[8] = {-1, -1, 0, -1, -1, 1, 0, 1};  // left half
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    unsigned char fb_px[4] = {0};
    glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, fb_px);
    dump(fb_px, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    GLuint pt = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(pt, "tex"), 0);
    glBindTexture(GL_TEXTURE_2D, color);
    draw_tex_rect(0, 0, 64, 64);
    snap();
    check(fb_px[0] == 0 && fb_px[1] == 255, "read back from the FBO after the mipmaps (%d,%d)", fb_px[0], fb_px[1]);
    check_px(8, 32, 0, 255, 0, 255, "drawn after glGenerateMipmap: in the texture");
    check_px(56, 32, 255, 0, 0, 255, "cleared before");
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &ds);
    glDeleteTextures(1, &color);
    glok("fbo mipmap");
}

// Objects deleted while a framebuffer / VAO that isn't bound still uses them: GL keeps them
// alive there, and their names may go to new objects, which must not be affected.
static void case_orphans(void) {
    // A texture attached to an unbound FBO, deleted; a new texture probably reuses the name.
    GLuint t1, ds;
    GLuint fbo = make_fbo(&t1, &ds, 16, 16);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteTextures(1, &t1);
    static unsigned char blue[16 * 16 * 4];
    for (int i = 0; i < 16 * 16; i++) {
        blue[i * 4 + 2] = 255;
        blue[i * 4 + 3] = 255;
    }
    GLuint t2 = texture_rgba(16, 16, blue, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 16, 16);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);  // into the deleted texture (or nothing): not into t2
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint pt = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(pt, "tex"), 0);
    glBindTexture(GL_TEXTURE_2D, t2);
    draw_tex_rect(0, 0, 32, 64);
    // A buffer used by an unbound VAO, deleted; a new buffer probably reuses the name.
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    uniform4(p, "color", 0, 1, 0, 1);
    float v[8];
    rect(v, 32, 0, 64, 32);
    GLuint vao, b1, b2;
    glGenVertexArraysAPPLE(1, &vao);
    glBindVertexArrayAPPLE(vao);
    glGenBuffers(1, &b1);
    glBindBuffer(GL_ARRAY_BUFFER, b1);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindVertexArrayAPPLE(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteBuffers(1, &b1);
    float w[8];
    rect(w, 32, 32, 64, 64);
    glGenBuffers(1, &b2);
    glBindBuffer(GL_ARRAY_BUFFER, b2);
    glBufferData(GL_ARRAY_BUFFER, sizeof w, w, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArrayAPPLE(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);  // the deleted buffer's rectangle
    glBindVertexArrayAPPLE(0);
    snap();
    printf("INFO names: texture %u -> %u, buffer %u -> %u\n", t1, t2, b1, b2);
    check_px(16, 32, 0, 0, 255, 255, "the new texture is untouched");
    check_px(48, 16, 0, 255, 0, 255, "the VAO draws from the deleted buffer");
    check_px(48, 48, 0, 0, 0, 255, "not from the new one");
    glDeleteVertexArraysAPPLE(1, &vao);
    glDeleteBuffers(1, &b2);
    glDeleteTextures(1, &t2);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &ds);
    glok("orphans");
}

// 16-bit index 0xFFFF is a vertex in GL 2.1 (Metal restarts primitives there).
static void case_restart_index(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    enum { N = 65536 };
    float *v = calloc(N * 2, sizeof(float));
    float r[8];
    rect(r, 0, 0, 32, 32);
    memcpy(v, r, 3 * 2 * sizeof(float));                  // vertices 0..2
    memcpy(v + (N - 1) * 2, r + 6, 2 * sizeof(float));    // vertex 65535: the 4th corner
    rect(r, 32, 32, 64, 64);
    memcpy(v + 3 * 2, r, 3 * 2 * sizeof(float));          // vertices 3..5
    memcpy(v + (N - 2) * 2, r + 6, 2 * sizeof(float));    // vertex 65534
    GLuint vbo, ibo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, N * 2 * sizeof(float), v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    // Strip 0,1,2,65535 (a quad); a list 3,4,5 + 4,65534,5 next to it.
    static const unsigned short strip[4] = {0, 1, 2, 65535};
    static const unsigned short list[6] = {3, 4, 5, 4, 65534, 5};
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof strip + sizeof list, NULL, GL_STATIC_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeof strip, strip);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, sizeof strip, sizeof list, list);
    uniform4(p, "color", 1, 0, 0, 1);
    glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, 0);
    uniform4(p, "color", 0, 1, 0, 1);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (void *)sizeof strip);
    // The same strip from client memory (copied path).
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    for (int i = 0; i < N * 2; i += 2)
        v[i] += 1.0f;  // shifted right by half the viewport
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, v);
    uniform4(p, "color", 0, 0, 1, 1);
    glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, strip);
    snap();
    free(v);
    check_px(28, 28, 255, 0, 0, 255, "strip through index 65535");
    check_px(60, 60, 0, 255, 0, 255, "list through index 65534");
    check_px(60, 28, 0, 0, 255, 255, "client strip through index 65535");
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ibo);
    glok("restart index");
}

// Streaming: glBufferSubData into parts of a buffer the GPU has (or hasn't) read this frame;
// array and indexed draws, overwrites of read ranges, an orphaning glBufferData in between.
static void case_stream_subdata(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    program(kVScol, kFSvcol, "pos", "col", NULL);
    struct V {
        float x, y;
        unsigned char c[4];
    } v[4];
    enum { SLOTS = 8 };
    GLuint vbo, ibo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v * SLOTS, NULL, GL_DYNAMIC_DRAW);
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, 6 * 2 * SLOTS, NULL, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(struct V), 0);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(struct V), (void *)8);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    for (int i = 0; i < 64; i++) {
        float r[8];
        rect(r, (i % 8) * 8, (i / 8) * 8, (i % 8) * 8 + 8, (i / 8) * 8 + 8);
        for (int k = 0; k < 4; k++) {
            v[k].x = r[k * 2];
            v[k].y = r[k * 2 + 1];
            v[k].c[0] = (unsigned char)(i * 4);
            v[k].c[1] = (unsigned char)(255 - i * 4);
            v[k].c[2] = (unsigned char)(i & 1 ? 255 : 0);
            v[k].c[3] = 255;
        }
        // Slots in a scrambled order: some writes hit ranges read earlier, some don't.
        int slot = (i * 3 + i / 8) % SLOTS;
        if (i == 40)
            glBufferData(GL_ARRAY_BUFFER, sizeof v * SLOTS, NULL, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, slot * (GLintptr)sizeof v, sizeof v, v);
        if (i % 2) {
            unsigned short idx[6];
            for (int k = 0; k < 6; k++)
                idx[k] = (unsigned short)(slot * 4 + (k < 3 ? k : k - 2));
            int islot = (i / 2) % SLOTS;
            glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, islot * 12, sizeof idx, idx);
            glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, (void *)(intptr_t)(islot * 12));
        } else {
            glDrawArrays(GL_TRIANGLE_STRIP, slot * 4, 4);
        }
        if (i == 20)
            rs_gfx_present(rs_gfx_current());  // some reads by a committed command buffer
    }
    snap();
    int bad = 0;
    for (int i = 0; i < 64; i++) {
        const unsigned char *q = px((i % 8) * 8 + 4, (i / 8) * 8 + 4);
        if (q[0] != i * 4 || q[1] != 255 - i * 4 || q[2] != (i & 1 ? 255 : 0))
            bad++;
    }
    check(!bad, "64 streamed draws see their own data (%d wrong)", bad);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ibo);
    glok("stream subdata");
}

// Stencil: glClear uses the front write mask only; the reference is clamped, not wrapped.
static void case_stencil_clear_ref(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glStencilMaskSeparate(GL_FRONT, 0xFF);
    glStencilMaskSeparate(GL_BACK, 0x00);
    glClearStencil(0xFF);
    glClear(GL_STENCIL_BUFFER_BIT);  // load action path
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    glEnable(GL_STENCIL_TEST);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilFunc(GL_EQUAL, 300, 0xFF);  // clamped to 255: passes
    uniform4(p, "color", 1, 0, 0, 1);
    draw_rect(0, 0, 32, 32);
    glStencilFunc(GL_EQUAL, -1, 0xFF);  // clamped to 0: fails
    uniform4(p, "color", 0, 1, 0, 1);
    draw_rect(32, 0, 64, 32);
    // A scissored clear (drawn as a quad) with the same masks.
    glClearStencil(0x0F);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 32, 64, 32);
    glClear(GL_STENCIL_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glStencilFunc(GL_EQUAL, 0x0F, 0xFF);
    uniform4(p, "color", 0, 0, 1, 1);
    draw_rect(0, 32, 64, 64);
    glStencilMask(0xFF);
    glDisable(GL_STENCIL_TEST);
    snap();
    check_px(16, 16, 255, 0, 0, 255, "reference 300 clamps to 255");
    check_px(48, 16, 0, 0, 0, 255, "reference -1 clamps to 0");
    check_px(32, 48, 0, 0, 255, 255, "scissored clear with the front mask");
    glok("stencil clear/ref");
}

// Pixel buffer offsets past the buffer's end: errors, no crash.
static void case_pbo_bounds(void) {
    GLuint pbo, t;
    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 16 * 16 * 4, NULL, GL_STREAM_DRAW);
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0);
    GLenum e0 = glGetError();
    // Transfers past the end of the buffer: Metal only. Apple's GL does not always reject them; it then
    // runs them on a worker thread, which reads or writes out of range (seen: a crash in libGLImage's
    // storeVecColor under glReadPixels).
    int metal = strcmp(g_backend, "gl") != 0;  // (or Vulkan)
    if (metal) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 32, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0);
        check(glGetError() != 0, "texture image past the end of the unpack buffer fails");
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, (void *)64);
        check(glGetError() != 0, "sub-image past the end of the unpack buffer fails");
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
        glReadPixels(0, 0, 32, 32, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0);
        check(glGetError() != 0, "glReadPixels past the end of the pack buffer fails");
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }
    // Within range: fine.
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 16, 15, GL_RGBA, GL_UNSIGNED_BYTE, (void *)64);
    GLenum e4 = glGetError();
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    // Compressed sub-images outside the level or at a negative level.
    GLuint c;
    glGenTextures(1, &c);
    glBindTexture(GL_TEXTURE_2D, c);
    static unsigned char blocks[8 * 4 * 4];
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 16, 16, 0, sizeof blocks, blocks);
    GLenum e5 = glGetError();
    glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 12, 12, 8, 8, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 32, blocks);
    GLenum e6 = glGetError();
    // A negative level: Metal only, like the transfers above, so not made on GL at all. Apple's GL
    // rejects it only some of the time (seen 7 of 20 runs without an error), and when it doesn't, it
    // goes on to write a level -1 the texture hasn't got: out of range, as with those transfers.
    if (metal) {
        glCompressedTexSubImage2D(GL_TEXTURE_2D, -1, 0, 0, 4, 4, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 8, blocks);
        check(glGetError() != 0, "compressed sub-image at a negative level fails");
    }
    glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 4, 4, 8, 8, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 32, blocks);
    GLenum e8 = glGetError();
    int r[] = {e0 == 0, e4 == 0, e5 == 0, e6 != 0, e8 == 0};
    for (unsigned i = 0; i < sizeof r / sizeof r[0]; i++)
        dump_int(r[i]);
    printf("INFO errors: image from the buffer 0x%x, sub-image in range 0x%x, compressed image 0x%x, "
           "compressed sub-image past the level 0x%x, in it 0x%x\n",
           e0, e4, e5, e6, e8);
    int ok = 1;
    for (unsigned i = 0; i < sizeof r / sizeof r[0]; i++)
        ok &= r[i];
    check(ok, "out-of-range pixel buffer and sub-image calls fail, in-range ones work");
    glDeleteTextures(1, &c);
    glDeleteTextures(1, &t);
    glDeleteBuffers(1, &pbo);
}

// Draws one after another in one pass, each after one call that changes something the pipeline key is made
// of (the Metal core keeps the last draw's key until a change marks it): every draw must show its change.
static void case_key_reuse(void) {
    int metal = strcmp(g_backend, "gl") != 0;  // (or Vulkan)
    glClearColor(0.5f, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVScol, kFSvcol, "pos", "col", NULL);
    static const float quad[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
    static const unsigned char red[16] = {255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255};
    static const float green[16] = {0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1};
    // The first vertex has no weight at a cell's centre: red per vertex, cyan per instance.
    static const float cyan_first[16] = {0, 1, 1, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1};
    static const float magenta[16] = {1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1};
    float mixed[4 * 6];  // a pos and a yellow col, interleaved
    for (int i = 0; i < 4; i++) {
        float m[6] = {quad[i * 2], quad[i * 2 + 1], 1, 1, 0, 1};
        memcpy(mixed + i * 6, m, sizeof m);
    }
    GLuint b[6];
    glGenBuffers(6, b);
    const void *data[5] = {quad, red, green, cyan_first, mixed};
    const size_t size[5] = {sizeof quad, sizeof red, sizeof green, sizeof cyan_first, sizeof mixed};
    for (int i = 0; i < 5; i++) {
        glBindBuffer(GL_ARRAY_BUFFER, b[i]);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)size[i], data[i], GL_STATIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, b[0]);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, b[1]);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
    glEnableVertexAttribArray(1);
    glBlendFunc(GL_ONE, GL_ONE);
    glAlphaFunc(GL_LESS, 0.5f);
    int n = 0, want[40][4];
#define DRAW(r, g, b, a)                                   \
    do {                                                   \
        glViewport((n % 8) * 8, (n / 8) * 8, 8, 8);        \
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);             \
        int w_[4] = {r, g, b, a};                          \
        memcpy(want[n++], w_, sizeof w_);                  \
    } while (0)
    DRAW(255, 0, 0, 255);  // normalised bytes
    DRAW(255, 0, 0, 255);  // the same again
    // The attributes.
    glBindBuffer(GL_ARRAY_BUFFER, b[2]);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, 0);
    DRAW(0, 255, 0, 255);  // another type
    glDisableVertexAttribArray(1);
    DRAW(0, 0, 0, 255);  // no array: the constant (0, 0, 0, 1)
    glEnableVertexAttribArray(1);
    DRAW(0, 255, 0, 255);
    glBindBuffer(GL_ARRAY_BUFFER, b[4]);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 24, (void *)8);
    DRAW(255, 255, 0, 255);  // another stride and offset
    glBindBuffer(GL_ARRAY_BUFFER, b[3]);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, 0);
    DRAW(255, 0, 0, 255);
    glVertexAttribDivisorARB(1, 1);
    DRAW(0, 255, 255, 255);  // per instance: the first element
    glVertexAttribDivisorARB(1, 0);
    DRAW(255, 0, 0, 255);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, magenta);
    DRAW(255, 0, 255, 255);  // a client array: every attribute is copied now
    glBindBuffer(GL_ARRAY_BUFFER, b[2]);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, 0);
    DRAW(0, 255, 0, 255);  // and none is again
    // A buffer that gets its storage between two draws. Without storage the Metal core reads the constant;
    // GL leaves that undefined, so there the array is off for the first of them.
    glBindBuffer(GL_ARRAY_BUFFER, b[5]);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, 0);
    if (!metal)
        glDisableVertexAttribArray(1);
    DRAW(0, 0, 0, 255);
    glBufferData(GL_ARRAY_BUFFER, sizeof red, red, GL_STATIC_DRAW);
    if (!metal)
        glEnableVertexAttribArray(1);
    DRAW(255, 0, 0, 255);
    // Another vertex array object, with only pos.
    GLuint vao;
    glGenVertexArraysAPPLE(1, &vao);
    glBindVertexArrayAPPLE(vao);
    glBindBuffer(GL_ARRAY_BUFFER, b[0]);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    DRAW(0, 0, 0, 255);
    glBindVertexArrayAPPLE(0);
    DRAW(255, 0, 0, 255);
    // The program.
    GLuint p2 = program(kVS, kFScolor, "pos", NULL);
    uniform4(p2, "color", 1, 1, 1, 1);
    DRAW(255, 255, 255, 255);
    glUseProgram(p);
    DRAW(255, 0, 0, 255);
    // Blend, colour mask and alpha test, over the clear colour (0.5, 0, 0, 1).
    glBindBuffer(GL_ARRAY_BUFFER, b[2]);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, 0);
    DRAW(0, 255, 0, 255);
    glEnable(GL_BLEND);
    DRAW(128, 255, 0, 255);  // added
    glBlendFunc(GL_ONE, GL_ZERO);
    DRAW(0, 255, 0, 255);
    glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
    DRAW(0, 0, 0, 0);  // 0 * destination - source
    glColorMask(GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE);
    DRAW(128, 0, 0, 0);  // red is kept
    glDisable(GL_BLEND);
    DRAW(128, 255, 0, 255);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    DRAW(0, 255, 0, 255);
    glEnable(GL_ALPHA_TEST);
    DRAW(128, 0, 0, 255);  // alpha 1 is not less than 0.5
    glAlphaFunc(GL_GREATER, 0.5f);
    DRAW(0, 255, 0, 255);
    glAlphaFunc(GL_NEVER, 0.5f);
    DRAW(128, 0, 0, 255);
    glDisable(GL_ALPHA_TEST);
    DRAW(0, 255, 0, 255);
    // Another pass in between.
    GLuint color, ds, fbo = make_fbo(&color, &ds, 16, 16);
    glViewport(0, 0, 16, 16);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    DRAW(0, 255, 0, 255);
#undef DRAW
    glViewport(0, 0, W, H);
    snap();
    for (int i = 0; i < n; i++) {
        char what[32];
        snprintf(what, sizeof what, "draw %d", i);
        check_px((i % 8) * 8 + 4, (i / 8) * 8 + 4, want[i][0], want[i][1], want[i][2], want[i][3], what);
    }
    glBlendEquation(GL_FUNC_ADD);
    glAlphaFunc(GL_ALWAYS, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &color);
    glDeleteRenderbuffers(1, &ds);
    glDeleteVertexArraysAPPLE(1, &vao);
    glDeleteBuffers(6, b);
    glDisableVertexAttribArray(1);
    glok("key reuse");
}

// GL_R11F_G11F_B10F: client floats, half floats and packed texels in and out.
static void case_packed_float(void) {
    int metal = strcmp(g_backend, "gl") != 0;  // (or Vulkan)
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // Every value fits 6 (blue: 5) bits of mantissa, so it comes back as it went in.
    static const float f[4][3] = {{1, 0.5f, 0.25f}, {0, 1, 0}, {0.125f, 0.75f, 1}, {2, 3, 0.5f}};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F_EXT, 2, 2, 0, GL_RGB, GL_FLOAT, f);
    glok("float upload");
    GLint bits[3] = {0, 0, 0};
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_RED_SIZE, &bits[0]);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_GREEN_SIZE, &bits[1]);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_BLUE_SIZE, &bits[2]);
    check(bits[0] == 11 && bits[1] == 11 && bits[2] == 10, "component sizes %d %d %d", bits[0], bits[1], bits[2]);
    float back[4][3];
    memset(back, 0, sizeof back);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, back);
    check(!memcmp(back, f, sizeof f), "floats read back (%g %g %g, %g %g %g)", back[0][0], back[0][1], back[0][2],
          back[3][0], back[3][1], back[3][2]);
    // Red in bits 0-10, green 11-21, blue 22-31; exponent bias 15.
    unsigned int pk[4] = {0, 0, 0, 0};
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV_EXT, pk);
    check(pk[0] == (0x3C0u | 0x380u << 11 | 0x1A0u << 22) && pk[3] == (0x400u | 0x420u << 11 | 0x1C0u << 22),
          "packed texels read back (%08x %08x)", pk[0], pk[3]);
    draw_tex_rect(0, 0, 32, 32);
    // Half floats into one texel, a packed texel into another.
    static const unsigned short hf[3] = {0x3800, 0x3400, 0x3C00};  // 0.5 0.25 1
    glTexSubImage2D(GL_TEXTURE_2D, 0, 1, 0, 1, 1, GL_RGB, GL_HALF_FLOAT, hf);
    static const unsigned int one = 0x340u | 0x3C0u << 11 | 0x1C0u << 22;  // 0.25 1 0.5
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 1, 1, 1, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV_EXT, &one);
    glok("half float and packed uploads");
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, back);
    check(back[1][0] == 0.5f && back[1][1] == 0.25f && back[1][2] == 1 && back[2][0] == 0.25f && back[2][1] == 1 &&
              back[2][2] == 0.5f && back[0][0] == 1,
          "half floats and a packed texel read back (%g %g %g, %g %g %g)", back[1][0], back[1][1], back[1][2],
          back[2][0], back[2][1], back[2][2]);
    draw_tex_rect(32, 0, 64, 32);
    snap();
    check_px(8, 8, 255, 128, 64, 255, "texel 0");
    check_px(24, 8, 0, 255, 0, 255, "texel 1");
    check_px(8, 24, 32, 191, 255, 255, "texel 2");
    check_px(24, 24, 255, 255, 128, 255, "texel 3, over 1");
    check_px(56, 8, 128, 64, 255, 255, "half floats");
    check_px(40, 24, 64, 255, 128, 255, "packed");
    if (metal) {
        // What has no place in the format (EXT_packed_float): a negative number and -Inf are 0, a number over
        // the largest finite one is that one, +Inf and NaN stay, the rest rounds to the nearest (ties to even).
        // GL drivers differ here, so only the Metal core is held to it.
        const float edge[4][3] = {{-1, 1e10f, NAN},
                                  {INFINITY, -INFINITY, 1e10f},
                                  {1 + 1 / 128.0f, 1 + 3 / 128.0f, 1 + 1 / 64.0f},
                                  {0x1p-15f, 0x1p-21f, 65500}};
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F_EXT, 2, 2, 0, GL_RGB, GL_FLOAT, edge);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV_EXT, pk);
        check((pk[0] & 0x7FF) == 0 && ((pk[0] >> 11) & 0x7FF) == 0x7BF && pk[0] >> 27 == 31 && ((pk[0] >> 22) & 31),
              "negative, too large, NaN (%08x)", pk[0]);
        check(pk[1] == (0x7C0u | 0u << 11 | 0x3DFu << 22), "+Inf, -Inf, too large (%08x)", pk[1]);
        check(pk[2] == (0x3C0u | 0x3C2u << 11 | 0x1E0u << 22), "ties round to even (%08x)", pk[2]);
        check(pk[3] == (0x020u | 0u << 11 | 0x3DFu << 22), "denormal, underflow, rounding up to too large (%08x)",
              pk[3]);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, back);
        check(back[0][0] == 0 && back[0][1] == 65024 && isnan(back[0][2]) && isinf(back[1][0]) && back[1][2] == 64512 &&
                  back[3][0] == 0x1p-15f,
              "special values as floats (%g %g %g, %g)", back[0][0], back[0][1], back[0][2], back[1][0]);
    }
    glDeleteTextures(1, &t);
    glok("packed float");
}

// A draw that samples the texture it draws into reads what the pass has drawn so far (mtl_draw.m, "A draw that
// samples its own target"): the games' tuner blurs a glow in place that way, twice a frame. Without the rule
// a Metal pass reads the texture as the pass before left it. GL leaves the result undefined, so these pixels are
// checked on Metal only and stay out of the dump the two backends are compared by.
static void own_target_check(int x, int y, int r, int g, int b, int a, const char *what) {
    unsigned char p[4] = {0x5A, 0x5A, 0x5A, 0x5A};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    if (rs_gfx_backend() != RS_GFX_METAL)
        return;
    check(near(p[0], r, 1) && near(p[1], g, 1) && near(p[2], b, 1) && near(p[3], a, 1),
          "%s: pixel (%d,%d) = %d,%d,%d,%d want %d,%d,%d,%d", what, x, y, p[0], p[1], p[2], p[3], r, g, b, a);
}

static void case_own_target(void) {
    // what the draw read comes back with its channels moved one place: red -> green -> blue
    static const char kFSturn[] =
        "#version 120\n"
        "uniform sampler2D tex;\n"
        "varying vec2 v_tc;\n"
        "void main() { vec4 c = texture2D(tex, v_tc); gl_FragColor = vec4(c.b, c.r, c.g, c.a); }\n";
    GLuint color, ds;
    GLuint fbo = make_fbo(&color, &ds, 32, 32);
    GLuint pc = program(kVS, kFScolor, "pos", NULL);
    GLuint pt = program(kVStex, kFSturn, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(pt, "tex"), 0);
    glActiveTexture(GL_TEXTURE0);
    glViewport(0, 0, 32, 32);
    // The tuner's frame, three times: a clear, something drawn, then two draws over the whole target that read
    // it. The second reads what the first wrote, and nothing is left of the frame before: its red was on the
    // other half.
    for (int frame = 0; frame < 3; frame++) {
        int left = !(frame & 1);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(pc);
        uniform4(pc, "color", 1, 0, 0, 1);
        glDisableVertexAttribArray(1);
        draw_rect(left ? 0 : 32, 0, left ? 32 : 64, 64);
        glUseProgram(pt);
        glBindTexture(GL_TEXTURE_2D, color);
        draw_tex_rect(0, 0, 64, 64);
        draw_tex_rect(0, 0, 64, 64);
        own_target_check(left ? 8 : 24, 16, 0, 0, 255, 255, "this frame's red, read and written twice");
        own_target_check(left ? 24 : 8, 16, 0, 0, 0, 255, "nothing of the frame before");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        rs_gfx_present(rs_gfx_current());
    }
    // A clear with no draw after it is what the draw reads too.
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glClearColor(0.5f, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_tex_rect(0, 0, 64, 64);
    own_target_check(16, 16, 0, 128, 0, 255, "the clear before the draw");
    // A draw that reads another texture between two that read the target: each gets its own texture.
    static const unsigned char white[4] = {255, 255, 255, 255};
    GLuint other = texture_rgba(1, 1, white, GL_NEAREST);
    draw_tex_rect(0, 0, 32, 64);
    glBindTexture(GL_TEXTURE_2D, color);
    draw_tex_rect(0, 0, 64, 64);
    own_target_check(8, 16, 255, 255, 255, 255, "another texture, then the target again");
    own_target_check(24, 16, 0, 0, 128, 255, "the target, read a second time");
    // A target without alpha is sampled through a swizzle, and so is its copy: alpha reads as one.
    static const char kFSalpha[] =
        "#version 120\n"
        "uniform sampler2D tex;\n"
        "varying vec2 v_tc;\n"
        "void main() { vec4 c = texture2D(tex, v_tc); gl_FragColor = vec4(c.a, c.r, 0.0, 1.0); }\n";
    GLuint rgb;
    glGenTextures(1, &rgb);
    glBindTexture(GL_TEXTURE_2D, rgb);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 32, 32, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rgb, 0);
    check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "RGB target complete");
    glClearColor(0.5f, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint pa = program(kVStex, kFSalpha, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(pa, "tex"), 0);
    draw_tex_rect(0, 0, 64, 64);
    own_target_check(16, 16, 255, 128, 0, 255, "a target without alpha");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &other);
    glDeleteTextures(1, &rgb);
    // the dump: the default framebuffer, which no draw here read
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    snap();
    glok("own target");
}

// RS_METAL_MSAA changed while a target stays bound (the game's menu changes it during play, through
// rs_gfx_set_switch): the next pass takes the new count, whatever the bind decided. Turning MSAA off this way
// once aborted in Metal's validation, with a multisample twin of one sample.
static void case_msaa_switch(void) {
    const char *was = getenv("RS_METAL_MSAA");
    static const char *const counts[] = {"4", "1", "2", "1"};
    GLuint color, ds;
    GLuint fbo = make_fbo(&color, &ds, W, H);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    rs_gfx_set_switch("RS_METAL_MSAA", counts[0]);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glClearColor(0, 0, 0.5f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    for (int i = 0; i < 4; i++) {
        uniform4(p, "color", i & 1 ? 1 : 0, i & 2 ? 1 : 0, 1, 1);
        draw_rect(i * 8, i * 8, i * 8 + 8, i * 8 + 8);
        snap();  // the pass ends; the target stays bound
        rs_gfx_set_switch("RS_METAL_MSAA", i < 3 ? counts[i + 1] : counts[0]);
    }
    uniform4(p, "color", 1, 1, 1, 1);
    draw_rect(40, 40, 48, 48);
    snap();
    check_px(4, 4, 0, 0, 255, 255, "drawn with MSAA");
    check_px(12, 12, 255, 0, 255, 255, "drawn after MSAA was turned off");
    check_px(20, 20, 0, 255, 255, 255, "drawn after it was turned back on");
    check_px(28, 28, 255, 255, 255, 255, "drawn after it was turned off again");
    check_px(44, 44, 255, 255, 255, 255, "drawn after it was turned on again");
    check_px(60, 10, 0, 0, 128, 255, "the clear kept");
    rs_gfx_set_switch("RS_METAL_MSAA", was ? was : "");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &ds);
    glDeleteTextures(1, &color);
    glok("msaa switch");
}

#ifdef __linux__
// Learn & Play's back buffer: cleared whole as the game starts, and then never again. Each frame another target has its
// depth first (the stage's), then a draw covers the back buffer, the depth is cleared, and what comes over the stage is
// drawn. With MSAA that has soft edges too, from the first frame without the clear on, and what the covering draw put
// there is all there. ALONE: a target whose colours are cleared without its depth instead, in frames 0 and 3. After the
// first it goes on without, once, and from then on its samples are kept for the next frame: frame 4 has them.
// (Linux's alone for now: not tried on a Mac.)
static void msaa_over_the_stage(int alone) {
    const char *was = getenv("RS_METAL_MSAA");
    GLuint stage, back, ds, tex;
    GLuint fs = make_fbo(&stage, &ds, W, H), fb = make_fbo(&back, &tex, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, ds);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds);
    GLuint p = program(kVS, kFScolor, "pos", NULL);
    rs_gfx_set_switch("RS_METAL_MSAA", "4");
    glClearColor(0, 0, 0, 1);
    glClearDepth(1);
    glDepthFunc(GL_LESS);
    for (int i = 0; i < 5; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, fs);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        uniform4(p, "color", 1, 0, 0, 1);
        draw_rect(0, 0, W, H);
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, fb);
        if (alone ? i == 0 || i == 3 : i < 2)
            glClear(GL_COLOR_BUFFER_BIT | (alone ? 0 : GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT));
        uniform4(p, "color", 0, 0, 1, 1);
        draw_rect(0, 0, W, H);
        glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        static const float slant[6] = {-1, -1, 1, -1, -1, 0.7f};
        glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof slant, slant, GL_STREAM_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        uniform4(p, "color", 0, 1, 0, 1);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_DEPTH_TEST);
        // (looked at here alone: the renderers' edges aren't the same, and OpenGL has no such switch here)
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, g_px);
        int soft = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                soft += px(x, y)[1] > 20 && px(x, y)[1] < 235;
        check(soft > 20 || rs_gfx_backend() == RS_GFX_GL || (alone && (i == 1 || i == 2)),
              "%s, frame %d: %d soft pixels at the edge", alone ? "colours cleared alone" : "covered", i, soft);
        check_px(4, 4, 0, 255, 0, 255, "drawn over the stage");
        check_px(W - 4, H - 4, 0, 0, 255, 255, "the stage");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        rs_gfx_present(rs_gfx_current());
    }
    rs_gfx_set_switch("RS_METAL_MSAA", was ? was : "");
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    draw_rect(0, 0, W, H);
    snap();
    check_px(W - 4, H - 4, 0, 255, 0, 255, "drawn over all of it at last");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fs);
    glDeleteFramebuffers(1, &fb);
    glDeleteRenderbuffers(1, &ds);
    glDeleteRenderbuffers(1, &tex);
    glDeleteTextures(1, &stage);
    glDeleteTextures(1, &back);
    glok("msaa covered");
}
static void case_msaa_covered(void) {
    msaa_over_the_stage(0);
    msaa_over_the_stage(1);
}
#endif

typedef struct {
    const char *name;
    void (*fn)(void);
    int tol;  // per-channel tolerance between backends
} test_case;

static const test_case kCases[] = {
    {"clear", case_clear, 0},
    {"triangle", case_triangle, 0},
    {"indexed", case_indexed, 0},
    {"instanced", case_instanced, 1},
    {"instance_id", case_instance_id, 1},
    {"client_arrays", case_client_arrays, 1},
    {"blend", case_blend, 1},
    {"depth", case_depth, 0},
    {"stencil", case_stencil, 0},
    {"scissor", case_scissor, 0},
    {"viewport", case_viewport, 2},
    {"fbo", case_fbo, 0},
    {"pass_targets", case_pass_targets, 0},
    {"render_to_texture", case_render_to_texture, 0},
    {"depth_texture", case_depth_texture, 1},
    {"cube_map", case_cube_map, 0},
    {"dxt", case_dxt, 1},
    {"bgra", case_bgra, 0},
    {"luminance", case_luminance, 0},
    {"texture_1d", case_texture_1d, 0},
    {"mipmaps", case_mipmaps, 2},
#ifdef __linux__
    {"lod_bias", case_lod_bias, 1},
    {"bad_shader", case_bad_shader, 0},
    {"depth_read", case_depth_read, 0},
    {"covering", case_covering, 1},
    {"frame_rules", case_frame_rules, 0},
    {"draw_left_out", case_draw_left_out, 0},
#endif
    {"alpha_test", case_alpha_test, 2},
    {"polygon_mode", case_polygon_mode, 0},
    {"subdata_in_flight", case_subdata_in_flight, 0},
    {"map_buffer", case_map_buffer, 0},
    {"readback_orientation", case_readback_orientation, 0},
    {"tex_subimage", case_tex_subimage, 0},
    {"unpack_alignment", case_unpack_alignment, 0},
    {"uniforms", case_uniforms, 1},
    {"rebind_attrib", case_rebind_attrib, 0},
    {"queries", case_queries, 0},
    {"errors", case_errors, 0},
    {"object_lifetime", case_object_lifetime, 0},
    {"mip_redefine", case_mip_redefine, 0},
    {"fbo_mipmap", case_fbo_mipmap, 0},
    {"orphans", case_orphans, 0},
    {"restart_index", case_restart_index, 0},
    {"stream_subdata", case_stream_subdata, 0},
    {"stencil_clear_ref", case_stencil_clear_ref, 0},
    {"pbo_bounds", case_pbo_bounds, 0},
    {"key_reuse", case_key_reuse, 1},
    {"packed_float", case_packed_float, 1},
    {"own_target", case_own_target, 0},
    {"msaa_switch", case_msaa_switch, 0},
#ifdef __linux__
    {"msaa_covered", case_msaa_covered, 0},
#endif
    {"api", case_api, 0},
};
enum { N_CASES = sizeof kCases / sizeof kCases[0] };

static const test_case *find_case(const char *name) {
    for (int i = 0; i < N_CASES; i++)
        if (!strcmp(kCases[i].name, name))
            return &kCases[i];
    return NULL;
}

static int run_case(const test_case *c, const char *dump_path) {
    g_backend = rs_gfx_backend() == RS_GFX_GL ? "gl" : kCore;
    rs_gfx_context *ctx = rs_gfx_create_offscreen(W, H);
    check(ctx != NULL, "rs_gfx_create_offscreen");
    if (ctx) {
        rs_gfx_make_current(ctx);
        rs_gfx_lock(ctx);
        glGetError();
        reset_state();
        c->fn();
        rs_gfx_present(ctx);
        rs_gfx_unlock(ctx);
        rs_gfx_make_current(NULL);
        rs_gfx_destroy(ctx);
    }
    if (dump_path) {
        FILE *f = fopen(dump_path, "wb");
        if (f) {
            fwrite(g_dump, 1, g_dump_len, f);
            fclose(f);
        }
    }
    // Not "N passed": only the --compare summary may match the ctest pass pattern.
    printf("%s on %s: %d checks ok, %d failed\n", c->name, g_backend, passed, failed);
    return failed != 0;
}

static unsigned char *read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)len + 1);
    *n = fread(b, 1, (size_t)len, f);
    fclose(f);
    return b;
}

static int spawn(const char *self, const char *backend, const char *name, const char *dump_path) {
    char envb[64];
    snprintf(envb, sizeof envb, "RS_GL_BACKEND=%s", backend);
    int n = 0;
    while (environ[n])
        n++;
    char **env = calloc((size_t)n + 2, sizeof *env);
    int k = 0;
    for (int i = 0; i < n; i++)
        if (strncmp(environ[i], "RS_GL_BACKEND=", 14))
            env[k++] = environ[i];
    env[k++] = envb;
    char *argv[] = {(char *)self, (char *)name, "--dump", (char *)dump_path, NULL};
    pid_t pid;
    fflush(stdout);
    if (posix_spawn(&pid, self, NULL, NULL, argv, env)) {
        free(env);
        return -1;
    }
    free(env);
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}

static int compare(const char *self, const test_case *c) {
    g_backend = "compare";
    char pg[256], pm[256];
    snprintf(pg, sizeof pg, "metal_core_%s.gl.bin", c->name);
    snprintf(pm, sizeof pm, "metal_core_%s.%s.bin", c->name, kCore);
    int rg = spawn(self, "gl", c->name, pg), rm = spawn(self, kCore, c->name, pm);
    check(rg == 0, "%s passes on gl (exit %d)", c->name, rg);
    check(rm == 0, "%s passes on %s (exit %d)", c->name, kCore, rm);
    size_t ng = 0, nm = 0;
    unsigned char *g = read_file(pg, &ng), *m = read_file(pm, &nm);
    check(g && m && ng == nm && ng > 0, "dumps exist and have the same size (%zu, %zu)", ng, nm);
    if (g && m && ng == nm) {
        size_t bad = 0, first = (size_t)-1;
        int maxd = 0;
        for (size_t i = 0; i < ng; i++) {
            int d = abs(g[i] - m[i]);
            if (d > c->tol) {
                if (!bad)
                    first = i;
                bad++;
            }
            maxd = d > maxd ? d : maxd;
        }
        if (bad) {
            size_t pxi = first / 4;
            printf("first difference at byte %zu (pixel %zu,%zu of a %dx%d snap): gl %d %s %d\n", first,
                   pxi % W, (pxi / W) % H, W, H, g[first], kCore, m[first]);
        }
        check(!bad, "gl and %s dumps match within %d (%zu bytes differ, max %d)", kCore, c->tol, bad, maxd);
        if (!bad) {
            remove(pg);
            remove(pm);
        }
    }
    free(g);
    free(m);
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}


// --- Benchmark (not a test): a Scaleform-like frame of small draws -------------------
#include <time.h>
static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

// CPU time of the calling (drawing) thread: what the GL calls cost, without GPU waits.
static double cpu_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int bench(int frames, int draws, int subdata) {
    g_backend = rs_gfx_backend() == RS_GFX_GL ? "gl" : kCore;
    rs_gfx_context *ctx = rs_gfx_create_offscreen(1280, 720);
    if (!ctx)
        return 1;
    rs_gfx_make_current(ctx);
    GLuint p = program(kVStex, kFStex, "pos", "tc", NULL);
    glUniform1i(glGetUniformLocation(p, "tex"), 0);
    static unsigned char tex[64 * 64 * 4];
    memset(tex, 200, sizeof tex);
    GLuint t[4];
    for (int i = 0; i < 4; i++)
        t[i] = texture_rgba(64, 64, tex, GL_LINEAR);
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, 64 * 1024, NULL, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, 0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (void *)8);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    GLint lc = glGetUniformLocation(p, "tex");
    double t0 = 0, c0 = 0;
    for (int f = 0; f < frames + 10; f++) {
        if (f == 10) {
            t0 = now_ms();
            c0 = cpu_ms();
        }
        glClear(GL_COLOR_BUFFER_BIT);
        for (int d = 0; d < draws; d++) {
            float v[16] = {-0.1f, -0.1f, 0, 0, 0.1f, -0.1f, 1, 0, -0.1f, 0.1f, 0, 1, 0.1f, 0.1f, 1, 1};
            v[0] += (float)(d % 10) * 0.05f;
            if (subdata || f == 0)
                glBufferSubData(GL_ARRAY_BUFFER, (d % 64) * 64, sizeof v, v);
            glBindTexture(GL_TEXTURE_2D, t[d & 3]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glUniform1i(lc, 0);
            glEnable(GL_SCISSOR_TEST);
            glDisable(GL_SCISSOR_TEST);
            glDrawArrays(GL_TRIANGLE_STRIP, (d % 64) * 4, 4);
        }
        rs_gfx_present(ctx);
    }
    unsigned char sync[4];
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sync);  // waits for the GPU
    double ms = now_ms() - t0, cpu = cpu_ms() - c0;
    printf("%s: %d frames x %d draws (%s): %.3f ms/frame wall, %.2f us/draw, cpu %.3f us/draw\n", g_backend,
           frames, draws, subdata ? "glBufferSubData per draw" : "static buffer", ms / frames,
           ms * 1000 / frames / draws, cpu * 1000 / frames / draws);
    rs_gfx_make_current(NULL);
    rs_gfx_destroy(ctx);
    return 0;
}


// Every case in one process on the current backend, then the API coverage:
// all of the game's imports must have been called.
static int run_all(void) {
    for (int i = 0; i < N_CASES; i++) {
        g_dump_len = 0;
        g_vbo = 0;
        run_case(&kCases[i], NULL);
    }
    struct rs_gl_stat st[512];
    int n = rs_gl_stats(NULL), used = 0, game = 0;
    if (n > 512)
        n = 512;
    rs_gl_stats(st);
    // The game's imports come first in the table (game-gl-imports.txt).
    for (int i = 0; i < n && i < RS_GL_GAME_COUNT; i++) {
        game++;
        if (st[i].calls)
            used++;
        else
            printf("UNCALLED %s\n", st[i].name);
    }
    printf("COVERAGE %d/%d game GL imports called\n", used, game);
    check(used == game, "every game import was called");
    printf("all on %s: %d passed, %d failed\n", g_backend, passed, failed);
    return failed != 0;
}

int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "--all"))
        return run_all();
    if (argc >= 2 && !strcmp(argv[1], "--bench"))
        return bench(argc > 2 ? atoi(argv[2]) : 200, argc > 3 ? atoi(argv[3]) : 500, argc > 4 ? atoi(argv[4]) : 1);
    if (argc >= 2 && !strcmp(argv[1], "--list")) {
        for (int i = 0; i < N_CASES; i++)
            printf("%s\n", kCases[i].name);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--compare")) {
        const test_case *c = find_case(argv[2]);
        if (!c) {
            fprintf(stderr, "no case %s\n", argv[2]);
            return 2;
        }
        return compare(argv[0], c);
    }
    if (argc >= 2) {
        const test_case *c = find_case(argv[1]);
        if (!c) {
            fprintf(stderr, "no case %s\n", argv[1]);
            return 2;
        }
        const char *dump_path = argc >= 4 && !strcmp(argv[2], "--dump") ? argv[3] : NULL;
        return run_case(c, dump_path);
    }
    fprintf(stderr, "usage: %s <case> [--dump FILE] | --compare <case> | --list\n", argv[0]);
    return 2;
}
