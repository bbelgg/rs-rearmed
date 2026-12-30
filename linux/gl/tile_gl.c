// What a tile-based graphics chip need not move (libRSSystemGL.so, beside picture_gl.c). Such a chip (a Raspberry Pi's,
// Apple's, a phone's) draws a pass tile by tile in memory of its own: every picture attached is read into the tiles as
// the pass begins and written back as it ends, wanted or not. OpenGL can say that nobody wants it, and neither game
// does. Two rules here say it, only where it is certain, so the picture is the same to the byte:
//
//   - A depth and stencil that a clear is about to cover whole are given up first (glInvalidateFramebuffer), when the
//     pass before it used them with another picture. Mesa's v3d keeps a pass until its picture is read or its depth is
//     used again, and then never writes that depth. Not in the middle of a pass: v3d takes a depth given up for one
//     not drawn with yet, and would clear it ahead of the draws the clear comes after.
//   - A target whose first draw covers all of it is cleared first, which costs nothing, so that its old contents aren't
//     read: the full-screen draws of the blurs, the depth of field and the finished picture.
//
// That a draw covers its target is measured, once for each such draw: its two triangles are drawn twice before it with
// no colour written, once for those that face one way and once for the other, and the pixels counted
// (GL_SAMPLES_PASSED). When one way has as many as the target and the other has none, two triangles with a common edge
// can't overlap, so they leave no hole. The answer holds as long as all that decides it is the same: the programs and
// the numbers the vertex shader is given, the vertices, the indices, the culling and the size, hashed at every such
// draw. A draw whose pixels anything else can take away (blending, a test, a mask, a fragment shader that discards some
// or writes no colour) or that samples the target itself is no candidate, and one not measured yet is drawn as it is.
//
// On by default on a Raspberry Pi's V3D alone, where it was measured: elsewhere the calls it adds (some 1,000 a frame,
// nearly all of them questions about OpenGL's state) would be for nothing. RS_GL_TILES=1: on any chip; 0: off; poison:
// on, and what is given up is filled with magenta and a depth of 0.5 first, so that a mistake shows on any chip (but a
// depth given up in the middle of a pass, which v3d alone draws wrong).
#define GL_GLEXT_PROTOTYPES
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rs_hash.h"
#include "tile_gl.h"

#define EXPORT __attribute__((visibility("default")))

void *rs_system_gl_find(const char *name);  // system_gl.c

// The driver's own functions (the names here are this library's, for the game)
#define FUNCTIONS(F)                                                                                                  \
  F(CheckFramebufferStatus) F(BeginQuery) F(EndQuery) F(GenQueries) F(DeleteQueries) F(GetQueryiv)           \
  F(GetQueryObjectuiv) F(GetIntegerv) F(GetFloatv) F(GetBooleanv) F(IsEnabled) F(Enable) F(Disable) F(CullFace)       \
  F(ColorMask) F(Clear) F(ClearColor) F(ClearDepth) F(ClearStencil) F(DrawArrays) F(DrawElements)                     \
  F(GetBufferSubData) F(GetVertexAttribiv) F(GetVertexAttribPointerv) F(GetProgramiv) F(GetAttachedShaders)           \
  F(GetShaderiv) F(GetShaderSource) F(GetActiveUniform) F(GetUniformLocation) F(GetUniformfv) F(DepthMask)          \
  F(StencilMask) F(GetPointerv) F(ClientActiveTexture)
static struct {
#define F(name) __typeof__(gl##name) *name;
  FUNCTIONS(F)
#undef F
  __typeof__(glInvalidateFramebuffer) *InvalidateFramebuffer;  // these where the driver has them
  __typeof__(glGetProgramivARB) *GetProgramivARB;
  __typeof__(glGetProgramLocalParameterfvARB) *GetProgramLocalParameterfvARB;
} gl;

int rs_tiles_on = -1, rs_tiles_fresh;
static int g_poison, g_clamp, g_bounds;  // (the driver has GL_DEPTH_CLAMP, and the depth bounds test)
static unsigned long g_count[3];         // depths given up, targets cleared first, draws measured

