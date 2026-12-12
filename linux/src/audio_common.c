// What every audio backend shares (PipeWire's, PulseAudio's and JACK's modules, and ALSA's in the program): a thread
// made real-time, a sound card found in /proc/asound, and an input named as the game is to see it. In the program,
// for the modules too (it is linked to offer its functions: -rdynamic).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/syscall.h>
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

int rsl_audio_realtime(void) {
  struct sched_param none = {0}, rr = {.sched_priority = 20};
  struct rlimit limit;
  if (!sched_setscheduler(0, SCHED_RR | SCHED_RESET_ON_FORK, &rr)) return 0;  // the user may ask the scheduler itself
  // RTKit's conditions: the policy given up on a fork, and a limit on the process's real-time run time (200 ms,
  // PipeWire's own figure, where there is none or a longer one).
  sched_setscheduler(0, SCHED_OTHER | SCHED_RESET_ON_FORK, &none);
  if (!getrlimit(RLIMIT_RTTIME, &limit) && (limit.rlim_max == RLIM_INFINITY || limit.rlim_max > 200000)) {
    limit.rlim_cur = limit.rlim_max = 200000;  // (both: RTKit looks at the hard one; PipeWire sets the same two)
    setrlimit(RLIMIT_RTTIME, &limit);
  }
  pid_t tid = (pid_t)syscall(SYS_gettid);
  if (getenv("RS_AUDIO_LOG")) {
    getrlimit(RLIMIT_RTTIME, &limit);
    fprintf(stderr, "[audio] asking for a real-time thread %d: run-time limit %lld/%lld us, policy 0x%x\n", (int)tid,
            (long long)limit.rlim_cur, (long long)limit.rlim_max, sched_getscheduler(0));
  }
  int r = -1;
  for (unsigned priority = 20; priority >= 5 && r; priority /= 2) {
    r = rtkit_realtime(0, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Realtime", tid, priority);
    if (r) r = rtkit_realtime(1, "org.freedesktop.RealtimeKit1", "/org/freedesktop/RealtimeKit1", "org.freedesktop.RealtimeKit1", tid, priority);
  }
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
