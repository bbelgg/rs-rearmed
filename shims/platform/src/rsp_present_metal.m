// Metal presentation for the shell: see rsp_present.h. Manual retain/release, like rsp_shell.m.
//
// rs_gfx_* (libRSOpenGL, shims/opengl/src/rs_gfx.h) is looked up at run time, so the shell still
// links and runs against the system OpenGL.framework when it is built without libRSOpenGL (then
// the backend is always GL).
#import "rsp_present.h"
#include "rsp_layer.h"
#include "rsp_renderer.h"
#include "rsp_scale.h"

#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <CommonCrypto/CommonDigest.h>

#include <dlfcn.h>
#include <mach/mach_time.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct rs_gfx_context rs_gfx_context;
static struct {
  int (*backend)(void);  // rs_gfx_backend_t: 0 GL, 1 Metal
  rs_gfx_context *(*create_layer)(void *, int, int);
  void (*make_current)(rs_gfx_context *);
  void (*resize)(rs_gfx_context *, int, int);
  void (*present)(rs_gfx_context *);
  void (*lock)(rs_gfx_context *);
  void (*unlock)(rs_gfx_context *);
  void *(*cgl)(rs_gfx_context *);
  int (*prepare)(rs_gfx_context *, double);  // optional: older libRSOpenGL builds lack it
  int (*prepare_progress)(rs_gfx_context *, int *, int *);  // optional too
  int (*warm_only)(double, double, FILE *);  // warm-only mode
  void (*set_output)(rs_gfx_context *, int, int);  // optional: upscaling to the backing pixels
  int (*set_switch)(const char *, const char *);    // optional: a switch changed as the game runs
} gfx;
static int gfx_ok;

static void gfx_load(void) {
  int ok = 1;
#define S(f, n) ok &= (*(void **)&gfx.f = dlsym(RTLD_DEFAULT, n)) != NULL
  S(backend, "rs_gfx_backend");
  S(create_layer, "rs_gfx_create_layer");
  S(make_current, "rs_gfx_make_current");
  S(resize, "rs_gfx_resize");
  S(present, "rs_gfx_present");
  S(lock, "rs_gfx_lock");
  S(unlock, "rs_gfx_unlock");
  S(cgl, "rs_gfx_cgl");
#undef S
  gfx_ok = ok;
  *(void **)&gfx.prepare = dlsym(RTLD_DEFAULT, "rs_gfx_prepare");
  *(void **)&gfx.prepare_progress = dlsym(RTLD_DEFAULT, "rs_gfx_prepare_progress");
  *(void **)&gfx.warm_only = dlsym(RTLD_DEFAULT, "rs_gfx_warm_only");
  *(void **)&gfx.set_output = dlsym(RTLD_DEFAULT, "rs_gfx_set_output_size");
  *(void **)&gfx.set_switch = dlsym(RTLD_DEFAULT, "rs_gfx_set_switch");
}

struct rsp_mtl {
  CAMetalLayer *layer;  // retained
  CATextLayer *status;  // safe load's progress line (a sublayer of `layer`); main thread
  rs_gfx_context *ctx;
  int w, h;                // drawable size; under the lock
  atomic_int want_swap;    // set by any thread
  int swap;                // applied to the layer; frame thread
};

int rsp_mtl_selected(void) {
  static int v = -1;
  if (v < 0) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, gfx_load);
    v = gfx_ok && gfx.backend() == 1;
    const char *e = getenv("RS_GL_BACKEND");
    if (!v && e && !strcmp(e, "metal"))
      fprintf(stderr, "[rsp] RS_GL_BACKEND=metal, but libRSOpenGL (rs_gfx) is not loaded: using OpenGL\n");
    if (v) fprintf(stderr, "[rsp] presenting with Metal (CAMetalLayer)\n");
  }
  return v;
}

int rsp_mtl_loaded_backend(void) {
  int (*b)(void);
  *(void **)&b = dlsym(RTLD_DEFAULT, "rs_gfx_backend");
  return b ? b() : RSP_GFX_NONE;
}

int rsp_mtl_usable(void) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, gfx_load);
  const char *t = getenv("RS_RENDERER_TEST_NO_METAL");  // tests: as if there were no Metal device
  if (t && *t == '1') return 0;
  if (!gfx_ok) return 0;
  id<MTLDevice> d = MTLCreateSystemDefaultDevice();  // +1
  if (!d) return 0;
  [d release];
  return 1;
}