int rs_tiles_decide(void) {
  __typeof__(glGetString) *get_string = (__typeof__(get_string))rs_system_gl_find("glGetString");
  const char *chip = (const char *)get_string(GL_RENDERER), *e = getenv("RS_GL_TILES");
  if (!chip) return 0;  // no context yet
  g_poison = e && !strcmp(e, "poison");
  rs_tiles_on = e && *e ? g_poison || atoi(e) > 0 : rs_picture_gl_videocore();
  if (!rs_tiles_on) return 0;
#define F(name) gl.name = (__typeof__(gl.name))rs_system_gl_find("gl" #name);
  FUNCTIONS(F)
#undef F
  if (rs_picture_gl_has(4, 3, "GL_ARB_invalidate_subdata"))
    gl.InvalidateFramebuffer = (__typeof__(gl.InvalidateFramebuffer))rs_system_gl_find("glInvalidateFramebuffer");
  if (rs_picture_gl_has(99, 0, "GL_ARB_vertex_program") && rs_picture_gl_has(99, 0, "GL_ARB_fragment_program")) {
    gl.GetProgramivARB = (__typeof__(gl.GetProgramivARB))rs_system_gl_find("glGetProgramivARB");
    gl.GetProgramLocalParameterfvARB =
        (__typeof__(gl.GetProgramLocalParameterfvARB))rs_system_gl_find("glGetProgramLocalParameterfvARB");
  }
  g_clamp = rs_picture_gl_has(3, 2, "GL_ARB_depth_clamp");
  g_bounds = rs_picture_gl_has(99, 0, "GL_EXT_depth_bounds_test");
  fprintf(stderr, "[rs-gl] %s: pictures nobody reads again are given up (RS_GL_TILES%s)\n", chip,
          g_poison ? "=poison: and filled with magenta first" : "");
  return 1;
}

// For the tests: how often each was done
EXPORT void rs_system_gl_tiles(unsigned long count[3]) { memcpy(count, g_count, sizeof g_count); }

static int covers(const GLint box[4], GLint w, GLint h) {
  return box[0] <= 0 && box[1] <= 0 && box[0] + box[2] >= w && box[1] + box[3] >= h;
}

static int unscissored(GLint w, GLint h) {
  GLint box[4];
  if (!gl.IsEnabled(GL_SCISSOR_TEST)) return 1;
  gl.GetIntegerv(GL_SCISSOR_BOX, box);
  return covers(box, w, h);
}

// --- a depth given up before a clear of all of it ---
// The picture each depth was last used with: 0 (the window) where that isn't known, which is never given up
static struct {
  GLuint depth, color;
  int rb;
} g_used[32];
static int g_nused;

// The picture the target's depth was used with before, now used with this one. CERTAIN 0: by a draw or a clear that may
// come to nothing (of no vertices, by its masks or its scissor). v3d begins no pass for one, and the pass before goes on
static GLuint used_with(const rs_tiles_target *t, int certain) {
  int i = 0;
  while (i < g_nused && (g_used[i].depth != t->depth || g_used[i].rb != t->depth_rb)) i++;
  if (i == 32) i = g_nused = 0;
  if (i == g_nused) g_used[g_nused].depth = t->depth, g_used[g_nused].rb = t->depth_rb, g_used[g_nused++].color = 0;
  GLuint was = g_used[i].color;
  if (certain) g_used[i].color = t->color;
  else if (was != t->color) g_used[i].color = 0;
  return was;
}

static void give_up_depth(const rs_tiles_target *t) {
  static const GLenum attached[2] = {GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT};
  // (asked for Mesa, which passes over an attachment it hasn't looked at since it was attached)
  if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return;
  g_count[0]++;
  if (!g_poison) {
    gl.InvalidateFramebuffer(GL_FRAMEBUFFER, t->stencil ? 2 : 1, attached);
    return;
  }
  GLfloat depth = 1;
  GLint stencil = 0, bits = 0;
  GLboolean scissor = gl.IsEnabled(GL_SCISSOR_TEST), writes = 0;
  gl.GetFloatv(GL_DEPTH_CLEAR_VALUE, &depth), gl.GetBooleanv(GL_DEPTH_WRITEMASK, &writes);
  gl.GetIntegerv(GL_STENCIL_CLEAR_VALUE, &stencil), gl.GetIntegerv(GL_STENCIL_WRITEMASK, &bits);
  if (scissor) gl.Disable(GL_SCISSOR_TEST);
  gl.ClearDepth(0.5), gl.ClearStencil(0xAA), gl.DepthMask(1), gl.StencilMask(~0u);
  gl.Clear(GL_DEPTH_BUFFER_BIT | (t->stencil ? GL_STENCIL_BUFFER_BIT : 0));
  gl.ClearDepth(depth), gl.ClearStencil(stencil), gl.DepthMask(writes), gl.StencilMask((GLuint)bits);
  if (scissor) gl.Enable(GL_SCISSOR_TEST);
}

