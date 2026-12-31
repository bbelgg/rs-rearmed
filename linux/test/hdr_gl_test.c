// HDR's OpenGL (src/hdr.h), with no game and no HDR screen: RS_HDR_TEST says what the screen would be, on SDL's
// offscreen driver, and the window's values are read back and turned into nits.
//
//   hdr_gl_test formulas      rsp_hdr.h's formulas in its shaders, drawn into floats, against the same in C
//   hdr_gl_test auto | glow [lp]
//       a frame made as the games make theirs (a stage in a texture of the render size, one draw of it into the back
//       buffer, the highway's lights added over it, text), through the Mac game's way into the window, or Learn &
//       Play's (lp): what is above white and what isn't, in nits, with a mod's overlay and colour grade over it; the
//       screen's way through the end: PQ, or a gamma where RS_HDR_BITS=8; a render scale (RS_METAL_SCALE)
//       With HDR_TEST_VULKAN=1 the same frames on the Vulkan renderer (shims/opengl/src/vk/vk_hdr.c), its values read as it
//       shows them
//   hdr_gl_test off           RS_HDR not set: the window as without HDR, and none of it in the game's OpenGL
//   hdr_gl_test window        a white window, as RS_HDR has it, for a second (test_hdr.py's, on its compositor)
//
// prints "N passed, 0 failed"; linux/Makefile's check-hdr runs it in each way, with and without multisampling.
#include "gl_api.h"
#include "rs_gfx.h"

#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hdr.h"
#include "rs_overlay.h"
#include "rsl.h"
#include "rsl_sdl.h"
#include "rsl_vk.h"

void rsp_overlay_run(int width, int height);  // rsp_overlay.c

#define GL_RGBA 0x1908
#define GL_RGBA8 0x8058
#define GL_RGBA16F 0x881A
#define GL_RGBA32F 0x8814
#define GL_R8 0x8229
#define GL_RED 0x1903
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_ATTACHMENT 0x8D20
#define GL_RENDERBUFFER 0x8D41
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_ARRAY_BUFFER 0x8892
#define GL_STATIC_DRAW 0x88E4
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_LINK_STATUS 0x8B82
#define GL_BLEND 0x0BE2
#define GL_DEPTH_TEST 0x0B71
#define GL_ALWAYS 0x0207
#define GL_ONE 1
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_SCISSOR_TEST 0x0C11
#define GL_FRAGMENT_PROGRAM_ARB 0x8804
#define GL_VERTEX_PROGRAM_ARB 0x8620
#define GL_PROGRAM_FORMAT_ASCII_ARB 0x8875

enum { W = 640, H = 360 };                // the window
static int g_gw = W, g_gh = H;            // the size the game renders at (RS_METAL_SCALE)

static rs_gfx_context *g_vk;             // the Vulkan renderer's window; NULL: OpenGL's
static int g_vulkan;

