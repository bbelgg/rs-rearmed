// Platform shell rewrite: AppDelegate, OpenGLView, MainController,
// MessageBox, the nib's object graph and main(). Each method behaves like the
// game's method at the address in its comment (unslid, decrypted binary). MRC.
#import "rsp_shell.h"
#import "rsp_present.h"
#include "rsp_fps.h"
#include "rsp_renderer.h"

#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <pthread.h>
#include <mach/mach_time.h>
#include <stdlib.h>
#include <string.h>

#ifndef RSP_VERSION
#define RSP_VERSION ""  // set by CMake from the repo's VERSION file
#endif

NSOpenGLContext *rsp_g_gl_context;
MainController *rsp_g_main_controller;

// Metal presentation (not in the original; rsp_present.h): set when libRSOpenGL's backend is Metal
// (the default; RS_GL_BACKEND=gl or main()'s fallback chooses GL), NULL on GL. One view per process, like the original. Where a method has a
// GL and a Metal branch, the GL one is the original's code.
static rsp_mtl *rsp_g_mtl;

// Set (not in the original) before the engine shuts down on the frame thread, so the main thread's
// customEventTimer: (and rsp_renderScaleChanged) stop calling into it meanwhile.
static atomic_int rsp_quitting;

// Safe load (not in the original; rsp_present.h): on Metal with a modded cache.psarc, awakeFromNib
// runs its second half (from rsp_game_bootstrap on) only after rs_gfx_prepare, which compiles the
// shaders known from earlier runs. Before the bootstrap the game has started nothing (no engine,
// no loading threads, no display link), so its loading never shares the CPU with those compiles.
// The wait runs on a background thread while the main thread's run loop goes on (the window is
// shown, black, with a progress line after half a second, and handles events); set while it lasts.
// The first start with a modded cache.psarc also compiles the whole shader corpus (83 s
// cold on an M2), hence the limit; at the limit the game starts anyway and compiles the rest while
// it loads (rs_gfx_prepare skips the corpus libraries not started yet).
static atomic_int rsp_boot_deferred;
enum { RSP_SAFE_LOAD_MAX_SECONDS = 600 };

// Not in the original: sub-step trackpad pixels carried between scrollWheel:
// events (rsp_scroll_steps). One view per process, like rsp_g_mtl above.
static double rsp_scroll_accum;

// Not in the original: one scroll step, as the game's wheel route takes it. The
// wheel event still goes in as the original posts it, and the built-in wheel fix
// (the mouse device's setter in the mods) moves the lists from it, one row a
// step, as Learn & Play's game does from its own wheel events.
static void rsp_scroll_step(int a) { rsp_post_input(RSP_EV_SCROLL, a, 1); }

// ===========================================================================
@implementation AppDelegate
@synthesize window;