void rs_tiles_clear(GLbitfield mask) {
  rs_tiles_target t;
  if (!rs_picture_gl_target(&t)) {
    rs_tiles_fresh = g_nused = 0;
    return;
  }
  GLboolean c[4] = {0}, writes = 0;
  GLint bits = 0;
  int whole = t.color ? unscissored(t.w, t.h) : !gl.IsEnabled(GL_SCISSOR_TEST);
  if (whole && (mask & GL_COLOR_BUFFER_BIT)) gl.GetBooleanv(GL_COLOR_WRITEMASK, c);
  if (c[0] && c[1] && c[2] && c[3]) rs_tiles_fresh = 0;
  if (!t.depth) return;
  GLbitfield all = GL_DEPTH_BUFFER_BIT | (t.stencil ? GL_STENCIL_BUFFER_BIT : 0);
  gl.GetBooleanv(GL_DEPTH_WRITEMASK, &writes);
  GLuint was = used_with(&t, c[0] || c[1] || c[2] || c[3] || (whole && writes && (mask & GL_DEPTH_BUFFER_BIT)));
  if (!was || was == t.color || (mask & all) != all || !writes || t.w < t.depth_w || t.h < t.depth_h || t.depth_w <= 0 ||
      !(gl.InvalidateFramebuffer || g_poison) || !unscissored(t.depth_w, t.depth_h))
    return;
  if (t.stencil) gl.GetIntegerv(GL_STENCIL_WRITEMASK, &bits);
  if (!t.stencil || (bits & 0xff) == 0xff) give_up_depth(&t);
}

// --- a target cleared before a draw that covers it ---
#define MOST 32  // the numbers a vertex shader of such a draw is given, in vec4s: more is another kind of draw
typedef struct {
  unsigned serial;  // another one each time it is linked; 0: no candidate
  int n;
  GLint *loc;  // GLSL: the uniforms its vertex shader names, element by element (ARB: N local parameters)
  unsigned arrays;  // ARB: the conventional vertex arrays it reads (k_arrays' bits)
} program;
typedef struct {
  void *r;
  GLuint n;
} table;
static table g_glsl, g_arb, g_buffers;  // by name: programs, and for a buffer the serial of what it holds
static unsigned g_serial;

static void *at(table *t, GLuint i, size_t size) {
  if (i >= t->n) {
    GLuint n = i + 256;
    char *m = realloc(t->r, n * size);
    if (!m) return NULL;
    memset(m + t->n * size, 0, (n - t->n) * size);
    t->r = m, t->n = n;
  }
  return (char *)t->r + i * size;
}

void rs_tiles_buffer(GLenum target) {
  GLint b = 0;
  if (target != GL_ARRAY_BUFFER && target != GL_ELEMENT_ARRAY_BUFFER) return;
  gl.GetIntegerv(target == GL_ARRAY_BUFFER ? GL_ARRAY_BUFFER_BINDING : GL_ELEMENT_ARRAY_BUFFER_BINDING, &b);
  unsigned *serial = at(&g_buffers, (GLuint)b, sizeof *serial);
  if (serial) *serial = ++g_serial;
}

static int in_name(char c) { return c == '_' || isalnum((unsigned char)c); }

static int names(const char *text, const char *word) {
  size_t n = strlen(word);
  for (const char *p = text; (p = strstr(p, word)); p += n)
    if ((p == text || !in_name(p[-1])) && !in_name(p[n])) return 1;
  return 0;
}

