// The picture's options that are the Metal renderer's on the Mac, on Mesa (libRSSystemGL.so, beside system_gl.c):
// the same switches, read as the process starts, and the same rules as shims/opengl/src/metal's.
//
//   RS_METAL_ANISO=N (1-16, default 16): the least anisotropic filtering of a texture the game filters linearly
//   between mipmaps (trilinear or bilinear mipmapped), more than the game's own 1 to 4; 1 keeps the game's. The
//   note highway and the strings are seen at a shallow angle, where plain mipmapping blurs them along their length.
//   On a Raspberry Pi's graphics (V3D) the default is 1: 16x took a fifth of a song's frame there (12 to 15 of 70 ms at
//   1080p on a Raspberry Pi 5).
//
//   RS_METAL_MSAA=N (1 off, the default on Linux; 2, 4, 8): multisampling on the game's 3D picture. The game draws its 3D scene
//   into textures of its render size with a depth (and stencil) texture, and has no multisampling of its own on
//   this path. A framebuffer of that shape is drawn through a multisampled twin (renderbuffers of the same formats),
//   resolved into the game's own textures (colour, depth and stencil) when the game binds another framebuffer or
//   reads pixels, so whatever reads them later reads the resolved picture. As the Metal renderer has it, a twin
//   keeps its samples between passes; one that is out of date (its texture was drawn to some other way) is used
//   again only from a clear that covers all of what it holds, and until then the pass draws without
//   multisampling (but on Learn & Play's back buffer: fill_twin). The game sees its own framebuffer: the binding it
//   asks for is the one it set. Off unless asked for, unlike the Mac's 4: a GPU in a PC's processor pays for it, where
//   Apple's does not (4x took a 1080p menu from about 165 frames a second to 80 on a Ryzen 5 PRO 4650GE's Radeon).
//   Learn & Play's Direct3D 9 layer has one framebuffer, whose attachments it changes for each target, with a depth that
//   is a renderbuffer: such a framebuffer's pass begins where the layer asks for its status, once they are in place, and
//   the render size is the back buffer's (rs_system_gl_back_buffer).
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
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/gl.h>
#include <GL/glext.h>

#include "gles.h"
#include "hdr_gl.h"
#include "rsp_scale.h"
#include "tile_gl.h"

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

// Whether the driver's graphics chip is a Raspberry Pi's: Mesa names it "V3D 7.1.7.0" (a Pi 5's), "V3D 4.2.14.0" (a Pi
// 4's) or "VC4 V3D 2.1"
int rs_picture_gl_videocore(void) {
  static int is = -1;
  if (is < 0) {
    MESA_FN(get_string, const GLubyte *(*)(GLenum), "glGetString");
    const char *chip = (const char *)get_string(GL_RENDERER);
    if (!chip) return 0;  // (no context yet)
    is = strstr(chip, "V3D") || strstr(chip, "VideoCore");
  }
  return is;
}

// --- anisotropic filtering ---
// The textures bound, unit by unit (glActiveTexture and glBindTexture below keep them; render_gl.c reads them too)
GLenum g_active = GL_TEXTURE0;
GLuint g_bound_2d[32];
static GLuint g_bound_cube[32];

static int g_aniso = -1;           // the least anisotropy (RS_METAL_ANISO; Adv Display Settings sets it); -1 unread
static unsigned g_aniso_gen = 1;   // changes with it: a texture is set again when next bound

// Without a value: 16, and on a Raspberry Pi's graphics the game's own
static int aniso_default(void) { return rs_picture_gl_videocore() ? 1 : 16; }

static int aniso_value(const char *e) {
  MESA_FN(get_floatv, void (*)(GLenum, GLfloat *), "glGetFloatv");
  static float most = -1;
  if (most < 0) get_floatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &most);
  int n = e && *e ? atoi(e) : aniso_default();
  n = n < 1 ? 1 : n > 16 ? 16 : n;
  if (most >= 1 && n > most) n = (int)most;
  return n;
}

// The log's line: what was taken, and whether it was asked for or is the default, and why
static void aniso_say(const char *asked, const char *when) {
  char how[24], why[96];
  snprintf(how, sizeof how, g_aniso > 1 ? "at least %dx" : "the game's own", g_aniso);
  if (asked && *asked) snprintf(why, sizeof why, "RS_METAL_ANISO=%s", asked);
  else snprintf(why, sizeof why, "the default%s",
                rs_picture_gl_videocore() ? " on a Raspberry Pi's graphics, where 16x is slow" : "");
  fprintf(stderr, "[rs-gl] anisotropic filtering: %s on mipmapped textures%s (%s)\n", how, when, why);
}

