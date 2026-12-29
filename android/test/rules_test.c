// The offline rule's decisions (android/app/rs_android_rules.c), anywhere: compiled as a release is, and with
// -DRS_ANDROID_TEST as a build for tests is (android/check.sh)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rs_android_rules.h"
#include "rs_android_wait.h"

static int g_bad;
static void want(const char *what, int got, int is) {
  if (got != is) g_bad++;
  printf("%s %s\n", got == is ? "ok  " : "FAIL", what);
}
static int set(const char *name, const char *value) {
  const char *v = getenv(name);
  return v && !strcmp(v, value);
}

int main(int argc, char **argv) {
#ifdef RS_ANDROID_TEST
  const int test = 1;
#else
  const int test = 0;
#endif
  char dir[600], file[700];
  if (argc < 2) return 2;
  snprintf(dir, sizeof dir, "%s", argv[1]);
  want(test ? "a build for tests says so" : "a release says so", rs_android_test_build, test);
  want("with the filter it starts, on a phone", rs_android_rules_start(1, "arm64-v8a"), 1);
  want("without the filter it doesn't, on a phone", rs_android_rules_start(0, "arm64-v8a"), 0);
  want("without the filter it doesn't, on a system that names no processor", rs_android_rules_start(0, ""), 0);
  want(test ? "a test build does without it in an emulator that translates" : "nor in an emulator that translates",
       rs_android_rules_start(0, "x86_64"), test);
  snprintf(file, sizeof file, "%s/debug.env", dir);
  FILE *f = fopen(file, "w");
  if (!f) return 2;
  fputs("RS_FPS=30\nRS_NETGUARD=log\nRS_NETGUARD_LOG=x\nRS_STEAM_KEEP_CREDENTIALS=1\nno line\nLP_LOG=1\r\n", f);
  fclose(f);
  rs_android_rules_switches(dir);
  unlink(file);
  want(test ? "debug.env is read" : "debug.env isn't read", set("RS_FPS", "30") && set("LP_LOG", "1"), test);
  want("it never sets the network guard's switches", getenv("RS_NETGUARD") || getenv("RS_NETGUARD_LOG"), 0);
  want("nor the one that keeps a login", getenv("RS_STEAM_KEEP_CREDENTIALS") != NULL, 0);
  // low-latency presentation in menus (rs_android_wait.h), at 120 frames a second
  rs_android_wait_rule r = {0, 0, 0};
  int kept = 1;
  for (int i = 0; i < 1000; i++) kept &= rs_android_waits(&r, 0, i % 16 < 7 ? 14 : 8.4, 1000 / 120.0);
  want("a menu that is late less than half of the time waits for the graphics chip", kept, 1);
  int first = 0;
  while (first < 100 && rs_android_waits(&r, 0, 14.4, 1000 / 120.0)) first++;
  want("a late one stops within two runs", first < 2 * RS_ANDROID_WAIT_RUN, 1);
  want("and stays so when it is no longer late", rs_android_waits(&r, 0, 8.3, 1000 / 120.0), 0);
  kept = 1;
  for (int i = 0; i < 5000; i++) kept &= rs_android_waits(&r, 1, i % 16 ? 16.7 : 33, 1000 / 60.0);
  want("a song that is late now and then waits", kept, 1);
  int waited = 0;
  for (int i = 0; i < 6000; i++) waited += rs_android_waits(&r, 1, i % 4 ? 16.7 : 33, 1000 / 60.0);
  want("one that is late a quarter of the time waits for a few tries of it", waited > 200 && waited < 700, 1);
  rs_android_waits(&r, 0, 16.7, 1000 / 60.0), rs_android_waits(&r, 1, 16.7, 1000 / 60.0);
  first = 0;
  while (first < 10000 && rs_android_waits(&r, 1, 33, 1000 / 60.0)) first++;
  int rest = 0;
  while (rest < 10000 && !rs_android_waits(&r, 1, 16.7, 1000 / 60.0)) rest++;
  want("the next song begins with it, and its first rest is ten seconds",
       first <= RS_ANDROID_WAIT_SONG && rest == RS_ANDROID_WAIT_REST - 1, 1);
  kept = 1;
  for (int i = 0; i < 3000; i++) kept &= rs_android_waits(&r, 1, 16.7, 1000 / 60.0);
  want("in time again, it stays", kept, 1);
  want("the menu after it is judged anew", rs_android_waits(&r, 0, 14.4, 1000 / 120.0), 1);
  printf(g_bad ? "%d FAILED\n" : "all passed\n", g_bad);
  return g_bad != 0;
}