static int passed, failed;
static void check(int ok, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void check(int ok, const char *format, ...) {
  if (ok) {
    passed++;
    return;
  }
  failed++;
  va_list a;
  va_start(a, format);
  printf("FAIL ");
  vprintf(format, a);
  printf("\n");
  va_end(a);
}

// The driver's own, past libRSOpenGL
static void (*d_bind)(GLenum, GLuint);
static void (*d_read)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
static GLenum (*d_error)(void);

static GLuint program(const char *vertex, const char *fragment) {
  GLuint p = glCreateProgram(), s[2] = {glCreateShader(GL_VERTEX_SHADER), glCreateShader(GL_FRAGMENT_SHADER)};
  const GLchar *text[2] = {vertex, fragment};
  for (int k = 0; k < 2; k++) {
    glShaderSource(s[k], 1, &text[k], NULL);
    glCompileShader(s[k]);
    glAttachShader(p, s[k]);
  }
  glBindAttribLocation(p, 0, "a_pos");
  glLinkProgram(p);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  char log[1000] = "";
  if (!ok) glGetProgramInfoLog(p, sizeof log, NULL, log);
  check(ok, "a program links: %s", log);
  return p;
}

static const char *k_vertex = "#version 120\nattribute vec2 a_pos;\nvarying vec2 v_uv;\n"
                              "void main() { v_uv = a_pos * 0.5 + 0.5; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";

static void quad(void) {
  static GLuint vbo;
  if (!vbo) {
    static const GLfloat v[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
  }
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static GLuint texture(GLint internal, int w, int h, GLenum type, const void *px, GLint filter) {
  GLuint t = 0;
  glGenTextures(1, &t);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, GL_RGBA, type, px);
  return t;
}

// --- the formulas ---
static float off(float got, float want) { return fabsf(got - want) / fmaxf(fabsf(want), 1e-3f); }

static void formulas(void) {
  // a row of pixels, each a value of the game's: 0 to 4 in the first half, small ones in the second
  enum { N = 512 };
  static float in[N * 4], out[N * 4];
  for (int k = 0; k < N; k++) {
    float v = k < N / 2 ? 4.0f * (float)k / (N / 2) : powf(10, -4.0f * (float)(k - N / 2) / (N / 2));
    in[k * 4] = v, in[k * 4 + 1] = v * 0.7f, in[k * 4 + 2] = v * 0.2f, in[k * 4 + 3] = 1;
  }
  GLuint from = texture(GL_RGBA32F, N, 1, GL_FLOAT, in, GL_NEAREST), to = texture(GL_RGBA32F, N, 1, GL_FLOAT, NULL, GL_NEAREST);
  GLuint fbo = 0;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, to, 0);
  glViewport(0, 0, N, 1);
  glBindTexture(GL_TEXTURE_2D, from);
  static const rsp_hdr_screen screens[] = {{200, 800}, {203, 0}, {80, 100}};
  GLuint p = program(k_vertex, RSP_HDR_END_FS);
  for (int s = 0; s < 3; s++) {
    rsp_hdr_plan plan = rsp_hdr_plan_for(&screens[s], &screens[s]);
    if (plan.peak < 101) plan = rsp_hdr_plan_for(&screens[s], &(rsp_hdr_screen){90, 100});
    for (int kind = RSP_HDR_ORDINARY; kind <= RSP_HDR_GAMMA; kind++) {
      glUseProgram(p);
      glUniform1i(glGetUniformLocation(p, "u_frame"), 0);
      glUniform1f(glGetUniformLocation(p, "u_room"), plan.room);
      glUniform1f(glGetUniformLocation(p, "u_scale"), kind == RSP_HDR_PQ ? plan.pq_white : plan.white / plan.peak);
      glUniform1f(glGetUniformLocation(p, "u_step"), 0);
      glUniform1f(glGetUniformLocation(p, "u_kind"), (GLfloat)kind);
      quad();
      glReadPixels(0, 0, N, 1, GL_RGBA, GL_FLOAT, out);
      float worst = 0;
      for (int k = 0; k < N; k++) {
        float n[3], want[3];
        rsp_hdr_nits(in + k * 4, &plan, n);
        for (int c = 0; c < 3; c++) want[c] = n[c] * plan.pq_white / plan.white;
        const float to2020[3] = {0.627404f * want[0] + 0.329283f * want[1] + 0.043313f * want[2],
                                 0.069097f * want[0] + 0.919540f * want[1] + 0.011362f * want[2],
                                 0.016391f * want[0] + 0.088013f * want[1] + 0.895595f * want[2]};
        for (int c = 0; c < 3; c++) {
          float w = kind == RSP_HDR_PQ ? rsp_pq_encode(to2020[c]) : kind == RSP_HDR_GAMMA ? powf(n[c] / plan.peak, 1 / 2.2f)
                                                                                         : fminf(in[k * 4 + c], 1);
          worst = fmaxf(worst, fabsf(out[k * 4 + c] - w));
        }
      }
      check(worst < 1.0f / 4096, "the end in a shader, kind %d on screen %d: off by %g, a quarter of a 10-bit step at most",
            kind, s, worst);
    }
  }
  // the lift, over a mean of one value
  p = program(k_vertex, RSP_HDR_LIFT_FS);
  for (float mean = 0; mean < 1; mean += 0.13f) {
    const float m[4] = {mean, mean, mean, 1};
    glActiveTexture(GL_TEXTURE0 + 1);
    GLuint wide = 0;
    glGenTextures(1, &wide);
    glBindTexture(GL_TEXTURE_2D, wide);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1, 1, 0, GL_RGBA, GL_FLOAT, m);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "u_frame"), 0);
    glUniform1i(glGetUniformLocation(p, "u_mean"), 1);
    glUniform2f(glGetUniformLocation(p, "u_mean_size"), 1, 1);
    glUniform1f(glGetUniformLocation(p, "u_top"), 2.5f);
    glUniform1f(glGetUniformLocation(p, "u_noise"), 0);
    quad();
    glReadPixels(0, 0, N, 1, GL_RGBA, GL_FLOAT, out);
    float worst = 0;
    for (int k = 0; k < N; k++) {
      float gain = powf(rsp_hdr_lift(in[k * 4], mean, 2.5f), 1 / 2.2f);
      for (int c = 0; c < 3; c++) worst = fmaxf(worst, off(out[k * 4 + c], in[k * 4 + c] * gain));
    }
    check(worst < 2e-3f, "the lift in a shader, over a mean of %.2f: %.3f%% off", mean, worst * 100);
    if (!mean) {  // with the noise before it, a red lamp's other channels stay at 0: a scaler takes powers of them
      static float red[N * 4];
      for (int k = 0; k < N; k++) red[k * 4] = 0.9f, red[k * 4 + 3] = 1;
      GLuint lamp = texture(GL_RGBA32F, N, 1, GL_FLOAT, red, GL_NEAREST);
      glUniform1f(glGetUniformLocation(p, "u_noise"), 1.0f / 255);
      quad();
      glReadPixels(0, 0, N, 1, GL_RGBA, GL_FLOAT, out);
      float least = 0, most = 0;
      for (int k = 0; k < N * 4; k++) least = fminf(least, out[k]), most = fmaxf(most, k % 4 % 3 ? out[k] : 0);
      check(least >= 0 && most > 0 && most < 0.004f, "a red lamp's green and blue with the noise: %g to %g", least, most);
      glDeleteTextures(1, &lamp);
      glBindTexture(GL_TEXTURE_2D, from);
    }
    glDeleteTextures(1, &wide);
  }
  // the mean: 8 x 8 pixels a pixel, exactly
  enum { S = 64 };
  static float big[S * S * 4], small[8 * 8 * 4];
  for (int k = 0; k < S * S * 4; k++) big[k] = (float)((k * 7919u) % 1000u) / 800.0f;
  GLuint src = texture(GL_RGBA32F, S, S, GL_FLOAT, big, GL_LINEAR), dst = texture(GL_RGBA32F, 8, 8, GL_FLOAT, NULL, GL_LINEAR);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);
  glViewport(0, 0, 8, 8);
  glBindTexture(GL_TEXTURE_2D, src);
  p = program(k_vertex, RSP_HDR_MEAN_FS);
  glUseProgram(p);
  glUniform2f(glGetUniformLocation(p, "u_step"), 0.25f / 8, 0.25f / 8);
  glUniform1f(glGetUniformLocation(p, "u_first"), 0);
  quad();
  glReadPixels(0, 0, 8, 8, GL_RGBA, GL_FLOAT, small);
  float worst = 0;
  for (int y = 0; y < 8; y++)
    for (int x = 0; x < 8; x++) {
      double sum = 0;
      for (int j = 0; j < 8; j++)
        for (int i = 0; i < 8; i++) sum += big[((y * 8 + j) * S + x * 8 + i) * 4];
      worst = fmaxf(worst, fabsf(small[(y * 8 + x) * 4] - (float)(sum / 64)));
    }
  check(worst < 2e-3f, "the wide mean: off by %g", worst);
}

