// The picture's options that are the Metal renderer's on the Mac, on Mesa (libRSSystemGL.so, beside system_gl.c):
// the same switches, read as the process starts, and the same rules as shims/opengl/src/metal's.
//
//   RS_METAL_ANISO=N (1-16, default 16): the least anisotropic filtering of a texture the game filters linearly
//   between mipmaps (trilinear or bilinear mipmapped), more than the game's own 1 to 4; 1 keeps the game's. The
//   note highway and the strings are seen at a shallow angle, where plain mipmapping blurs them along their length.
//
//   RS_METAL_MSAA=N (1 off, the default on Linux; 2, 4, 8): multisampling on the game's 3D picture. The game draws its 3D scene
//   into textures of its render size with a depth (and stencil) texture, and has no multisampling of its own on
//   this path. A framebuffer of that shape is drawn through a multisampled twin (renderbuffers of the same formats),
//   resolved into the game's own textures (colour, depth and stencil) when the game binds another framebuffer or
//   reads pixels, so whatever reads them later reads the resolved picture. As the Metal renderer has it, a twin
//   keeps its samples between passes; one that is out of date (its texture was drawn to some other way) is used
//   again only from a clear that covers all of what it holds, and until then the pass draws without
//   multisampling. The game sees its own framebuffer: the binding it asks for is the one it set. Off unless asked
//   for, unlike the Mac's 4: a GPU in a PC's processor pays for it, where Apple's does not (4x took a 1080p menu
//   from about 165 frames a second to 80 on a Ryzen 5 PRO 4650GE's Radeon).
//
// Adv Display Settings changes the two as the game runs (rs_system_gl_set_switch): a texture takes the new least
// anisotropy when it is next bound, and a twin of another sample count is made again.
//
// Supersampling (RS_METAL_SCALE above 100, the shell's upscale.c): the game's framebuffer 0 is a texture of ours at the
// render size, larger than the window, bound wherever the game binds 0 (rs_system_gl_screen); the shell scales it down
// to the window after each frame. The game sees 0 bound, as it set it. The shell's passes and the mods' overlay draw
// to the window itself, the texture held back while they do (rs_system_gl_screen_hold).
//
// RS_GL_FBO_LOG=1 logs the framebuffers the game makes and what is attached to them (a look at the game's targets).
#include <EGL/egl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/gl.h>
#include <GL/glext.h>

#include "rsp_scale.h"

#define EXPORT __attribute__((visibility("default")))

void *rs_system_gl_find(const char *name);
// A function of Mesa's, found once
#define MESA_FN(var, type, name)  \
  static __typeof__(type) var;     \
  if (!var) var = (__typeof__(type))rs_system_gl_find(name)

#ifndef GL_TEXTURE_MAX_ANISOTROPY
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#endif

// The render API's (render_gl.c), told of the game's textures here
void rs_render_gl_image(GLuint texture, GLint internal, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *data);
void rs_render_gl_bound(GLuint unit, GLuint texture);
void rs_render_gl_param(GLuint texture, GLenum pname, GLint param);
void rs_render_gl_deleted(GLsizei n, const GLuint *list);

// --- anisotropic filtering ---
// The textures bound, unit by unit (glActiveTexture and glBindTexture below keep them; render_gl.c reads them too)
GLenum g_active = GL_TEXTURE0;
GLuint g_bound_2d[32];
static GLuint g_bound_cube[32];

static int g_aniso = -1;           // the least anisotropy (RS_METAL_ANISO; Adv Display Settings sets it); -1 unread
static unsigned g_aniso_gen = 1;   // changes with it: a texture is set again when next bound

static int aniso_value(const char *e) {
  MESA_FN(get_floatv, void (*)(GLenum, GLfloat *), "glGetFloatv");
  static float most = -1;
  if (most < 0) get_floatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &most);
  int n = e && *e ? atoi(e) : 16;
  n = n < 1 ? 1 : n > 16 ? 16 : n;
  if (most >= 1 && n > most) n = (int)most;
  return n;
}

static int aniso_min(void) {
  if (g_aniso < 0) {
    g_aniso = aniso_value(getenv("RS_METAL_ANISO"));
    if (g_aniso > 1) fprintf(stderr, "[rs-gl] anisotropic filtering: at least %dx on mipmapped textures (RS_METAL_ANISO)\n", g_aniso);
  }
  return g_aniso;
}

