// The tuner and the calibration page of players 3 and 4 (overrides/mods/players_tuner.c), without a game: the turn of
// players 3 and 4 begun, Calibrate pressed in it, the page made theirs (its inputs and the names of its parameters),
// whose profile its work asks for, and the game's save of a profile, which is aside from that work and saves two; and
// where the necks of all four are in the picture as a turn of players 3 and 4 begins and ends, and that the song's
// notes light no string of theirs in it.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mid.h"
#include "rc_mod.h"

#include "mods/mods_shared.h"
#include "mods/players.h"
#include "mods/players_song.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

const int rc_guest_ptr_size = 8;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
void rs_mods_logf(const char *fmt, ...) { (void)fmt; }
void *rc_guest_alloc(size_t size) { return calloc(1, size); }
uint64_t ov_vcall_n(uint64_t obj, int slot, const uint64_t *args, int nargs) {
  (void)obj; (void)slot; (void)args; (void)nargs;
  return 0;
}
uint64_t rc_call_guest(uint64_t fn, const uint64_t *ints, int nint, const uint64_t *xmm, int nxmm, uint64_t *xmm0) {
  (void)fn; (void)ints; (void)nint; (void)xmm; (void)nxmm; (void)xmm0;
  return 0;
}
uint64_t rc_call_name_regs(const char *name, const uint64_t *args, int nargs, const uint64_t regs[8], uint32_t mask) {
  (void)name; (void)args; (void)nargs; (void)regs; (void)mask;
  return 0;
}
// Learn & Play's mid points: none on the Mac
int rc_mid_add_name(const char *name, rc_mid_fn fn, void *user) { (void)name; (void)fn; (void)user; return -1; }
int rc_mid_value(int point, const char *value) { (void)point; (void)value; return -1; }
int rc_mid_cont(int point, const char *cont) { (void)point; (void)cont; return -1; }
uint64_t rc_mid_get(const rc_mid_frame *f, int value) { (void)f; (void)value; return 0; }
void rc_mid_set(rc_mid_frame *f, int value, uint64_t v) { (void)f; (void)value; (void)v; }
static uint64_t g_stages_in;  // what the stages' own "has it come" answers
static uint64_t g_holder_at, g_spawner[8];  // what holds the game's services, once there is one; the part at work
static uint64_t g_holder[8] = {[4] = (uint64_t)(uintptr_t)g_spawner};
static char g_put[200];  // the guitars that were put somewhere, each with the part at work, and the glows made again
static void put(const char *what, int player) {
  const size_t n = strlen(g_put);
  snprintf(g_put + n, sizeof g_put - n, "%s%d>%d ", what, player, (int)(int32_t)g_spawner[4]);
}
#define GUITAR 0x9000
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) {
  (void)n;
  if (!strcmp(name, "input_apply_holder")) return g_holder_at;
  if (!strcmp(name, "game_part_set")) g_spawner[4] = a[1];
  if (!strcmp(name, "guitar_group_now")) put("", (int)(a[0] - GUITAR) + 1);
  return strcmp(name, "ui_stage_in") ? 0 : g_stages_in;
}

// the game's objects: the tuner manager (with a tuner in its first place), the stage, the calibration page
static uint8_t g_manager[0x100], g_tuner[0x100], g_stage[0x400], g_page[0x1000];
static uint64_t g_manager_at = (uint64_t)(uintptr_t)g_manager;
uint64_t rc_addr(const char *name) { return strcmp(name, "tuner_manager") ? 0x1000 : (uint64_t)(uintptr_t)&g_manager_at; }
int64_t rc_off(const char *name) {
  static const struct { const char *name; int64_t off; } OFF[] = {
      {"tuner_manager_tuners", 0x10}, {"tuner_stage_ended", 0x100}, {"tuner_manager_split_before", 0x40},
      {"ui_stage_state", 0x110}, {"ui_stage_data", 0x118}, {"player_tuner_live", 0x8}, {"player_tuner_guitar", 0x10},
      {"player_tuner_ready", 0x9},
      {"part_light_part", 0x10}, {"song_part_player", 0xc},
      {"calibration_inputs", 0x440}, {"calibration_names", 0x280}, {"calibration_names_size", 0xe0},
      {"calibration_two", 0x4b4}, {"efd_str_size", 0x10}, {"efd_str_inline", 0x18}};
  for (size_t i = 0; i < sizeof OFF / sizeof *OFF; i++)
    if (!strcmp(name, OFF[i].name)) return OFF[i].off;
  return 0x20;
}

