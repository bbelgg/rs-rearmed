#!/bin/bash
# Build a minimal static FFmpeg 7.1.2 with the (unmerged) Bink 2 video decoder.
#
#   build-ffmpeg.sh <prefix> <arch> [<arch>...]
#
# Produces <prefix>/<arch>/{include,lib/libavformat.a,libavcodec.a,libavutil.a}. An <arch> of ios-arm64 or
# iossim-arm64 is the iPhone's or the simulator's (ios/build_mac.sh), built with that SDK (RS_IOS_MIN, default
# 17.0, the lowest iOS version) into <prefix>/ios-arm64 or <prefix>/iossim-arm64.
# Only what the Bink shim needs is enabled: the bink demuxer, the bink/bink2
# video decoders and both Bink audio decoders. No protocols: the shim feeds the
# demuxer through a custom AVIOContext.
set -euo pipefail

mkdir -p "$1"
prefix=$(cd "$1" && pwd); shift
here=$(cd "$(dirname "$0")" && pwd)
version=7.1.2
sha256=089bc60fb59d6aecc5d994ff530fd0dcb3ee39aa55867849a2bbc4e555f9c304
patch="$here/third_party/ffmpeg-bink2.patch"

mkdir -p "$prefix/src"
tarball="$prefix/src/ffmpeg-$version.tar.xz"
if [ ! -f "$tarball" ]; then
  curl -fL --retry 3 --retry-all-errors -o "$tarball.part" "https://ffmpeg.org/releases/ffmpeg-$version.tar.xz"
  mv "$tarball.part" "$tarball"
fi
echo "$sha256  $tarball" | shasum -a 256 -c -

for name in "$@"; do
  arch=${name#*-}
  out="$prefix/$name"
  if [ -f "$out/lib/libavcodec.a" ] && [ "$out/.stamp" -nt "$patch" ]; then
    echo "ffmpeg ($name): up to date"
    continue
  fi
  src="$prefix/src/ffmpeg-$version-$name"
  rm -rf "$src" "$out"
  mkdir -p "$src"
  tar -xf "$tarball" -C "$src" --strip-components=1
  patch -d "$src" -p1 --quiet < "$patch"

  extra=()
  flags="-arch $arch -mmacosx-version-min=11.0"
  case $name in
    ios-*|iossim-*)
      if [ "${name%%-*}" = ios ]; then sdk=iphoneos; triple=$arch-apple-ios${RS_IOS_MIN:-17.0}
      else sdk=iphonesimulator; triple=$arch-apple-ios${RS_IOS_MIN:-17.0}-simulator; fi
      sysroot=$(xcrun --sdk $sdk --show-sdk-path)
      flags="-arch $arch -target $triple -isysroot $sysroot"
      extra+=(--enable-cross-compile --sysroot="$sysroot") ;;
    *)
      if [ "$arch" != "$(uname -m)" ]; then
        extra+=(--enable-cross-compile)
      fi ;;
  esac
  if [ "$arch" = x86_64 ]; then
    extra+=(--disable-x86asm)   # avoid a nasm dependency; Bink is cheap to decode
  fi

  (cd "$src" && ./configure \
    --prefix="$out" --arch="$arch" --target-os=darwin --cc=clang \
    --extra-cflags="$flags -fPIC" \
    --extra-ldflags="$flags" \
    --enable-static --disable-shared --enable-pic \
    --disable-programs --disable-doc --disable-network --disable-autodetect \
    --disable-everything --disable-avdevice --disable-avfilter \
    --disable-swscale --disable-swresample --disable-postproc \
    --enable-demuxer=bink \
    --enable-decoder=bink,bink2,binkaudio_dct,binkaudio_rdft \
    ${extra[@]+"${extra[@]}"} >/dev/null)
  make -C "$src" -j"$(sysctl -n hw.ncpu)" >/dev/null
  make -C "$src" install >/dev/null
  touch "$out/.stamp"
  echo "ffmpeg ($name): installed to $out"
done
