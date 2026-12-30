#!/bin/sh
# Translate msvcr100.dll (and msvcp100.dll) with the P2 front end, each as a module of its own
# (gen_image_pe.py --module), and build crt_probe against them and the rc32 runtime.
#
#   build.sh <msvcr100.dll> [<msvcp100.dll>] <out dir>
#   then: <out dir>/crt_probe <msvcr100.dll> [<msvcp100.dll>] [-v] [-bench] [-eh <out dir>/eh.dll]
#
# env: PY  a Python with capstone (default: python3)
#
# On the Mac with clang for arm64; on x86-64 Linux with the host's clang and the Linux edition's Darwin names
# (linux/compat: rs_linux.h first in every file, compat.c linked in), as win-x86/shims/tests builds.
#
# The DLLs and everything generated from them stay in <out dir>: build inputs, never committed.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
recomp=$root/tools/ws7/recomp
rt=$recomp/runtime
crt=$1
if [ $# -ge 3 ]; then cpp=$2; out=$3; else cpp=; out=$2; fi
py=${PY:-python3}
mkdir -p "$out/obj"
# the translated trees with clang too (gen_image.py takes $CC; gcc stopped with an internal error on msvcr100's)
[ "$(uname -s)" = Darwin ] || export CC=clang

libs=
defs=
for m in msvcr100 msvcp100; do
  if [ $m = msvcr100 ]; then dll=$crt; else dll=$cpp; fi
  [ -n "$dll" ] || continue
  mkdir -p "$out/$m"
  "$py" -I "$recomp/build/gen_image_pe.py" "$dll" "$out/$m" --module $m --cflags=-w
  ninja -C "$out/$m"
  libs="$libs $out/$m/obj/libgame_rc.a"
done
[ -n "$cpp" ] && defs=-DWITH_MSVCP100
# the exception cases (tools/ws7/recomp/test/x86/ehcases.py): needs clang's i386 PE target
(cd "$recomp" && "$py" -m test.x86.ehcases "$out/eh.dll")
if [ -f "$out/eh.dll" ]; then
  mkdir -p "$out/eh"
  "$py" -I "$recomp/build/gen_image_pe.py" "$out/eh.dll" "$out/eh" --module eh --cflags=-w
  ninja -C "$out/eh"
  libs="$libs $out/eh/obj/libgame_rc.a"
  defs="$defs -DWITH_EH"
fi

if [ "$(uname -s)" = Darwin ]; then
  CC="clang -arch arm64 -O1 -g -DRC_GUEST32 -I$rt -I$root/win-x86/shims"
  LINK="clang -arch arm64"
  whole="-Wl,-all_load $libs"
else
  compat=$root/linux/compat
  CC="clang -O1 -g -pthread -DRC_GUEST32 -I$rt -I$root/win-x86/shims -I$compat -include $compat/rs_linux.h"
  LINK="clang -pthread"
  clang -O2 -I"$compat" -c "$compat/compat.c" -o "$out/obj/compat.o"
  whole="-Wl,--whole-archive $libs -Wl,--no-whole-archive -lm -ldl"
fi
# the registry runtime without rc32_main.c: no main image in this process
for f in rc32_mem rc32_image rc32_teb rc32_seh rc32_wrappers; do $CC -w -c "$rt/$f.c" -o "$out/obj/$f.o"; done
$CC -Wall -c "$root/win-x86/shims/win32_guestobj.c" -o "$out/obj/win32_guestobj.o"
$CC -Wall -O2 -c "$root/win-x86/shims/win32_crtmath.c" -o "$out/obj/win32_crtmath.o"
for f in win32_crtfmt win32_crt win32_crtstr win32_crtnum win32_crttime win32_crtmisc win32_crtheap win32_heap win32_heap_old; do
  $CC -Wall -O2 -c "$root/win-x86/shims/$f.c" -o "$out/obj/$f.o"
done
$CC -Wall -c "$root/win-x86/shims/tests/no_own.c" -o "$out/obj/no_own.o"  # (without our own pair of DLLs)
$CC -Wall $defs -c "$here/crt_probe.c" -o "$out/obj/crt_probe.o"
$CC -Wall -c "$here/math_probe.c" -o "$out/obj/math_probe.o"
$CC -Wall -c "$here/fmt_probe.c" -o "$out/obj/fmt_probe.o"
$CC -Wall -c "$here/lib_probe.c" -o "$out/obj/lib_probe.o"
$CC -Wall -c "$here/api_probe.c" -o "$out/obj/api_probe.o"
$CC -Wall -c "$here/heap_probe.c" -o "$out/obj/heap_probe.o"
# every member of the archives (-all_load, --whole-archive): the trees reach each other only through the registry,
# not by symbol
$LINK "$out"/obj/*.o $whole -o "$out/crt_probe"
echo "built $out/crt_probe"
