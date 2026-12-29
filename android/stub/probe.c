// The phone probe: what a phone has that the game will ask of it, before any game file is on it. It runs by itself in
// about a minute, shows on the screen how far it is and what it found, and has all of it in the log
// (logs/last-run.log), with a copy as it goes where adb can read it (Android/data/<package>/files) and one in the
// phone's Downloads at the end.
//
//   the phone     its chip, Android, page size, addresses, memory, screen and heat (RsProbe.java has Android's part)
//   the guard     the network guard's filter set, and what it is there to refuse tried: the C library's calls, raw
//   system
//                 calls and a program started from here. The targets are ones that can't reach anyone (TEST-NET-1,
//                 .invalid), as in tools/ws8/netguard/netguard_test.c
//   OpenGL ES     the driver's strings, extensions, compressed formats and limits
//   the driver    win-x86/test/d3d9_test.c, the D3D9 layer's own test, in each of its forms (RsProbe's process)
//   the sound     the devices; AAudio's streams opened both ways; then the game's own layer, beeping quietly for a few
//                 seconds to time the way from the speaker to the microphone. Of what is heard only the level is kept.
#include "stub.h"

#include <EGL/egl.h>
#include <GLES3/gl31.h>
#include <aaudio/AAudio.h>
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <linux/netlink.h>
#include <math.h>
#include <netdb.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "rs_android.h"

void rs_netguard_start(const char *log);
int rs_netguard_filter(void);

// --- the screen
// -------------------------------------------------------------------------------------------------------- The lines so
// far, and the one under way: plain text, drawn by the main thread
#define LINES 24
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { char text[80]; int bad; } g_line[LINES];
static int g_lines;
static char g_now[80];
static _Atomic int g_finished, g_wrong;
static _Atomic float g_level;