- (void)dealloc {  // 0x10017a7c0
  [super dealloc];
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {  // 0x10017a7f0
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {  // 0x10017a800
  // Cmd+Q / Quit: ask the engine to shut down, and let it exit by itself.
  rsp_request_quit();
  return NSTerminateCancel;
}
- (void)applicationWillHide:(NSNotification *)n {  // 0x10017a810
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app {  // 0x10017a820
  return YES;
}
- (void)applicationDidBecomeActive:(NSNotification *)n {  // 0x10017a830
  rsp_set_focus(1);
}
- (void)applicationWillResignActive:(NSNotification *)n {  // 0x10017a840
  rsp_set_focus(0);
}
- (void)applicationWillTerminate:(NSNotification *)n {  // 0x10017a850
}
- (void)windowWillClose:(NSNotification *)n {  // 0x10017a860
  rsp_request_quit();
}
- (void)windowDidBecomeKey:(NSNotification *)n {  // 0x10017a870
}
@end

// ===========================================================================
// Frame-time hook (not in the original): with RS_GL_FRAMETIMES set and
// libRSOpenGL/libglspy loaded, drawView reports when it got the CGL lock and when
// rsp_game_frame returned, as a 'G' event in that library's frame-time log
// (shims/opengl/src/nsgl_hook.m). Otherwise one load
// and branch per frame. On Metal there is no flushBuffer for that library to swizzle (and so it
// never times drawView / getFrameForTime: either): the shell reports 'F' (rs_gfx_present), 'D'
// (drawView) and 'V' (getFrameForTime:) itself, with the same meaning.
typedef void (*rsp_ft_mark_t)(int kind, uint64_t t0, uint64_t t1, uint64_t x, unsigned flags);
static rsp_ft_mark_t rsp_ft_mark_fn(void) {
  static rsp_ft_mark_t fn;
  static int state;  // 0 not looked up, 1 looked up (display-link thread; idempotent)
  if (!state) {
    const char *e = getenv("RS_GL_FRAMETIMES");
    if (e && *e) fn = (rsp_ft_mark_t)dlsym(RTLD_DEFAULT, "rs_gl_frametime_mark");
    state = 1;
  }
  return fn;
}

// Render thread (not in the original; RS_RENDER_THREAD=0 restores the original): the display-link
// callback only signals a thread of ours, which runs getFrameForTime:. In the original the frame runs inside the
// callback, and CVDisplayLink drops the next tick when a callback overruns the refresh period: a
// frame whose flushBuffer waits on the WindowServer (~10 ms now and then) then costs a whole
// refresh. Here the missed tick stays pending and the next frame starts at once; the display link
// targets a vsync ~24 ms ahead, so it is usually still on time. Ticks that pile up while a frame
// runs collapse into one frame. Measured (Peace of Mind, 120 s): refreshes without a new frame
// 13 -> 0-1, intervals > 25 ms 13 -> 1-2.
static dispatch_semaphore_t rsp_rt_sem;
static pthread_mutex_t rsp_rt_mu = PTHREAD_MUTEX_INITIALIZER;
static CVTimeStamp rsp_rt_ts;
// Held while the render thread runs a frame (recursive: dealloc stops the link from inside a frame).
// Stopping the display link takes it once, so no frame runs after CVDisplayLinkStop returns, as with
// the callback itself.
static pthread_mutex_t rsp_rt_frame_mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER;

static void rsp_render_thread_sync(void) {
  pthread_mutex_lock(&rsp_rt_frame_mu);
  pthread_mutex_unlock(&rsp_rt_frame_mu);
}

static int rsp_render_thread_failed;  // pthread_create failed: frames run in the callback

static int rsp_render_thread_on(void) {
  if (rsp_render_thread_failed) return 0;
  static int v = -1;
  if (v < 0) {
    const char *e = getenv("RS_RENDER_THREAD");
    v = !(e && *e && atoi(e) == 0);
  }
  return v;
}

// RS_FPS=N (not in the original; a test switch; rsp_fps.h, Learn & Play's too): the render thread starts a
// frame every 1/N s on its own clock instead of at each display-link tick, and the swap interval is 0, so
// the game can be run at another rate than the display's (e.g. 120 on a 60 Hz screen). 0 or unset: the display.
static void rsp_fps_frame(void) {
  static uint64_t next;
  rsp_fps_wait(&next, rsp_fps_ticks(1000000000ull / (uint64_t)rsp_fps()));
}

static void *rsp_render_thread(void *ctx) {
  pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
  for (;;) {
    if (rsp_fps()) rsp_fps_frame();
    else dispatch_semaphore_wait(rsp_rt_sem, DISPATCH_TIME_FOREVER);
    while (dispatch_semaphore_wait(rsp_rt_sem, DISPATCH_TIME_NOW) == 0) {
    }
    CVTimeStamp ts;
    pthread_mutex_lock(&rsp_rt_mu);
    ts = rsp_rt_ts;
    pthread_mutex_unlock(&rsp_rt_mu);
    OpenGLView *v = (OpenGLView *)ctx;
    pthread_mutex_lock(&rsp_rt_frame_mu);
    if (v->displayLink && CVDisplayLinkIsRunning(v->displayLink)) [v getFrameForTime:&ts];
    pthread_mutex_unlock(&rsp_rt_frame_mu);
  }
  return NULL;
}

static CVReturn rsp_display_link_cb(CVDisplayLinkRef link, const CVTimeStamp *now,
                                    const CVTimeStamp *outputTime, CVOptionFlags flagsIn,
                                    CVOptionFlags *flagsOut, void *ctx) {  // 0x1001843e0
  if (!rsp_render_thread_on()) return [(OpenGLView *)ctx getFrameForTime:outputTime];
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    rsp_rt_sem = dispatch_semaphore_create(0);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 8 << 20);
    pthread_t t;
    if (pthread_create(&t, &at, rsp_render_thread, ctx) != 0) {
      NSLog(@"render thread: pthread_create failed; frames run in the display-link callback");
      rsp_render_thread_failed = 1;
    }
    pthread_attr_destroy(&at);
  });
  if (rsp_render_thread_failed) return [(OpenGLView *)ctx getFrameForTime:outputTime];
  pthread_mutex_lock(&rsp_rt_mu);
  rsp_rt_ts = *outputTime;
  pthread_mutex_unlock(&rsp_rt_mu);
  dispatch_semaphore_signal(rsp_rt_sem);
  return kCVReturnSuccess;
}

// A display mode for updateScreenSize on the frame thread, which takes it at the start of a frame: the
// flag goes last, so that thread cannot apply the old values and clear the request. (The original set
// it first, and x86's store order alone did not save it.)
// Not in the original: a window takes any shape (RS_WINDOW_ANY_SHAPE, on unless 0), as full screen does on a
// 16:10 or ultrawide screen. The game follows the shape itself: its cameras keep their height and their width is
// the window's (a frustum of the resolution's aspect), and its menus are laid out to the width. The original kept a
// window at 16:9, its only shape for windows.
static int rsp_window_any_shape(void) {
  const char *e = getenv("RS_WINDOW_ANY_SHAPE");
  return !(e && *e && strchr("0nNfF", e[0]));
}
static void rsp_window_shape(NSWindow *w, NSSize ratio) {
  if (rsp_window_any_shape()) [w setResizeIncrements:NSMakeSize(1.0, 1.0)];
  else [w setContentAspectRatio:ratio];
}

static void rsp_mode_request(MainController *c, BOOL full, int w, int h) {
  c->CurrentSetting_FullScreen = full;
  c->CurrentSetting_Width = w;
  c->CurrentSetting_Height = h;
  __atomic_store_n(&c->CurrentSetting_NeedsUpdate, YES, __ATOMIC_RELEASE);
}

static BOOL rsp_mode_pending(MainController *c) {
  return __atomic_load_n(&c->CurrentSetting_NeedsUpdate, __ATOMIC_ACQUIRE);
}

// Not in the original, which took the main screen's size (the screen of the key window, which can be another
// app's) and put the window at (0, 0), the corner of the display with the menu bar: on a second display full
// screen came out the wrong size or half on the other display. Full screen covers the display the window is on,
// at that display's origin. With one display nothing changes. The main screen only for a window on none.
static NSScreen *rsp_window_screen(NSWindow *w) {
  NSScreen *s = w ? [w screen] : nil;
  return s ? s : [NSScreen mainScreen];
}

@implementation OpenGLView

- (NSOpenGLContext *)openGLContext {  // 0x1001841f0
  return openGLContext;
}
- (NSOpenGLPixelFormat *)pixelFormat {  // 0x100184210
  return pixelFormat;
}
- (void)setMainController:(MainController *)c {  // 0x100184230
  controller = c;
}
- (void)setIsFullScreen:(BOOL)fs {  // 0x100184250
  isFullScreen = fs;
}