// What the game set of a texture: whether it is filtered linearly between mipmaps, its own anisotropy, and the
// setting it was last given for
typedef struct {
  unsigned char mip;
  float own;
  unsigned gen;
} aniso_rec;
static aniso_rec *g_ar;
static GLuint g_nar;

static aniso_rec *aniso_of(GLuint t, int make) {
  if (!t) return NULL;
  if (t >= g_nar) {
    if (!make) return NULL;
    GLuint n = t + 256;
    aniso_rec *m = realloc(g_ar, n * sizeof *m);
    if (!m) return NULL;
    for (GLuint i = g_nar; i < n; i++) m[i].mip = 0, m[i].own = 1, m[i].gen = 0;
    g_ar = m, g_nar = n;
  }
  return &g_ar[t];
}

static int linear_mipmapped(GLint f) { return f == GL_LINEAR_MIPMAP_LINEAR || f == GL_LINEAR_MIPMAP_NEAREST; }
static int aniso_target(GLenum t) { return t == GL_TEXTURE_2D || t == GL_TEXTURE_CUBE_MAP; }

static GLuint bound_of(GLenum target) {
  GLuint unit = g_active - GL_TEXTURE0;
  if (unit >= 32) return 0;
  return target == GL_TEXTURE_2D ? g_bound_2d[unit] : target == GL_TEXTURE_CUBE_MAP ? g_bound_cube[unit] : 0;
}

// The anisotropy a texture should have: the game's own, and on a linearly mipmapped one no less than the least
static float aniso_want(const aniso_rec *r) {
  int least = aniso_min();
  return r->mip && least > 1 ? fmaxf(r->own, (float)least) : r->own;
}

static void aniso_apply(GLenum target, aniso_rec *r) {
  MESA_FN(set_param, void (*)(GLenum, GLenum, GLfloat), "glTexParameterf");
  set_param(target, GL_TEXTURE_MAX_ANISOTROPY, aniso_want(r));
  r->gen = g_aniso_gen;
}

// The min filter set: a linearly mipmapped texture gets the anisotropy it should have (and one that no longer is,
// its own again)
EXPORT void glTexParameteri(GLenum target, GLenum pname, GLint param) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLint), "glTexParameteri");
  real(target, pname, param);
  if (target == GL_TEXTURE_2D) rs_render_gl_param(bound_of(target), pname, param);
  if (pname != GL_TEXTURE_MIN_FILTER || !aniso_target(target)) return;
  aniso_rec *r = aniso_of(bound_of(target), 1);
  if (!r) return;
  int was = r->mip;
  r->mip = linear_mipmapped(param);
  if (r->mip || was) aniso_apply(target, r);
}

// The game's own anisotropy: kept, and no less than the least on a linearly mipmapped texture
EXPORT void glTexParameterf(GLenum target, GLenum pname, GLfloat param) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLfloat), "glTexParameterf");
  if (target == GL_TEXTURE_2D) rs_render_gl_param(bound_of(target), pname, (GLint)param);
  aniso_rec *r = pname == GL_TEXTURE_MAX_ANISOTROPY && aniso_target(target) ? aniso_of(bound_of(target), 1) : NULL;
  if (r) {
    r->own = param;
    r->gen = g_aniso_gen;
    param = aniso_want(r);
  }
  real(target, pname, param);
}

EXPORT void glActiveTexture(GLenum unit) {
  MESA_FN(real, void (*)(GLenum), "glActiveTexture");
  g_active = unit;
  real(unit);
}

// A texture bound: one set for another least anisotropy (Adv Display Settings) is set again
EXPORT void glBindTexture(GLenum target, GLuint texture) {
  MESA_FN(real, void (*)(GLenum, GLuint), "glBindTexture");
  GLuint unit = g_active - GL_TEXTURE0;
  if (unit < 32 && target == GL_TEXTURE_2D) g_bound_2d[unit] = texture, rs_render_gl_bound(unit, texture);
  if (unit < 32 && target == GL_TEXTURE_CUBE_MAP) g_bound_cube[unit] = texture;
  real(target, texture);
  aniso_rec *r = aniso_target(target) ? aniso_of(texture, 0) : NULL;
  if (r && r->mip && r->gen != g_aniso_gen) aniso_apply(target, r);
}