static void shown(int bad, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void shown(int bad, const char *fmt, ...) {
  char t[80];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(t, sizeof t, fmt, ap);
  va_end(ap);
  LOG("RESULT %s%s\n", bad ? "WRONG " : "", t);
  if (bad) atomic_fetch_add(&g_wrong, 1);
  pthread_mutex_lock(&g_lock);
  if (g_lines < LINES) snprintf(g_line[g_lines].text, sizeof g_line[0].text, "%s", t), g_line[g_lines++].bad = bad;
  pthread_mutex_unlock(&g_lock);
}

// The log so far copied to where adb can read it
static void copy_out(void) {
  const char *to = SDL_GetAndroidExternalStoragePath();
  static const char *const names[] = {"last-run.log", "previous-run.log", "netguard.log"};
  for (int i = 0; to && i < 3; i++) {
    char a[700], b[700], buf[16384];
    snprintf(a, sizeof a, "%s/logs/%s", rs_android_home(), names[i]), snprintf(b, sizeof b, "%s/%s", to, names[i]);
    int in = open(a, O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : open(b, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    for (ssize_t n; in >= 0 && out >= 0 && (n = read(in, buf, sizeof buf)) > 0;)
      if (write(out, buf, (size_t)n) != n) break;
    if (in >= 0) close(in);
    if (out >= 0) close(out);
  }
}

static void step(const char *what) {
  LOG("---- %s\n", what);
  copy_out();
  pthread_mutex_lock(&g_lock);
  snprintf(g_now, sizeof g_now, "%s", what);
  pthread_mutex_unlock(&g_lock);
}

static void draw(SDL_Renderer *r, SDL_Window *win) {
  int w, h;
  SDL_Rect safe;
  SDL_GetRenderOutputSize(r, &w, &h);
  if (!SDL_GetWindowSafeArea(win, &safe)) safe = (SDL_Rect){0, 0, w, h};
  float k = (float)safe.h / 300, m = (float)safe.w / (8 * 68);
  if (m < k) k = m;
  if (k < 1) k = 1;
  float x = (float)safe.x / k + 8, y = (float)safe.y / k + 8;
  SDL_SetRenderScale(r, 1, 1);
  SDL_SetRenderDrawColor(r, 10, 14, 24, 255), SDL_RenderClear(r);
  SDL_SetRenderScale(r, k, k);
  SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
  SDL_RenderDebugText(r, x, y, "RS Re-ARMed: what this phone can do. No game is in this app.");
  SDL_SetRenderDrawColor(r, 150, 160, 180, 255);
  SDL_RenderDebugText(r, x, y + 11, "Nothing is sent, and no sound is recorded: the level alone.");
  y += 28;
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < g_lines; i++, y += 11) {
    if (g_line[i].bad) SDL_SetRenderDrawColor(r, 255, 150, 90, 255);
    else SDL_SetRenderDrawColor(r, 200, 220, 200, 255);
    SDL_RenderDebugText(r, x, y, g_line[i].text);
  }
  y += 8;
  if (atomic_load(&g_finished)) {
    int bad = atomic_load(&g_wrong);
    SDL_SetRenderDrawColor(r, 110, 255, 130, 255);
    if (bad)
      SDL_RenderDebugTextFormat(r, x, y, "FINISHED. %d thing%s to look at (orange). The log has them.", bad,
                                bad > 1 ? "s" : "");
    else SDL_RenderDebugText(r, x, y, "FINISHED. Nothing went wrong.");
    SDL_RenderDebugText(r, x, y + 11,
                        *g_now ? "You can close the app now. The log is in Downloads, as"
                               : "You can close the app now. The log is in the Files app:");
    SDL_RenderDebugText(r, x, y + 22, *g_now ? g_now : "RS Re-ARMed probe, logs, last-run.log");
  } else {
    static const char spin[] = "|/-\\";
    SDL_SetRenderDrawColor(r, 255, 230, 120, 255);
    SDL_RenderDebugTextFormat(r, x, y, "%c %s", spin[SDL_GetTicks() / 200 % 4], g_now);
    SDL_RenderDebugText(r, x, y + 11, "  Please leave the app open. It takes about a minute.");
    float v = atomic_load(&g_level);
    if (v >= 0) {
      SDL_FRect bar = {x + 16, y + 26, 300 * SDL_min(1.0f, sqrtf(v)), 8}, all = {x + 16, y + 26, 300, 8};
      SDL_RenderRect(r, &all), SDL_RenderFillRect(r, &bar);
    }
  }
  pthread_mutex_unlock(&g_lock);
  rs_android_log_frame(0);
  SDL_RenderPresent(r);
}

// --- the phone
// ---------------------------------------------------------------------------------------------------------
static jclass probe_class(JNIEnv *env) {  // (a native thread's FindClass knows Android's classes alone)
  jobject act = SDL_GetAndroidActivity();
  jobject loader = (*env)->CallObjectMethod(env, (*env)->GetObjectClass(env, act),
                                            (*env)->GetMethodID(env, (*env)->FindClass(env, "java/lang/Class"),
                                                                "getClassLoader", "()Ljava/lang/ClassLoader;"));
  return (*env)->CallObjectMethod(env, loader,
                                  (*env)->GetMethodID(env, (*env)->GetObjectClass(env, loader), "loadClass",
                                                      "(Ljava/lang/String;)Ljava/lang/Class;"),
                                  (*env)->NewStringUTF(env, "io.github.bbelgg.rsrearmed.RsProbe"));
}
static int thrown(JNIEnv *env, const char *what) {
  if (!(*env)->ExceptionCheck(env)) return 0;
  LOG("  %s: a Java exception (logcat has it)\n", what);
  (*env)->ExceptionDescribe(env), (*env)->ExceptionClear(env);
  return 1;
}
// RsProbe.WHAT's lines into the log, and the text (the caller's to free)
static char *java_text(const char *what) {
  JNIEnv *env = SDL_GetAndroidJNIEnv();
  if ((*env)->PushLocalFrame(env, 32)) return strdup("");
  jclass c = probe_class(env);
  jstring s = (*env)->CallStaticObjectMethod(
      env, c, (*env)->GetStaticMethodID(env, c, what, "(Landroid/content/Context;)Ljava/lang/String;"),
      SDL_GetAndroidActivity());
  char *all = NULL;
  if (!thrown(env, what) && s) {
    const char *t = (*env)->GetStringUTFChars(env, s, NULL);
    all = strdup(t);
    (*env)->ReleaseStringUTFChars(env, s, t);
  }
  (*env)->PopLocalFrame(env, NULL);
  if (!all) all = strdup("");
  for (const char *p = all; *p;) {
    int n = (int)strcspn(p, "\n");
    LOG("  %.*s\n", n, p);
    p += n + (p[n] == '\n');
  }
  return all;
}

static void lines_of(const char *path, const char *const *want, int most) {
  FILE *f = fopen(path, "r");
  char line[600];
  while (f && fgets(line, sizeof line, f))
    for (const char *const *w = want; *w; w++) if (!strncmp(line, *w, strlen(*w)) && most-- > 0) LOG("  %s", line);
  if (f) fclose(f);
}
static void prop(const char *name, char *v) {
  *v = 0;
  __system_property_get(name, v);
}

static int address_bits(void) {  // of the highest thing mapped, which is the stack
  FILE *f = fopen("/proc/self/maps", "r");
  char line[600];
  uint64_t top = 0;
  while (f && fgets(line, sizeof line, f)) {
    unsigned long long a, b;
    if (sscanf(line, "%llx-%llx", &a, &b) == 2 && b < 1ull << 56 && b > top) top = b;
  }
  if (f) fclose(f);
  int n = 0;
  while ((top - 1) >> n) n++;
  return n;
}

static void phone(void) {
  free(java_text("about"));
  static const char *const props[] = {"ro.build.version.oneui",
                                      "ro.hardware.egl",
                                      "ro.hardware.vulkan",
                                      "ro.gfx.angle.supported",
                                      "ro.opengles.version",
                                      "ro.product.cpu.abi",
                                      "aaudio.mmap_policy",
                                      "aaudio.mmap_exclusive_policy",
                                      "aaudio.hw_burst_min_usec",
                                      "ro.audio.multi_usb_mode",
                                      "ro.vendor.api_level",
                                      "ro.kernel.qemu",
                                      NULL};
  char v[PROP_VALUE_MAX], model[PROP_VALUE_MAX], chip[PROP_VALUE_MAX], os[PROP_VALUE_MAX];
  for (const char *const *p = props; *p; p++) prop(*p, v), LOG("  %s = %s\n", *p, v);
  long page = sysconf(_SC_PAGESIZE);
  int bits = address_bits();
  void *m = malloc(64);
  LOG("  pages of %ld bytes, addresses of %d bits, malloc's pointers %s, %ld processors, %ld of them on\n", page, bits,
      (uintptr_t)m >> 56 ? "with a tag" : "plain", sysconf(_SC_NPROCESSORS_CONF), sysconf(_SC_NPROCESSORS_ONLN));
  free(m);
  void *four = mmap(NULL, 4ull << 30, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  LOG("  4 GB of addresses in one piece: %s\n", four == MAP_FAILED ? strerror(errno) : "yes");
  if (four != MAP_FAILED) munmap(four, 4ull << 30);
  for (int i = 0; i < 16; i++) {
    char path[80], khz[32] = "";
    snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
    FILE *f = fopen(path, "r");
    if (f && fgets(khz, sizeof khz, f)) LOG("  processor %d: up to %d MHz\n", i, atoi(khz) / 1000);
    if (f) fclose(f);
  }
  lines_of("/proc/cpuinfo", (const char *const[]){"Features", "CPU implementer", "CPU part", NULL}, 1 + 2 * 16);
  lines_of("/proc/meminfo", (const char *const[]){"MemTotal", "MemAvailable", "SwapTotal", NULL}, 3);
  lines_of("/proc/version", (const char *const[]){"Linux", NULL}, 1);
  char heat[120];
  rs_android_heat(heat, sizeof heat);
  LOG("  %s\n", heat);
  prop("ro.product.model", model), prop("ro.soc.model", chip), prop("ro.build.version.release", os);
  shown(0, "Phone: %.24s, chip %.12s, Android %.6s", model, *chip ? chip : "?", os);
  shown(four == MAP_FAILED, "Pages %ld KB, addresses %d bits, 4 GB in one piece: %s", page >> 10, bits,
        four == MAP_FAILED ? "no" : "yes");
}

// --- the network guard
// --------------------------------------------------------------------------------------------------
static int g_right, g_failed;
static void check(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void check(int ok, const char *fmt, ...) {
  char t[300];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(t, sizeof t, fmt, ap);
  va_end(ap);
  if (ok) g_right++;
  else g_failed++;
  LOG("  %s  %s\n", ok ? "ok   " : "WRONG", t);
}
static int made(int raw, int family, int type, int proto) {  // 0, or the refusal
  errno = 0;
  int fd = raw ? (int)syscall(SYS_socket, family, type, proto) : socket(family, type, proto);
  if (fd < 0) return errno;
  close(fd);
  return 0;
}

static int wait_for(pid_t pid) {  // a child's end: after ten seconds, ours
  int st = 0;
  for (int i = 0; i < 100; i++, usleep(100000)) if (waitpid(pid, &st, WNOHANG) == pid) return st;
  kill(pid, SIGKILL), waitpid(pid, &st, 0);
  return st;
}

static void guard(const char *log) {
  static const struct { const char *name; int family, type, proto;
  } far[] = {{"inet, stream", AF_INET, SOCK_STREAM, 0},
             {"inet, datagram", AF_INET, SOCK_DGRAM, 0},
             {"inet, icmp", AF_INET, SOCK_DGRAM, IPPROTO_ICMP},
             {"inet6, stream", AF_INET6, SOCK_STREAM, 0},
             {"inet6, datagram", AF_INET6, SOCK_DGRAM, 0},
             {"packet", AF_PACKET, SOCK_RAW, 0},
             {"bluetooth", 31, SOCK_STREAM, 3},
             {"vsock", 40, SOCK_STREAM, 0}};
  enum { FAR = sizeof far / sizeof *far };
  for (int i = 0; i < FAR; i++) {
    int raw = made(1, far[i].family, far[i].type, far[i].proto);
    LOG("  before the filter, a raw socket(%s): %s\n", far[i].name, raw ? strerror(raw) : "made");
  }
  rs_netguard_start(log);
  int on = !rs_netguard_filter();
  char abi[PROP_VALUE_MAX];
  prop("ro.product.cpu.abi", abi);
  int pc = !strncmp(abi, "x86", 3);  // (arm64 code translated in an emulator: no filter can be set, netguard_linux.c)
  LOG("  the system-call filter: %s; no new privileges: %d; seccomp mode %d\n", on ? "set" : "NOT SET",
      prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0), prctl(PR_GET_SECCOMP, 0, 0, 0, 0));
  int raw_made = 0;
  for (int i = 0; i < FAR; i++) {
    int raw = made(1, far[i].family, far[i].type, far[i].proto), e = made(0, far[i].family, far[i].type, far[i].proto);
    raw_made += !raw;
    if (on) {
      check(raw == EACCES, "socket(%s) by a raw system call refused by the filter: %s", far[i].name,
            raw ? strerror(raw) : "made");
      check(e == EACCES, "socket(%s) of the C library refused: %s", far[i].name, e ? strerror(e) : "made");
    } else {
      LOG("  no filter: a raw socket(%s): %s\n", far[i].name, raw ? strerror(raw) : "made");
    }
  }
  check(!made(1, AF_UNIX, SOCK_STREAM, 0) && !made(0, AF_UNIX, SOCK_STREAM, 0), "unix sockets made");
  struct sockaddr_in net = {.sin_family = AF_INET, .sin_port = htons(443)};
  inet_pton(AF_INET, "192.0.2.1", &net.sin_addr);
  errno = 0;
  int r = connect(-1, (struct sockaddr *)&net, sizeof net);
  check(r == -1 && errno == ENETUNREACH, "connect to 192.0.2.1 refused before the kernel is asked");
  errno = 0;
  r = (int)sendto(-1, "x", 1, 0, (struct sockaddr *)&net, sizeof net);
  check(r == -1 && errno == ENETUNREACH, "sendto 192.0.2.1 refused the same");
  struct addrinfo *a = NULL;
  r = getaddrinfo("netguard-test.invalid", "443", NULL, &a);
  check(r == EAI_NONAME, "a name's look-up refused");
  // past the guard: the C library's own look-up, which asks a service of Android's over a local socket. Android refuses
  // it to an app with no INTERNET permission
  int (*real)(const char *, const char *, const struct addrinfo *, struct addrinfo **) =
      dlsym(RTLD_NEXT, "getaddrinfo");
  a = NULL;
  double t = now_s();
  if (real)
    r = real("netguard-test.invalid", "443", NULL, &a),
    LOG("  the C library's own look-up: %s, %.0f ms\n", r ? gai_strerror(r) : "answered", (now_s() - t) * 1e3);
  check(!gethostbyname("netguard-test.invalid"), "gethostbyname refused");
  check(system("true https://netguard-test.invalid/") == 127 << 8, "a command with a web address refused");
  check(system("true") == 0, "a plain command run");
  fflush(NULL);
  pid_t pid = fork();  // a program of Android's, started from here: its own C library, and the filter alone
  if (!pid) {
    int null = open("/dev/null", O_RDWR);
    dup2(null, 0), dup2(null, 1), dup2(null, 2);
    execl("/system/bin/toybox", "toybox", "nc", "-w", "1", "192.0.2.1", "9", (char *)NULL);
    _exit(126);
  }
  int st = wait_for(pid);
  check(WIFEXITED(st) && WEXITSTATUS(st) != 0 && WEXITSTATUS(st) != 126,
        "a program started from here can't connect (toybox nc: status %d)", WEXITSTATUS(st));
  pid = fork();  // io_uring could make a socket past a filter on socket(): not there, or Android ends who asks
  if (!pid) {
    signal(SIGSYS, SIG_DFL);
    unsigned char params[256] = {0};
    char at[40], is[100] = "";
    snprintf(at, sizeof at, "/proc/self/fd/%ld", syscall(425 /* io_uring_setup */, 1, params));
    // (Android's own filter raises a signal, which ends the program; or the runtime takes it, and the call "returns" 1)
    if (readlink(at, is, sizeof is - 1) < 0) is[0] = 0;
    _exit(strstr(is, "io_uring") ? 1 : 0);
  }
  st = wait_for(pid);
  check((WIFEXITED(st) && !WEXITSTATUS(st)) || (WIFSIGNALED(st) && WTERMSIG(st) == SIGSYS), "io_uring isn't there (%s)",
        WIFSIGNALED(st) ? "Android ends a program that asks" : "refused");
  if (on) shown(g_failed != 0, "Network guard: on. %d of %d checks right", g_right, g_right + g_failed);
  else
    shown(!pc || g_failed || raw_made, "Network guard: NO FILTER%s. %d of %d checks right",
          pc ? " (an emulator on a PC)" : "", g_right, g_right + g_failed);
}

// --- OpenGL ES
// -----------------------------------------------------------------------------------------------------------
static void words(const char *what, const char *s) {  // a long list, a few to a line
  int n = 0, col = 0;
  char line[200] = "";
  LOG("  %s:\n", what);
  while (s && *s) {
    int k = (int)strcspn(s, " ");
    if (col + k + 1 >= 150) LOG("    %s\n", line), col = 0;
    col += snprintf(line + col, sizeof line - (size_t)col, "%s%.*s", col ? " " : "", k > 150 ? 150 : k, s);
    s += k, s += strspn(s, " "), n++;
  }
  if (col) LOG("    %s\n", line);
  LOG("    (%d)\n", n);
}

static void gles(void) {
  EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(d, NULL, NULL)) {
    shown(1, "OpenGL ES: no EGL display (0x%x)", eglGetError());
    return;
  }
  LOG("  EGL %s by %s, for %s\n", eglQueryString(d, EGL_VERSION), eglQueryString(d, EGL_VENDOR),
      eglQueryString(d, EGL_CLIENT_APIS));
  words("EGL's extensions", eglQueryString(d, EGL_EXTENSIONS));
  words("EGL's extensions of the client", eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS));
  const EGLint want[] = {EGL_SURFACE_TYPE,
                         EGL_PBUFFER_BIT | EGL_WINDOW_BIT,
                         EGL_RENDERABLE_TYPE,
                         EGL_OPENGL_ES3_BIT,
                         EGL_RED_SIZE,
                         8,
                         EGL_GREEN_SIZE,
                         8,
                         EGL_BLUE_SIZE,
                         8,
                         EGL_ALPHA_SIZE,
                         8,
                         EGL_DEPTH_SIZE,
                         24,
                         EGL_STENCIL_SIZE,
                         8,
                         EGL_NONE};
  EGLConfig cfg;
  EGLint n = 0;
  if (!eglChooseConfig(d, want, &cfg, 1, &n) || !n) {
    shown(1, "OpenGL ES: no surface with 8 bits a colour, depth and stencil");
    return;
  }
  eglBindAPI(EGL_OPENGL_ES_API);
  EGLContext ctx = EGL_NO_CONTEXT;
  int minor = 2;
  for (; minor >= 0; minor--) {
    const EGLint at[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, minor, EGL_NONE};
    if ((ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, at)) != EGL_NO_CONTEXT) break;
    LOG("  no OpenGL ES 3.%d context: 0x%x\n", minor, eglGetError());
  }
  EGLSurface s = eglCreatePbufferSurface(d, cfg, (const EGLint[]){EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE});
  if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(d, s, s, ctx)) {
    shown(1, "OpenGL ES: no context (0x%x)", eglGetError());
    return;
  }
  const char *ver = (const char *)glGetString(GL_VERSION), *ren = (const char *)glGetString(GL_RENDERER);
  LOG("  %s\n  %s\n  %s\n  %s\n", ver, (const char *)glGetString(GL_VENDOR), ren,
      (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
  words("extensions", (const char *)glGetString(GL_EXTENSIONS));
  GLint nf = 0, f[256];
  glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &nf);
  memset(f, 0, sizeof f);
  if (nf <= 256) glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, f);
  LOG("  %d compressed formats:\n", nf);
  int s3tc = 0;
  for (int i = 0, col = 0; i < nf && i < 256; i++) {
    static char line[200];
    s3tc += f[i] >= 0x83F0 && f[i] <= 0x83F3;
    col += snprintf(line + col, sizeof line - (size_t)col, " 0x%04x", f[i]);
    if (i % 16 == 15 || i == nf - 1) LOG("   %s\n", line), col = 0;
  }
  // (S3TC may be taken and not listed: DXT1, DXT3 and DXT5 tried)
  GLuint t;
  uint8_t block[16] = {0};
  int taken = 0;
  glGenTextures(1, &t), glBindTexture(GL_TEXTURE_2D, t);
  while (glGetError()) {}
  for (int i = 0; i < 4; i++) {
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, 0x83F0u + (unsigned)i, 4, 4, 0, i < 2 ? 8 : 16, block);
    taken += glGetError() == 0;
  }
  LOG("  S3TC: %d of its 4 formats listed, %d taken\n", s3tc, taken);
