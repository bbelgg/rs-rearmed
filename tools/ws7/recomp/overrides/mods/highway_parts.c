// The fixed parts of a player's highway that a mod may take away (runtime/rc_highway.h: RC_HIDE_). One source for both
// editions, built as a mod is.
//
// The guitar of a player has its strings, frets and the rest as entities ready made, which it lends to what draws them
// (guitar_piece_on) and gets back when that ends (guitar_piece_set). So each one lent is known here until it goes back,
// and is switched off by the game's own call, each frame, for as long as a mod has it hidden.
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "highway.h"
#include "mods_shared.h"
#include "rc_highway.h"
#include "rc_mod.h"

#define PIECES 256
static const struct { int what; uint32_t hide; } g_kinds[] = {  // the game's numbers for them
    {0x2, RC_HIDE_STRINGS}, {0x4, RC_HIDE_STRINGS}, {0x10, RC_HIDE_PEGS},    {0x20, RC_HIDE_HEADSTOCK},
    {0x80, RC_HIDE_FRETS},  {0x100, RC_HIDE_INLAYS}, {0x200, RC_HIDE_NECK}};
static struct {
  const void *entity;
  int player, what, hidden, off;  // off: lent switched off, for the game to switch on
  uint32_t hide;
} g_piece[PIECES];
static int g_n;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread struct { void *out; int player, what, off; } t_lent;

static int before_lent(rc_ctx *c, void *user) {
  t_lent.off = user != NULL;
  OV_ARGS(a, c);
  t_lent.out = OV_PTR(a, void);
  (void)OV_PTR(a, void);
  t_lent.player = OV_I32(a);
  t_lent.what = OV_I32(a);
  return 0;
}
static void after_lent(rc_ctx *c, void *user) {
  (void)c, (void)user;
  const void *entity = t_lent.out ? rc_mod_ptr(t_lent.out) : NULL;
  uint32_t hide = 0;
  for (size_t k = 0; k < sizeof g_kinds / sizeof *g_kinds; k++) if (g_kinds[k].what == t_lent.what) hide = g_kinds[k].hide;
  t_lent.out = NULL;
  if (!entity || !hide) return;
  pthread_mutex_lock(&g_lock);
  int at = 0;
  while (at < g_n && g_piece[at].entity != entity) at++;
  if (at < PIECES) {
    g_piece[at].entity = entity, g_piece[at].player = t_lent.player, g_piece[at].what = t_lent.what;
    g_piece[at].hide = hide, g_piece[at].hidden = 0, g_piece[at].off = t_lent.off;
    if (at == g_n) g_n++;
  }
  pthread_mutex_unlock(&g_lock);
}
// All of a kind go back together
static int before_back(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  const int player = OV_I32(a), what = OV_I32(a);
  pthread_mutex_lock(&g_lock);
  int left = 0;
  for (int k = 0; k < g_n; k++)
    if (g_piece[k].player != player || g_piece[k].what != what) g_piece[left++] = g_piece[k];
  g_n = left;
  pthread_mutex_unlock(&g_lock);
  return 0;
}

void rs_highway_parts(int player, uint32_t hide) {
  pthread_mutex_lock(&g_lock);
  for (int k = 0; k < g_n; k++) {
    if (g_piece[k].player != player) continue;
    const int hidden = (g_piece[k].hide & hide) != 0;
    if (hidden || (g_piece[k].hidden && !g_piece[k].off)) OV_GUEST(entity_set_visible, (uint64_t)(uintptr_t)RC_GUEST(g_piece[k].entity), !hidden);
    g_piece[k].hidden = hidden;
  }
  pthread_mutex_unlock(&g_lock);
}