// --- a game's frame ---
typedef struct {
  float rgb[3], a;
} colour;

// A rectangle of the target (from its bottom left) in one colour, as a program of the game's writes it: a GLSL one, or
// an ARB fragment program (the Mac game's), whose colour and alpha can be anything
static void box(int x, int y, int w, int h, colour c, int arb) {
  if (g_vulkan) arb = 0;  // (it gets GLSL alone: Cg's)
  static GLuint glsl, vp, fp;
  if (!glsl) {
    glsl = program(k_vertex, "#version 120\nuniform vec4 u_c;\nvoid main() { gl_FragColor = u_c; }\n");
    if (!g_vulkan) {
      static const char vs[] = "!!ARBvp1.0\nMOV result.position, vertex.attrib[0];\nEND\n";
      static const char fs[] = "!!ARBfp1.0\n# result.color in a comment\nPARAM c = program.local[0];\nTEMP R0;\n"
                             "MOV R0, c;\nMOV result.color.xyz, R0;\nMOV result.color.w, R0.w;\nEND\n";
    glGenProgramsARB(1, &vp);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, vp);
    glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(vs), vs);
    glGenProgramsARB(1, &fp);
    glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, fp);
    glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(fs), fs);
    }
  }
  glEnable(GL_SCISSOR_TEST);
  glScissor(x * g_gw / W, y * g_gh / H, w * g_gw / W, h * g_gh / H);
  if (arb) {
    glUseProgram(0);
    glEnable(GL_VERTEX_PROGRAM_ARB), glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, vp), glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, fp);
    const GLfloat v[4] = {c.rgb[0], c.rgb[1], c.rgb[2], c.a};
    glProgramLocalParameter4fvARB(GL_FRAGMENT_PROGRAM_ARB, 0, v);
  } else {
    glUseProgram(glsl);
    const GLfloat v[4] = {c.rgb[0], c.rgb[1], c.rgb[2], c.a};
    glUniform4fv(glGetUniformLocation(glsl, "u_c"), 1, v);
  }
  quad();
  if (arb) glDisable(GL_VERTEX_PROGRAM_ARB), glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDisable(GL_SCISSOR_TEST);
}

static struct {
  GLuint stage, stage_fbo, stage_depth;    // the scene, with a depth
  GLuint corrected, corrected_fbo, curve;  // the menus' colour correction
  GLuint back, back_fbo, back_depth;       // Learn & Play's Direct3D back buffer
  GLuint half, half_fbo;                   // the glow of what is drawn over the stage
  GLuint video;                            // a lesson's
  GLuint copy, correct, halve;             // programs
} g;

