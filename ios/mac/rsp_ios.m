// The Mac edition's face of the iOS app (ios/app/rs_ios.h; experimental): the part of shims/platform/src/rsp_shell.m
// that is AppKit's, on UIKit, as a twin of it; what needs no UIKit is shared with it (rsp_engine.c, rsp_logic.c)
// or beside it (rsp_frame.c: the frame and its pacing). rcapp_main (tools/ws7/recomp/app/rc_main.c) loads the game on
// a thread with the Mac app's main stack (256 MB), and its rsp_shell_main is here: the boot (-[MainController
// awakeFromNib]'s rsp_game_bootstrap, with the safe load before it), the engine's resolution at the screen's shape, then
// the frames on the render thread, which a CADisplayLink paces as the Mac's CVDisplayLink does. The input goes to the
// engine as the Mac shell's NSEvents do (rsp_post_input): the Mac's key codes, and the view's points, origin bottom left.
//
// The app's Documents folder is what ~/Library/Application Support/RS Re-ARMed is on the Mac (RS_NATIVE_HOME): the
// game's copy in game/ (the game's root, as the folder holding the Mac's .app), steam/, settings.env, options.env,
// logs/last-run.log and logs/netguard.log; rsp_ios_launch.c does there what the Mac's launcher does before the game.
//
// So far it is built with the stub engine only (no game: tools/ws7/recomp/app/build.sh --stub's, ios/build_mac.sh),
// whose frames show what the input does: the pointer is a white square, a button down turns the picture green, a key
// red for a moment, the wheel moves a white line, and TAB (0x30, on the key bar) puts up a MessageBox from inside the
// engine's delivery of the key, as a game's own can come.
// The GL calls are libRSOpenGL's (OpenGL/gl.h is the macOS SDK's: ios/build_common.sh), not OpenGLES's, which UIKit
// brings. Its module sees only a -D (ios/project.yml, ios/check.sh), which this is the same as.
#define GLES_SILENCE_DEPRECATION 1
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

// UIKit can bring OpenGLES's gltypes.h, whose guard is OpenGL's (and which has no GLdouble): the same types again
#undef __gltypes_h_
#include <OpenGL/gl.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rs_ios.h"
#include "rsp_fps.h"
#include "rsp_platform.h"
#include "rsp_present.h"
#include "rsp_scale.h"

int rcapp_main(int argc, char **argv, char **envp, char **apple);  // rc_main.c
void rsp_ios_launch(const char *home, int game_run);                // rsp_ios_launch.c
extern char **environ;

const char rs_ios_tag[] = "rs";
const char rs_ios_name[] = "RS Re-ARMed";
const struct rs_ios_key_def rs_ios_search = {"/", 0x2C, '/'};  // / opens the song search

static UIView *g_game;  // the game's part of rs_ios_view: without the side margins of the Dynamic Island or the notch
static rsp_mtl *g_mtl;
static CADisplayLink *g_link;
static char g_home[1024];  // Documents
enum { RSP_SAFE_LOAD_MAX_SECONDS = 600 };  // as rsp_shell.m's

// --- the view ------------------------------------------------------------------------------------
@interface RSPTicker : NSObject
@end
@implementation RSPTicker
- (void)tick:(CADisplayLink *)l {
  rsp_frame_tick();
}
@end

// settings.env and options.env before the game's libraries read them: linked into the app, the overrides' initializers
// run at its load and read their switches then (RS_AUDIO_LOG, RS_AUDIO_INPUT), where the Mac's launcher has set them
// before the game starts. This object is linked before those libraries, so its initializer runs first.
// rsp_ios_launch applies and logs both again.
void lp_settings_apply(const char *path);  // win-x86/app/lp_settings.c
void lp_options_apply(const char *path);
__attribute__((constructor)) static void settings_first(void) {
  char p[1200];
  snprintf(p, sizeof p, "%s/Documents/settings.env", getenv("HOME") ?: "/tmp");
  lp_settings_apply(p);
  snprintf(p, sizeof p, "%s/Documents/options.env", getenv("HOME") ?: "/tmp");
  lp_options_apply(p);
}

