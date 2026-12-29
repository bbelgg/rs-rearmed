#!/bin/sh
# Learn & Play's program for Android, linked: lp-host.o (everything but the game: linux/lp/lp.mk with
# android/android.mk) with the translated game and its DLLs, as linux/lp/lp-link.sh links it on Linux, but as a library,
# which the app loads.
#
#   lp-link.sh OUTPUT lp-host.o GAME-OBJECTS-OR-ARCHIVES...
#
# env: LP_LIBS  the folder with libRSOpenGL.so and libSDL3.so, which the APK carries
#      CC       the NDK's compiler
#
# -Bsymbolic: the translated code is compiled for a program (-fPIE, gen_image.py) and reaches its data with no table; in
# a library that holds only when no other library can take the names' place. The C++ runtime is linked in: nothing else
# in the app has C++ to share it with.
# -z global: a mod, loaded after it, finds the runtime's names in it. Android's linker goes by this mark alone; dlopen's
# RTLD_GLOBAL does nothing for a library the app's Java loaded.
# --wrap: lp_watched.c's functions run in front of these three of the game's.
set -eu
[ $# -ge 2 ] || { echo "usage: lp-link.sh OUTPUT lp-host.o GAME-OBJECTS-OR-ARCHIVES..." >&2; exit 2; }
out=$1
host=$2
shift 2
${CC:?} -shared -Wl,-soname,libgame.so -Wl,-Bsymbolic -Wl,-z,global -Wl,--no-undefined \
  -Wl,-z,max-page-size=16384 -o "$out" "$host" \
  -Wl,--wrap=F_17cf760 -Wl,--wrap=F_17cf7e0 -Wl,--wrap=F_17cb520 \
  -Wl,--start-group "$@" -Wl,--end-group -L"${LP_LIBS:?}" -lRSOpenGL -lSDL3 -lc++_static -lc++abi \
  -laaudio -landroid -llog -ldl -lm