static int aniso_min(void) {
  if (g_aniso < 0) {
    const char *e = getenv("RS_METAL_ANISO");
    g_aniso = aniso_value(e);
    aniso_say(e, "");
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

static void own_unit(GLuint unit);  // a draw that samples the target it draws into (below)

// A texture bound: one set for another least anisotropy (Adv Display Settings) is set again
EXPORT void glBindTexture(GLenum target, GLuint texture) {
  MESA_FN(real, void (*)(GLenum, GLuint), "glBindTexture");
  GLuint unit = g_active - GL_TEXTURE0;
  if (unit < 32 && target == GL_TEXTURE_2D)
    g_bound_2d[unit] = texture, rs_render_gl_bound(unit, texture), own_unit(unit);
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
static GLint g_box[4];  // the scissor's: x, y, width, height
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

// A texture or a renderbuffer the game attaches: its size and format as last specified, and its multisampled twin
typedef struct {
  GLint w, h, format;  // level 0 (format: the internal format asked for, 0 unknown)
  GLuint twin;         // renderbuffer, 0 none
  GLint twin_w, twin_h, twin_format, twin_samples;
  int valid;           // the twin holds what the texture last had drawn to it
  int hdr;             // HDR_... (Real glow: rs_picture_gl_hdr_draw)
} tex_rec;

// A framebuffer of the game's: its attachments (textures, level 0; its depth and stencil can be a renderbuffer), and its
// twin
typedef struct {
  GLuint color, depth, stencil;  // 0 none
  int depth_rb, stencil_rb;      // renderbuffers, not textures
  int depth_stencil;             // the depth is the stencil attachment too
  int other;                     // something else attached (OTHER_...): not twinned
  int asked;                     // glCheckFramebufferStatus was called on it
  int by_status;                 // attachments changed since, by Learn & Play's layer, which asks after each change (the
                                 // Mac game need not): a pass on it begins where it asks
  GLuint twin;                   // framebuffer, 0 none
  GLuint twin_color, twin_depth;  // the renderbuffers its attachments were made with
  int twin_stencil;               // and whether the depth's is the stencil's too
  unsigned twin_gen;              // g_twin_gen then
} fbo_rec;
// (a level, a cube's face, a second colour; and nothing else, but that it shows Learn & Play's back buffer)
enum { OTHER_COLOR = 1, OTHER_DEPTH = 2, OTHER_STENCIL = 4, OTHER_MORE = 8, OTHER_SHOWN = 16 };
static unsigned g_twin_gen;  // changes as a renderbuffer of ours is deleted, whose name the next may take

enum { HDR_PLAIN = 1, HDR_FLOAT };  // looked at: 8 bits as the game has it, or half floats

typedef struct {
  tex_rec *r;
  GLuint n;
} tex_recs;
static tex_recs g_tex, g_rb;  // by name: the textures, the renderbuffers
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

static tex_rec *rec_of(tex_recs *l, GLuint t, int make) {
  if (!t) return NULL;
  if (t >= l->n) {
    if (!make) return NULL;
    GLuint n = t + 64;
    tex_rec *m = realloc(l->r, n * sizeof *m);
    if (!m) return NULL;
    memset(m + l->n, 0, (n - l->n) * sizeof *m);
    l->r = m, l->n = n;
  }
  return &l->r[t];
}
static tex_rec *tex_of(GLuint t, int make) { return rec_of(&g_tex, t, make); }
static tex_rec *depth_of(const fbo_rec *r, int make) { return rec_of(r->depth_rb ? &g_rb : &g_tex, r->depth, make); }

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

// Learn & Play's back buffer, told as it is made (rs_gfx.c), and the framebuffer that shows it, which is never twinned
static GLint g_back_w, g_back_h;
static GLuint g_back_fbo;
static GLuint g_back_tex;  // the texture the game draws it into (rs_system_gl_back_texture)
EXPORT void rs_system_gl_back_buffer(unsigned fbo, int w, int h) {
  g_back_w = w, g_back_h = h, g_back_fbo = fbo;
  fbo_rec *r = fbo_of(fbo, 1);
  if (r) r->other |= OTHER_SHOWN;
}

// The size the game renders at: the back buffer's, where there is one, else the window's surface, at the render scale
// (the shell's upscale.c)
static double g_fit = 1.0;
EXPORT void rs_system_gl_fit(double fit) { g_fit = fit; }  // RS_RESOLUTION's part of the scale, in full screen

static void render_size(GLint *w, GLint *h) {
  if (g_back_w > 0) {
    *w = g_back_w, *h = g_back_h;
    return;
  }
#ifdef __ANDROID__  // (the Mac game's app draws at a size of its own, off a window of another: mac_android.c)
  if (g_screen) {
    *w = g_screen_w, *h = g_screen_h;
    return;
  }
#endif
  EGLDisplay d = eglGetCurrentDisplay();
  EGLSurface s = eglGetCurrentSurface(EGL_DRAW);
  EGLint sw = 0, sh = 0;
  if (d != EGL_NO_DISPLAY && s != EGL_NO_SURFACE) {
    eglQuerySurface(d, s, EGL_WIDTH, &sw);
    eglQuerySurface(d, s, EGL_HEIGHT, &sh);
  }
  double scale = rsp_metal_scale() * g_fit;
  *w = (GLint)lround(sw * scale), *h = (GLint)lround(sh * scale);
}

// The level-0 size and the internal format of a texture, asked of the driver (when a twin is made: not in every frame)
static void tex_query(GLuint t, tex_rec *r) {
  MESA_FN(get_level, void (*)(GLuint, GLint, GLenum, GLint *), "glGetTextureLevelParameteriv");
  get_level(t, 0, GL_TEXTURE_WIDTH, &r->w);
  get_level(t, 0, GL_TEXTURE_HEIGHT, &r->h);
  get_level(t, 0, GL_TEXTURE_INTERNAL_FORMAT, &r->format);
}

static int twin_fits(const tex_rec *t, int n) {
  return t->twin && t->twin_w == t->w && t->twin_h == t->h && t->twin_format == t->format && t->twin_samples == n;
}

// A framebuffer of the twinned shape, at the render size, or NULL. A twin of another size, format or sample count than
// is wanted now is out of date
static fbo_rec *twinnable(GLuint f) {
  fbo_rec *r = fbo_of(f, 0);
  if (!r || r->other || !r->color || !r->depth || msaa_samples() < 2) return NULL;
  tex_rec *c = tex_of(r->color, 1), *d = depth_of(r, 1);
  if (!c || !d) return NULL;
  if (!c->format) tex_query(r->color, c);
  if (!d->format && !r->depth_rb) tex_query(r->depth, d);
  GLint w, h;
  render_size(&w, &h);
  if (c->w != w || c->h != h || d->w != w || d->h != h || w <= 0) return NULL;
  int n = msaa_samples();
  if (!twin_fits(c, n)) c->valid = 0;
  if (!twin_fits(d, n)) d->valid = 0;
  return r;
}

// The twin of a framebuffer that twinnable() took and that is bound, F's R: made, or made again. 0 where it can't be
static int make_twin(GLuint f, fbo_rec *r) {
  tex_rec *c = tex_of(r->color, 0), *d = depth_of(r, 0);
  GLint w = c->w, h = c->h;
  int n = msaa_samples();
  MESA_FN(gen_rb, void (*)(GLsizei, GLuint *), "glGenRenderbuffers");
  MESA_FN(bind_rb, void (*)(GLenum, GLuint), "glBindRenderbuffer");
  MESA_FN(storage, void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei), "glRenderbufferStorageMultisample");
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  for (tex_rec *t = c; t; t = t == c ? d : NULL) {
    if (twin_fits(t, n)) continue;
    GLint was = 0;
    get_integerv(GL_RENDERBUFFER_BINDING, &was);
    if (!t->twin) gen_rb(1, &t->twin);
    bind_rb(GL_RENDERBUFFER, t->twin);
    storage(GL_RENDERBUFFER, n, (GLenum)t->format, w, h);
    bind_rb(GL_RENDERBUFFER, (GLuint)was);
    t->twin_w = w, t->twin_h = h, t->twin_format = t->format, t->twin_samples = n, t->valid = 0;
  }
  if (!r->twin || r->twin_color != c->twin || r->twin_depth != d->twin || r->twin_stencil != r->depth_stencil ||
      r->twin_gen != g_twin_gen) {
    MESA_FN(gen_fb, void (*)(GLsizei, GLuint *), "glGenFramebuffers");
    MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
    MESA_FN(attach_rb, void (*)(GLenum, GLenum, GLenum, GLuint), "glFramebufferRenderbuffer");
    MESA_FN(status, GLenum (*)(GLenum), "glCheckFramebufferStatus");
    if (!r->twin) gen_fb(1, &r->twin);
    bind_fb(GL_DRAW_FRAMEBUFFER, r->twin);
    attach_rb(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, c->twin);
    attach_rb(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, d->twin);
    attach_rb(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, r->depth_stencil ? d->twin : 0);
    GLenum ok = status(GL_DRAW_FRAMEBUFFER);
    bind_fb(GL_DRAW_FRAMEBUFFER, f);
    static int told;
    if (ok != GL_FRAMEBUFFER_COMPLETE) {
      if (!told++) fprintf(stderr, "[rs-gl] multisampling: a twin is not complete (0x%x): that target draws without\n", ok);
      r->twin_color = r->twin_depth = 0;
      return 0;
    }
    r->twin_color = c->twin, r->twin_depth = d->twin, r->twin_stencil = r->depth_stencil, r->twin_gen = g_twin_gen;
    if (told++ < 4) fprintf(stderr, "[rs-gl] multisampling: framebuffer %u, %dx%d, %dx\n", f, w, h, n);
  }
  return 1;
}

// The twin's samples into the game's own: colour, depth, and stencil with it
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

// What a framebuffer's attachments get drawn through: anything but the twin puts the twins out of date
static void outdate(GLuint f) {
  fbo_rec *r = fbo_of(f, 0);
  if (!r) return;
  tex_rec *t;
  if ((t = tex_of(r->color, 0))) t->valid = 0;
  if ((t = depth_of(r, 0))) t->valid = 0;
}

// Learn & Play clears its back buffer whole only as it starts. From then on it clears the depth alone, and a draw
// covers the colour. So the back buffer's twin doesn't wait for a clear where it is out of date (multisampling turned
// on or changed as the game runs, a back buffer of another size, one drawn to some other way): it takes what the back
// buffer holds, in all of its samples. F is bound, R what twinnable() took.
static void fill_twin(GLuint f, fbo_rec *r) {
  tex_rec *c = tex_of(r->color, 0), *d = depth_of(r, 0);
  // (OpenGL ES copies nothing into a framebuffer with samples, 3.2's 18.3.1: there the back buffer waits for a clear,
  // as it did, and anti-aliasing changed in play may not reach it before the next start)
  if (rs_gles_on()) return;
  if (r->color != g_back_tex || (c->valid && d->valid) || !make_twin(f, r)) return;
  MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
  MESA_FN(blit, void (*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum),
          "glBlitFramebuffer");
  MESA_FN(disable, void (*)(GLenum), "glDisable");
  MESA_FN(enable, void (*)(GLenum), "glEnable");
  bind_fb(GL_READ_FRAMEBUFFER, f);
  bind_fb(GL_DRAW_FRAMEBUFFER, r->twin);
  if (g_scissor) disable(GL_SCISSOR_TEST);  // (a blit is scissored)
  blit(0, 0, c->w, c->h, 0, 0, c->w, c->h,
       (c->valid ? 0 : GL_COLOR_BUFFER_BIT) |
           (d->valid ? 0 : GL_DEPTH_BUFFER_BIT | (r->depth_stencil ? GL_STENCIL_BUFFER_BIT : 0)), GL_NEAREST);
  if (g_scissor) enable(GL_SCISSOR_TEST);
  bind_fb(GL_FRAMEBUFFER, f);
  c->valid = d->valid = 1;
}

// The game's pass on F, which is bound: in its twin where that is up to date, else in its own
static void begin_pass(GLuint f) {
  fbo_rec *r = twinnable(f);
  if (r) fill_twin(f, r);
  int current = r && tex_of(r->color, 0)->valid && depth_of(r, 0)->valid;
  if (fbo_log() && r) {  // how the twinned passes go: in their twin at once, or not (yet)
    static unsigned long twin, plain;
    if (current) twin++;
    else plain++;
    if ((twin + plain) % 600 == 0)
      fprintf(stderr, "[rs-gl] multisampling: of %lu binds of a twinned target, %lu in the twin at once\n", twin + plain, twin);
  }
  if (current && make_twin(f, r)) {
    MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
    bind_fb(GL_FRAMEBUFFER, r->twin);
    g_on_twin = 1;
    return;
  }
  outdate(f);
}

// --- a draw that samples the target it draws into ---
// GL leaves such a draw's result undefined, and a game can still count on what the graphics cards it was made on
// did: the draw reads what was drawn to the target before it. The tuner of both games blurs the glow of the peg to
// turn that way, with two draws over a half-size texture that sample the texture they draw into (the Metal core's
// rule for the same draws: shims/opengl/src/metal/mtl_draw.m, "A draw that samples its own target"). A driver that
// keeps a pass's pixels in tile memory until the pass ends, as Mesa's asahi on an Apple M1 does, gives the draw the
// texture as the pass before left it: the blur never saw this frame's glow, and the peg stayed grey there.
//
// So before such a draw, a texture barrier (OpenGL 4.5, ARB_texture_barrier, NV_texture_barrier): what was drawn so
// far goes into the texture, and the draw reads that. The colour texture of the game's bound framebuffer counts, when
// it is attached as a whole 2D picture (level 0) and bound to the GL_TEXTURE_2D of a unit the draw samples (below);
// render_gl.c's draws test one mask for it first. The twin of multisampling is drawn into instead of the texture, so
// there it is no such draw.
//
// Only a unit the draw samples, as the Metal core asks only the units its program samples (mtl_draw.m, p->tex): a
// target left bound to a unit the draw doesn't sample is no such draw. Learn & Play leaves its 1024x1024 target bound
// on units its next programs don't sample, and a barrier before each of those draws (about 380 a second) took its
// menus on a Raspberry Pi 5's V3D from about 31 frames a second to 5. What a draw samples is kept as it is set, for
// each of the ways a draw is coloured:
//
//   - a GLSL program in use (the game's own, the Cg library's glsl backend, Learn & Play's D3D9 layer): the units its
//     sampler uniforms hold, as its link or binary leaves them (asked of the driver then) and glUniform1i and
//     glUniform1iv set them. One not known to have a fragment shader (one from a binary) may leave its fragments to
//     the two below, so theirs count with its own;
//   - else an ARB fragment program, with GL_FRAGMENT_PROGRAM_ARB on (the Cg library's arb backend, the Mac game's
//     default here): the units its text names (texture[N]; texture alone is unit 0);
//   - else fixed function: the units with GL_TEXTURE_2D on (another target on is another texture than the 2D one).
//
// Where it isn't known (a program not seen linked or loaded, a unit set past the 32 kept), every unit counts, as
// render_gl.c's rules have it. The state is kept for the context the game draws in, as the bindings above are.
uint32_t g_own_units;  // the units whose GL_TEXTURE_2D is the bound framebuffer's colour texture
static unsigned long g_own_draws;  // the draws that sampled their own target (rs_system_gl_own_target_draws)

// A sampler uniform of a GLSL program: its location, the unit it holds (32 or more: none kept here), and for an
// array, which element of how many
typedef struct {
  GLint loc;
  unsigned char unit, elem, size;
} sampler_rec;

#define MAX_SAMPLERS 64
typedef struct {
  sampler_rec *s;
  int n;
  unsigned char known;     // linked or loaded, its samplers found: else every unit counts
  unsigned char fragment;  // it has a fragment shader: the ARB program and fixed function don't colour its draws
  uint32_t units;          // the units its samplers hold
} glsl_rec;

static glsl_rec *g_glsl;
static GLuint g_nglsl;
static GLuint g_program;  // the GLSL program in use

// An ARB fragment program: the units its text names, once it has one
typedef struct {
  unsigned char known;
  uint32_t units;
} arb_rec;

static arb_rec *g_arb;
static GLuint g_narb;
static GLuint g_arb_bound;      // the ARB fragment program bound
static int g_arb_on;            // GL_FRAGMENT_PROGRAM_ARB enabled
static uint32_t g_fixed_units;  // the units with GL_TEXTURE_2D enabled
static int g_blend;             // GL_BLEND enabled (HDR's below)

static glsl_rec *glsl_of(GLuint p, int make) {
  if (!p) return NULL;
  if (p >= g_nglsl) {
    if (!make) return NULL;
    GLuint n = p + 64;
    glsl_rec *m = realloc(g_glsl, n * sizeof *m);
    if (!m) return NULL;
    memset(m + g_nglsl, 0, (n - g_nglsl) * sizeof *m);
    g_glsl = m, g_nglsl = n;
  }
  return &g_glsl[p];
}

static arb_rec *arb_of(GLuint p, int make) {
  if (!p) return NULL;  // (the default program: its text is never kept, so every unit counts)
  if (p >= g_narb) {
    if (!make) return NULL;
    GLuint n = p + 64;
    arb_rec *m = realloc(g_arb, n * sizeof *m);
    if (!m) return NULL;
    memset(m + g_narb, 0, (n - g_narb) * sizeof *m);
    g_arb = m, g_narb = n;
  }
  return &g_arb[p];
}

static void glsl_forget(glsl_rec *r) {
  free(r->s);
  memset(r, 0, sizeof *r);
}

static void glsl_units(glsl_rec *r) {
  r->units = 0;
  for (int i = 0; i < r->n; i++)
    if (r->s[i].unit < 32) r->units |= 1u << r->s[i].unit;
}

static int is_sampler(GLenum type) {
  switch (type) {
    case GL_SAMPLER_1D: case GL_SAMPLER_2D: case GL_SAMPLER_3D: case GL_SAMPLER_CUBE: case GL_SAMPLER_1D_SHADOW:
    case GL_SAMPLER_2D_SHADOW: case GL_SAMPLER_2D_RECT: case GL_SAMPLER_2D_RECT_SHADOW: case GL_SAMPLER_1D_ARRAY:
    case GL_SAMPLER_2D_ARRAY: case GL_SAMPLER_BUFFER: case GL_SAMPLER_1D_ARRAY_SHADOW: case GL_SAMPLER_2D_ARRAY_SHADOW:
    case GL_SAMPLER_CUBE_SHADOW: case GL_INT_SAMPLER_1D: case GL_INT_SAMPLER_2D: case GL_INT_SAMPLER_3D:
    case GL_INT_SAMPLER_CUBE: case GL_INT_SAMPLER_2D_RECT: case GL_INT_SAMPLER_1D_ARRAY: case GL_INT_SAMPLER_2D_ARRAY:
    case GL_INT_SAMPLER_BUFFER: case GL_UNSIGNED_INT_SAMPLER_1D: case GL_UNSIGNED_INT_SAMPLER_2D:
    case GL_UNSIGNED_INT_SAMPLER_3D: case GL_UNSIGNED_INT_SAMPLER_CUBE: case GL_UNSIGNED_INT_SAMPLER_2D_RECT:
    case GL_UNSIGNED_INT_SAMPLER_1D_ARRAY: case GL_UNSIGNED_INT_SAMPLER_2D_ARRAY: case GL_UNSIGNED_INT_SAMPLER_BUFFER:
    case GL_SAMPLER_2D_MULTISAMPLE: case GL_INT_SAMPLER_2D_MULTISAMPLE: case GL_UNSIGNED_INT_SAMPLER_2D_MULTISAMPLE:
    case GL_SAMPLER_2D_MULTISAMPLE_ARRAY: case GL_INT_SAMPLER_2D_MULTISAMPLE_ARRAY:
    case GL_UNSIGNED_INT_SAMPLER_2D_MULTISAMPLE_ARRAY: case GL_SAMPLER_CUBE_MAP_ARRAY:
    case GL_SAMPLER_CUBE_MAP_ARRAY_SHADOW: case GL_INT_SAMPLER_CUBE_MAP_ARRAY:
    case GL_UNSIGNED_INT_SAMPLER_CUBE_MAP_ARRAY:
      return 1;
  }
  return 0;
}

// A program linked or loaded from a binary: its sampler uniforms and the units they hold now, and whether it has a
// fragment shader (a binary's shaders aren't attached: not known). Unknown when it didn't link or isn't read whole.
static void glsl_linked(GLuint p, int from_binary) {
  glsl_rec *r = glsl_of(p, 1);
  if (!r) return;
  glsl_forget(r);
  MESA_FN(get_program, void (*)(GLuint, GLenum, GLint *), "glGetProgramiv");
  MESA_FN(get_active, void (*)(GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *), "glGetActiveUniform");
  MESA_FN(get_location, GLint (*)(GLuint, const GLchar *), "glGetUniformLocation");
  MESA_FN(get_uniform, void (*)(GLuint, GLint, GLint *), "glGetUniformiv");
  GLint ok = 0, count = 0, longest = 0;
  get_program(p, GL_LINK_STATUS, &ok);
  if (!ok) return;
  get_program(p, GL_ACTIVE_UNIFORMS, &count);
  get_program(p, GL_ACTIVE_UNIFORM_MAX_LENGTH, &longest);
  char name[256];
  if (longest + 16 > (GLint)sizeof name || !(r->s = malloc(MAX_SAMPLERS * sizeof *r->s))) return;
  for (GLint i = 0; i < count; i++) {
    GLint size = 0;
    GLenum type = 0;
    get_active(p, (GLuint)i, sizeof name, NULL, &size, &type, name);
    if (!is_sampler(type)) continue;
    size_t len = strlen(name);  // an array is named name[0]: its elements are name[0], name[1], ...
    int array = len > 3 && !strcmp(name + len - 3, "[0]");
    if (array) name[len - 3] = 0;
    if (size < 1 || size > 32 || (size > 1 && !array) || r->n + size > MAX_SAMPLERS) {
      glsl_forget(r);
      return;
    }
    for (GLint e = 0; e < size; e++) {
      char element[sizeof name + 16];
      snprintf(element, sizeof element, array ? "%s[%d]" : "%s", name, (int)e);
      GLint loc = get_location(p, element), unit = 0;
      if (loc >= 0) get_uniform(p, loc, &unit);
      if (loc < 0 || unit < 0) {
        glsl_forget(r);
        return;
      }
      r->s[r->n++] = (sampler_rec){loc, (unsigned char)(unit < 32 ? unit : 32), (unsigned char)e, (unsigned char)size};
    }
  }
  if (!from_binary) {
    MESA_FN(get_attached, void (*)(GLuint, GLsizei, GLsizei *, GLuint *), "glGetAttachedShaders");
    MESA_FN(get_shader, void (*)(GLuint, GLenum, GLint *), "glGetShaderiv");
    GLuint shaders[16];
    GLsizei got = 0;
    get_attached(p, 16, &got, shaders);
    for (GLsizei i = 0; i < got; i++) {
      GLint type = 0;
      get_shader(shaders[i], GL_SHADER_TYPE, &type);
      if (type == GL_FRAGMENT_SHADER) r->fragment = 1;
    }
  }
  r->known = 1;
  glsl_units(r);
}

// glUniform1i and glUniform1iv on the program in use: a sampler's units as given (COUNT of them from LOC on, as GL
// takes them: an array's next elements, and no more than it has)
static void glsl_set(GLint loc, GLsizei count, const GLint *v) {
  glsl_rec *r = glsl_of(g_program, 0);
  if (!r || !r->known || loc < 0 || count < 1 || !v) return;
  for (int i = 0; i < r->n; i++) {
    if (r->s[i].loc != loc) continue;
    if (count > 1 && r->s[i].size == 1) {  // (GL refuses it for one that is no array: not known either way)
      r->known = 0;
      return;
    }
    GLsizei take = r->s[i].size - r->s[i].elem;
    if (count < take) take = count;
    for (GLsizei k = 0; k < take; k++)
      if (v[k] < 0) return;  // (refused, nothing changes)
    for (GLsizei k = 0; k < take; k++) {
      r->s[i + k].unit = (unsigned char)(v[k] < 32 ? v[k] : 32);
      if (v[k] >= 32) r->known = 0;  // (one past those kept, or refused as past the driver's: not known)
    }
    glsl_units(r);
    return;
  }
}

// The units an ARB fragment program's text names: texture[N], and texture alone for unit 0, outside its comments.
// Not known (every unit) for a text that isn't !!ARBfp1.0, or a unit it names in a way not read here.
static int arb_units(const char *s, GLsizei n, uint32_t *units) {
  uint32_t m = 0;
  if (n < 10 || memcmp(s, "!!ARBfp1.0", 10)) return 0;
  for (GLsizei i = 0; i < n; i++) {
    if (s[i] == '#') {  // a comment, to the end of its line (Cg's "#var sampler2D ... : texunit 0" among them)
      while (i < n && s[i] != '\n') i++;
      continue;
    }
    if (n - i < 7 || memcmp(s + i, "texture", 7)) continue;
    char before = i ? s[i - 1] : ' ';
    GLsizei j = i + 7;
    if (isalnum((unsigned char)before) || before == '_' || before == '.' || before == '$' ||
        (j < n && (isalnum((unsigned char)s[j]) || s[j] == '_'))) {
      i = j - 1;  // a name of its own, or state.matrix.texture[N]
      continue;
    }
    while (j < n && isspace((unsigned char)s[j])) j++;
    unsigned u = 0;
    if (j < n && s[j] == '[') {
      for (j++; j < n && isspace((unsigned char)s[j]); j++) {}
      if (j >= n || !isdigit((unsigned char)s[j])) return 0;
      for (; j < n && isdigit((unsigned char)s[j]); j++) u = u < 1000 ? u * 10 + (unsigned)(s[j] - '0') : u;
    }
    if (u < 32) m |= 1u << u;  // (a unit past those kept can't hold the target)
    i = j - 1;
  }
  *units = m;
  return 1;
}

// The units the next draw samples: of the GLSL program in use, else the ARB fragment program on, else fixed function's
static uint32_t sampled_units(void) {
  uint32_t m = 0;
  if (g_program) {
    glsl_rec *r = glsl_of(g_program, 0);
    if (!r || !r->known) return ~0u;
    if (r->fragment) return r->units;
    m = r->units;
  }
  if (g_arb_on) {
    arb_rec *a = arb_of(g_arb_bound, 0);
    return m | (a && a->known ? a->units : ~0u);
  }
  return m | g_fixed_units;
}

// halves_gl.c's. An ARB program's and fixed function's textures keep their units' places in the driver; Mesa counts a
// GLSL program's samplers one after another, whatever units they hold.
int rs_picture_gl_gap(void) {
  if (g_program) {
    glsl_rec *r = glsl_of(g_program, 0);
    if (r && r->known && r->fragment) return 0;
  }
  const uint32_t m = sampled_units();
  return m == ~0u || (m & (m + 1));
}

static GLuint own_color(void) {
  fbo_rec *r = fbo_of(g_bound, 0);
  return r ? r->color : 0;
}

static void own_unit(GLuint unit) {
  GLuint c = own_color();
  if (c && g_bound_2d[unit] == c) g_own_units |= 1u << unit;
  else g_own_units &= ~(1u << unit);
}

static void own_units(void) {
  GLuint c = own_color();
  uint32_t m = 0;
  for (GLuint u = 0; c && u < 32; u++)
    if (g_bound_2d[u] == c) m |= 1u << u;
  g_own_units = m;
}

// Whether the driver has the extension, asked as its context's version allows: one by one from 3.0 (a core profile
// has no list in one string, and asking for one there leaves GL_INVALID_ENUM for the game's next glGetError), the
// whole list before it. The driver's own calls, not the Apple identity of system_gl.c.
static int driver_extension(int major, const char *name) {
  if (major >= 3) {
    MESA_FN(get_integer, void (*)(GLenum, GLint *), "glGetIntegerv");
    MESA_FN(get_stringi, const GLubyte *(*)(GLenum, GLuint), "glGetStringi");
    GLint n = 0;
    get_integer(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; get_stringi && i < n; i++) {
      const char *e = (const char *)get_stringi(GL_EXTENSIONS, (GLuint)i);
      if (e && !strcmp(e, name)) return 1;
    }
    return 0;
  }
  MESA_FN(get_string, const GLubyte *(*)(GLenum), "glGetString");
  const char *list = (const char *)get_string(GL_EXTENSIONS);
  size_t n = strlen(name);
  for (const char *p = list; p && (p = strstr(p, name)); p += n)
    if ((p == list || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return 1;
  return 0;
}

// tile_gl.c's: whether the driver is of version MAJOR.MINOR at least, or lists the extension
int rs_picture_gl_has(int major, int minor, const char *extension) {
  MESA_FN(get_string, const GLubyte *(*)(GLenum), "glGetString");
  const char *version = (const char *)get_string(GL_VERSION);
  int a = 0, b = 0;
  if (version) sscanf(version, "%d.%d", &a, &b);
  return a > major || (a == major && b >= minor) || driver_extension(a, extension);
}

int rs_picture_gl_samples_target(void) { return g_own_units && (g_own_units & sampled_units()); }

void rs_picture_gl_window(GLint *w, GLint *h) {
  *w = g_screen_w, *h = g_screen_h;
  if (target_of(0)) return;  // (ours in the window's place)
  EGLDisplay d = eglGetCurrentDisplay();
  EGLSurface s = eglGetCurrentSurface(EGL_DRAW);
  if (d == EGL_NO_DISPLAY || s == EGL_NO_SURFACE || !eglQuerySurface(d, s, EGL_WIDTH, w) ||
      !eglQuerySurface(d, s, EGL_HEIGHT, h))
    *w = *h = 0;
}

int rs_picture_gl_target(rs_tiles_target *t) {
  memset(t, 0, sizeof *t);
  if (g_on_twin || msaa_samples() > 1 || bound_fbo() != target_of(g_bound)) return 0;
  if (!g_bound) return 1;
  static int sizes = -1;  // (the driver can be asked a texture's size by its name)
  if (sizes < 0) sizes = rs_picture_gl_has(4, 5, "GL_ARB_direct_state_access");
  fbo_rec *r = fbo_of(g_bound, 0);
  if (!r || !r->color || (r->other & ~OTHER_SHOWN)) return 0;
  tex_rec *c = tex_of(r->color, 1);  // (made now: glTexImage2D says when it is another size)
  if (!c || (!c->format && !sizes)) return 0;
  if (!c->format) tex_query(r->color, c);
  t->color = r->color, t->w = c->w, t->h = c->h;
  if (!r->depth) return 1;
  tex_rec *d = depth_of(r, 1);
  if (!d || (!d->format && (r->depth_rb || !sizes))) return 0;
  if (!d->format) tex_query(r->depth, d);
  t->depth = r->depth, t->depth_rb = r->depth_rb, t->stencil = r->depth_stencil;
  t->depth_w = d->w, t->depth_h = d->h;
  return 1;
}

// render_gl.c's, before a draw with g_own_units set: a barrier when the draw samples one of those units. The barrier
// is looked for once, at the first such draw: OpenGL 4.5 has it, and below that the extensions are asked.
void rs_picture_gl_own_target(void) {
  static void (*barrier)(void);
  static int found;
  if (g_on_twin || !(g_own_units & sampled_units())) return;
  g_own_draws++;
  if (!found) {
    found = 1;
    MESA_FN(get_string, const GLubyte *(*)(GLenum), "glGetString");
    const char *version = (const char *)get_string(GL_VERSION);
    int major = 0, minor = 0;
    if (version) sscanf(version, "%d.%d", &major, &minor);
    const char *name = major > 4 || (major == 4 && minor >= 5) || driver_extension(major, "GL_ARB_texture_barrier")
                           ? "glTextureBarrier"
                       : driver_extension(major, "GL_NV_texture_barrier") ? "glTextureBarrierNV"
                                                                           : NULL;
    if (name) barrier = (void (*)(void))rs_system_gl_find(name);
    tex_rec *t = tex_of(own_color(), 1);
    if (t && !t->w) tex_query(own_color(), t);
    fprintf(stderr, "[rs-gl] a draw samples the %dx%d target it draws into: %s\n", t ? t->w : 0, t ? t->h : 0,
            barrier ? "a texture barrier before it"
                    : "the driver has no texture barrier, it reads what the driver gives");
  }
  if (barrier) barrier();
}

// For the tests (gfx_offscreen_test): the draws so far that sampled their own target (each has its barrier, where the
// driver has one)
EXPORT unsigned long rs_system_gl_own_target_draws(void) { return g_own_draws; }

// --- what a draw samples, kept as it is set (above) ---
EXPORT void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length) {
  MESA_FN(real, void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *), "glShaderSource");
  if (rs_hdr_gl > 1 && count > 0 && string) {  // Real glow: a fragment shader with an end of ours (hdr_gl.c)
    MESA_FN(get_shader, void (*)(GLuint, GLenum, GLint *), "glGetShaderiv");
    GLint type = 0;
    get_shader(shader, GL_SHADER_TYPE, &type);
    char *ended = type == GL_FRAGMENT_SHADER ? rs_hdr_gl_glsl(count, string, length) : NULL;
    if (ended) {
      const GLchar *one = ended;
      real(shader, 1, &one, NULL);
      free(ended);
      return;
    }
  }
  real(shader, count, string, length);
}

EXPORT void glUseProgram(GLuint program) {
  MESA_FN(real, void (*)(GLuint), "glUseProgram");
  real(program);
  g_program = program;
}

EXPORT void glLinkProgram(GLuint program) {
  MESA_FN(real, void (*)(GLuint), "glLinkProgram");
  real(program);
  glsl_linked(program, 0);
  if (RS_TILES) rs_tiles_linked(program, 0);
}

EXPORT void glProgramBinary(GLuint program, GLenum format, const void *binary, GLsizei length) {
  MESA_FN(real, void (*)(GLuint, GLenum, const void *, GLsizei), "glProgramBinary");
  real(program, format, binary, length);
  glsl_linked(program, 1);
  if (RS_TILES) rs_tiles_linked(program, 1);
}

// (one in use stays in use until another is: its record is kept until the name is linked again)
EXPORT void glDeleteProgram(GLuint program) {
  MESA_FN(real, void (*)(GLuint), "glDeleteProgram");
  real(program);
  glsl_rec *r = program != g_program ? glsl_of(program, 0) : NULL;
  if (r) glsl_forget(r);
}

EXPORT void glUniform1i(GLint location, GLint v) {
  MESA_FN(real, void (*)(GLint, GLint), "glUniform1i");
  real(location, v);
  glsl_set(location, 1, &v);
}

EXPORT void glUniform1iv(GLint location, GLsizei count, const GLint *v) {
  MESA_FN(real, void (*)(GLint, GLsizei, const GLint *), "glUniform1iv");
  real(location, count, v);
  glsl_set(location, count, v);
}

EXPORT void glBindProgramARB(GLenum target, GLuint program) {
  MESA_FN(real, void (*)(GLenum, GLuint), "glBindProgramARB");
  real(target, program);
  if (target == GL_FRAGMENT_PROGRAM_ARB) g_arb_bound = program;
}

EXPORT void glProgramStringARB(GLenum target, GLenum format, GLsizei len, const void *string) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLsizei, const void *), "glProgramStringARB");
  int n = 0;  // (Real glow: with an end of ours, hdr_gl.c)
  char *ended = rs_hdr_gl > 1 && target == GL_FRAGMENT_PROGRAM_ARB && string && len > 0 ? rs_hdr_gl_arb(string, len, &n) : NULL;
  if (ended) real(target, format, n, ended), free(ended);
  else real(target, format, len, string);
  arb_rec *r = target == GL_FRAGMENT_PROGRAM_ARB ? arb_of(g_arb_bound, 1) : NULL;
  if (r) r->known = string && len >= 0 && arb_units(string, len, &r->units);
  if (RS_TILES) rs_tiles_arb(target, string, len);
}

