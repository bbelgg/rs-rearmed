// The far part of the highway sways, with the notes on it, and Player 2's notes come twice as fast.
#include <math.h>

#include "rc_highway.h"
#include "rc_mod.h"

RC_MOD_NEEDS(2, "1.25.0");

static void sway(rc_spot *s, void *user) {
  (void)user;
  if (s->at > 0) s->pos[1] += 12 * s->at * sinf(2 * s->time + 5 * s->at);
}
static void faster(rc_highway *h, void *user) {
  (void)user;
  if (h->player == 1) h->seconds /= 2;
}
__attribute__((constructor)) static void init(void) {
  rc_highway_on_spot(sway, NULL);
  rc_highway_on(faster, NULL);
}