// --- a look at the game's targets (RS_GL_FBO_LOG=1) ---
static int fbo_log(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_GL_FBO_LOG");
    on = e && *e == '1';
  }
  return on;
}

static void fbo_say(const char *what, GLuint fbo, GLenum attachment, GLuint object, int is_texture) {
  static int told;
  if (!fbo_log() || told++ > 300) return;
  GLint w = 0, h = 0, fmt = 0;
  if (object && is_texture) {
    MESA_FN(get_level, void (*)(GLuint, GLint, GLenum, GLint *), "glGetTextureLevelParameteriv");
    get_level(object, 0, GL_TEXTURE_WIDTH, &w);
    get_level(object, 0, GL_TEXTURE_HEIGHT, &h);
    get_level(object, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
  } else if (object) {
    MESA_FN(get_rb, void (*)(GLuint, GLenum, GLint *), "glGetNamedRenderbufferParameteriv");
    get_rb(object, GL_RENDERBUFFER_WIDTH, &w);
    get_rb(object, GL_RENDERBUFFER_HEIGHT, &h);
    get_rb(object, GL_RENDERBUFFER_INTERNAL_FORMAT, &fmt);
  }
  fprintf(stderr, "[rs-gl] fbo %u: %s 0x%x <- %s %u, %d x %d, format 0x%x\n", fbo, what, attachment,
          is_texture ? "texture" : "renderbuffer", object, w, h, fmt);
}

static GLuint bound_fbo(void) {
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  GLint b = 0;
  get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &b);
  return (GLuint)b;
}

// --- multisampling (RS_METAL_MSAA) ---
// The game's state that decides a clear covers a whole target, kept as it sets it (no glGet in a frame)
static GLboolean g_scissor, g_color_mask[4] = {1, 1, 1, 1}, g_depth_mask = 1;
static GLuint g_stencil_mask = ~0u;
static int g_msaa = -1;  // the samples (RS_METAL_MSAA; Adv Display Settings sets it); -1 unread

static int msaa_value(const char *e) {
  int n = e && *e ? atoi(e) : 1;
  n = n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1;
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  static GLint most = -1;
  if (most < 0) get_integerv(GL_MAX_SAMPLES, &most);
  while (n > 1 && n > most) n >>= 1;
  return n;
}

static void msaa_say(int n, const char *how) {
  fprintf(stderr, "[rs-gl] %s (RS_METAL_MSAA%s)\n", n > 1 ? "multisampling on the game's 3D picture" : "multisampling off", how);
  if (n > 1) fprintf(stderr, "[rs-gl]   %dx on its render-sized targets with depth\n", n);
}

static int msaa_samples(void) {
  if (g_msaa < 0) msaa_say(g_msaa = msaa_value(getenv("RS_METAL_MSAA")), "");
  return g_msaa;
}

// A texture the game attaches: its size and format as last specified, and its multisampled twin
typedef struct {
  GLint w, h, format;  // level 0 (format: the internal format asked for, 0 unknown)
  GLuint twin;         // renderbuffer, 0 none
  GLint twin_w, twin_h, twin_format, twin_samples;
  int valid;           // the twin holds what the texture last had drawn to it
} tex_rec;

// A framebuffer of the game's: its colour and depth attachments (textures, level 0), and its twin
typedef struct {
  GLuint color, depth;  // textures, 0 none
  int depth_stencil;    // the depth texture is the stencil attachment too
  int other;            // something else attached (a renderbuffer, a level, a second colour): never twinned
  GLuint twin;          // framebuffer, 0 none
  GLuint twin_color, twin_depth;  // the renderbuffers its attachments were made with
} fbo_rec;

static tex_rec *g_tex;
static GLuint g_ntex;
static fbo_rec *g_fbo;
static GLuint g_nfbo;
static GLuint g_bound;    // the game's framebuffer, as it bound it (GL_FRAMEBUFFER)
static int g_on_twin;     // its twin is bound in its place

// --- supersampling: framebuffer 0 at the render size ---
static GLuint g_screen, g_screen_tex, g_screen_depth;  // ours, 0 none (the window is the game's 0)
static GLint g_screen_w, g_screen_h;
static int g_held;  // the shell's passes are drawing: 0 is the window's own

// What the game's framebuffer FB is in the driver: ours for 0 while there is one and it is not held
static GLuint target_of(GLuint fb) { return !fb && g_screen && !g_held ? g_screen : fb; }

