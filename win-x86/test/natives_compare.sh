#!/bin/sh
# Build and run natives_compare on x86-64 or arm64 Linux: Learn & Play's native libraries (win-x86/shims/win32_crypto.c,
# win32_zlib.c, tools/ws7/recomp/overrides/mods/sevenzip.c) against the game's own code, translated, on made-up inputs
# and on the player's own files.
#
#   natives_compare.sh BUILD LINUX OUT [IMAGE DLLS [GAME_DIR]]
#     BUILD   an install's build of the game (<home>/learn-play/build/lp): game/obj has its library, and
#             modules/*/obj Microsoft's C runtime, where it was set up with LP_MSCRT=1
#     LINUX   build/linux of this tree, after make -C linux gl lp
#     OUT     a folder for the program
#     IMAGE   the game's code image, DLLS the folder of Microsoft's DLLs, if any; default: BUILD/out's
# env: CC, OBJCOPY; GAME_LIB: another translation of the game (libgame_rc.a)
#
# The translation has to have the functions both ways (W_, tools/targets/names/overrides/win32.list): one made before
# a function was in that list, or that leaves the library out, doesn't link. Nor does the 7-Zip part pass without its
# hook points (names/hooks.list).
set -eu
[ $# -ge 3 ] || { sed -n 2,17p "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build=$(cd "$1" && pwd)
linux=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
image=${4:-$build/out/lp_game.exe}
dlls=${5:-$build/out/dlls}
[ $# -le 5 ] && [ $# -ge 3 ] && shift $# || shift 5
rt=$root/tools/ws7/recomp/runtime
cc=${CC:-cc}
[ "$(uname -m)" != aarch64 ] || cc="$cc -fsigned-char"
# (crypto_game.c: the key unpacker, which the cases read the game's keys with)
for f in "$here/natives_compare.c" "$root/shims/game/src/crypto_game.c"; do
  $cc -std=gnu11 -O2 -g -fPIE -fno-omit-frame-pointer -Wall -Wno-unused-function -Wno-unused-variable -Wno-comment \
    -fno-strict-aliasing -pthread -D_GNU_SOURCE -DRC_GUEST32 -I"$root/linux/compat" -include "$root/linux/compat/rs_linux.h" \
    -I"$linux/lp/target" -I"$rt" -I"$root/win-x86/shims" -I"$root/shims/game/include" -I"$root/shims/game/test" \
    -I"$linux/zlib-ng/include" -c "$f" -o "$out/$(basename "$f" .c).o"
done
# the program's own host part, its main under another name
${OBJCOPY:-objcopy} --redefine-sym main=lp_program_main "$linux/learn-play/lp-host.o" "$out/host.o"
mods=
for m in "$build"/modules/*/obj/libgame_rc.a; do [ ! -f "$m" ] || mods="$mods $m"; done
# (else its C runtime is in host.o: our own; or beside it, Wine's, in a tree made with LP_CRT)
[ -f "$build/modules/msvcr100/obj/libgame_rc.a" ] || [ ! -f "$linux/learn-play/lp-crt.o" ] ||
  mods="$mods $linux/learn-play/lp-crt.o"
CC=$cc LP_LIBS=$linux sh "$root/linux/lp/lp-link.sh" "$out/natives_compare" "$out/host.o" "$out/natives_compare.o" "$out/crypto_game.o" \
  "${GAME_LIB:-$build/game/obj/libgame_rc.a}" $mods "$linux/zlib-ng/lib/libz.a" -Wl,-rpath,"$linux"
exec "$out/natives_compare" "$image" "$dlls" "$@"
