// mac_watched_test.c's made-up game: the functions mac_watched.c is in front of, in a file of their own, as in the game
#include <stdio.h>
#include <string.h>

#include "rc.h"

char game_log[256];

static void note(const char *what, uint64_t r) {
  snprintf(game_log + strlen(game_log), sizeof game_log - strlen(game_log), "%s:%x ", what, (unsigned)r);
}
void F_101336910(rc_ctx *c) { note("add", c->r[7]); }
void F_101336aa0(rc_ctx *c) { note("remove", c->r[7]); }
void F_1013281c0(rc_ctx *c) { note("end", c->r[7]); }