static tex_rec *tex_of(GLuint t, int make) {
  if (!t) return NULL;
  if (t >= g_ntex) {
    if (!make) return NULL;
    GLuint n = t + 64;
    tex_rec *m = realloc(g_tex, n * sizeof *m);
    if (!m) return NULL;
    memset(m + g_ntex, 0, (n - g_ntex) * sizeof *m);
    g_tex = m, g_ntex = n;
  }
  return &g_tex[t];
}

static fbo_rec *fbo_of(GLuint f, int make) {
  if (!f) return NULL;
  if (f >= g_nfbo) {
    if (!make) return NULL;
    GLuint n = f + 16;
    fbo_rec *m = realloc(g_fbo, n * sizeof *m);
    if (!m) return NULL;
    memset(m + g_nfbo, 0, (n - g_nfbo) * sizeof *m);
    g_fbo = m, g_nfbo = n;
  }
  return &g_fbo[f];
}

// The size the game renders at: the window's surface, at the render scale (the shell's upscale.c)
static void render_size(GLint *w, GLint *h) {
  EGLDisplay d = eglGetCurrentDisplay();
  EGLSurface s = eglGetCurrentSurface(EGL_DRAW);
  EGLint sw = 0, sh = 0;
  if (d != EGL_NO_DISPLAY && s != EGL_NO_SURFACE) {
    eglQuerySurface(d, s, EGL_WIDTH, &sw);
    eglQuerySurface(d, s, EGL_HEIGHT, &sh);
  }
  double scale = rsp_metal_scale();
  *w = (GLint)lround(sw * scale), *h = (GLint)lround(sh * scale);
}

// The level-0 size and the internal format of a texture, asked of the driver (when a twin is made: not in every frame)
static void tex_query(GLuint t, tex_rec *r) {
  MESA_FN(get_level, void (*)(GLuint, GLint, GLenum, GLint *), "glGetTextureLevelParameteriv");
  get_level(t, 0, GL_TEXTURE_WIDTH, &r->w);
  get_level(t, 0, GL_TEXTURE_HEIGHT, &r->h);
  get_level(t, 0, GL_TEXTURE_INTERNAL_FORMAT, &r->format);
}

// A framebuffer of the twinned shape, at the render size: its twin made (or made again at a new size), or NULL
static fbo_rec *twinnable(GLuint f) {
  fbo_rec *r = fbo_of(f, 0);
  if (!r || r->other || !r->color || !r->depth || msaa_samples() < 2) return NULL;
  tex_rec *c = tex_of(r->color, 1), *d = tex_of(r->depth, 1);
  if (!c || !d) return NULL;
  if (!c->format || !d->format) tex_query(r->color, c), tex_query(r->depth, d);
  GLint w, h;
  render_size(&w, &h);
  if (c->w != w || c->h != h || d->w != w || d->h != h || w <= 0) return NULL;
  MESA_FN(gen_rb, void (*)(GLsizei, GLuint *), "glGenRenderbuffers");
  MESA_FN(bind_rb, void (*)(GLenum, GLuint), "glBindRenderbuffer");
  MESA_FN(storage, void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei), "glRenderbufferStorageMultisample");
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  int n = msaa_samples();
  for (tex_rec *t = c; t; t = t == c ? d : NULL) {
    if (t->twin && t->twin_w == w && t->twin_h == h && t->twin_format == t->format && t->twin_samples == n) continue;
    GLint was = 0;
    get_integerv(GL_RENDERBUFFER_BINDING, &was);
    if (!t->twin) gen_rb(1, &t->twin);
    bind_rb(GL_RENDERBUFFER, t->twin);
    storage(GL_RENDERBUFFER, n, (GLenum)t->format, w, h);
    bind_rb(GL_RENDERBUFFER, (GLuint)was);
    t->twin_w = w, t->twin_h = h, t->twin_format = t->format, t->twin_samples = n, t->valid = 0;
  }
  if (!r->twin || r->twin_color != c->twin || r->twin_depth != d->twin) {
    MESA_FN(gen_fb, void (*)(GLsizei, GLuint *), "glGenFramebuffers");
    MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
    MESA_FN(attach_rb, void (*)(GLenum, GLenum, GLenum, GLuint), "glFramebufferRenderbuffer");
    MESA_FN(status, GLenum (*)(GLenum), "glCheckFramebufferStatus");
    if (!r->twin) gen_fb(1, &r->twin);
    GLint was = 0;
    get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &was);
    bind_fb(GL_DRAW_FRAMEBUFFER, r->twin);
    attach_rb(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, c->twin);
    attach_rb(GL_DRAW_FRAMEBUFFER, r->depth_stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, d->twin);
    GLenum ok = status(GL_DRAW_FRAMEBUFFER);
    bind_fb(GL_DRAW_FRAMEBUFFER, (GLuint)was);
    r->twin_color = c->twin, r->twin_depth = d->twin;
    static int told;
    if (ok != GL_FRAMEBUFFER_COMPLETE) {
      if (!told++) fprintf(stderr, "[rs-gl] multisampling: a twin is not complete (0x%x): that target draws without\n", ok);
      return NULL;
    }
    if (told++ < 4) fprintf(stderr, "[rs-gl] multisampling: framebuffer %u, %dx%d, %dx\n", f, w, h, n);
  }
  return r;
}

