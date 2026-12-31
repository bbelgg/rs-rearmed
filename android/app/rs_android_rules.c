#include "rs_android_rules.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef RS_ANDROID_TEST
const int rs_android_test_build = 1;

int rs_android_rules_start(int filter_set, const char *cpu) { return filter_set || !strncmp(cpu, "x86", 3); }

int rs_android_rules_switch(const char *name) {
  return *name && strncmp(name, "RS_NETGUARD", 11) && strcmp(name, "RS_STEAM_KEEP_CREDENTIALS");
}

void rs_android_rules_switches(const char *home) {
  char p[600], l[600];
  fprintf(stderr, "a build for tests\n");  // (android/check.sh looks for these words: a release hasn't them)
  snprintf(p, sizeof p, "%s/debug.env", home);
  FILE *f = fopen(p, "r");
  while (f && fgets(l, sizeof l, f)) {
    l[strcspn(l, "\r\n")] = 0;
    char *e = strchr(l, '=');
    if (!e) continue;
    *e = 0;
    if (rs_android_rules_switch(l)) setenv(l, e + 1, 1);
    else fprintf(stderr, "debug.env: %s isn't taken\n", l);
  }
  if (f) fclose(f);
}
#else
const int rs_android_test_build = 0;

int rs_android_rules_start(int filter_set, const char *cpu) { return (void)cpu, filter_set; }
int rs_android_rules_switch(const char *name) { return (void)name, 0; }
void rs_android_rules_switches(const char *home) { (void)home; }
#endif
