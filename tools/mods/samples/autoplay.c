// The game plays Player 1's part by itself: every note is a hit as its time comes. Such a song isn't saved.
#include "rc_mod.h"
#include "rc_notes.h"

RC_MOD_NEEDS(2, "1.25.0");

static int play(const rc_live *n, int hit, void *user) {
  (void)user;
  return n->player == 0 ? n->now >= n->note.time : hit;
}
__attribute__((constructor)) static void init(void) { rc_note_on_judge(play, NULL); }