// The twin's samples into the game's textures: colour, depth, and stencil with it
static void resolve(GLuint f) {
  fbo_rec *r = fbo_of(f, 0);
  if (!r || !r->twin) return;
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  MESA_FN(blit, void (*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum), "glBlitFramebuffer");
  MESA_FN(disable, void (*)(GLenum), "glDisable");
  MESA_FN(enable, void (*)(GLenum), "glEnable");
  tex_rec *c = tex_of(r->color, 0);
  if (!c) return;
  bind_fb(GL_READ_FRAMEBUFFER, r->twin);
  bind_fb(GL_DRAW_FRAMEBUFFER, f);
  if (g_scissor) disable(GL_SCISSOR_TEST);  // (a blit is scissored)
  blit(0, 0, c->twin_w, c->twin_h, 0, 0, c->twin_w, c->twin_h,
       GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | (r->depth_stencil ? GL_STENCIL_BUFFER_BIT : 0), GL_NEAREST);
  if (g_scissor) enable(GL_SCISSOR_TEST);
}

// Leaves the twin: resolved, and the game's own framebuffer bound in its place
static void leave_twin(void) {
  if (!g_on_twin) return;
  resolve(g_bound);
  g_on_twin = 0;
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  bind_fb(GL_FRAMEBUFFER, target_of(g_bound));
}

// What a framebuffer's textures get drawn through: anything but the twin puts the twins out of date
static void outdate(GLuint f) {
  fbo_rec *r = fbo_of(f, 0);
  if (!r) return;
  tex_rec *t;
  if ((t = tex_of(r->color, 0))) t->valid = 0;
  if ((t = tex_of(r->depth, 0))) t->valid = 0;
}

EXPORT void glBindFramebuffer(GLenum target, GLuint framebuffer) {
  MESA_FN(real, void (*)(GLenum, GLuint), "glBindFramebuffer");
  if (target != GL_FRAMEBUFFER) {  // (the game binds both at once; anything else goes past, from the game's own)
    leave_twin();
    real(target, target_of(framebuffer));
    return;
  }
  if (g_on_twin && framebuffer == g_bound) return;
  leave_twin();
  g_bound = framebuffer;
  fbo_rec *r = twinnable(framebuffer);
  tex_rec *c = r ? tex_of(r->color, 0) : NULL, *d = r ? tex_of(r->depth, 0) : NULL;
  if (fbo_log() && r) {  // how the twinned passes go: in their twin at once, or not (yet)
    static unsigned long twin, plain;
    if (c->valid && d->valid) twin++;
    else plain++;
    if ((twin + plain) % 600 == 0)
      fprintf(stderr, "[rs-gl] multisampling: of %lu binds of a twinned target, %lu in the twin at once\n", twin + plain, twin);
  }
  if (r && c->valid && d->valid) {
    real(GL_FRAMEBUFFER, r->twin);
    g_on_twin = 1;
    return;
  }
  real(GL_FRAMEBUFFER, target_of(framebuffer));
  outdate(framebuffer);
}

