// Learn & Play's program on Linux: the parts of its start (win-x86/app/lp_main.c) that are the host's (lp_host.h).
//
// The home is learn-play/ in the Linux edition's own (~/.local/share/rs-rearmed, laid out as the Mac's
// ~/Library/Application Support/RS Re-ARMed): the Mac's Learn & Play keeps its things in learn-play/ of that. The network
// guard is linked into the program (tools/ws8/netguard/netguard_linux.c), as in the Mac game's Linux program, and starts
// first, with its system-call filter: no socket but a local one in the process or anything it starts. Mods load only
// with the filter in force (lp_main.c's mods_guard), as there.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "lp_host.h"
#include "win32_shims.h"

#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>

#include "rc_hook.h"
#ifdef __ANDROID__
#include "rs_android.h"
#endif

void rs_netguard_start(const char *default_log);  // netguard_linux.c
int rs_netguard_filter(void);

void lp_host_exe_dir(char *dir, size_t n) {
#ifdef __ANDROID__
  // the program is a library of the app's (its process is Android's own, app_process64): the image and the DLLs are in
  // the home's image folder, where an installed Learn & Play's program is on Linux
  char home[PATH_MAX - 8];
  lp_host_home(home, sizeof home);
  snprintf(dir, n, "%s/image", home);
#else
  char exe[PATH_MAX];
  ssize_t len = readlink("/proc/self/exe", exe, sizeof exe - 1);
  if (len <= 0) {
    snprintf(dir, n, ".");
    return;
  }
  exe[len] = 0;
  char *slash = strrchr(exe, '/');
  if (slash) *slash = 0;
  snprintf(dir, n, "%s", exe);
#endif
}

int lp_host_warm_shaders(void) {
  printf("lp: --warm-shaders: not applicable on Linux (no Metal)\n");
  return 0;
}

void lp_host_home(char *home, size_t n) {
  const char *lp = getenv("LP_HOME"), *e = getenv("RS_NATIVE_HOME"), *xdg = getenv("XDG_DATA_HOME"),
             *user = getenv("HOME");
  if (lp && *lp) snprintf(home, n, "%s", lp);
  else if (e && *e) snprintf(home, n, "%s/learn-play", e);
  else if (xdg && *xdg == '/') snprintf(home, n, "%s/rs-rearmed/learn-play", xdg);
  else snprintf(home, n, "%s/.local/share/rs-rearmed/learn-play", user && *user ? user : "/tmp");
}

static void mkdir_p(const char *path) {
  char p[PATH_MAX];
  snprintf(p, sizeof p, "%s", path);
  for (char *s = p + 1; *s; s++)
    if (*s == '/') {
      *s = 0;
      mkdir(p, 0755);
      *s = '/';
    }
  mkdir(p, 0755);
}

int lp_host_guard(const char *home) {
  char logs[PATH_MAX], log[PATH_MAX + 32];
  snprintf(logs, sizeof logs, "%s/logs", home);
  mkdir_p(logs);
  struct stat st;
  if (stat(logs, &st) || !S_ISDIR(st.st_mode))
    fprintf(stderr, "lp: %s could not be made (%s): the network guard's log is this output\n", logs, strerror(errno));
  snprintf(log, sizeof log, "%s/netguard.log", logs);
  rs_netguard_start(log);
  // And the kernel's part of it, before any library or mod is loaded: a socket that could leave this machine is
  // refused in this process, also when made without the C library, and in every program it starts.
  int filter = rs_netguard_filter();
  const char *m = getenv("RS_NETGUARD"), *named = getenv("RS_NETGUARD_LOG");
  int log_only = m && !strcmp(m, "log");
  // (the Mac game's Linux program's two lines, linux/src/main.c)
  fprintf(stderr, "network guard: %s; refusals logged in %s\n",
          log_only ? "log only (RS_NETGUARD=log), nothing refused" : "on", named && *named ? named : log);
  fprintf(stderr, "network guard: the system-call filter %s\n",
          filter ? "could not be set (its log says why): a raw system call and the programs started from here are not "
                   "covered, and no mod is loaded"
          : log_only ? "logs every socket that is not local to the kernel's log, and refuses nothing"
                     : "is on: no socket but a local one (unix, netlink), here and in every program started from here");
#ifdef __ANDROID__
  if (rs_android_guarded(!filter)) return 0;  // (without it nothing starts there, but a test build in an emulator)
#endif
  return filter ? -1 : 0;
}

int lp_host_installed(const char *exe_dir, const char *home) {
  char image[PATH_MAX + 8], a[PATH_MAX], b[PATH_MAX];
  snprintf(image, sizeof image, "%s/image", home);
  return realpath(exe_dir, a) && realpath(image, b) && !strcmp(a, b);
}