// Display-link thread, once per refresh.
- (CVReturn)getFrameForTime:(const CVTimeStamp *)outputTime {  // 0x100184260
  uint64_t v0 = rsp_g_mtl && rsp_ft_mark_fn() ? mach_absolute_time() : 0;
  NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
  if (cursorInWindow) {
    double now = CFAbsoluteTimeGetCurrent();
    [controller setRenderTime:now];
    int visible = cursorVisible;
    int act = rsp_cursor_policy(now, lastInputTime, &visible);
    if (act < 0) CGDisplayHideCursor(CGMainDisplayID());
    if (act > 0) CGDisplayShowCursor(CGMainDisplayID());
    cursorVisible = (BOOL)visible;
  }
  [self drawView];
  [pool release];
  if (v0) rsp_ft_mark_fn()('V', v0, mach_absolute_time(), outputTime ? outputTime->hostTime : 0, 0);
  return kCVReturnSuccess;
}

- (void)setupDisplayLink {  // 0x100184350
  CVDisplayLinkCreateWithActiveCGDisplays(&displayLink);
  CVDisplayLinkSetOutputCallback(displayLink, rsp_display_link_cb, self);
  if (rsp_g_mtl) {  // the window's display (the main display until the view is in a window)
    CVDisplayLinkSetCurrentCGDisplay(displayLink, rsp_mtl_display(self));
    return;
  }
  CVDisplayLinkSetCurrentCGDisplayFromOpenGLContext(
      displayLink, (CGLContextObj)[[self openGLContext] CGLContextObj],
      (CGLPixelFormatObj)[[self pixelFormat] CGLPixelFormatObj]);
}

- (id)initWithFrame:(NSRect)frame shareContext:(NSOpenGLContext *)share {  // 0x100184400
  // These four stores happen before [super initWithFrame:] in the original.
  isFullScreen = NO;
  cursorInWindow = YES;
  done = NO;
  lastInputTime = [controller renderTime];  // controller is nil here: 0.0
  self = [super initWithFrame:frame];
  if (!self) return nil;
  if (rsp_mtl_selected()) {
    [self rsp_initMetal];
    return self;
  }
  // Accelerated NoRecovery DoubleBuffer ColorSize 24 DepthSize 16 StencilSize 8,
  // no NSOpenGLPFAOpenGLProfile: a legacy (2.1) context.
  NSOpenGLPixelFormatAttribute attrs[] = {NSOpenGLPFAAccelerated,
                                          NSOpenGLPFANoRecovery,
                                          NSOpenGLPFADoubleBuffer,
                                          NSOpenGLPFAColorSize,
                                          24,
                                          NSOpenGLPFADepthSize,
                                          16,
                                          NSOpenGLPFAStencilSize,
                                          8,
                                          0};
  // Not in the original: the app is high-resolution capable (Info.plist, for Metal's opt-in
  // RS_METAL_RETINA); GL keeps a point-sized surface, which the engine's resolution matches.
  [self setWantsBestResolutionOpenGLSurface:NO];
  pixelFormat = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
  if (!pixelFormat) NSLog(@"No OpenGL pixel format");
  openGLContext = [[NSOpenGLContext alloc] initWithFormat:pixelFormat shareContext:share];
  if (![openGLContext view]) [openGLContext setView:self];
  [[self openGLContext] makeCurrentContext];
  GLint swap = rsp_fps() ? 0 : 1;
  [[self openGLContext] setValues:&swap forParameter:NSOpenGLCPSwapInterval];
  // RS_GL_MTENGINE=1 (not in the original): Apple's multithreaded GL engine, which moves the
  // driver's work for this context to a thread of its own.
  const char *mt = getenv("RS_GL_MTENGINE");
  if (mt && *mt && atoi(mt) != 0) {
    CGLError err = CGLEnable((CGLContextObj)[openGLContext CGLContextObj], kCGLCEMPEngine);
    NSLog(@"multithreaded GL engine: %s", err == kCGLNoError ? "on" : CGLErrorString(err));
  }
  [self setupDisplayLink];
  [[NSNotificationCenter defaultCenter] addObserver:self
                                           selector:@selector(reshape)
                                               name:NSViewGlobalFrameDidChangeNotification
                                             object:self];
  // 0x43 = MouseEnteredAndExited | MouseMoved | ActiveInActiveApp
  trackingArea = [[NSTrackingArea alloc]
      initWithRect:frame
           options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveInActiveApp
             owner:self
          userInfo:nil];
  [self addTrackingArea:trackingArea];
  sleepDisableSuccess = IOPMAssertionCreateWithName(
      kIOPMAssertionTypeNoDisplaySleep, kIOPMAssertionLevelOn,
      CFSTR("Rocksmith 2014 is preventing your Mac from sleeping."), &sleepAssertionID);
  rsp_g_gl_context = openGLContext;
  const rsp_engine_hooks *h = rsp_hooks();
  if (h->gl_context) h->gl_context(h->ctx, openGLContext);
  // _window is still nil when the nib makes the view, so this is a no-op there.
  [[self window] setAspectRatio:NSMakeSize(16.0, 9.0)];
  return self;
}

// The rest of initWithFrame:shareContext: on Metal: the same steps, with a CAMetalLayer and an rs_gfx
// context in place of the pixel format and the NSOpenGLContext.
- (void)rsp_initMetal {
  GLint swap = rsp_fps() ? 0 : 1;
  rsp_g_mtl = rsp_mtl_attach(self, swap);
  rsp_mtl_make_current(rsp_g_mtl);
  if (getenv("RS_GL_MTENGINE")) NSLog(@"RS_GL_MTENGINE: OpenGL only, ignored on Metal");
  [self setupDisplayLink];
  [[NSNotificationCenter defaultCenter] addObserver:self
                                           selector:@selector(reshape)
                                               name:NSViewFrameDidChangeNotification
                                             object:self];
  trackingArea = [[NSTrackingArea alloc]
      initWithRect:[self frame]
           options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveInActiveApp
             owner:self
          userInfo:nil];
  [self addTrackingArea:trackingArea];
  sleepDisableSuccess = IOPMAssertionCreateWithName(
      kIOPMAssertionTypeNoDisplaySleep, kIOPMAssertionLevelOn,
      CFSTR("Rocksmith 2014 is preventing your Mac from sleeping."), &sleepAssertionID);
  // The game's g_glContext (0x1018e7488) is read once, by GRGLRenderer::Initialize, which copies it
  // to a renderer global (0x101920b48) that nothing reads; the game's own CGL calls are all in the
  // shell. So on Metal the game gets nil, and rsp_g_gl_context is nil. Code that needs a
  // CGLContextObj (CGLLockContext etc.) gets libRSOpenGL's token from CGLGetCurrentContext() or
  // rsp_mtl_cgl().
  rsp_g_gl_context = nil;
  const rsp_engine_hooks *h = rsp_hooks();
  if (h->gl_context) h->gl_context(h->ctx, NULL);
  [[self window] setAspectRatio:NSMakeSize(16.0, 9.0)];
}

