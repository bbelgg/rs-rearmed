#!/bin/sh
# Builds the mod for the system it runs on: one library for every game there.
#
#   build.sh [--install] [SOURCE.c ...]     (default: mod.c beside this script)
#
# env: RS_REARMED  a checkout of RS Re-ARMed, for its headers (default: the one this script is in)
#      NAME        the library's name (default my-mod)
#      OUT         where it goes (default: build/ in the current folder)
# --install also copies it into the mods folder of each installed game.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rs=${RS_REARMED:-$(cd "$here/../.." && pwd)}
name=${NAME:-my-mod}
out=${OUT:-build}
install=0
[ "${1:-}" != --install ] || { install=1; shift; }
[ $# -gt 0 ] || set -- "$here/mod.c"
[ -f "$rs/tools/ws7/recomp/runtime/rc_mod.h" ] || { echo "no RS Re-ARMed headers in $rs: set RS_REARMED" >&2; exit 1; }
inc="$rs/tools/ws7/recomp"
mkdir -p "$out"
if [ "$(uname -s)" = Darwin ]; then
  lib=$out/$name.dylib home="$HOME/Library/Application Support/RS Re-ARMed"
  set -- -arch arm64 -mmacosx-version-min=11.0 -dynamiclib -undefined dynamic_lookup "$@"
else
  lib=$out/$name.so home=${XDG_DATA_HOME:-$HOME/.local/share}/rs-rearmed
  set -- -shared -fPIC -D_GNU_SOURCE "$@"
fi
${CC:-cc} -std=gnu11 -O2 -Wall -fvisibility=hidden -I"$inc/runtime" -I"$inc/overrides" -I"$rs/shims/include" \
  "$@" -o "$lib"
echo "built $lib"
[ "$install" = 1 ] || exit 0
home=${RS_NATIVE_HOME:-$home}
for d in "$home" "$home/learn-play"; do
  [ -d "$d" ] || continue
  mkdir -p "$d/mods"
  cp "$lib" "$d/mods/.$name.new" && mv -f "$d/mods/.$name.new" "$d/mods/${lib##*/}"
  echo "installed $d/mods/${lib##*/}"
done
