#!/bin/sh
# usage: tools/ws8/keyfifo/build.sh OUTDIR: builds OUTDIR/libkeyfifo.dylib (see keyfifo.m), and on Linux OUTDIR/keyfifo.so,
# a mod (see keyfifo_linux.c). A test tool: it never goes into an install.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: build.sh OUTDIR}
mkdir -p "$out"
if [ "$(uname -s)" = Linux ]; then
  recomp=$here/../../ws7/recomp
  # (SDL's functions are the program's own copy, found as the mod is loaded)
  ${CC:-cc} -shared -fPIC -O1 -g -Wall -I "$recomp/runtime" -I "$recomp/overrides" $(pkg-config --cflags sdl3 2>/dev/null || true) \
    "$here/keyfifo_linux.c" -o "$out/keyfifo.so" -pthread
  echo "$out/keyfifo.so"
  exit
fi
clang -arch arm64 -O1 -g -Wall -fobjc-arc -dynamiclib -framework Cocoa "$here/keyfifo.m" -o "$out/libkeyfifo.dylib"
codesign --force -s - "$out/libkeyfifo.dylib"
echo "$out/libkeyfifo.dylib"