// The text of PROGRAM's shader of TYPE, 0 where it hasn't just one
static char *text_of(GLuint program, GLenum type) {
  GLuint shaders[8];
  GLsizei n = 0;
  char *text = NULL;
  gl.GetAttachedShaders(program, 8, &n, shaders);
  for (GLsizei i = 0; i < n; i++) {
    GLint is = 0, length = 0;
    gl.GetShaderiv(shaders[i], GL_SHADER_TYPE, &is);
    if ((GLenum)is != type) continue;
    if (text) return free(text), NULL;
    gl.GetShaderiv(shaders[i], GL_SHADER_SOURCE_LENGTH, &length);
    if (length < 1 || !(text = malloc((size_t)length))) return NULL;
    text[0] = 0;
    gl.GetShaderSource(shaders[i], length, NULL, text);
  }
  return text;
}

// The uniforms VERTEX names, as locations; 0 when there are too many, or one that isn't up to four numbers asked for by
// its name (a matrix, a structure's member, one in a block)
static int uniforms(GLuint name, const char *vertex, program *p) {
  GLint count = 0, loc[MOST];
  gl.GetProgramiv(name, GL_ACTIVE_UNIFORMS, &count);
  p->n = 0;
  for (GLint i = 0; i < count; i++) {
    char u[128], element[160];
    GLint size = 0;
    GLsizei length = 0;
    GLenum type = 0;
    gl.GetActiveUniform(name, (GLuint)i, sizeof u, &length, &size, &type, u);
    if (length >= (GLsizei)sizeof u - 1) return 0;
    if (length > 3 && !strcmp(u + length - 3, "[0]")) u[length - 3] = 0;
    size_t end = strcspn(u, ".[");
    int member = u[end] != 0;
    u[end] = 0;
    if (!names(vertex, u)) continue;
    int numbers = type == GL_FLOAT || type == GL_INT || (type >= GL_FLOAT_VEC2 && type <= GL_BOOL_VEC4);
    if (member || !numbers || p->n + size > MOST) return 0;
    for (GLint k = 0; k < size; k++) {
      snprintf(element, sizeof element, size > 1 ? "%s[%d]" : "%s", u, k);
      if ((loc[p->n++] = gl.GetUniformLocation(name, element)) < 0) return 0;
    }
  }
  if (!(p->loc = malloc((size_t)(p->n + 1) * sizeof *loc))) return 0;
  memcpy(p->loc, loc, (size_t)p->n * sizeof *loc);
  return 1;
}

// A vertex shader that names nothing of OpenGL's own but its outputs: its matrices, say, aren't in the hash
static int plain(const char *vertex) {
  static const char *const outputs[] = {"gl_Position", "gl_PointSize", "gl_TexCoord", "gl_FrontColor", "gl_BackColor",
                                        "gl_FrontSecondaryColor", "gl_BackSecondaryColor", "gl_FogFragCoord"};
  for (const char *c = vertex; (c = strstr(c, "gl_")); c += 3) {
    size_t n = 0, i = 0;
    while (in_name(c[n])) n++;
    while (i < sizeof outputs / sizeof *outputs && (strlen(outputs[i]) != n || memcmp(outputs[i], c, n))) i++;
    if (i == sizeof outputs / sizeof *outputs) return 0;
  }
  return !names(vertex, "ftransform") && !strstr(vertex, "texture");
}

void rs_tiles_linked(GLuint name, int from_binary) {
  program *p = at(&g_glsl, name, sizeof *p);
  GLint ok = 0, shaders = 0;
  if (!p) return;
  free(p->loc);
  memset(p, 0, sizeof *p);
  gl.GetProgramiv(name, GL_LINK_STATUS, &ok);
  gl.GetProgramiv(name, GL_ATTACHED_SHADERS, &shaders);
  if (!ok || from_binary || shaders != 2) return;
  char *vertex = text_of(name, GL_VERTEX_SHADER), *fragment = text_of(name, GL_FRAGMENT_SHADER);
  if (vertex && fragment && plain(vertex) && !names(fragment, "discard") &&
      (names(fragment, "gl_FragColor") || strstr(fragment, "gl_FragData[0]")) && uniforms(name, vertex, p))
    p->serial = ++g_serial;
  free(vertex), free(fragment);
}

