// The order of what is see-through in the optimized view (overrides/mods/players_camera.c): the way a camera put
// straight looks, as the Mac game's renderer returns it and as the hook puts it right, without a game.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "mods/players_camera.c"

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

const int rc_guest_ptr_size = 8;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
static int g_players = 4;
int rs_players_in_song(void) { return g_players; }
int rs_players_layout(int players, int player, rs_players_cell *cell) { (void)players; (void)player; (void)cell; return 0; }
void rs_mods_logf(const char *fmt, ...) { (void)fmt; }
int64_t rc_off(const char *name) { return !strcmp(name, "ni_world_scale") ? 48 : !strcmp(name, "renderer_view") ? 16 : 0; }
static rc_hook_pre_fn g_pre;
static rc_hook_post_fn g_post;
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  (void)user;
  if (!strcmp(name, "renderer_camera")) g_pre = pre, g_post = post;
  return 0;
}

// A camera's transform, a row of three for each axis of the world: the way it looks, up and right; then its place
static const float g_game[12] = {-.9913f, -.0862f, .0999f, .0995f, .0133f, .9949f, -.0865f, .9962f, -.0046f, 60, 1970, 20};

// What the game's renderer has of a camera and returns of it, its rows for its columns
static void game_returns(const float *w, float *view, float *look) {
  for (int i = 0; i < 3; i++)
    view[i * 4] = w[i * 3 + 2], view[i * 4 + 1] = w[i * 3 + 1], view[i * 4 + 2] = w[i * 3], view[i * 4 + 3] = w[9 + i];
  memcpy(look, view + 8, 3 * sizeof *look);
}

static float deep(const float *look, float along) { return along * look[0] + 1969.2f * look[1] - 5.98f * look[2] + 9e5f; }

static void asked(const float *w, float *look) {
  static float renderer[32];
  float place[3];
  rc_ctx c = {0};
  c.r[7] = (uint64_t)(uintptr_t)renderer, c.r[6] = (uint64_t)(uintptr_t)place, c.r[2] = (uint64_t)(uintptr_t)look;
  if (g_pre) g_pre(&c, NULL);
  game_returns(w, renderer + 4, look);
  if (g_post) g_post(&c, NULL);
}

int main(void) {
  rs_players_camera_start();
  CHECK(g_pre && g_post);
  static float camera[16];
  const rs_players_cell cell = {.view = {0, .5f, 1, .5f}};
  memcpy(camera, g_game, sizeof g_game);
  g_c[1].known = 1, g_c[1].way = 1, g_c[1].scale = 1, g_c[1].line[0] = -16, g_c[1].zero = 1970;
  g_c[1].place.reach = 4;
  float own[4], look[3], as[3];
  rs_players_closer(1, (uint64_t)(uintptr_t)camera, &cell, own);
  CHECK(camera[3] == 0 && camera[8] == 0 && fabsf(camera[5]) == 1);  // straight

  // as the game has it, two boxes of one highway are as deep as each other
  float view[12];
  game_returns(camera, view, as);
  CHECK(deep(as, -23.4f) == deep(as, -46.8f));
  // and with the hook the one further on is deeper, by as much as it is
  asked(camera, look);
  CHECK(look[0] == camera[0] && look[1] == 0 && look[2] == camera[6]);
  CHECK(deep(look, -46.8f) - deep(look, -23.4f) > 20);

  // another camera, and all of them out of a song, stay as the game has them
  game_returns(g_game, view, as), asked(g_game, look);
  CHECK(!memcmp(look, as, sizeof look));
  g_players = 0, game_returns(camera, view, as), asked(camera, look);
  CHECK(!memcmp(look, as, sizeof look));
  printf("players_camera: %s\n", g_fail ? "FAILED" : "ok");
  return g_fail != 0;
}
