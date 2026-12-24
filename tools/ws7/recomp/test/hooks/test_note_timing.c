// Where a song's highway is drawn against its sound (overrides/mods/note_timing.c), without a game: the setting's
// number, the method put in front of the game's in the vtable of a song's class, and what it adds to a part's time and
// to the lyrics', by the song's speed. Built for both games' pointers (GUEST: 8, or 4 for Learn & Play's).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mod.h"

#include "mods/mods_shared.h"
#include "mods/note_timing.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b) (fabs((double)(a) - (double)(b)) < 1e-6)

const int rc_guest_ptr_size = GUEST;
const uint64_t rc_guest_base = 0;
uint64_t rc_slide;
void rs_mods_logf(const char *fmt, ...) { (void)fmt; }

// The game's memory: the vtables of four classes, ten methods each; a part of the class TABLE says; the range of a song's
// camera, with that part in it
enum { TABLES = 0x100, SLOT = 7, OTHER = 0x9990, OWN = 0x5550, PART = 0xa00 };
enum { AHEAD = 0x51c, RANGE = 0x1000, RANGE_PART = GUEST, CELL = 0x7770 };
static uint8_t g_mem[0x2000] __attribute__((aligned(16)));
static uint8_t *slot(int table) { return g_mem + TABLES + 0x100 * table + GUEST * SLOT; }
static uint64_t in_slot(int table) {
  uint64_t v = 0;
  memcpy(&v, slot(table), GUEST);
  return v;
}
static void put(uint8_t *at, uint64_t guest) {  // a pointer of the game's to a place of its memory
  if (GUEST == 8) guest += rc_slide;
  memcpy(at, &guest, GUEST);
}
static uint64_t g_own;  // the game's method as a vtable has it
static float *ahead(void) { return (float *)(void *)(g_mem + PART + AHEAD); }

int64_t rc_off(const char *name) {
  if (!strcmp(name, "song_part_ahead")) return AHEAD;
  if (!strcmp(name, "song_part_tick_slot")) return SLOT;
  if (!strcmp(name, "camera_range_part")) return RANGE_PART;
  CHECK(!"an offset the test does not know");
  return RC_NO_OFF;
}
static rc_hook_pre_fn g_frame, g_lyrics, g_range, g_rtpc;
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  (void)post, (void)user;
  if (!strcmp(name, "game_frame")) g_frame = pre;
  else if (!strcmp(name, "lyrics_update")) g_lyrics = pre;
  else if (!strcmp(name, "song_camera_range")) g_range = pre;
  else if (!strcmp(name, "ak_set_rtpc_name")) g_rtpc = pre;
  else CHECK(!"a hook point the test does not know");
  return 0;
}

// The game's method: the part's time made anew, with 80 ms less where Riff Repeater's slider is at 0
static int g_ticks;
static float g_slider = 100;
static void game_tick(void) { g_ticks++, *ahead() = g_slider < 100 ? (1 - g_slider / 100) * -0.08f : 0; }
// A sound parameter set
static void rtpc(const char *name, float value) {
  rc_ctx c;
  uint64_t stack[2] = {0};
  memset(&c, 0, sizeof c);
  c.r[4] = (uint64_t)(uintptr_t)stack, c.r[7] = (uint64_t)(uintptr_t)name, c.x[0][0] = rc_u32f(value);
  if (g_rtpc) CHECK(!g_rtpc(&c, NULL));
}
// The slider moved: the sound is told by the game's curve, and at 100 nothing
static void slider(float to) {
  g_slider = to;
  if (to != 100) rtpc("Time_Stretch", 400 - 3 * to);
}
uint64_t rc_call_guest(uint64_t fn, const uint64_t *ints, int nint, const uint64_t *dbls, int ndbl, uint64_t *xmm0_out) {
  (void)dbls, (void)ndbl, (void)xmm0_out;
  CHECK(GUEST == 8 && fn == g_own && nint == 1 && ints[0] == (uint64_t)(uintptr_t)(g_mem + PART));
  game_tick();
  return 0;
}
// Learn & Play's way: a cell that runs the game's own and then what comes after it
static void (*g_after)(uint64_t object);
static uint32_t method(uint32_t own, void (*after)(uint64_t object)) {
  CHECK(own == OWN);
  g_after = after;
  return CELL;
}