// The parts that the game draws anew each time: a call that isn't made
static int not_made(rc_ctx *c, int player, uint32_t what) {
  if (!(rs_highway_hides(player) & what)) return 0;
  OV_RET_U64(c, 0);
  return 1;
}
static int before_of_game(rc_ctx *c, void *user) {  // (its own object, song game, ...)
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  return not_made(c, rs_highway_whose(OV_PTR(a, const char)), (uint32_t)(uintptr_t)user);
}
static int before_next(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  return not_made(c, rs_highway_whose(OV_PTR(a, const char)), RC_HIDE_NEXT_NOTES);
}
static int before_fingers(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const char *marks = OV_PTR(a, const char);
  (void)OV_I32(a);
  if (!marks || !(OV_U32(a) & 0xff)) return 0;  // (those there go)
  return not_made(c, rs_highway_whose(rc_mod_ptr(marks + RC_OFF(finger_marks_game))), RC_HIDE_FINGERS);
}
static int before_hit(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  return not_made(c, rs_highway_whose_note(OV_PTR(a, const char)), RC_HIDE_HITS);
}

// A chord's box is things put on its live note, by the names of their scenes (hashes, the same in both games). One is
// made and at once out of use: the game passes over it from then on
static const uint32_t g_boxes[] = {0x9aeace20, 0x6ffdb737, 0x54bc1a70, 0x9a49ee3a, 0xb936224c, 0xdc3254cf, 0x802fa087,
                                   0x62c7740c, 0x3f29265f, 0x4699a695, 0x375c6285, 0x6fdfd865, 0x7df8db0a};
static __thread int t_making = -1, t_box;
static int before_notes(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  t_making = rs_highway_whose(OV_PTR(a, const char));
  return 0;
}
static void after_notes(rc_ctx *c, void *user) { (void)c, (void)user, t_making = -1; }
static int before_gem(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  (void)OV_PTR(a, void);
  const uint32_t name = OV_U32(a);
  t_box = 0;
  if (rs_highway_hides(t_making) & RC_HIDE_CHORD_BOXES)
    for (size_t k = 0; k < sizeof g_boxes / sizeof *g_boxes; k++) t_box |= g_boxes[k] == name;
  return 0;
}
static void after_gem(rc_ctx *c, void *user) {
  (void)user;
  char *gem = t_box ? RC_HOST(c->r[0]) : NULL;
  t_box = 0;
  if (!gem) return;
  gem[RC_OFF(gem_off)] = 1;
  const void *entity = rc_mod_ptr(gem + RC_OFF(gem_entity));
  if (entity) OV_GUEST(entity_set_visible, (uint64_t)(uintptr_t)RC_GUEST(entity), 0);
}

int rs_highway_parts_start(void) {
  static int state;
  if (state) return state > 0 ? 0 : -1;
  state = !RC_ADDR(entity_set_visible) || rc_hook_add_order("guitar_piece_set", before_back, NULL, NULL, -100) ||
                  rc_hook_add_order("guitar_piece_on", before_lent, after_lent, NULL, -100) ? -1 : 1;
  // (the ghosts of the strings, off as they come: in Learn & Play no call of their own)
  if (state > 0 && rc_guest_ptr_size == 8) rc_hook_add_order("guitar_piece_off", before_lent, after_lent, (void *)1, -100);
  int no = rc_hook_add_order("chord_name_make", before_of_game, NULL, (void *)RC_HIDE_CHORD_NAMES, -100);
  no |= rc_hook_add_order("highway_fret_number", before_of_game, NULL, (void *)RC_HIDE_FRET_NUMBERS, -100);
  no |= rc_hook_add_order("next_note_marks", before_next, NULL, NULL, -100);
  no |= rc_hook_add_order("hit_feedback", before_hit, NULL, NULL, -100);
  if (RC_HAS_OFF(finger_marks_game)) no |= rc_hook_add_order("finger_marks_show", before_fingers, NULL, NULL, -100);
  if (RC_HAS_OFF(gem_off) && RC_HAS_OFF(gem_entity))
    no |= rc_hook_add_order("highway_spawn", before_notes, after_notes, NULL, -110) ||
          rc_hook_add_order("gem_add", before_gem, after_gem, NULL, -100);
  if (no) fprintf(stderr, "[rc] highway: not all of its parts can be hidden on this game\n");
  if (state < 0) fprintf(stderr, "[rc] highway: the strings, the frets and the rest can't be hidden on this game\n");
  return state > 0 ? 0 : -1;
}