#define LIMIT(name) {#name, name}
  static const struct { const char *name; GLenum e;
  } limits[] = {LIMIT(GL_MAX_VERTEX_UNIFORM_VECTORS),
                LIMIT(GL_MAX_FRAGMENT_UNIFORM_VECTORS),
                LIMIT(GL_MAX_VERTEX_UNIFORM_COMPONENTS),
                LIMIT(GL_MAX_VERTEX_UNIFORM_BLOCKS),
                LIMIT(GL_MAX_UNIFORM_BLOCK_SIZE),
                LIMIT(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT),
                LIMIT(GL_MAX_VERTEX_ATTRIBS),
                LIMIT(GL_MAX_VARYING_VECTORS),
                LIMIT(GL_MAX_TEXTURE_SIZE),
                LIMIT(GL_MAX_CUBE_MAP_TEXTURE_SIZE),
                LIMIT(GL_MAX_TEXTURE_IMAGE_UNITS),
                LIMIT(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS),
                LIMIT(GL_MAX_DRAW_BUFFERS),
                LIMIT(GL_MAX_COLOR_ATTACHMENTS),
                LIMIT(GL_MAX_SAMPLES),
                LIMIT(GL_MAX_RENDERBUFFER_SIZE),
                LIMIT(GL_NUM_PROGRAM_BINARY_FORMATS),
                LIMIT(GL_NUM_SHADER_BINARY_FORMATS),
                LIMIT(GL_SUBPIXEL_BITS)};
  GLint vectors = 0;
  for (size_t i = 0; i < sizeof limits / sizeof *limits; i++) {
    GLint v = -1;
    glGetIntegerv(limits[i].e, &v);
    if (!i) vectors = v;
    LOG("  %s = %d\n", limits[i].name, v);
  }
  static const GLenum kinds[] = {GL_LOW_FLOAT, GL_MEDIUM_FLOAT, GL_HIGH_FLOAT, GL_MEDIUM_INT, GL_HIGH_INT};
  for (int i = 0; i < 5; i++) {
    GLint r[2], p;
    glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, kinds[i], r, &p);
    LOG("  fragment precision 0x%x: 2^%d to 2^%d, %d bits\n", kinds[i], r[0], r[1], p);
  }
  LOG("  OpenGL's error at the end: 0x%x\n", glGetError());
  shown(taken < 4 && !strncmp(ren, "Adreno (TM) 8", 13), "OpenGL ES 3.%d: %.40s", minor, ren);
  shown(0, "  S3TC textures: %s; %d uniform vectors", taken == 4 ? "yes" : "no", vectors);
  eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(d, s), eglDestroyContext(d, ctx), eglReleaseThread();
}

