// Which arrangement players 3 and 4 get (overrides/mods/players_song.c) in Nonstop Play, picked again when a path or
// who plays has changed, and whose guitar is made (players_guitars.c), by the thread that asks, without a game.
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mods/players_song.c"  // with its own names here: the lists of songs are made by the game's calls otherwise

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

const int rc_guest_ptr_size = 8;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
void rs_mods_logf(const char *fmt, ...) { (void)fmt; }
void rs_mods_text_begin(uint8_t *s) { (void)s; }
void rs_mods_text_end(uint8_t *s, char *text, size_t room) { (void)s; snprintf(text, room, "%s", ""); }
void *rc_guest_alloc(size_t size) { return calloc(1, size); }
int64_t rc_off(const char *name) { (void)name; return 8; }
static uint32_t g_fixed[RS_PLAYERS_MAX];
uint64_t rc_addr(const char *name) {
  return strcmp(name, "player_instrument_fixed") ? 0x1000 : (uint64_t)(uintptr_t)g_fixed;
}
uint64_t ov_vcall_n(uint64_t obj, int slot, const uint64_t *args, int n) { (void)obj; (void)slot; (void)args; (void)n; return 0; }
uint64_t rc_call_guest(uint64_t at, const uint64_t *a, int n, const uint64_t *d, int nd, uint64_t *x) {
  (void)at; (void)a; (void)n; (void)d; (void)nd; (void)x;
  return 0;
}
uint64_t rc_call_name_regs(const char *name, const uint64_t *a, int n, const uint64_t regs[8], uint32_t mask) {
  (void)name; (void)a; (void)n; (void)regs; (void)mask;
  return 0;
}
int rc_edit_is_on(const char *group) { (void)group; return 1; }

static rc_hook_pre_fn g_update;
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  (void)post; (void)user;
  if (!strcmp(name, "guitar_keeper_update")) g_update = pre;
  return 0;
}

// The game's question whether an arrangement of a kind is on a player's path; and a guitar asked for
static const char *g_path[RS_PLAYERS_MAX] = {"Lead", "Lead", "Lead", "Lead"};
static int g_playing = 4, g_made[RS_PLAYERS_MAX], g_n, g_beside = 9;
int (*rs_players_guitar_by)(void);  // mods_common.c's
static void *beside(void *p) { (void)p; g_beside = rs_players_guitar_for(); return NULL; }
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) {
  (void)n;
  if (!strcmp(name, "arrangement_on_path")) return !strcmp(g_path[a[0]], *(const char **)RC_HOST(a[1]));
  if (!strcmp(name, "guitar_request") && g_n < RS_PLAYERS_MAX) {
    g_made[g_n++] = rs_players_guitar_for();
    pthread_t t;  // a guitar asked for on another thread meanwhile is not theirs
    if (!pthread_create(&t, NULL, beside, NULL)) pthread_join(t, NULL);
  }
  return 0;
}

int rs_players_playing(void) { return g_playing; }
int rs_players_input(int player) { return player; }
int rs_players_scene(void) { return 1; }
int rs_players_scene_start(void) { return 1; }
int rs_players_song_page(void) { return 0; }
int rs_players_choice_on(int player, const char (*ids)[ID], int n) { (void)player; (void)ids; (void)n; return -1; }
void rs_players_choice_keep(int player, const char (*ids)[ID], int n, int at) { (void)player; (void)ids; (void)n; (void)at; }
void rs_players_arrangement_start(int on) { (void)on; }
void rs_players_names_start(void) {}
void rs_players_nonstop_song(int players) { (void)players; }
void rs_players_nonstop_start(void) {}
void rs_players_pause_start(void) {}
void rs_players_results_song(int players) { (void)players; }
void rs_players_results_start(void) {}
void rs_players_tones_end(void) {}
int rs_players_tones_start(void) { return 1; }
void rs_players_tuner_start(void) {}
void rs_players_view_song(int players) { (void)players; }
int rs_players_view_start(void) { return 1; }
void rs_players_colours_read(void) {}
int rs_players_tuner_neck(int player) { return player; }

static int has(int player, const char *second, const char *id) {
  const char *got = rs_players_arrangement(player, second);
  return id ? got && !strcmp(got, id) : !got;
}

int main(void) {
  rc_ctx c = {0};
  // Nonstop Play makes a song's lists: a lead and a bass
  before_nonstop_song(&c, NULL);
  strcpy(g_nonstop[g_nonstop_next].id[0], "L1"), strcpy(g_nonstop[g_nonstop_next].kind[0], "Lead");
  strcpy(g_nonstop[g_nonstop_next].id[1], "B1"), strcpy(g_nonstop[g_nonstop_next].kind[1], "Bass");
  g_nonstop[g_nonstop_next].n = 2;
  after_nonstop_song(&c, NULL);
  CHECK(has(2, "L1", "L1") && has(3, "L1", "L1") && has(2, "X1", NULL));
  // the same song in another session, on another path, and with Player 4 out and in again
  g_path[2] = "Bass";
  CHECK(has(2, "L1", "B1") && has(3, "L1", "L1"));
  g_playing = 3;
  CHECK(has(2, "L1", "B1") && has(3, "L1", NULL));
  g_playing = 4;
  CHECK(has(3, "L1", "L1"));

  // on a song's page what is picked there stays, though Nonstop Play had the song
  uint64_t list[2] = {0, 0};
  g_list = (uint64_t)(uintptr_t)list;
  after_arrangement(&c, NULL);
  strcpy(g_page[0], "L1"), strcpy(g_page[1], "B1"), g_page_n = 2;
  CHECK(rs_players_pick(2, 0) && has(2, "L1", "L1"));
  // and is picked anew once Nonstop Play is on, but for a song it hasn't, which keeps its page
  before_nonstop_song(&c, NULL);
  after_nonstop_song(&c, NULL);
  CHECK(has(2, "L1", "B1"));
  after_arrangement(&c, NULL);
  strcpy(g_page[0], "Z1"), g_page_n = 1;
  CHECK(rs_players_pick(2, 0));
  before_nonstop_song(&c, NULL);
  after_nonstop_song(&c, NULL);
  CHECK(has(2, "Z1", "Z1"));

  // whose guitar is made: theirs, on the thread that asks alone
  static uint8_t keeper[4096];
  CHECK(rs_players_guitars_start() && g_update);
  c.r[7] = (uint64_t)(uintptr_t)keeper;
  if (g_update) g_update(&c, NULL);
  CHECK(rs_players_guitar_for() == -1);
  rs_players_guitars_ask(4);
  CHECK(g_n == 2 && g_made[0] == 2 && g_made[1] == 3 && g_beside == -1 && rs_players_guitar_for() == -1);
  printf("players_song: %s\n", g_fail ? "FAILED" : "ok");
  return g_fail != 0;
}
