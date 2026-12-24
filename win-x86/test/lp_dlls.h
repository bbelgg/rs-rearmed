// The DLLs that Learn & Play's translated code calls, mapped as lp_main.c maps them, for a test that runs that code
// without the game (draw_compare.c, engine_compare.h): its C runtime, which is Wine's in the program (lp-crt.o) or else
// Microsoft's two out of FOLDER, and Microsoft's D3DX out of it where the build has it. Without that the game's D3DX
// imports go to the seam's native one, as in the program.
#ifndef LP_DLLS_H
#define LP_DLLS_H
#include <stdio.h>

#include "rc_abi.h"

extern rc32_module msvcr100_rc32_mod, msvcp100_rc32_mod;
extern rc32_module d3dx9_42_rc32_mod __attribute__((weak));
const unsigned char *lp_crt_file(const char *dll, size_t *n);  // Wine's two are in the program (lp_main.c's weak one: none)
rc32_image *rc32_image_add_data(rc32_module *m, const char *path, const uint8_t *d, size_t len);  // rc32_image.c

static int lp_dlls(const char *folder) {  // whether all are there
  const struct {
    rc32_module *m;
    const char *file;
  } dll[] = {
      {&msvcr100_rc32_mod, "msvcr100.dll"}, {&msvcp100_rc32_mod, "msvcp100.dll"}, {&d3dx9_42_rc32_mod, "d3dx9_42.dll"}};
  for (size_t k = 0; k < sizeof dll / sizeof *dll; k++) {
    if (!dll[k].m) continue;
    char path[4096];
    size_t n;
    const unsigned char *own = lp_crt_file(dll[k].file, &n);
    snprintf(path, sizeof path, "%s/%s", own ? "the program's own" : folder, dll[k].file);
    if (own ? rc32_image_add_data(dll[k].m, path, own, n) : rc32_image_add(dll[k].m, path)) continue;
    fprintf(stderr, "cannot map %s\n", path);
    return 0;
  }
  rc32_image_alias("msvcr100.dll", "msvcrt.dll");  // d3dx9_42's C runtime
  return 1;
}
#endif