// Not in the original: on Metal, follow the window's display and backing scale.
- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  if (!rsp_g_mtl) return;
  [[NSNotificationCenter defaultCenter] removeObserver:self name:NSWindowDidChangeScreenNotification object:nil];
  if ([self window])
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(rsp_screenChanged:)
                                                 name:NSWindowDidChangeScreenNotification
                                               object:[self window]];
  [self rsp_screenChanged:nil];
}
- (void)rsp_screenChanged:(NSNotification *)n {
  if (displayLink) CVDisplayLinkSetCurrentCGDisplay(displayLink, rsp_mtl_display(self));
  rsp_mtl_view_resized(rsp_g_mtl, self);
  [self rsp_renderScaleChanged];
}
- (void)viewDidChangeBackingProperties {
  [super viewDidChangeBackingProperties];
  if (rsp_g_mtl) {
    rsp_mtl_view_resized(rsp_g_mtl, self);
    [self rsp_renderScaleChanged];
  }
}
// RS_METAL_RETINA=1 or RS_METAL_SCALE: the engine renders at the drawable's pixel size. A new backing scale (the
// window moved to another screen) re-sends the current resolution, converted (rsp_set_display_mode).
- (void)rsp_renderScaleChanged {
  double s = rsp_mtl_scale(rsp_g_mtl);
  if (s == rsp_render_scale() || atomic_load(&rsp_quitting)) return;
  // A mode change already waiting for the frame thread (goFullScreen / goWindow / an adopted window
  // size, all in points) is converted at the new scale when it is applied: keep it. The engine's
  // current resolution would be the stale one (the screen change comes with a new window size).
  BOOL pending = controller && rsp_mode_pending(controller);
  int w = rsp_screen_width(), h = rsp_screen_height();  // points, at the old scale
  rsp_set_render_scale(s);
  if (pending) {
    w = controller->CurrentSetting_Width;
    h = controller->CurrentSetting_Height;
  }
  fprintf(stderr, "[rsp] render scale %g: engine %dx%d for %dx%d points\n", s, (int)lround(w * s),
          (int)lround(h * s), w, h);
  if (controller && !pending && w > 0 && h > 0) {
    rsp_mode_request(controller, rsp_is_fullscreen(), w, h);
  }
}

- (id)initWithFrame:(NSRect)frame {  // 0x100184700
  return [self initWithFrame:frame shareContext:nil];
}

- (void)lockFocus {  // 0x100184740
  [super lockFocus];
  if ([[self openGLContext] view] != self) [[self openGLContext] setView:self];
}

- (void)reshape {  // 0x1001847c0
  if (rsp_g_mtl) {
    rsp_mtl_lock(rsp_g_mtl);
    rsp_mtl_view_resized(rsp_g_mtl, self);
    [self removeTrackingArea:trackingArea];
    [trackingArea release];
    trackingArea = [[NSTrackingArea alloc]
        initWithRect:[self frame]
             options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveInActiveApp
               owner:self
            userInfo:nil];
    [self addTrackingArea:trackingArea];
    rsp_mtl_unlock(rsp_g_mtl);
    return;
  }
  CGLContextObj cgl = (CGLContextObj)[[self openGLContext] CGLContextObj];
  CGLLockContext(cgl);
  [[self openGLContext] update];
  [self removeTrackingArea:trackingArea];
  [trackingArea release];
  trackingArea = [[NSTrackingArea alloc]
      initWithRect:[self frame]
           options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveInActiveApp
             owner:self
          userInfo:nil];
  [self addTrackingArea:trackingArea];
  CGLUnlockContext((CGLContextObj)[[self openGLContext] CGLContextObj]);
}

- (void)drawRect:(NSRect)r {  // 0x1001848f0
  if (atomic_load(&rsp_boot_deferred)) return;  // not in the original: no engine yet (safe load)
  if (!CVDisplayLinkIsRunning(displayLink)) [self drawView];
}

- (void)drawView {  // 0x100184930
  if (rsp_g_mtl) {
    [self rsp_drawViewMetal];
    return;
  }
  CGLContextObj cgl = (CGLContextObj)[[self openGLContext] CGLContextObj];
  CGLLockContext(cgl);
  uint64_t ft0 = rsp_ft_mark_fn() ? mach_absolute_time() : 0;
  [[self openGLContext] makeCurrentContext];
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);  // 0x4500
  [controller updateScreenSize];
  done = (BOOL)rsp_game_frame();
  if (ft0) rsp_ft_mark_fn()('G', ft0, mach_absolute_time(), 0, 0);
  // Not in the original: the mods' overlays (rs_overlay.h), on the frame about to be shown.
  if (!done && rsp_overlay_active()) {
    // the GL surface is point-sized unless the view asks for the best resolution
    NSSize px = [self wantsBestResolutionOpenGLSurface] ? [self convertRectToBacking:[self bounds]].size
                                                        : [self bounds].size;
    rsp_overlay_run((int)px.width, (int)px.height);
  }
  [[self openGLContext] flushBuffer];
  CGLUnlockContext((CGLContextObj)[[self openGLContext] CGLContextObj]);
  if (done) [self dealloc];  // the original's exit path (ends in _Exit(0))
}