// (a bound one deleted leaves the default program, 0, bound in its place)
EXPORT void glDeleteProgramsARB(GLsizei n, const GLuint *list) {
  MESA_FN(real, void (*)(GLsizei, const GLuint *), "glDeleteProgramsARB");
  real(n, list);
  for (GLsizei i = 0; list && i < n; i++) {
    arb_rec *r = arb_of(list[i], 0);
    if (r) memset(r, 0, sizeof *r);
    if (list[i] == g_arb_bound) g_arb_bound = 0;
  }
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
  own_units();
  if (rs_hdr_gl) rs_picture_gl_hdr_cut();
  real(GL_FRAMEBUFFER, target_of(framebuffer));
  if (RS_TILES) rs_tiles_fresh = 1;
  fbo_rec *r = fbo_of(framebuffer, 0);
  if (!r || !r->by_status) begin_pass(framebuffer);
}

// Learn & Play's layer asks as it has changed its framebuffer's attachments: what is drawn next is a pass on them
EXPORT GLenum glCheckFramebufferStatus(GLenum target) {
  MESA_FN(real, GLenum (*)(GLenum), "glCheckFramebufferStatus");
  GLenum st = real(target);
  fbo_rec *r = target == GL_FRAMEBUFFER && !g_on_twin ? fbo_of(g_bound, 0) : NULL;
  if (r) r->asked = 1;
  if (r && r->by_status && st == GL_FRAMEBUFFER_COMPLETE) begin_pass(g_bound);
  return st;
}

