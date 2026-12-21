// lp_window_test's devices, for the window's context handed between threads (linux/lp/d3d9_ctx_egl.c): of the D3D9
// layer's device only what the hand-over reads (its lock and its context), taken and let go as d3d9_dev_lock and
// d3d9_dev_unlock do (d3d9_device.c). Apart from the test, as the layer's header and its OpenGL names don't go with
// gl_api.h's.
#include <stdlib.h>

#include "d3d9_internal.h"
#include "win32_shims.h"

d3d9_device *lpt_device(rs_gfx_context *ctx) {
  d3d9_device *d = calloc(1, sizeof *d);
  pthread_mutexattr_t at;
  pthread_mutexattr_init(&at);
  pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&d->mu, &at);
  pthread_mutexattr_destroy(&at);
  d->ctx = ctx;
  return d;
}

void lpt_lock(d3d9_device *d) {
  pthread_mutex_lock(&d->mu);
  d3d9_ctx_take(d);
}

void lpt_unlock(d3d9_device *d) {
  d3d9_ctx_leave(d);
  pthread_mutex_unlock(&d->mu);
}

// a Win32 wait about to block (win32_ksync.c)
void lpt_wait(void) { w32_ctx_park(W32_PARK_BLOCK); }
