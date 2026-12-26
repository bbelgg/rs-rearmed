#!/bin/sh
# Build and run a test of one of Learn & Play's native libraries against the game's own code, translated, on x86-64 or
# arm64 Linux: pictures_compare (libpng and libjpeg, win-x86/shims/win32_png.c and win32_jpeg.c).
#
#   library_compare.sh TEST BUILD LINUX OUT [IMAGE DLLS [ARGUMENTS]]
#     TEST    pictures_compare, the C file beside this one
#     BUILD   an install's build of the game (<home>/learn-play/build/lp): game/obj has its library, and
#             modules/*/obj Microsoft's C runtime, where it was set up with LP_MSCRT=1
#     LINUX   build/linux of this tree, after make -C linux gl lp
#     OUT     a folder for the program
#     IMAGE   the game's code image, DLLS the folder of Microsoft's DLLs, if any; default: BUILD/out's
#     ARGUMENTS  the test's own
# env: CC, OBJCOPY; GAME_LIB: another translation of the game (libgame_rc.a)
#
# The translation has to have the functions both ways (W_, tools/targets/names/overrides/win32.list): one made before
# they were in that list, or that leaves the libraries out, doesn't link.
set -eu
[ $# -ge 4 ] || { sed -n 2,19p "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
test=$1
build=$(cd "$2" && pwd)
linux=$(cd "$3" && pwd)
mkdir -p "$4"
out=$(cd "$4" && pwd)
image=${5:-$build/out/lp_game.exe}
dlls=${6:-$build/out/dlls}
shift "$(($# < 6 ? $# : 6))"
rt=$root/tools/ws7/recomp/runtime
cc=${CC:-cc}
[ "$(uname -m)" != aarch64 ] || cc="$cc -fsigned-char"
$cc -std=gnu11 -O2 -g -fPIE -fno-omit-frame-pointer -Wall -Wno-unused-function -Wno-unused-variable -Wno-comment \
  -fno-strict-aliasing -pthread -D_GNU_SOURCE -DRC_GUEST32 -I"$root/linux/compat" -include "$root/linux/compat/rs_linux.h" \
  -I"$linux/lp/target" -I"$rt" -I"$root/win-x86/shims" -I"$linux/pictures/include" -I"$root/shims/game/test" \
  -I"$linux/zlib-ng/include" -c "$here/$test.c" -o "$out/$test.o"
# the program's own host part, its main under another name
${OBJCOPY:-objcopy} --redefine-sym main=lp_program_main "$linux/learn-play/lp-host.o" "$out/host.o"
mods=
for m in "$build"/modules/*/obj/libgame_rc.a; do [ ! -f "$m" ] || mods="$mods $m"; done
# (else its C runtime is in host.o: our own; or beside it, Wine's, in a tree made with LP_CRT)
[ -f "$build/modules/msvcr100/obj/libgame_rc.a" ] || [ ! -f "$linux/learn-play/lp-crt.o" ] ||
  mods="$mods $linux/learn-play/lp-crt.o"
CC=$cc LP_LIBS=$linux sh "$root/linux/lp/lp-link.sh" "$out/$test" "$out/host.o" "$out/$test.o" \
  "${GAME_LIB:-$build/game/obj/libgame_rc.a}" $mods "$linux/pictures/lib/libpictures.a" "$linux/zlib-ng/lib/libz.a" -Wl,-rpath,"$linux"
exec "$out/$test" "$image" "$dlls" "$@"