EXPORT void glClear(GLbitfield mask) {
  MESA_FN(real, void (*)(GLbitfield), "glClear");
  if (RS_TILES) rs_tiles_clear(mask);
  fbo_rec *r = !g_on_twin && g_bound ? twinnable(g_bound) : NULL;
  if (r) {
    // a clear of all of a target makes its twin as good as the target: when that leaves both up to date, the
    // pass goes on in the twin
    tex_rec *c = tex_of(r->color, 0), *d = depth_of(r, 0);
    int whole = !g_scissor || (g_box[0] <= 0 && g_box[1] <= 0 && g_box[0] + g_box[2] >= c->w && g_box[1] + g_box[3] >= c->h);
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
    if (c_ok && d_ok && make_twin(g_bound, r)) {
      MESA_FN(bind_fb, void (*)(GLenum, GLuint), "glBindFramebuffer");
      bind_fb(GL_FRAMEBUFFER, r->twin);
      g_on_twin = 1;
      c->valid = d->valid = 1;
    }
  }
  real(mask);
}

EXPORT void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *pixels) {
  MESA_FN(real, void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *), "glReadPixels");
  if (g_on_twin) leave_twin();  // (the twin stays up to date: the pass may go on in the target, without it)
  real(x, y, w, h, format, type, pixels);
}

