#!/bin/bash
# zlib-ng for the Linux program: the game's zlib functions (the `zlib` override module, as the Mac's has them) are
# answered by it, with its SIMD (SSE, AVX2, PCLMUL, chosen as it runs) where the game's zlib 1.2 is plain C.
#
#   linux/zlib/build-zlib-ng.sh <prefix>
#
# Leaves <prefix>/{include/zlib.h,lib/libz.a}: zlib's own interface and layout (--zlib-compat), as a static library
# whose names all start with rs_z_ (--sprefix), so that it never meets the system's libz, which other libraries
# in the process (Mesa, SDL) load. Needs curl, tar, make and a C compiler.
set -euo pipefail
version=2.3.3
sha256=f9c65aa9c852eb8255b636fd9f07ce1c406f061ec19a2e7d508b318ca0c907d1
mkdir -p "$1"
prefix=$(cd "$1" && pwd)
if [ -f "$prefix/lib/libz.a" ] && [ "$prefix/.stamp" -nt "$0" ] && [ "$(cat "$prefix/.stamp")" = "$version" ]; then
  echo "zlib-ng: up to date"
  exit 0
fi
for tool in curl tar make; do
  command -v "$tool" >/dev/null || { echo "build-zlib-ng: $tool is needed" >&2; exit 1; }
done
mkdir -p "$prefix/src"
tarball="$prefix/src/zlib-ng-$version.tar.gz"
url=https://github.com/zlib-ng/zlib-ng/archive/refs/tags/$version.tar.gz
# (a file that isn't the one expected is fetched again)
if [ ! -f "$tarball" ] || [ "$(sha256sum "$tarball" | cut -d' ' -f1)" != "$sha256" ]; then
  curl -fL --retry 3 --retry-all-errors -o "$tarball.part" "$url"
  got=$(sha256sum "$tarball.part" | cut -d' ' -f1)
  if [ "$got" != "$sha256" ]; then
    echo "build-zlib-ng: $url is not the file expected (SHA-256 $got)" >&2
    rm -f "$tarball.part"
    exit 1
  fi
  mv "$tarball.part" "$tarball"
fi
src="$prefix/src/zlib-ng-$version"
rm -rf "$src" "$prefix/lib" "$prefix/include"
mkdir -p "$src"
tar -xzf "$tarball" -C "$src" --strip-components=1 --no-same-owner
(cd "$src" && CC="${CC:-cc}" CFLAGS="-O2 -fPIC" ./configure --prefix="$prefix" --static --zlib-compat --sprefix=rs_z_ \
  --without-gzfileops >"$prefix/src/configure.log" 2>&1) || { tail -30 "$prefix/src/configure.log" >&2; exit 1; }
make -C "$src" -j"$(nproc)" libz.a >"$prefix/src/build.log" 2>&1 || { tail -30 "$prefix/src/build.log" >&2; exit 1; }
mkdir -p "$prefix/lib" "$prefix/include"
cp "$src/libz.a" "$prefix/lib/"
cp "$src/zlib.h" "$src/zconf.h" "$src/zlib_name_mangling.h" "$prefix/include/"
echo "$version" > "$prefix/.stamp"
echo "zlib-ng $version: installed to $prefix"