int rsp_mtl_retina(void) {
  static int v = -1;
  if (v < 0) {
    const char *e = getenv("RS_METAL_RETINA");
    v = e && *e && atoi(e) != 0;
  }
  return v;
}

// Switches changed while the game runs (Adv Display Settings: rsp_live_switch). The layer's are applied by the
// next present, on the frame thread; -1: as the process started.
static atomic_int g_drawables = -1;  // RS_METAL_DRAWABLES's count, 0 for the default's
static atomic_int g_hud = -1;
static atomic_int g_layer_changed;

int rsp_mtl_drawables(int swap_interval) {
  int f = atomic_load(&g_drawables);
  return f < 0 ? rsp_layer_drawables(swap_interval != 0) : f ? f : swap_interval ? 3 : 2;
}

static int hud_on(void) {
  int v = atomic_load(&g_hud);
  return v < 0 ? rsp_layer_hud() : v;
}

// The HUD switched as the game runs: only in a game started with it (its MTL_HUD_ENABLED set then, rsp_layer_env), on
// macOS 13 and later (the layer's developerHUDProperties hide and show it). In one started without it, enabling it
// for every start would cost CPU time each frame, so it waits for the next start.
static int hud_live(void) {
  if (__builtin_available(macOS 13.0, *)) return rsp_layer_hud();
  return 0;
}

int rsp_live_switch(const char *name, const char *value) {
  const char *v = value ? value : "";
  if (!name) return 0;
  if (!strcmp(name, "RS_METAL_DRAWABLES")) {
    atomic_store(&g_drawables, rsp_layer_drawables_value(v));
  } else if (!strcmp(name, "RS_METAL_HUD")) {
    if (!hud_live()) return 0;
    atomic_store(&g_hud, rsp_layer_hud_value(v));
  } else {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, gfx_load);
    return gfx.set_switch ? gfx.set_switch(name, v) : 0;
  }
  atomic_store(&g_layer_changed, 1);
  fprintf(stderr, "[rsp] %s=%s from the next frame on\n", name, *v ? v : "(its default)");
  return 1;
}

// Frame thread or before the first frame: the layer's sync settings for `swap`.
static void apply_swap(rsp_mtl *m, int swap) {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
#if !TARGET_OS_IPHONE  // iOS's layer always waits for the display
  m->layer.displaySyncEnabled = swap != 0;
#endif
  m->layer.maximumDrawableCount = (NSUInteger)rsp_mtl_drawables(swap);
  [CATransaction commit];
  m->swap = swap;
}

rsp_mtl *rsp_mtl_create(void *layer, int w, int h, int swap_interval) {
  if (!rsp_mtl_selected() || !layer) return NULL;
  rsp_mtl *m = calloc(1, sizeof *m);
  m->layer = [(CAMetalLayer *)layer retain];
  m->w = w > 0 ? w : 1;
  m->h = h > 0 ? h : 1;
  m->layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
  m->layer.framebufferOnly = YES;
  m->layer.drawableSize = CGSizeMake(m->w, m->h);
  atomic_store(&m->want_swap, swap_interval);
  apply_swap(m, swap_interval);
  m->ctx = gfx.create_layer(layer, m->w, m->h);
  if (!m->ctx) {
    [m->layer release];
    free(m);
    return NULL;
  }
  return m;
}

// The drawable size for the view: points (1x), or backing pixels with RS_METAL_RETINA=1, at RS_METAL_SCALE's
// percentage (rsp_scale.h). *scale is the layer's: the backing scale with RS_METAL_RETINA=1, else 1.
static void view_size(RSP_VIEW *view, int *w, int *h, CGFloat *scale) {
#if TARGET_OS_IPHONE  // the view's contentScaleFactor (rsp_present.h)
  *scale = view.contentScaleFactor;
  CGSize s = CGSizeMake(view.bounds.size.width * *scale, view.bounds.size.height * *scale);
#else
  NSRect b = [view bounds];
  NSSize s = b.size;
  *scale = 1.0;
  if (rsp_mtl_retina()) {
    s = [view convertRectToBacking:b].size;
    *scale = b.size.width > 0 ? s.width / b.size.width : 1.0;
  }
#endif
  double k = rsp_metal_scale();
  *w = s.width * k >= 1 ? (int)(s.width * k + 0.5) : 1;
  *h = s.height * k >= 1 ? (int)(s.height * k + 0.5) : 1;
}

