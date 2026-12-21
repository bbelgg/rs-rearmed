#!/bin/sh
# Learn & Play's program on Linux, linked: lp-host.o (everything but the game: linux/lp/lp.mk) with the translated
# game and its DLLs (their libgame_rc.a archives), as the setup does it (stage 3) and `make -C linux lp-check` does it
# with no game (lp/test/lp_nogame.c).
#
#   lp-link.sh OUTPUT lp-host.o GAME-OBJECTS-OR-ARCHIVES...
#
# env: LP_LIBS  the folder with libRSOpenGL.so (and libRSSystemGL.so, and SDL 3 where the system has none), the
#               program's folder when it runs ($ORIGIN); default: this script's
#      CC       the C compiler (cc)
#      LP_SOUND_LIBS  what its sound links with: ALSA's library (-l:libasound.so.2), which every system the AppImage
#               runs on has; empty for an lp-host.o built without sound (lp.mk, where there was no ALSA to build with)
#
# A position-independent program (-pie), whatever the compiler's default: the 32-bit runtime takes a value below 4 GB
# for a guest's word, not a pointer of the program's (rc32_hook.c: guest_word), and the translated code is built
# position-independent for it (gen_image.py: host_tools).
# Every library is named by the file a player's system or the AppImage has, not a development link. There is no
# -lGL: every gl* name of the program is libRSOpenGL's, the game's OpenGL, and the window's passes reach the driver
# through SDL_GL_GetProcAddress. -rdynamic: mods find the runtime's names, the overlay and render APIs,
# rs_window_screen and rs_picture_grade in the program, each sound server's module (libRSAudio*.so, beside the
# program) the sound's, and the network guard's names come before the C library's. --wrap: a game function the
# program puts in the translated one's place without a new translation (lp_zlib.c), the translated one its __real_.
set -eu
[ $# -ge 2 ] || { echo "usage: lp-link.sh OUTPUT lp-host.o GAME-OBJECTS-OR-ARCHIVES..." >&2; exit 2; }
out=$1
host=$2
shift 2
libs=${LP_LIBS:-$(cd "$(dirname "$0")" && pwd)}
${CC:-cc} -pie -rdynamic -Wl,--wrap=F_19b0840 -o "$out" "$host" -Wl,--start-group "$@" -Wl,--end-group -L"$libs" -lRSOpenGL \
  -l:libSDL3.so.0 ${LP_SOUND_LIBS--l:libasound.so.2} -l:libstdc++.so.6 -ldl -lm -pthread -Wl,-rpath,'$ORIGIN'
