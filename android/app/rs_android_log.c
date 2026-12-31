// The Android app's log, both editions': logs/last-run.log in the app's folder, the run before's kept beside it. The
// program's output goes straight to the file, so what was written is there however the process ends (a fault, abort,
// _exit); a thread copies the file to logcat. At a crash the edition's report goes in first, then Android's own handler
// runs and writes its tombstone. The start says how the last run ended, as Android has it, and once a minute there is a
// line on the frames, the memory and the phone's heat.
#include "rs_android.h"

#include <android/log.h>
#include <android/thermal.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define LOG(fmt, ...) fprintf(stderr, "%s: " fmt, rs_android_tag, ##__VA_ARGS__)

static int64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

// --- how the last run ended (ApplicationExitInfo, Android 11 on)
// ------------------------------------------------------
static jobject call_object(JNIEnv *env, jobject o, const char *name, const char *sig, ...) {
  if (!o || (*env)->ExceptionCheck(env)) return NULL;
  jclass c = (*env)->GetObjectClass(env, o);
  jmethodID m = (*env)->GetMethodID(env, c, name, sig);
  (*env)->DeleteLocalRef(env, c);
  if (!m) return NULL;
  va_list ap;
  va_start(ap, sig);
  jobject r = (*env)->CallObjectMethodV(env, o, m, ap);
  va_end(ap);
  return (*env)->ExceptionCheck(env) ? NULL : r;
}
static jlong call_long(JNIEnv *env, jobject o, const char *name, const char *sig) {  // (an int's too)
  if (!o || (*env)->ExceptionCheck(env)) return 0;
  jclass c = (*env)->GetObjectClass(env, o);
  jmethodID m = (*env)->GetMethodID(env, c, name, sig);
  (*env)->DeleteLocalRef(env, c);
  if (!m) return 0;
  return strstr(sig, ")J") ? (*env)->CallLongMethod(env, o, m) : (*env)->CallIntMethod(env, o, m);
}
static void text(JNIEnv *env, jobject s, char *out, size_t n) {
  const char *t = s ? (*env)->GetStringUTFChars(env, s, NULL) : NULL;
  snprintf(out, n, "%s", t ? t : "");
  if (t) (*env)->ReleaseStringUTFChars(env, s, t);
}

static void last_exit(
    JNIEnv *env) {  // (this process's: the app has others beside the game's, the launcher's and the stub's driver test)
  static const char *const reasons[] = {"not known",
                                        "it ended itself",
                                        "a signal",
                                        "Android was short of memory",
                                        "a Java crash",
                                        "a native crash",
                                        "it didn't answer",
                                        "its start failed",
                                        "a permission was changed",
                                        "it used too much",
                                        "closed by the user",
                                        "the user was stopped",
                                        "a part it needs ended",
                                        "another reason",
                                        "frozen",
                                        "the app was replaced or changed",
                                        "updated"};
  char self[200] = "";
  FILE *f = fopen("/proc/self/cmdline", "r");
  if (f) self[fread(self, 1, sizeof self - 1, f)] = 0, fclose(f);
  if ((*env)->PushLocalFrame(env, 128)) return;
  jobject am = call_object(env, SDL_GetAndroidActivity(), "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
                           (*env)->NewStringUTF(env, "activity"));
  jobject list =
      call_object(env, am, "getHistoricalProcessExitReasons", "(Ljava/lang/String;II)Ljava/util/List;", NULL, 0, 16);
  int n = (int)call_long(env, list, "size", "()I"), said = 0;
  for (int i = 0; i < n && !said; i++) {
    jobject x = call_object(env, list, "get", "(I)Ljava/lang/Object;", i);
    char name[200], what[300], when[40] = "", size[40] = "";
    text(env, call_object(env, x, "getProcessName", "()Ljava/lang/String;"), name, sizeof name);
    if (strcmp(name, self)) continue;
    text(env, call_object(env, x, "getDescription", "()Ljava/lang/String;"), what, sizeof what);
    int why = (int)call_long(env, x, "getReason", "()I"), status = (int)call_long(env, x, "getStatus", "()I");
    time_t at = (time_t)(call_long(env, x, "getTimestamp", "()J") / 1000);
    long mb = (long)(call_long(env, x, "getRss", "()J") / 1024);
    struct tm tm;
    if (localtime_r(&at, &tm)) strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
    if (mb) snprintf(size, sizeof size, ", with %ld MB", mb);  // (0: Android hadn't measured it yet)
    LOG("the last run ended at %s: %s (reason %d, status %d%s%s)%s\n", when,
        why >= 0 && why < (int)(sizeof reasons / sizeof *reasons) ? reasons[why] : "a reason newer than this app", why,
        status, *what ? ", " : "", what, size);
    said = 1;
  }
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
  else if (!said) LOG("no earlier run that Android knows of\n");
  (*env)->PopLocalFrame(env, NULL);
}

