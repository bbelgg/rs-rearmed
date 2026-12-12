// The frame and its pacing for a shell other than rsp_shell.m (not in the original; rsp_present.h): the Mac edition's
// iOS app (ios/mac/rsp_ios.m), which keeps only its UIKit part to itself (D7). What rsp_shell.m's render thread and
// -[OpenGLView rsp_drawViewMetal] do, without AppKit or CoreVideo: the shell's display link only signals a thread of
// ours, which runs the frame; ticks that pile up while one runs collapse into one frame. RS_FPS=N: a frame every 1/N s
// on that thread's own clock instead (rsp_fps.h). rsp_shell.m keeps its own copy of all this, the released one.
#include <OpenGL/gl.h>
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <unistd.h>

#include "rsp_fps.h"
#include "rsp_platform.h"
#include "rsp_present.h"
#include "rsp_renderer.h"

static rsp_mtl *g_m;
static dispatch_semaphore_t g_tick;
static pthread_mutex_t g_frame_mu = PTHREAD_MUTEX_INITIALIZER;  // held while a frame runs
static atomic_int g_held;     // rsp_frame_hold(1): no frame starts
static atomic_int g_outside;  // rsp_frame_outside(1): the frame in flight waits on the main thread (a message box)

// -[OpenGLView rsp_drawViewMetal], 0x100184930's Metal branch: 1 when the game chose to quit.
static int frame(void) {
  rsp_mtl_lock(g_m);
  rsp_mtl_make_current(g_m);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  int done = rsp_game_frame();
  if (!done && rsp_overlay_active()) {
    int w, h;
    rsp_mtl_size(g_m, &w, &h);
    rsp_overlay_run(w, h);
  }
  rsp_mtl_present(g_m);
  rsp_mtl_unlock(g_m);
  return done;
}

static void *render_thread(void *arg) {
  (void)arg;
  pthread_setname_np("render");
  pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
  uint64_t next = 0;
  for (;;) {
    if (rsp_fps()) rsp_fps_wait(&next, rsp_fps_ticks(1000000000ull / (uint64_t)rsp_fps()));
    else dispatch_semaphore_wait(g_tick, DISPATCH_TIME_FOREVER);
    while (dispatch_semaphore_wait(g_tick, DISPATCH_TIME_NOW) == 0) {
    }
    pthread_mutex_lock(&g_frame_mu);
    if (!atomic_load(&g_held) && frame()) {
      // the original's exit path ([OpenGLView dealloc] -> [MainController dealloc]): the session ended well for Metal
      rsp_metal_session_end();
      rsp_game_shutdown();
      rsp_exit(0);
    }
    pthread_mutex_unlock(&g_frame_mu);
  }
  return NULL;
}

int rsp_frame_start(rsp_mtl *m) {
  g_m = m;
  g_tick = dispatch_semaphore_create(0);
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 8 << 20);  // as rsp_shell.m's render thread
  pthread_t t;
  int r = pthread_create(&t, &at, render_thread, NULL);
  pthread_attr_destroy(&at);
  if (r) fprintf(stderr, "[rsp] render thread: pthread_create failed (%d): no frames\n", r);
  else pthread_detach(t);
  return r;
}

void rsp_frame_tick(void) {
  if (g_tick) dispatch_semaphore_signal(g_tick);
}

void rsp_frame_hold(int on) {
  atomic_store(&g_held, on != 0);
  if (!on) return;
  // the frame in flight ends before this returns, unless it waits on the caller's thread
  while (pthread_mutex_trylock(&g_frame_mu)) {
    if (atomic_load(&g_outside)) return;
    usleep(500);
  }
  pthread_mutex_unlock(&g_frame_mu);
}

void rsp_frame_outside(int on) { atomic_store(&g_outside, on != 0); }
