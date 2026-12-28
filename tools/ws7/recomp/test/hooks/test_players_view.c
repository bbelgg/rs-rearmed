// The camera that Player 4's guitar gets for the glow of its strings (overrides/mods/players_view.c), as their part of
// the song turns its own on: which part's, with which camera and name, and nothing for the three the game does itself,
// without a game.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mods/players_view.c"  // with its own names here: whose camera is whose is told by the song's calls otherwise

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

const int rc_guest_ptr_size = 8;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
void rs_mods_logf(const char *fmt, ...) { (void)fmt; }
void *rc_guest_alloc(size_t size) { return calloc(1, size); }
int rc_edit_is_on(const char *group) { (void)group; return 1; }
int rc_mid_add_name(const char *name, rc_mid_fn fn, void *user) { (void)name; (void)fn; (void)user; return -1; }
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  (void)name; (void)pre; (void)post; (void)user;
  return 0;
}
uint64_t rc_addr(const char *name) { (void)name; return 0x1000; }
uint64_t rc_call_guest(uint64_t at, const uint64_t *a, int n, const uint64_t *d, int nd, uint64_t *x) {
  (void)at; (void)a; (void)n; (void)d; (void)nd; (void)x;
  return 0;
}
uint64_t rc_call_name_regs(const char *name, const uint64_t *a, int n, const uint64_t regs[8], uint32_t mask) {
  (void)name; (void)a; (void)n; (void)regs; (void)mask;
  return 0;
}
int rs_players_more(void) { return RS_PLAYERS_MORE; }
int rs_players_of_game_id(int id) { return id - 1; }
int rs_players_scene(void) { return 0; }
int rs_players_working(void) { return 0; }
void rs_players_closer(int player, uint64_t camera, const rs_players_cell *cell, float own[4]) {
  (void)player; (void)camera; (void)cell; (void)own;
}
void rs_players_camera_song(void) {}
void rs_players_camera_start(void) {}
void rs_players_colours_read(void) {}
void rs_players_colours_start(void) {}
void rs_players_text_start(void) {}
int rs_players_skyline_start(void) { return 1; }

int64_t rc_off(const char *name) {
  static const struct { const char *name; int64_t off; } OFF[] = {
      {"part_camera_id", 8}, {"camera_record_camera", 0x10}, {"camera_record_refs", 0}, {"efd_str_size", 0x10},
      {"efd_str_inline", 0x18}, {"service_find_slot", 3}, {"object_query_slot", 4}};
  for (size_t i = 0; i < sizeof OFF / sizeof *OFF; i++)
    if (!strcmp(name, OFF[i].name)) return OFF[i].off;
  return 0x20;
}

// The service that keeps the cameras by their entities: one for each of the ids 71 to 74
static struct { int32_t refs, pad; uint64_t unused, camera; } g_record[4];
static uint64_t g_service = 0x5000;
uint64_t ov_vcall_n(uint64_t object, int slot, const uint64_t *a, int n) {
  (void)object;
  if (slot == 3) return 0x4000;  // the service's holder
  if (slot != 4 || n < 3) return 0;
  *(uint64_t *)(uintptr_t)a[2] = g_service;  // (the object, what is asked for, where to)
  return 1;
}

static uint64_t g_guitar_at = 0x9000;
uint64_t rs_players_guitar(int player) { return g_guitar_at ? g_guitar_at + (uint64_t)player : 0; }

static struct { int n; uint64_t guitar, camera; char name[32]; } g_given;
uint64_t rc_call_name(const char *name, const uint64_t *a, int n) {
  (void)n;
  if (!strcmp(name, "service_manager")) return 0x3000;
  if (!strcmp(name, "camera_find")) {
    const uint64_t id = *(const uint64_t *)(uintptr_t)a[2];
    if (id >= 71 && id <= 74) {
      g_record[id - 71].refs++;
      *(uint64_t *)(uintptr_t)a[0] = (uint64_t)(uintptr_t)&g_record[id - 71];
    }
  } else if (!strcmp(name, "guitar_camera")) {
    const uint64_t *s = (const uint64_t *)(uintptr_t)a[2];
    g_given.n++, g_given.guitar = a[0], g_given.camera = a[1];
    // the game's string: its text, and its end, which is not the string's own place
    snprintf(g_given.name, sizeof g_given.name, "%.*s", (int)(s[2] - s[0]), (const char *)(uintptr_t)s[0]);
    CHECK(s[3] >= s[2] && s[3] != a[2] + 0x10);
  }
  return 0;
}

// The part whose camera has the id turns it on
static int turned_on(uint64_t id) {
  static uint64_t part[2];
  part[1] = id;
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)part;
  memset(&g_given, 0, sizeof g_given);
  CHECK(!before_camera_on(&c, NULL));  // the game's own goes on
  return g_given.n;
}

int main(void) {
  for (int i = 0; i < 4; i++) g_record[i].refs = 1, g_record[i].camera = 0x7000 + (uint64_t)i;
  g_v[0].camera = 73, g_v[1].camera = 74;
  g_players = 4;
  CHECK(!turned_on(74));  // before the picture is made for them
  g_mem = rc_guest_alloc(SIZE);
  g_players = 0;
  CHECK(!turned_on(74));  // no song for more than two
  g_players = 4;

  CHECK(turned_on(74) == 1);
  CHECK(g_given.guitar == 0x9003 && g_given.camera == 0x7003 && !strcmp(g_given.name, "GamePlaysong"));
  CHECK(g_record[3].refs == 1);  // the record's reference is given back
  for (uint64_t id = 71; id < 74; id++) CHECK(!turned_on(id));  // the game does these
  CHECK(!turned_on(0));

  g_v[1].camera = 75;  // no camera is there yet
  CHECK(!turned_on(75));
  g_v[1].camera = 74;
  g_guitar_at = 0;  // nor a guitar
  CHECK(!turned_on(74));
  g_guitar_at = 0x9000;
  g_players = 3;  // Player 4's camera of a song before
  CHECK(!turned_on(74));
  g_players = 4;
  g_v[1].camera = 0;
  CHECK(!turned_on(0) && !turned_on(74));

  printf(g_fail ? "test_players_view: %d FAILED\n" : "test_players_view: passed\n", g_fail);
  return g_fail != 0;
}