static struct { const char *name; rc_hook_pre_fn pre; rc_hook_post_fn post; void *user; } g_hook[64];
static int g_hooks;
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  g_hook[g_hooks].name = name, g_hook[g_hooks].pre = pre, g_hook[g_hooks].post = post, g_hook[g_hooks].user = user;
  g_hooks++;
  return 0;
}
static int pre(const char *name, rc_ctx *c) {
  for (int i = 0; i < g_hooks; i++)
    if (!strcmp(g_hook[i].name, name) && g_hook[i].pre) return g_hook[i].pre(c, g_hook[i].user);
  return 0;
}
static void post(const char *name, rc_ctx *c) {
  for (int i = 0; i < g_hooks; i++)
    if (!strcmp(g_hook[i].name, name) && g_hook[i].post) g_hook[i].post(c, g_hook[i].user);
}

static int g_in_song;  // how many play it, 0: none is on
int rs_players_in_song(void) { return g_in_song; }
int rs_players_scene(void) { return 1; }
int rs_players_playing(void) { return 4; }
int rs_players_input(int player) { return player == 2 ? 6 : player == 3 ? 8 : -1; }
const char *rs_players_input_name(int player) { (void)player; return "an input"; }
const char *rs_players_profile(int player) { (void)player; return "A profile"; }
const char *rs_players_arrangement(int player, const char *id) { (void)player; (void)id; return NULL; }
int rs_players_game_id(int player) { return player + 1; }
static int g_guitars;  // how many of the four have one
uint64_t rs_players_guitar(int player) { return player < g_guitars ? GUITAR + (uint64_t)player : 0; }
void rs_players_guitars_ask(int n) { (void)n; }
void rs_players_view_glow(int player) { put("glow", player + 1); }
void rs_players_instruments(void) {}
void rs_players_view_empty(int i) { (void)i; }
void rs_players_view_tuner(int on) { (void)on; }

// The page's names as its maker writes them: a string each, its text outside
static char g_text[2][7][40];
static void names_made(void) {
  static const char *const NAME[7] = {"P%d_InputVol_CalibrationSwell", "P%d_InputVol_Calibration",
                                      "P%d_InputVol_Calibration_Return", "P%d_NoiseFloor", "InputCalibrate_Start_P%d",
                                      "InputCalibrate_Stop_P%d", "InputCalibrate_Full_P%d"};
  for (int i = 0; i < 2; i++)
    for (int k = 0; k < 7; k++) {
      snprintf(g_text[i][k], sizeof g_text[i][k], NAME[k], i + 1);
      rs_game_string_over((rs_game_string *)(void *)(g_page + 0x280 + i * 0xe0 + k * 0x20), g_text[i][k], 40);
    }
}

// (&out, database, player) -> the player whose profile is asked for, as the hook leaves it
static uint32_t asked(uint32_t player) {
  rc_ctx c = {0};
  c.r[2] = player;
  pre("profile_of_player", &c);
  return (uint32_t)c.r[2];
}

// A frame of the light on the strings of the part of `player` is let go
static int unlit(uint32_t player) {
  static uint8_t light[0x20], part[0x20];
  memcpy(light + 0x10, &(uint64_t){(uint64_t)(uintptr_t)part}, 8);
  memcpy(part + 0xc, &player, 4);
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)light;
  return pre("part_strings_light", &c);
}