// The conventional arrays an ARB vertex program can read, as the Cg library's arb backend gives it its vertices
// (glVertexPointer and its kin); past them, bit ARRAYS + N, the texture coordinates of client unit N
static const struct {
  const char *name;
  GLenum on, size, type, stride, buffer, pointer;
} k_arrays[] = {
    {"position", GL_VERTEX_ARRAY, GL_VERTEX_ARRAY_SIZE, GL_VERTEX_ARRAY_TYPE, GL_VERTEX_ARRAY_STRIDE,
     GL_VERTEX_ARRAY_BUFFER_BINDING, GL_VERTEX_ARRAY_POINTER},
    {"normal", GL_NORMAL_ARRAY, GL_NORMAL_ARRAY_TYPE, GL_NORMAL_ARRAY_TYPE, GL_NORMAL_ARRAY_STRIDE,
     GL_NORMAL_ARRAY_BUFFER_BINDING, GL_NORMAL_ARRAY_POINTER},
    {"color", GL_COLOR_ARRAY, GL_COLOR_ARRAY_SIZE, GL_COLOR_ARRAY_TYPE, GL_COLOR_ARRAY_STRIDE,
     GL_COLOR_ARRAY_BUFFER_BINDING, GL_COLOR_ARRAY_POINTER},
    {"texcoord", GL_TEXTURE_COORD_ARRAY, GL_TEXTURE_COORD_ARRAY_SIZE, GL_TEXTURE_COORD_ARRAY_TYPE,
     GL_TEXTURE_COORD_ARRAY_STRIDE, GL_TEXTURE_COORD_ARRAY_BUFFER_BINDING, GL_TEXTURE_COORD_ARRAY_POINTER},
};
enum { TEXCOORD = 3, UNITS = 8 };

// Which of them the text reads: 0 for one that reads any other vertex attribute. (vertex.attrib[N] is hashed for every
// program; its 0 is the position too.)
static int arrays_read(const char *s, unsigned *arrays) {
  *arrays = 0;
  for (const char *c = s; (c = strstr(c, "vertex."));) {
    size_t n = 0;
    unsigned unit = 0;
    c += 7;
    while (in_name(c[n])) n++;
    if (n == 6 && !memcmp(c, "attrib", 6)) {
      *arrays |= 1;
      continue;
    }
    size_t i = 0;
    while (i <= TEXCOORD && (strlen(k_arrays[i].name) != n || memcmp(k_arrays[i].name, c, n))) i++;
    if (i > TEXCOORD || (c[n] == '.' && !memcmp(c + n, ".secondary", 10))) return 0;
    if (i == TEXCOORD && sscanf(c + n, " [ %u", &unit) == 1 && unit >= UNITS) return 0;
    *arrays |= 1u << (i + unit);
  }
  return 1;
}

// An ARB program's: its text without the comments. A vertex program is given local parameters (program.local[N] or
// [N..M]); one that takes anything of OpenGL's state, or environment parameters, is no candidate
void rs_tiles_arb(GLenum target, const char *text, GLsizei n) {
  GLint name = 0;
  if (!gl.GetProgramivARB || !text || n < 10) return;
  gl.GetProgramivARB(target, GL_PROGRAM_BINDING_ARB, &name);
  program *p = at(&g_arb, (GLuint)name, sizeof *p);
  char *s = malloc((size_t)n + 1);
  if (!p || !s) return free(s);
  memcpy(s, text, (size_t)n);
  s[n] = 0;
  for (char *c = s; (c = strchr(c, '#'));)
    while (*c && *c != '\n') *c++ = ' ';
  int good = target == GL_FRAGMENT_PROGRAM_ARB
                 ? !strncmp(s, "!!ARBfp1.0", 10) && !strstr(s, "KIL") && strstr(s, "result.color") &&
                       !strstr(s, "draw_buffers")
                 : !strncmp(s, "!!ARBvp1.0", 10) && !strstr(s, "OPTION") && !strstr(s, "state") &&
                       !strstr(s, "program.env");
  p->n = 0;
  if (target == GL_VERTEX_PROGRAM_ARB && !arrays_read(s, &p->arrays)) good = 0;
  for (const char *c = s; good && target == GL_VERTEX_PROGRAM_ARB && (c = strstr(c, "program.local")); c++) {
    int a = -1, b = -1;
    if (sscanf(c, "program.local [ %d .. %d", &a, &b) < 1 || a < 0) good = 0;
    if (b < a) b = a;
    if (b >= p->n) p->n = b + 1;
  }
  p->serial = name && good && p->n <= MOST ? ++g_serial : 0;  // (name 0: a vertex and a fragment program of their own)
  free(s);
}