static GLuint target_of(GLuint *tex, GLuint *depth, int w, int h) {
  GLuint fbo = 0;
  *tex = texture(GL_RGBA8, w, h, GL_UNSIGNED_BYTE, NULL, GL_LINEAR);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
  if (depth) {
    glGenRenderbuffers(1, depth);
    glBindRenderbuffer(GL_RENDERBUFFER, *depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, g_gw, g_gh);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, *depth);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, *depth);
  }
  check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == 0x8CD5, "a target of the game's is complete");
  return fbo;
}
static GLuint target(GLuint *tex, GLuint *depth, int part) { return target_of(tex, depth, g_gw / part, g_gh / part); }

// A lesson's video, warm all over, as each game has it: its picture given whole, or its three planes, the two of colour
// half as wide and high, drawn into one picture
static void video(int lp) {
  enum { VW = 1024, VH = 576 };
  static const unsigned char warm[3] = {255, 178, 102};
  static unsigned char px[VW * VH * 4];
  if (lp) {
    for (int k = 0; k < VW * VH * 4; k++) px[k] = k % 4 < 3 ? warm[k % 4] : 255;
    g.video = texture(GL_RGBA8, VW, VH, GL_UNSIGNED_BYTE, NULL, GL_LINEAR);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VW, VH, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return;
  }
  GLuint planes[3], fbo = target_of(&g.video, NULL, VW, VH);
  GLuint p = program(k_vertex, "#version 120\nuniform sampler2D u_y, u_r, u_b;\nvarying vec2 v_uv;\nvoid main() {\n"
                               "  gl_FragColor = vec4(texture2D(u_y, v_uv).r, texture2D(u_r, v_uv).r, texture2D(u_b, v_uv).r, 1.0);\n}\n");
  glUseProgram(p);
  static const char *const names[3] = {"u_y", "u_r", "u_b"};
  for (int k = 0; k < 3; k++) {
    memset(px, warm[k], sizeof px);
    planes[k] = texture(GL_RGBA8, 1, 1, GL_UNSIGNED_BYTE, NULL, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, k ? VW / 2 : VW, k ? VH / 2 : VH, 0, GL_RED, GL_UNSIGNED_BYTE, px);
    glUniform1i(glGetUniformLocation(p, names[k]), k);
  }
  for (int k = 2; k >= 0; k--) glActiveTexture(GL_TEXTURE0 + (GLenum)k), glBindTexture(GL_TEXTURE_2D, planes[k]);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, VW, VH);
  glDisable(GL_BLEND);
  quad();
}

static void set_up(int lp) {
  g.stage_fbo = target(&g.stage, &g.stage_depth, 1);
  g.corrected_fbo = target(&g.corrected, NULL, 1);
  g.half_fbo = target(&g.half, NULL, 2);
  static unsigned char curve[256 * 4];
  for (int k = 0; k < 256; k++) curve[k * 4] = curve[k * 4 + 1] = curve[k * 4 + 2] = (unsigned char)k, curve[k * 4 + 3] = 255;
  g.curve = texture(GL_RGBA8, 256, 1, GL_UNSIGNED_BYTE, curve, GL_NEAREST);
  g.copy = program(k_vertex, "#version 120\nuniform sampler2D u_t;\nvarying vec2 v_uv;\n"
                             "/* void main in a comment */\nvoid main() { gl_FragColor = texture2D(u_t, v_uv); }\n");
  g.correct = program(k_vertex, "#version 120\nuniform sampler2D u_t, u_curve;\nvarying vec2 v_uv;\nvoid main() {\n"
                                "  vec4 c = texture2D(u_t, v_uv);\n"
                                "  gl_FragColor = vec4(c.rgb * 0.5 + texture2D(u_curve, vec2(0.001, 0.5)).rgb, c.a);\n}\n");
  glUseProgram(g.correct);
  glUniform1i(glGetUniformLocation(g.correct, "u_curve"), 1);
  g.halve = program(k_vertex, "#version 120\nuniform sampler2D u_t;\nvarying vec2 v_uv;\n"
                              "void main() { gl_FragColor = texture2D(u_t, v_uv) * 0.5; }\n");
  video(lp);
}

// Where things are in the frame, from the bottom left, each a box of 40 x 40
enum { LAMP = 40, WARM = 100, ADDED = 160, TEXT = 220, FADED = 280, HALF = 340, NEGATIVE = 400, OVERLAY = 460, GLOW = 520,
       PEG = 580, ROW = 160, SIDE = 40 };

// The texture TEX over the box at X, through the program P
static void picture(GLuint p, GLuint tex, int x) {
  glEnable(GL_SCISSOR_TEST);
  glScissor(x * g_gw / W, ROW * g_gh / H, SIDE * g_gw / W, SIDE * g_gh / H);
  glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, tex);
  glUseProgram(p);
  quad();
  glDisable(GL_SCISSOR_TEST);
}