// The log from the start, the app's own lines (the microphone, the memory) too: logs/last-run.log, the last one's
// kept as previous-run.log, unless stderr is a terminal (the devicectl and simctl consoles, ios/deploy_mac.sh launch).
static void log_to_file(void) {
  snprintf(g_home, sizeof g_home, "%s/Documents", getenv("HOME") ?: "/tmp");
  setenv("RS_NATIVE_HOME", g_home, 1);
  char logs[1100], last[1200], prev[1200];
  snprintf(logs, sizeof logs, "%s/logs", g_home);
  mkdir(logs, 0755);
  if (isatty(2)) return;
  snprintf(last, sizeof last, "%s/last-run.log", logs);
  snprintf(prev, sizeof prev, "%s/previous-run.log", logs);
  rename(last, prev);
  if (freopen(last, "w", stderr)) setvbuf(stderr, 0, _IOLBF, 0);
}

void rs_ios_view_loaded(UIView *v) {
  log_to_file();
  g_game = [[UIView alloc] initWithFrame:v.bounds];
  g_game.userInteractionEnabled = NO;  // the touches are rs_ios_view's
  g_game.backgroundColor = UIColor.blackColor;
  [v insertSubview:g_game atIndex:0];  // under the key bar
  g_mtl = rsp_mtl_attach(g_game, rsp_fps() ? 0 : 1);
}

// The game's part of the screen (rs_ios_screen's), at the game's pixels per point (rs_ios_game_scale: 720 high, or
// RS_METAL_RETINA's screen pixels) as the view's contentScaleFactor, which rsp_present_metal.m makes the drawable's.
// Only when it changed: a resize takes the frame's lock, which a frame waiting on a message box holds.
void rs_ios_layout(UIView *v) {
  UIEdgeInsets in = v.window ? v.window.safeAreaInsets : UIEdgeInsetsZero;
  CGRect r = CGRectInset(v.bounds, fmax(in.left, in.right), 0);
  // 16:9 in the middle, black bars around it, unless RS_WINDOW_ANY_SHAPE=1 (rsp_shell.m's switch, on by default on
  // the Mac): the game's 3D view takes any shape, but its 2D layer is laid out 16:9 and stretched to the screen (the
  // title's logo measured on an iPad's 1.44:1: a quarter too tall), where a Mac's screen is 16:9 or 16:10.
  const char *e = getenv("RS_WINDOW_ANY_SHAPE");
  if (!(e && *e && strchr("1yYtT", e[0])))
    r = r.size.width * 9 > r.size.height * 16 ? CGRectInset(r, (r.size.width - r.size.height * 16 / 9) / 2, 0)
                                              : CGRectInset(r, 0, (r.size.height - r.size.width * 9 / 16) / 2);
  CGFloat backing = v.window.windowScene.screen.scale ?: UIScreen.mainScreen.scale;
  CGFloat k = r.size.height > 0 ? rs_ios_game_scale(backing, r.size.height) / rsp_metal_scale() : backing;
  if (CGRectEqualToRect(r, g_game.frame) && k == g_game.contentScaleFactor) return;
  g_game.frame = r;
  g_game.contentScaleFactor = k;
  if (g_mtl) rsp_mtl_view_resized(g_mtl, g_game);
}

// --- MessageBox (0x10112e610, the one class the game's own code reaches: rc_main.c's fix_objc) -------------------
@interface MessageBox : NSObject
- (void)ShowAlert:(const char *)message withDescription:(const char *)description;
@end
@implementation MessageBox
// The alert on the main thread, and the calling thread (the game's: in a frame, or the boot) waits for its OK; nothing
// on the main thread waits for that thread meanwhile (rsp_frame_outside: the background doesn't wait for the frame).
- (void)ShowAlert:(const char *)message withDescription:(const char *)description {
  NSString *m = @(message ?: ""), *d = @(description ?: "");
  fprintf(stderr, "[rsp] MessageBox: %s: %s\n", message ?: "", description ?: "");
  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  void (^show)(void) = ^{
    UIAlertController *a = [UIAlertController alertControllerWithTitle:m
                                                               message:d
                                                        preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"OK"
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *x) { dispatch_semaphore_signal(done); }]];
    rs_ios_present(a);  // a refused presentation would leave the game waiting for good
  };
  if (NSThread.isMainThread) {
    show();
    return;
  }
  rsp_frame_outside(1);
  dispatch_async(dispatch_get_main_queue(), show);
  dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  rsp_frame_outside(0);
  fprintf(stderr, "[rsp] MessageBox: OK\n");
}
@end