// What is attached to the game's framebuffer now: a texture, or a renderbuffer (RB); PLAIN: as a twin can have it
static void attached(fbo_rec *r, GLenum attachment, GLuint object, int rb, int plain) {
  int more = 0;
  if (attachment == GL_COLOR_ATTACHMENT0) {
    r->color = plain ? object : 0;
    r->other = object && !plain ? r->other | OTHER_COLOR : r->other & ~OTHER_COLOR;
  } else if (attachment == GL_DEPTH_ATTACHMENT || attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
    r->depth = plain ? object : 0, r->depth_rb = rb;
    r->other = object && !plain ? r->other | OTHER_DEPTH : r->other & ~OTHER_DEPTH;
    if (attachment == GL_DEPTH_STENCIL_ATTACHMENT) r->stencil = object, r->stencil_rb = rb;
  } else if (attachment == GL_STENCIL_ATTACHMENT) {
    r->stencil = object, r->stencil_rb = rb;
  } else if (object) {
    more = OTHER_MORE;
  }
  if (r->asked && g_back_w > 0) r->by_status = 1;
  r->depth_stencil = r->stencil && r->stencil == r->depth && r->stencil_rb == r->depth_rb;
  r->other = (r->other & ~OTHER_STENCIL) | more | (r->stencil && !r->depth_stencil ? OTHER_STENCIL : 0);
}