// The stage's things, into the framebuffer that is bound
static void stage_boxes(void) {
  glDisable(GL_BLEND);
  box(LAMP + 8, ROW + 8, 24, 24, (colour){{1.8f, 1.8f, 1.8f}, 1}, 0);  // a lamp: cut off at white in 8 bits
  box(WARM + 8, ROW + 8, 24, 24, (colour){{1, 0.7f, 0.4f}, 1}, 1);
  box(HALF, ROW, SIDE, SIDE, (colour){{0.5f, 0.5f, 0.5f}, 1}, 0);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  box(FADED, ROW, SIDE, SIDE, (colour){{0.5f, 0.5f, 0.5f}, 24}, 1);  // an alpha of 24, as some of the game's write
  box(NEGATIVE, ROW, SIDE, SIDE, (colour){{-1.3f, 0.5f, 0.5f}, 1}, 1);
  glDisable(GL_BLEND);
}

// The menus' colour correction on the way, or as the last draw of the stage (without depth of field); the stage drawn into
// the back buffer itself; a video on the stage
enum { PLAIN, CORRECTED, CORRECTED_LAST, DIRECT, VIDEO };
static void frame(int how, float ground) {
  glBindFramebuffer(GL_FRAMEBUFFER, how == DIRECT ? g.back_fbo : g.stage_fbo);
  glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glViewport(0, 0, g_gw, g_gh);
  glClearColor(ground, ground, ground, 1);
  glClear(0x4500);
  stage_boxes();
  if (how == VIDEO) picture(g.copy, g.video, HALF);
  GLuint stage = g.stage;
  if (how == CORRECTED) {
    glBindFramebuffer(GL_FRAMEBUFFER, g.corrected_fbo);
    glActiveTexture(GL_TEXTURE0 + 1), glBindTexture(GL_TEXTURE_2D, g.curve);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, stage);
    glUseProgram(g.correct);
    quad();
    stage = g.corrected;
  }
  if (how != DIRECT) {  // into the back buffer
    glBindFramebuffer(GL_FRAMEBUFFER, g.back_fbo);
    if (g.back_fbo) glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glClear(0x4500);
    if (how == CORRECTED_LAST) glActiveTexture(GL_TEXTURE0 + 1), glBindTexture(GL_TEXTURE_2D, g.curve);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, stage);
    glUseProgram(how == CORRECTED_LAST ? g.correct : g.copy);
    if (g.back_fbo) glEnable(GL_DEPTH_TEST), glDepthFunc(GL_ALWAYS);  // (Learn & Play's: such a draw stays in its target)
    quad();
    glDisable(GL_DEPTH_TEST);
  }
  // over the stage, as the tuner's lit peg: a glow brighter than white in a target of its own, added by half
  glBindFramebuffer(GL_FRAMEBUFFER, g.half_fbo);
  glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glDisable(GL_BLEND);
  int gw = g_gw, gh = g_gh;
  g_gw /= 2, g_gh /= 2;
  glViewport(0, 0, g_gw, g_gh);
  box(PEG - 4, ROW - 4, SIDE + 8, SIDE + 8, (colour){{1.8f, 1.4f, 0}, 1}, 1);
  g_gw = gw, g_gh = gh;
  glBindFramebuffer(GL_FRAMEBUFFER, g.back_fbo);
  if (g.back_fbo) glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glViewport(0, 0, g_gw, g_gh);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  picture(g.halve, g.half, PEG);
  // the highway: a light added to what is there; the text, white, whose alpha is past 1
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  box(ADDED, ROW, SIDE, SIDE, (colour){{0.8f, 0.8f, 0.8f}, 1}, 0);
  box(ADDED, ROW, SIDE, SIDE, (colour){{0.7f, 0.7f, 0.7f}, 1}, 1);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  box(TEXT, ROW, SIDE, SIDE, (colour){{1, 1, 1}, 3}, 0);
  box(GLOW, ROW, SIDE, SIDE, (colour){{2, 1, 0.5f}, 1}, 1);  // the highway's own shader above white
  glDisable(GL_BLEND);
}

// --- what comes out ---
static float g_px[W * H * 4];
static int g_ww = W, g_wh = H;
static void read_window(void) {
  if (g_vk) {  // (16 bits a value, the top row first)
    int w = 0, h = 0;
    unsigned short *px = (unsigned short *)rsl_gfx.read_shown(g_vk, &w, &h);
    check(px && w == g_ww && h == g_wh, "the frame shown is read back (%d x %d)", w, h);
    for (int y = 0; px && y < g_wh; y++)
      for (int k = 0; k < g_ww * 3; k++)
        g_px[((g_wh - 1 - y) * g_ww + k / 3) * 4 + k % 3] = (float)px[y * g_ww * 3 + k] / 65535;
    free(px);
    return;
  }
  d_bind(GL_FRAMEBUFFER, 0);
  d_read(0, 0, g_ww, g_wh, GL_RGBA, GL_FLOAT, g_px);
}

