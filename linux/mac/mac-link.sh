#!/bin/sh
# The Mac game's program on arm64 Linux, linked: mac-host.o (everything but the game: linux/mac/mac.mk) with the game's
# translation (its thunks and its libgame_rc.a archive), as the build on the player's PC does it and
# `make -C linux mac-check` does it with no game (mac/test/nogame.py).
#
#   mac-link.sh OUTPUT mac-host.o GAME-OBJECTS-OR-ARCHIVES...
#
# env: MAC_LIBS  the folder with libSDL3.so.0 where the system has none (the program's folder when it runs: $ORIGIN);
#                default: this script's
#      CC        the C compiler (cc): words, quoted as the shell quotes them
#
# The libraries are x86-64's program's (linux/Makefile, rs-rearmed), each named by the file a player's system or the
# AppImage has, not a development link, as Learn & Play's lp-link.sh names them; and zlib-ng, libz.a beside this
# script (mac.mk), whose names stay the program's own, as on x86-64 (--exclude-libs). The project's libraries (the Steam
# library, the renderer, Cg) are not linked: the program loads them from beside itself, as on x86-64 (src/imports.c).
# A position-independent program, whatever the compiler's default, as x86-64's is (linux/Makefile: -fPIE). -rdynamic: mods find the runtime's names, the overlay and render APIs,
# rs_window_screen and rs_picture_grade, and the Darwin layer's Core Audio calls in the program (linux/test/
# mod_names.list), each sound server's module (libRSAudio*.so, beside the program) the sound's, and the network
# guard's names come before the C library's.
set -eu
[ $# -ge 2 ] || { echo "usage: mac-link.sh OUTPUT mac-host.o GAME-OBJECTS-OR-ARCHIVES..." >&2; exit 2; }
out=$1
host=$2
shift 2
here=$(cd "$(dirname "$0")" && pwd)
libs=${MAC_LIBS:-$here}
# (CC as a shell reads it: words, with the quoting install/mac_build_linux.py gives a word with a space in it)
set -- -pie -rdynamic -o "$out" "$host" -Wl,--start-group "$@" -Wl,--end-group -Wl,--exclude-libs,libz.a "$here/libz.a" \
  -L"$libs" -l:libSDL3.so.0 -l:libGL.so.1 -l:libasound.so.2 -l:libstdc++.so.6 -ldl -lm -pthread -Wl,-rpath,'$ORIGIN'
eval "${CC:-cc} \"\$@\""
