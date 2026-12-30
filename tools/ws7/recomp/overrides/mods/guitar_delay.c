// The guitar's delay in the sound engine (guitar_delay.h says what and why). Built into both games' programs
// (overrides/mods/build.sh, win-x86/build/build_shims.sh, linux/Makefile and linux/lp/lp.mk) and started with their
// built-in fixes (mods_shared.c: rs_mods_start).
//
// The two effects have their settings from a sound bank by SetParamsBlock, which copies them into the effect's object.
// The hook before it reads what the bank has, and the one after it puts the changed number over the copied one. All three
// functions run on the thread that loads or on the sound engine's, never in the output's callback.
#include <string.h>

#include "rc_mod.h"

#include "guitar_delay.h"
#include "mods_shared.h"

static int g_start, g_limiters, g_gate, g_last;  // the switches
static _Thread_local uint8_t *t_effect;          // the effect whose number is changed once the game has copied it

int rs_limiter_whose(const float s[3]) {
  if (s[2] != 0.001f) return RS_LIMITER_OTHER;
  if ((s[0] == -8.0f && s[1] == 50.0f) || (s[0] == -0.1f && s[1] == 10.0f)) return RS_LIMITER_GUITAR;
  return s[0] == -0.5f && s[1] == 50.0f ? RS_LIMITER_LAST : RS_LIMITER_OTHER;
}
int rs_gate_is_guitars(const float s[4]) { return s[1] == 50.0f && s[2] == 0.001f && s[3] == 0.01f; }

static void put(int64_t off, float value) {
  memcpy(t_effect + off, &value, sizeof value);
  t_effect = NULL;
}

// (effect's settings, const void *block, uint32_t size) -> result
static int before_limiter(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint8_t *effect = OV_PTR(a, uint8_t);
  const void *block = OV_PTR(a, const void);
  float s[3];
  t_effect = NULL;
  if (OV_U32(a) < sizeof s) return 0;
  memcpy(s, block, sizeof s);
  const int whose = rs_limiter_whose(s);
  if (whose == RS_LIMITER_GUITAR ? !g_limiters : whose == RS_LIMITER_LAST ? !g_last : 1) return 0;
  t_effect = effect;
  rs_mods_logf("guitar delay: %s limiter (%g dB, %g:1) looks one frame ahead", whose == RS_LIMITER_LAST ? "the last" : "a guitar's",
               s[0], s[1]);
  return 0;
}
static void after_limiter(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (t_effect) put(RC_OFF(ak_limiter_ahead), RS_LIMITER_AHEAD);
}

static int before_gate(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint8_t *effect = OV_PTR(a, uint8_t);
  const void *block = OV_PTR(a, const void);
  float s[4];
  t_effect = NULL;
  if (OV_U32(a) < sizeof s) return 0;
  memcpy(s, block, sizeof s);
  if (!rs_gate_is_guitars(s)) return 0;
  t_effect = effect;
  rs_mods_logf("guitar delay: a noise gate opens in %g ms", RS_GATE_ATTACK * 1000);
  return 0;
}
static void after_gate(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (t_effect) put(RC_OFF(ak_expander_attack), RS_GATE_ATTACK);
}

// (action) -> samples: how long an event's action waits. Of the actions that play a sound, only the two guitars' starts
// wait 10 ms (Play_Player1_Input, Play_Player2_Input).
#define ACTION_PLAY 0x403  // the action's type, the same number in both games
static _Thread_local uint32_t t_type;
static int before_delay(rc_ctx *c, void *user) {
  (void)user;
  OV_ARGS(a, c);
  uint16_t type;
  memcpy(&type, OV_PTR(a, const uint8_t) + RC_OFF(ak_action_type), sizeof type);
  t_type = type;
  return 0;
}
static void after_delay(rc_ctx *c, void *user) {
  (void)user;
  if (t_type != ACTION_PLAY || (uint32_t)c->r[0] != RS_GUITAR_START_WAS) return;
  c->r[0] = RS_GUITAR_START;
  rs_mods_logf("guitar delay: a guitar starts after %u frames, not %u", RS_GUITAR_START, RS_GUITAR_START_WAS);
}

int rs_guitar_delay_start(void) {
  g_start = rs_mods_env_on("RS_AUDIO_GUITAR_START", 0);
  g_limiters = rs_mods_env_on("RS_AUDIO_GUITAR_LIMITERS", 0);
  g_gate = rs_mods_env_on("RS_AUDIO_GUITAR_GATE", 0);
  g_last = rs_mods_env_on("RS_AUDIO_LAST_LIMITER", 0);
  int missing = 0;
  if (g_start)
    missing |= !RC_HAS_OFF(ak_action_type) || rc_hook_add_name("ak_action_delay", before_delay, after_delay, NULL);
  if (g_limiters || g_last)
    missing |= !RC_HAS_OFF(ak_limiter_ahead) || rc_hook_add_name("ak_limiter_settings", before_limiter, after_limiter, NULL);
  if (g_gate)
    missing |= !RC_HAS_OFF(ak_expander_attack) || rc_hook_add_name("ak_expander_settings", before_gate, after_gate, NULL);
  if (g_start || g_limiters || g_gate || g_last)
    rs_mods_logf("guitar delay: start %s, the guitar's limiters %s, noise gate %s, last limiter %s%s", g_start ? "on" : "off",
                 g_limiters ? "on" : "off", g_gate ? "on" : "off", g_last ? "on" : "off",
                 missing ? " (not every one has its point in this game)" : "");
  return !missing;
}
