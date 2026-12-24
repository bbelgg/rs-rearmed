// What linux/gl/tile_gl.c leaves out for a tile-based graphics chip, on any driver, with no game and no window: a depth
// given up before a clear of all of it, and a target cleared before a draw that covers it. Each case says how often
// that may be done (libRSSystemGL counts it: rs_system_gl_tiles) and what the picture has to be, by the pixel. The
// second half is the draws that must not count as covering: one pixel of the target's old contents missing from the
// picture is a failure. `make -C linux check-gl` runs it with RS_GL_TILES=1, poison (what is given up is filled first:
// a mistake shows on a PC too) and 0.
#define GL_GLEXT_PROTOTYPES
#include <dlfcn.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/gl.h>
#include <GL/glext.h>

#include "../../shims/include/rs_render.h"
#include "rs_gfx.h"

enum { W = 64, H = 48 };
static int passed, failed, on;
static void (*tiles)(unsigned long count[3]);

static void check(int ok, const char *what) {
  passed += ok, failed += !ok;
  if (!ok) printf("FAIL %s\n", what);
}

static int our_library(struct dl_phdr_info *info, size_t size, void *out) {
  (void)size;
  const char *slash = info->dlpi_name ? strrchr(info->dlpi_name, '/') : NULL;
  if (!slash || strcmp(slash, "/libRSSystemGL.so")) return 0;
  snprintf(out, 4096, "%s", info->dlpi_name);
  return 1;
}

static unsigned long count(int i) {
  unsigned long n[3] = {0};
  tiles(n);
  return n[i];
}

static GLuint texture(int w, int h) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glBindTexture(GL_TEXTURE_2D, 0);
  return t;
}

static GLuint program(const char *vertex, const char *fragment) {
  GLuint p = glCreateProgram();
  const char *text[2] = {vertex, fragment};
  for (int i = 0; i < 2; i++) {
    GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
    glShaderSource(s, 1, &text[i], NULL);
    glCompileShader(s);
    glAttachShader(p, s);
    glDeleteShader(s);
  }
  glBindAttribLocation(p, 0, "v");
  glLinkProgram(p);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  check(ok, "a program links");
  return p;
}

// Every pixel of the bound framebuffer from column X0 up to X1 is RGB
static int columns(int x0, int x1, unsigned rgb) {
  unsigned char p[W * H * 4];
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, p);
  for (int y = 0; y < H; y++)
    for (int x = x0; x < x1; x++) {
      const unsigned char *q = p + (y * W + x) * 4;
      if ((unsigned)(q[0] << 16 | q[1] << 8 | q[2]) != rgb) return 0;
    }
  return 1;
}

// Corners from X0 to X1 and from bottom to top, as D3D9's and Gamebryo's full-screen quads are: three floats, z in the
// range, 4 vertices and 6 indices
static void quad_vertices(float x0, float x1, float *v) {
  const float q[12] = {x0, -1, 0, x1, -1, 0, x1, 1, 0, x0, 1, 0};
  memcpy(v, q, sizeof q);
}

static const char k_vertex[] = "#version 120\nattribute vec4 v;\nuniform vec4 vc[2];\nvarying vec4 at;\n"
                               "void main() { at = v * 0.5 + 0.5; gl_Position = v * vc[0] + vc[1]; }\n";
static const char k_vertex_right[] = "#version 120\nattribute vec4 v;\nuniform vec4 vc[2];\nvarying vec4 at;\n"
    "void main() { at = v; gl_Position = v * vc[0] * vec4(0.5, 1.0, 1.0, 1.0) + vc[1] + vec4(0.5, 0.0, 0.0, 0.0); }\n";
static const char k_green[] = "#version 120\nvarying vec4 at;\nuniform vec4 pc;\n"
                              "void main() { gl_FragColor = vec4(0.0, 1.0, pc.x, 1.0); }\n";
static const char k_discard[] = "#version 120\nvarying vec4 at;\nuniform vec4 pc;\n"
                                "void main() { if (at.x < pc.y) discard; gl_FragColor = vec4(0.0, 1.0, pc.x, 1.0); }\n";
