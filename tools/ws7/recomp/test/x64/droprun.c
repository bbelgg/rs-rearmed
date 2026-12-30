// Calls one function of a translated made-up image (test/x64/dropcases.py drives it) through the runtime's rc_image.c, and
// prints its eax. With a third argument the program has an exit of its own for what the translation left out
// (rc_end_run): status 7.
//
// usage: droprun IMAGE ADDR [exit]
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "rc_rt.h"

void rc_native_generic(rc_ctx *c, uint64_t fn, unsigned stack_off) { exit(2); }
#ifdef __linux__
void *rc_image_bind(const char *dylib, const char *name, int lazy) { return 0; }  // (the image binds nothing)
#endif

static void leave(int code) {
  fflush(0);
  _exit(6 + code);
}

int main(int argc, char **argv) {
  static uint64_t stack[512];
  if (argc < 3 || rc_image_load(argv[1])) return 3;
  if (argc > 3) rc_end_run = leave;
  rc_ctx c = {0};
  c.r[4] = (uint64_t)(uintptr_t)&stack[400] - 8;  // as a call leaves it: a return address at rsp
  rc_icall(&c, RC_A(strtoull(argv[2], 0, 16)));
  if (c.r[4] != (uint64_t)(uintptr_t)&stack[400]) return 4;
  printf("%d\n", (int)c.r[0]);
  return 0;
}