// The same attached again to the framebuffer whose twin is drawn into: nothing changes, and the pass goes on
static int as_attached(GLenum attachment, GLuint object, int rb) {
  const fbo_rec *r = g_on_twin ? fbo_of(g_bound, 0) : NULL;
  if (!r || !r->by_status || !object) return 0;
  if (attachment == GL_COLOR_ATTACHMENT0) return !rb && r->color == object;
  if (attachment == GL_DEPTH_ATTACHMENT) return r->depth == object && r->depth_rb == rb;
  return attachment == GL_STENCIL_ATTACHMENT && r->stencil == object && r->stencil_rb == rb;
}

static void float_target(GLuint texture);

EXPORT void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLenum, GLuint, GLint), "glFramebufferTexture2D");
  if (textarget == GL_TEXTURE_2D && !level && as_attached(attachment, texture, 0)) return;
  leave_twin();
  if (rs_hdr_gl > 1 && attachment == GL_COLOR_ATTACHMENT0 && textarget == GL_TEXTURE_2D && !level) float_target(texture);
  real(target, attachment, textarget, texture, level);
  if (fbo_log()) fbo_say(level ? "texture level" : "texture", bound_fbo(), attachment, texture, 1);
  fbo_rec *r = fbo_of(g_bound, 1);
  if (!r) return;
  attached(r, attachment, texture, 0, textarget == GL_TEXTURE_2D && level == 0);
  if (rs_hdr_gl) rs_picture_gl_hdr_cut();
  own_units();
  if (RS_TILES) rs_tiles_fresh = 1;
  if (texture) {
    tex_rec *t = tex_of(texture, 1);
    if (t && !r->by_status) t->format = 0, t->valid = 0;  // asked of the driver again when a twin is made
  }
}

EXPORT void glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLenum, GLuint), "glFramebufferRenderbuffer");
  if (as_attached(attachment, rb, 1)) return;
  leave_twin();
  real(target, attachment, rbtarget, rb);
  if (fbo_log()) fbo_say("renderbuffer", bound_fbo(), attachment, rb, 0);
  fbo_rec *r = fbo_of(g_bound, 1);
  if (r) attached(r, attachment, rb, 1, attachment != GL_COLOR_ATTACHMENT0);  // (a colour is a texture)
  own_units();
  if (RS_TILES) rs_tiles_fresh = 1;
}

EXPORT void glRenderbufferStorage(GLenum target, GLenum internal, GLsizei w, GLsizei h) {
  MESA_FN(real, void (*)(GLenum, GLenum, GLsizei, GLsizei), "glRenderbufferStorage");
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  real(target, internal, w, h);
  GLint rb = 0;
  get_integerv(GL_RENDERBUFFER_BINDING, &rb);
  tex_rec *t = rec_of(&g_rb, (GLuint)rb, 1);
  if (t) t->w = w, t->h = h, t->format = (GLint)internal, t->valid = 0;
}

