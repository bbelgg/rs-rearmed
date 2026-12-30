// rc32_host_frames (rc32_seh.c), which RC32_LOG_RAISE and LP_PROF_IMPORTS follow the host's stack with: whatever a
// function without a frame pointer left in the register ends the walk, and is never read. In the game that was the
// guest window's base, whose first page is no memory.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#include "rc32.h"

int rc32_host_frames(void **fp, void **out, int max);

static int fails;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static void *walks(void *arg) {
  (void)arg;
  void *f[8], *out[8], *heap = malloc(64);  // two frames of our own on the stack, the second's caller unknown
  void *const bad[] = {0, rc_mem, (char *)rc_mem + 0x10000, heap, (void *)1, (char *)&f[4] + 4, &f[0], &f[2], (void *)~(uintptr_t)7};
  f[0] = &f[2], f[1] = (void *)0x1111;
  f[3] = (void *)0x2222;
  for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
    f[2] = bad[k];
    int n = rc32_host_frames(f, out, 8);
    CHECK(n == 2 && out[0] == f[1] && out[1] == f[3]);
  }
  f[2] = &f[4], f[4] = 0, f[5] = (void *)0x3333;
  CHECK(rc32_host_frames(f, out, 8) == 3 && out[2] == f[5]);
  CHECK(rc32_host_frames(f, out, 2) == 2);
  CHECK(rc32_host_frames(__builtin_frame_address(0), out, 8) >= 1);  // the real ones, to wherever they end
  free(heap);
  return 0;
}

int main(void) {
  if (rc32_mem_init()) return 1;
  walks(0);
  pthread_t t;  // another thread's stack
  pthread_create(&t, 0, walks, 0);
  pthread_join(t, 0);
  printf("test_frames: %s\n", fails ? "FAILED" : "OK");
  return fails != 0;
}