// drawView on Metal: the same frame, through rs_gfx.
- (void)rsp_drawViewMetal {
  rsp_mtl *m = rsp_g_mtl;
  uint64_t d0 = rsp_ft_mark_fn() ? mach_absolute_time() : 0;
  rsp_mtl_lock(m);
  uint64_t ft0 = d0 ? mach_absolute_time() : 0;
  rsp_mtl_make_current(m);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  [controller updateScreenSize];
  done = (BOOL)rsp_game_frame();
  if (ft0) rsp_ft_mark_fn()('G', ft0, mach_absolute_time(), 0, 0);
  if (!done && rsp_overlay_active()) {
    int w, h;
    rsp_mtl_size(m, &w, &h);  // the drawable: points, or pixels with RS_METAL_RETINA=1, at RS_METAL_SCALE
    rsp_overlay_run(w, h);
  }
  uint64_t f0 = d0 ? mach_absolute_time() : 0;
  rsp_mtl_present(m);
  if (f0) rsp_ft_mark_fn()('F', f0, mach_absolute_time(), 0, 0);
  rsp_mtl_unlock(m);
  if (d0) rsp_ft_mark_fn()('D', d0, mach_absolute_time(), 0, 0);
  // The game chose to quit: the session ended well for Metal, whatever its shutdown does next (a crash
  // or a hang in the game's own teardown is not Metal's).
  if (done) rsp_metal_session_end();
  if (done) [self dealloc];
}

- (BOOL)acceptsFirstResponder {  // 0x100184a30
  return !done;
}
- (BOOL)becomeFirstResponder {  // 0x100184a50
  if (done) return NO;
  rsp_set_focus(1);
  return YES;
}
- (BOOL)resignFirstResponder {  // 0x100184a80
  if (done) return NO;
  rsp_set_focus(0);
  return YES;
}

- (void)flagsChanged:(NSEvent *)e {  // 0x100184ab0
  if (!controller) return;
  [controller flagsChanged:e];
  if (rsp_flags_changed_forwards([e modifierFlags])) rsp_post_input(RSP_EV_KEYDOWN, [e keyCode], 0);
}

// Apple's keyboards have a few keys with codes from 0x80 up (Spotlight 0x81, brightness 0x90 and 0x91). The game has no
// use for them, and there they are the controller buttons mods press (rc_button.h)
static BOOL no_game_key(NSEvent *e) { return [e keyCode] >= 0x80; }

- (void)keyDown:(NSEvent *)e {  // 0x100184b20
  if (!controller) return;
  lastInputTime = [controller renderTime];
  [controller keyDown:e];
  if (no_game_key(e)) return;
  // (a dead key has no characters; the original's unchecked read ends the game with an exception)
  NSString *chars = [e characters];
  unichar ch = [chars length] ? [chars characterAtIndex:0] : 0;
  NSUInteger flags = [e modifierFlags];
  rsp_post_input(RSP_EV_KEYDOWN, [e keyCode], (int)rsp_pack_keydown_char(ch, flags));
}

- (void)keyUp:(NSEvent *)e {  // 0x100184be0
  if (!controller) return;
  lastInputTime = [controller renderTime];
  [controller keyUp:e];
  if (no_game_key(e)) return;
  NSString *chars = [e characters];
  unichar ch = [chars length] ? [chars characterAtIndex:0] : 0;
  rsp_post_input(RSP_EV_KEYUP, [e keyCode], ch);
}

// Arrow-key action messages: swallowed (no beep).
- (void)moveUp:(id)s {  // 0x100184c80
}
- (void)moveDown:(id)s {  // 0x100184c90
}
- (void)moveLeft:(id)s {  // 0x100184ca0
}
- (void)moveRight:(id)s {  // 0x100184cb0
}

- (void)rsp_button:(NSEvent *)e type:(int)type button:(int)button down:(BOOL)down {
  if (!controller) return;
  lastInputTime = [controller renderTime];
  if (displayLink && CVDisplayLinkIsRunning(displayLink)) {
    // The original forwards right-button events as mouseDown:/mouseUp: too.
    if (down) [controller mouseDown:e];
    else [controller mouseUp:e];
  }
  rsp_post_input(type, button, 0);
}
- (void)mouseDown:(NSEvent *)e {  // 0x100184cc0
  [self rsp_button:e type:RSP_EV_MOUSEDOWN button:0 down:YES];
}
- (void)mouseUp:(NSEvent *)e {  // 0x100184d50
  [self rsp_button:e type:RSP_EV_MOUSEUP button:0 down:NO];
}
- (void)rightMouseDown:(NSEvent *)e {  // 0x100184de0
  [self rsp_button:e type:RSP_EV_MOUSEDOWN button:1 down:YES];
}
- (void)rightMouseUp:(NSEvent *)e {  // 0x100184e70
  [self rsp_button:e type:RSP_EV_MOUSEUP button:1 down:NO];
}

- (void)mouseMoved:(NSEvent *)e {  // 0x100184f00
  if (!controller) return;
  lastInputTime = [controller renderTime];
  if (displayLink && CVDisplayLinkIsRunning(displayLink)) [controller mouseMoved:e];
}
- (void)mouseDragged:(NSEvent *)e {  // 0x100184f80
  [self mouseMoved:e];
}
- (void)mouseEntered:(NSEvent *)e {  // 0x100184fa0
  if (!controller) return;
  lastInputTime = [controller renderTime];
  cursorInWindow = YES;
  [[self window] setAcceptsMouseMovedEvents:YES];
}
- (void)mouseExited:(NSEvent *)e {  // 0x100185010
  if (!controller) return;
  lastInputTime = [controller renderTime];
  cursorInWindow = NO;
  [[self window] setAcceptsMouseMovedEvents:NO];
}
- (void)scrollWheel:(NSEvent *)e {  // 0x100185080
  if (!controller) return;
  lastInputTime = [controller renderTime];
  if ([e hasPreciseScrollingDeltas]) {
    // Not in the original: take the trackpad's movement from scrollingDeltaY,
    // as Learn & Play's host does, in whole steps (rsp_scroll_steps). A new
    // gesture starts clean: momentum cut short leaves nothing for the next one.
    if ([e phase] == NSEventPhaseBegan) rsp_scroll_accum = 0;
    int a = 0;
    int steps = rsp_scroll_steps([e scrollingDeltaY], &rsp_scroll_accum, &a);
    for (int i = 0; i < steps; i++) rsp_scroll_step(a);
    return;
  }
  int a;
  if (rsp_scroll_event([e deltaY], &a)) rsp_scroll_step(a);
}