// A drawable smaller than the view's backing pixels (the game in points on a Retina screen, or RS_METAL_SCALE below
// 100): libRSOpenGL scales each frame up to them (MetalFX), so a Retina screen gets a sharp picture for a fraction
// of the native cost. Larger (supersampling: RS_METAL_SCALE above 100 on a 1x screen or with RS_METAL_RETINA=1): it
// scales each frame down to them. The backing pixels already (RS_METAL_RETINA=1, or a 1x screen, at 100%): nothing.
static void set_output(rsp_mtl *m, RSP_VIEW *view) {
  if (!gfx.set_output) return;
#if TARGET_OS_IPHONE
  CGFloat k = view.window.windowScene.screen.scale ?: UIScreen.mainScreen.scale;
  CGSize s = CGSizeMake(view.bounds.size.width * k, view.bounds.size.height * k);
#else
  NSSize s = [view convertRectToBacking:[view bounds]].size;
#endif
  int ow = (int)(s.width + 0.5), oh = (int)(s.height + 0.5);
  gfx.lock(m->ctx);
  if ((ow > m->w && oh > m->h) || (ow < m->w && oh < m->h)) gfx.set_output(m->ctx, ow, oh);
  else gfx.set_output(m->ctx, 0, 0);
  gfx.unlock(m->ctx);
}

rsp_mtl *rsp_mtl_attach(RSP_VIEW *view, int swap_interval) {
  CAMetalLayer *layer = [CAMetalLayer layer];
  layer.opaque = YES;
  layer.device = MTLCreateSystemDefaultDevice();  // returned +1
  [layer.device release];
  int w, h;
  CGFloat scale;
  view_size(view, &w, &h, &scale);
  layer.contentsScale = scale;
  rsp_layer_show_hud(layer, hud_on());
#if TARGET_OS_IPHONE
  // A sublayer the size of the view, at the back (the app's own views over it); the drawable is scaled to it.
  layer.frame = view.bounds;
  [view.layer insertSublayer:layer atIndex:0];
#else
  // Layer-hosting: AppKit never draws into it; the drawable is scaled to the bounds.
  [view setLayer:layer];
  [view setWantsLayer:YES];
#endif
  rsp_mtl *m = rsp_mtl_create(layer, w, h, swap_interval);
#if TARGET_OS_IPHONE
  if (!m) {  // no OpenGL to fall back to on iOS
    fprintf(stderr, "[rsp] Metal: rs_gfx_create_layer failed (no layer context, or no Metal device)\n");
    abort();
  }
#endif
  if (!m) {
    // Too late to switch backends in this process (libRSOpenGL chose at load): start again with
    // OpenGL (rsp_renderer.h; the window goes, the new process makes its own).
    fprintf(stderr, "[rsp] Metal: rs_gfx_create_layer failed (no layer context, or no Metal device)\n");
    rsp_renderer_restart_gl("Metal could not create its layer context");
    fprintf(stderr, "[rsp] Metal: cannot start again with OpenGL; start with RS_GL_BACKEND=gl or write "
                    "opengl into the renderer file of the RS Re-ARMed folder\n");
    NSLog(@"Metal: no layer context and no restart with OpenGL; aborting");
    abort();
  }
  set_output(m, view);
  fprintf(stderr, "[rsp] Metal drawable %dx%d (%s at %d%%), %d drawables, display sync %s\n", w, h,
          rsp_mtl_retina() ? "backing pixels" : "points", (int)lround(rsp_metal_scale() * 100),
          rsp_mtl_drawables(swap_interval), swap_interval ? "on" : "off");
  return m;
}

void rsp_mtl_make_current(rsp_mtl *m) { gfx.make_current(m ? m->ctx : NULL); }
void rsp_mtl_lock(rsp_mtl *m) { gfx.lock(m->ctx); }
void rsp_mtl_unlock(rsp_mtl *m) { gfx.unlock(m->ctx); }

void rsp_mtl_size(rsp_mtl *m, int *w, int *h) {
  *w = m->w;
  *h = m->h;
}

void rsp_mtl_resize(rsp_mtl *m, int w, int h) {
  if (w <= 0 || h <= 0) return;
  gfx.lock(m->ctx);
  if (w != m->w || h != m->h) {
    m->w = w;
    m->h = h;
    gfx.resize(m->ctx, w, h);  // sets the layer's drawableSize
  }
  gfx.unlock(m->ctx);
}