// What decides which pixels a draw covers, gathered to be hashed
typedef struct {
  uint32_t v[600];
  int n;
  unsigned arrays;  // the conventional arrays the program reads
} facts;
static void put(facts *f, uint32_t v) {
  if (f->n < (int)(sizeof f->v / sizeof *f->v)) f->v[f->n++] = v;
}

static int put_buffer(facts *f, GLint b) {
  const unsigned *serial = b > 0 ? at(&g_buffers, (GLuint)b, sizeof *serial) : NULL;
  if (!serial) return 0;  // (the program's own memory: what it holds isn't known)
  put(f, (uint32_t)b), put(f, *serial);
  return 1;
}

static int put_program(facts *f) {
  GLint now = 0;
  gl.GetIntegerv(GL_CURRENT_PROGRAM, &now);
  if (now) {
    const program *p = at(&g_glsl, (GLuint)now, sizeof *p);
    if (!p || !p->serial || gl.IsEnabled(GL_VERTEX_ARRAY)) return 0;  // (that array would be its attribute 0)
    put(f, p->serial);
    for (int i = 0; i < p->n; i++) {
      GLfloat v[4] = {0};
      gl.GetUniformfv((GLuint)now, p->loc[i], v);
      for (int k = 0; k < 4; k++) put(f, ((union { GLfloat f; uint32_t u; }){v[k]}).u);
    }
    return 1;
  }
  if (!gl.GetProgramivARB || !gl.IsEnabled(GL_VERTEX_PROGRAM_ARB) || !gl.IsEnabled(GL_FRAGMENT_PROGRAM_ARB)) return 0;
  GLint vertex = 0, fragment = 0;
  gl.GetProgramivARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_BINDING_ARB, &vertex);
  gl.GetProgramivARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_BINDING_ARB, &fragment);
  const program *q = at(&g_arb, (GLuint)fragment, sizeof *q);
  unsigned drawn = q ? q->serial : 0;
  const program *p = at(&g_arb, (GLuint)vertex, sizeof *p);
  if (!p || !p->serial || !drawn) return 0;
  put(f, p->serial), put(f, drawn);
  f->arrays = p->arrays;
  for (int i = 0; i < p->n; i++) {
    GLfloat v[4] = {0};
    gl.GetProgramLocalParameterfvARB(GL_VERTEX_PROGRAM_ARB, (GLuint)i, v);
    for (int k = 0; k < 4; k++) put(f, ((union { GLfloat f; uint32_t u; }){v[k]}).u);
  }
  return 1;
}

// One conventional array: K_ARRAYS[I], of the active client unit
static int put_array(facts *f, size_t i) {
  GLint b = 0, size = 0, type = 0, stride = 0;
  void *from = NULL;
  GLboolean on = gl.IsEnabled(k_arrays[i].on);
  put(f, on);
  if (!on) return 1;
  gl.GetIntegerv(k_arrays[i].buffer, &b);
  if (!put_buffer(f, b)) return 0;
  gl.GetIntegerv(k_arrays[i].size, &size), gl.GetIntegerv(k_arrays[i].type, &type);
  gl.GetIntegerv(k_arrays[i].stride, &stride), gl.GetPointerv(k_arrays[i].pointer, &from);
  put(f, (uint32_t)size), put(f, (uint32_t)type), put(f, (uint32_t)stride);
  put(f, (uint32_t)(uintptr_t)from), put(f, (uint32_t)((uint64_t)(uintptr_t)from >> 32));
  return 1;
}

