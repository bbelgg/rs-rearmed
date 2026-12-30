#!/bin/bash
# libpng and libjpeg-turbo for the Linux edition: both games' own copies (libpng 1.5.13 and libjpeg 8d, of 2012) are
# answered by these, the Mac game's by the `png` and `jpeg` override modules, Learn & Play's by win-x86/shims.
#
#   linux/pictures/build-pictures.sh <prefix> <zlib-ng's prefix>
#
# Leaves <prefix>/{include,lib/libpictures.a}: one static library with both, every name of theirs hidden, so that the
# program doesn't offer them to the libraries loaded into it, which may have a libpng or a libjpeg of their own. libpng
# reads with zlib-ng (linux/zlib/build-zlib-ng.sh). libjpeg-turbo has the interface of libjpeg 8: the games hold its
# structs in their own memory. Neither has its assembler or vector code: neither game has a picture of either kind in
# its files, and one plain C gives the same pixels on every processor. Needs curl, tar and a C compiler.
set -euo pipefail
png=1.6.59
png_sha256=86a3e4b501f7f50e392c4e456ea158893e9a595b1c63eb88c7bb9f6cf8772dad   # as www.libpng.org publishes it
jpeg=3.2.2
jpeg_sha256=6d47c2b56790451c118a7a5d6a905c7a0f0ca51ba7adeaf5321f576d95ed385a  # of the file its project signed
mkdir -p "$1"
prefix=$(cd "$1" && pwd)
zlib=$(cd "$2" && pwd)
if [ -f "$prefix/lib/libpictures.a" ] && [ "$prefix/.stamp" -nt "$0" ] && [ "$(cat "$prefix/.stamp")" = "$png $jpeg" ]; then
  echo "libpng and libjpeg-turbo: up to date"
  exit 0
fi
for tool in curl tar; do
  command -v "$tool" >/dev/null || { echo "build-pictures: $tool is needed" >&2; exit 1; }
done
src=$prefix/src
mkdir -p "$src"
fetch() {  # NAME URL SHA256: the release's source in $src/NAME (a file that isn't the one expected is fetched again)
  local tarball=$src/$1.tar.gz got
  if [ ! -f "$tarball" ] || [ "$(sha256sum "$tarball" | cut -d' ' -f1)" != "$3" ]; then
    curl -fL --retry 3 --retry-all-errors -o "$tarball.part" "$2"
    got=$(sha256sum "$tarball.part" | cut -d' ' -f1)
    if [ "$got" != "$3" ]; then
      echo "build-pictures: $2 is not the file expected (SHA-256 $got)" >&2
      rm -f "$tarball.part"
      exit 1
    fi
    mv "$tarball.part" "$tarball"
  fi
  rm -rf "${src:?}/$1"
  mkdir -p "$src/$1"
  tar -xzf "$tarball" -C "$src/$1" --strip-components=1 --no-same-owner
}
fetch "libpng-$png" "https://download.sourceforge.net/libpng/libpng-$png.tar.gz" "$png_sha256"
fetch "libjpeg-turbo-$jpeg" \
  "https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/$jpeg/libjpeg-turbo-$jpeg.tar.gz" "$jpeg_sha256"
P=$src/libpng-$png J=$src/libjpeg-turbo-$jpeg
rm -rf "$prefix/lib" "$prefix/include" "$src/obj"
mkdir -p "$prefix/lib" "$prefix/include" "$src/obj/png" "$src/obj/jpeg"

# (CC is words: a cross compiler with its target, -fsigned-char on arm64)
compile() { (cd "$1" && shift && ${CC:-cc} -O2 -fPIC -fvisibility=hidden -fno-strict-aliasing "$@"); }
jobs=0
background() { "$@" & jobs=$((jobs + 1)); if [ "$jobs" -ge 4 ]; then wait -n; jobs=$((jobs - 1)); fi; }

# libpng, as its release is configured
cp "$P/scripts/pnglibconf.h.prebuilt" "$prefix/include/pnglibconf.h"
cp "$P/png.h" "$P/pngconf.h" "$prefix/include/"
for f in png pngerror pngget pngmem pngpread pngread pngrio pngrtran pngrutil pngset pngtrans pngwio pngwrite pngwtran pngwutil; do
  background compile "$P" -DPNG_ARM_NEON_OPT=0 -DPNG_INTEL_SSE_OPT=0 -I"$prefix/include" -I"$zlib/include" -c "$f.c" -o "$src/obj/png/$f.o"
done

# libjpeg-turbo: its CMake's configuration and list of files, written out here, for WITH_JPEG8=1 WITH_SIMD=0
conf() {
  sed -e 's/@JPEG_LIB_VERSION@/80/; s/@LIBJPEG_TURBO_VERSION_NUMBER@/3002002/; s/@VERSION@/'"$jpeg"'/; s/@BUILD@/'"$jpeg"'/' \
    -e 's/@HIDDEN@/__attribute__((visibility("hidden")))/; s/@INLINE@/__inline__ __attribute__((always_inline))/' \
    -e 's/@THREAD_LOCAL@/__thread/; s/@CMAKE_PROJECT_NAME@/libjpeg-turbo/; s/@SIZE_T@/8/; s/@SIMD_ARCHITECTURE@/NONE/' \
    -e 's/@COPYRIGHT_YEAR@/1991-2026/' \
    -e 's/#cmakedefine \([CD]_ARITH_CODING_SUPPORTED\|HAVE_BUILTIN_CTZL\).*/#define \1 1/; s/#cmakedefine \([A-Za-z0-9_]*\).*/\/* no \1 *\//' "$1"
}
for h in jconfig.h jconfigint.h jversion.h; do conf "$J/src/$h.in" > "$J/src/$h"; done
! grep -n '@[A-Z_]*@\|cmakedefine' "$J"/src/{jconfig,jconfigint,jversion}.h || { echo "build-pictures: libjpeg-turbo's configuration has more to set" >&2; exit 1; }
cp "$J"/src/{jpeglib,jconfig,jmorecfg,jerror}.h "$prefix/include/"
files=$(sed -n '/^set(JPEG_SOURCES/,/)/p' "$J/CMakeLists.txt" | grep -o 'src/[a-z0-9_/-]*\.c')
for f in $files src/jaricom.c src/jcarith.c src/jdarith.c; do
  background compile "$J" -Isrc -c "$f" -o "$src/obj/jpeg/$(basename "$f" .c).o"
done
wait
n=$(ls "$src"/obj/*/*.o | wc -l)
[ "$n" = $((15 + $(echo $files | wc -w) + 3)) ] || { echo "build-pictures: a file of libpng's or libjpeg-turbo's was not compiled" >&2; exit 1; }
"${AR:-ar}" rcs "$prefix/lib/libpictures.a" "$src"/obj/png/*.o "$src"/obj/jpeg/*.o
# (nothing missing: every name of theirs answered by themselves, zlib-ng and the C library)
${CC:-cc} -shared -Wl,-z,defs -o "$src/obj/all.so" -Wl,--whole-archive "$prefix/lib/libpictures.a" -Wl,--no-whole-archive "$zlib/lib/libz.a" -lm
rm -rf "$src/obj"
echo "$png $jpeg" > "$prefix/.stamp"
echo "libpng $png and libjpeg-turbo $jpeg: installed to $prefix"
