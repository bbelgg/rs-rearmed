// z_stream's allocator callbacks may be guest functions (Scaleform's SWF loader); system libz
// calls them natively, so they become trampolines (a NULL zalloc/zfree stays NULL: libz mallocs).
#ifndef OV_ZLIB_GLUE_H
#define OV_ZLIB_GLUE_H
#include <zlib.h>

#include "rc_ov.h"

// The level of the profile save's compression (compress2's one caller, 0x100168a82, asks for 9). zlib-ng, Linux's, takes a
// third of the time at 5 and makes no more of a profile: 1.6 MB of text is 249 KB at 9, 248 KB at 5. Learn & Play's save has
// the same rule (win-x86/shims/win32_zlib.c). The Mac's and iOS's libz is not measured, and keeps the game's level, as
// a build with -DOV_ZLIB_SAVE_LEVEL=9 does.
#ifndef OV_ZLIB_SAVE_LEVEL
#ifdef __linux__
#define OV_ZLIB_SAVE_LEVEL 5
#else
#define OV_ZLIB_SAVE_LEVEL 9
#endif
#endif
static inline int ov_zlib_save_level(int level) {
  return level > OV_ZLIB_SAVE_LEVEL ? OV_ZLIB_SAVE_LEVEL : level;
}

static inline void ov_zlib_fix(z_streamp s) {
  if (!s) return;
  ov_fix_fn(&s->zalloc);
  ov_fix_fn(&s->zfree);
}
#endif
