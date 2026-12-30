// Note timing (note_timing.h says what and why). Built into both games' programs (overrides/mods/build.sh,
// win-x86/build/build_shims.sh, linux/Makefile and linux/lp/lp.mk) and started with their built-in fixes
// (mods_shared.c: rs_mods_start).
//
// A song's part has its times made anew each frame by one of its methods (song_part_tick_slot), what is added for the
// highway among them (song_part_ahead). A native one is put in front of it in the vtable of a part's class, as the
// first part of the class is seen (its camera's hook point, song_camera_range, has it each frame): it runs the game's
// and adds the shift. A native function in a vtable is called with the Mac's arguments on the Mac game (menu_options.c
// has more of the kind); on a 32-bit guest it is one of the Win32 layer's cells (win32_guestobj.h).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#include "mods_shared.h"
#include "note_timing.h"
#include "players_game.h"

double (*rs_notes_sound_early)(unsigned refills);
uint32_t (*rs_note_timing_method)(uint32_t own, void (*after)(uint64_t object));

static double g_set;      // RS_NOTE_TIMING, in seconds
static int g_sync;        // the sound's difference is taken
static double g_shift;    // what the highway is drawn ahead by in this frame, in the clock's seconds
static float g_speed = 1; // the song's speed, as the last part updated had it
static _Atomic float g_stretch = 100;  // what the sound was last told of it (Time_Stretch)
static int g_drawn;       // a part was updated since the last frame
static uint64_t g_tick;   // the game's method, the same in every class

int rs_note_timing_value(const char *text) {
  if (!text || !*text) return 0;
  char *end;
  long n = strtol(text, &end, 10);
  if (end == text || *end) return 0;
  return n > RS_NOTE_TIMING_MOST ? RS_NOTE_TIMING_MOST : n < -RS_NOTE_TIMING_MOST ? -RS_NOTE_TIMING_MOST : (int)n;
}

double rs_note_timing_step(double shift, double want, double dt, int drawn) {
  double most = 0.002 * (dt > 0.1 ? 0.1 : dt < 0 ? 0 : dt), d = want - shift;
  if (!drawn || fabs(d) <= most) return want;
  return shift + (d > 0 ? most : -most);
}

// The song's speed, by which a second of the clock's is less of the song: from what the sound was told (Time_Stretch:
// 100 at the song's own speed, 400 at a quarter of it). Riff Repeater's slider, by which the game has song_part_ahead,
// isn't it: at 88 the song plays at 100 / 136. Nor is rr_speed_ratio, the curve between the two: the Mac game has that
// written out where it tells the sound, so a mod's own curve there isn't what is heard. With the slider at 100 the game
// takes the effect out of the sound and leaves the last number as it was; one below 100, a faster song, is a mod's and
// holds.
static float song_speed(float ahead) {
  const float stretch = g_stretch;
  if (ahead >= 0 && stretch > 99.5f) return 1;
  return stretch > 20 && stretch < 2000 ? 100 / stretch : 1;
}
static int before_rtpc(rc_ctx *c, void *user) {  // (const char *name, float value, ...)
  (void)user;
  OV_ARGS(a, c);
  const char *name = OV_PTR(a, const char);
  if (name && !strcmp(name, "Time_Stretch")) g_stretch = OV_F32(a);
  return 0;
}

static void part_ticked(uint64_t part) {
  float *ahead = (float *)((char *)RC_HOST(part) + RC_OFF(song_part_ahead));
  g_drawn = 1;
  g_speed = song_speed(*ahead);
  *ahead += (float)g_shift * g_speed;
}
static uint64_t part_tick(uint64_t part) {
  uint64_t r = rc_call_guest(g_tick, &part, 1, NULL, 0, NULL);
  part_ticked(part);
  return r;
}

