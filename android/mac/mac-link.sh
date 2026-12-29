#!/bin/sh
# The Mac game's program for Android, linked: mac-host.o (everything but the game: linux/mac/mac.mk with
# android/android.mk) with the translated game and its video library, as linux/mac/mac-link.sh links it on Linux, but as
# a library, which the app loads (Learn & Play's: android/learn-play/lp-link.sh, which says why -Bsymbolic and -z
# global).
#
#   mac-link.sh OUTPUT mac-host.o GAME-OBJECTS-OR-ARCHIVES...
#
# env: MAC_LIBS  the folder with libRSOpenGL.so and libSDL3.so, which the APK carries
#      CC        the NDK's compiler, quoted as the shell quotes words
#
# --wrap: mac_watched.c's functions run in front of these three of the game's.
# The C++ library is the APK's libc++_shared.so, which the Cg and Steam libraries have too: one for the whole process.
set -eu
[ $# -ge 2 ] || { echo "usage: mac-link.sh OUTPUT mac-host.o GAME-OBJECTS-OR-ARCHIVES..." >&2; exit 2; }
out=$1
host=$2
shift 2
here=$(cd "$(dirname "$0")" && pwd)
set -- -shared -Wl,-soname,libgame.so -Wl,-Bsymbolic -Wl,-z,global -Wl,--no-undefined \
  -Wl,-z,max-page-size=16384 -o "$out" "$host" \
  -Wl,--wrap=F_101336910 -Wl,--wrap=F_101336aa0 -Wl,--wrap=F_1013281c0 \
  -Wl,--start-group "$@" -Wl,--end-group -Wl,--exclude-libs,libz.a "$here/libz.a" -L"${MAC_LIBS:?}" -lRSOpenGL -lSDL3 \
  -lc++_shared -laaudio -landroid -llog -ldl -lm
eval "${CC:?} \"\$@\""