// The light of the box at X in nits, its 709 channels, the mean of its middle
static void nits(int x, float out[3]) {
  char text[160];
  float white, signal, end;
  char kind[16];
  sscanf(rsl_hdr_values(text, sizeof text), "hdr %15s white %f peak %*f signal-white %f signal-peak %*f end %f", kind, &white,
         &signal, &end);
  double sum[3] = {0, 0, 0};
  int n = 0;
  for (int j = (ROW + 12) * g_wh / H; j < (ROW + 28) * g_wh / H; j++)
    for (int i = (x + 12) * g_ww / W; i < (x + 28) * g_ww / W; i++, n++) {
      const float *p = g_px + ((size_t)j * (size_t)g_ww + (size_t)i) * 4;
      float c[3];
      for (int k = 0; k < 3; k++)
        c[k] = !strcmp(kind, "pq") ? rsp_pq_decode(p[k]) * white / signal
               : powf(p[k], 2.2f) * (!strcmp(kind, "gamma") ? end : white);
      if (!strcmp(kind, "pq")) {
        const float r = 1.660491f * c[0] - 0.587641f * c[1] - 0.072850f * c[2],
                    gr = -0.124550f * c[0] + 1.132900f * c[1] - 0.008349f * c[2],
                    b = -0.018151f * c[0] - 0.100579f * c[1] + 1.118730f * c[2];
        c[0] = r, c[1] = gr, c[2] = b;
      }
      for (int k = 0; k < 3; k++) sum[k] += c[k];
    }
  for (int k = 0; k < 3; k++) out[k] = (float)(sum[k] / n);
}

static rsp_hdr_plan g_plan;
static void expect(int x, const char *what, float r, float gr, float b, float gain) {
  float got[3], want[3], v[3] = {r, gr, b};
  float k = powf(gain, 1 / 2.2f);
  for (int c = 0; c < 3; c++) v[c] *= k;
  rsp_hdr_nits(v, &g_plan, want);
  nits(x, got);
  int ok = 1;
  for (int c = 0; c < 3; c++) ok &= fabsf(got[c] - want[c]) <= fmaxf(0.02f * want[c], 0.012f * fmaxf(want[0], fmaxf(want[1], want[2]))) + 0.3f;
  check(ok, "%s: %.1f %.1f %.1f nits, not %.1f %.1f %.1f", what, got[0], got[1], got[2], want[0], want[1], want[2]);
  if (getenv("HDR_TEST_SAY")) printf("%s: %.1f %.1f %.1f nits (%.1f %.1f %.1f)\n", what, got[0], got[1], got[2], want[0], want[1], want[2]);
}

static void overlay(rs_overlay_frame *f, void *user) {
  (void)user;
  int w = f->width, h = f->height;
  rs_overlay_fill_rect(f, (float)(OVERLAY * w / W), (float)(h - (ROW + SIDE) * h / H), (float)(SIDE * w / W), (float)(SIDE * h / H), 0xffffffff);
}

static rs_gfx_context *g_ctx;
static void show(void *user, unsigned tex, int w, int h) {
  (void)user;
  const int r[4] = {0, 0, g_ww, g_wh};
  rsl_hdr_show(tex, w, h, r, g_ww, g_wh);
  read_window();
  rsl_hdr_before_swap();
  rsl_hdr_after_show();
}

static void one_frame(int lp, int how, float ground) {
  if (g_vk && !lp) {  // (shell.c)
    rsl_gfx.resize(g_vk, g_gw, g_gh);
    g.back_fbo = 0;
    frame(how, ground);
    rsl_gfx.scene_end(g_vk, g_ww, g_wh);
    rsp_overlay_run(g_ww, g_wh);
    rsl_vk_grade(g_vk);
    rsl_gfx.present(g_vk);
    read_window();
    return;
  }
  if (!lp) {
    rsl_hdr_begin(g_ww, g_wh);
    g.back_fbo = 0;
    frame(how, ground);
    rsl_hdr_end(g_ww, g_wh);
    read_window();
    rsl_hdr_before_swap();
    return;
  }
  frame(how, ground);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);  // Present: the back buffer into framebuffer 0, and the mods' overlay
  glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, g.back);
  glUseProgram(g.copy);
  quad();
  rsp_overlay_run(W, H);
  if (g_vk) rsl_vk_grade(g_vk);
  rs_gfx_present(g_ctx);
  if (g_vk) read_window();
}

