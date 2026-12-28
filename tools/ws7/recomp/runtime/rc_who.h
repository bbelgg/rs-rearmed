// Which library an address is in, for the runtime's log lines: a mod by its file name ("rearmed-mods.dylib"), the
// app's own code as "RS Re-ARMed". Inline, so that rc_hook.c and rc_mid.c each link alone (the translator's tests).
#ifndef RC_WHO_H
#define RC_WHO_H

#include <dlfcn.h>
#include <string.h>

static inline const char *rc_who(const void *at) {
  Dl_info mod = {0}, app = {0};
  if (!at || !dladdr(at, &mod) || !mod.dli_fname) return "a mod";
  if (dladdr((const void *)rc_who, &app) && app.dli_fbase == mod.dli_fbase) return "RS Re-ARMed";
  const char *slash = strrchr(mod.dli_fname, '/');
  return slash ? slash + 1 : mod.dli_fname;
}
// The library that called the function this is written in
#define RC_CALLER() rc_who(__builtin_return_address(0))

#endif
