// The app without a game (as the iOS app's stub engine). Started by its icon it is the phone probe (probe.c): what the
// phone has, on the screen and in the log. With arguments (am start --esa args a,b) it is the shared half with a window
// drawn by a thread of its own, as the game's is, the sound through the shared audio layer, and checks:
//   net       the sockets, the look-ups and the programs, before and after the network guard's filter
//   files     what the app's two folders can do
//   dl        a library loaded from the app's folders
//   audio     a quiet tone through the Darwin layer on AAudio, and the inputs' levels read back, for 5 s
//   loop      as audio, with a short beep a second, and the time each takes to come back in at the first input (the
//             speaker to the microphone, or a cable from the headphones to the guitar's input), through all of the
//             game's own layer. It is heard.
//   loop=self the measure of loop checked on the output itself, 30 ms later
//   run=N     the window for N seconds (default 0: until the end)
//   die=HOW   the log's test (android/test/crash_log.sh): numbered lines from four threads, then the end by HOW: fault,
//             bus, abort, trap, exit, fail (rs_android_fail), or check, which only looks at the run before's log
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <linux/netlink.h>
#include <math.h>
#include <netdb.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <unwind.h>

#include <GLES3/gl32.h>
#include <SDL3/SDL_main.h>

#include "dw_audio.h"
#include "rs_android.h"
#include "rs_audio_aaudio.h"
#include "rsl_sdl.h"
#include "stub.h"

void rs_netguard_start(const char *log);
int rs_netguard_filter(void);

const char rs_android_tag[] = "probe", rs_android_search[] = "SHIFT";
const int rs_android_takes_args = 1;
void rs_android_edition_env(const char *home) { (void)home; }

static _Atomic int g_x, g_y, g_down, g_key;
// The input as an edition's shell gets it: SDL's events, the touch screen's and the key bar's among them
static void input(const SDL_Event *e) {
  switch (e->type) {
    case SDL_EVENT_MOUSE_MOTION: g_x = (int)e->motion.x, g_y = (int)e->motion.y; break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
      g_down = e->button.down;
      LOG("button %d %s at %d,%d\n", e->button.button, g_down ? "down" : "up", g_x, g_y);
      break;
    case SDL_EVENT_MOUSE_WHEEL: LOG("wheel %+.1f\n", (double)e->wheel.y); break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
      int mac = rsl_mac_modifier_keycode(e->key.scancode), c = rsl_cocoa_character(e->key.scancode, e->key.mod);
      g_key = e->key.down;
      LOG("key 0x%02x %s '%c'\n", mac >= 0 ? mac : rsl_mac_keycode(e->key.scancode), g_key ? "down" : "up",
          c >= 32 && c < 127 ? c : '.');
      break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST: LOG("focus lost\n"); break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: LOG("focus gained\n"); break;
    default: break;
  }
}