static const char k_colourless[] = "#version 120\nvarying vec4 at;\nvoid main() { }\n";
static const char k_vertex_member[] = "#version 120\nattribute vec4 v;\nstruct place { vec4 by, to; };\n"
    "uniform place where[2];\nuniform int which;\nvarying vec4 at;\n"
    "void main() { at = v; gl_Position = v * where[which].by + where[which].to; }\n";
static const char k_sampling[] = "#version 120\nvarying vec4 at;\nuniform vec4 pc;\nuniform sampler2D s;\n"
                                 "void main() { gl_FragColor = vec4(texture2D(s, at.xy).r, 1.0, pc.x, 1.0); }\n";
static GLuint g_fbo, g_target, g_other, g_vertices, g_indices;
static const uint16_t k_indices[6] = {0, 1, 2, 0, 2, 3}, k_folded[6] = {0, 1, 2, 0, 1, 3};

// The target red, and the next draw the first into it (its framebuffer bound anew)
static void red_target(void) {
  glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(1, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_other, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
}

static void draw(void) { glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0); }

// The same draw five times over red, each followed by glFinish, so that a measurement is answered: how many of them had
// the target cleared first
static unsigned long repeated(void) {
  unsigned long before = count(1);
  for (int i = 0; i < 5; i++) red_target(), draw(), glFinish();
  return count(1) - before;
}
// ...where all of it is to be green, and all but the first cleared
#define COVERS(what)                                                                     \
  do {                                                                                   \
    unsigned long n = repeated();                                                        \
    check(on ? n >= 3 && n <= 5 : !n, what ": cleared first once it is known to cover"); \
    check(columns(0, W, 0x00ff00), what ": the draw's own picture");                     \
  } while (0)
// ...where the first LEFT columns are to stay red, and none cleared
#define LEAVES(left, what)                                                           \
  do {                                                                               \
    check(!repeated(), what ": never cleared");                                      \
    check(columns(0, left, 0xff0000), what ": what it doesn't draw stays as it was"); \
  } while (0)

