// The speed of a song, and a part of it played over and over, for the mods (runtime/rc_play.h). One source for both
// editions, built as a mod is. No hook is added before a mod asks.
//
// The speed is the sound engine's "Time_Stretch" (100 at full speed, 200 at half), which Riff Repeater sets too. It
// does nothing without the Time Stretch effect in the third slot of the song's node, the first object of the event that
// plays the song. The effect colours the sound even at full speed, so it is there only at another.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "highway.h"
#include "rc_game.h"
#include "rc_mod.h"
#include "rc_play.h"
#include "rc_who.h"

#define SONG_OBJECT 0x1234u  // the game object the game plays songs on
#define TIME_STRETCH 0xB3745FC2u  // the effect with its usual settings
enum { SLOT = 2, LINEAR = 4, OBJECTS = 32 };

typedef struct { char name[192]; float value; int32_t count; struct { uint32_t of[8]; } objects[OBJECTS]; } scratch;
static scratch *memory(void) {  // what the game reads or fills is its own memory; the game thread's alone
  static scratch *s;
  if (!s) s = rc_guest_alloc(sizeof *s);
  return s;
}
static int ready(void) {
  uint64_t a = RC_ADDR(ak_initialized);
  return a && RC_LD(uint8_t, RC_A(a)) != 0;
}

static struct { uint32_t node; float percent; double from, to; int went; } g_set = {.percent = 100};
static int g_on;

static uint32_t node_of(const char *song) {
  scratch *s = memory();
  if (!s) return 0;
  snprintf(s->name, sizeof s->name, "Play_%s", song);
  const uint64_t name = (uint64_t)(uintptr_t)s->name, count = (uint64_t)(uintptr_t)&s->count;
  s->count = 0;  // how many there are, then the first of them
  int r = (int)OV_GUEST(ak_query_objects_name, name, count, 0);
  if ((r != 1 && r != 3) || s->count <= 0) return 0;
  if (s->count > OBJECTS) s->count = OBJECTS;
  r = (int)OV_GUEST(ak_query_objects_name, name, count, (uint64_t)(uintptr_t)s->objects);
  return (r == 1 || r == 3) && s->count > 0 ? s->objects[0].of[0] : 0;
}
static void stretch(float percent) {
  scratch *s = memory();
  if (!s) return;
  strcpy(s->name, "Time_Stretch");
  const float value = 10000 / percent;
  uint32_t bits;
  memcpy(&bits, &value, 4);
  const uint64_t name = (uint64_t)(uintptr_t)s->name;
  rc_call_name_f("ak_set_rtpc_name", (uint64_t[]){name, bits, SONG_OBJECT, 0, LINEAR}, 5, 2);
  rc_call_name_f("ak_set_rtpc_name", (uint64_t[]){name, bits, ~0ull, 0, LINEAR}, 5, 2);  // (and for everything)
}
static void effect(uint32_t node, uint32_t what) { OV_GUEST(ak_set_actor_mixer_effect, node, SLOT, what); }

static void full_speed(void) {
  if (g_set.node && ready()) stretch(100), effect(g_set.node, 0);
  g_set.node = 0, g_set.percent = 100;
}

static void on_game(const rc_game_event *e, void *user) {
  (void)user;
  if (e->kind != RC_GAME_FRAME) {  // the song is over: the next is the game's own
    full_speed();
    g_set.from = g_set.to = 0, g_set.went = 0;
    return;
  }
  if (g_set.to <= g_set.from) return;
  if (e->time < g_set.to) g_set.went = 0;
  else if (!g_set.went--) g_set.went = rc_game_seek(g_set.from) ? 0 : 30;  // (the time follows some frames later)
}

static int start(const char *who) {
  if (g_on) return g_on;
  g_on = -1;
  if (!RC_ADDR(ak_initialized) || rs_highway_follow() || rc_game_on(RC_GAME_FRAME | RC_GAME_SONG_END, on_game, NULL))
    fprintf(stderr, "[rc] play: no speed and no loop for %s: this game can't\n", who);
  else
    g_on = 1;
  return g_on;
}

int rc_play_can_time(void) { return start(RC_CALLER()) > 0 ? 0 : -1; }

int rc_play_speed(float percent) {
  rc_game_state s = {.size = sizeof s};
  if (start(RC_CALLER()) < 0 || !(percent >= 25 && percent <= 400) || !rs_highway_on_thread() || !ready() ||
      rc_game_get(&s) || !s.playing)
    return -1;
  if (percent == g_set.percent) return 0;
  const uint32_t node = g_set.node ? g_set.node : node_of(s.song);
  if (!node) {
    fprintf(stderr, "[rc] play: no speed for %s: its sound isn't found\n", s.song);
    return -1;
  }
  g_set.node = node;
  if (percent == 100) { full_speed(); return 0; }
  effect(node, TIME_STRETCH);
  stretch(percent);
  g_set.percent = percent;
  if (percent < 100) rc_play_alter();
  return 0;
}
float rc_play_speed_now(void) { return g_set.percent; }

int rc_play_loop(double from, double to) {
  if (start(RC_CALLER()) < 0 || !(from >= 0) || !(to < 36000) || (to > from && to - from < 1)) return -1;
  g_set.from = from, g_set.to = to, g_set.went = 0;
  if (to > from) rc_play_alter();
  return 0;
}
