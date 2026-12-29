// What the stats on the screen show (RsHud.java draws them): the frames of the last seconds, what a frame costs the
// game's thread and the graphics chip, the phone's heat, the app's memory and the sound's gaps. The numbers are taken
// here, on the thread that shows the frames, and read by the app's own thread a few times a second. The graphics chip
// times its own work where it can (GL_EXT_disjoint_timer_query), and only while everything is shown.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE  // sched_getcpu
#endif
#include <android/thermal.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <jni.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "rs_android.h"
#include "rs_audio_aaudio.h"

#define JNI(ret, name) JNIEXPORT ret JNICALL Java_io_github_bbelgg_rsrearmed_RsHud_##name
#define N 512  // frames kept

typedef struct { float ms, cpu, gpu; } frame;  // (gpu < 0: not known)
static frame g_ring[N];
static unsigned g_n;           // frames written
static int64_t g_last_ns;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int g_level;    // 0 off, 1 the frame rate, 2 everything
static char g_where[64] = "the start";
static struct {
  unsigned frames, timed, clocks;
  double ms, cpu, gpu, mhz;
} g_here;  // the frames of g_where's visit

static int64_t ns_of(clockid_t c) {
  struct timespec t;
  clock_gettime(c, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

// --- the graphics chip's time: a query over each frame's drawing, its answer read some frames later
// -------------------
enum { TIME_ELAPSED = 0x88BF, QUERY_RESULT = 0x8866, QUERY_AVAILABLE = 0x8867, GPU_DISJOINT = 0x8FBB, QUERIES = 6 };
static struct {
  int looked, on, open;
  unsigned id[QUERIES], frame[QUERIES], first, next;  // the ones asked: FIRST to NEXT
  void (*gen)(int, unsigned *), (*begin)(unsigned, unsigned), (*end)(unsigned);
  void (*get)(unsigned, unsigned, unsigned *), (*get64)(unsigned, unsigned, uint64_t *), (*integer)(unsigned, int *);
} q;

static void gpu_find(void) {
  q.looked = 1;
  if (!SDL_GL_ExtensionSupported("GL_EXT_disjoint_timer_query")) return;
  q.gen = (void (*)(int, unsigned *))SDL_GL_GetProcAddress("glGenQueriesEXT");
  q.begin = (void (*)(unsigned, unsigned))SDL_GL_GetProcAddress("glBeginQueryEXT");
  q.end = (void (*)(unsigned))SDL_GL_GetProcAddress("glEndQueryEXT");
  q.get = (void (*)(unsigned, unsigned, unsigned *))SDL_GL_GetProcAddress("glGetQueryObjectuivEXT");
  q.get64 = (void (*)(unsigned, unsigned, uint64_t *))SDL_GL_GetProcAddress("glGetQueryObjectui64vEXT");
  q.integer = (void (*)(unsigned, int *))SDL_GL_GetProcAddress("glGetIntegerv");
  if (!q.gen || !q.begin || !q.end || !q.get || !q.get64 || !q.integer) return;
  q.gen(QUERIES, q.id);
  q.on = q.id[0] != 0;
}

// --- where the thread that shows the frames was off the processor (all of it, but for the log's line, that thread's)
// --- Its time less its processor's time, by what it did: the swap, the wait for the graphics chip, the drawing in each
// size of target, and before the first of them (the game's own work). Only while everything is shown.
enum { SWAP, CHIP, GAME, TARGETS, PLACES = TARGETS + 24 };
static struct { int w, h; double ms; } g_off[PLACES];  // (g_lock)
static int g_places = TARGETS, g_at = -1;
static int64_t g_lap_ns, g_lap_cpu;
static __thread int g_shower;
static void lap(int next) {
  if (!g_shower || atomic_load_explicit(&g_level, memory_order_relaxed) < 2) {
    if (g_shower) g_lap_ns = 0;
    return;
  }
  int64_t now = ns_of(CLOCK_MONOTONIC), cpu = ns_of(CLOCK_THREAD_CPUTIME_ID);
  double off = (double)((now - g_lap_ns) - (cpu - g_lap_cpu)) / 1e6;
  if (g_lap_ns && g_at >= 0 && off > 0) {
    pthread_mutex_lock(&g_lock);
    g_off[g_at].ms += off;
    pthread_mutex_unlock(&g_lock);
  }
  g_lap_ns = now, g_lap_cpu = cpu, g_at = next;
}
void rs_android_hud_target(int w, int h) {
  if (!g_shower) return;
  int k = TARGETS;
  while (k < g_places && (g_off[k].w != w || g_off[k].h != h)) k++;
  if (k == PLACES) k--;  // (more sizes than kept: with the last)
  else if (k == g_places) g_off[k].w = w, g_off[k].h = h, g_places++;
  lap(k);
}
void rs_android_hud_swapped(void) { lap(GAME); }
void rs_android_hud_chip(int waits) { lap(waits ? CHIP : GAME); }

// The clock of the processor the thread is on, in MHz: 0 where the phone doesn't tell
static int clock_now(void) {
  char p[100], v[32];
  snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", sched_getcpu());
  int f = open(p, O_RDONLY | O_CLOEXEC);
  ssize_t n = f >= 0 ? read(f, v, sizeof v - 1) : 0;
  if (f >= 0) close(f);
  v[n > 0 ? n : 0] = 0;
  return atoi(v) / 1000;
}

// The frame's drawing is done: before the swap, and before the context is let go
void rs_android_hud_drawn(void) {
  if (q.open) q.end(TIME_ELAPSED), q.open = 0, q.next++;
  lap(SWAP);
}
// The next frame's begins: after the swap, with the window's context
void rs_android_hud_begin(void) {
  if (atomic_load_explicit(&g_level, memory_order_relaxed) < 2 || q.open) return;
  if (!q.looked) gpu_find();
  if (!q.on) return;
  // (the chip's clock was changed or stopped since the last look: what it says of the frames asked is no time. An
  // Adreno has given one of days now and then besides, so an answer above a second is left out too)
  int broken = 0;
  if (q.first != q.next) q.integer(GPU_DISJOINT, &broken);
  while (q.first != q.next) {
    unsigned k = q.first % QUERIES, there = 0;
    uint64_t t = 0;
    q.get(q.id[k], QUERY_AVAILABLE, &there);
    if (!there) break;
    q.get64(q.id[k], QUERY_RESULT, &t);
    q.first++;
    if (broken || t > 1000000000u) continue;
    pthread_mutex_lock(&g_lock);
    if (g_n - q.frame[k] < N) g_ring[q.frame[k] % N].gpu = (float)((double)t / 1e6);
    g_here.timed++, g_here.gpu += (double)t / 1e6;
    pthread_mutex_unlock(&g_lock);
  }
  if (q.next - q.first == QUERIES) return;  // (all of them still out: this frame isn't timed)
  q.frame[q.next % QUERIES] = g_n;  // (the frame that is counted at the next swap; this thread alone writes g_n)
  q.begin(TIME_ELAPSED, q.id[q.next % QUERIES]);
  q.open = 1;
}

// A frame is about to be shown (rs_android_gate's). HELD: the app was in the background
void rs_android_hud_frame(int held) {
  static __thread int64_t cpu_before;
  static unsigned looks;
  g_shower = 1;
  if (held) g_lap_ns = 0;
  int64_t now = ns_of(CLOCK_MONOTONIC), cpu = ns_of(CLOCK_THREAD_CPUTIME_ID);
  int mhz = ++looks % 32 || atomic_load_explicit(&g_level, memory_order_relaxed) < 2 ? 0 : clock_now();
  pthread_mutex_lock(&g_lock);
  if (mhz) g_here.mhz += mhz, g_here.clocks++;
  if (g_last_ns && !held && cpu_before) {
    frame *f = &g_ring[g_n % N];
    f->ms = (float)((double)(now - g_last_ns) / 1e6), f->cpu = (float)((double)(cpu - cpu_before) / 1e6), f->gpu = -1;
    g_n++;
    g_here.frames++, g_here.ms += f->ms, g_here.cpu += f->cpu;
  }
  g_last_ns = now;
  pthread_mutex_unlock(&g_lock);
  cpu_before = cpu;
}

void rs_android_hud_where(const char *menu) {
  pthread_mutex_lock(&g_lock);
  if (g_here.frames > 60) {  // what the frames of the screen that ends cost, screen by screen, for the log
    fprintf(stderr, "%s: %s: %.0f s at %.1f frames a second; a frame took the game's thread %.1f ms", rs_android_tag,
            g_where, g_here.ms / 1000, 1000 * g_here.frames / g_here.ms, g_here.cpu / g_here.frames);
    if (g_here.timed) fprintf(stderr, " and the graphics chip %.1f ms", g_here.gpu / g_here.timed);
    double drawing = 0, n = g_here.frames;
    int most = TARGETS;
    for (int k = TARGETS; k < g_places; k++) {
      drawing += g_off[k].ms;
      if (g_off[k].ms > g_off[most].ms) most = k;
    }
    if (g_off[SWAP].ms + g_off[CHIP].ms + g_off[GAME].ms + drawing > 0)
      fprintf(stderr,
              "; the thread waited %.1f ms in the swap, %.1f for the chip, %.1f before it drew, %.1f as it drew (%.1f "
              "at %dx%d)",
              g_off[SWAP].ms / n, g_off[CHIP].ms / n, g_off[GAME].ms / n, drawing / n, g_off[most].ms / n,
              g_off[most].w, g_off[most].h);
    if (g_here.clocks) fprintf(stderr, "; its processor at %.0f MHz", g_here.mhz / g_here.clocks);
    fputc('\n', stderr);
  }
  memset(&g_here, 0, sizeof g_here);
  for (int k = 0; k < PLACES; k++) g_off[k].ms = 0;
  snprintf(g_where, sizeof g_where, "%s", menu);
  pthread_mutex_unlock(&g_lock);
}

// --- what is asked now and then
// -----------------------------------------------------------------------------------------
static float heat(int *status) {  // 1: where Android starts to slow the phone; asked every 5 s, as Android allows
  static AThermalManager *m;
  static float (*headroom)(AThermalManager *, int);
  static float was = -1;
  static int state;
  static int64_t at;
  int64_t now = ns_of(CLOCK_MONOTONIC);
  if (!m) {
    m = AThermal_acquireManager();
    headroom = (float (*)(AThermalManager *, int))dlsym(RTLD_DEFAULT, "AThermal_getThermalHeadroom");
  }
  if (m && (!at || now - at > 5000000000)) {
    at = now;
    float h = headroom ? headroom(m, 0) : NAN;
    if (h == h) was = h;
    state = AThermal_getCurrentThermalStatus(m);
  }
  *status = state;
  return was;
}

typedef struct { float fps, ms, worst, cpu, gpu; int frames; } summary;
static summary sum_of(float window_ms) {  // the frames of the last WINDOW_MS (lock)
  summary s = {0, 0, 0, 0, -1, 0};
  double ms = 0, cpu = 0, gpu = 0;
  int timed = 0;
  for (unsigned k = 0; k < N && k < g_n && ms < window_ms; k++) {
    const frame *f = &g_ring[(g_n - 1 - k) % N];
    ms += f->ms, cpu += f->cpu, s.frames++;
    if (f->ms > s.worst) s.worst = f->ms;
    if (f->gpu >= 0) gpu += f->gpu, timed++;
  }
  if (s.frames) s.fps = (float)(1000 * s.frames / ms), s.ms = (float)(ms / s.frames), s.cpu = (float)(cpu / s.frames);
  if (timed) s.gpu = (float)(gpu / timed);
  return s;
}

// For the log's minute: "" while nothing is known
void rs_android_hud_says(char *out, int n) {
  pthread_mutex_lock(&g_lock);
  summary s = sum_of(4000);
  pthread_mutex_unlock(&g_lock);
  *out = 0;
  if (s.frames && s.gpu >= 0)
    snprintf(out, (size_t)n, "; lately a frame takes the game's thread %.1f ms and the graphics chip %.1f ms",
             (double)s.cpu, (double)s.gpu);
  else if (s.frames) snprintf(out, (size_t)n, "; lately a frame takes the game's thread %.1f ms", (double)s.cpu);
}

__attribute__((weak)) void rs_menu_switched(const char *env, const char *value);  // menu_options_common.c, with a game
JNI(void, nativeLevel)(JNIEnv *env, jclass c, jint level) {
  (void)env, (void)c;
  atomic_store(&g_level, level);
  if (rs_menu_switched) rs_menu_switched("RS_HUD", level == 2 ? "" : level ? "1" : "0");
}

enum { FPS, MS, WORST, CPU, GPU, CORES, MEMORY, HEAT, STATUS, GAPS, TARGET, VALUES };
JNI(jint, nativeRead)(JNIEnv *env, jclass c, jfloatArray values, jfloatArray times) {
  (void)c;
  static int64_t cpu_at, cpu_was;
  static float cores;
  float v[VALUES] = {0}, t[N];
  int64_t now = ns_of(CLOCK_MONOTONIC), cpu = ns_of(CLOCK_PROCESS_CPUTIME_ID);
  if (cpu_at && now > cpu_at) cores += ((float)((double)(cpu - cpu_was) / (double)(now - cpu_at)) - cores) * 0.3f;
  cpu_at = now, cpu_was = cpu;
  int most = (*env)->GetArrayLength(env, times), n = 0, status = 0;
  pthread_mutex_lock(&g_lock);
  summary s = sum_of(1000), more = sum_of(4000);
  if (now - g_last_ns < 2000000000) {
    v[FPS] = s.fps, v[MS] = s.ms, v[CPU] = s.cpu, v[GPU] = s.gpu, v[WORST] = more.worst;
    n = g_n < (unsigned)most ? (int)g_n : most;
    if (n > N) n = N;
    for (int i = 0; i < n; i++) t[i] = g_ring[(g_n - (unsigned)n + (unsigned)i) % N].ms;
  } else v[GPU] = -1;
  pthread_mutex_unlock(&g_lock);
  long pages = 0;
  FILE *f = fopen("/proc/self/statm", "r");
  if (f && fscanf(f, "%*d %ld", &pages) != 1) pages = 0;
  if (f) fclose(f);
  v[CORES] = cores, v[MEMORY] = (float)(pages * (sysconf(_SC_PAGESIZE) / 1024) / 1024);
  v[HEAT] = heat(&status), v[STATUS] = (float)status, v[GAPS] = (float)rs_aaudio_gaps(),
  v[TARGET] = (float)rs_android_fps();
  if ((*env)->GetArrayLength(env, values) >= VALUES) (*env)->SetFloatArrayRegion(env, values, 0, VALUES, v);
  if (n) (*env)->SetFloatArrayRegion(env, times, 0, n, t);
  return n;
}

// The player saw or heard something wrong just now: the log gets the moment, with the frames before it
JNI(jint, nativeMark)(JNIEnv *env, jclass c) {
  (void)env, (void)c;
  static int marks;
  char line[1400], where[64];
  int at = 0, n = 0;
  pthread_mutex_lock(&g_lock);
  summary s = sum_of(4000);
  memcpy(where, g_where, sizeof where);
  double ago = (double)(ns_of(CLOCK_MONOTONIC) - g_last_ns) / 1e6;
  line[0] = 0;
  for (unsigned k = 0; k < N && k < g_n && ago < 8000 && n < 24; k++) {  // (those of the last 8 s that were late)
    const frame *f = &g_ring[(g_n - 1 - k) % N];
    if (f->ms > 1.5f * 1000 / (float)rs_android_fps())
      at += snprintf(line + at, sizeof line - (size_t)at, " %.0f ms (thread %.0f, graphics %.0f) %.1f s ago;",
                     (double)f->ms, (double)f->cpu, (double)f->gpu, ago / 1000),
          n++;
    ago += f->ms;
  }
  pthread_mutex_unlock(&g_lock);
  int status = 0;
  float h = heat(&status);
  fprintf(stderr,
          "%s: MARK %d by the player, at %s: %.1f frames a second, thread %.1f ms, graphics %.1f ms, slowest %.0f ms, "
          "heat %.2f, %u sound gaps so far; late frames:%s\n",
          rs_android_tag, ++marks, where, (double)s.fps, (double)s.cpu, (double)s.gpu, (double)s.worst, (double)h,
          rs_aaudio_gaps(), n ? line : " none");
  return marks;
}