double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// --- net ---
static void sock(const char *name, int family, int type, int proto) {
  int fd = socket(family, type, proto), e = errno;
  long raw = syscall(SYS_socket, family, type, proto);
  int re = errno;
  LOG("  socket(%s): %s; by a raw system call: %s\n", name, fd >= 0 ? "made" : strerror(e),
      raw >= 0 ? "made" : strerror(re));
  if (fd >= 0) close(fd);
  if (raw >= 0) close((int)raw);
}
static void child(const char *what, char *const argv[]) {
  int p[2];
  if (pipe(p)) return;
  pid_t pid = fork();
  if (!pid) {
    dup2(p[1], 1), dup2(p[1], 2);
    close(p[0]), close(p[1]);
    execv(argv[0], argv);
    dprintf(2, "execv: %s", strerror(errno));
    _exit(127);
  }
  close(p[1]);
  char out[300] = "";
  size_t n = 0;
  for (ssize_t r; n < sizeof out - 1 && (r = read(p[0], out + n, sizeof out - 1 - n)) > 0;) n += (size_t)r;
  out[n] = 0;
  close(p[0]);
  int st;
  waitpid(pid, &st, 0);
  for (char *c = out; *c; c++) if (*c == '\n') *c = ' ';
  LOG("  %s: status %d: %s\n", what, WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st), out);
}
// Programs that could fetch for the app: Android's download manager and its media player. A URL of this phone's own.
static const char *thrown(JNIEnv *env) {
  static char out[300];
  jthrowable x = (*env)->ExceptionOccurred(env);
  if (!x) return "no refusal";
  (*env)->ExceptionClear(env);
  jstring s = (*env)->CallObjectMethod(
      env, x,
      (*env)->GetMethodID(env, (*env)->FindClass(env, "java/lang/Throwable"), "toString", "()Ljava/lang/String;"));
  const char *t = (*env)->GetStringUTFChars(env, s, NULL);
  snprintf(out, sizeof out, "%s", t);
  (*env)->ReleaseStringUTFChars(env, s, t);
  return out;
}
static void others_fetch(void) {
  JNIEnv *env = SDL_GetAndroidJNIEnv();
  jobject act = SDL_GetAndroidActivity();
  jclass ctx = (*env)->FindClass(env, "android/content/Context"), uri = (*env)->FindClass(env, "android/net/Uri");
  jstring url = (*env)->NewStringUTF(env, "http://127.0.0.1:9/x");
  jobject u = (*env)->CallStaticObjectMethod(
      env, uri, (*env)->GetStaticMethodID(env, uri, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"), url);
  jobject dm = (*env)->CallObjectMethod(
      env, act, (*env)->GetMethodID(env, ctx, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;"),
      (*env)->NewStringUTF(env, "download"));
  jclass rq = (*env)->FindClass(env, "android/app/DownloadManager$Request");
  jobject r = (*env)->NewObject(env, rq, (*env)->GetMethodID(env, rq, "<init>", "(Landroid/net/Uri;)V"), u);
  (*env)->CallLongMethod(
      env, dm,
      (*env)->GetMethodID(env, (*env)->GetObjectClass(env, dm), "enqueue", "(Landroid/app/DownloadManager$Request;)J"),
      r);
  LOG("  DownloadManager.enqueue: %s\n", thrown(env));
  jclass mp = (*env)->FindClass(env, "android/media/MediaPlayer");
  jobject m = (*env)->NewObject(env, mp, (*env)->GetMethodID(env, mp, "<init>", "()V"));
  (*env)->CallVoidMethod(env, m, (*env)->GetMethodID(env, mp, "setDataSource", "(Ljava/lang/String;)V"), url);
  LOG("  MediaPlayer.setDataSource(http): %s\n", thrown(env));
  (*env)->CallVoidMethod(env, m, (*env)->GetMethodID(env, mp, "prepare", "()V"));
  LOG("  MediaPlayer.prepare: %s\n", thrown(env));
}
static void net_once(void) {
  sock("inet, stream", AF_INET, SOCK_STREAM, 0);
  sock("inet, datagram", AF_INET, SOCK_DGRAM, 0);
  sock("inet, icmp", AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
  sock("inet6, stream", AF_INET6, SOCK_STREAM, 0);
  sock("packet", AF_PACKET, SOCK_RAW, 0);
  sock("bluetooth", 31, SOCK_STREAM, 3);
  sock("vsock", 40, SOCK_STREAM, 0);
  sock("unix", AF_UNIX, SOCK_STREAM, 0);
  sock("netlink", AF_NETLINK, SOCK_RAW, NETLINK_ROUTE);
  struct addrinfo *a = NULL;
  double t = now_s();
  int r = getaddrinfo("example.com", "80", NULL, &a);
  LOG("  getaddrinfo(example.com), %.0f ms: %s\n", (now_s() - t) * 1e3, r ? gai_strerror(r) : "answered");
  if (a) freeaddrinfo(a);
  // past the guard's form of the name: the C library's own
  int (*real)(const char *, const char *, const struct addrinfo *, struct addrinfo **) =
      dlsym(RTLD_NEXT, "getaddrinfo");
  a = NULL;
  if (real)
    r = real("example.com", "80", NULL, &a),
    LOG("  the C library's getaddrinfo(example.com): %s\n", r ? gai_strerror(r) : "answered");
  if (a) freeaddrinfo(a);
  // netd's own socket (what the C library asks for names): local, so what stands in the way is netd itself
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un un = {.sun_family = AF_UNIX, .sun_path = "/dev/socket/dnsproxyd"};
  LOG("  connect(/dev/socket/dnsproxyd): %s\n",
      connect(fd, (struct sockaddr *)&un, sizeof un) ? strerror(errno) : "connected");
  close(fd);
  others_fetch();
  child("sh starts a program (toybox nc)",
        (char *[]){"/system/bin/sh", "-c", "echo hi | toybox nc -w 1 1.1.1.1 80; echo nc says $?; id -G", NULL});
}

// --- files ---
static void file_in(const char *name, const char *dir) {
  char a[700], b[700];
  struct stat s;
  LOG("  %s: %s\n", name, dir);
  snprintf(a, sizeof a, "%s/Probe.txt", dir), snprintf(b, sizeof b, "%s/probe.TXT", dir);
  int fd = open(a, O_CREAT | O_RDWR | O_TRUNC, 0660);
  LOG("    made a file: %s\n", fd >= 0 ? "yes" : strerror(errno));
  if (fd < 0) return;
  if (write(fd, "x", 1) < 0) LOG("    write: %s\n", strerror(errno));
  close(fd);
  LOG("    letter case: %s\n", stat(b, &s) ? "told apart" : "not told apart");
  snprintf(b, sizeof b, "%s/probe.link", dir);
  unlink(b);
  LOG("    a symbolic link: %s\n", symlink("Probe.txt", b) ? strerror(errno) : "made");
  unlink(b);
  LOG("    a hard link: %s\n", link(a, b) ? strerror(errno) : "made");
  unlink(b);
  snprintf(b, sizeof b, "%s/speed.bin", dir);
  size_t n = 64u << 20;
  char *m = malloc(n);
  memset(m, 0x5a, n);
  double t = now_s();
  fd = open(b, O_CREAT | O_RDWR | O_TRUNC, 0660);
  if (fd < 0 || write(fd, m, n) != (ssize_t)n) LOG("    speed: %s\n", strerror(errno));
  fsync(fd);
  double w = now_s() - t;
  posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
  t = now_s();
  lseek(fd, 0, SEEK_SET);
  if (read(fd, m, n) < 0) LOG("    read: %s\n", strerror(errno));
  double r = now_s() - t;
  t = now_s();
  for (int i = 0; i < 20000; i++) stat(a, &s);
  double st = now_s() - t;
  t = now_s();
  for (int i = 0; i < 20000; i++) if (pread(fd, m, 4096, (off_t)((unsigned)i * 7919u % (n / 4096)) * 4096) < 0) break;
  double pr = now_s() - t;
  void *map = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
  LOG("    64 MB written in %.0f ms, read in %.0f ms; a stat %.1f us, a read of 4 KB %.1f us; mmap %s\n", w * 1e3,
      r * 1e3, st / 20000 * 1e6, pr / 20000 * 1e6, map == MAP_FAILED ? strerror(errno) : "works");
  close(fd), unlink(b), free(m);
}

// --- dl ---
static void copy_file(const char *from, const char *to, int mode) {
  unlink(to);
  int in = open(from, O_RDONLY), out = open(to, O_CREAT | O_WRONLY | O_TRUNC, 0700);
  char buf[65536];
  for (ssize_t n; in >= 0 && out >= 0 && (n = read(in, buf, sizeof buf)) > 0;)
    if (write(out, buf, (size_t)n) < 0) break;
  close(in), close(out);
  chmod(to, (mode_t)mode);
}
static void dl_one(const char *what, const char *path) {
  void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  int (*f)(void) = h ? dlsym(h, "rs_probe_mod") : NULL;
  LOG("  dlopen of %s: %s\n", what,
      !h  ? dlerror()
      : f ? (f() == 42 ? "loaded, and it calls back into the app" : "loaded, a wrong answer")
          : "loaded, no symbol");
  // Java's way, which from targetSdk 37 wants the file read only
  JNIEnv *env = SDL_GetAndroidJNIEnv();
  jclass sys = (*env)->FindClass(env, "java/lang/System");
  (*env)->CallStaticVoidMethod(env, sys, (*env)->GetStaticMethodID(env, sys, "load", "(Ljava/lang/String;)V"),
                               (*env)->NewStringUTF(env, path));
  jthrowable x = (*env)->ExceptionOccurred(env);
  if (x) {
    (*env)->ExceptionClear(env);
    jstring s = (*env)->CallObjectMethod(
        env, x,
        (*env)->GetMethodID(env, (*env)->FindClass(env, "java/lang/Throwable"), "toString", "()Ljava/lang/String;"));
    const char *t = (*env)->GetStringUTFChars(env, s, NULL);
    LOG("  System.load of %s: %s\n", what, t);
    (*env)->ReleaseStringUTFChars(env, s, t);
  } else {
    LOG("  System.load of %s: loaded\n", what);
  }
}
__attribute__((visibility("default"))) int rs_probe_back(void) { return 41; }

static void dl(void) {
  char made[600];
  snprintf(made, sizeof made, "%s/mods", SDL_GetAndroidExternalStoragePath());
  LOG("  the app's own mods folder: %s\n", mkdir(made, 0770) ? strerror(errno) : "made");
  Dl_info me = {0};
  dladdr((void *)dl, &me);
  LOG("  this library: %s\n", me.dli_fname);
  char mod[700], w[700], ro[700], ext[700];
  snprintf(mod, sizeof mod, "%s/mods/librsprobe.so",
           SDL_GetAndroidExternalStoragePath());  // (put there by the test, with adb push)
  snprintf(w, sizeof w, "%s/probe-w.so", SDL_GetAndroidInternalStoragePath());
  snprintf(ro, sizeof ro, "%s/probe-ro.so", SDL_GetAndroidInternalStoragePath());
  snprintf(ext, sizeof ext, "%s", mod);
  int fd = open(mod, O_RDONLY);
  LOG("  the pushed file: %s\n", fd < 0 ? strerror(errno) : "can be read");
  close(fd);
  if (fd < 0) return;
  copy_file(mod, w, 0700), copy_file(mod, ro, 0500);
  dl_one("a file in the shared storage, as pushed", ext);
  dl_one("a copy in the app's private folder, writable", w);
  dl_one("a copy in the app's private folder, read only", ro);
  child("a program in the app's private folder run", (char *[]){ro, NULL});
  void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  LOG("  memory made executable: %s\n", mprotect(p, 4096, PROT_READ | PROT_EXEC) ? strerror(errno) : "yes");
  void *four = mmap(NULL, 4ull << 30, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  LOG("  4 GB of addresses in one piece: %s; page size %ld\n", four == MAP_FAILED ? strerror(errno) : "yes",
      sysconf(_SC_PAGESIZE));
  struct rlimit l;
  getrlimit(RLIMIT_NOFILE, &l);
  LOG("  open files at most %llu (hard %llu)\n", (unsigned long long)l.rlim_cur, (unsigned long long)l.rlim_max);
}

// --- audio: the shared layer (linux/darwin/dw_audio.c) with AAudio behind it ---
static _Atomic unsigned g_rendered, g_heard;
static _Atomic float g_peak;
static int g_loop;
static int heard(uint32_t dev, const void *now, const void *input, const void *it, void *out, const void *ot,
                 void *client);
static _Atomic int64_t g_beep_ns;  // when the last beep's first frame was handed to the output, until it is heard
static double g_trips[64];
static _Atomic int g_ntrips;
static int64_t now_ns(void) { return (int64_t)(now_s() * 1e9); }
static int tone(void *ref, uint32_t *flags, const time_stamp *when, uint32_t bus, uint32_t frames, buffer_list *d) {
  (void)ref, (void)flags, (void)when, (void)bus;
  static double ph;
  float *o = d->buffers[0].data;
  if (g_loop) {  // 5 ms of 2 kHz, a second apart
    static uint32_t at;
    for (uint32_t i = 0; i < frames; i++, at = (at + 1) % 48000) {
      if (!at) atomic_store(&g_beep_ns, now_ns() + (int64_t)i * 1000000000 / 48000);
      o[2 * i] = o[2 * i + 1] = at < 240 ? 0.2f * (float)sin(2 * M_PI * 2000 * at / 48000) : 0;
    }
    atomic_fetch_add(&g_rendered, frames);
    if (g_loop == 2) {  // loop=self: the output handed back 1,440 frames later, as a check of the measure: 30 ms to it
      static float kept[1440 + 4096], out[4096];
      if (frames > 4096) return 0;
      for (uint32_t i = 0; i < frames; i++) kept[1440 + i] = o[2 * i];
      memcpy(out, kept, frames * sizeof *out);
      memmove(kept, kept + frames, 1440 * sizeof *kept);
      struct { uint32_t count; audio_buffer b; } in = {1, {1, frames * 4, out}};
      heard(0, NULL, &in, NULL, NULL, NULL, NULL);
    }
    return 0;
  }
  for (uint32_t i = 0; i < frames; i++, ph += 2 * M_PI * 440 / 48000) o[2 * i] = o[2 * i + 1] = 0.01f * (float)sin(ph);
  atomic_fetch_add(&g_rendered, frames);
  return 0;
}
static int heard(uint32_t dev, const void *now, const void *input, const void *it, void *out, const void *ot,
                 void *client) {
  (void)dev, (void)now, (void)it, (void)out, (void)ot, (void)client;
  const struct { uint32_t count; audio_buffer b; } *in = input;
  const float *x = in->b.data;
  float peak = 0;
  for (uint32_t i = 0; i < in->b.bytes / 4; i++) if (fabsf(x[i]) > peak) peak = fabsf(x[i]);
  int64_t beep = g_loop ? atomic_load(&g_beep_ns) : 0;
  static float floor_ = 0.01f;  // what the input has without a beep: the most in the time before each
  uint32_t ch = in->b.channels, n = in->b.bytes / 4 / ch;
  if (beep && now_ns() - beep < 600000000) {
    for (uint32_t i = 0; i < n; i++)
      if (fabsf(x[i * ch]) > 4 * floor_) {  // (this piece is handed over once its last frame has come)
        double ms = (double)(now_ns() - beep) / 1e6 - (double)(n - i) * 1000 / 48000;
        int k = atomic_load(&g_ntrips);
        if (ms > 1 && k < 64) g_trips[k] = ms, atomic_store(&g_ntrips, k + 1);
        atomic_store(&g_beep_ns, 0);
        break;
      }
  } else if (g_loop) {
    floor_ = floor_ * 0.98f + 0.02f * (peak > 0.002f ? peak : 0.002f);
  }
  if (peak > atomic_load(&g_peak)) atomic_store(&g_peak, peak);
  atomic_fetch_add(&g_heard, in->b.bytes / 4 / in->b.channels);
  return 0;
}
#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
static int changed(uint32_t o, uint32_t n, const prop_address *a, void *u) {
  (void)o, (void)n, (void)a, (void)u;
  LOG("  the inputs have changed\n");
  return 0;
}
static int by_size(const void *a, const void *b) { return *(const double *)a < *(const double *)b ? -1 : 1; }
// The inputs the layer lists, the output's own entry aside
static int inputs(uint32_t *ids, int max) {
  static int once;
  if (!once++) {
    dw_audio_set_backend(rs_aaudio_backend());
    prop_address devs = {CC('d', 'e', 'v', '#'), CC('g', 'l', 'o', 'b'), 0};
    dw_AudioObjectAddPropertyListener(1, &devs, changed, NULL);
  }
  prop_address devs = {CC('d', 'e', 'v', '#'), CC('g', 'l', 'o', 'b'), 0};
  uint32_t all[40], size = sizeof all;
  int n = 0;
  if (dw_AudioObjectGetPropertyData(1, &devs, 0, NULL, &size, all)) return 0;
  for (uint32_t i = 0; i < size / 4 && n < max; i++) if (all[i] != 0x101) ids[n++] = all[i];
  return n;
}
unsigned char dw_CFStringGetCString(const void *string, char *buffer, long size,
                                    uint32_t encoding);  // (linux/darwin/dw_cf.c)
void dw_CFRelease(void *object);
int stub_input(int microphone) {
  uint32_t ids[40];
  int n = inputs(ids, 40);
  for (int i = 0; i < n; i++) {
    prop_address name = {CC('l', 'n', 'a', 'm'), CC('g', 'l', 'o', 'b'), 0};
    void *s = NULL;
    uint32_t size = sizeof s;
    char t[128] = "";
    if (!dw_AudioObjectGetPropertyData(ids[i], &name, 0, NULL, &size, &s) && s)
      dw_CFStringGetCString(s, t, sizeof t, 0x08000100 /* UTF-8 */), dw_CFRelease(s);
    if ((strcmp(t, "Microphone") == 0) == microphone) return i;
  }
  return -1;
}

// The output and input AT (-1: none) through the game's layer for SECS: LOOP 1 the beeps timed, 2 the measure itself
stub_heard stub_audio(int at, double secs, int loop, void (*tick)(float peak)) {
  stub_heard r = {0};
  uint32_t ids[40];
  int n = inputs(ids, 40);
  LOG("  %d inputs\n", n);
  g_loop = loop;
  atomic_store(&g_ntrips, 0), atomic_store(&g_beep_ns, 0), atomic_store(&g_peak, 0);
  graph *g = NULL;
  int32_t node = 0;
  unit *u = NULL;
  component out = {CC('a', 'u', 'o', 'u'), CC('d', 'e', 'f', ' '), CC('a', 'p', 'p', 'l'), 0, 0};
  dw_NewAUGraph(&g), dw_AUGraphAddNode(g, &out, &node), dw_AUGraphNodeInfo(g, node, NULL, &u);
  stream_format f = {48000.0, CC('l', 'p', 'c', 'm'), 0x1 | 0x8, 8, 1, 8, 2, 32, 0};
  render_callback cb = {tone, NULL};
  dw_AudioUnitSetProperty(u, 8, 1, 0, &f, sizeof f), dw_AUGraphSetNodeInputCallback(g, node, 0, &cb);
  dw_AUGraphInitialize(g);
  double t0 = now_s();
  int e = dw_AUGraphStart(g);
  LOG("  the output's start: %d, %.0f ms\n", e, (now_s() - t0) * 1e3);
  uint32_t dev = at >= 0 && at < n && loop != 2 ? ids[at] : 0;
  io_proc id = NULL;
  if (dev) {
    t0 = now_s();
    e = dw_AudioDeviceCreateIOProcID(dev, heard, NULL, &id);
    if (!e) e = dw_AudioDeviceStart(dev, id);
    LOG("  the input 0x%x's start: %d, %.0f ms\n", dev, e, (now_s() - t0) * 1e3);
  }
  for (int i = 0; i < (int)secs; i++) {
    unsigned a = g_rendered, b = g_heard;
    float peak = 0;
    for (int k = 0; k < 4; k++) {
      usleep(250000);
      float p = atomic_exchange(&g_peak, 0);
      if (p > peak) peak = p;
      if (tick) tick(p);
    }
    char line[300];
    rs_aaudio_describe(line, sizeof line);
    if (peak > r.peak) r.peak = peak;
    r.played += g_rendered - a, r.heard += g_heard - b;
    LOG("  %u frames played, %u heard, peak %.4f; %s\n", g_rendered - a, g_heard - b, (double)peak, line);
  }
  if (dev) dw_AudioDeviceStop(dev, id), dw_AudioDeviceDestroyIOProcID(dev, id);
  dw_AUGraphStop(g), dw_DisposeAUGraph(g);
  int k = atomic_load(&g_ntrips);
  if (loop && k > 2) {
    qsort(g_trips, (size_t)k, sizeof *g_trips, by_size);
    r.beeps = k, r.loop_ms = g_trips[k / 2];
    LOG("  loop: %d beeps came back, after %.1f ms (the middle one; %.1f to %.1f)\n", k, g_trips[k / 2], g_trips[0],
        g_trips[k - 1]);
  } else if (loop) {
    LOG("  loop: no beep was heard back (the volume up, and nothing plugged in or a cable from the output to the "
        "input)\n");
  }
  return r;
}

static void *audio_thread(void *secs) {
  stub_audio(0, *(double *)secs, g_loop, NULL);
  return NULL;
}

// --- die: the log's test ---
// Each thread counts a line once it is written, in a file that outlives the process: what the log has to have.
static _Atomic uint32_t *g_said;
static void *say_lines(void *arg) {
  int me = (int)(intptr_t)arg;
  for (uint32_t i = 1;; i++) {
    fprintf(stderr, "line %d %u, which has a few more words to be as long as the game's lines often are\n", me, i);
    atomic_store(&g_said[me], i);
    if (i % 16 == 0) usleep(1000);
  }
  return NULL;
}
// (dladdr and the unwinder aren't for a signal's handler, strictly: the log has the first line by then)
static _Unwind_Reason_Code crash_frame(struct _Unwind_Context *c, void *n) {
  char m[300];
  void *at = (void *)_Unwind_GetIP(c);
  Dl_info d = {0};
  dladdr(at, &d);
  const char *lib = d.dli_fname ? strrchr(d.dli_fname, '/') : NULL;
  int k = snprintf(m, sizeof m, "probe:   %s+0x%lx %s\n", lib ? lib + 1 : "?",
                   (unsigned long)((char *)at - (char *)d.dli_fbase), d.dli_sname ? d.dli_sname : "");
  if (write(2, m, (size_t)k) < 0) return _URC_END_OF_STACK;
  return ++*(int *)n < 32 ? _URC_NO_REASON : _URC_END_OF_STACK;
}
static void crash_report(int sig, siginfo_t *si, void *uc) {
  (void)uc;
  char m[120];
  int n = snprintf(m, sizeof m, "\nprobe: signal %d: address %p\n", sig, si->si_addr);
  if (write(2, m, (size_t)n) < 0) return;
  alarm(5);  // (a report that hangs ends the process, as lp_host_fault's)
  n = 0;
  _Unwind_Backtrace(crash_frame, &n);
}
void stub_catch_crashes(void) { rs_android_on_crash(crash_report); }
// The run before, had it been one of these: the lines its threads had written, looked for in its log
static void check_log(const char *path) {
  uint32_t said[4], most[4] = {0}, found[4] = {0};
  int fd = open(path, O_RDONLY), told = 0, end = 0;
  if (fd < 0) return;
  ssize_t n = read(fd, said, sizeof said);
  close(fd), unlink(path);
  if (n != sizeof said) return;
  char log[600], line[1024], how[40] = "?";
  snprintf(log, sizeof log, "%s/logs/previous-run.log", rs_android_home());
  FILE *f = fopen(log, "r");
  while (f && fgets(line, sizeof line, f)) {
    unsigned t, i;
    if (sscanf(line, "line %u %u,", &t, &i) == 2 && t < 4 && i <= said[t]) found[t] += i == most[t] + 1, most[t] = i;
    if (sscanf(line, "probe: the end by %39s", how) == 1) end = 1;
    told |= !strncmp(line, "probe: signal", 13);
  }
  if (f) fclose(f);
  unsigned all = 0, lost = 0;
  for (int t = 0; t < 4; t++) all += said[t], lost += said[t] - found[t];
  LOG("the log's test: by %s, %u lines written, %u lost, a crash's report %s\n", how, all, lost + !end,
      told ? "there" : "not there");
  snprintf(log, sizeof log, "%s/crash-log.txt", SDL_GetAndroidExternalStoragePath());  // (for the script: every run's)
  if ((f = fopen(log, "a"))) fprintf(f, "%s %u %u %d\n", how, all, lost + !end, told), fclose(f);
}
static void die(const char *how) {
  char path[600];
  snprintf(path, sizeof path, "%s/said", rs_android_home());
  check_log(path);
  if (!strcmp(how, "check")) _exit(0);
  int fd = open(path, O_CREAT | O_RDWR | O_TRUNC, 0600);
  if (fd < 0 || ftruncate(fd, 4096)) return;
  g_said = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (g_said == MAP_FAILED) return;
  pthread_t t;
  for (int i = 0; i < 4; i++) pthread_create(&t, NULL, say_lines, (void *)(intptr_t)i);
  usleep(300000 + (unsigned)getpid() % 97 * 1000);
  LOG("the end by %s\n", how);
  if (!strcmp(how, "fault")) *(volatile int *)16 = 1;
  if (!strcmp(how, "bus")) raise(SIGBUS);
  if (!strcmp(how, "abort")) abort();
  if (!strcmp(how, "trap")) __builtin_trap();
  if (!strcmp(how, "fail")) rs_android_fail("The log's test: this message closes the app.");
  _exit(3);
}

// --- the window: a thread of its own draws it, as the game's does ---
static SDL_Window *g_win;
static SDL_GLContext g_gl;
static _Atomic int g_end;
static void let_go(void *u) { (void)u; SDL_GL_MakeCurrent(g_win, NULL); }
static void take(void *u) {
  (void)u;
  if (!SDL_GL_MakeCurrent(g_win, g_gl)) LOG("the context can't be made current again: %s\n", SDL_GetError());
}
static void *frames(void *arg) {
  (void)arg;
  pthread_setname_np(pthread_self(), "game");
  if (!SDL_GL_MakeCurrent(g_win, g_gl)) LOG("no context on the game's thread: %s\n", SDL_GetError());
  LOG("GL: %s, %s\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));
  GLuint tex;
  glGenTextures(1, &tex), glBindTexture(GL_TEXTURE_2D, tex);  // (lost with the context, were that lost)
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
  SDL_GL_SetSwapInterval(1);
  unsigned n = 0, bad = 0;
  double t0 = now_s(), last = t0;
  while (!atomic_load(&g_end)) {
    if (rs_android_gate(let_go, take, NULL)) {
      LOG("the frames go on: the texture is %s, GL error 0x%x\n", glIsTexture(tex) ? "still there" : "lost",
          glGetError());
      last = now_s(), n = 0;
    }
    int w, h;
    SDL_GetWindowSizeInPixels(g_win, &w, &h);
    glViewport(0, 0, w, h);
    glClearColor(g_key ? 0.6f : 0.05f, g_down ? 0.6f : 0.1f, 0.25f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(g_x - 20, h - g_y - 20, 40, 40), glClearColor(1, 1, 1, 1), glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    if (!SDL_GL_SwapWindow(g_win) && !bad++) LOG("a swap failed: %s\n", SDL_GetError());
    n++;
    double t = now_s();
    if (t - last >= 5) LOG("%.1f frames a second, %u swaps failed\n", n / (t - last), bad), last = t, n = 0, bad = 0;
  }
  let_go(NULL);
  return NULL;
}

int main(int argc, char **argv) {
  double run = 0;
  int do_net = 0, do_files = 0, do_dl = 0, do_audio = 0;
  const char *how = NULL;
  for (int i = 1; i < argc; i++) {
    g_loop |= !strcmp(argv[i], "loop"), do_audio |= g_loop;
    if (!strcmp(argv[i], "loop=self")) g_loop = 2, do_audio = 1;
    do_net |= !strcmp(argv[i], "net"), do_files |= !strcmp(argv[i], "files"), do_dl |= !strcmp(argv[i], "dl");
    do_audio |= !strcmp(argv[i], "audio");
    if (!strncmp(argv[i], "run=", 4)) run = atof(argv[i] + 4);
    if (!strncmp(argv[i], "die=", 4)) how = argv[i] + 4;
  }
  stub_catch_crashes();
  char log[600];
  snprintf(log, sizeof log, "%s/logs/netguard.log", rs_android_home());
  if (argc > 3 && !strcmp(argv[1], "--deploy")) {  // (after the guard's filter, as the editions do it)
    rs_netguard_start(log);
    rs_netguard_filter();
    rs_android_deploy(argv[2], argv[3]);
    rs_android_close();
  }
  if (argc < 2) return probe_main(log);  // started by its icon
  if (how) die(how);
  if (do_net) LOG("net, before the guard's filter:\n"), net_once();
  rs_netguard_start(log);
  int f = rs_netguard_filter();
  LOG("network guard: the system-call filter %s\n", f ? "could not be set" : "is on");
  if (do_net) LOG("net, with the filter:\n"), net_once();
  if (do_files)
    LOG("files:\n"), file_in("shared storage", SDL_GetAndroidExternalStoragePath()),
        file_in("private storage", rs_android_home());
  if (do_dl) LOG("dl:\n"), dl();
  if (!SDL_Init(SDL_INIT_VIDEO)) LOG("SDL: %s\n", SDL_GetError());
  rs_android_init();
  rs_android_ready();
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  g_win =
      SDL_CreateWindow("probe", 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  g_gl = g_win ? SDL_GL_CreateContext(g_win) : NULL;
  if (!g_gl) LOG("no window: %s\n", SDL_GetError());
  SDL_GL_MakeCurrent(g_win, NULL);
  int w = 0, h = 0;
  SDL_Rect safe = {0};
  SDL_GetWindowSizeInPixels(g_win, &w, &h), SDL_GetWindowSafeArea(g_win, &safe);
  const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
  int gw, gh;
  rs_android_screen(0, 1, &gw, &gh);
  LOG("the game's screen would be %dx%d\n", gw, gh);
  LOG("window %dx%d, clear of cut-outs %d,%d %dx%d, density %.2f, %.0f Hz\n", w, h, safe.x, safe.y, safe.w, safe.h,
      SDL_GetWindowPixelDensity(g_win), m ? m->refresh_rate : 0);
  pthread_t t, a = 0;
  pthread_create(&t, NULL, frames, NULL);
  if (do_audio) {
    static double secs = 0;
    secs = run > 2 ? run - 2 : 1e9;
    pthread_create(&a, NULL, audio_thread, &secs);
  }
  double t0 = now_s();
  while (run <= 0 || now_s() - t0 < run) {
    SDL_Event e;
    if (!SDL_WaitEventTimeout(&e, rs_android_wait_ms())) continue;
    do {
      if (e.type == SDL_EVENT_QUIT) goto out;
      if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) LOG("window now %dx%d\n", e.window.data1, e.window.data2);
      if (!rs_android_event(&e)) input(&e);
    } while (SDL_PollEvent(&e));
  }
out:
  atomic_store(&g_end, 1);
  pthread_join(t, NULL);
  if (do_audio) pthread_join(a, NULL);
  LOG("done\n");
  usleep(100000);
  _exit(0);
}