// A record's twin deleted with what it is the twin of
static void forget(tex_rec *t) {
  if (!t) return;
  MESA_FN(del_rb, void (*)(GLsizei, const GLuint *), "glDeleteRenderbuffers");
  if (t->twin) del_rb(1, &t->twin), g_twin_gen++;
  memset(t, 0, sizeof *t);
}

EXPORT void glDeleteRenderbuffers(GLsizei n, const GLuint *list) {
  MESA_FN(real, void (*)(GLsizei, const GLuint *), "glDeleteRenderbuffers");
  for (GLsizei i = 0; list && i < n; i++) {
    // (as glDeleteTextures: only the pass's own depth ends its twin, as the layer goes on drawing after any other)
    const fbo_rec *r = g_on_twin && list[i] ? fbo_of(g_bound, 0) : NULL;
    if (r && r->depth_rb && list[i] == r->depth) leave_twin();
    forget(rec_of(&g_rb, list[i], 0));
  }
  real(n, list);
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
  own_units();
  real(n, list);
}

EXPORT void glDeleteTextures(GLsizei n, const GLuint *list) {
  MESA_FN(real, void (*)(GLsizei, const GLuint *), "glDeleteTextures");
  for (GLsizei i = 0; i < n; i++) {
    const fbo_rec *r = g_on_twin && list[i] ? fbo_of(g_bound, 0) : NULL;
    if (r && (list[i] == r->color || (list[i] == r->depth && !r->depth_rb))) leave_twin();
    forget(tex_of(list[i], 0));
    for (int u = 0; list[i] && u < 32; u++) {  // (a bound texture deleted leaves 0 bound in its place)
      if (g_bound_2d[u] == list[i]) g_bound_2d[u] = 0;
      if (g_bound_cube[u] == list[i]) g_bound_cube[u] = 0;
    }
  }
  own_units();
  rs_render_gl_deleted(n, list);
  real(n, list);
}

// A texture specified again: its size and format as given (a twin of another size is made again), and the render
// API's rule found again
EXPORT void glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format,
                         GLenum type, const void *data) {
  MESA_FN(real, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), "glTexImage2D");
  if (!rs_halves_image(target, level, internal, w, h, border, format, type, data))
    real(target, level, internal, w, h, border, format, type, data);
  if (target != GL_TEXTURE_2D || level) return;
  GLuint unit = g_active - GL_TEXTURE0;
  if (unit >= 32) return;
  tex_rec *t = tex_of(g_bound_2d[unit], 0);
  if (t) t->w = w, t->h = h, t->format = 0, t->valid = 0, t->hdr = 0;
  rs_render_gl_image(g_bound_2d[unit], internal, w, h, format, type, data);
}


// A buffer's contents given, for tile_gl.c (which only then asks which buffer it is). A mapped one's count when it is
// unmapped, whoever mapped it (Learn & Play's layer maps its dynamic ones itself).
EXPORT void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage) {
  MESA_FN(real, void (*)(GLenum, GLsizeiptr, const void *, GLenum), "glBufferData");
  real(target, size, data, usage);
  if (RS_TILES) rs_tiles_buffer(target);
}

EXPORT void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data) {
  MESA_FN(real, void (*)(GLenum, GLintptr, GLsizeiptr, const void *), "glBufferSubData");
  real(target, offset, size, data);
  if (RS_TILES) rs_tiles_buffer(target);
}

EXPORT GLboolean glUnmapBuffer(GLenum target) {
  MESA_FN(real, GLboolean (*)(GLenum), "glUnmapBuffer");
  GLboolean kept = real(target);
  if (RS_TILES) rs_tiles_buffer(target);
  return kept;
}

// What a draw samples by fixed function or an ARB fragment program, on or off (above)
static void sampling_on(GLenum cap, int on) {
  GLuint unit = g_active - GL_TEXTURE0;
  if (cap == GL_TEXTURE_2D && unit < 32)
    g_fixed_units = on ? g_fixed_units | 1u << unit : g_fixed_units & ~(1u << unit);
  else if (cap == GL_FRAGMENT_PROGRAM_ARB) g_arb_on = on;
  else if (cap == GL_BLEND) g_blend = on;
}

// The state a clear depends on, kept as the game sets it, and what a draw samples
EXPORT void glEnable(GLenum cap) {
  MESA_FN(real, void (*)(GLenum), "glEnable");
  if (cap == GL_SCISSOR_TEST) g_scissor = 1;
  sampling_on(cap, 1);
  real(cap);
}

EXPORT void glDisable(GLenum cap) {
  MESA_FN(real, void (*)(GLenum), "glDisable");
  if (cap == GL_SCISSOR_TEST) g_scissor = 0;
  sampling_on(cap, 0);
  real(cap);
}

