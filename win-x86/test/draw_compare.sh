#!/bin/sh
# Build and run draw_compare on x86-64 or arm64 Linux: Learn & Play's native drawing (win-x86/shims/win32_draw.c,
# win32_render.c) against the engine's own functions, translated, on made-up meshes.
#
#   draw_compare.sh BUILD LINUX OUT [CASES [SEED]]
#     BUILD   an install's build of the game (<home>/learn-play/build/lp): game/obj, modules/*/obj and out
#     LINUX   build/linux of this tree, after make -C linux gl lp
#     OUT     a folder for the program
# env: CC, OBJCOPY; GAME_LIB: another translation of the game (libgame_rc.a); IMAGE, DLLS: another code image, and
# another folder of Microsoft's DLLs
#
# The translation has to have the functions both ways (W_, tools/targets/names/overrides/win32.list): one made before
# a function was in that list doesn't link.
set -eu
[ $# -ge 3 ] || { sed -n 2,14p "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build=$(cd "$1" && pwd)
linux=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
shift 3
cc=${CC:-cc}
[ "$(uname -m)" != aarch64 ] || cc="$cc -fsigned-char"
$cc -std=gnu11 -O2 -g -fPIE -fno-omit-frame-pointer -Wall -Wno-unused-function -Wno-comment -fno-strict-aliasing \
  -pthread -D_GNU_SOURCE -DRC_GUEST32 -I"$root/linux/compat" -include "$root/linux/compat/rs_linux.h" \
  -I"$linux/lp/target" \
  -I"$root/tools/ws7/recomp/runtime" -I"$root/win-x86/shims" -I"$root/win-x86/shims/d3d9" -I"$root/shims/opengl/src" \
  -I"$root/shims/platform/include" -c "$here/draw_compare.c" -o "$out/draw_compare.o"
# the program's own host part, its main under another name
${OBJCOPY:-objcopy} --redefine-sym main=lp_program_main "$linux/learn-play/lp-host.o" "$out/host.o"
mods=
for m in "$build"/modules/*/obj/libgame_rc.a; do [ ! -f "$m" ] || mods="$mods $m"; done
# (else its C runtime is in host.o: our own; or beside it, Wine's, in a tree made with LP_CRT)
[ -f "$build/modules/msvcr100/obj/libgame_rc.a" ] || [ ! -f "$linux/learn-play/lp-crt.o" ] ||
  mods="$mods $linux/learn-play/lp-crt.o"
CC=$cc LP_LIBS=$linux sh "$root/linux/lp/lp-link.sh" "$out/draw_compare" "$out/host.o" "$out/draw_compare.o" \
  "${GAME_LIB:-$build/game/obj/libgame_rc.a}" ${MODULE_LIBS:-$mods} "$linux/pictures/lib/libpictures.a" \
  "$linux/zlib-ng/lib/libz.a" -Wl,-rpath,"$linux"
exec "$out/draw_compare" "${IMAGE:-$build/out/lp_game.exe}" "${DLLS:-$build/out/dlls}" "$@"
