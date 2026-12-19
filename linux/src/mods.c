// The mods folder, loaded behind the network guard: the program's step on either CPU (main.c calls it between the
// hook points and the mid points), with the Mac app's own loader (tools/ws7/recomp/runtime/rc_mods.c; a mod is a .so
// here). See rsl.h.
#include <stdio.h>
#include <unistd.h>

#include "rc.h"
#include "rc_hook.h"
#include "rsl.h"

// Loaded only behind the whole network guard: GUARDED, its system-call filter in force (rs_netguard_filter). A mod is
// native code, and the guard's forms in the C library see neither its raw system calls nor the programs it starts.
// So with mods to load and no filter none is loaded, and the log says so, as Learn & Play loads mods only with its
// guard in the process (win-x86/app/lp_main.c). How many there were to try.
int rsl_load_mods(const char *home, const char *game, int guarded) {
  char dir[2304];
  snprintf(dir, sizeof dir, "%s/mods", home);
  const char *mods = rc_mods_where(dir);
  int n = mods ? rc_mods_count(mods) : 0;
  if (n <= 0) return 0;
  if (!guarded) {
    fprintf(stderr, "[rc] mods not loaded: the network guard's system-call filter could not be set\n");
    return n;
  }
  if (game && chdir(game)) fprintf(stderr, "[rs-rearmed] cannot go to the game folder %s\n", game);
  rc_mods_load(mods);
  return n;
}
