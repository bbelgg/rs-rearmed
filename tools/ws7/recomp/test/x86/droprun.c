// Calls one function of a translated hand-built PE (test/x86/dropcases.py drives it) with ecx = 5, and prints its eax.
// With a third argument the program has an exit of its own for what the translation left out (rc32_end_run): status 7.
//
// usage: droprun IMAGE ADDR [exit]
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "rc32.h"

void rc32_import_call(rc_ctx *c, int k) {
  fprintf(stderr, "droprun: import %d\n", k);
  exit(2);
}
uint64_t rc32_rdtsc(void) { return 0; }

static void leave(int code) {
  fflush(0);
  _exit(6 + code);
}

int main(int argc, char **argv) {
  if (argc < 3 || rc32_mem_init() || rc32_image_load(argv[1])) return 3;
  if (argc > 3) rc32_end_run = leave;
  rc_ctx *c = rc32_thread_ctx();
  printf("0x%x\n", rc32_call(c, (uint32_t)strtoul(argv[2], 0, 16), 0, 0, 5, 0, 0));
  return 0;
}