EXPORT void glClear(GLbitfield mask) {
  MESA_FN(real, void (*)(GLbitfield), "glClear");
  if (!g_on_twin && g_bound) {
    fbo_rec *r = twinnable(g_bound);
    if (r) {
      // a clear of all of a target makes its twin as good as the target: when that leaves both up to date, the
      // pass goes on in the twin
      int whole = !g_scissor;
      tex_rec *c = tex_of(r->color, 0), *d = tex_of(r->depth, 0);
      int c_ok = c->valid || (whole && (mask & GL_COLOR_BUFFER_BIT) && g_color_mask[0] && g_color_mask[1] &&
                              g_color_mask[2] && g_color_mask[3]);
      int d_ok = d->valid || (whole && (mask & GL_DEPTH_BUFFER_BIT) && g_depth_mask &&
                              (!r->depth_stencil || ((mask & GL_STENCIL_BUFFER_BIT) && (g_stencil_mask & 0xff) == 0xff)));
      if (fbo_log()) {
        static unsigned long clears, taken;
        clears++, taken += c_ok && d_ok;
        if (clears % 300 == 0)
          fprintf(stderr, "[rs-gl] multisampling: of %lu clears of a target out of its twin, %lu took it in\n", clears, taken);
      }
      if (c_ok && d_ok) {
        MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
        bind_fb(GL_FRAMEBUFFER, r->twin);
        g_on_twin = 1;
        c->valid = d->valid = 1;
      }
    }
  }
  real(mask);
}

EXPORT void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *pixels) {
  MESA_FN(real, void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *), "glReadPixels");
  if (g_on_twin) leave_twin();  // (the twin stays up to date: the pass may go on in the target, without it)
  real(x, y, w, h, format, type, pixels);
}

EXPORT void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLenum, GLuint, GLint), "glFramebufferTexture2D");
  leave_twin();
  real(target, attachment, textarget, texture, level);
  if (fbo_log()) fbo_say(level ? "texture level" : "texture", bound_fbo(), attachment, texture, 1);
  fbo_rec *r = fbo_of(g_bound, 1);
  if (!r) return;
  int plain = textarget == GL_TEXTURE_2D && level == 0;
  if (attachment == GL_COLOR_ATTACHMENT0) {
    r->color = plain ? texture : 0;
    if (texture && !plain) r->other = 1;
  } else if (attachment == GL_DEPTH_ATTACHMENT || attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
    r->depth = plain ? texture : 0;
    r->depth_stencil = attachment == GL_DEPTH_STENCIL_ATTACHMENT;
    if (texture && !plain) r->other = 1;
  } else if (attachment == GL_STENCIL_ATTACHMENT) {
    if (texture && texture != r->depth) r->other = 1;
    else if (texture) r->depth_stencil = 1;
  } else if (texture) {
    r->other = 1;
  }
  if (texture) {
    tex_rec *t = tex_of(texture, 1);
    if (t) t->format = 0, t->valid = 0;  // asked of the driver again when a twin is made
  }
}

EXPORT void glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLenum, GLuint), "glFramebufferRenderbuffer");
  leave_twin();
  real(target, attachment, rbtarget, rb);
  if (fbo_log()) fbo_say("renderbuffer", bound_fbo(), attachment, rb, 0);
  fbo_rec *r = fbo_of(g_bound, 1);
  if (r && rb) r->other = 1;  // (the game's targets are textures: one with a renderbuffer is left as it is)
}

EXPORT void glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint *params) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLenum, GLint *), "glGetFramebufferAttachmentParameteriv");
  leave_twin();
  real(target, attachment, pname, params);
}

EXPORT void glDeleteFramebuffers(GLsizei n, const GLuint *list) {
  MESA_FN(real, void (*)(GLsizei, const GLuint *), "glDeleteFramebuffers");
  MESA_FN(del_fb, void (*)(GLsizei, const GLuint *), "glDeleteFramebuffers");
  for (GLsizei i = 0; i < n; i++) {
    if (list[i] == g_bound) leave_twin(), g_bound = 0;
    fbo_rec *r = fbo_of(list[i], 0);
    if (r) {
      if (r->twin) del_fb(1, &r->twin);
      memset(r, 0, sizeof *r);
    }
  }
  real(n, list);
}