void lp_host_fail(const char *msg) {
  fprintf(stderr, "lp: %s\n", msg);
  fflush(stderr);
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "RS Re-ARMed Learn & Play", msg, NULL);
  exit(1);
}

// The drive's mount point in TARGET (under a mount root, one level for /mnt, two for /media and /run/media with the
// user's name; /media/<drive> too, as some systems mount there), and its name.
static int drive_of(const char *target, char *mount, size_t mn, char *name, size_t n) {
  static const struct {
    const char *root;
    int user;  // a level with the user's name before the drive's
  } roots[] = {{"/run/media/", 1}, {"/media/", 1}, {"/media/", 0}, {"/mnt/", 0}};
  const char *user = getenv("USER");
  for (size_t k = 0; k < sizeof roots / sizeof *roots; k++) {
    size_t r = strlen(roots[k].root);
    if (strncmp(target, roots[k].root, r)) continue;
    const char *p = target + r;
    if (roots[k].user) {
      size_t u = strcspn(p, "/");
      if (!user || !*user || u != strlen(user) || strncmp(p, user, u) || p[u] != '/') continue;
      p += u + 1;
    }
    size_t d = strcspn(p, "/");
    if (!d) continue;
    snprintf(mount, mn, "%.*s", (int)(p + d - target), target);
    snprintf(name, n, "%.*s", (int)d, p);
    return 1;
  }
  return 0;
}

int lp_host_drive_missing(const char *target, char *name, size_t n) {
  char mount[PATH_MAX], parent[PATH_MAX];
  if (!drive_of(target, mount, sizeof mount, name, n)) return 0;
  snprintf(parent, sizeof parent, "%s", mount);
  char *slash = strrchr(parent, '/');
  if (slash) *slash = 0;
  // mounted: a folder on a file system of its own (not one left behind under the mount root)
  struct stat st, ps;
  return !(stat(mount, &st) == 0 && S_ISDIR(st.st_mode) && stat(parent, &ps) == 0 && st.st_dev != ps.st_dev);
}

static int has_library(const char *dir) {
  char p[PATH_MAX + 16];
  struct stat st;
  snprintf(p, sizeof p, "%s/steamapps", dir);
  return stat(p, &st) == 0;
}

void lp_host_loginusers(char *path, size_t n) {
  const char *dir = getenv("RS_STEAM_DIR"), *home = getenv("HOME");
  char root[PATH_MAX] = "";
  if (dir && *dir) snprintf(root, sizeof root, "%s", dir);
  else {
    static const char *const places[] = {"/.steam/root", "/.steam/steam", "/.local/share/Steam",
                                         "/.var/app/com.valvesoftware.Steam/.local/share/Steam",
                                         "/snap/steam/common/.local/share/Steam"};
    for (size_t k = 0; k < sizeof places / sizeof *places && !*root; k++) {
      char p[PATH_MAX];
      snprintf(p, sizeof p, "%s%s", home ? home : "", places[k]);
      if (has_library(p)) snprintf(root, sizeof root, "%s", p);
    }
    if (!*root) snprintf(root, sizeof root, "%s%s", home ? home : "", places[2]);
  }
  snprintf(path, n, "%s/config/loginusers.vdf", root);
}

// The processor's registers, and for each that is an address in the guest's window the four words there and what the
// heap says of the block it begins: a call through an object that is gone shows what took its place. A pipe says
// whether the memory can be read (a write from memory that can't be read fails, and faults nothing).
static void fault_regs(const uint64_t *r, int count, const uint8_t *mem) {
  char m[200];
  int n = snprintf(m, sizeof m, "lp: registers:"), fd[2];
  for (int k = 0; k < count; k++) {
    if (n > 170) {
      if (write(2, m, (size_t)n) < 0) return;
      n = 0;
    }
    n += snprintf(m + n, sizeof m - (size_t)n, " %llx", (unsigned long long)r[k]);
  }
  m[n++] = '\n';
  if (write(2, m, (size_t)n) < 0 || !mem || pipe2(fd, O_CLOEXEC | O_NONBLOCK)) return;
  for (int k = 0; k < count; k++) {
    uint64_t at = r[k] - (uint64_t)(uintptr_t)mem;  // an address of the window itself, or a guest address
    uint32_t g = (uint32_t)(at < 1ull << 32 ? at : r[k]), w[4], tag;
    if ((at >= 1ull << 32 && r[k] >= 1ull << 32) || g < 0x10010 || g > 0xffffffe0u || g & 3) continue;
    if (write(fd[1], mem + g, 16) != 16 || read(fd[0], w, 16) != 16) continue;
    const char *is = "";
    if (write(fd[1], mem + g - 4, 4) == 4 && read(fd[0], &tag, 4) == 4) is = w32_heap_said(tag);
    n = snprintf(m, sizeof m, "lp: register %d: 0x%x: %08x %08x %08x %08x%s\n", k, g, w[0], w[1], w[2], w[3], is);
    if (write(2, m, (size_t)n) < 0) break;
  }
  close(fd[0]), close(fd[1]);
}