static void frames(int glow, int lp) {
  if (!g_vk) rsl_hdr_gl_start();
  if (lp) {
    g_ctx = g_vk ? g_vk : rs_gfx_create_current(W, H, show, NULL);
    check(g_ctx != NULL, "a context over the window's");
    g.back_fbo = target(&g.back, &g.back_depth, 1);
    rs_gfx_back_texture(g_ctx, g.back, W, H);
  } else {
    g_gw = (int)lround(W * rsl_render_scale()), g_gh = (int)lround(H * rsl_render_scale());
    if (g_vk) rsl_gfx.resize(g_vk, g_gw, g_gh);
    else rsl_hdr_begin(g_ww, g_wh);  // (the frame's size is known before the game makes its targets, as a window's is)
  }
  set_up(lp);
  rs_overlay_register(overlay, NULL);
  const rsp_hdr_screen screen = {200, 800}, none = {0, 0};
  g_plan = rsp_hdr_plan_for(&screen, &none);
  float top = g_plan.top;
  for (int k = 0; k < 3; k++) one_frame(lp, PLAIN, 0.1f);
  float lamp = glow ? 1.8f : 1, added = 0.1f + 0.8f + 0.7f;
  expect(LAMP, "a lamp on the stage", lamp, lamp, lamp, top);
  expect(WARM, "a warm lamp on the stage, its hue", 1, 0.7f, 0.4f, top);
  expect(HALF, "the stage below white", 0.5f, 0.5f, 0.5f, 1);
  expect(ADDED, "the highway's lights added up", added, added, added, 1);
  expect(TEXT, "text", 1, 1, 1, 1);
  expect(FADED, "a colour with an alpha of 24", 0.5f, 0.5f, 0.5f, 1);
  expect(NEGATIVE, "a colour below 0", 0, 0.5f, 0.5f, 1);
  expect(GLOW, "one light of the highway above white", 1, 1, 0.5f, 1);
  expect(PEG, "a lit peg's glow, its hue", 0.6f, 0.6f, 0.1f, 1);
  expect(OVERLAY, "a mod's overlay", 1, 1, 1, 1);
  expect(OVERLAY, "a mod's overlay at ordinary white", 1, 1, 1, 1);
  // a picture bright all over is not lifted
  one_frame(lp, PLAIN, 0.9f);
  one_frame(lp, PLAIN, 0.9f);
  expect(HALF, "a dark place in a bright picture", 0.5f, 0.5f, 0.5f, 1);
  expect(WARM, "a lamp in a bright picture", 1, 0.7f, 0.4f, 1);
  // the menus' colour correction gets the scene cut off at white: half of it, not of 1.8
  one_frame(lp, CORRECTED, 0.1f);
  one_frame(lp, CORRECTED, 0.1f);
  expect(LAMP, "a lamp through the colour correction", 0.5f, 0.5f, 0.5f, 1);
  one_frame(lp, CORRECTED_LAST, 0.1f);
  one_frame(lp, CORRECTED_LAST, 0.1f);
  expect(LAMP, "a lamp through the colour correction into the back buffer", 0.5f, 0.5f, 0.5f, 1);
  expect(TEXT, "text after it", 1, 1, 1, 1);
  // a stage with a video on it is not lifted; half a second after it, it is again
  one_frame(lp, VIDEO, 0.1f);
  expect(HALF, "a lesson's video", 1, 0.7f, 0.4f, 1);
  expect(LAMP, "a lamp beside it", 1, 1, 1, 1);
  expect(WARM, "a warm lamp beside it", 1, 0.7f, 0.4f, 1);
  expect(TEXT, "text over it", 1, 1, 1, 1);
  expect(GLOW, "one light of the highway above white, over it", 1, 1, 0.5f, 1);
  one_frame(lp, PLAIN, 0.1f);
  expect(WARM, "a warm lamp just after it", 1, 0.7f, 0.4f, 1);
  for (int k = 0; k < 32; k++) one_frame(lp, PLAIN, 0.1f);
  expect(WARM, "a warm lamp half a second after it", 1, 0.7f, 0.4f, top);
  // a stage drawn into the back buffer itself: nothing marks its end, and it isn't lifted
  one_frame(lp, DIRECT, 0.1f);
  one_frame(lp, DIRECT, 0.1f);
  expect(LAMP, "a lamp drawn into the back buffer itself", lamp, lamp, lamp, 1);
  expect(TEXT, "text over it", 1, 1, 1, 1);
  // a mod's grade: every colour to half its value, whatever is above white with it
  static float cube[2 * 2 * 2 * 4];
  for (int k = 0; k < 8; k++)
    for (int c = 0; c < 4; c++) cube[k * 4 + c] = c == 3 ? 1 : (k >> c & 1) ? 0.5f : 0;
  rs_picture_grade(cube, 2);
  one_frame(lp, PLAIN, 0.1f);
  one_frame(lp, PLAIN, 0.1f);
  expect(TEXT, "text, graded", 0.5f, 0.5f, 0.5f, 1);
  expect(ADDED, "the highway's lights, graded", added / 2, added / 2, added / 2, 1);
  // (rsp_overlay.c asks of Apple's own pixel store, which Mesa has not got: a frame without it)
  rs_overlay_unregister(overlay, NULL);
  while (d_error && d_error()) {}
  one_frame(lp, CORRECTED, 0.1f);
  one_frame(lp, PLAIN, 0.1f);
  check(!d_error || d_error() == 0, "no OpenGL error");
}

