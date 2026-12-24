// The game's place in Learn & Play's program for `make -C linux lp-check`: no game. The translated image's and its
// DLLs' modules with no function and no import (the setup links their libgame_rc.a archives in its place, lp-link.sh),
// and lp_nogame_call, which the stand-ins for the game's functions the seam calls by name (lp.mk writes them, from
// lp-host.o's undefined W_ names) call: none of them is reached, as the start stops at the image it can't map.
#include <stdio.h>
#include <stdlib.h>

#include "rc32.h"

const rc32_entry rc32_table[1];
const int rc32_table_len = 0;
const rc32_import rc32_imports[1];
const int rc32_imports_len = 0;
rc32_module rc32_mod = {"", rc32_table, &rc32_table_len, rc32_imports, &rc32_imports_len, rc32_import_call, NULL};

// (weak: lp-crt.o has the two, where the build has it)
#define NO_DLL(m) __attribute__((weak)) rc32_module m##_rc32_mod = {#m, rc32_table, &rc32_table_len, rc32_imports, &rc32_imports_len, 0, NULL};
NO_DLL(msvcr100)
NO_DLL(msvcp100)

void lp_nogame_call(const char *name) {
  fprintf(stderr, "lp: no game linked in: %s called\n", name);
  abort();
}