void lp_host_fault(int sig, siginfo_t *si, void *uc, const uint8_t *mem) {
  const uint8_t *a = si->si_addr;
  char m[200];
  int n;
  // (the 64 KB on either side are the window's: an address that would wrap faults there, rc32_mem.c)
  if (mem && a >= mem - 0x10000 && a < mem + (1ull << 32) + 0x10000)
    n = snprintf(m, sizeof m, "\nlp: signal %d: guest address 0x%x\n", sig, (uint32_t)(a - mem));
  else
    n = snprintf(m, sizeof m, "\nlp: signal %d: host address %p\n", sig, (const void *)a);
  if (write(2, m, (size_t)n) < 0) return;
  // A report that faults or hangs itself is ended: after five seconds the alarm ends the process all the same
  // (linux/src/loader.c does the same).
  alarm(5);
  const ucontext_t *u = uc;
  if (!u) return;
  Dl_info self = {0};
  dladdr((const void *)lp_host_fault, &self);  // the program's load address: the addresses below are offsets in it
  uint64_t base = (uint64_t)(uintptr_t)self.dli_fbase;
#define OFF(x) ((unsigned long long)((uint64_t)(x) >= base ? (uint64_t)(x) - base : (uint64_t)(x)))
#if defined(__aarch64__)
  // arm64: the pc and the link register, as the Mac's report has them (win-x86/app/lp_main.c), then the chain from x29,
  // whose frame record is laid out as x86-64's: [fp] the caller's frame, [fp + 8] the return address
  n = snprintf(m, sizeof m, "lp: stack (addr2line -f -e rs2014_lp, offsets from %p): %llx %llx", self.dli_fbase,
               OFF(u->uc_mcontext.pc), OFF(u->uc_mcontext.regs[30]));
  if (write(2, m, (size_t)n) < 0) return;
  const uint64_t *fp = (const uint64_t *)(uintptr_t)u->uc_mcontext.regs[29];
#else
  const greg_t *g = u->uc_mcontext.gregs;
  const uint64_t *sp = (const uint64_t *)(uintptr_t)g[REG_RSP];
  n = snprintf(m, sizeof m, "lp: stack (addr2line -f -e rs2014_lp, offsets from %p): %llx %llx", self.dli_fbase,
               OFF(g[REG_RIP]), sp && !((uintptr_t)sp & 7) ? OFF(sp[0]) : 0ull);
  if (write(2, m, (size_t)n) < 0) return;
  // [rbp] the caller's frame, [rbp + 8] the return address (the translated code keeps frame pointers): a caller's frame
  // is above its callee's, so a chain that doesn't go up is not one, and reading on would fault here
  const uint64_t *fp = (const uint64_t *)(uintptr_t)g[REG_RBP];
#endif
#if defined(__aarch64__)
  void *pcs[50] = {(void *)(uintptr_t)u->uc_mcontext.pc, (void *)(uintptr_t)u->uc_mcontext.regs[30]};
#else
  void *pcs[50] = {(void *)(uintptr_t)g[REG_RIP], sp && !((uintptr_t)sp & 7) ? (void *)(uintptr_t)sp[0] : NULL};
#endif
  int npcs = 2;
  for (int k = 0; k < 48 && fp && !((uintptr_t)fp & 7) && fp[1]; k++) {
    n = snprintf(m, sizeof m, " %llx", OFF(fp[1]));
    if (write(2, m, (size_t)n) < 0) return;
    pcs[npcs++] = (void *)(uintptr_t)fp[1];
    const uint64_t *up = (const uint64_t *)(uintptr_t)fp[0];
    if (up <= fp) break;
    fp = up;
  }
#undef OFF
  if (write(2, "\n", 1) < 0) return;
  rc_mods_in_stack(pcs, npcs);
#if defined(__aarch64__)
  fault_regs((const uint64_t *)u->uc_mcontext.regs, 31, mem);
#else
  // (r8 to r15, rdi, rsi, rbp, rbx, rdx, rax, rcx, rsp)
  fault_regs((const uint64_t *)u->uc_mcontext.gregs, REG_RIP, mem);
#endif
}