// RS_HDR not set
static void ordinary(void) {
  check(!rsl_hdr_asked() && !rsl_hdr_on(), "HDR is off");
  GLint red = 0;
  SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &red);
  check(red == 8, "the window has 8 bits a colour (%d)", (int)red);
  g.stage_fbo = target(&g.stage, &g.stage_depth, 1);
  int (*format)(void) = (int (*)(void))rsl_gl_lib_fn("rs_system_gl_back_format");
  check(format && format() == GL_RGBA8, "the game's back buffer has 8 bits a colour");
  box(0, 0, W, H, (colour){{1.8f, -1, 0.5f}, 24}, 1);
  float px[4];
  glReadPixels(8, 8, 1, 1, GL_RGBA, GL_FLOAT, px);
  check(px[0] == 1 && px[1] == 0 && fabsf(px[2] - 0.5f) < 0.003f && px[3] == 1, "a target of the game's cuts off at white: %g %g %g %g",
        px[0], px[1], px[2], px[3]);
}

// A window's frames with nothing of HDR's in them but its description: white, in the way of the ordinary shell
static int window_frames(SDL_Window *window) {
  *(void **)&d_bind = SDL_GL_GetProcAddress("glBindFramebuffer");
  void (*color)(GLfloat, GLfloat, GLfloat, GLfloat) = NULL;
  void (*clear)(GLbitfield) = NULL;
  *(void **)&color = SDL_GL_GetProcAddress("glClearColor");
  *(void **)&clear = SDL_GL_GetProcAddress("glClear");
  GLint red = 0;
  SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &red);
  for (int k = 0; k < 60; k++) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {}
    color(1, 1, 1, 1);
    clear(0x4000);
    rsl_hdr_before_swap();
    SDL_GL_SwapWindow(window);
    SDL_Delay(10);
  }
  printf("window: %d bits\n", (int)red);
  return 0;
}

static void *function(const char *name) { return dlsym(RTLD_DEFAULT, name); }

// The Vulkan renderer's window: white frames, or those of frames()
static int vulkan(const char *mode, int lp, int only_window) {
  if (!SDL_Init(SDL_INIT_VIDEO)) return printf("FAIL no video: %s\n", SDL_GetError()), 1;
  SDL_Window *window = rsl_vk_chosen(function) ? rsl_vk_window("hdr_gl_test", W, H, 0) : NULL;
  g_vk = window ? rsl_vk_context(window, W, H, NULL) : NULL;
  if (!g_vk) return printf("FAIL no Vulkan window\n"), 1;
  for (int k = 0; only_window && k < 60; k++) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {}
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(1, 1, 1, 1);
    glClear(0x4000);
    rsl_gfx.scene_end(g_vk, W, H);
    rsl_gfx.present(g_vk);
    SDL_Delay(10);
  }
  if (!only_window) {
    check(rsl_hdr_on(), "HDR is on");
    if (rsl_hdr_on()) frames(!strcmp(mode, "glow"), lp);
    printf("Vulkan, %s%s: %d passed, %d failed\n", mode, lp ? " lp" : "", passed, failed);
  }
  rs_gfx_destroy(g_vk);
  return failed != 0;
}

int main(int argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "formulas";
  int lp = argc > 2 && !strcmp(argv[2], "lp"), hdr = !strcmp(mode, "auto") || !strcmp(mode, "glow");
  setenv("SDL_VIDEODRIVER", "offscreen", 0);
  g_vulkan = getenv("HDR_TEST_VULKAN") != NULL;
  setenv("RS_GL_BACKEND", g_vulkan ? "vulkan" : "gl", 1);
  int only_window = !strcmp(mode, "window");
  if (!only_window) unsetenv("RS_HDR"), unsetenv("RS_METAL_COLORS");
  if (hdr) setenv("RS_HDR", mode, 1), setenv("RS_HDR_TEST", "200,800", 1);
  if (g_vulkan) return vulkan(mode, lp, only_window);
  SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
  if (!SDL_Init(SDL_INIT_VIDEO)) return printf("FAIL no video: %s\n", SDL_GetError()), 1;
  SDL_GLContext context = NULL;
  SDL_Window *window = rsl_hdr_create_window("hdr_gl_test", W, H, SDL_WINDOW_OPENGL, &context);
  if (window && !context) context = SDL_GL_CreateContext(window);
  if (!context || !SDL_GL_MakeCurrent(window, context)) return printf("FAIL no OpenGL context: %s\n", SDL_GetError()), 1;
  rsl_hdr_start(window);
  if (only_window) return window_frames(window);
  *(void **)&d_bind = SDL_GL_GetProcAddress("glBindFramebuffer");
  *(void **)&d_read = SDL_GL_GetProcAddress("glReadPixels");
  *(void **)&d_error = SDL_GL_GetProcAddress("glGetError");
  if (!strcmp(mode, "formulas")) formulas();
  else if (!strcmp(mode, "off")) ordinary();
  else {
    check(rsl_hdr_on(), "HDR is on");
    if (rsl_hdr_on()) frames(!strcmp(mode, "glow"), lp);
  }
  printf("%s%s: %d passed, %d failed\n", mode, lp ? " lp" : "", passed, failed);
  return failed != 0;
}
