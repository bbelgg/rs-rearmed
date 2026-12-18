// Linux-only null-guard override of rsg_efd_fixedstring_c_str (0x1012e2480).
//
// The original does `mov rax, [rdi]` = reads s->handle without checking the FixedString
// pointer is valid. In the Guitarcade minigame "Gone Wailin'", the GCAttachmentParticle_WhaleWake
// entity references a ForkEffectAsset at LLID 8553f869 that exists nowhere in any archive.
// The game creates a NULL ForkParticleEffect object. The hash-table lookup in the particle-effect
// service helper (0x100fe6c10) then calls `lea rdi, [r13+0x20]` where r13 is NULL, producing
// rdi=0x20, and `call rsg_efd_fixedstring_c_str` segfaults on `mov rax, [0x20]`.
//
// All callers of 0x100fe6c10 (0x100fe7a40, 0x100fe2ea5, 0x100fe7c3d, 0x100fbb0be, 0x100fb8cb6)
// null-check its return, so returning NULL here causes the lookup to fail gracefully.
//
// On the Mac and Learn & Play editions the shims/game/src/efd_fixedstring.cpp rewrite replaces
// this function: its c_str reads s->handle without faulting because the rewrite's FixedString
// object has a NULL handle (set by its init) that this access pattern tolerates. The Linux
// edition runs the game's original code, so it needs a guard of its own.
#include <stddef.h>
#include <string.h>

#include "rc.h"
#include "rc_ov.h"

void RC_FN(rsg_efd_fixedstring_c_str)(rc_ctx *c) {
  OV_ARGS_OF(rsg_efd_fixedstring_c_str, a, c);
  const void *s = OV_PTR(a, void);
  uint64_t handle = 0;
  // A FixedString at or near zero (NULL + offsetof handle = 0) cannot be valid:
  // the fragment containing the zero page is never mapped. All mapped code and data
  // are above 4 KB, the page size.
  if (s && (uintptr_t)s >= 0x1000) memcpy(&handle, s, sizeof handle);
  ov_ret_u64(c, handle);
}