// --- the stub engine's picture ----------------------------------------------------------------------
static atomic_int g_mx = -100, g_my = -100, g_down, g_wheel;
static atomic_long g_key_frame = -100;

static int stub_frame(void *user) {
  (void)user;
  long f = rsp_stub()->frames;
  int w = rsp_stub()->width, h = rsp_stub()->height;
  float key = f - atomic_load(&g_key_frame) < 15 ? 0.5f : 0.0f, down = atomic_load(&g_down) ? 0.4f : 0.0f;
  glClearColor(0.08f + key, 0.10f + down, 0.22f + 0.10f * sinf((float)f * 0.05f), 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_SCISSOR_TEST);
  glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
  int line = ((atomic_load(&g_wheel) * 24) % h + h) % h;
  glScissor(0, line, w, 4);
  glClear(GL_COLOR_BUFFER_BIT);
  glScissor(atomic_load(&g_mx) - 10, atomic_load(&g_my) - 10, 20, 20);
  glClear(GL_COLOR_BUFFER_BIT);
  glDisable(GL_SCISSOR_TEST);
  return 0;
}

static void stub_input(void *user, int code, int a, int b) {
  (void)user;
  (void)b;
  switch (code) {  // rsp_gfx_event_code: the RSP_EV_ type + 1
    case RSP_EV_KEYDOWN + 1:
      atomic_store(&g_key_frame, rsp_stub()->frames);
      // from inside the engine's delivery, which holds the input queue's lock meanwhile (rs_ios_key's post)
      if (a == 0x30) [[MessageBox new] ShowAlert:"MessageBox" withDescription:"The game's thread waits for this OK."];
      break;
    case RSP_EV_KEYUP + 1: atomic_store(&g_key_frame, rsp_stub()->frames); break;
    case RSP_EV_MOUSEMOVE + 1: atomic_store(&g_mx, a); atomic_store(&g_my, b); break;
    case RSP_EV_MOUSEUP + 1: atomic_store(&g_down, 0); break;
    case RSP_EV_MOUSEDOWN + 1: atomic_store(&g_down, 1); break;
    case RSP_EV_SCROLL + 1: atomic_fetch_add(&g_wheel, a ? 1 : -1); break;
  }
}