static int put_vertices(facts *f, GLenum type) {
  GLint b = 0;
  put(f, f->arrays);
  for (size_t i = 0; i < TEXCOORD; i++)
    if ((f->arrays >> i & 1) && !put_array(f, i)) return 0;
  if (f->arrays >> TEXCOORD) {
    GLint unit = GL_TEXTURE0;
    int known = 1;
    gl.GetIntegerv(GL_CLIENT_ACTIVE_TEXTURE, &unit);
    for (GLuint u = 0; u < UNITS && known; u++)
      if (f->arrays >> (TEXCOORD + u) & 1) gl.ClientActiveTexture(GL_TEXTURE0 + u), known = put_array(f, TEXCOORD);
    gl.ClientActiveTexture((GLenum)unit);
    if (!known) return 0;
  }
  if (type) {
    gl.GetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &b);
    if (!put_buffer(f, b)) return 0;
  }
  for (GLuint i = 0; i < 16; i++) {
    static const GLenum ask[] = {GL_VERTEX_ATTRIB_ARRAY_SIZE, GL_VERTEX_ATTRIB_ARRAY_TYPE,
                                 GL_VERTEX_ATTRIB_ARRAY_STRIDE, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED,
                                 GL_VERTEX_ATTRIB_ARRAY_DIVISOR};
    GLint on = 0;
    void *from = NULL;
    gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &on);
    put(f, (uint32_t)on);
    if (!on) continue;  // (its current value, which nothing in the games' table of functions sets)
    gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &b);
    if (!put_buffer(f, b)) return 0;
    for (size_t k = 0; k < sizeof ask / sizeof *ask; k++) {
      GLint v = 0;
      gl.GetVertexAttribiv(i, ask[k], &v);
      put(f, (uint32_t)v);
    }
    gl.GetVertexAttribPointerv(i, GL_VERTEX_ATTRIB_ARRAY_POINTER, &from);
    put(f, (uint32_t)(uintptr_t)from), put(f, (uint32_t)((uint64_t)(uintptr_t)from >> 32));
  }
  return 1;
}

// Nothing but its place can keep a pixel of the target from the draw, or blend it with what is there
static int candidate(const rs_tiles_target *t) {
  static const GLenum never[] = {GL_BLEND, GL_ALPHA_TEST, GL_COLOR_LOGIC_OP, GL_POLYGON_STIPPLE,
                                 GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE, GL_CLIP_PLANE0, GL_CLIP_PLANE1,
                                 GL_CLIP_PLANE2, GL_CLIP_PLANE3, GL_CLIP_PLANE4, GL_CLIP_PLANE5};
  GLboolean mask[4] = {0};
  if (rs_picture_gl_samples_target()) return 0;
  for (size_t i = 0; i < sizeof never / sizeof *never; i++)
    if (gl.IsEnabled(never[i])) return 0;
  if ((t->depth || !t->color) && (gl.IsEnabled(GL_DEPTH_TEST) || gl.IsEnabled(GL_STENCIL_TEST) ||
                                  (g_bounds && gl.IsEnabled(GL_DEPTH_BOUNDS_TEST_EXT))))
    return 0;
  gl.GetBooleanv(GL_COLOR_WRITEMASK, mask);
  return mask[0] && mask[1] && mask[2] && mask[3] && unscissored(t->w, t->h);
}

// Six indices are two triangles with a common edge, each going round it the same way (one has it from A to B, the other
// from B to A)
static int one_edge(GLenum type, const void *indices) {
  uint32_t i[6] = {0};
  if (type == GL_UNSIGNED_INT) {
    gl.GetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)indices, sizeof i, i);
  } else if (type == GL_UNSIGNED_SHORT) {
    uint16_t s[6] = {0};
    gl.GetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)indices, sizeof s, s);
    for (int k = 0; k < 6; k++) i[k] = s[k];
  } else {
    return 0;
  }
  for (int a = 0; a < 3; a++)
    for (int b = 0; b < 3; b++)
      if (i[a] == i[3 + (b + 1) % 3] && i[(a + 1) % 3] == i[3 + b]) return 1;
  return 0;
}

typedef struct {
  uint64_t hash;
  GLuint query[2];  // being measured: the pixels of the triangles that face the front, and the back
  unsigned char front, back;  // which of them the draw draws
  unsigned char covers;
} measured;
static measured g_measured[64];

static void measure(measured *m, const facts *f, GLenum mode, GLint first, GLsizei count, GLenum type,
                    const void *indices) {
  GLint face = GL_BACK, busy = 0;
  GLboolean cull = gl.IsEnabled(GL_CULL_FACE);
  if (m->query[0]) gl.DeleteQueries(2, m->query);
  memset(m, 0, sizeof *m);
  gl.GetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &busy);
  if (busy) return;
  m->hash = rs_hash(f->v, (size_t)f->n * sizeof *f->v);
  if (mode == GL_TRIANGLES && count == 6 && !(type && one_edge(type, indices))) return;
  gl.GetIntegerv(GL_CULL_FACE_MODE, &face);
  m->front = !cull || face == GL_BACK, m->back = !cull || face == GL_FRONT;
  gl.GenQueries(2, m->query);
  gl.ColorMask(0, 0, 0, 0);
  if (!cull) gl.Enable(GL_CULL_FACE);
  for (int i = 0; i < 2; i++) {
    gl.CullFace(i ? GL_FRONT : GL_BACK);
    gl.BeginQuery(GL_SAMPLES_PASSED, m->query[i]);
    if (type) gl.DrawElements(mode, count, type, indices);
    else gl.DrawArrays(mode, first, count);
    gl.EndQuery(GL_SAMPLES_PASSED);
  }
  gl.CullFace((GLenum)face);
  if (!cull) gl.Disable(GL_CULL_FACE);
  gl.ColorMask(1, 1, 1, 1);
  g_count[2]++;
}

