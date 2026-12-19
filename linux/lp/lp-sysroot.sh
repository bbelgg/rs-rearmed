#!/bin/sh
# What Learn & Play's setup compiles and links with when the player's PC has no C compiler, and the setup brings its own
# (a pinned clang, linux/install/lp_build_linux.py): this system's C library headers that the translated C includes,
# the C library's and gcc's start files and runtime, and the libraries lp-link.sh links by file name. Made in the
# AppImage's build (Ubuntu 22.04, the edition's oldest C library), so the program linked with it runs on every system
# the AppImage does. Laid out as Debian's (usr/lib/x86_64-linux-gnu, usr/lib/gcc/x86_64-linux-gnu/<version>; on arm64
# aarch64-linux-gnu's), which clang's --sysroot finds without more options, whatever the system it was made on.
#
#   lp-sysroot.sh DEST
#
# env: CC  the C compiler whose system this is (cc)
set -eu
[ $# = 1 ] || { echo "usage: lp-sysroot.sh DEST" >&2; exit 2; }
dest=$1
cc=${CC:-cc}
# The architecture's names: its folder, its dynamic linker (where the program asks for it), its object format, and
# glibc's vector maths, which x86-64's libm links (AS_NEEDED) and arm64's glibc 2.35 has not got
case $($cc -dumpmachine) in
aarch64-*) triple=aarch64-linux-gnu ldso=ld-linux-aarch64.so.1 ldsodir=lib format=elf64-littleaarch64 mvec= ;;
*) triple=x86_64-linux-gnu ldso=ld-linux-x86-64.so.2 ldsodir=lib64 format=elf64-x86-64 mvec=libmvec.so.1 ;;
esac
lib=usr/lib/$triple
gccv=$($cc -dumpversion | cut -d. -f1)
gcclib=usr/lib/gcc/$triple/$gccv
rm -rf "$dest"
mkdir -p "$dest/usr/include" "$dest/$lib" "$dest/$gcclib" "$dest/$ldsodir"

# The headers: what the translated C (the runtime's rc.h, rc32_x87.h) and clang's own headers it reaches
# (emmintrin.h's mm_malloc.h) include from the C library, and what those include, optimizing or not; and the whole of
# each folder of the C library's own parts they reach (bits/, gnu/, sys/), as some are included only with other options
printf '#include <string.h>\n#include <stdint.h>\n#include <stdlib.h>\n#include <math.h>\n#include <errno.h>\n' > "$dest/.probe.c"
for o in -O0 -O2; do $cc $o -M -E "$dest/.probe.c"; done | tr ' \\' '\n\n' | grep '^/usr/include/' | sort -u > "$dest/.heads"
rm "$dest/.probe.c"
while read -r h; do
  mkdir -p "$dest/$(dirname "$h")"
  cp -L "$h" "$dest/$h"
done < "$dest/.heads"
sed -n 's#^\(.*/\(bits\|gnu\|sys\)\)/[^/]*$#\1#p' "$dest/.heads" | sort -u | while read -r d; do
  cp -RL "$d/." "$dest/$d/"
done
rm "$dest/.heads"

# A file of the compiler's search, by its name
found() { p=$($cc -print-file-name="$1"); [ "$p" != "$1" ] && [ -e "$p" ] && echo "$p"; }
need() { found "$1" || { echo "lp-sysroot.sh: no $1 on this system" >&2; exit 1; }; }
# the start files and the C library's static part
for f in Scrt1.o crt1.o crti.o crtn.o libc_nonshared.a; do cp -L "$(need $f)" "$dest/$lib/"; done
# gcc's (clang finds a gcc installation by its crtbegin.o)
for f in crtbegin.o crtbeginS.o crtend.o crtendS.o libgcc.a; do cp -L "$(need $f)" "$dest/$gcclib/"; done
# the shared libraries the program links with, by the names they have at run time
for f in libc.so.6 libm.so.6 $mvec libgcc_s.so.1 libstdc++.so.6 libasound.so.2; do
  cp -L "$(need $f)" "$dest/$lib/"
done
cp -L "$(need $ldso)" "$dest/$ldsodir/"
# what -lc, -lm, -lgcc_s, -ldl and -lpthread find: linker scripts with the sysroot's own paths (a system's have its
# own layout), and libdl and libpthread empty, as glibc 2.34 and later have them (their functions are libc's)
printf 'OUTPUT_FORMAT(%s)\nGROUP ( /%s/libc.so.6 /%s/libc_nonshared.a AS_NEEDED ( /%s/%s ) )\n' \
  "$format" "$lib" "$lib" "$ldsodir" "$ldso" > "$dest/$lib/libc.so"
if [ -n "$mvec" ]; then
  printf 'OUTPUT_FORMAT(%s)\nGROUP ( /%s/libm.so.6 AS_NEEDED ( /%s/%s ) )\n' "$format" "$lib" "$lib" "$mvec" > "$dest/$lib/libm.so"
else
  printf 'OUTPUT_FORMAT(%s)\nGROUP ( /%s/libm.so.6 )\n' "$format" "$lib" > "$dest/$lib/libm.so"
fi
printf 'GROUP ( /%s/libgcc_s.so.1 -lgcc )\n' "$lib" > "$dest/$gcclib/libgcc_s.so"
ar crs "$dest/$lib/libdl.a"
ar crs "$dest/$lib/libpthread.a"
