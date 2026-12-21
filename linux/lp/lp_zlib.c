// Learn & Play's profile save compresses with the game's own zlib, translated: its compress2 at level 9, with
// deflate's longest_match hot, was about 40% of the save's pause (docs/windows/DESIGN.md#libraries). Here it is
// zlib-ng's (linux/zlib/build-zlib-ng.sh, as the Mac game's Linux program has it for that game's zlib), at the level
// the game asks for. Its output is another zlib stream than the game's zlib makes of the same data, and the game's
// inflate reads either.
//
// Not through the built-in fixes' list (tools/targets/names/overrides/win32.list) and a name in
// tools/targets/win-x86/symbols.map, as the other replaced functions are: both are part of what a translation is
// keyed by, and a change to them has every Learn & Play install build its translation again. The link takes it
// instead (lp-link.sh: --wrap=F_19b0840): the translated game's calls of compress2 come here, and __real_F_19b0840 is
// the translated function, which runs when the native one can't do it (a destination the host's zlib finds too
// small) or when LP_NATIVE_ZLIB=0. The next change that has every install translate again anyway is the time to move
// it to win32.list and symbols.map, the Mac's Learn & Play with it (its linker has no --wrap).
//
// compress2 (image VA 0x19b0840; its one caller is the profile save, 0x134ecd7, which passes 9): cdecl
// int compress2(Bytef *dest, uLongf *destLen, const Bytef *source, uLong sourceLen, int level), uLongf 32 bits.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "rc32.h"

void __real_F_19b0840(rc_ctx *c);

static int native = -1;

// fenced once around the call, as the native memcpy is (win32_crtmath.c): arm64's instructions, else the C11 fences
#if defined(__aarch64__)
static inline void fence_in(void) { __asm__ volatile("dmb ishst" ::: "memory"); }
static inline void fence_out(void) { __asm__ volatile("dmb ishld" ::: "memory"); }
#else
static inline void fence_in(void) { __atomic_thread_fence(__ATOMIC_RELEASE); }
static inline void fence_out(void) { __atomic_thread_fence(__ATOMIC_ACQUIRE); }
#endif

void __wrap_F_19b0840(rc_ctx *c) {
  if (native < 0) {
    const char *off = getenv("LP_NATIVE_ZLIB");
    native = !(off && !strcmp(off, "0"));
    if (!native) fprintf(stderr, "lp: the profile's compression runs translated (LP_NATIVE_ZLIB=0)\n");
  }
  if (!native) {
    __real_F_19b0840(c);
    return;
  }
  uint32_t sp = (uint32_t)c->r[4], a[5], dl32;
  memcpy(a, RC32_H(sp + 4), sizeof a);  // dest, destLen, source, sourceLen, level
  memcpy(&dl32, RC32_H(a[1]), 4);
  uLongf dl = dl32;
  fence_in();
  int r = compress2(RC32_H(a[0]), &dl, RC32_H(a[2]), a[3], (int)a[4]);
  fence_out();
  if (r == Z_BUF_ERROR) {  // dest sized by the game's own compressBound, which zlib-ng's output may pass
    __real_F_19b0840(c);
    return;
  }
  if (r == Z_OK) {
    dl32 = (uint32_t)dl;
    memcpy(RC32_H(a[1]), &dl32, 4);
  }
  c->r[0] = (uint32_t)r;
  memcpy(&c->ret_to, RC32_H(sp), 4);  // ret: the caller removes the arguments
  c->r[4] = sp + 4;
}
