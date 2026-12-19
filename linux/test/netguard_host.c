// The network guard's test on Linux: the guard linked into this program as it is into rs-rearmed (-rdynamic), and the
// Mac's own self-test (tools/ws8/netguard/netguard_test.c) built as a library and loaded as a mod is, so its calls
// find the guard the way a mod's do. Every refusal must be in the log: 16 (the 12 both forms try, less getipnodebyname,
// which glibc has not got, and five of Linux's own: sendmmsg, gethostbyname_r, xdg-open, and two sends to an unspecified
// family, read as the kernel reads it).
//
// Then the system-call filter (rs_netguard_filter), in a child process so that the part above is not under it: a
// socket of each family that reaches a network refused, through the C library (with a line in the log) and by a raw
// system call; io_uring not there; unix and netlink sockets, a pair of them and a name lookup of localhost still
// working; and a program started from it (this one again, with --started) refused as well.
//
//   netguard_test LIBRARY
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <linux/netlink.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef AF_VSOCK
#define AF_VSOCK 40
#endif
#ifndef __NR_io_uring_setup
#define __NR_io_uring_setup 425
#endif

void rs_netguard_start(const char *default_log);
int rs_netguard_filter(void);

static int g_failed;
#define CHECK(cond, what)                                    \
  do {                                                       \
    if (!(cond)) printf("FAIL: %s\n", what), g_failed++;     \
  } while (0)

// A socket made by a raw system call: -1 and its errno, or 0 (closed again)
static int raw_socket(int family, int type) {
  long fd = syscall(SYS_socket, family, type, 0);
  if (fd < 0) return errno;
  close((int)fd);
  return 0;
}

// What a program started from the filtered one finds: its own C library's socket(), and a raw call, refused
static int started(void) {
  errno = 0;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  int inet = fd < 0 && errno == EACCES;
  if (fd >= 0) close(fd);
  int raw = raw_socket(AF_INET6, SOCK_DGRAM) == EACCES;
  int local = raw_socket(AF_UNIX, SOCK_STREAM) == 0;
  return inet && raw && local && prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1 ? 0 : 1;
}

static void filtered(const char *self) {
  CHECK(rs_netguard_filter() == 0, "the filter is set");
  CHECK(prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1, "no new privileges");
  errno = 0;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(fd < 0 && errno == EACCES, "an IP socket through the C library refused, EACCES");
  if (fd >= 0) close(fd);
  CHECK(raw_socket(AF_INET, SOCK_STREAM) == EACCES, "an IP socket by a raw system call refused");
  CHECK(raw_socket(AF_INET6, SOCK_DGRAM) == EACCES, "an IPv6 socket refused");
  CHECK(raw_socket(AF_PACKET, SOCK_RAW) == EACCES, "a packet socket refused (EACCES, not the EPERM of no privilege)");
  CHECK(raw_socket(AF_VSOCK, SOCK_STREAM) == EACCES, "a vsock socket refused");
  unsigned char params[256] = {0};
  errno = 0;
  CHECK(syscall(__NR_io_uring_setup, 1, params) < 0 && errno == ENOSYS, "io_uring not there (ENOSYS)");
  CHECK(raw_socket(AF_UNIX, SOCK_STREAM) == 0 && raw_socket(AF_UNIX, SOCK_DGRAM) == 0, "unix sockets made");
  fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
  CHECK(fd >= 0, "a netlink socket made (the C library's interface list, udev)");
  if (fd >= 0) close(fd);
  int sv[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && send(sv[0], "x", 1, 0) == 1, "a socket pair made and used");
  struct addrinfo *ai = NULL;
  CHECK(getaddrinfo("localhost", "80", NULL, &ai) == 0, "localhost still looked up");
  if (ai) freeaddrinfo(ai);
  pid_t pid = fork();
  if (pid == 0) {
    execl(self, self, "--started", (char *)NULL);
    _exit(2);
  }
  int status = 0;
  CHECK(pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0,
        "a program started from it refused too");
}

// How many lines of the log hold both texts
static int lines_with(const char *log, const char *a, const char *b) {
  FILE *f = fopen(log, "r");
  char line[512];
  int n = 0;
  while (f && fgets(line, sizeof line, f)) n += strstr(line, a) && (!b || strstr(line, b));
  if (f) fclose(f);
  return n;
}

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--started")) return started();
  if (argc != 2) {
    fprintf(stderr, "usage: %s netguard_test.so\n", argv[0]);
    return 2;
  }
  char log[] = "/tmp/rs-netguard-test-XXXXXX";
  int fd = mkstemp(log);
  if (fd < 0) return perror("mkstemp"), 2;
  close(fd);
  unsetenv("RS_NETGUARD");
  unsetenv("RS_NETGUARD_LOG");
  rs_netguard_start(log);
  void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  int (*test)(void) = lib ? (int (*)(void))dlsym(lib, "netguard_test_main") : NULL;
  if (!test) {
    fprintf(stderr, "netguard_test: %s\n", dlerror());
    return 2;
  }
  int failed = test();
  FILE *f = fopen(log, "r");
  char line[512];
  int blocked = 0, started = 0;
  while (f && fgets(line, sizeof line, f)) {
    const char *p = line + strspn(line, " 0123456789");
    if (!strncmp(p, "B ", 2)) blocked++;
    if (strstr(line, "I netguard") && strstr(line, "mode=block")) started = 1;
  }
  if (f) fclose(f);
  if (!started) printf("FAIL: the log does not say the guard started in block mode\n"), failed = 1;
  if (blocked != 16) printf("FAIL: %d refusals in the log, not 16\n", blocked), failed = 1;
  printf("%s: the network guard refuses and logs what a mod tries (%d refusals)\n", failed ? "FAIL" : "PASS", blocked);
  if (getenv("RS_EMULATED")) {  // (make check EMULATED=1: qemu-user has no seccomp to test)
    printf("SKIP: the system-call filter, as this system is emulated (qemu-user): its check is the real machine's\n");
    unlink(log);
    return failed != 0;
  }

  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    filtered("/proc/self/exe");
    fflush(stdout);
    _exit(g_failed != 0);
  }
  int status = 0;
  int ok = pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
  if (lines_with(log, "I netguard filter pid=", "mode=block") != 1) printf("FAIL: the log does not say the filter is on\n"), ok = 0;
  if (lines_with(log, "B socket inet ", NULL) != 1) printf("FAIL: the refused socket is not in the log once\n"), ok = 0;
  printf("%s: the system-call filter refuses every socket but a local one, io_uring, and in a program it starts\n",
         ok ? "PASS" : "FAIL");
  unlink(log);
  return failed != 0 || !ok;
}
