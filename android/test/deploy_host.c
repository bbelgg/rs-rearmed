// app/rs_android_deploy.c as a program of this PC's, for test_deploy.py: deploy_host HOME NAME WORD, answering the user
// UID was compiled with in the shell's place.
#include <SDL3/SDL.h>

static const char *g_home;
const char *rs_android_home(void) { return g_home; }
#include "../app/rs_android_deploy.c"

int main(int argc, char **argv) {
  if (argc < 4) return 2;
  g_home = argv[1];
  return rs_android_deploy(argv[2], argv[3]) ? 1 : 0;
}
