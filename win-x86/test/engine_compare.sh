#!/bin/sh
# Build and run the comparisons of Learn & Play's native engine functions with the game's own code, translated, on
# made-up inputs, on x86-64 or arm64 Linux: scene_compare (win-x86/shims/win32_scene.c, win32_scene2.c), loops_compare
# (win32_loops.c), spectra_compare (win32_spectrum.c), json_compare (a part of win32_json.c), archive_compare
# (win32_archive.c), effects_compare (win32_effects.c), sound_compare (win32_sound.c), reverb_compare (win32_reverb.c),
# detect_compare (win32_detect.c), highway_compare (win32_highway.c), things_compare (win32_things.c), glue_compare
# (win32_glue.c) and string_compare (the strings of win32_efd.c). And detection_compare: the game's whole note detection
# on the native spectra and sums against the same on its own.
#
#   engine_compare.sh BUILD LINUX OUT [IMAGE DLLS [ROUNDS]]
#     BUILD   an install's build of the game (<home>/learn-play/build/lp): game/obj and modules/*/obj have its libraries
#     LINUX   build/linux of this tree, after make -C linux gl lp
#     OUT     a folder for the programs
#     IMAGE   the game's code image, DLLS the folder of Microsoft's DLLs, if any; default: BUILD/out's
# env: CC, OBJCOPY; GAME_LIB: another translation of the game (libgame_rc.a); ONLY: some of the fourteen;
#      COMPARE_SEED; RECORDINGS: WAVs of a guitar for detection_compare
#
# The translation has to have the functions both ways (W_, tools/targets/names/overrides/win32.list) and the loops'
# points (names/mids.list): one made before they were in those lists doesn't link, or has nothing to compare.
set -eu
[ $# -ge 3 ] || { sed -n 2,19p "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build=$(cd "$1" && pwd)
linux=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
image=${4:-$build/out/lp_game.exe}
dlls=${5:-$build/out/dlls}
[ $# -le 5 ] && shift $# || shift 5
cc=${CC:-cc}
[ "$(uname -m)" != aarch64 ] || cc="$cc -fsigned-char"
# the program's own host part, its main under another name
${OBJCOPY:-objcopy} --redefine-sym main=lp_program_main "$linux/learn-play/lp-host.o" "$out/host.o"
mods=
for m in "$build"/modules/*/obj/libgame_rc.a; do [ ! -f "$m" ] || mods="$mods $m"; done
# (else its C runtime is in host.o: our own; or beside it, Wine's, in a tree made with LP_CRT)
[ -f "$build/modules/msvcr100/obj/libgame_rc.a" ] || [ ! -f "$linux/learn-play/lp-crt.o" ] ||
  mods="$mods $linux/learn-play/lp-crt.o"
all="scene_compare loops_compare spectra_compare json_compare archive_compare effects_compare sound_compare reverb_compare"
all="$all detect_compare highway_compare things_compare glue_compare string_compare detection_compare"
for p in ${ONLY:-$all}; do
  $cc -std=gnu11 -O2 -g -fPIE -fno-omit-frame-pointer -Wall -Wno-comment -Wno-unused-function -fno-strict-aliasing \
    -pthread \
    -D_GNU_SOURCE -DRC_GUEST32 -I"$root/linux/compat" -include "$root/linux/compat/rs_linux.h" -I"$linux/lp/target" \
    -I"$root/tools/ws7/recomp/runtime" -I"$root/win-x86/shims" -c "$here/$p.c" -o "$out/$p.o"
  CC=$cc LP_LIBS=$linux sh "$root/linux/lp/lp-link.sh" "$out/$p" "$out/host.o" "$out/$p.o" \
    "${GAME_LIB:-$build/game/obj/libgame_rc.a}" $mods "$linux/pictures/lib/libpictures.a" \
    "$linux/zlib-ng/lib/libz.a" -Wl,-rpath,"$linux"
done
for p in ${ONLY:-$all}; do
  case $p in
    detection_compare) "$out/$p" "$image" "$dlls" ${RECORDINGS:-} ;;
    *) "$out/$p" "$image" "$dlls" "$@" ;;
  esac
done
