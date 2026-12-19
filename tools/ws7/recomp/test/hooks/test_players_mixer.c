// The volumes of players 3 and 4 (overrides/mods/players_mixer.c), without a game: which volume the sound gets for
// a guitar and for a bass, none for a player without an input, and one kept from the last run. The mixer's page
// is the game's, and not here.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mod.h"

#include "mods/mods_shared.h"
#include "mods/players.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

const int rc_guest_ptr_size = 8;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
void rs_mods_logf(const char *fmt, ...) { (void)fmt; }
void rs_mods_text_begin(uint8_t *s) { (void)s; }
void rs_mods_text_end(uint8_t *s, char *text, size_t room) { (void)s; snprintf(text, room, "%s", ""); }
void *rc_guest_alloc(size_t size) { return calloc(1, size); }
int64_t rc_off(const char *name) {  // a string's places; not the page's: its mid points are not asked for
  return !strcmp(name, "efd_str_size") ? 0x10 : !strcmp(name, "efd_str_inline") ? 0x18 : -1;
}
uint64_t ov_vcall_n(uint64_t obj, int slot, const uint64_t *args, int nargs) {
  (void)obj; (void)slot; (void)args; (void)nargs;
  return 0;
}
int rc_mid_add_name(const char *name, rc_mid_fn fn, void *user) { (void)name; (void)fn; (void)user; return -1; }
int rc_mid_value(int point, const char *value) { (void)point; (void)value; return -1; }
uint64_t rc_mid_get(const rc_mid_frame *f, int value) { (void)f; (void)value; return 0; }
void rc_mid_set_f(rc_mid_frame *f, int value, double v) { (void)f; (void)value; (void)v; }

static rc_hook_post_fn g_applied;
static rc_hook_pre_fn g_frame;
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  (void)user;
  if (!strcmp(name, "volumes_apply")) g_applied = post;
  if (!strcmp(name, "game_frame")) g_frame = pre;
  return 0;
}

static int32_t g_binding[10];
uint64_t rc_addr(const char *name) {
  if (!strcmp(name, "profile_set_float")) return 0x2000;
  return strcmp(name, "input_binding") ? 0x1000 : (uint64_t)(uintptr_t)g_binding;
}

static int g_plays[4] = {1, 1, 1, 1};
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) {
  (void)n;
  if (!strcmp(name, "player_instrument")) return (uint64_t)g_plays[a[0]];
  if (strcmp(name, "profile_get_float")) return 0;
  *(float *)RC_HOST(a[2]) = strcmp(RC_HOST(a[1]), "BassVolume") ? 70 : 60;
  return 1;
}

static float g_set[5];
static int g_sets;
static float g_put[5];  // a volume put into the player's profile: Player 4's guitar, the one kept in players.txt
static int g_puts;
uint64_t rc_call_name_f(const char *name, const uint64_t *a, int n, uint32_t floats) {
  float v;
  uint32_t bits = (uint32_t)a[n - 1];
  memcpy(&v, &bits, sizeof v);
  CHECK(floats == 1u << (n - 1));
  if (!strcmp(name, "profile_set_float")) {
    CHECK(n == 3 && a[0] == 3 && !strcmp(RC_HOST(a[1]), "GuitarVolume"));
    g_put[a[0] + 1] = v;
    g_puts++;
    return 0;
  }
  int player = 0;
  CHECK(!strcmp(name, "tone_set_parameter") && n == 2);
  CHECK(sscanf(RC_HOST(*(const uint64_t *)RC_HOST(a[0])), "Mixer_Player%d", &player) == 1);
  CHECK(player == 3 || player == 4);
  g_set[player] = v;
  g_sets++;
  return 0;
}

static int g_playing = 4;
static const char *g_profile[4] = {"One", "Two", "Three", "Four"};
int rs_players_more(void) { return 2; }
int rs_players_playing(void) { return g_playing; }
int rs_players_input(int player) { return player == 2 ? 6 : 8; }
const char *rs_players_profile(int player) { return g_profile[player]; }
void rs_players_saved_set_volume(const char *profile, const char *key, float v) { (void)profile; (void)key; (void)v; }
void rs_players_saved_volume(const char *profile, const char *key, float *v) {
  if (!strcmp(profile, "Four") && !strcmp(key, "GuitarVolume")) *v = 25;
}

static void half_a_second(void) {
  static rc_ctx c;
  for (int i = 0; i < 30; i++) CHECK(!g_frame(&c, NULL));
}

int main(void) {
  static rc_ctx c;
  for (int k = 0; k < 10; k++) g_binding[k] = 5;
  rs_players_mixer_start();
  if (!g_applied || !g_frame) return printf("test_players_mixer: no hooks\n"), 1;
  g_set[3] = g_set[4] = -1;

  half_a_second();  // no input yet: silent, as a player of the game's whose cable isn't there
  CHECK(g_set[3] == 0 && g_set[4] == 0 && g_sets == 2);
  g_binding[4] = 6;
  half_a_second();
  CHECK(g_set[3] == 70 && g_set[4] == 0 && g_sets == 3);
  g_binding[7] = 8;
  half_a_second();
  CHECK(g_set[4] == 25 && g_sets == 4);  // the kept one, over the profile's
  CHECK(g_put[4] == 25 && g_puts == 1);   // and put into the profile, to be written with it
  half_a_second();
  CHECK(g_sets == 4);

  g_plays[2] = 2;  // a bass
  half_a_second();
  CHECK(g_set[3] == 60 && g_sets == 5);
  g_binding[4] = 5;  // pulled out
  g_applied(&c, NULL);  // and the game sets every volume
  CHECK(g_set[3] == 0 && g_set[4] == 25 && g_sets == 7);

  g_playing = 3;  // Player 4 is out: not theirs any more
  g_applied(&c, NULL);
  CHECK(g_sets == 8 && g_puts == 1);
  printf("test_players_mixer: %s\n", g_fail ? "FAILED" : "ok");
  return g_fail != 0;
}