// --- the minute's line
// ------------------------------------------------------------------------------------------------ (the thread that
// shows the frames counts them, the log's thread takes the counts)
static _Atomic unsigned g_frames, g_late;
static _Atomic int64_t g_slowest, g_last_frame;

void rs_android_log_frame(int held) {
  int64_t now = now_ns(), last = atomic_exchange_explicit(&g_last_frame, now, memory_order_relaxed), d = now - last;
  if (held || !last) return;  // (back from the background: no frame's time)
  atomic_fetch_add_explicit(&g_frames, 1, memory_order_relaxed);
  if (d > 20000000) atomic_fetch_add_explicit(&g_late, 1, memory_order_relaxed);
  if (d > atomic_load_explicit(&g_slowest, memory_order_relaxed))
    atomic_store_explicit(&g_slowest, d, memory_order_relaxed);
}

static float refresh_rate(void) {  // the screen's now, as the activity's display has it
  JNIEnv *env = SDL_GetAndroidJNIEnv();
  if (!env || (*env)->PushLocalFrame(env, 16)) return 0;
  float hz = 0;
  jobject d = call_object(env, SDL_GetAndroidActivity(), "getDisplay", "()Landroid/view/Display;");
  if (d)
    hz = (*env)->CallFloatMethod(env, d,
                                 (*env)->GetMethodID(env, (*env)->GetObjectClass(env, d), "getRefreshRate", "()F"));
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), hz = 0;
  (*env)->PopLocalFrame(env, NULL);
  return hz;
}

void rs_android_heat(char *out, int n) {
  static const char *const states[] = {"none", "light", "moderate", "severe", "critical", "emergency", "shutdown"};
  static AThermalManager *m;
  static float (*headroom)(AThermalManager *, int);  // (Android 12's)
  if (!m) {
    m = AThermal_acquireManager();
    headroom = (float (*)(AThermalManager *, int))dlsym(RTLD_DEFAULT, "AThermal_getThermalHeadroom");
  }
  int s = m ? AThermal_getCurrentThermalStatus(m) : -1;
  char room[32] = "not told";
  float h = m && headroom ? headroom(m, 0) : NAN;
  if (h == h) snprintf(room, sizeof room, "%.2f", (double)h);  // (1.00: where Android starts to slow the phone)
  snprintf(out, (size_t)n, "slowed down for heat: %s, heat %s of 1", s >= 0 && s < 7 ? states[s] : "not told", room);
}

static void minute(double secs) {
  static int quiet = 1;
  unsigned n = atomic_exchange(&g_frames, 0), late = atomic_exchange(&g_late, 0);
  int64_t slow = atomic_exchange(&g_slowest, 0);
  if (!n && quiet) return;  // (none in the minute before either: the background, or no game yet)
  quiet = !n;
  long pages = 0;
  FILE *f = fopen("/proc/self/statm", "r");
  if (f && fscanf(f, "%*d %ld", &pages) != 1) pages = 0;
  if (f) fclose(f);
  char heat[120], cost[160];
  rs_android_heat(heat, sizeof heat), rs_android_hud_says(cost, sizeof cost);
  LOG("the last minute: %.1f frames a second, the slowest %.0f ms, %u over 20 ms; the screen %.0f Hz; %ld MB; %s%s\n",
      n / secs, (double)slow / 1e6, late, (double)refresh_rate(), pages * sysconf(_SC_PAGESIZE) >> 20, heat, cost);
}