static void covering(void) {
  static const float k_unit[8] = {1, 1, 1, 1, 0, 0, 0, 0}, k_right[8] = {0.5f, 1, 1, 1, 0.5f, 0, 0, 0};
  float v[12];
  g_target = texture(W, H), g_other = texture(W, H);
  glGenFramebuffers(1, &g_fbo);
  glGenBuffers(1, &g_vertices), glGenBuffers(1, &g_indices);
  glBindBuffer(GL_ARRAY_BUFFER, g_vertices), glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_indices);
  quad_vertices(-1, 1, v);
  glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof k_indices, k_indices, GL_STATIC_DRAW);
  glVertexAttribPointer(0, 3, GL_FLOAT, 0, 12, 0);
  glEnableVertexAttribArray(0);
  glViewport(0, 0, W, H);
  GLuint green = program(k_vertex, k_green), discard = program(k_vertex, k_discard);
  GLuint sampling = program(k_vertex, k_sampling);
  glUseProgram(green);
  GLint vc = glGetUniformLocation(green, "vc"), pc = glGetUniformLocation(green, "pc");
  glUniform4fv(vc, 2, k_unit);

  COVERS("a full-screen quad");
  glEnable(GL_CULL_FACE);
  COVERS("one with its back culled");
  unsigned long measured = count(2);
  for (int i = 0; i < 4; i++) {  // the fragment shader's numbers don't matter to it
    const float blue[4] = {(float)i / 4, 0, 0, 0};
    glUniform4fv(pc, 1, blue);
    unsigned long before = count(1);
    red_target(), draw();
    check(count(1) - before == (unsigned long)on, "another number for the fragment shader: still known");
  }
  check(count(2) == measured, "and nothing measured again");
  glUniform4fv(pc, 1, k_unit + 4);
  glCullFace(GL_FRONT);
  LEAVES(W, "one culled whole");
  glCullFace(GL_BACK);
  glDisable(GL_CULL_FACE);
  glUniform4fv(vc, 2, k_right);
  LEAVES(W / 2, "a quad the vertex shader is told to put on the right half");
  glUniform4fv(vc, 2, k_unit);
  COVERS("and back");
  quad_vertices(0, 1, v);
  glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof v, v);
  LEAVES(W / 2, "other vertices in its buffer");
  float *mapped = glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY);
  if (mapped) quad_vertices(-1, 1, mapped), glUnmapBuffer(GL_ARRAY_BUFFER);
  COVERS("the first ones again, through a map");
  mapped = glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY);
  if (mapped) quad_vertices(0, 1, mapped), glUnmapBuffer(GL_ARRAY_BUFFER);
  LEAVES(W / 2, "the others, through a map");
  quad_vertices(-1, 1, v);
  glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
  // folded over: both triangles on one side of their edge, as many pixels as the target only if counted twice
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof k_folded, k_folded, GL_STATIC_DRAW);
  check(!repeated(), "two triangles folded over: never cleared");
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof k_indices, k_indices, GL_STATIC_DRAW);
  glViewport(W / 2, 0, W / 2, H);
  LEAVES(W / 2, "a viewport on the right half");
  glViewport(0, 0, W, H);
  // one draw into a target it covers, and then into a wider one
  GLuint whole = g_target;
  g_target = texture(W / 2, H);
  quad_vertices(-1, 0, v);
  glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
  unsigned long narrow = repeated();
  check(on ? narrow >= 3 : !narrow, "a quad on the left half, into a target no wider");
  g_target = whole;
  check(!repeated() && columns(W / 2, W, 0xff0000), "the same into the whole target: the right half stays as it was");
  quad_vertices(-1, 1, v);
  glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);

  // what else can take a pixel away, from a quad known to cover
  COVERS("the quad once more");
  unsigned long before = count(1);
  for (int i = 0; i < 4; i++) {
    red_target(), glEnable(GL_SCISSOR_TEST), glScissor(W / 2, 0, W / 2, H), draw(), glFinish();
    check(columns(0, W / 2, 0xff0000), "a scissor on the right half");
    red_target(), glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE), draw(), glDisable(GL_BLEND), glFinish();
    check(columns(0, W, 0xffff00), "a blended draw adds to what was there");
    red_target(), glColorMask(0, 1, 0, 1), draw(), glColorMask(1, 1, 1, 1), glFinish();
    check(columns(0, W, 0xffff00), "a masked channel stays");
    red_target(), glEnable(GL_ALPHA_TEST), glAlphaFunc(GL_LESS, 0.5f), draw(), glDisable(GL_ALPHA_TEST), glFinish();
    check(columns(0, W, 0xff0000), "a draw the alpha test refuses");
  }
  check(count(1) == before, "none of those cleared");
  glUseProgram(discard);
  glUniform4fv(glGetUniformLocation(discard, "vc"), 2, k_unit);
  LEAVES(0, "a fragment shader with a discard, though nothing is discarded");
  static const float k_half[4] = {0, 0.5f, 0, 0};
  glUniform4fv(glGetUniformLocation(discard, "pc"), 1, k_half);
  LEAVES(W / 2, "and when half is");
  glUseProgram(sampling);
  glUniform4fv(glGetUniformLocation(sampling, "vc"), 2, k_unit);
  glBindTexture(GL_TEXTURE_2D, g_target);
  check(!repeated(), "a draw that samples the target: never cleared");
  check(columns(0, W, 0xffff00), "a draw that samples the target: it read what was there");
  glBindTexture(GL_TEXTURE_2D, 0);
  GLuint right = program(k_vertex_right, k_green);
  glUseProgram(right);
  glUniform4fv(glGetUniformLocation(right, "vc"), 2, k_unit);
  LEAVES(W / 2, "another program, given the same numbers");
  GLuint colourless = program(k_vertex, k_colourless);
  glUseProgram(colourless);
  glUniform4fv(glGetUniformLocation(colourless, "vc"), 2, k_unit);
  LEAVES(W, "a fragment shader that writes no colour");
  // a number the vertex shader has under another name than its text says
  GLuint member = program(k_vertex_member, k_green);
  glUseProgram(member);
  glUniform1i(glGetUniformLocation(member, "which"), 1);
  for (int i = 0; i < 2; i++) {
    const float *now = i ? k_right : k_unit;
    glUniform4fv(glGetUniformLocation(member, "where[1].by"), 1, now);
    glUniform4fv(glGetUniformLocation(member, "where[1].to"), 1, now + 4);
    repeated();
    check(columns(0, W / 2, i ? 0xff0000 : 0x00ff00), "a structure's member as the vertex shader's number");
  }

  // a framebuffer bound for drawing alone, larger than the one bound for both, and drawn into as that one is
  GLuint wide = texture(2 * W, H), other;
  glUseProgram(green);
  COVERS("the quad, before another framebuffer is bound for drawing alone");
  glGenFramebuffers(1, &other);
  glBindFramebuffer(GL_FRAMEBUFFER, other);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, wide, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  red_target();
  before = count(1);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, other);
  draw();
  glBindFramebuffer(GL_FRAMEBUFFER, other);
  unsigned char far[4] = {0};
  glReadPixels(W + 1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, far);
  check(far[0] == 255 && !far[1] && !far[2], "what lies past the quad in the framebuffer it is drawn into");
  check(count(1) == before, "and nothing cleared for it");
  glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);

  // a draw that a mod hides is no first draw: the one after it is
  static const unsigned char k_hidden[4] = {9, 8, 7, 6};
  rs_tex_rule *rule = rs_render_match(1, 1, rs_render_hash(k_hidden, 4));
  GLuint hidden = texture(1, 1);
  glBindTexture(GL_TEXTURE_2D, hidden);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, k_hidden);
  rs_render_hide(rule, 1);
  LEAVES(W, "a draw that a mod hides");
  before = count(1);
  red_target(), draw(), glBindTexture(GL_TEXTURE_2D, 0), draw();
  check(count(1) - before == (unsigned long)on && columns(0, W, 0x00ff00), "the draw after a hidden one");
  rs_render_hide(rule, 0);
  glBindTexture(GL_TEXTURE_2D, hidden);
  COVERS("a texture with a mod's rule, not hidden");
  glBindTexture(GL_TEXTURE_2D, 0);
  glUseProgram(0);
}