EXPORT void glDeleteTextures(GLsizei n, const GLuint *list) {
  MESA_FN(real, void (*)(GLsizei, const GLuint *), "glDeleteTextures");
  MESA_FN(del_rb, void (*)(GLsizei, const GLuint *), "glDeleteRenderbuffers");
  for (GLsizei i = 0; i < n; i++) {
    tex_rec *t = tex_of(list[i], 0);
    if (t) {
      if (t->twin) del_rb(1, &t->twin);
      memset(t, 0, sizeof *t);
    }
    for (int u = 0; list[i] && u < 32; u++) {  // (a bound texture deleted leaves 0 bound in its place)
      if (g_bound_2d[u] == list[i]) g_bound_2d[u] = 0;
      if (g_bound_cube[u] == list[i]) g_bound_cube[u] = 0;
    }
  }
  rs_render_gl_deleted(n, list);
  real(n, list);
}

// A texture specified again: its size and format as given (a twin of another size is made again), and the render
// API's rule found again
EXPORT void glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format,
                         GLenum type, const void *data) {
  MESA_FN(real, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), "glTexImage2D");
  real(target, level, internal, w, h, border, format, type, data);
  if (target != GL_TEXTURE_2D || level) return;
  GLuint unit = g_active - GL_TEXTURE0;
  if (unit >= 32) return;
  tex_rec *t = tex_of(g_bound_2d[unit], 0);
  if (t) t->w = w, t->h = h, t->format = 0, t->valid = 0;
  rs_render_gl_image(g_bound_2d[unit], internal, w, h, format, type, data);
}


// The state a clear depends on, kept as the game sets it
EXPORT void glEnable(GLenum cap) {
  MESA_FN(real, void (*)(GLenum), "glEnable");
  if (cap == GL_SCISSOR_TEST) g_scissor = 1;
  real(cap);
}

EXPORT void glDisable(GLenum cap) {
  MESA_FN(real, void (*)(GLenum), "glDisable");
  if (cap == GL_SCISSOR_TEST) g_scissor = 0;
  real(cap);
}

EXPORT void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
  MESA_FN(real, void (*)(GLboolean, GLboolean, GLboolean, GLboolean), "glColorMask");
  g_color_mask[0] = r, g_color_mask[1] = g, g_color_mask[2] = b, g_color_mask[3] = a;
  real(r, g, b, a);
}

EXPORT void glDepthMask(GLboolean on) {
  MESA_FN(real, void (*)(GLboolean), "glDepthMask");
  g_depth_mask = on;
  real(on);
}

EXPORT void glStencilMask(GLuint mask) {
  MESA_FN(real, void (*)(GLuint), "glStencilMask");
  g_stencil_mask = mask;
  real(mask);
}

// The framebuffer bound, as the game bound it (system_gl.c's glGetIntegerv asks here first): 1 when answered
int rs_picture_gl_binding(GLenum pname, GLint *data) {
  if (pname != GL_FRAMEBUFFER_BINDING && pname != GL_READ_FRAMEBUFFER_BINDING) return 0;
  if (!g_on_twin && target_of(g_bound) == g_bound) return 0;
  *data = (GLint)g_bound;
  return 1;
}