int main(void) {
  rs_players_tuner_start();
  rc_ctx c = {0};
  memcpy(g_manager + 0x10, &(uint64_t){(uint64_t)(uintptr_t)g_tuner}, 8);
  CHECK(asked(0) == 0);  // nothing of ours at work

  // "has it come" with both tuners there, or one gone that hasn't ended: the game's own answer
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  CHECK(pre("tuner_stage_in", &c) == 0);
  // Player 2 was left out: the stages' answer, and a wait for Player 1's tuner alone
  g_stage[0x101] = 1, g_stages_in = 2;
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  CHECK(pre("tuner_stage_in", &c) == 1 && c.r[0] == 1);
  g_tuner[0x9] = 1;
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  CHECK(pre("tuner_stage_in", &c) == 1 && c.r[0] == 2);
  g_stages_in = 1;
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  CHECK(pre("tuner_stage_in", &c) == 1 && c.r[0] == 1);
  g_stage[0x101] = 0, g_tuner[0x9] = 0, g_stages_in = 0;
  memset(&c, 0, sizeof c);

  // a frame of the stage before it is on the screen (made, and waiting to come): its end waits, and ours don't begin
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  memcpy(g_stage + 0x110, &(uint32_t){0x11}, 4);
  pre("tuner_stage_update", &c);
  CHECK(pre("tuner_stage_complete", &c) == 1 && asked(0) == 0);
  post("tuner_stage_update", &c);
  // it has come; then, as it comes back from under Skip Tuner's question (popped), its end is not put off: the
  // stage's first pair has ended, and ours begin
  memcpy(g_stage + 0x110, &(uint32_t){0x12}, 4);
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  pre("tuner_stage_update", &c);
  post("tuner_stage_update", &c);
  memcpy(g_stage + 0x110, &(uint32_t){0x9}, 4);
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  pre("tuner_stage_update", &c);
  CHECK(asked(0) == 0);
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  CHECK(pre("tuner_stage_complete", &c) == 1);
  CHECK(asked(0) == 2 && asked(1) == 3);
  post("tuner_stage_update", &c);
  memset(g_stage + 0x110, 0, 4);
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  pre("tuner_stage_update", &c);
  CHECK(asked(0) == 2 && asked(1) == 3);
  post("tuner_stage_update", &c);
  CHECK(asked(0) == 0);  // outside the stage's work

  // Calibrate, and the page as it takes its data
  c.r[7] = (uint64_t)(uintptr_t)g_stage;
  pre("tuner_stage_button", &c);
  post("tuner_stage_button", &c);
  pre("tuner_stage_leave", &c);
  post("tuner_stage_leave", &c);
  names_made();
  uint32_t *inputs = (uint32_t *)(void *)(g_page + 0x440);
  inputs[0] = 0, inputs[1] = 2;
  g_page[0x4b4] = 1;
  c.r[7] = (uint64_t)(uintptr_t)g_page;
  pre("calibration_load", &c);
  post("calibration_load", &c);
  CHECK(inputs[0] == 6 && inputs[1] == 8);
  CHECK(!strcmp(g_text[0][0], "P3_InputVol_CalibrationSwell") && !strcmp(g_text[1][3], "P4_NoiseFloor"));
  CHECK(!strcmp(g_text[0][4], "InputCalibrate_Start_P3") && !strcmp(g_text[1][6], "InputCalibrate_Full_P4"));
  CHECK(g_page[0x4b4] == 1);  // four: the page for two

  // its work asks for the profiles of 2 and 3, but a save made from there gets the game's own
  pre("calibration_update", &c);
  CHECK(asked(0) == 2 && asked(1) == 3);
  pre("profile_save_now", &c);
  CHECK(asked(0) == 0 && asked(1) == 1);
  post("profile_save_now", &c);
  CHECK(asked(0) == 2);
  post("calibration_update", &c);
  CHECK(asked(0) == 0);

  // the saves are two: one asked for player 2 or 3 is let go, the game's own go on
  c.r[7] = 0x1000, c.r[6] = 2;
  CHECK(pre("profile_save", &c) == 1);
  c.r[7] = 0x1000, c.r[6] = 0;
  CHECK(pre("profile_save", &c) == 0);

  // the page goes; the page made later, with no button of ours before it, is the game's
  c.r[7] = (uint64_t)(uintptr_t)g_page;
  pre("calibration_leave", &c);
  post("calibration_leave", &c);
  names_made();
  inputs[0] = 0, inputs[1] = 2;
  pre("calibration_load", &c);
  post("calibration_load", &c);
  CHECK(inputs[0] == 0 && inputs[1] == 2 && !strcmp(g_text[0][1], "P1_InputVol_Calibration"));
  pre("calibration_update", &c);
  CHECK(asked(0) == 0);
  post("calibration_update", &c);

  // The necks of the game's two leave the halves of the picture for the turn of ours, and are back in them as it ends;
  // in a song's pause menu ours, which are the song's, go back to their own pictures too, and the glow of their
  // strings is made again there. The part at work is as it was
  g_guitars = 4, g_holder_at = (uint64_t)(uintptr_t)g_holder, g_spawner[4] = 7;
  for (g_in_song = 0; g_in_song <= 4; g_in_song += 4) {
    for (int turn = 0; turn < 2; turn++) {
      *g_put = 0;
      c.r[7] = (uint64_t)(uintptr_t)g_stage;
      CHECK(pre("tuner_stage_complete", &c) == !turn);
      CHECK(!strcmp(g_put, !turn ? "1>3 2>4 " : g_in_song ? "3>3 glow3>3 4>4 glow4>4 1>1 2>2 " : "1>1 2>2 "));
      CHECK(g_spawner[4] == 7);
      CHECK(!unlit(0) && !unlit(1) && unlit(2) == !turn && unlit(3) == !turn);  // the game knows its own two
    }
    c.r[7] = (uint64_t)(uintptr_t)g_stage;
    pre("tuner_stage_leave", &c);
    post("tuner_stage_leave", &c);
  }

  printf("test_players_tuner: %s\n", g_fail ? "FAILED" : "ok");
  return g_fail != 0;
}
