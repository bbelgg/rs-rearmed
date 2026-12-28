// Two mods of the folder test, built from this file: one that needs an RS Re-ARMed newer than any (NEEDS_LATER), which
// the loader has to refuse with nothing of it run, and one that needs this one. test_hooks.c looks at what ran.
#include "rc_mod.h"

#ifdef NEEDS_LATER
RC_MOD_NEEDS(9999, "99.0.0");
int needs_later_ran;
__attribute__((constructor)) static void init(void) { needs_later_ran = 1; }
#else
RC_MOD_NEEDS(2, "1.25.0");
int needs_now_ran, needs_now_dir, needs_now_order;
char needs_now_path[1024];
// The orders of one point's hooks, as they ran: added 5, 0, -5, 0 (rc_hook_add_name), so -5, 0, 0, 5
static int ordered(rc_ctx *c, void *user) {
  (void)c;
  needs_now_order = needs_now_order * 10 + (int)(intptr_t)user;
  return 0;
}
static void ordered_post(rc_ctx *c, void *user) { ordered(c, user); }
__attribute__((constructor)) static void init(void) {
  needs_now_ran = 1;
  needs_now_dir = rc_mod_dir(needs_now_path, sizeof needs_now_path);
  rc_hook_add_order("two_stdcall", ordered, ordered_post, (void *)4, 5);
  rc_hook_add_name("two_stdcall", ordered, ordered_post, (void *)2);
  rc_hook_add_order("two_stdcall", ordered, ordered_post, (void *)1, -5);
  rc_hook_add_name("two_stdcall", ordered, ordered_post, (void *)3);
}
#endif