// --- the start -------------------------------------------------------------------------------------
// rc_main.c's shell, on rcapp_main's thread: -[MainController awakeFromNib] and -[OpenGLView startAnimation].
int rsp_shell_main(int argc, const char **argv) {
  (void)argc;
  (void)argv;
  if (rsp_hooks()->bootstrap == rsp_stub_hooks()->bootstrap) {
    rsp_stub()->frame_cb = stub_frame;
    rsp_stub()->input_cb = stub_input;
  }
  char game[1100];
  snprintf(game, sizeof game, "%s/game", g_home);
  mkdir(game, 0755);
  if (rsp_mtl_safe_load(game)) {  // the shaders known from earlier runs first (rsp_shell.m's rsp_boot_deferred)
    dispatch_semaphore_t ready = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_main_queue(), ^{
      rsp_mtl_hold_black(g_mtl);
      rsp_mtl_prepare_async(g_mtl, RSP_SAFE_LOAD_MAX_SECONDS, 0.5, ^(int rc) { dispatch_semaphore_signal(ready); });
    });
    dispatch_semaphore_wait(ready, DISPATCH_TIME_FOREVER);
  }
  rsp_boot boot = {game, game, 0, NULL};
  rsp_game_bootstrap(&boot);
  // The engine's resolution: the game's part of the screen, in its points at the drawable's pixels per point, full
  // screen, as -[MainController goFullScreen] asks on the Mac.
  __block int w, h;
  __block double scale;
  rs_ios_on_main(^{
    w = (int)g_game.bounds.size.width;
    h = (int)g_game.bounds.size.height;
    scale = rsp_mtl_scale(g_mtl);
  });
  rsp_set_render_scale(scale);
  rsp_set_display_mode(1, w, h);
  int dw, dh;
  rsp_mtl_size(g_mtl, &dw, &dh);
  fprintf(stderr, "[rsp] the game's screen: %dx%d points at %g pixels each, drawable %dx%d\n", w, h, scale, dw, dh);
  rsp_set_focus(1);
  if (rsp_hooks()->bootstrap != rsp_stub_hooks()->bootstrap) rs_ios_follow_menus();  // the stub has no menus
  if (rsp_frame_start(g_mtl)) return 1;
  dispatch_async(dispatch_get_main_queue(), ^{
    g_link = [CADisplayLink displayLinkWithTarget:[RSPTicker new] selector:@selector(tick:)];
    [g_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
  });
  return 0;
}

static int g_argc;
static char **g_argv;
static void *boot(void *arg) {
  (void)arg;
  pthread_setname_np("boot");
  static char *apple[] = {NULL};
  return (void *)(intptr_t)rcapp_main(g_argc, g_argv, environ, apple);
}

int rs_ios_start(int argc, char **argv) {
  // the launcher's work (rsp_ios_launch.c): the game's copy, the settings, the ini, the Steam layer, the guard
  int check = 0;
  for (int i = 1; i < argc; i++) check |= !strcmp(argv[i], "--init-only") || !strcmp(argv[i], "--bind-only");
  int game = !check && [NSBundle.mainBundle pathForResource:@"Rocksmith2014" ofType:@"x86_64"];  // not the stub's
  rsp_ios_launch(g_home, game);
  g_argc = argc;
  g_argv = argv;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256u << 20);  // the Mac app's main thread's (tools/ws7/recomp/app/build.sh)
  pthread_t t;
  int r = pthread_create(&t, &at, boot, NULL);
  pthread_attr_destroy(&at);
  if (r) {
    fprintf(stderr, "rs: no thread of 256 MB for the start: %s\n", strerror(r));
    return 1;
  }
  void *rc = NULL;
  pthread_join(t, &rc);
  // a check run (rc_main.c's --init-only, --bind-only: the game's engine never starts) ends the app with its answer
  for (int i = 1; i < argc; i++)
    if (!strcmp(argv[i], "--init-only") || !strcmp(argv[i], "--bind-only")) {
      fprintf(stderr, "rs: %s: %d\n", argv[i], (int)(intptr_t)rc);
      fflush(0);
      exit((int)(intptr_t)rc);
    }
  return (int)(intptr_t)rc;
}

// --- input: rsp_shell.m's OpenGLView and MainController ----------------------------------------------
// The engine's input queue is locked while the game takes its events (rsp_input_flush, as the original does), and a
// message box the game puts up from one of them waits for its OK on the main thread: the main thread mustn't wait for
// that lock. So the input goes to the engine from a queue of its own, in order, and the main thread never waits.
static void post(void (^b)(void)) {
  static dispatch_queue_t q;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    q = dispatch_queue_create("input", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL,
                                                                              QOS_CLASS_USER_INTERACTIVE, 0));
  });
  dispatch_async(q, b);
}

