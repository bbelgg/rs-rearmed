#!/bin/sh
# lp-crt.tar.xz, from Wine's source: what make.sh runs in its container.
#
#   build.sh OUT      a folder; wine-11.0.tar.xz is downloaded into it when it isn't there, or isn't that file
#
# 1. Wine's release, checked against its SHA-256, with wine-11.0-lp.patch, and the export lists cut to what is asked for
#    (exports.py, *.names).
# 2. msvcr100.dll and msvcp100.dll, with Wine's own build, for 32-bit Windows.
# 3. Each translated to C (gen_crt.py), with the symbols the build left; the DLLs are then stripped of them.
# 4. The C, the DLLs, the licences and a note of what they are, in one file with no time or owner of its own in it: the
#    same compilers make the same bytes.
#
# JOBS (2): make's and the translator's.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=$(mkdir -p "$1" && cd "$1" && pwd)
version=11.0
sha256=c07a6857933c1fc60dff5448d79f39c92481c1e9db5aa628db9d0358446e0701
jobs=${JOBS:-2}
export SOURCE_DATE_EPOCH=1768320000 LC_ALL=C TZ=UTC    # (the day of Wine's release)

tarball=$out/wine-$version.tar.xz
url=https://dl.winehq.org/wine/source/$version/wine-$version.tar.xz
# (a file that isn't the one expected is fetched again; .part: a download that was cut off isn't taken for the file)
if [ ! -f "$tarball" ] || [ "$(sha256sum "$tarball" | cut -d' ' -f1)" != "$sha256" ]; then
    curl -fL --retry 3 -o "$tarball.part" "$url"
    got=$(sha256sum "$tarball.part" | cut -d' ' -f1)
    if [ "$got" != "$sha256" ]; then
        echo "lp-crt: $url is not the file expected (SHA-256 $got)" >&2
        rm -f "$tarball.part"
        exit 1
    fi
    mv "$tarball.part" "$tarball"
fi
rm -rf "$out/work"
mkdir -p "$out/work/build"
cd "$out/work"
tar -xf "$tarball"
patch -s -p1 -d wine-$version < "$here/wine-$version-lp.patch"
for d in msvcr100 msvcp100; do
    spec=wine-$version/dlls/$d/$d.spec
    python3 -I "$here/exports.py" "$spec" "$here/$d.names" > $d.spec
    mv $d.spec "$spec"
done

# The code as the translator likes it: SSE2 and no MMX, no jump tables, a function in one piece, and no call that is said
# never to return (what follows it would be read as code). Of Wine's messages only the errors.
# The source by a relative path, as some of its texts have the file's name in them.
cd build
"../wine-$version/configure" --quiet --enable-archs=i386 --disable-tests --without-x --without-freetype \
    i386_CFLAGS="-O2 -msse2 -mfpmath=sse -mno-mmx -fno-jump-tables -fno-reorder-blocks-and-partition \
-fno-asynchronous-unwind-tables -DDECLSPEC_NORETURN= -DWINE_NO_TRACE_MSGS -DWINE_NO_DEBUG_MSGS" > configure.log 2>&1 ||
    { tail -20 configure.log >&2; exit 1; }
make -s -j"$jobs" dlls/msvcr100/i386-windows/msvcr100.dll dlls/msvcp100/i386-windows/msvcp100.dll

pack=$out/work/lp-crt
mkdir "$pack"
for d in msvcr100 msvcp100; do
    dll=dlls/$d/i386-windows/$d.dll
    i686-w64-mingw32-nm $dll > "$out/work/$d.nm"
    i686-w64-mingw32-strip -s -o "$pack/$d.dll" $dll
    python3 -I "$here/gen_crt.py" "$pack/$d.dll" "$out/work/$d.nm" "$pack/$d" --module $d --jobs "$jobs"
    rm "$pack/$d/build.ninja" "$pack/$d/manifest.json"
done
src=../wine-$version
cp $src/COPYING.LIB $src/LICENSE $src/AUTHORS "$here/README.txt" "$pack/"
cp $src/libs/musl/COPYRIGHT "$pack/COPYRIGHT.musl"
find "$pack" -type d -exec chmod 755 {} + -o -exec chmod 644 {} +
tar --sort=name --format=ustar --mtime=@$SOURCE_DATE_EPOCH --owner=0 --group=0 --numeric-owner -C "$out/work" -cf - lp-crt |
    xz -9e -T1 > "$out/lp-crt.tar.xz"
rm -rf "$out/work/wine-$version" "$out/work/build"
cd "$out"
ls -l lp-crt.tar.xz
sha256sum lp-crt.tar.xz
