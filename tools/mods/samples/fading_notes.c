// Notes fade before they arrive: to be played from memory.
#include "rc_mod.h"
#include "rc_notes.h"

RC_MOD_NEEDS(2, "1.25.0");

static void fade(const rc_live *n, rc_look *look, void *user) {
  (void)user;
  if (n->kind == RC_LIVE_BEAT) return;
  const float seen = (n->at - 0.2f) / 0.3f;  // whole at half the way, gone at a fifth
  if (seen <= 0) look->hide = 1;
  else if (seen < 1) look->alpha *= seen;
}
__attribute__((constructor)) static void init(void) { rc_note_on_look(fade, NULL); }