void rs_ios_mouse(UIView *v, CGPoint p) {  // -[MainController mouseMoved:]
  CGPoint q = [g_game convertPoint:p fromView:v];
  int x = rsp_mouse_engine_coord(q.x), y = rsp_mouse_engine_coord(g_game.bounds.size.height - q.y);
  post(^{ rsp_post_input(RSP_EV_MOUSEMOVE, x, y); });
}
void rs_ios_button(int button, int down) {
  post(^{ rsp_post_input(down ? RSP_EV_MOUSEDOWN : RSP_EV_MOUSEUP, button, 0); });
}
void rs_ios_wheel(int steps) {  // -[OpenGLView scrollWheel:]: an event a step
  post(^{
    for (int i = 0; i < abs(steps); i++) rsp_post_input(RSP_EV_SCROLL, steps > 0, 1);
  });
}

// keyDown:/keyUp:, and flagsChanged: for the modifiers, which UIKit gives as keys of their own
void rs_ios_key(int mac, int down, uint32_t ch) {
  static unsigned held;  // the modifier keys down, a bit each (the Mac's key code - 0x36)
  if (mac >= 0x36 && mac <= 0x3E) {
    held = down ? held | 1u << (mac - 0x36) : held & ~(1u << (mac - 0x36));
    uint64_t flags = held & (1u << 5 | 1u << 8) ? RSP_MOD_CONTROL : 0;  // 0x3B and 0x3E: Control
    if (rsp_flags_changed_forwards(flags)) post(^{ rsp_post_input(RSP_EV_KEYDOWN, mac, 0); });
    return;
  }
  uint64_t cmd = held & (1u << 0 | 1u << 1) ? RSP_MOD_COMMAND : 0;  // 0x36 and 0x37: Command
  int b = down ? (int)rsp_pack_keydown_char((uint16_t)ch, cmd) : (int)ch;
  post(^{ rsp_post_input(down ? RSP_EV_KEYDOWN : RSP_EV_KEYUP, mac, b); });
}

// applicationDidBecomeActive: / WillResignActive:, in order with the input (the focus lost is a UI event of the game's)
void rs_ios_focus(int active) {
  post(^{ rsp_set_focus(active); });
}
void rs_ios_release_all(void) {}  // the engine clears its keys itself when the focus goes (app_active)

// In the background iOS lets no GPU work run: the display link stops and the frame in flight ends first, then
// libRSOpenGL holds any other thread that would submit some (the game's loading threads) until the app is back.
void rs_gl_background(int on);  // shims/opengl/src/metal/mtl_context.m
void rs_ios_background(int on) {
  if (on) {
    g_link.paused = 1;
    rsp_frame_hold(1);
    rs_gl_background(1);
  } else {
    rs_gl_background(0);
    rsp_frame_hold(0);
    g_link.paused = 0;
  }
}

// The current menu's name ("LearnASong_Game", "MainMenu", ...) into out, "" with none; the game thread's, once a frame at
// most. Learn & Play's lp_current_menu (win-x86/shims/win32_overrides.c) at the Mac game's widths: the UI manager's
// current menu, its name an efd string (inline when its data pointer is its own buffer). The names from the runtime,
// as a mod looks them up (this file isn't built with the target's tables); none in the stub.
extern uint64_t rc_slide;            // rc.h
int64_t rc_off(const char *name);    // rc_hook.h
uint64_t rc_addr(const char *name);
int rs_ios_menu(char *out, int n) {
  static uint64_t mgr_at;
  static int64_t cur, name, size, inl;
  if (n > 0) out[0] = 0;
  if (!mgr_at) {
    uint64_t a = rc_addr("ui_manager");
    if (!a) return 0;
    cur = rc_off("ui_current_menu");
    name = rc_off("menu_name");
    size = rc_off("efd_str_size");
    inl = rc_off("efd_str_inline");
    mgr_at = rc_slide + a;
  }
  char *mgr = *(char **)mgr_at;
  char *m = mgr ? *(char **)(mgr + cur) : NULL;
  if (!m || n < 2) return 0;
  char *s = m + name;
  const char *p = *(char **)(s + inl) == s + size ? s : *(char **)s;
  if (!p) return 0;
  int i = 0;
  for (; i < n - 1 && p[i] >= 0x20 && p[i] < 0x7f; i++) out[i] = p[i];
  out[i] = 0;
  return i;
}