// The same with ARB assembly programs, the Mac game's default here
static void arb(void) {
  static const char vertex[] = "!!ARBvp1.0\n# the comment names program.env[3] and state.matrix.mvp\n"
                               "PARAM c[2] = { program.local[0..1] };\n"
                               "MAD result.position, vertex.attrib[0], c[0], c[1];\nEND";
  static const char *const fragment[3] = {"!!ARBfp1.0\n# KIL\nMOV result.color, {0, 1, 0, 1};\nEND",
                                          "!!ARBfp1.0\nKIL {1, 1, 1, 1};\nMOV result.color, {0, 1, 0, 1};\nEND",
                                          "!!ARBfp1.0\nMOV result.depth.z, {0, 0, 0, 0};\nEND"};
  static const float k_unit[8] = {1, 1, 1, 1, 0, 0, 0, 0}, k_right[8] = {0.5f, 1, 1, 1, 0.5f, 0, 0, 0};
  const char *list = (const char *)glGetString(GL_EXTENSIONS);
  if (!list || !strstr(list, "GL_ARB_vertex_program") || !strstr(list, "GL_ARB_fragment_program")) {
    printf("no ARB programs here: not checked\n");
    return;
  }
  GLuint p[5];  // (a program each: Mesa 26.2 frees one's text twice when it is given another)
  glGenProgramsARB(5, p);
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, p[0]);
  glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(vertex), vertex);
  for (int i = 0; i < 3; i++) {
    glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, p[i < 2 ? 1 + i : 4]);
    glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(fragment[i]), fragment[i]);
  }
  check(!glGetError(), "the ARB programs load");
  glEnable(GL_VERTEX_PROGRAM_ARB), glEnable(GL_FRAGMENT_PROGRAM_ARB);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, p[1]);
  for (int i = 0; i < 2; i++) glProgramLocalParameter4fvARB(GL_VERTEX_PROGRAM_ARB, (GLuint)i, k_unit + 4 * i);
  COVERS("a full-screen quad of ARB programs");
  for (int i = 0; i < 2; i++) glProgramLocalParameter4fvARB(GL_VERTEX_PROGRAM_ARB, (GLuint)i, k_right + 4 * i);
  LEAVES(W / 2, "ARB programs, told to put it on the right half");
  for (int i = 0; i < 2; i++) glProgramLocalParameter4fvARB(GL_VERTEX_PROGRAM_ARB, (GLuint)i, k_unit + 4 * i);
  // the vertices as the Cg library's arb backend gives them: by glVertexPointer, for vertex.position
  static const char pointed[] = "!!ARBvp1.0\nATTRIB at = vertex.texcoord[1];\nPARAM c[2] = { program.local[0..1] };\n"
                                "MOV result.texcoord[0], at;\nMAD result.position, vertex.position, c[0], c[1];\nEND";
  float v[24];
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, p[3]);
  glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(pointed), pointed);
  for (int i = 0; i < 2; i++) glProgramLocalParameter4fvARB(GL_VERTEX_PROGRAM_ARB, (GLuint)i, k_unit + 4 * i);
  quad_vertices(-1, 1, v), quad_vertices(0, 1, v + 12);
  glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
  glDisableVertexAttribArray(0);
  glEnableClientState(GL_VERTEX_ARRAY), glVertexPointer(3, GL_FLOAT, 12, 0);
  glClientActiveTexture(GL_TEXTURE1), glEnableClientState(GL_TEXTURE_COORD_ARRAY);
  glTexCoordPointer(3, GL_FLOAT, 12, 0), glClientActiveTexture(GL_TEXTURE0);
  COVERS("a full-screen quad by glVertexPointer");
  glVertexPointer(3, GL_FLOAT, 12, (void *)48);
  LEAVES(W / 2, "other vertices by glVertexPointer");
  glVertexPointer(3, GL_FLOAT, 12, 0);
  COVERS("and back, by glVertexPointer");
  glBindBuffer(GL_ARRAY_BUFFER, 0), glVertexPointer(3, GL_FLOAT, 12, v), glBindBuffer(GL_ARRAY_BUFFER, g_vertices);
  check(!repeated() && columns(0, W, 0x00ff00), "vertices in the program's own memory: never cleared");
  glDisableClientState(GL_VERTEX_ARRAY);
  glClientActiveTexture(GL_TEXTURE1), glDisableClientState(GL_TEXTURE_COORD_ARRAY), glClientActiveTexture(GL_TEXTURE0);
  glEnableVertexAttribArray(0);
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, p[0]);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, p[2]);
  LEAVES(0, "an ARB fragment program with a KIL");
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, p[4]);
  LEAVES(W, "an ARB fragment program that writes no colour");
  glDisable(GL_VERTEX_PROGRAM_ARB), glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDeleteProgramsARB(5, p);
}

