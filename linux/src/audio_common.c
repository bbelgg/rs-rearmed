// What every audio backend shares (PipeWire's, PulseAudio's and JACK's modules, and ALSA's in the program): a thread
// made real-time, a sound card found in /proc/asound, and an input named as the game is to see it. In the program,
// for the modules too (it is linked to offer its functions: -rdynamic).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "dw.h"
#include "rsl.h"
#include "rsl_audio.h"

// --- a real-time thread ---
// The calling thread real-time, as a sound server's own audio threads are: by the scheduler itself where the user
// may ask it (a limit on real-time priority above none), else through RTKit, the system service a desktop has for it,
// which gives round robin at up to 20 to a thread whose process has a limit on its real-time run time and that gives
// the policy up on a fork. As PipeWire does, the desktop's portal is asked first (the session's D-Bus: it speaks to
// RTKit for the session's programs, also one started from another session, which RTKit itself turns away), then
// RTKit on the system's D-Bus; with the D-Bus library, loaded when it is first wanted.
static int rtkit_realtime(int system_bus, const char *service, const char *path, const char *interface, pid_t tid, unsigned priority) {
  static void *lib;
  static void *(*bus_get_private)(int, void *), *(*message_new)(const char *, const char *, const char *, const char *);
  static int (*append_args)(void *, int, ...);
  static void *(*send_and_block)(void *, void *, int, void *);
  static void (*message_unref)(void *), (*connection_close)(void *), (*connection_unref)(void *), (*error_init)(void *),
      (*error_free)(void *), (*set_exit)(void *, int);
  if (!lib) {
    lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return -ENOENT;
    bus_get_private = dlsym(lib, "dbus_bus_get_private"), message_new = dlsym(lib, "dbus_message_new_method_call");
    append_args = dlsym(lib, "dbus_message_append_args"), send_and_block = dlsym(lib, "dbus_connection_send_with_reply_and_block");
    message_unref = dlsym(lib, "dbus_message_unref"), connection_close = dlsym(lib, "dbus_connection_close");
    connection_unref = dlsym(lib, "dbus_connection_unref"), error_init = dlsym(lib, "dbus_error_init");
    error_free = dlsym(lib, "dbus_error_free"), set_exit = dlsym(lib, "dbus_connection_set_exit_on_disconnect");
  }
  if (!bus_get_private || !message_new || !append_args || !send_and_block || !message_unref || !connection_close ||
      !connection_unref || !error_init || !error_free)
    return -ENOSYS;
  uint64_t error[8];  // a DBusError, with room to spare
  error_init(error);
  void *bus = bus_get_private(system_bus ? 1 : 0, error);
  if (!bus) {
    error_free(error);
    return -ECONNREFUSED;
  }
  if (set_exit) set_exit(bus, 0);
  int r = -EIO;
  void *call = message_new(service, path, interface, "MakeThreadRealtimeWithPID");
  if (call) {
    uint64_t process = (uint64_t)getpid(), thread = (uint64_t)tid;
    uint32_t prio = priority;
    if (append_args(call, 't', &process, 't', &thread, 'u', &prio, 0)) {
      void *reply = send_and_block(bus, call, 2000, error);
      if (reply) {
        message_unref(reply);
        r = 0;
      } else {
        const char *name = ((const char **)error)[0], *message = ((const char **)error)[1];  // (a DBusError's first two)
        if (getenv("RS_AUDIO_LOG"))
          fprintf(stderr, "[audio] %s, priority %u: %s (%s)\n", service, prio, message ? message : "refused", name ? name : "no reason given");
        r = -EPERM;
      }
    }
    message_unref(call);
  }
  error_free(error);
  connection_close(bus);
  connection_unref(bus);
  return r;
}