EXPORT void glScissor(GLint x, GLint y, GLsizei w, GLsizei h) {
  MESA_FN(real, void (*)(GLint, GLint, GLsizei, GLsizei), "glScissor");
  g_box[0] = x, g_box[1] = y, g_box[2] = w, g_box[3] = h;
  real(x, y, w, h);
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
  tex_image(GL_TEXTURE_2D, 0, rs_hdr_gl ? GL_RGBA16F : GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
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
  fprintf(stderr, "[rs-gl] %s: the game draws at %dx%d\n", rs_hdr_gl ? "HDR, half floats" : "supersampling", w, h);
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
  if (rs_hdr_gl) rs_picture_gl_hdr_cut();
  if (!g_screen || g_bound || g_on_twin) return;
  if (held && was_ours) bind_fb(GL_FRAMEBUFFER, 0);
  else if (!held) bind_fb(GL_FRAMEBUFFER, g_screen);
}

// --- HDR (RS_HDR=auto and glow; hdr_gl.c) ---
// The size of the game's frame: of its framebuffer 0 where that is ours, or of its back buffer, or its window's
static void frame_size(GLint *w, GLint *h) {
  if (g_screen) *w = g_screen_w, *h = g_screen_h;
  else render_size(w, h);
}

// A texture of 8 bits, W x H, given again with half floats, and what is in it kept
static void make_float(GLuint texture, GLint w, GLint h) {
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  MESA_FN(bind, void (*)(GLenum, GLuint), "glBindTexture");
  MESA_FN(image, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), "glTexImage2D");
  MESA_FN(get_image, void (*)(GLenum, GLint, GLenum, GLenum, void *), "glGetTexImage");
  MESA_FN(push, void (*)(GLbitfield), "glPushClientAttrib");
  MESA_FN(pop, void (*)(void), "glPopClientAttrib");
  MESA_FN(bind_buffer, void (*)(GLenum, GLuint), "glBindBuffer");
  MESA_FN(store, void (*)(GLenum, GLint), "glPixelStorei");
  GLint was = 0, pack = 0, unpack = 0;
  void *px = calloc((size_t)w * (size_t)h, 4);
  get_integerv(GL_TEXTURE_BINDING_2D, &was);
  get_integerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
  get_integerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
  push(GL_CLIENT_PIXEL_STORE_BIT);
  if (pack) bind_buffer(GL_PIXEL_PACK_BUFFER, 0);
  if (unpack) bind_buffer(GL_PIXEL_UNPACK_BUFFER, 0);
  static const GLenum plain[] = {GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS, GL_UNPACK_ROW_LENGTH,
                                 GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS};
  for (size_t k = 0; k < sizeof plain / sizeof *plain; k++) store(plain[k], 0);
  bind(GL_TEXTURE_2D, texture);
  if (px) get_image(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  image(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  bind(GL_TEXTURE_2D, (GLuint)was);
  pop();
  if (pack) bind_buffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
  if (unpack) bind_buffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpack);
  free(px);
  tex_rec *t = tex_of(texture, 1);
  if (t) t->w = w, t->h = h, t->format = 0, t->valid = 0, t->hdr = HDR_FLOAT;
}

// Learn & Play's back buffer, the texture its Direct3D 9 layer's Present shows (rs_gfx.c): it holds a lifted stage, so
// its values are half floats
EXPORT int rs_system_gl_back_format(void) { return rs_hdr_gl ? GL_RGBA16F : GL_RGBA8; }  // (what it is shown through)
EXPORT void rs_system_gl_back_texture(unsigned texture, int w, int h) {
  g_back_tex = texture;
  if (!rs_hdr_gl || !texture) return;
  make_float(texture, w, h);
}

// Whether the back buffer is what the game draws into: Learn & Play's texture, or the Mac game's framebuffer 0
static int back_bound(void) {
  fbo_rec *r = fbo_of(g_bound, 0);
  return g_bound ? r && r->color && r->color == g_back_tex : g_screen != 0;
}

// Auto HDR: all of the game's own drawing is cut off at white, as its targets have 8 bits but for the back buffer. Real
// glow: what is drawn over the finished stage is, each light of the highway for itself, and what they add up to is not.
// (The glow of the tuner's lit peg is made twice as bright as white, then multiplied: uncut, a yellow peg was orange, the
// colour of another string, and five times as bright.)
void rs_picture_gl_hdr_cut(void) {
  rs_hdr_gl_cut(!g_held && (rs_hdr_gl == 1 ? !g_back_fbo || g_bound != g_back_fbo
                                           : rs_hdr_gl > 1 && rs_hdr_gl_over() && back_bound()));
}

// Real glow: a colour texture drawn into for the first time, of the frame's shape and at least an eighth of its size, is
// one the stage and its lights are added up in: its values are half floats from now on. Not one of another shape (the
// lyrics, the tuner's scope, shadows), which hold no light, nor one of half its size, in which the glow of the tuner's lit
// peg is made, over the stage.
static void float_target(GLuint texture) {
  tex_rec *t = tex_of(texture, 1);
  if (!t || t->hdr) return;
  MESA_FN(get_level, void (*)(GLuint, GLint, GLenum, GLint *), "glGetTextureLevelParameteriv");
  GLint w = 0, h = 0, format = 0, fw = 0, fh = 0;
  get_level(texture, 0, GL_TEXTURE_WIDTH, &w);
  get_level(texture, 0, GL_TEXTURE_HEIGHT, &h);
  get_level(texture, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
  frame_size(&fw, &fh);
  t->hdr = HDR_PLAIN;
  long off = (long)w * fh - (long)h * fw, most = fw > fh ? fw : fh;  // (a side rounded to a whole pixel)
  if ((format != GL_RGBA8 && format != GL_RGBA) || w <= 0 || w * 8 < fw || off > most || off < -most) return;
  if (labs((long)w * 2 - fw) <= 1) return;
  make_float(texture, w, h);
  static int told;
  if (told++ < 12) fprintf(stderr, "[rs-gl] HDR: a %dx%d target keeps what is above white\n", w, h);
}

// Before a draw while there is a video (render_gl.c). One that samples more than one texture of it makes its planes into
// one picture, which what it draws into holds from now on: the Mac game's, drawn when there is a new picture and not in
// every frame. One that samples its picture puts it on the stage, which isn't lifted then (hdr_gl.c).
static void video_drawn(void) {
  int n = 0;
  for (uint32_t m = sampled_units(); m; m &= m - 1) n += rs_render_gl_video(g_bound_2d[__builtin_ctz(m)]);
  fbo_rec *r = n > 1 ? fbo_of(g_bound, 0) : NULL;
  if (r && r->color) rs_render_gl_made_video(r->color);
  else if (n && !rs_hdr_gl_over()) rs_hdr_gl_video();
}

// Before a draw, HDR on. Two of the game's draws are looked for, both of the few vertices of a rectangle over all of
// their target, and opaque; without depth of field one draw is both:
//   - the one that puts the finished stage into the back buffer, the first there that samples a texture of the frame's
//     size: it is lifted after it;
//   - Real glow's: the menus' colour correction, which samples the scene and curves of N x 1. Its overlay blend adds
//     both of its halves for a value of exactly 0.5, which a scene of 8 bits never has and one of half floats does, in
//     coloured specks: it gets the scene as 8 bits hold it, cut off at white, as the original's does.
static int g_hdr_unit = -1;  // the unit whose scene is a copy, till the draw is done
static int g_hdr_end;        // the draw ends the stage
int rs_picture_gl_hdr_draw(GLsizei count) {
  if (g_held) return 0;
  if (rs_render_gl_videos) video_drawn();
  if (count > 6 || g_blend) return 0;
  fbo_rec *r = fbo_of(g_bound, 0);
  int back = back_bound();
  if (back ? rs_hdr_gl_over() : rs_hdr_gl < 2 || !r || !r->color) return 0;
  GLint fw = 0, fh = 0;
  GLsizei w = 0, h = 0;
  frame_size(&fw, &fh);
  if (!back && (!rs_render_gl_size(r->color, &w, &h) || w != fw || h != fh)) return 0;
  int scene = -1, curve = 0;
  for (uint32_t m = sampled_units(); m; m &= m - 1) {
    unsigned u = (unsigned)__builtin_ctz(m);
    if (!g_bound_2d[u] || !rs_render_gl_size(g_bound_2d[u], &w, &h)) continue;
    if (w == fw && h == fh && scene < 0) scene = (int)u;
    curve |= h == 1 && w >= 64;
  }
  if (scene < 0) return 0;
  if (back) {
    MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
    GLint v[4] = {0, 0, 0, 0};
    get_integerv(GL_VIEWPORT, v);
    if (v[0] || v[1] || v[2] != fw || v[3] != fh) return 0;  // (a part of it: not the stage of the whole frame)
  }
  tex_rec *t = tex_of(g_bound_2d[scene], 0);
  int correction = rs_hdr_gl > 1 && curve && t && t->hdr == HDR_FLOAT;
  if (!back && !correction) return 0;
  if (correction) {
    MESA_FN(active, void (*)(GLenum), "glActiveTexture");
    MESA_FN(bind, void (*)(GLenum, GLuint), "glBindTexture");
    GLuint copy = rs_hdr_gl_cut_copy(g_bound_2d[scene], fw, fh);
    active(GL_TEXTURE0 + (GLenum)scene);
    bind(GL_TEXTURE_2D, copy);
    active(g_active);
    g_hdr_unit = scene;
  }
  if (back) {
    MESA_FN(is_enabled, GLboolean (*)(GLenum), "glIsEnabled");
    int alone = !g_scissor && !is_enabled(GL_DEPTH_TEST) && !is_enabled(GL_STENCIL_TEST) && !(g_own_units & sampled_units());
    rs_hdr_gl_lift_begin(g_on_twin ? r->twin : target_of(g_bound), fw, fh, alone);
  }
  g_hdr_end = back;
  return 1;
}

void rs_picture_gl_hdr_drawn(void) {
  MESA_FN(active, void (*)(GLenum), "glActiveTexture");
  MESA_FN(bind, void (*)(GLenum, GLuint), "glBindTexture");
  if (g_hdr_unit >= 0) {
    active(GL_TEXTURE0 + (GLenum)g_hdr_unit);
    bind(GL_TEXTURE_2D, g_bound_2d[g_hdr_unit]);
    active(g_active);
    g_hdr_unit = -1;
  }
  if (!g_hdr_end) return;
  MESA_FN(use, void (*)(GLuint), "glUseProgram");
  rs_hdr_gl_lift_end();
  for (unsigned u = 0; u < 2; u++) active(GL_TEXTURE0 + u), bind(GL_TEXTURE_2D, g_bound_2d[u]);
  active(g_active);
  use(g_program);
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
    aniso_say(value, ", from the next frame on");
    return 1;
  }
  return 0;
}

// The default of a switch that depends on the graphics (Adv Display Settings' row shows it): RS_METAL_ANISO's, else 0.
// Asked once the game draws.
EXPORT int rs_system_gl_default(const char *name) {
  return name && !strcmp(name, "RS_METAL_ANISO") ? aniso_default() : 0;
}