// The shell's (upscale.c): the game's framebuffer 0 is W x H from now on, a texture the shell scales down to the window;
// 0 x 0 gives the game the window back. Made again at a new size. The texture's name, or 0 (none, or not to be had).
EXPORT GLuint rs_system_gl_screen(int w, int h) {
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  if (w > 0 && h > 0 && g_screen && w == g_screen_w && h == g_screen_h) return g_screen_tex;
  MESA_FN(gen_fb, void (*)(GLsizei, GLuint *), "glGenFramebuffers");
  MESA_FN(del_fb, void (*)(GLsizei, const GLuint *), "glDeleteFramebuffers");
  MESA_FN(gen_tex, void (*)(GLsizei, GLuint *), "glGenTextures");
  MESA_FN(del_tex, void (*)(GLsizei, const GLuint *), "glDeleteTextures");
  MESA_FN(bind_tex, void (*)(GLenum, GLuint), "glBindTexture");
  MESA_FN(tex_image, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), "glTexImage2D");
  MESA_FN(tex_param, void (*)(GLenum, GLenum, GLint), "glTexParameteri");
  MESA_FN(gen_rb, void (*)(GLsizei, GLuint *), "glGenRenderbuffers");
  MESA_FN(del_rb, void (*)(GLsizei, const GLuint *), "glDeleteRenderbuffers");
  MESA_FN(bind_rb, void (*)(GLenum, GLuint), "glBindRenderbuffer");
  MESA_FN(storage, void (*)(GLenum, GLenum, GLsizei, GLsizei), "glRenderbufferStorage");
  MESA_FN(attach_tex, void (*)(GLenum, GLenum, GLenum, GLuint, GLint), "glFramebufferTexture2D");
  MESA_FN(attach_rb, void (*)(GLenum, GLenum, GLenum, GLuint), "glFramebufferRenderbuffer");
  MESA_FN(status, GLenum (*)(GLenum), "glCheckFramebufferStatus");
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  int was_ours = target_of(g_bound) != g_bound && !g_on_twin;  // (ours is bound now: the game's 0)
  if (g_screen) {
    if (was_ours) bind_fb(GL_FRAMEBUFFER, 0);
    del_fb(1, &g_screen), del_tex(1, &g_screen_tex), del_rb(1, &g_screen_depth);
    g_screen = g_screen_tex = g_screen_depth = 0, g_screen_w = g_screen_h = 0;
  }
  if (w <= 0 || h <= 0) return 0;
  GLint tex_was = 0, rb_was = 0, fb_was = 0;
  get_integerv(GL_TEXTURE_BINDING_2D, &tex_was);
  get_integerv(GL_RENDERBUFFER_BINDING, &rb_was);
  get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb_was);
  gen_tex(1, &g_screen_tex);
  bind_tex(GL_TEXTURE_2D, g_screen_tex);
  tex_image(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  tex_param(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);  // (the shell's downscale samples it bilinearly)
  tex_param(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  tex_param(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  tex_param(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  bind_tex(GL_TEXTURE_2D, (GLuint)tex_was);
  gen_rb(1, &g_screen_depth);  // the window's depth and stencil (24 and 8 bits: the shell's context asks for them)
  bind_rb(GL_RENDERBUFFER, g_screen_depth);
  storage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
  bind_rb(GL_RENDERBUFFER, (GLuint)rb_was);
  gen_fb(1, &g_screen);
  bind_fb(GL_DRAW_FRAMEBUFFER, g_screen);
  attach_tex(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_screen_tex, 0);
  attach_rb(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_screen_depth);
  GLenum ok = status(GL_DRAW_FRAMEBUFFER);
  bind_fb(GL_DRAW_FRAMEBUFFER, was_ours ? 0 : (GLuint)fb_was);
  if (ok != GL_FRAMEBUFFER_COMPLETE) {
    fprintf(stderr, "[rs-gl] supersampling: a %dx%d framebuffer is not complete (0x%x): the window is drawn to as it is\n",
            w, h, ok);
    del_fb(1, &g_screen), del_tex(1, &g_screen_tex), del_rb(1, &g_screen_depth);
    g_screen = g_screen_tex = g_screen_depth = 0;
    return 0;
  }
  g_screen_w = w, g_screen_h = h;
  fprintf(stderr, "[rs-gl] supersampling: the game draws at %dx%d\n", w, h);
  if (!g_on_twin && !g_bound && !g_held) bind_fb(GL_FRAMEBUFFER, g_screen);
  return g_screen_tex;
}

// The shell's passes (HELD 1): the game's 0 is the window until they are done (0), when the game's binding is put
// back as it set it.
EXPORT void rs_system_gl_screen_hold(int held) {
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  held = held != 0;
  if (held == g_held) return;
  int was_ours = target_of(g_bound) != g_bound && !g_on_twin;
  g_held = held;
  if (!g_screen || g_bound || g_on_twin) return;
  if (held && was_ours) bind_fb(GL_FRAMEBUFFER, 0);
  else if (!held) bind_fb(GL_FRAMEBUFFER, g_screen);
}

// A switch changed as the game runs (Adv Display Settings, through the shell's rsp_live_switch): RS_METAL_MSAA and
// RS_METAL_ANISO from the next frame on. 1 when taken.
EXPORT int rs_system_gl_set_switch(const char *name, const char *value) {
  if (!name) return 0;
  if (!strcmp(name, "RS_METAL_MSAA")) {
    msaa_say(g_msaa = msaa_value(value), ", from the next frame on");
    return 1;
  }
  if (!strcmp(name, "RS_METAL_ANISO")) {
    g_aniso = aniso_value(value);
    g_aniso_gen++;
    fprintf(stderr, "[rs-gl] anisotropic filtering: at least %dx, from the next frame on (RS_METAL_ANISO)\n", g_aniso);
    return 1;
  }
  return 0;
}
