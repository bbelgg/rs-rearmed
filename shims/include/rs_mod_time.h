// RS_MODS_TIME=1 (runtime/rc_hook.c) counts what a mod takes of a frame: its hooks, and through this its other calls,
// made here and there in the app (an event, a key, a setting, its drawing). The runtime is looked up by name, as this
// is built where it may not be linked (the shell's own tests).
#ifndef RS_MOD_TIME_H
#define RS_MOD_TIME_H

#include <dlfcn.h>
#include <stdint.h>

typedef struct rc_mod_span { uint64_t at, outer; } rc_mod_span;
void rc_mod_call_begin(rc_mod_span *s);
void rc_mod_call_end(rc_mod_span *s, const void *fn);  // fn: the mod's function that ran

// Makes `call`, a statement that calls the mod's function fn
#define RS_MOD_CALL(fn, call) do { \
    static __typeof__(rc_mod_call_begin) *begin_; \
    static __typeof__(rc_mod_call_end) *end_; \
    static int looked_; \
    if (!__atomic_load_n(&looked_, __ATOMIC_ACQUIRE)) { \
      *(void **)&begin_ = dlsym(RTLD_DEFAULT, "rc_mod_call_begin"); \
      *(void **)&end_ = dlsym(RTLD_DEFAULT, "rc_mod_call_end"); \
      __atomic_store_n(&looked_, 1, __ATOMIC_RELEASE); \
    } \
    rc_mod_span span_ = {0, 0}; \
    if (begin_ && end_) begin_(&span_); \
    call; \
    if (span_.at) end_(&span_, (const void *)(fn)); \
  } while (0)

#endif
