#!/bin/bash
# Build a minimal static FFmpeg 7.1.2 with the (unmerged) Bink 2 video decoder.
#
#   build-ffmpeg.sh <prefix> <arch> [<arch>...]
#
# Produces <prefix>/<arch>/{include,lib/libavformat.a,libavcodec.a,libavutil.a}. An <arch> of ios-arm64 or
# iossim-arm64 is the iPhone's or the simulator's (ios/build_mac.sh), built with that SDK (RS_IOS_MIN, default
# 17.0, the lowest iOS version) into <prefix>/ios-arm64 or <prefix>/iossim-arm64. An <arch> of linux-x86_64 or
# linux-aarch64 is Linux's (linux/Makefile), built with $CC (default cc).
# Only what the Bink shim needs is enabled: the bink demuxer, the bink/bink2
# video decoders and both Bink audio decoders. No protocols: the shim feeds the
# demuxer through a custom AVIOContext.
# Two patches: ffmpeg-bink2.patch, the decoder, and ffmpeg-bink2-exact.patch, ours, with which its pictures are
# those of RAD's own decoder to the bit.
set -euo pipefail

mkdir -p "$1"
prefix=$(cd "$1" && pwd); shift
here=$(cd "$(dirname "$0")" && pwd)
version=7.1.2
sha256=089bc60fb59d6aecc5d994ff530fd0dcb3ee39aa55867849a2bbc4e555f9c304
patches=("$here/third_party/ffmpeg-bink2.patch" "$here/third_party/ffmpeg-bink2-exact.patch")
if command -v shasum >/dev/null; then sum="shasum -a 256"; else sum=sha256sum; fi
jobs=${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || nproc)}

mkdir -p "$prefix/src"
tarball="$prefix/src/ffmpeg-$version.tar.xz"
url=https://ffmpeg.org/releases/ffmpeg-$version.tar.xz
# (a file that isn't the one expected is fetched again)
if [ ! -f "$tarball" ] || [ "$($sum "$tarball" | cut -d' ' -f1)" != "$sha256" ]; then
  curl -fL --retry 3 --retry-all-errors -o "$tarball.part" "$url"
  got=$($sum "$tarball.part" | cut -d' ' -f1)
  if [ "$got" != "$sha256" ]; then
    echo "build-ffmpeg: $url is not the file expected (SHA-256 $got)" >&2
    rm -f "$tarball.part"
    exit 1
  fi
  mv "$tarball.part" "$tarball"
fi

for name in "$@"; do
  arch=${name#*-}
  out="$prefix/$name"
  if [ -f "$out/lib/libavcodec.a" ] && [ "$out/.stamp" -nt "${patches[0]}" ] && [ "$out/.stamp" -nt "${patches[1]}" ]; then
    echo "ffmpeg ($name): up to date"
    # (as new as this file: make and ninja, which look at both, would run it at every build)
    [ "$out/lib/libavcodec.a" -nt "$0" ] || touch "$out"/lib/*.a
    continue
  fi
  src="$prefix/src/ffmpeg-$version-$name"
  rm -rf "$src" "$out"
  mkdir -p "$src"
  # (--no-same-owner: as root in a build container, tar would keep the archive's own owners, which outside it are users
  # the builder isn't)
  tar -xf "$tarball" -C "$src" --strip-components=1 --no-same-owner
  for p in "${patches[@]}"; do patch -d "$src" -p1 --quiet < "$p"; done

  extra=()
  system=(--target-os=darwin --cc=clang)
  flags="-arch $arch -mmacosx-version-min=11.0"
  case $name in
    ios-*|iossim-*)
      if [ "${name%%-*}" = ios ]; then sdk=iphoneos; triple=$arch-apple-ios${RS_IOS_MIN:-17.0}
      else sdk=iphonesimulator; triple=$arch-apple-ios${RS_IOS_MIN:-17.0}-simulator; fi
      sysroot=$(xcrun --sdk $sdk --show-sdk-path)
      flags="-arch $arch -target $triple -isysroot $sysroot"
      extra+=(--enable-cross-compile --sysroot="$sysroot") ;;
    linux-*)
      # (no assembly: C alone, its floats as they are written, gives the same sound on either CPU)
      flags="-ffp-contract=off"
      system=(--target-os=linux --cc="${CC:-cc}")
      extra+=(--disable-asm)
      if [ "$arch" != "$(uname -m)" ]; then extra+=(--enable-cross-compile); fi ;;
    *)
      if [ "$arch" != "$(uname -m)" ]; then
        extra+=(--enable-cross-compile)
      fi ;;
  esac
  if [ "$arch" = x86_64 ]; then
    extra+=(--disable-x86asm)   # avoid a nasm dependency; Bink is cheap to decode
  fi

  (cd "$src" && ./configure \
    --prefix="$out" --arch="$arch" "${system[@]}" \
    --extra-cflags="$flags -fPIC" \
    --extra-ldflags="$flags" \
    --enable-static --disable-shared --enable-pic \
    --disable-programs --disable-doc --disable-network --disable-autodetect \
    --disable-everything --disable-avdevice --disable-avfilter \
    --disable-swscale --disable-swresample --disable-postproc \
    --enable-demuxer=bink \
    --enable-decoder=bink,bink2,binkaudio_dct,binkaudio_rdft \
    ${extra[@]+"${extra[@]}"} >/dev/null)
  make -C "$src" -j"$jobs" >/dev/null
  make -C "$src" install >/dev/null
  touch "$out/.stamp"
  echo "ffmpeg ($name): installed to $out"
done
