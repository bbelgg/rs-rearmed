// The network guard's test on Linux: the guard linked into this program as it is into rs-rearmed (-rdynamic), and the
// Mac's own self-test (tools/ws8/netguard/netguard_test.c) built as a library and loaded as a mod is, so its calls
// find the guard the way a mod's do. Every refusal must be in the log: 14 (the Mac's 12 less getipnodebyname, which
// glibc has not got, and three of Linux's own: sendmmsg, gethostbyname_r, xdg-open).
//
//   netguard_test LIBRARY
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void rs_netguard_start(const char *default_log);

int main(int argc, char **argv) {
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
  unlink(log);
  if (!started) printf("FAIL: the log does not say the guard started in block mode\n"), failed = 1;
  if (blocked != 14) printf("FAIL: %d refusals in the log, not 14\n", blocked), failed = 1;
  printf("%s: the network guard refuses and logs what a mod tries (%d refusals)\n", failed ? "FAIL" : "PASS", blocked);
  return failed != 0;
}
