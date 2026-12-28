// scene_draw.c without a game: a stand-in for the runtime, a pipeline of clicks with views and cameras, on a guest with
// the Mac's pointers or, with -DGUEST32, Learn & Play's.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RC_MOD 1
#include "rc_mod.h"
#include "highway.h"
#include "../../../../../shims/opengl/src/rs_scene.h"
int rs_highway_of_camera(uint64_t camera);
int rs_scene_start(rs_scene_run_fn run);
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); exit(1); } } while (0)
uint64_t rc_slide;
#ifdef GUEST32
const int rc_guest_ptr_size = 4;
#else
const int rc_guest_ptr_size = 8;
#endif
const char *rc_target(void) { return "test"; }
static struct { const char *n; rc_hook_pre_fn pre; rc_hook_post_fn post; } H[8];
static int nh;
int rc_hook_add_order(const char *n, rc_hook_pre_fn a, rc_hook_post_fn b, void *u, int o) { H[nh].n = n, H[nh].pre = a, H[nh++].post = b; return 0; }
enum { PIPE = 0x48, LOWER = 0x100, VIEWS = 0x80, CAM = 0x40, PLACE = 0xd4, FR = 0x168 };
int64_t rc_off(const char *n) {
  static const struct { const char *n; int v; } o[] = {{"scene_pipeline", PIPE}, {"scene_click_lower", LOWER}, {"scene_click_views", VIEWS},
    {"scene_view_camera", CAM}, {"ni_world_translate", PLACE}, {"camera_frustum", FR}, {"frustum_offset", 0x20}};
  for (int i = 0; i < 7; i++) if (!strcmp(n, o[i].n)) return o[i].v;
  return RC_NO_OFF;
}
char *arena; static size_t used = 0x1000;
static char *make(size_t n) { char *p = arena + used; used += (n + 15) & ~15ul; return p; }
static uint64_t g(void *p) { return RC_GUEST(p); }
static void put(char *o, int off, void *p) { uint64_t v = g(p); memcpy(o + off, &v, (size_t)rc_guest_ptr_size); }
static char *holder, *pipe_, *holder_word;
uint64_t rc_call_name(const char *n, const uint64_t *a, int c) { CHECK(!strcmp(n, "input_apply_holder")); return g(holder); }
uint64_t rc_addr(const char *n) { return (uint64_t)(uintptr_t)holder_word - rc_slide; }
int rs_highway_follow(void) { return 0; }
int rs_highway_view(void) { return 0; }
static uint64_t cams[4];
int rs_highway_of_camera(uint64_t c) { for (int i = 0; i < 4; i++) if (cams[i] && cams[i] == c) return i; return -1; }
static char seen[64]; static rs_scene_view last;
static void run(const rs_scene_view *v, int ends) { char s[8]; snprintf(s, 8, "%c%d", ends ? 'e' : 'b', v->player); strcat(seen, s); last = *v; }
static char *camera(void) {
  char *c = make(0x200);
  // looking down -z from (1, 2, 10), up y, right x: columns look, up, right
  const float t[12] = {0, 0, 1, 0, 1, 0, -1, 0, 0, 1, 2, 10}, f[9] = {-.5f, .7f, .3f, -.4f, 1, 1000, 0, 0, .25f};
  memcpy(c + PLACE - 36, t, sizeof t), memcpy(c + FR, f, sizeof f); return c;
}
static char *click(char *cam) {
  char *k = make(0x200), *v = make(0x100), *e = make(32);
  put(k, VIEWS + rc_guest_ptr_size, e), put(e, 2 * rc_guest_ptr_size, v); if (cam) put(v, CAM, cam);
  return k;
}
static rc_ctx ctx;
static void pre(const char *n) { for (int i = 0; i < nh; i++) if (!strcmp(H[i].n, n) && H[i].pre) H[i].pre(&ctx, 0); }
static void post(const char *n) { for (int i = 0; i < nh; i++) if (!strcmp(H[i].n, n) && H[i].post) H[i].post(&ctx, 0); }
static void draw(const char *outer, const char *inner, char *k) {
  ctx.r[7] = (uint64_t)(uintptr_t)k; pre(outer);
  if (inner) ctx.r[7] = (uint64_t)(uintptr_t)k, pre(inner);
  strcat(seen, "<"); pre("scene_clip"); post("scene_clip"); post("scene_clip"); strcat(seen, ">");
  if (inner) post(inner);
  post(outer);
}
static int is(const char *s) { int ok = !strcmp(seen, s); if (!ok) fprintf(stderr, "seen %s, not %s\n", seen, s); seen[0] = 0; return ok; }
int main(void) {
  arena = malloc(1 << 20);
#ifdef GUEST32
  rc_slide = (uint64_t)(uintptr_t)arena;
#endif
  memset(arena, 0, 1 << 20);
  holder_word = make(16), holder = make(0x100), pipe_ = make(0x200); put(holder_word, 0, holder), put(holder, PIPE, pipe_);
  CHECK(!rs_scene_start(run)); CHECK(nh == (rc_guest_ptr_size == 8 ? 2 : 3));
  char *c0 = camera(), *c1 = camera(), *c2 = camera(), *room = click(c0), *one = click(c0), *up = click(c0), *low = click(c1), *third = click(c2), *none = click(0);
  cams[0] = g(c0), cams[1] = g(c1), cams[2] = g(c2);
  const int w = rc_guest_ptr_size;
  put(pipe_, LOWER - 3 * w, room), put(pipe_, LOWER - 2 * w, one), put(pipe_, LOWER - w, up), put(pipe_, LOWER, low);
  const char *hw = w == 8 ? "scene_click_draw" : "highway_click_draw";
  draw("scene_click_draw", 0, room); CHECK(is("<>"));
  draw(hw, 0, one); CHECK(is("<b0>e0"));
  draw(hw, 0, up), draw(hw, 0, low); CHECK(is("<b0>e0<b1>e1"));
  if (w == 4) { draw(hw, "scene_click_draw", low); CHECK(is("<b1>e1")); }
  draw("scene_click_draw", 0, third), draw("scene_click_draw", 0, none); CHECK(is("<b2>e2<>"));
  post("scene_clip"), post("scene_click_draw"); CHECK(is(""));
  ctx.r[7] = (uint64_t)(uintptr_t)one, pre(hw);  // a mod took the call: no end
  draw(hw, 0, one), seen[0] = 0, draw(hw, 0, one); CHECK(is("<b0>e0"));
  // the matrix against the plain way: the place on the frustum's sides, and the depth
  const float P[3] = {4, 5, -7}, deep = 17; float o[4] = {0};
  for (int k = 0; k < 4; k++) o[k] = P[0] * last.to_clip[k] + P[1] * last.to_clip[4 + k] + P[2] * last.to_clip[8 + k] + last.to_clip[12 + k];
  const float x = ((4 - 1) / deep + .5f) / 1.2f * 2 - 1, y = ((5 - 2) / deep + .4f) / .7f * 2 - 1 + .25f, z = 1000 * (deep - 1) / 999 / deep;
  CHECK(fabsf(o[3] - deep) < 1e-3f && fabsf(o[0] / deep - x) < 1e-4f && fabsf(o[1] / deep - (w == 8 ? y : -y)) < 1e-4f);
  CHECK(fabsf(o[2] / deep - (w == 8 ? z : 2 * z - 1)) < 1e-4f);
  CHECK(last.eye[2] == 10 && last.right[0] == 1 && last.up[1] == 1);
  puts("scene_draw: ok");
  return 0;
}
