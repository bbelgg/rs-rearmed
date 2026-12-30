// For a test of some of the native functions of the C runtime without our own pair of DLLs (win32_crtown.c), which needs
// every file of them and the Windows layer: what these files ask of it. Nothing calls it here: a test that has a pair has
// a translated one (win-x86/crt/tests/build.sh), and what a native function leaves is not for these tests.
#include <stdio.h>
#include <stdlib.h>

#include "win32_crtown.h"
#include "win32_shims.h"

int w32_crt_own;

static _Noreturn void none(const char *what) {
  fprintf(stderr, "our own C runtime isn't in this test: %s\n", what);
  abort();
}
void w32_own_back(rc_ctx *c, uint32_t v) { none("w32_own_back"); }
uint32_t w32_own_api(rc_ctx *c, const char *name, int n, ...) { none(name); }
char *w32_wstr(uint32_t g, char *out, size_t n) { none("w32_wstr"); }
uint32_t w32_own_refuse(rc_ctx *c, const char *what, int e, uint32_t v) { none(what); }
