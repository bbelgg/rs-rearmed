// The numbers of the guitar's delay in the sound engine (overrides/mods/guitar_delay.c), without a game: which switch
// asks for which hook point, whose effect is told apart by its settings, and what is put over what the game copied.
// Built for both games' pointers (GUEST: 8, or 4 for Learn & Play's).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mod.h"

#include "mods/guitar_delay.h"
#include "mods/mods_shared.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

const int rc_guest_ptr_size = GUEST;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
static int g_lines;
void rs_mods_logf(const char *fmt, ...) { (void)fmt, g_lines++; }
int rs_mods_env_on(const char *name, int dflt) {
  const char *e = getenv(name);
  return e && *e ? *e != '0' : dflt;
}

enum { TYPE = GUEST == 8 ? 0x3c : 0x20, AHEAD = GUEST == 8 ? 0x1c : 0x18, ATTACK = GUEST == 8 ? 0x10 : 0xc };
uint64_t rc_addr(const char *name) { return (void)name, 0; }
int64_t rc_off(const char *name) {
  if (!strcmp(name, "ak_action_type")) return TYPE;
  if (!strcmp(name, "ak_limiter_ahead")) return AHEAD;
  if (!strcmp(name, "ak_expander_attack")) return ATTACK;
  CHECK(!"an offset the test does not know");
  return RC_NO_OFF;
}
typedef struct { const char *name; rc_hook_pre_fn pre; rc_hook_post_fn post; } point;
static point g_points[3] = {{"ak_action_delay"}, {"ak_limiter_settings"}, {"ak_expander_settings"}};
enum { DELAY, LIMITER, GATE };
static int g_none;  // the game has no such point
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  (void)user;
  if (g_none) return -1;
  for (int i = 0; i < 3; i++)
    if (!strcmp(name, g_points[i].name)) return g_points[i].pre = pre, g_points[i].post = post, 0;
  CHECK(!"a hook point the test does not know");
  return -1;
}

// A call of the game's with its hooks round it: the settings' copy, the block's floats from the third field on
static void call(const point *p, rc_ctx *c, void (*game)(rc_ctx *)) {
  if (p->pre) CHECK(!p->pre(c, NULL));
  game(c);
  if (p->post) p->post(c, NULL);
}
static uint8_t g_effect[0x40];
static float g_block[6];
static uint32_t g_size;
static int g_at;
static void copies(rc_ctx *c) { memcpy(g_effect + g_at - 8, g_block, g_size < 20 ? g_size : 20), c->r[0] = 1; }
static float settings(int which, float threshold, float ratio, float third, float release, uint32_t size) {
  rc_ctx c;
  uint64_t stack[2] = {0};
  memset(&c, 0, sizeof c), memset(g_effect, 0, sizeof g_effect);
  g_block[0] = threshold, g_block[1] = ratio, g_block[2] = third, g_block[3] = release, g_block[4] = 1;
  g_at = which == LIMITER ? AHEAD : ATTACK, g_size = size;
  c.r[4] = (uint64_t)(uintptr_t)stack, c.r[7] = (uint64_t)(uintptr_t)g_effect, c.r[6] = (uint64_t)(uintptr_t)g_block, c.r[2] = size;
  call(&g_points[which], &c, copies);
  float out[5];
  memcpy(out, g_effect + g_at - 8, sizeof out);
  CHECK(c.r[0] == 1 && g_block[2] == third);                                      // the bank's own stays
  if (size >= 20) CHECK(out[0] == threshold && out[1] == ratio && out[3] == release && out[4] == 1);  // and the rest
  return out[2];
}
static uint32_t g_delay;
static void waits(rc_ctx *c) { c->r[0] = g_delay; }
static uint32_t delay(uint16_t type, uint32_t samples) {
  rc_ctx c;
  uint64_t stack[2] = {0};
  uint8_t action[0x60] = {0};
  memset(&c, 0, sizeof c);
  memcpy(action + TYPE, &type, sizeof type);
  c.r[4] = (uint64_t)(uintptr_t)stack, c.r[7] = (uint64_t)(uintptr_t)action, g_delay = samples;
  call(&g_points[DELAY], &c, waits);
  return (uint32_t)c.r[0];
}
static int start(const char *guitar, const char *limiters, const char *gate, const char *last) {
  for (int i = 0; i < 3; i++) g_points[i].pre = NULL, g_points[i].post = NULL;
  setenv("RS_AUDIO_GUITAR_START", guitar, 1), setenv("RS_AUDIO_GUITAR_LIMITERS", limiters, 1);
  setenv("RS_AUDIO_GUITAR_GATE", gate, 1), setenv("RS_AUDIO_LAST_LIMITER", last, 1);
  g_lines = 0;
  return rs_guitar_delay_start();
}
#define ONE_AHEAD(t, r) (settings(LIMITER, t, r, 0.001f, 0.1f, 24) == RS_LIMITER_AHEAD)
#define AS_IT_IS(t, r) (settings(LIMITER, t, r, 0.001f, 0.1f, 24) == 0.001f)