- (void)startAnimation {  // 0x100185110
  if (displayLink && !CVDisplayLinkIsRunning(displayLink)) {
    CVDisplayLinkStart(displayLink);
    if (isFullScreen) [[self window] setAcceptsMouseMovedEvents:YES];
  }
}
- (void)stopAnimation {  // 0x100185180
  if (displayLink && CVDisplayLinkIsRunning(displayLink)) {
    CVDisplayLinkStop(displayLink);
    rsp_render_thread_sync();
    if (isFullScreen) [[self window] setAcceptsMouseMovedEvents:YES];  // sic: YES
  }
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc {  // 0x1001851f0
  if (controller) {
    MainController *c = controller;
    controller = nil;
    [c dealloc];
  }
  if (sleepDisableSuccess == kIOReturnSuccess)
    sleepDisableSuccess = IOPMAssertionRelease(sleepAssertionID);
  CVDisplayLinkRef link = displayLink;
  displayLink = NULL;
  CVDisplayLinkStop(link);
  rsp_render_thread_sync();
  CVDisplayLinkRelease(link);
  [[NSNotificationCenter defaultCenter] removeObserver:self
                                                  name:NSViewGlobalFrameDidChangeNotification
                                                object:self];
  if (rsp_g_mtl) [[NSNotificationCenter defaultCenter] removeObserver:self];
  rsp_exit(0);  // _Exit(0): the process ends here, [super dealloc] never runs
}
#pragma clang diagnostic pop
@end

// ===========================================================================
@implementation MainController

- (void)goFullScreen {  // 0x1001852a0
  isInFullScreenMode = YES;
  NSWindow *w = [openGLView window];
  windowStyleMask = [w styleMask];
  windowOrigin = w ? [w frame].origin : NSZeroPoint;
  windowLevel = [w level];
  NSScreen *on = rsp_window_screen(w);  // before the style change moves the frame
  NSRect sf = on ? [on frame] : NSZeroRect;
  NSSize screen = sf.size;
  [w setStyleMask:NSWindowStyleMaskBorderless];
  [w setLevel:CGWindowLevelForKey(kCGMainMenuWindowLevelKey) + 1];
  [w setOpaque:YES];
  [w setHidesOnDeactivate:YES];
  [w setContentView:openGLView];
  [w setContentSize:screen];
  [w setFrameOrigin:sf.origin];
  [openGLView setFrame:NSMakeRect(0, 0, screen.width, screen.height)];
  [openGLView setNeedsDisplay:YES];
  [w makeKeyAndOrderFront:openGLView];
  [w makeFirstResponder:openGLView];
  rsp_mode_request(self, YES, (int)screen.width, (int)screen.height);
}

- (void)goWindow {  // 0x1001855a0
  isInFullScreenMode = NO;
  NSWindow *w = [openGLView window];
  [w setStyleMask:windowStyleMask];
  // windowOrigin is only saved by goFullScreen: before that it is (0,0).
  [w setFrameOrigin:windowOrigin];
  [w setLevel:windowLevel];
  [w setContentSize:NSMakeSize(1280.0, 720.0)];
  [openGLView setFrame:NSMakeRect(0, 0, 1280.0, 720.0)];
  rsp_window_shape(w, NSMakeSize(1280.0, 720.0));
  NSRect b = openGLView ? [openGLView bounds] : NSZeroRect;
  rsp_mode_request(self, NO, (int)b.size.width, (int)b.size.height);
}

- (void)awakeFromNib {  // 0x100185760
  CurrentSetting_NeedsUpdate = NO;
  CurrentSetting_FullScreen = YES;
  CurrentSetting_Width = 0;
  CurrentSetting_Height = 0;
  numSwapBuffers = 1;
  rsp_g_main_controller = self;
  NSString *appDir = [[[NSBundle mainBundle] bundlePath] stringByDeletingLastPathComponent];
  NSString *cwd = [[NSFileManager defaultManager] currentDirectoryPath];
  if (rsp_g_mtl && rsp_mtl_safe_load([appDir UTF8String])) {
    // Not in the original: the rest of this method after rs_gfx_prepare (see rsp_boot_deferred).
    atomic_store(&rsp_boot_deferred, 1);
    rsp_mtl_hold_black(rsp_g_mtl);
    // The block retains self, appDir and cwd. A progress line shows after half a second.
    rsp_mtl_prepare_async(rsp_g_mtl, RSP_SAFE_LOAD_MAX_SECONDS, 0.5, ^(int rc) {
      (void)rc;
      atomic_store(&rsp_boot_deferred, 0);
      [self rsp_bootAppDir:appDir cwd:cwd];
      // The app became active while the engine did not exist yet: tell the booted engine.
      if (rsp_focused()) rsp_set_focus(1);
    });
    return;
  }
  [self rsp_bootAppDir:appDir cwd:cwd];
}

// The second half of awakeFromNib (0x100185760), from the bootstrap on.
- (void)rsp_bootAppDir:(NSString *)appDir cwd:(NSString *)cwd {
  rsp_boot boot = {[appDir UTF8String], [cwd UTF8String], 0, NULL};
  rsp_game_bootstrap(&boot);
  [openGLView setMainController:self];
  [[openGLView window] setShowsResizeIndicator:YES];
  int ax, ay;
  rsp_aspect_from_width(rsp_screen_width(), &ax, &ay);
  (void)rsp_screen_height();  // read and ignored, as in the original
  rsp_window_shape([openGLView window], NSMakeSize(ax, ay));
  [openGLView startAnimation];
  isAnimating = YES;
  renderTimer = [NSTimer timerWithTimeInterval:0.1
                                        target:self
                                      selector:@selector(customEventTimer:)
                                      userInfo:nil
                                       repeats:YES];
  [[NSRunLoop currentRunLoop] addTimer:renderTimer forMode:NSDefaultRunLoopMode];
}


// Not as the original: no [super dealloc], the object stays. The main run loop still has renderTimer, whose
// target this is, and a timer can only be invalidated on its own thread, while this runs on the frame thread.
// The process goes on until rsp_exit at the end of OpenGLView's dealloc (the display link stops, the Metal
// cache is written: up to 2 s), and a timer that fired in that time retained a freed object (a crash in
// objc_retain, before customEventTimer: could look at rsp_quitting). The same for a customEventTimer: or
// mouseMoved: the main thread was already in; one that starts after it returns at once (rsp_quitting). The
// process ends there, so the memory is not missed.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc {  // 0x100185950
  atomic_store(&rsp_quitting, 1);
  rsp_game_shutdown();
}
#pragma clang diagnostic pop