// The run-time limit, and what comes before it. A real-time thread may run 200 ms without a pause (RLIMIT_RTTIME,
// which RTKit asks for, PipeWire's own figure), and one that runs longer ends the whole program with SIGKILL, nothing
// said: a new profile's first sign-in has the Wwise thread busy that long on a slower PC (a Steam Deck's, 2026-12-18).
// So the limit's soft half, three quarters of it, is a warning (SIGXCPU, from the kernel): on it every thread made
// real-time here, and the one warned, are ordinary again at once, and after RT_REST_S they are real-time again. The
// log says which thread ran on. After RT_WARNINGS warnings in a run they stay ordinary, as RS_AUDIO_RT=0 has them.
#define RT_HARD_US 200000
#define RT_REST_S 5
#define RT_WARNINGS 5
#define RT_THREADS 32
static _Atomic pid_t g_rt_threads[RT_THREADS];  // the threads made real-time here (0: a free place)
static _Atomic pid_t g_rt_warned;               // the thread the warning came to
static atomic_uint g_rt_warnings;
static atomic_int g_rt_off;  // RT_WARNINGS were had: no thread is made real-time again
static sem_t g_rt_rest;

static int rt_ours(pid_t tid) { return tid > 0 && !syscall(SYS_tgkill, getpid(), tid, 0); }

// The limit: 200 ms where there is none or a longer one (NEED_HARD: RTKit's condition), and the warning before it
static void rt_limit(int need_hard) {
  struct rlimit limit;
  if (getrlimit(RLIMIT_RTTIME, &limit)) return;
  if (need_hard && (limit.rlim_max == RLIM_INFINITY || limit.rlim_max > RT_HARD_US)) limit.rlim_max = RT_HARD_US;
  if (limit.rlim_max == RLIM_INFINITY) return;  // no limit, nothing to warn of
  limit.rlim_cur = limit.rlim_max / 4 * 3;  // (the kernel moves it a second on after each warning: put back here)
  setrlimit(RLIMIT_RTTIME, &limit);
}

// The warning, on the thread that ran on (the kernel's choice where it doesn't block it): what a signal handler may do
static void rt_warned(int sig) {
  (void)sig;
  int e = errno;
  struct sched_param none = {0};
  g_rt_warned = (pid_t)syscall(SYS_gettid);
  sched_setscheduler(0, SCHED_OTHER | SCHED_RESET_ON_FORK, &none);
  for (int i = 0; i < RT_THREADS; i++) {
    pid_t t = g_rt_threads[i];
    if (rt_ours(t)) sched_setscheduler(t, SCHED_OTHER | SCHED_RESET_ON_FORK, &none);
  }
  atomic_fetch_add(&g_rt_warnings, 1);
  sem_post(&g_rt_rest);
  errno = e;
}

static void rt_name(pid_t tid, char *name, size_t n) {
  char path[64];
  snprintf(path, sizeof path, "/proc/self/task/%d/comm", (int)tid);
  FILE *f = fopen(path, "r");
  if (!f || !fgets(name, (int)n, f)) snprintf(name, n, "?");
  if (f) fclose(f);
  name[strcspn(name, "\n")] = 0;
}

static int rt_make(pid_t tid);

// After a warning: the log, the rest, and the threads real-time again
static void *rt_rest(void *arg) {
  (void)arg;
  for (;;) {
    // Between warnings the warning is kept before the limit, every two seconds: a library that makes threads of its
    // own real-time (PipeWire's) may set its limit, the two halves the same, after this program did
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += 2;
    if (sem_clockwait(&g_rt_rest, CLOCK_MONOTONIC, &until)) {
      struct rlimit limit;
      if (errno == ETIMEDOUT && !atomic_load(&g_rt_off) && !getrlimit(RLIMIT_RTTIME, &limit) &&
          limit.rlim_max != RLIM_INFINITY && limit.rlim_cur > limit.rlim_max / 4 * 3)
        rt_limit(0);
      continue;
    }
    char name[32];
    pid_t warned = g_rt_warned;
    rt_name(warned, name, sizeof name);
    unsigned n = atomic_load(&g_rt_warnings);
    int last = n >= RT_WARNINGS;
    if (last) atomic_store(&g_rt_off, 1);
    fprintf(stderr, "[audio] the real-time thread \"%s\" (%d) ran %d ms without a pause: the audio's threads are ordinary %s\n",
            name, (int)warned, RT_HARD_US / 4 * 3 / 1000, last ? "from now on (the fifth time in this run)" : "for 5 s");
    if (last) continue;
    struct timespec rest = {RT_REST_S, 0};
    while (nanosleep(&rest, &rest)) {
    }
    while (!sem_trywait(&g_rt_rest)) {  // warnings in the rest: the same rest
    }
    if (atomic_load(&g_rt_off)) continue;
    rt_limit(0);
    int back = 0, of = 0;
    for (int i = 0; i < RT_THREADS; i++) {
      pid_t t = g_rt_threads[i];
      if (!rt_ours(t)) continue;
      of++;
      back += !rt_make(t);
    }
    fprintf(stderr, "[audio] %d of the audio's %d real-time threads real-time again\n", back, of);
  }
  return NULL;
}

