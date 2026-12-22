// The game's small string (efd::utf8string) and its allocator, for the built-in fixes that work on them natively
// (win32_efd.c, win32_json.c).
#ifndef WIN32_EFD_H
#define WIN32_EFD_H
#include <string.h>

#include "win32_shims.h"

// The string: 16 bytes of its own or a block's address, then the end of the text, then the end of the room: where that
// points at the word before it, the text is in the string itself.
#define EFD_STR_SIZE 0x18u
static inline uint32_t efd_str_own(uint32_t s) { return w32_rd32(s + 0x14) == s + 0x10; }
static inline uint32_t efd_str_begin(uint32_t s) { return efd_str_own(s) ? s : w32_rd32(s); }
static inline uint32_t efd_str_end(uint32_t s) { return w32_rd32(s + 0x10); }
static inline uint32_t efd_str_len(uint32_t s) { return efd_str_end(s) - efd_str_begin(s); }
static inline uint32_t efd_str_room(uint32_t s) { return efd_str_own(s) ? 16 : w32_rd32(s + 0x14) - w32_rd32(s); }

// s = the n characters at t, and s += them: t is the host's, or the game's but not the string's own
void efd_str_assign(rc_ctx *c, uint32_t s, const char *t, uint32_t n);
void efd_str_append(rc_ctx *c, uint32_t s, const char *t, uint32_t n);

// Around plain loads and stores of the guest's memory, in its order (rc_int.h, RC_MO_TSO): what was read before stays
// before anything that follows; and what follows after all that was read and written before.
#if defined(__aarch64__)
static inline void w32_fence_read(void) { __asm__ volatile("dmb ishld" ::: "memory"); }
static inline void w32_fence_write(void) { __asm__ volatile("dmb ish" ::: "memory"); }
#else
static inline void w32_fence_read(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
static inline void w32_fence_write(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
#endif

// `ret n` of a native function in a guest one's place: eax, the return address into c->ret_to, esp past it and the
// arguments the callee removes
static inline void w32_guest_ret(rc_ctx *c, uint32_t eax, uint32_t n) {
  uint32_t sp = (uint32_t)c->r[4];
  c->r[0] = eax;
  c->ret_to = w32_rd32(sp);
  c->r[4] = sp + 4 + n;
}

#endif