// --- the driver test: a process of its own for each form
// ----------------------------------------------------------------- (libdrivertest.so, build_stub.sh:
// win-x86/test/d3d9_test.c on the D3D9 layer and the renderer's libraries)
JNIEXPORT void JNICALL Java_io_github_bbelgg_rsrearmed_RsProbe_nativeDriver(JNIEnv *env, jclass c, jstring jhome,
                                                                            jstring jswitches) {
  (void)c;
  const char *home = (*env)->GetStringUTFChars(env, jhome, NULL), *sw = (*env)->GetStringUTFChars(env, jswitches, NULL);
  char path[600];
  rs_android_log_join(home);
  stub_catch_crashes();
  snprintf(path, sizeof path, "%s/driver-pid", home);
  FILE *f = fopen(path, "w");
  if (f) fprintf(f, "%d\n", getpid()), fclose(f);
  snprintf(path, sizeof path, "%s/logs/netguard.log", home);
  rs_netguard_start(path), rs_netguard_filter();
  char *all = strdup(sw), *more = NULL;
  for (char *w = strtok_r(all, " ", &more); w; w = strtok_r(NULL, " ", &more)) {
    char *eq = strchr(w, '=');
    if (eq) *eq = 0, setenv(w, eq + 1, 1);
  }
  void *lib = dlopen("libdrivertest.so", RTLD_NOW | RTLD_LOCAL);
  int (*test)(int, char **) = lib ? (int (*)(int, char **))dlsym(lib, "rs_d3d9_test_main") : NULL;
  if (!test) LOG("  no driver test: %s\n", dlerror());
  int r = test ? test(1, (char *[]){"d3d9_test", NULL}) : 2;
  fflush(NULL);
  _exit(r);
}

