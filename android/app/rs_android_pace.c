// The frames' time of late, for what has to last some frames (a click, a typed key), and the screen's own rate: the
// game keeps to 60 frames a second, or RS_FPS, by our clock where the screen doesn't run at about that.
#include <dlfcn.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "rs_android.h"
#include "rs_android_wait.h"
#include "rsp_fps.h"

static _Atomic int g_ms = 16;
static _Atomic float g_hz = 60;
static _Atomic int g_fps = 60;
static rs_android_wait_rule g_rule;  // (the thread's that shows the frames, as g_waits)
static int g_waits = 1, g_rests;

void rs_android_pace_frame(int held) {  // (one thread's, which shows the frames)
  static uint64_t last;
  static double late = 16;
  uint64_t t = SDL_GetTicksNS();
  double ms = (double)(t - last) / 1e6;
  if (last && !held) {
    late += ((ms < 200 ? ms : 200) - late) / 16, atomic_store(&g_ms, (int)lround(late));
    int before = g_rule.left;
    g_waits = rs_android_waits(&g_rule, rs_android_in_song(), ms, 1000.0 / atomic_load(&g_fps));
    if (g_rule.left > before) g_rests = g_rule.left;
  }
  last = t;
}
int rs_android_waits_now(void) {  // (asked with low latency on)
  if (g_rests)
    fprintf(stderr, "%s: the song's frames come late: low latency rests for %d of them\n", rs_android_tag, g_rests);
  g_rests = 0;
  return g_waits;
}
int rs_android_frame_ms(void) { return atomic_load(&g_ms); }

void rs_android_screen_rate(float hz) {
  if (hz < 1) return;
  if (atomic_exchange(&g_hz, hz) != hz) fprintf(stderr, "%s: the screen runs at %.1f Hz\n", rs_android_tag, (double)hz);
}
int rs_android_fps(void) { return atomic_load(&g_fps); }
int rs_android_pace(void) {
  float hz = atomic_load(&g_hz);
  int fps = rsp_fps() ? rsp_fps() : 60;
  atomic_store(&g_fps, fps);
  return fabsf(hz - (float)fps) < 0.09f * (float)fps ? 0 : fps;
}

// --- what a frame's work may take, told to Android
// ----------------------------------------------------------------------- Android sets the processor's clock by how
// busy a thread was. A frame that waits in between looks like little work, the clock goes down, and the frame takes
// longer. A hint session (Android 13) gives it the time a frame's work is meant to take and the time it took, and it
// sets the clock by those. RS_ANDROID_HINT=0: none.
typedef struct APerformanceHintManager manager;
typedef struct APerformanceHintSession session;
static struct {
  manager *(*get)(void);
  session *(*create)(manager *, const int32_t *, size_t, int64_t);
  int (*target)(session *, int64_t), (*actual)(session *, int64_t);
  void (*close)(session *);
} g_hint;

void rs_android_pace_worked(int64_t ns) {  // (the thread that shows the frames: from the last swap's end to this one)
  static int looked, tid;
  static session *s;
  static int64_t meant;
  if (looked < 0 || ns <= 0 || ns > 200000000) return;
  if (!looked) {
    const char *e = getenv("RS_ANDROID_HINT");
    looked = -1;
    if (e && *e == '0') return;
#define HINT(f, name) (*(void **)&g_hint.f = dlsym(RTLD_DEFAULT, "APerformanceHint_" name))
    if (!HINT(get, "getManager") || !HINT(create, "createSession") || !HINT(target, "updateTargetWorkDuration") ||
        !HINT(actual, "reportActualWorkDuration") || !HINT(close, "closeSession"))
      return;
    looked = 1;
  }
  int64_t want = (int64_t)(0.9e9 / atomic_load(&g_fps));  // (the rest is the swap's)
  if (tid != gettid()) {
    if (s) g_hint.close(s);
    int32_t one = tid = gettid();
    manager *m = g_hint.get();
    s = m ? g_hint.create(m, &one, 1, meant = want) : NULL;
    fprintf(stderr, "%s: the frames' time is %s\n", rs_android_tag,
            s ? "told to Android, for the processor's clock" : "nothing this phone takes a hint of");
    if (!s) looked = -1;
  }
  if (!s) return;
  if (want != meant) g_hint.target(s, meant = want);
  g_hint.actual(s, ns);
}