void rsp_mtl_view_resized(rsp_mtl *m, RSP_VIEW *view) {
  int w, h;
  CGFloat scale;
  view_size(view, &w, &h, &scale);
#if TARGET_OS_IPHONE
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  m->layer.frame = view.bounds;
  [CATransaction commit];
#endif
  if (m->layer.contentsScale != scale) {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    m->layer.contentsScale = scale;
    [CATransaction commit];
  }
  rsp_mtl_resize(m, w, h);
  set_output(m, view);
}

double rsp_mtl_scale(rsp_mtl *m) {
#if TARGET_OS_IPHONE
  return m->layer.contentsScale * rsp_metal_scale();  // the view's contentScaleFactor (rsp_mtl_view_resized)
#else
  return (rsp_mtl_retina() ? m->layer.contentsScale : 1.0) * rsp_metal_scale();
#endif
}

void rsp_mtl_set_swap_interval(rsp_mtl *m, int interval) { atomic_store(&m->want_swap, interval); }

void rsp_mtl_present(rsp_mtl *m) {
  int s = atomic_load(&m->want_swap);
  if (atomic_exchange(&g_layer_changed, 0)) {
    apply_swap(m, s);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    rsp_layer_show_hud(m->layer, hud_on());
    [CATransaction commit];
  } else if (s != m->swap) {
    apply_swap(m, s);
  }
  gfx.present(m->ctx);
}

void *rsp_mtl_layer(rsp_mtl *m) { return m->layer; }
void *rsp_mtl_cgl(rsp_mtl *m) { return gfx.cgl(m->ctx); }
void *rsp_mtl_context(rsp_mtl *m) { return m->ctx; }

#if !TARGET_OS_IPHONE
CGDirectDisplayID rsp_mtl_display(RSP_VIEW *view) {
  NSScreen *s = [[view window] screen];
  NSNumber *n = s ? [[s deviceDescription] objectForKey:@"NSScreenNumber"] : nil;
  return n ? (CGDirectDisplayID)[n unsignedIntValue] : CGMainDisplayID();
}
#endif

// --- Safe load ---------------------------------------------------------------------------------
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"  // CC_MD5: a file check, not security
int rsp_psarc_check(const char *path, long long size, const char *md5_hex) {
  struct stat sb;
  if (stat(path, &sb) || !S_ISREG(sb.st_mode)) return -1;  // stat follows a symlink
  if ((long long)sb.st_size != size) return 1;
  int fd = open(path, O_RDONLY);
  if (fd < 0) return -1;
  CC_MD5_CTX md;
  CC_MD5_Init(&md);
  static unsigned char buf[1 << 20];
  ssize_t n;
  while ((n = read(fd, buf, sizeof buf)) > 0) CC_MD5_Update(&md, buf, (CC_LONG)n);
  close(fd);
  if (n < 0) return -1;
  unsigned char d[CC_MD5_DIGEST_LENGTH];
  CC_MD5_Final(d, &md);
  char hex[2 * CC_MD5_DIGEST_LENGTH + 1];
  for (int i = 0; i < CC_MD5_DIGEST_LENGTH; i++) snprintf(hex + 2 * i, 3, "%02x", d[i]);
  return strcasecmp(hex, md5_hex) != 0;
}
#pragma clang diagnostic pop

int rsp_mtl_safe_load(const char *root) {
  const char *e = getenv("RS_METAL_SAFE_LOAD");
  if (e && *e) {
    int on = atoi(e) != 0;
    fprintf(stderr, "[rsp] RS_METAL_SAFE_LOAD=%s: safe load %s\n", e, on ? "on" : "off");
    return on;
  }
  char path[2048];
  size_t n = strlen(root);
  snprintf(path, sizeof path, "%s%scache.psarc", root, n && root[n - 1] == '/' ? "" : "/");
  int r = rsp_psarc_check(path, RSP_CACHE_PSARC_SIZE, RSP_CACHE_PSARC_MD5);
  if (r < 0)
    fprintf(stderr, "[rsp] cache.psarc not found or unreadable: safe load off\n");
  else
    fprintf(stderr, "[rsp] cache.psarc is %s: safe load %s\n", r ? "modded" : "the original",
            r ? "on (shaders compiled before loading, compile pool throttled while loading)" : "off");
  return r > 0;
}

int rsp_mtl_prepare(rsp_mtl *m, double max_seconds) {
  if (!gfx.prepare) {
    fprintf(stderr, "[rsp] safe load: this libRSOpenGL has no rs_gfx_prepare\n");
    return -2;
  }
  return gfx.prepare(m->ctx, max_seconds);
}