static void one_driver(const char *name, const char *switches) {
  char pidfile[600], log[600], all[300];
  int pid = 0;
  snprintf(pidfile, sizeof pidfile, "%s/driver-pid", rs_android_home());
  snprintf(log, sizeof log, "%s/logs/last-run.log", rs_android_home());
  unlink(pidfile);
  struct stat st = {0};
  stat(log, &st);  // (its lines come after these)
  snprintf(all, sizeof all, "RS_GL_BACKEND=gl RS_GL_CHECK=1 RS_GL_VERBOSE=1 RS_GL_ES_LOG=1 %s", switches);
  LOG("  %s: %s\n", name, all);
  JNIEnv *env = SDL_GetAndroidJNIEnv();
  (*env)->PushLocalFrame(env, 32);
  jclass c = probe_class(env);
  jboolean ok = (*env)->CallStaticBooleanMethod(
      env, c, (*env)->GetStaticMethodID(env, c, "start", "(Landroid/content/Context;Ljava/lang/String;)Z"),
      SDL_GetAndroidActivity(), (*env)->NewStringUTF(env, all));
  double t0 = now_s();
  int late = 0;
  while (!thrown(env, "start") && ok) {
    usleep(100000);
    double t = now_s() - t0;
    FILE *f = pid ? NULL : fopen(pidfile, "r");
    if (f && fscanf(f, "%d", &pid) != 1) pid = 0;
    if (f) fclose(f);
    if (pid && kill(pid, 0)) break;
    if (!pid && t > 20) break;
    if (t > 180) kill(pid, SIGKILL), late = 1;
  }
  int right = 0, wrong = -1;
  FILE *f = fopen(log, "r");
  char line[600];
  if (f) fseek(f, st.st_size, SEEK_SET);
  while (f && fgets(line, sizeof line, f)) if (sscanf(line, "%d passed, %d failed", &right, &wrong) != 2) continue;
  if (f) fclose(f);
  if (wrong >= 0) {
    shown(wrong > 0, "Drawing test, %s: %d right, %d wrong", name, right, wrong);
  } else {
    const char *how = !pid ? "it didn't start" : late ? "it hung" : "it ended early";
    if (pid) {
      sleep(1);  // (Android writes down how it ended)
      jstring s = (*env)->CallStaticObjectMethod(
          env, c, (*env)->GetStaticMethodID(env, c, "ended", "(Landroid/content/Context;I)Ljava/lang/String;"),
          SDL_GetAndroidActivity(), pid);
      const char *u = thrown(env, "ended") || !s ? NULL : (*env)->GetStringUTFChars(env, s, NULL);
      LOG("  the test's process: %s\n", u ? u : "");
      if (u) (*env)->ReleaseStringUTFChars(env, s, u);
    }
    shown(1, "Drawing test, %s: %s", name, how);
  }
  (*env)->PopLocalFrame(env, NULL);
}