// A frame of a song of the class TABLE: the frame's hook, the part's method as the game calls it, the lyrics' time (12 s),
// the camera's range
static float frame(int table) {
  rc_ctx c;
  memset(&c, 0, sizeof c);
  if (g_frame) g_frame(&c, NULL);
  put(g_mem + PART, TABLES + 0x100 * (uint64_t)table), put(g_mem + RANGE + RANGE_PART, PART);
  if (in_slot(table) == g_own || in_slot(table) == OTHER) game_tick();
  else if (GUEST == 8) ((uint64_t (*)(uint64_t))(uintptr_t)in_slot(table))((uint64_t)(uintptr_t)(g_mem + PART));
  else game_tick(), g_after(PART);
  c.x[0][0] = rc_u32f(12.0f);
  if (g_lyrics) g_lyrics(&c, NULL);
  const float moved = rc_f32((uint32_t)c.x[0][0]) - 12.0f;
  c.r[7] = (uint64_t)(uintptr_t)(g_mem + RANGE);
  if (g_range) g_range(&c, NULL);
  return moved;
}

int main(void) {
  rc_slide = (uint64_t)(uintptr_t)g_mem;
  g_own = GUEST == 8 ? rc_slide + OWN : OWN;

  // the setting
  CHECK(rs_note_timing_value(NULL) == 0 && rs_note_timing_value("") == 0 && rs_note_timing_value("x") == 0);
  CHECK(rs_note_timing_value("20") == 20 && rs_note_timing_value("-35") == -35 && rs_note_timing_value("12 ms") == 0);
  CHECK(rs_note_timing_value("999") == RS_NOTE_TIMING_MOST && rs_note_timing_value("-999") == -RS_NOTE_TIMING_MOST);

  // nothing to do: nothing is added
  unsetenv("RS_NOTE_TIMING");
  CHECK(!rs_note_timing_start() && !g_range && !g_lyrics);
  setenv("RS_NOTE_TIMING", "0", 1);
  CHECK(!rs_note_timing_start() && !g_range);

  // the setting: the vtable of a song's class gets ours with its first song, one with another method keeps it
  for (int t = 0; t < 4; t++) memcpy(slot(t), t == 2 ? &(uint64_t){OTHER} : &g_own, GUEST);
  setenv("RS_NOTE_TIMING", "20", 1);
  if (GUEST == 4) rs_note_timing_method = method;
  CHECK(rs_note_timing_start() && g_frame && g_range && g_rtpc && in_slot(1) == g_own);
  CHECK(!g_lyrics);  // (the mods come now: theirs first, which have the song's own time)
  frame(1);
  CHECK(g_lyrics);
  const uint64_t ours = in_slot(1);
  CHECK(ours != g_own && in_slot(0) == g_own && in_slot(3) == g_own && (GUEST == 8 || ours == CELL));
  frame(2), frame(3), frame(1);
  CHECK(in_slot(2) == OTHER && in_slot(3) == ours && in_slot(1) == ours && in_slot(0) == g_own);

  // once a frame
  g_ticks = 0;
  CHECK(fabsf(frame(1) - 0.020f) < 2e-6f && g_ticks == 1 && fabsf(*ahead() - 0.020f) < 1e-6f);
  // a song slowed down, by the speed it plays at and not by the slider: at 88 it is 100 / 136, at 0 a quarter
  slider(88);
  CHECK(fabsf(frame(1) - 0.020f * 100 / 136) < 2e-6f && fabsf(*ahead() + 0.0096f - 0.020f * 100 / 136) < 1e-6f);
  slider(0);
  CHECK(fabsf(frame(1) - 0.005f) < 2e-6f && fabsf(*ahead() + 0.075f) < 1e-6f);
  // back at 100: the sound's last number stays, and the song has its own speed
  slider(99), slider(100);
  CHECK(fabsf(frame(1) - 0.020f) < 2e-6f);
  // a mod's faster song, which the slider doesn't know of; and another parameter is none of it
  rtpc("Time_Stretch", 50), rtpc("Master_Volume", 80);
  CHECK(fabsf(frame(1) - 0.040f) < 2e-6f && fabsf(*ahead() - 0.040f) < 1e-6f);
  rtpc("Time_Stretch", 100);
  CHECK(fabsf(frame(1) - 0.020f) < 2e-6f);

  if (g_fail) return printf("test_note_timing: %d failed\n", g_fail), 1;
  printf("test_note_timing (%d-bit pointers): all passed\n", GUEST * 8);
  return 0;
}