// --- the file to logcat
// -------------------------------------------------------------------------------------------------
#ifdef RS_ANDROID_NO_GAME  // (the APK's own start, with no game: the game's last log stays the game's)
#define LOG_NAME "app"
#define LOG_BEFORE "app-before"
#else
#define LOG_NAME "last-run"
#define LOG_BEFORE "previous-run"
#endif
static char g_path[600];
static void *log_thread(void *arg) {
  (void)arg;
  pthread_setname_np(pthread_self(), "rs-log");
  int in = open(g_path, O_RDONLY | O_CLOEXEC), told = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
  if (told >= 0) inotify_add_watch(told, g_path, IN_MODIFY);
  static char buf[4000];
  size_t have = 0;
  for (int64_t last = now_ns();;) {
    ssize_t n;
    while (in >= 0 && (n = read(in, buf + have, sizeof buf - 1 - have)) > 0) {
      have += (size_t)n;
      char *line = buf, *end;
      while ((end = memchr(line, '\n', have - (size_t)(line - buf))) || (line == buf && have == sizeof buf - 1)) {
        if (!end) end = buf + have;  // (longer than logcat takes: in pieces)
        *end = 0;
        __android_log_write(ANDROID_LOG_INFO, "rs-rearmed", line);
        line = end + 1;
        if (line >= buf + have) break;
      }
      have = line < buf + have ? have - (size_t)(line - buf) : 0;
      memmove(buf, line, have);
    }
    struct pollfd p = {told, POLLIN, 0};
    if (poll(&p, told >= 0, told >= 0 ? 1000 : 100) > 0) {
      char events[1024];
      while (read(told, events, sizeof events) > 0) {}
    }
    int64_t t = now_ns();
    if (t - last >= 60000000000) minute((double)(t - last) / 1e9), last = t;
  }
  return NULL;
}

void rs_android_log_start(void *jnienv) {
  char before[600];
  snprintf(g_path, sizeof g_path, "%s/logs", rs_android_home());
  mkdir(g_path, 0770);
  snprintf(g_path, sizeof g_path, "%s/logs/" LOG_NAME ".log", rs_android_home());
  snprintf(before, sizeof before, "%s/logs/" LOG_BEFORE ".log", rs_android_home());
  rename(g_path, before);
  if (!rs_android_log_join(rs_android_home())) {
    pthread_t t;
    if (!pthread_create(&t, NULL, log_thread, NULL)) pthread_detach(t);
  }
  last_exit(jnienv);
}

// The output of this process into the log as it is: what the start does, and a second process of the app's
int rs_android_log_join(const char *home) {
  char path[600];
  snprintf(path, sizeof path, "%s/logs/" LOG_NAME ".log", home);
  int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0660);
  if (fd < 0) {
    __android_log_print(ANDROID_LOG_ERROR, "rs-rearmed", "no log: %s: %s", path, strerror(errno));
    return -1;
  }
  dup2(fd, 1), dup2(fd, 2), close(fd);
  setvbuf(stderr, NULL, _IOLBF, 0), setvbuf(stdout, NULL, _IOLBF, 0);
  return 0;
}

// --- a crash
// --------------------------------------------------------------------------------------------------------------
static const int k_ends[] = {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE, SIGTRAP, SIGSYS};
static struct sigaction g_before[NSIG];
static void (*g_report)(int, siginfo_t *, void *);
static atomic_flag g_reported = ATOMIC_FLAG_INIT;

static void on_crash(int sig, siginfo_t *si, void *uc) {
  // Android's handler back first: a fault in the report, or another thread's, is its own to tell
  for (size_t i = 0; i < sizeof k_ends / sizeof *k_ends; i++) sigaction(k_ends[i], &g_before[k_ends[i]], NULL);
  if (!atomic_flag_test_and_set(&g_reported)) {
    g_report(sig, si, uc);
    alarm(0);  // (the report's own time limit, lp_host_fault: Android's takes the time it takes)
    const struct timespec nap = {0, 100000000};
    nanosleep(&nap, NULL);  // (logcat gets the lines too)
  }
  const struct sigaction *b = &g_before[sig];
  if (b->sa_flags & SA_SIGINFO && b->sa_sigaction) b->sa_sigaction(sig, si, uc);
  else if (!(b->sa_flags & SA_SIGINFO) && b->sa_handler != SIG_DFL && b->sa_handler != SIG_IGN) b->sa_handler(sig);
  else {  // none: the system's default. A fault happens again as this returns, a signal sent has to be sent again
    signal(sig, SIG_DFL);
    if (si->si_code <= 0) syscall(SYS_tgkill, getpid(), gettid(), sig);
  }
}

void rs_android_on_crash(void (*report)(int, siginfo_t *, void *)) {
  g_report = report;
  struct sigaction sa = {0};
  sa.sa_sigaction = on_crash;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
  for (size_t i = 0; i < sizeof k_ends / sizeof *k_ends; i++) sigaction(k_ends[i], &sa, &g_before[k_ends[i]]);
}