static void driver(void) {
  static const struct { const char *name, *switches; } forms[] = {
      {"as the phone has it", ""},
      {"4x anti-aliasing", "RS_METAL_MSAA=4"},
      {"as a lesser phone", "RS_GL_ES_S3TC=0 RS_GL_ES_UNIFORMS=256 RS_GL_ES_30=1 RS_GL_ES_STRICT=1"},
      {"ETC2 textures", "RS_GL_ES_S3TC=0 RS_GL_ES_TEX=etc2"}};
  for (int i = 0; i < 4; i++) {  // (check-gles' four, linux/Makefile)
    char what[60];
    snprintf(what, sizeof what, "Drawing test %d of 4", i + 1);
    step(what);
    one_driver(forms[i].name, forms[i].switches);
  }
}

// --- the sound
// -------------------------------------------------------------------------------------------------------------
typedef struct {
  int input, channels;
  _Atomic float peak;
  double sum;  // of squares (the callback's alone until the stream is closed)
  int64_t n;
  _Atomic int over;
} stream;
static aaudio_data_callback_result_t on_data(AAudioStream *s, void *u, void *data, int32_t n) {
  (void)s;
  stream *st = u;
  float *x = data;
  int k = n * st->channels;
  if (!st->input) {
    memset(x, 0, (size_t)k * sizeof *x);  // (silence)
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }
  float peak = 0;
  for (int i = 0; i < k; i++) {
    float v = fabsf(x[i]);
    if (v > peak) peak = v;
    st->sum += (double)v * (double)v;
  }
  st->n += k;
  if (peak > atomic_load(&st->peak)) atomic_store(&st->peak, peak);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
static void on_error(AAudioStream *s, void *u, aaudio_result_t e) {
  (void)s;
  atomic_store(&((stream *)u)->over, e);
}
static int by_size(const void *a, const void *b) { return *(const double *)a < *(const double *)b ? -1 : 1; }

// One stream for a second and a half: how it opened and how late its sound is, by AAudio's own timestamps (ms; -1 none)
static double one_stream(const char *what, int input, int device, int exclusive, int preset, int rate) {
  static bool (*is_mmap)(AAudioStream *);
  if (!is_mmap) is_mmap = (bool (*)(AAudioStream *))dlsym(RTLD_DEFAULT, "AAudioStream_isMMapUsed");
  stream st = {.input = input};
  AAudioStreamBuilder *b;
  AAudioStream *s = NULL;
  if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return -1;
  AAudioStreamBuilder_setDirection(b, input ? AAUDIO_DIRECTION_INPUT : AAUDIO_DIRECTION_OUTPUT);
  if (device) AAudioStreamBuilder_setDeviceId(b, device);
  AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setSharingMode(b, exclusive ? AAUDIO_SHARING_MODE_EXCLUSIVE : AAUDIO_SHARING_MODE_SHARED);
  if (rate) AAudioStreamBuilder_setSampleRate(b, rate);
  AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
  if (input) AAudioStreamBuilder_setInputPreset(b, preset);
  else AAudioStreamBuilder_setChannelCount(b, 2), AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
  AAudioStreamBuilder_setDataCallback(b, on_data, &st);
  AAudioStreamBuilder_setErrorCallback(b, on_error, &st);
  double t0 = now_s();
  aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
  AAudioStreamBuilder_delete(b);
  if (r != AAUDIO_OK) {
    LOG("  %s: can't be opened: %s\n", what, AAudio_convertResultToText(r));
    return -1;
  }
  double open_ms = (now_s() - t0) * 1e3;
  st.channels = AAudioStream_getChannelCount(s);
  rate = AAudioStream_getSampleRate(s);
  int burst = AAudioStream_getFramesPerBurst(s);
  AAudioStream_setBufferSizeInFrames(s, (input ? 4 : 2) * burst);  // (as rs_audio_aaudio.c)
  r = AAudioStream_requestStart(s);
  double late[40];
  int n = 0;
  usleep(700000);
  for (int i = 0; i < 40 && r == AAUDIO_OK && !atomic_load(&st.over); i++) {
    int64_t frame, at;
    usleep(20000);
    if (AAudioStream_getTimestamp(s, CLOCK_MONOTONIC, &frame, &at) != AAUDIO_OK) continue;
    int64_t mine = input ? AAudioStream_getFramesRead(s) : AAudioStream_getFramesWritten(s);
    double when = (double)at / 1e9 + (double)(mine - frame) / rate;  // MINE's time at the speaker, or at the microphone
    late[n++] = (input ? now_s() - when : when - now_s()) * 1e3;
  }
  if (n) qsort(late, (size_t)n, sizeof *late, by_size);
  double mid = n ? late[n / 2] : -1;
  int gaps = AAudioStream_getXRunCount(s);
  LOG("  %s: device %d, %d Hz, %d channels, %s, %s%s, bursts of %d frames, buffer %d of %d, opened in %.0f ms, %d "
      "gaps\n",
      what, AAudioStream_getDeviceId(s), rate, st.channels,
      AAudioStream_getSharingMode(s) == AAUDIO_SHARING_MODE_EXCLUSIVE ? "exclusive" : "shared",
      AAudioStream_getPerformanceMode(s) == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY ? "low latency" : "NOT low latency",
      !is_mmap     ? ""
      : is_mmap(s) ? ", MMAP"
                   : ", through the mixer",
      burst, AAudioStream_getBufferSizeInFrames(s), AAudioStream_getBufferCapacityInFrames(s), open_ms, gaps);
  if (n) LOG("    its delay: %.1f ms (the middle of %d; %.1f to %.1f)\n", mid, n, late[0], late[n - 1]);
  else
    LOG("    its delay: AAudio gave no timestamp%s%s\n", r == AAUDIO_OK ? "" : ": ",
        r == AAUDIO_OK ? "" : AAudio_convertResultToText(r));
  if (atomic_load(&st.over)) LOG("    it ended by itself: %s\n", AAudio_convertResultToText(atomic_load(&st.over)));
  AAudioStream_requestStop(s), AAudioStream_close(s);
  if (input)
    LOG("    its level: at most %.4f of 1 (%.0f dB), %.0f dB on average\n", (double)st.peak,
        20 * log10((double)st.peak + 1e-9), st.n ? 10 * log10(st.sum / (double)st.n + 1e-18) : -180.0);
  return mid;
}

static void level(float peak) { atomic_store(&g_level, peak); }

static void sound(int allowed) {
  step("USB");
  char *t = java_text("usb");
  int cable = strstr(t, "12ba:00ff): seen") != NULL;
  free(t);
  shown(0, "Real Tone Cable: %s", cable ? "connected" : "not connected");
  step("Sound: the devices");
  t = java_text("sound");
  int mic = 0, usb = 0;
  for (const char *p = t; (p = strstr(p, "input ")); p++) {  // (RsProbe.sound's lines)
    int id = 0, type = 0;
    if (sscanf(p, "input %d: type %d", &id, &type) != 2) continue;
    if (type == 15 && !mic) mic = id;
    if ((type == 11 || type == 22) && !usb) usb = id;
  }
  free(t);
  step("Sound: how fast it is");
  int (*policy)(void) = (int (*)(void))dlsym(RTLD_DEFAULT, "AAudio_getMMapPolicy");
  if (policy) LOG("  AAudio's MMAP policy: %d\n", policy());
  double out = one_stream("output, the phone's choice, exclusive", 0, 0, 1, 0, 48000);
  one_stream("output, the phone's choice, shared", 0, 0, 0, 0, 48000);
  one_stream("output, at its own rate", 0, 0, 1, 0, 0);
  double in = -1, cin = -1;
  if (!allowed) {
    shown(1, "Microphone: not allowed, so no input was tried");
  } else {
    if (mic) {
      in = one_stream("the microphone, performance", 1, mic, 1, AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE, 48000);
      one_stream("the microphone, shared", 1, mic, 0, AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE, 48000);
      one_stream("the microphone, unprocessed", 1, mic, 1, AAUDIO_INPUT_PRESET_UNPROCESSED, 48000);
    }
    if (usb) {
      cin = one_stream("the USB input, performance", 1, usb, 1, AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE, 48000);
      one_stream("the USB input, shared", 1, usb, 0, AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE, 48000);
      one_stream("the USB input, unprocessed", 1, usb, 1, AAUDIO_INPUT_PRESET_UNPROCESSED, 48000);
      one_stream("the USB input, at its own rate", 1, usb, 1, AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE, 0);
    }
  }
  shown(out < 0, "Sound out: a delay of %.0f ms", out);
  if (mic && allowed) shown(in < 0, "Microphone: a delay of %.0f ms", in);
  if (usb && allowed) shown(cin < 0, "USB input: a delay of %.0f ms", cin);
  else if (cable) shown(1, "The cable is there, but Android has no input for it");
  int guitar = allowed ? stub_input(0) : -1, own = allowed ? stub_input(1) : -1;
  if (usb && guitar >= 0) {
    step("Sound: play a few notes on the guitar now, for 8 seconds");
    stub_heard h = stub_audio(guitar, 8, 0, level);
    atomic_store(&g_level, -1);
    shown(!h.heard, "The guitar's input in the game's layer: %u frames, loudest %.3f", h.heard, (double)h.peak);
  }
  if (own >= 0) {
    step("Sound: a few quiet beeps, timed. Please don't talk");
    stub_heard h = stub_audio(own, 8, 1, level);
    atomic_store(&g_level, -1);
    if (h.beeps) shown(0, "Speaker to microphone, the game's way: %.0f ms", h.loop_ms);
    else shown(0, "The beeps weren't heard (the volume may be down)");
  }
}

static void *work(void *arg) {
  (void)arg;
  double t0 = now_s();
  step("The phone");
  phone();
  step("OpenGL ES");
  gles();
  driver();
  step("Waiting for your answer: may it use the microphone?");
  sound(rs_android_ready());
  char heat[120];
  rs_android_heat(heat, sizeof heat);
  LOG("  %s\n", heat);
  LOG("---- finished after %.0f s, %d things to look at\n", now_s() - t0, atomic_load(&g_wrong));
  copy_out();
  char *name = java_text("keep");  // (its line is in the log alone, not in the copy)
  pthread_mutex_lock(&g_lock);
  snprintf(g_now, sizeof g_now, "%s", name);
  pthread_mutex_unlock(&g_lock);
  free(name);
  atomic_store(&g_finished, 1);
  return NULL;
}

int probe_main(const char *guard_log) {
  atomic_store(&g_level, -1);
  // (first, with no other thread of ours yet: it starts programs, and a child made while another thread runs translated
  // code can hang in an emulator that translates it)
  step("The network guard");
  guard(guard_log);
  if (!SDL_Init(SDL_INIT_VIDEO)) LOG("SDL: %s\n", SDL_GetError());
  rs_android_init();
  SDL_Window *win = NULL;
  SDL_Renderer *r = NULL;
  if (!SDL_CreateWindowAndRenderer("probe", 1280, 720, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &win, &r))
    LOG("no window: %s\n", SDL_GetError());
  if (r) SDL_SetRenderVSync(r, 1), LOG("the window's renderer: %s\n", SDL_GetRendererName(r));
  pthread_t t;
  pthread_create(&t, NULL, work, NULL);
  for (;;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_QUIT ||
          (atomic_load(&g_finished) && e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_AC_BACK))
        _exit(0);
      rs_android_event(&e);
    }
    rs_android_wait_ms();
    if (r) draw(r, win);
    else SDL_Delay(50);
  }
}