// A depth buffer two pictures share, as the depth pass and the stage of both games do
static void depths(void) {
  static const float k_near[8] = {1, 1, 1, 1, 0, 0, -0.5f, 0}, k_middle[8] = {1, 1, 1, 1, 0, 0, 0, 0};
  GLuint depth, green = program(k_vertex, k_green);
  GLint vc = glGetUniformLocation(green, "vc");
  glGenRenderbuffers(1, &depth);
  glBindRenderbuffer(GL_RENDERBUFFER, depth);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H);
  glUseProgram(green);
  glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
  glEnable(GL_DEPTH_TEST);
  glClearColor(1, 0, 0, 1);
  const GLbitfield all = GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
  for (int frame = 0; frame < 3; frame++) {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_other, 0);
    glClear(all);
    glUniform4fv(vc, 2, k_near), draw();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
    unsigned long second = count(0);
    glClear(all);
    check(count(0) - second == (unsigned long)on, "the depth given up as another picture begins with a clear of it");
    glUniform4fv(vc, 2, k_middle), draw();
    check(columns(0, W, 0x00ff00), "the second picture isn't hidden by the first one's depth");
    second = count(0);
    glClear(all);
    check(count(0) == second, "not in the middle of a pass");
    check(columns(0, W, 0xff0000), "whose clear comes after what was drawn");
    glUniform4fv(vc, 2, k_near), draw();
    // the first picture again, whose depth now has the second's: kept, as nothing clears all of it
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_other, 0);
    second = count(0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUniform4fv(vc, 2, k_middle), draw();
    check(columns(0, W, 0xff0000), "a depth not cleared hides what is behind it");
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
    glEnable(GL_SCISSOR_TEST), glScissor(0, 0, W / 2, H);
    glClear(all);
    glDisable(GL_SCISSOR_TEST);
    draw();
    check(columns(0, W / 2, 0x00ff00) && columns(W / 2, W, 0x00ff00), "a clear of half of it: the picture");
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_other, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
    glDepthMask(0), glClear(all), glDepthMask(1);
    check(count(0) == second, "none given up for a clear of part of it, of its depth alone, or with its writes off");
  }

  // Mesa's v3d goes on with a picture's pass while the depth isn't used with another, and what comes to nothing doesn't
  // use it: a depth given up then would be cleared ahead of what the pass has drawn. (Only the count shows it on a PC.)
  static const unsigned char k_hidden[4] = {1, 2, 3, 4};
  rs_tex_rule *rule = rs_render_match(1, 1, rs_render_hash(k_hidden, 4));
  GLuint hidden = texture(1, 1), alone;
  glBindTexture(GL_TEXTURE_2D, hidden);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, k_hidden);
  glBindTexture(GL_TEXTURE_2D, 0);
  rs_render_hide(rule, 1);
  static const char *const k_nothing[4] = {"a draw that a mod hides", "a draw of no vertices",
                                           "a clear with every write off", "a clear of an empty rectangle"};
  for (int i = 0; i < 4; i++) {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
    glClear(all), glUniform4fv(vc, 2, k_near), draw();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_other, 0);
    if (i == 0) glBindTexture(GL_TEXTURE_2D, hidden), draw(), glBindTexture(GL_TEXTURE_2D, 0);
    if (i == 1) glDrawElements(GL_TRIANGLES, 0, GL_UNSIGNED_SHORT, 0);
    if (i == 2) glColorMask(0, 0, 0, 0), glDepthMask(0), glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColorMask(1, 1, 1, 1), glDepthMask(1);
    if (i == 3) glEnable(GL_SCISSOR_TEST), glScissor(0, 0, 0, 0), glClear(all), glDisable(GL_SCISSOR_TEST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
    unsigned long before = count(0);
    glClear(all);
    check(count(0) == before, k_nothing[i]);
  }
  // clears that leave some of it: half of the stencil's bits, and what lies past a picture smaller than the depth
  GLuint narrow = texture(W / 2, H);
  for (int i = 0; i < 2; i++) {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_other, 0);
    glClear(all), glUniform4fv(vc, 2, k_near), draw();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, i ? narrow : g_target, 0);
    unsigned long before = count(0);
    glStencilMask(i ? ~0u : 0x0f), glClear(all), glStencilMask(~0u);
    check(count(0) == before, i ? "a clear of a picture smaller than the depth" : "a clear of half of the stencil's bits");
  }
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
  glClear(GL_COLOR_BUFFER_BIT), glUniform4fv(vc, 2, k_middle), draw();
  check(columns(0, W / 2, 0x00ff00) && columns(W / 2, W, 0xff0000), "the depth past the smaller picture is as it was");
  glUniform4fv(vc, 2, k_near);
  // a depth attached with the colour left as it was, and drawn with before the clear
  glGenRenderbuffers(1, &alone), glBindRenderbuffer(GL_RENDERBUFFER, alone);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_other, 0);
  glClear(all);  // the first depth, with the other picture
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_target, 0);
  for (int i = 0; i < 2; i++) {
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, i ? depth : alone);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, i ? depth : alone);
    draw();
  }
  unsigned long before = count(0);
  glClear(all);
  check(count(0) == before, "a depth attached alone and drawn with");
  glDisable(GL_DEPTH_TEST);
}

int main(void) {
  const char *e = getenv("RS_GL_TILES");
  on = e && strcmp(e, "0");
  rs_gfx_context *c = rs_gfx_create_offscreen(W, H);
  if (!c) return printf("no context\n"), 1;
  rs_gfx_make_current(c);
  char path[4096] = "";
  void *lib = dl_iterate_phdr(our_library, path) ? dlopen(path, RTLD_NOW | RTLD_NOLOAD) : NULL;
  if (lib) *(void **)&tiles = dlsym(lib, "rs_system_gl_tiles");
  if (!tiles) return printf("no rs_system_gl_tiles\n"), 1;
  covering();
  arb();
  depths();
  check(!glGetError(), "no OpenGL error");
  printf("RS_GL_TILES=%s: %d passed, %d failed\n", e ? e : "", passed, failed);
  return failed != 0;
}
