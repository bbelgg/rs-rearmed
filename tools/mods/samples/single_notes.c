// Every chord becomes its lowest note, in every song and for every player. Such a song isn't saved to the profile.
#include "rc_chart.h"
#include "rc_mod.h"

RC_MOD_NEEDS(2, "1.25.0");

static int single(rc_chart *c, void *user) {
  (void)user;
  return rc_chart_drop_chords(c) > 0;
}
__attribute__((constructor)) static void init(void) { rc_chart_on_load(single, NULL, 0); }
