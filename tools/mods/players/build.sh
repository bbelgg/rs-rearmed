#!/bin/sh
# Builds the library of a third and a fourth player (players_mod.c), as tools/mod-template builds any mod:
#
#   build.sh [--install]
#
# env: OUT, as there. The headers of the mod interface are all it is given, and the players' own beside their code.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rs=$(cd "$here/../../.." && pwd)
code=$rs/tools/ws7/recomp/overrides/mods
install=
[ "${1:-}" != --install ] || install=--install
NAME=players RS_REARMED=$rs sh "$rs/tools/mod-template/build.sh" $install \
  "$here/players_mod.c" "$code/mods_common.c" "$code"/players.c "$code"/players_*.c -I"$code"
