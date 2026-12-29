// watched_test.c's, for the Mac game's: mac_watched.c with a made-up game, linked with mac-link.sh's own --wrap options
#include <stdio.h>
#include <string.h>

#include "rc.h"

void F_101336910(rc_ctx *c), F_101336aa0(rc_ctx *c), F_1013281c0(rc_ctx *c);  // mac_watched_game.c's, the calls wrapped
extern char game_log[256];
uint64_t rc_slide = 0x4000;
static int held, bad;

int dw_pthread_mutex_lock(void *m) {
  bad += (uint64_t)(uintptr_t)m != 0x101907c50 + 0x4000;
  held++;
  strcat(game_log, "lock ");
  return 0;
}
int dw_pthread_mutex_unlock(void *m) {
  bad += (uint64_t)(uintptr_t)m != 0x101907c50 + 0x4000;
  held--;
  strcat(game_log, "unlock ");
  return 0;
}
uint64_t rc_call_guest(uint64_t f, const uint64_t *args, int nargs, const uint64_t *dbls, int ndbl, uint64_t *xmm0) {
  (void)dbls, (void)xmm0;
  bad += f != 0x100ab5f60 + 0x4000 || nargs != 1 || ndbl || args[0] != 0x1013280b0 + 0x4000;
  strcat(game_log, "unregister ");
  return 1;
}

static void is(const char *what, void (*f)(rc_ctx *), const char *want) {
  static rc_ctx c;
  game_log[0] = 0;
  c.r[7] = 0x100;
  f(&c);
  if (strcmp(game_log, want) || held) {
    printf("%s: \"%s\", not \"%s\"%s\n", what, game_log, want, held ? ", and the lock is kept" : "");
    bad++;
  }
}

int main(void) {
  is("watch", F_101336910, "lock add:100 unlock ");
  is("watch no more", F_101336aa0, "lock remove:100 unlock ");
  is("the service's end", F_1013281c0, "unregister end:100 ");
  printf("mac_watched_test: %s\n", bad ? "FAIL" : "ok");
  return bad != 0;
}