int main(void) {
  // off: no hook, no line
  CHECK(start("", "", "", "") && !g_lines && !g_points[DELAY].post && !g_points[LIMITER].post && !g_points[GATE].post);
  CHECK(start("0", "0", "0", "0") && !g_lines && !g_points[DELAY].post && !g_points[LIMITER].post && !g_points[GATE].post);

  // the guitar's start, and nothing else that waits: another action, another wait
  CHECK(start("1", "", "", "") && g_lines == 1 && g_points[DELAY].post && !g_points[LIMITER].post && !g_points[GATE].post);
  CHECK(delay(0x403, 480) == 512 && delay(0x403, 0) == 0 && delay(0x403, 4800) == 4800 && delay(0x102, 480) == 480);
  CHECK(RS_GUITAR_START % 256 == 0);

  // the guitar's two limiters without the last, and the last without the guitar's
  CHECK(start("", "1", "", "") && !g_points[DELAY].post && g_points[LIMITER].post && !g_points[GATE].post);
  CHECK(ONE_AHEAD(-8, 50) && ONE_AHEAD(-0.1f, 10) && AS_IT_IS(-0.5f, 50) && AS_IT_IS(-8, 10) && AS_IT_IS(-12, 50));
  CHECK(settings(LIMITER, -8, 50, 0.01f, 0.1f, 24) == 0.01f);  // another look-ahead than the game's
  CHECK(start("", "", "", "1") && g_points[LIMITER].post);
  CHECK(AS_IT_IS(-8, 50) && AS_IT_IS(-0.1f, 10) && ONE_AHEAD(-0.5f, 50));
  CHECK(start("", "1", "", "1") && ONE_AHEAD(-8, 50) && ONE_AHEAD(-0.1f, 10) && ONE_AHEAD(-0.5f, 50) && AS_IT_IS(-3, 4));
  CHECK(settings(LIMITER, -8, 50, 0, 0, 8) == 0);  // a block that ends before the number
  CHECK(RS_LIMITER_AHEAD * 48000 >= 1);            // under a frame the effect never comes back

  // the gate, whatever its threshold
  CHECK(start("", "", "1", "") && !g_points[DELAY].post && !g_points[LIMITER].post && g_points[GATE].post);
  CHECK(settings(GATE, -70, 50, 0.001f, 0.01f, 24) == RS_GATE_ATTACK && settings(GATE, -40, 50, 0.001f, 0.01f, 24) == RS_GATE_ATTACK);
  CHECK(settings(GATE, -70, 4, 0.001f, 0.01f, 24) == 0.001f && settings(GATE, -70, 50, 0.02f, 0.01f, 24) == 0.02f);
  CHECK(settings(GATE, -70, 50, 0.001f, 0.2f, 24) == 0.001f);

  // a game without the points says so
  g_none = 1;
  CHECK(!start("1", "1", "1", "1") && g_lines == 1);

  if (g_fail) return printf("test_guitar_delay: %d failed\n", g_fail), 1;
  printf("test_guitar_delay (%d-bit pointers): all passed\n", GUEST * 8);
  return 0;
}