- (double)renderTime {  // 0x100185990
  return renderTime;
}
- (void)setRenderTime:(double)t {  // 0x1001859b0
  renderTime = t;
}
- (void)startAnimation {  // 0x1001859d0
  if (!isAnimating) {
    [openGLView startAnimation];
    isAnimating = YES;
  }
}
- (void)stopAnimation {  // 0x100185a10
  if (isAnimating) {
    [openGLView stopAnimation];
    isAnimating = NO;
  }
}
- (void)toggleAnimation {  // 0x100185a50
  if (isAnimating) [self stopAnimation];
  else [self startAnimation];
}

- (void)keyDown:(NSEvent *)e {  // 0x100185a80
  NSString *chars = [e charactersIgnoringModifiers];
  unichar ch = [chars length] ? [chars characterAtIndex:0] : 0;
  if (rsp_is_fullscreen_toggle(ch, [e modifierFlags])) {
    BOOL was = CurrentSetting_FullScreen;
    CurrentSetting_FullScreen = !was;
    rsp_set_display_mode(was != 1, CurrentSetting_Width, CurrentSetting_Height);
  }
}
- (void)keyUp:(NSEvent *)e {  // 0x100185b30
}

- (void)mouseMoved:(NSEvent *)e {  // 0x100185b40
  // (not in the original: once dealloc has begun the quit, openGLView may be going away, and the game takes no input)
  if (atomic_load(&rsp_quitting)) return;
  NSPoint p = [openGLView convertPoint:[e locationInWindow] fromView:nil];
  // points -> engine pixels (not in the original: the render scale is 1 unless RS_METAL_RETINA or RS_METAL_SCALE)
  rsp_post_input(RSP_EV_MOUSEMOVE, rsp_mouse_engine_coord(p.x), rsp_mouse_engine_coord(p.y));
}

- (void)customEventTimer:(NSTimer *)t {  // 0x100185bd0
  if (atomic_load(&rsp_quitting)) return;
  // 1. follow the engine's window mode
  int sw = rsp_timer_mode_switch(isInFullScreenMode, rsp_is_fullscreen());
  if (sw == RSP_TIMER_GO_FULLSCREEN) [self goFullScreen];
  else if (sw == RSP_TIMER_GO_WINDOW) [self goWindow];
  NSWindow *w = [openGLView window];
  if (rsp_is_fullscreen()) {
    // 2. full screen: keep the window the size of its screen (not the main screen, as the original did: with
    // another app's window key on another display, that is the other display's size)
    NSScreen *on = w ? [w screen] : nil;
    NSSize s = on ? [on frame].size : NSZeroSize;
    NSSize f = w ? [w frame].size : NSZeroSize;
    if (on && rsp_timer_fullscreen_refit(s.width, s.height, f.width, f.height)) [self goFullScreen];
  } else {
    // 3. windowed: a resized window becomes the engine resolution
    NSRect fr = w ? [w frame] : NSZeroRect;
    NSRect c = w ? [w contentRectForFrameRect:fr] : NSZeroRect;
    // Not in the original: whole points. The app is high-resolution capable, so on a 2x screen a
    // window can be resized to half points (1279.5), which no int engine size equals: without this
    // the window would be re-adopted, and the engine resolution re-set, every 0.1 s. (int) below
    // truncated anyway; at scale 1 sizes are whole and this changes nothing.
    c.size = NSMakeSize(floor(c.size.width), floor(c.size.height));
    if (rsp_timer_window_adopt(c.size.width, c.size.height, rsp_screen_width(), rsp_screen_height())) {
      [w setContentView:openGLView];
      [w setContentSize:c.size];
      [openGLView setFrame:NSMakeRect(0, 0, c.size.width, c.size.height)];
      [openGLView setNeedsDisplay:YES];
      [w makeFirstResponder:openGLView];
      [w makeKeyAndOrderFront:openGLView];
      rsp_mode_request(self, NO, (int)c.size.width, (int)c.size.height);
    }
  }
  // 4. swap interval
  int ns = rsp_timer_swap(rsp_no_vsync() || rsp_fps(), numSwapBuffers);
  if (ns >= 0) {
    numSwapBuffers = ns;
    GLint v = numSwapBuffers;
    if (rsp_g_mtl) rsp_mtl_set_swap_interval(rsp_g_mtl, v);
    else [[openGLView openGLContext] setValues:&v forParameter:NSOpenGLCPSwapInterval];
  }
}

// Display-link thread, from drawView, under the CGL lock.
- (void)updateScreenSize {  // 0x100185fc0
  if (rsp_mode_pending(self)) {
    rsp_set_display_mode(CurrentSetting_FullScreen, CurrentSetting_Width, CurrentSetting_Height);
    __atomic_store_n(&CurrentSetting_NeedsUpdate, NO, __ATOMIC_RELAXED);
  }
}

