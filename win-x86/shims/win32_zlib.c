// Learn & Play's profile save compresses with the game's own zlib, translated: its compress2 at level 9, with deflate's
// longest_match hot, was about 40% of the save's pause (docs/windows/DESIGN.md#libraries). Here it is the host's: on
// Linux zlib-ng's (linux/zlib/build-zlib-ng.sh, as the Mac game's Linux program has it for that game's zlib), on the
// Mac and iOS the system's libz (as the Mac game's override of its zlib uses). Its output is another zlib stream than
// the game's zlib makes of the same data, and the game's inflate reads either.
//
// At level 5 at most: of a profile's 1.6 MB of text zlib-ng makes the same 249 KB at 5 as at the 9 the game asks for,
// in half the time. (Classic zlib 1.3.1 makes made-up text like it 3 to 23% larger at 5 than at 9, in a quarter of the
// time or less; the Mac's and iOS's libz are not measured.)
//
// The translated one (its W_, win32.list `wrap`) runs when the native one can't do it (a destination the host's zlib
// finds too small) or when LP_NATIVE_ZLIB=0.
//
// compress2 (image VA 0x19b0840; its one caller is the profile save, 0x134ecd7, which passes 9): cdecl
// int compress2(Bytef *dest, uLongf *destLen, const Bytef *source, uLong sourceLen, int level), uLongf 32 bits.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "rc_abi.h"
#include "win32_efd.h"

void RC_WFN(compress2)(rc_ctx *c);

static int native = -1;

void RC_FN(compress2)(rc_ctx *c) {
  if (native < 0) {
    const char *off = getenv("LP_NATIVE_ZLIB");
    native = !(off && !strcmp(off, "0"));
    if (!native) fprintf(stderr, "lp: the profile's compression runs translated (LP_NATIVE_ZLIB=0)\n");
  }
  if (!native) {
    RC_WFN(compress2)(c);
    return;
  }
  uint32_t sp = (uint32_t)c->r[4], a[5], dl32;
  memcpy(a, RC32_H(sp + 4), sizeof a);  // dest, destLen, source, sourceLen, level
  memcpy(&dl32, RC32_H(a[1]), 4);
  uLongf dl = dl32;
  w32_fence_write();
  int r = compress2(RC32_H(a[0]), &dl, RC32_H(a[2]), a[3], (int)a[4] > 5 ? 5 : (int)a[4]);
  w32_fence_read();
  if (r == Z_BUF_ERROR) {  // dest sized by the game's own compressBound, which another zlib's output may pass
    RC_WFN(compress2)(c);
    return;
  }
  if (r == Z_OK) {
    dl32 = (uint32_t)dl;
    memcpy(RC32_H(a[1]), &dl32, 4);
  }
  w32_guest_ret(c, (uint32_t)r, 0);
}