void rsp_mtl_hold_black(rsp_mtl *m) {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  CGColorRef black = CGColorCreateGenericRGB(0, 0, 0, 1);
  m->layer.backgroundColor = black;
  CGColorRelease(black);
  [CATransaction commit];
}

int rsp_mtl_prepare_progress(rsp_mtl *m, int *done, int *total) {
  *done = *total = 0;
  if (!gfx.prepare_progress) return -2;
  return gfx.prepare_progress(m->ctx, done, total);
}

void rsp_mtl_progress_text(char *buf, size_t n, int done, int total) {
  if (total > 0)
    snprintf(buf, n, "Preparing shaders… %d of %d%s", done < total ? done : total, total,
             total >= RSP_SAFE_LOAD_LONG ? "\nOne-time setup after an install or update: this can take a few minutes"
                                         : "");
  else
    snprintf(buf, n, "Preparing shaders…");
}

void rsp_mtl_status_text(rsp_mtl *m, const char *text) {
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  if (!text) {
    [m->status removeFromSuperlayer];
    [m->status release];
    m->status = nil;
  } else {
    if (!m->status) {
      CATextLayer *t = [[CATextLayer alloc] init];
      t.name = @"rsp.safe-load-status";
#if TARGET_OS_IPHONE
      t.font = (CFTypeRef)[UIFont systemFontOfSize:0];
#else
      t.font = (CFTypeRef)[NSFont systemFontOfSize:0];
#endif
      t.fontSize = 20;
      t.alignmentMode = kCAAlignmentCenter;
      t.wrapped = YES;
      CGColorRef white = CGColorCreateGenericRGB(1, 1, 1, 1);
      t.foregroundColor = white;
      CGColorRelease(white);
      // Sharp on a 2x screen whatever the drawable's scale (the text is the layer's own content).
#if TARGET_OS_IPHONE
      CGFloat s = UIScreen.mainScreen.scale;
#else
      CGFloat s = [[NSScreen mainScreen] backingScaleFactor];
#endif
      t.contentsScale = s > 1 ? s : 1;
      [m->layer addSublayer:t];
      m->status = t;
    }
    // Centred, two lines high, re-laid out on each update (the window may have been resized).
    CGRect b = m->layer.bounds;
    CGFloat h = 2.6 * m->status.fontSize, w = b.size.width > 40 ? b.size.width - 32 : b.size.width;
    m->status.frame = CGRectMake(b.origin.x + (b.size.width - w) / 2, b.origin.y + (b.size.height - h) / 2, w, h);
    m->status.string = [NSString stringWithUTF8String:text] ?: @"";
  }
  [CATransaction commit];
}

void *rsp_mtl_status_layer(rsp_mtl *m) { return m->status; }

void rsp_mtl_prepare_async(rsp_mtl *m, double max_seconds, double show_after, void (^then)(int rc)) {
  // Main thread: a timer shows and updates the progress line while prepare runs on a background
  // queue; the completion removes it before `then` (so nothing of it remains once the game draws).
  __block int finished = 0;
  CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
  NSTimer *timer = [NSTimer timerWithTimeInterval:0.25
                                          repeats:YES
                                            block:^(NSTimer *tm) {
                                              (void)tm;
                                              if (finished || CFAbsoluteTimeGetCurrent() - t0 < show_after) return;
                                              int done, total;
                                              rsp_mtl_prepare_progress(m, &done, &total);
                                              char buf[256];
                                              rsp_mtl_progress_text(buf, sizeof buf, done, total);
                                              rsp_mtl_status_text(m, buf);
                                            }];
  // Common modes: also while a menu is tracked or the window is moved.
  [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
  [timer retain];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    int rc = rsp_mtl_prepare(m, max_seconds);
    if (rc == 1)
      fprintf(stderr, "[rsp] safe load: rs_gfx_prepare timed out after %g s: the game starts now and compiles the "
                      "rest while it loads\n", max_seconds);
    dispatch_async(dispatch_get_main_queue(), ^{
      finished = 1;
      [timer invalidate];
      [timer release];
      rsp_mtl_status_text(m, NULL);
      then(rc);
    });
  });
}

// --- Warm-only mode ----------------------------------------------------------------------------

int rsp_mtl_warm_only(double max_seconds, double interval, FILE *out) {
  if (!rsp_mtl_selected() || !gfx.warm_only) {
    fprintf(stderr, "[rsp] warm-shaders: no Metal backend (libRSOpenGL with RS_GL_BACKEND=metal is needed)\n");
    return 2;
  }
  return gfx.warm_only(max_seconds, interval, out);
}
