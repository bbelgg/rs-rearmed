// The mods' drawing in the highways' scenes (shims/include/rs_render.h, version 2): when the game draws a player's
// highway, and by which camera. What is drawn, and how, is the renderer's (shims/opengl/src/rs_scene.c). One source for
// both editions, built as a mod is. No hook is added before a mod asks.
//
// A highway is one render click of the game's pipeline: the target is set and cleared, the click gives each of its views
// the camera and the part of the screen, then the box for what is seen of it (scene_clip), and has the view draw. So the
// first box of a highway's click is the moment before anything of that highway is drawn, and the click's end the moment
// after all of it, with the notes' depth still there: the next click clears it.
//
// Whose it is comes from the camera of the click's view, which is a song camera (highway_view.c). The room behind can be
// seen by the same one, so of the pipeline's own clicks only the three of the highways count: the one player's, the upper
// half's and the lower's, one after another in it. Those of players 3 and 4 are the app's (players_view.c), with cameras
// nothing else has.
#include <string.h>

#include "highway.h"
#include "players_game.h"
#include "rc_mod.h"

#include "../../../../../shims/opengl/src/rs_scene.h"

#define GAME_PLAYERS 2  // whose highways are clicks of the game's own
#define HIGHWAYS 3      // of those clicks

// Learn & Play's Direct3D 9 layer gives OpenGL its state only as it draws. on 1: it does so now, and is held; 0: let go
// again. 0, or -1 when there is no device. (win-x86/shims/d3d9/d3d9_device.c has the real one; the Mac game's OpenGL
// calls are the renderer's own, so there is nothing to do.)
__attribute__((weak)) int d3d9_scene(int on) { (void)on; return 0; }

static rs_scene_run_fn g_run;
static struct {
  uint64_t click;  // that is being drawn, 0: none
  int inner;       // Learn & Play's own click may draw by the plain one's function: that one's end isn't the end
  int waits;       // for its first box
  int on;          // it is a highway, and the mods have drawn
  rs_scene_view view;
} g_now;

static float number(uint64_t object, int64_t off) {
  float f;
  memcpy(&f, (const char *)RC_HOST(object) + off, sizeof f);
  return f;
}

// The camera of a click's first view. Its views are a list of the engine's: a table of its own, then the first entry,
// whose words are the next, the one before and the view
static uint64_t camera_of(uint64_t click) {
  const uint64_t entry = rs_g_at(click, RC_OFF(scene_click_views) + rc_guest_ptr_size);
  const uint64_t view = entry ? rs_g_at(entry, 2 * rc_guest_ptr_size) : 0;
  return view ? rs_g_at(view, RC_OFF(scene_view_camera)) : 0;
}

static int highway_of(uint64_t click, uint64_t camera) {
  const int player = camera ? rs_highway_of_camera(camera) : -1;
  if (player < 0 || player >= GAME_PLAYERS) return player;
  const uint64_t holder = rs_g_holder(), pipe = holder ? rs_g_at(holder, RC_OFF(scene_pipeline)) : 0;
  for (int k = 0; pipe && k < HIGHWAYS; k++)
    if (rs_g_at(pipe, RC_OFF(scene_click_lower) - k * rc_guest_ptr_size) == click) return player;
  return -1;
}

// What the camera sees, as the game's renderer makes it of the same numbers: the way it looks, up and right, its place,
// the frustum's sides at a depth of 1, and how far the picture is moved. The depth is Direct3D's on both, 0 to w: the Mac
// game hands that to OpenGL as it is, and Learn & Play's Direct3D layer makes OpenGL's -w to w of it and has its targets'
// first row at the top
static int see(uint64_t camera, rs_scene_view *v) {
  float turn[9], look[3], edge[6], move[2];
  const int64_t place = RC_OFF(ni_world_translate), frustum = RC_OFF(camera_frustum);
  for (int i = 0; i < 9; i++) turn[i] = number(camera, place + (i - 9) * 4);
  for (int i = 0; i < 3; i++)
    look[i] = turn[i * 3], v->up[i] = turn[i * 3 + 1], v->right[i] = turn[i * 3 + 2], v->eye[i] = number(camera, place + i * 4);
  for (int i = 0; i < 6; i++) edge[i] = number(camera, frustum + i * 4);
  for (int i = 0; i < 2; i++) move[i] = number(camera, frustum + RC_OFF(frustum_offset) + (i - 1) * 4);
  const float wide = edge[1] - edge[0], high = edge[2] - edge[3], deep = edge[5] - edge[4];
  if (!(wide > 0) || !(high > 0) || !(deep > 0)) return -1;
  const int lp = !RS_G64();
  const float down = lp ? -1 : 1, far = edge[5] / deep, x = move[0] - (edge[1] + edge[0]) / wide,
              y = move[1] - (edge[2] + edge[3]) / high;
  float *m = v->to_clip;
  for (int i = 0; i < 3; i++) {
    m[i * 4] = 2 / wide * v->right[i] + x * look[i];
    m[i * 4 + 1] = down * (2 / high * v->up[i] + y * look[i]);
    m[i * 4 + 2] = far * look[i];
    m[i * 4 + 3] = look[i];
  }
  for (int k = 0; k < 4; k++) m[12 + k] = -(m[k] * v->eye[0] + m[4 + k] * v->eye[1] + m[8 + k] * v->eye[2]);
  m[14] -= edge[4] * far;
  for (int i = 0; lp && i < 4; i++) m[i * 4 + 2] = 2 * m[i * 4 + 2] - m[i * 4 + 3];
  return 0;
}

static int before_click(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  const uint64_t click = RS_G_ARG(a);
  if (click && click == g_now.click && g_now.waits) {
    g_now.inner++;
    return 0;
  }
  g_now.click = click, g_now.inner = 0, g_now.waits = click != 0, g_now.on = 0;
  return 0;
}

static void after_box(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (!g_now.waits) return;
  g_now.waits = 0;
  const uint64_t camera = camera_of(g_now.click);
  g_now.view.player = highway_of(g_now.click, camera);
  if (g_now.view.player < 0 || see(camera, &g_now.view) || d3d9_scene(1)) return;
  g_run(&g_now.view, 0);
  d3d9_scene(0);
  g_now.on = 1;
}

static void after_click(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (!g_now.click) return;
  if (g_now.inner) {
    g_now.inner--;
    return;
  }
  if (g_now.on && !d3d9_scene(1)) {
    g_run(&g_now.view, 1);
    d3d9_scene(0);
  }
  g_now.click = 0, g_now.waits = g_now.on = 0;
}

int rs_scene_start(rs_scene_run_fn run) {
  g_run = run;
  if (rs_highway_follow() || rs_highway_view() || !RC_HAS_OFF(scene_pipeline) || !RC_HAS_OFF(scene_click_lower) ||
      !RC_HAS_OFF(scene_click_views) || !RC_HAS_OFF(scene_view_camera) || !RC_HAS_OFF(ni_world_translate) ||
      !RC_HAS_OFF(camera_frustum) || !RC_HAS_OFF(frustum_offset)) return -1;
  // before players_view.c's, which takes the box of players 3 and 4 away at the click's end
  return rc_hook_add_order("scene_click_draw", before_click, after_click, NULL, -100) ||
                 (!RS_G64() && rc_hook_add_order("highway_click_draw", before_click, after_click, NULL, -100)) ||
                 rc_hook_add_order("scene_clip", NULL, after_box, NULL, -100) ? -1 : 0;
}