static void rt_watch(void) {
  sem_init(&g_rt_rest, 0, 0);
  struct sigaction sa = {.sa_handler = rt_warned, .sa_flags = SA_RESTART};
  sigemptyset(&sa.sa_mask);
  sigaction(SIGXCPU, &sa, NULL);
  pthread_t thread;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  if (!pthread_create(&thread, &attr, rt_rest, NULL)) pthread_setname_np(thread, "rs-audio-rt");
  pthread_attr_destroy(&attr);
}

static void rt_keep(pid_t tid) {
  for (int i = 0; i < RT_THREADS; i++)
    if (g_rt_threads[i] == tid) return;
  for (int i = 0; i < RT_THREADS; i++) {
    pid_t t = g_rt_threads[i];
    // a free place, or an ended thread's: taken only as it was seen, as another thread may be taking it now
    if (!rt_ours(t) && atomic_compare_exchange_strong(&g_rt_threads[i], &t, tid)) return;
  }
}

// Thread TID real-time: 0 when it is
static int rt_make(pid_t tid) {
  struct sched_param none = {0}, rr = {.sched_priority = 20};
  if (!sched_setscheduler(tid, SCHED_RR | SCHED_RESET_ON_FORK, &rr)) {  // the user may ask the scheduler itself
    rt_limit(0);
    return 0;
  }
  // RTKit's conditions: the policy given up on a fork, and a limit on the process's real-time run time
  sched_setscheduler(tid, SCHED_OTHER | SCHED_RESET_ON_FORK, &none);
  rt_limit(1);
  if (getenv("RS_AUDIO_LOG")) {
    struct rlimit limit;
    getrlimit(RLIMIT_RTTIME, &limit);
    fprintf(stderr, "[audio] asking for a real-time thread %d: run-time limit %lld/%lld us, policy 0x%x\n", (int)tid,
            (long long)limit.rlim_cur, (long long)limit.rlim_max, sched_getscheduler(tid));
  }
  int r = -1;
  for (unsigned priority = 20; priority >= 5 && r; priority /= 2) {
    r = rtkit_realtime(0, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Realtime", tid, priority);
    if (r) r = rtkit_realtime(1, "org.freedesktop.RealtimeKit1", "/org/freedesktop/RealtimeKit1", "org.freedesktop.RealtimeKit1", tid, priority);
  }
  return r;
}

int rsl_audio_realtime(void) {
  static pthread_once_t watch = PTHREAD_ONCE_INIT;
  if (atomic_load(&g_rt_off)) return -1;
  pthread_once(&watch, rt_watch);
  pid_t tid = (pid_t)syscall(SYS_gettid);
  int r = rt_make(tid);
  if (!r) rt_keep(tid);
  return r;
}

// --- a sound card in /proc/asound ---
static void copy(char *to, size_t n, const char *from) { snprintf(to, n, "%s", from ? from : ""); }

// Every word of NAME (but "USB", and those under three letters) in TEXT, in any letter case
static int words_in(const char *name, const char *text) {
  char word[64];
  int n = 0, found = 0;
  for (const char *p = name;; p++) {
    if (*p && *p != ' ' && n < (int)sizeof word - 1) {
      word[n++] = *p;
      continue;
    }
    word[n] = 0;
    if (n >= 3 && strcasecmp(word, "USB")) {
      if (!strcasestr(text, word)) return 0;
      found++;
    }
    n = 0;
    if (!*p) break;
  }
  return found > 0;
}

// Card NUMBER's ids, from its usbid (a USB card's alone): 1 when it has them
static int card_usbid(int number, unsigned *vendor, unsigned *product) {
  char path[64];
  snprintf(path, sizeof path, "/proc/asound/card%d/usbid", number);
  FILE *u = fopen(path, "r");
  if (!u) return 0;
  int ok = fscanf(u, "%4x:%4x", vendor, product) == 2;
  fclose(u);
  return ok;
}

// The cards of /proc/asound/cards, each with what WANT says of it; the first it takes ends the reading. 1 when one
// was taken.
static int each_card(int (*want)(const rsl_proc_card *c, void *arg), void *arg) {
  FILE *f = fopen("/proc/asound/cards", "r");
  if (!f) return 0;
  char line[256];
  int found = 0;
  while (!found && fgets(line, sizeof line, f)) {
    int number;
    const char *dash = strstr(line, " - ");
    if (sscanf(line, " %d [", &number) != 1 || !dash) continue;
    rsl_proc_card c = {number, "", "", "", 0, 0};
    const char *id = strchr(line, '[');
    if (id) {
      copy(c.id, sizeof c.id, id + 1);
      c.id[strcspn(c.id, " ]")] = 0;
    }
    copy(c.name, sizeof c.name, dash + 3);
    c.name[strcspn(c.name, "\r\n")] = 0;
    if (fgets(line, sizeof line, f)) {
      const char *l = line;
      while (*l == ' ') l++;
      copy(c.longname, sizeof c.longname, l);
      c.longname[strcspn(c.longname, "\r\n")] = 0;
    }
    if (!card_usbid(number, &c.vendor, &c.product)) c.vendor = c.product = 0;
    found = want(&c, arg);
  }
  fclose(f);
  return found;
}

struct named {
  const char *description;
  rsl_proc_card *out;
};
static int named(const rsl_proc_card *c, void *arg) {
  struct named *n = arg;
  if (!words_in(c->name, n->description)) return 0;
  *n->out = *c;
  return 1;
}

// The sound card an input is of, when its sound server does not say (SteamOS hands the game a loopback device of its
// own in the place of each ALSA input, "alsa_loopback_device.alsa_input...", described as "Rocksmith Guitar Adapter
// Mono"): the card whose name's words are all in DESCRIPTION. 1 when found.
int rsl_audio_proc_card(const char *description, rsl_proc_card *out) {
  if (!description) return 0;
  struct named n = {description, out};
  return each_card(named, &n);
}

struct numbered {
  int number;
  rsl_proc_card *out;
};
static int numbered(const rsl_proc_card *c, void *arg) {
  struct numbered *n = arg;
  if (c->number != n->number) return 0;
  *n->out = *c;
  return 1;
}

int rsl_audio_proc_card_number(int number, rsl_proc_card *out) {
  struct numbered n = {number, out};
  return each_card(numbered, &n);
}

// --- an input, named as the game is to see it ---
// NAME is the card's (or the server's word for the device), LONGNAME the card's long one; the maker is what the long
// name has in front of the name ("Hercules Rocksmith USB Guitar Adapter at usb-...": "Hercules"), the model the name
// with the USB ids, as CoreAudio's model identifier is; the Real Tone Cable (12BA:00FF) is named as the game looks for
// it ("Rocksmith USB", as on the Mac and in ALSA's own name for it) whatever the system calls it.
void rsl_audio_name_input(dw_audio_input *in, const char *name, const char *longname, unsigned vendor, unsigned product) {
  copy(in->name, sizeof in->name, name && *name ? name : in->uid);
  in->maker[0] = 0;
  const char *at = longname && name && *name ? strstr(longname, name) : NULL;
  if (at > longname) {
    size_t n = (size_t)(at - longname);
    while (n && longname[n - 1] == ' ') n--;
    if (n >= sizeof in->maker) n = sizeof in->maker - 1;
    memcpy(in->maker, longname, n);
    in->maker[n] = 0;
  }
  if (vendor == 0x12ba && product == 0x00ff) {
    copy(in->name, sizeof in->name, "Rocksmith USB Guitar Adapter");
    if (!in->maker[0] && longname && strstr(longname, "Hercules")) copy(in->maker, sizeof in->maker, "Hercules");
  }
  in->model[0] = 0;
  if (vendor || product) {
    char model[sizeof in->model];
    snprintf(model, sizeof model, "%s:%04X:%04X", in->name, vendor, product);
    copy(in->model, sizeof in->model, model);
  }
}
