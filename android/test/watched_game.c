// watched_test.c's made-up game: the functions lp_watched.c is in front of, in a file of their own, as in the game
#include <stdio.h>
#include <string.h>

#include "rc32.h"

char game_log[256];

static void note(const char *what, uint64_t r) {
  snprintf(game_log + strlen(game_log), sizeof game_log - strlen(game_log), "%s:%x ", what, (unsigned)r);
}
void F_17cf760(rc_ctx *c) { note("add", c->r[0]); }
void F_17cf7e0(rc_ctx *c) { note("remove", c->r[0]); }
void F_17cb520(rc_ctx *c) { note("end", c->r[1]); }