// The answer of a measurement, once the chip has it (never waited for)
static void answer(measured *m, GLuint pixels) {
  GLuint ready = 0, got[2] = {0, 0};
  gl.GetQueryObjectuiv(m->query[1], GL_QUERY_RESULT_AVAILABLE, &ready);
  if (!ready) return;
  for (int i = 0; i < 2; i++) gl.GetQueryObjectuiv(m->query[i], GL_QUERY_RESULT, &got[i]);
  gl.DeleteQueries(2, m->query);
  m->query[0] = m->query[1] = 0;
  m->covers = (m->front && got[0] == pixels && !got[1]) || (m->back && got[1] == pixels && !got[0]);
}

void rs_tiles_draw(int plain, GLenum mode, GLint first, GLsizei count, GLenum type, const void *indices) {
  rs_tiles_target t;
  rs_tiles_fresh = 0;
  if (!rs_picture_gl_target(&t)) {
    g_nused = 0;
    return;
  }
  if (t.depth) used_with(&t, count >= 3);
  if (!plain || !((mode == GL_TRIANGLES && (count == 3 || count == 6)) ||
                  ((mode == GL_TRIANGLE_STRIP || mode == GL_TRIANGLE_FAN) && (count == 3 || count == 4))))
    return;
  if (!t.color) rs_picture_gl_window(&t.w, &t.h);
  if (t.w <= 0 || t.h <= 0 || !candidate(&t)) return;
  facts f = {.n = 0, .arrays = 0};
  GLint state[8] = {0};
  gl.GetIntegerv(GL_VIEWPORT, state);
  gl.GetIntegerv(GL_POLYGON_MODE, state + 4);
  gl.GetIntegerv(GL_CULL_FACE_MODE, state + 6);
  gl.GetIntegerv(GL_FRONT_FACE, state + 7);
  if (!covers(state, t.w, t.h)) return;
  for (int i = 0; i < 8; i++) put(&f, (uint32_t)state[i]);
  put(&f, gl.IsEnabled(GL_CULL_FACE)), put(&f, g_clamp && gl.IsEnabled(GL_DEPTH_CLAMP));
  // (the window is upside down for the chip, and v3d gives a pixel just on an edge to the other side there)
  put(&f, (uint32_t)t.w), put(&f, (uint32_t)t.h), put(&f, !t.color);
  put(&f, mode), put(&f, (uint32_t)first), put(&f, (uint32_t)count), put(&f, type);
  put(&f, (uint32_t)(uintptr_t)indices), put(&f, (uint32_t)((uint64_t)(uintptr_t)indices >> 32));
  if (!put_program(&f) || !put_vertices(&f, type)) return;
  uint64_t hash = rs_hash(f.v, (size_t)f.n * sizeof *f.v);
  static unsigned next;
  measured *m = NULL;
  for (int i = 0; i < 64 && !m; i++)
    if (g_measured[i].hash == hash) m = &g_measured[i];
  if (!m) {
    if (g_count[2] < 2000) measure(&g_measured[next++ % 64], &f, mode, first, count, type, indices);
    return;
  }
  if (m->query[0]) answer(m, (GLuint)t.w * (GLuint)t.h);
  if (!m->covers) return;
  GLfloat was[4];
  if (g_poison) gl.GetFloatv(GL_COLOR_CLEAR_VALUE, was), gl.ClearColor(1, 0, 1, 1);
  gl.Clear(GL_COLOR_BUFFER_BIT);
  if (g_poison) gl.ClearColor(was[0], was[1], was[2], was[3]);
  g_count[1]++;
}
