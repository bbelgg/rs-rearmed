// lp_watched.c with a made-up game, linked with lp-link.sh's own --wrap options: a call of the game's from another file
// goes through it, what changes the list has the sound engine's lock and gives it back, and at the service's end the
// callback is gone before the list is.
#include <stdio.h>
#include <string.h>

#include "rc32.h"

void F_17cf760(rc_ctx *c), F_17cf7e0(rc_ctx *c), F_17cb520(rc_ctx *c);  // watched_game.c's, the calls wrapped
extern char game_log[256];
static int held, bad;

void w32_cs_enter(rc_ctx *c, uint32_t cs) {
  (void)c;
  bad += cs != 0x1ed2814;
  held++;
  strcat(game_log, "lock ");
}
void w32_cs_leave(uint32_t cs) {
  bad += cs != 0x1ed2814;
  held--;
  strcat(game_log, "unlock ");
}
uint32_t rc32_call(rc_ctx *c, uint32_t g, const uint32_t *args, int nargs, uint32_t ecx, uint32_t edx, uint32_t *hi) {
  (void)ecx, (void)edx, (void)hi;
  bad += g != 0x1a43e60 || nargs != 1 || args[0] != 0x17cf690;
  c->r[0] = c->r[1] = c->r[2] = 0xbad;  // (as the guest's cdecl may leave them)
  strcat(game_log, "unregister ");
  return 1;
}

static void is(const char *what, void (*f)(rc_ctx *), const char *want) {
  static rc_ctx c;
  game_log[0] = 0;
  c.r[0] = 0x100, c.r[1] = 0x200;
  f(&c);
  if (strcmp(game_log, want) || held) {
    printf("%s: \"%s\", not \"%s\"%s\n", what, game_log, want, held ? ", and the lock is kept" : "");
    bad++;
  }
}

int main(void) {
  is("watch", F_17cf760, "lock add:100 unlock ");
  is("watch no more", F_17cf7e0, "lock remove:100 unlock ");
  is("the service's end", F_17cb520, "unregister end:200 ");
  printf("watched_test: %s\n", bad ? "FAIL" : "ok");
  return bad != 0;
}
