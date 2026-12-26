// The DLLs that Learn & Play's translated code calls, put into memory as lp_main.c puts them, for a test that runs that
// code without the game (draw_compare.c, engine_compare.h, natives_compare.c, lp_game_code.h): its C runtime, which is our
// own; or, where the program was linked with a translated pair, Microsoft's two out of FOLDER, or Wine's, in the program
// (LP_CRT, linux/lp/lp.mk). And Microsoft's D3DX out of FOLDER where the build has it. Without that the game's D3DX imports
// go to the seam's native one, as in the program.
#ifndef LP_DLLS_H
#define LP_DLLS_H
#include <stdio.h>

#include "rc_abi.h"
#include "win32_crtown.h"
#include "win32_shims.h"

extern rc32_module msvcr100_rc32_mod __attribute__((weak)), msvcp100_rc32_mod __attribute__((weak));
extern rc32_module d3dx9_42_rc32_mod __attribute__((weak));
const unsigned char *lp_crt_file(const char *dll, size_t *n);  // Wine's two (lp_main.c's weak one: none)
rc32_image *rc32_image_add_data(rc32_module *m, const char *path, const uint8_t *d, size_t len);  // rc32_image.c

static int lp_dlls(const char *folder) {  // whether all are there
  const struct {
    rc32_module *m;
    const char *file;
  } dll[] = {
      {&msvcr100_rc32_mod, "msvcr100.dll"}, {&msvcp100_rc32_mod, "msvcp100.dll"}, {&d3dx9_42_rc32_mod, "d3dx9_42.dll"}};
  if (!dll[0].m && !w32_crtown_add(0)) return 0;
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

// The native functions of the C runtime, once the game's image is there too: over a translated pair the ones that answer
// with numbers and bytes; of our own pair all, as there are no others
static void lp_dlls_native(void) {
  const rc32_module *crt = &msvcr100_rc32_mod;
  if (!crt) crt = &w32_own_msvcr100;
  w32_crtmath_register(), w32_crtmem_register(), w32_crtfmt_register(crt);
  if (crt != &w32_own_msvcr100) return;
  w32_crt_register(crt), w32_crtheap_register(), w32_crteh_register(), w32_crtstart_register(crt);
  w32_crtstream_register(), w32_crtfile_register(crt);
}
#endif