// Before a song camera's range is worked out, each frame: its part. The method in front of the game's in the vtable of
// the part's class, where it isn't yet; a class whose method is another than the first one's keeps it.
static int before_range(rc_ctx *c, void *user) {
  (void)user;
  static uint64_t ours, seen;
  OV_ARGS(a, c);
  const uint64_t range = RS_G_ARG(a), part = range ? rs_g_at(range, RC_OFF(camera_range_part)) : 0;
  const uint64_t table = part ? rs_g_at(part, 0) : 0;
  if (!table || table == seen) return 0;
  seen = table;
  const int64_t slot = RC_SLOT(song_part_tick) * rc_guest_ptr_size;
  const uint64_t own = rs_g_at(table, slot);
  if (!own || (ours && own == ours) || (g_tick && own != g_tick)) return 0;
  g_tick = own;
  if (!ours && RS_G64()) ours = (uint64_t)(uintptr_t)part_tick;
  else if (!ours && rs_note_timing_method) ours = rs_note_timing_method((uint32_t)own, part_ticked);
  if (!ours) return 0;
  rs_g_set_at(table, slot, ours);
  rs_mods_logf("note timing: on this kind of song's highway from here");
  return 0;
}

static int before_lyrics(rc_ctx *c, void *user) {  // (lyrics, float time): the time they are at in this frame
  (void)user;
  c->x[0][0] = rc_u32f(rc_f32((uint32_t)c->x[0][0]) + (float)g_shift * g_speed);
  return 0;
}

// Before each frame: its shift. What the sound says goes in slowly while a highway is there (rs_note_timing_step).
static int before_frame(rc_ctx *c, void *user) {
  (void)c, (void)user;
  static int idle, lyrics;
  static double last, told, early, next, since;
  // The mods have loaded by the first frame. So the lyrics' hook comes after theirs, and a mod's still has the song's
  // own time there.
  if (!lyrics++) rc_hook_add_name("lyrics_update", before_lyrics, NULL, NULL);
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  double now = (double)t.tv_sec + (double)t.tv_nsec / 1e9, dt = last > 0 ? now - last : 0;
  last = now;
  idle = g_drawn ? 0 : idle + 1;
  g_drawn = 0;
  if (g_sync) {
    double e = rs_notes_sound_early(RC_LD(uint16_t, RC_GA(ak_platform_settings) + RC_OFF(ak_ps_refills)));
    if (e > -0.1 && e < 0.1) early = e;  // (not NAN; a tenth of a second is no sound of this game's)
    if (fabs(early - next) >= 0.001) next = early, since = now;
    if (fabs(early - told) >= 0.001 && now - since > 5) {  // (said once it has settled)
      told = early;
      rs_mods_logf("note timing: the notes %.1f ms %s, as the sound leaves that much %s after its mixing than the Mac game's",
                   fabs(early) * 1000, early > 0 ? "sooner" : "later", early > 0 ? "sooner" : "later");
    }
  }
  g_shift = rs_note_timing_step(g_shift, g_set + early, dt, idle < 30);
  return 0;
}

int rs_note_timing_start(void) {
  int ms = rs_note_timing_value(getenv("RS_NOTE_TIMING"));
  g_set = ms / 1000.0;
  g_sync = rs_notes_sound_early && rs_mods_env_on("RS_MODS_NOTE_SYNC", 1) && RC_ADDR(ak_platform_settings) &&
           RC_HAS_OFF(ak_ps_refills);
  if (!ms && !g_sync) return 0;
  if (!RC_HAS_OFF(song_part_ahead) || !RC_HAS_OFF(song_part_tick_slot) || !RC_HAS_OFF(camera_range_part) ||
      rc_hook_add_name("ak_set_rtpc_name", before_rtpc, NULL, NULL) ||
      rc_hook_add_name("song_camera_range", before_range, NULL, NULL) ||
      rc_hook_add_name("game_frame", before_frame, NULL, NULL)) {
    rs_mods_logf("note timing: off (a name is missing)");
    return 0;
  }
  rs_mods_logf("note timing: %+d ms (RS_NOTE_TIMING)%s", ms, g_sync ? ", and as the Mac game's sound has it" : "");
  return 1;
}