- (void)clientMessageBox {  // 0x100186010: "Steam is not running" (unused offline)
  [[openGLView window] setIsVisible:NO];
  NSAlert *a = [[[NSAlert alloc] init] autorelease];
  NSString *lang = [[NSLocale currentLocale] languageCode];
  NSString *msg = @"Start Steam om de game op te starten.";  // falls through to Dutch
  if ([lang caseInsensitiveCompare:@"fr"] == NSOrderedSame)
    msg = @"Vérifie que Steam est en cours d'exécution pour lancer le jeu";
  else if ([lang caseInsensitiveCompare:@"es"] == NSOrderedSame)
    msg = @"Asegúrate de estar ejecutando Steam para abrir el juego.";
  else if ([lang caseInsensitiveCompare:@"de"] == NSOrderedSame)
    msg = @"Bitte achte darauf, dass Steam läuft, um das Spiel starten zu können.";
  else if ([lang caseInsensitiveCompare:@"it"] == NSOrderedSame)
    msg = @"Assicurati che Steam sia in funzione per avviare il gioco";
  else if ([lang caseInsensitiveCompare:@"jp"] == NSOrderedSame)
    msg = @"Steamがゲーム起動のために動作中"
          @"であることを確認してください";
  else if ([lang caseInsensitiveCompare:@"nl"] != NSOrderedSame)
    msg = @"Please make sure Steam is running to launch the game";
  [a setMessageText:msg];
  [a runModal];
  rsp_request_quit();
}
@end

// ===========================================================================
@implementation MessageBox
- (void)ShowAlert:(const char *)message withDescription:(const char *)description {  // 0x10112e610
  NSString *m = [NSString stringWithUTF8String:message];
  NSString *d = [NSString stringWithUTF8String:description];
  NSAlert *a = [[[NSAlert alloc] init] autorelease];
  [a addButtonWithTitle:@"OK"];
  [a setMessageText:m];
  [a setInformativeText:d];
  [a setAlertStyle:NSAlertStyleWarning];  // 0
  [a runModal];
}
@end

// ===========================================================================
int rsp_clipboard_text(char *buf, size_t size) {  // 0x1001861d0
  NSString *s = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
  const char *u = [s UTF8String];
  if (!u) return -1;
  size_t n = strlen(u);
  if (size) {
    size_t k = n < size ? n : size - 1;
    memcpy(buf, u, k);
    buf[k] = 0;
  }
  return (int)n;
}

void rsp_shell_load(rsp_shell *out) {
  // The branding (RS_REARMED=0 keeps the game's own) in the window title and the menu below.
  const char *rearmed_env = getenv("RS_REARMED");
  int branded = !(rearmed_env && !strcmp(rearmed_env, "0"));
  NSString *appName = branded ? @"RS Re-ARMed" : @"Rocksmith 2014";
  // MainMenu.nib: NSWindowTemplate {{320, 229}, {1280, 720}}, style 15,
  // buffered, "Rocksmith 2014", min size {800, 622}, content min {800, 600};
  // content view OpenGLView {1280, 720}; connections AppDelegate.delegate/window,
  // MainController.openGLView; main menu "Quit Rocksmith 2014" (Cmd+Q, terminate:).
  NSWindow *w = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(320, 229, 1280, 720)
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                          NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered
                    defer:NO];
  [w setTitle:branded ? @"Rocksmith 2014 Re-ARMed " RSP_VERSION : @"Rocksmith 2014"];
  [w setMinSize:NSMakeSize(800, 622)];
  [w setContentMinSize:NSMakeSize(800, 600)];
  [w setReleasedWhenClosed:NO];
  OpenGLView *v = [[OpenGLView alloc] initWithFrame:NSMakeRect(0, 0, 1280, 720)];
  [v setAutoresizingMask:NSViewMaxXMargin | NSViewMinYMargin];  // NSvFlags 0x10c
  [w setContentView:v];

  AppDelegate *d = [[AppDelegate alloc] init];
  [d setWindow:w];
  [NSApp setDelegate:d];

  MainController *mc = [[MainController alloc] init];
  mc->openGLView = v;

  NSMenu *bar = [[NSMenu alloc] initWithTitle:@"AMainMenu"];
  // The menu's name, with the window title above.
  NSMenuItem *appItem = [[NSMenuItem alloc] initWithTitle:appName action:NULL keyEquivalent:@""];
  NSMenu *appMenu = [[NSMenu alloc] initWithTitle:appName];
  [appMenu addItemWithTitle:[@"Quit " stringByAppendingString:appName] action:@selector(terminate:) keyEquivalent:@"q"];
  [appItem setSubmenu:appMenu];
  [bar addItem:appItem];
  [NSApp setMainMenu:bar];

  [mc awakeFromNib];
  [w makeKeyAndOrderFront:nil];  // NSVisibleWindows

  if (out) {
    out->window = w;
    out->view = v;
    out->controller = mc;
    out->delegate = d;
  }
}

int rsp_shell_main(int argc, const char **argv) {  // 0x100177ff0
  (void)argc;
  (void)argv;
  @autoreleasepool {
    // Gestalt sys1/sys2/sys3: anything before 10.7.0 gets a localized "not
    // compatible" alert and then runs anyway (the original does not return).
    NSOperatingSystemVersion v = [[NSProcessInfo processInfo] operatingSystemVersion];
    if (v.majorVersion == 10 && v.minorVersion < 7) {
      CFUserNotificationDisplayAlert(0, kCFUserNotificationStopAlertLevel, NULL, NULL, NULL,
                                     CFSTR("Error"),
                                     CFSTR("Rocksmith is not compatible with your version of OS X."),
                                     NULL, NULL, NULL, NULL);
    }
    [NSApplication sharedApplication];
    rsp_shell_load(NULL);
    [NSApp run];
  }
  return 0;
}
