// Native-callable entry points for guest functions (see rc_tramp.c).
// Entry k is `mov x9, x30; bl rc_tramp_common`; the common code recovers k
// from the link register, so the pool is generated with a plain .rept.
// Assembles for Mach-O (C names take a leading underscore) and for ELF (arm64 Linux).
#define POOL 2048
#if defined(__APPLE__)
#define SYM(n) _##n
#else
#define SYM(n) n
#endif
  .text
  .p2align 4
  .globl SYM(rc_tramp_pool)
#if defined(__ELF__)
  .type rc_tramp_pool, %function
.Lpool:
#endif
SYM(rc_tramp_pool):
  .rept POOL
  mov x9, x30
  bl SYM(rc_tramp_common)
  .endr
#if defined(__ELF__)
  .size rc_tramp_pool, . - rc_tramp_pool
#endif

  .globl SYM(rc_tramp_pool_end)
SYM(rc_tramp_pool_end):

// frame (192 bytes): [0..63] x0..x7, [64..127] d0..d7, [128] x29, [136] original lr, [144] x8, [152] caller sp
// the dispatcher gets (index, frame) and leaves rax, rdx, xmm0.lo, xmm1.lo in
// frame[0], frame[1], frame[8], frame[9].
  .p2align 4
#if defined(__ELF__)
  .type rc_tramp_common, %function
#endif
SYM(rc_tramp_common):
  mov x11, sp
  sub sp, sp, #192
  str x8, [sp, #144]
  str x11, [sp, #152]
  stp x29, x9, [sp, #128]
  add x29, sp, #128
  stp x0, x1, [sp, #0]
  stp x2, x3, [sp, #16]
  stp x4, x5, [sp, #32]
  stp x6, x7, [sp, #48]
  stp d0, d1, [sp, #64]
  stp d2, d3, [sp, #80]
  stp d4, d5, [sp, #96]
  stp d6, d7, [sp, #112]
#if defined(__APPLE__)
  adrp x10, _rc_tramp_pool@PAGE
  add x10, x10, _rc_tramp_pool@PAGEOFF
#else
  adrp x10, .Lpool                // a local label: no relocation against the exported name
  add x10, x10, :lo12:.Lpool
#endif
  sub x0, x30, x10
  lsr x0, x0, #3
  sub x0, x0, #1
  mov x1, sp
  bl SYM(rc_tramp_dispatch)
  ldp x0, x1, [sp, #0]
  ldp d0, d1, [sp, #64]
  ldp x29, x9, [sp, #128]
  add sp, sp, #192
  ret x9
#if defined(__ELF__)
  .size rc_tramp_common, . - rc_tramp_common
  .section .note.GNU-stack, "", %progbits
#endif
