#!/bin/sh
# The packaged Linux edition built in a container of an old system (linux/install/Containerfile), so that the
# AppImage runs on that system and on everything newer:
#
#   linux/install/container-build.sh            ->  build/linux-release/RS_Re-ARMed-<version>-x86_64.AppImage
#   linux/install/container-build.sh aarch64    ->  build/linux-release-aarch64/RS_Re-ARMed-<version>-aarch64.AppImage
#                                                   (arm64, a beta: both games, each built on the player's PC)
#
# It needs podman 3.2 or newer or Docker 20.10 or newer (CONTAINER_ENGINE names another), and the network for the
# first run: the base image, its packages, SDL 3's source, Wine's (below) and, by the build itself, appimagetool, each a
# fixed release checked against its SHA-256. The source tree is the one this script is in, used as it is; the build's
# files go to build/linux-release beside the others. At the end it says which C library the result asks for.
#
# For another machine's architecture (arm64 on an x86-64 PC, or the other way round) the engine runs the container
# emulated (qemu-user, registered with binfmt_misc: on Fedora the package qemu-user-static). The first build then
# takes some hours, as it makes the container's image; once it is made, arm64's took 18.5 minutes on a 6-core x86-64
# PC (2026-12-21). The checks are told so (EMULATED=1: qemu-user has no system-call filter to check).
#
# RS_LP_SEED=FILE: the unpacker's seed for Learn & Play's setup (win-x86/unpack), which a release's AppImage carries as
# the Mac's installer does (tools/release/package.sh); never in git, and given to the container read-only, not copied
# into the tree. Without it the AppImage has none, and its Learn & Play setup says it can't make the code image.
# Learn & Play's C runtime is made first, when build/crt/lp-crt.tar.xz isn't there or isn't the one target.toml has: Wine's,
# in a container of its own (win-x86/crt/wine/make.sh), which is x86-64's. On another machine bring that file from one, as
# it is the same for both.
# LP_CRT=FILE takes another file; LP_MSCRT=1 makes an AppImage without one, whose setup gets Microsoft's.
# LP_SYSROOT=1: the AppImage also carries the sysroot for the compiler Learn & Play's setup downloads where the PC has
# none (linux/Makefile appdir); a release leaves it out until THIRD_PARTY_NOTICES.md names what it holds.
# MAC_GAME=0 (or empty; aarch64): the AppImage is made without the Mac game's part (linux/Makefile appdir), and sets up
# Learn & Play alone. The checks have the Mac game's (mac-check, with no game) either way, as make check runs them.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
engine=${CONTAINER_ENGINE:-$(command -v podman >/dev/null 2>&1 && echo podman || echo docker)}
arch=${1:-x86_64}
case $arch in
# An x86-64 container on any machine, as the edition is x86-64's (on another machine the engine emulates it)
x86_64) image=localhost/rs-rearmed-linux-build out=build/linux-release platform="--platform linux/amd64" ;;
aarch64) image=localhost/rs-rearmed-linux-build-arm64 out=build/linux-release-aarch64 platform="--platform linux/arm64" ;;
*) echo "container-build: x86_64 or aarch64, not $arch" >&2; exit 2 ;;
esac
host=$(uname -m)
[ "$host" != arm64 ] || host=aarch64  # (a Mac's name for it, whose engine's Linux is arm64)
emulated=
[ "$host" = "$arch" ] || emulated=1
"$engine" build $platform -t "$image" -f "$root/linux/install/Containerfile" "$root/linux/install"
# The files the build makes are the caller's. Where the container's root is the caller already (podman, rootless
# Docker), the tree is root's in the container and the build runs as root; where it is the real root (Docker), the
# tree is the caller's there, and the build runs as the caller.
# (label=disable: a system with SELinux lets the container read the tree without relabelling it)
owner=$("$engine" run --rm $platform --security-opt label=disable -v "$root":/src "$image" stat -c %u /src)
as_caller=
[ "$owner" = 0 ] || as_caller="--user $(id -u):$(id -g) -e HOME=/tmp"
# Learn & Play's C runtime (crt: make's LP_CRT, where it isn't build/crt/lp-crt.tar.xz, which make takes by itself)
unset crt
if [ "${LP_MSCRT:-}" = 1 ]; then
    crt=
elif [ -n "${LP_CRT:-}" ]; then
    [ -f "$LP_CRT" ] || { echo "container-build: LP_CRT is not a file: $LP_CRT" >&2; exit 1; }
    crt=/lp-crt.tar.xz
else  # (the file of an earlier checkout may be another than the one target.toml has now, which make would refuse)
    file=$root/build/crt/lp-crt.tar.xz
    want=$(sed -n 's/^lp_crt_sha256 = "\(.*\)"/\1/p' "$root/tools/targets/win-x86/target.toml")
    if [ ! -f "$file" ] || [ "$( (sha256sum "$file" || shasum -a 256 "$file") 2>/dev/null | cut -d' ' -f1)" != "$want" ]; then
        [ "$host" = x86_64 ] || { echo "container-build: no build/crt/lp-crt.tar.xz, Learn & Play's C runtime, or not the" \
            "one of tools/targets/win-x86/target.toml. Make it on an x86-64 PC (win-x86/crt/wine/make.sh) and bring it" \
            "here, or build without it (LP_MSCRT=1)" >&2; exit 1; }
        [ ! -f "$file" ] || { echo "build/crt/lp-crt.tar.xz isn't the one of target.toml: kept as lp-crt.tar.xz.before, and" \
            "made again"; mv "$file" "$file.before"; }
        CONTAINER_ENGINE=$engine "$root/win-x86/crt/wine/make.sh"
    fi
fi
# The commit built, for the package's BUILD (the container has no git).
build=$(git -C "$root" describe --always --dirty 2>/dev/null || true)
set --  # (the seed's mount and its make variable: a path with spaces in it stays one word)
if [ -n "${RS_LP_SEED:-}" ]; then
    [ -f "$RS_LP_SEED" ] || { echo "container-build: RS_LP_SEED is not a file: $RS_LP_SEED" >&2; exit 1; }
    set -- -v "$(cd "$(dirname "$RS_LP_SEED")" && pwd)/$(basename "$RS_LP_SEED"):/lp-seed.bin:ro"
fi
if [ -n "${crt:-}" ]; then
    set -- "$@" -v "$(cd "$(dirname "$LP_CRT")" && pwd)/$(basename "$LP_CRT"):$crt:ro"
fi
"$engine" run --rm $platform --security-opt label=disable $as_caller -v "$root":/src "$@" -w /src/linux "$image" \
    make OUT=../$out APP_BUILD="$build" LP_SYSROOT="${LP_SYSROOT:-}" ${RS_LP_SEED:+RS_LP_SEED=/lp-seed.bin} \
    ${crt+LP_CRT="$crt"} ${emulated:+EMULATED=1} \
    MAC_GAME="${MAC_GAME-1}" all gl check appimage
if [ -f "$root/$out/AppDir/usr/share/rs-rearmed/win-x86/unpack/seed.bin" ]; then
    echo "with the seed: Learn & Play's setup can make its code image"
else
    echo "without the seed: Learn & Play's setup can't make its code image (RS_LP_SEED)"
fi
if [ -f "$root/$out/AppDir/usr/lib/rs-rearmed/learn-play/lp-crt.o" ]; then
    echo "with its C runtime (Wine's): Learn & Play's setup gets nothing of Microsoft's"
else
    echo "without a C runtime: Learn & Play's setup gets Microsoft's"
fi
"$engine" run --rm $platform --security-opt label=disable -v "$root":/src -w /src "$image" sh -c '
    need=$(for f in '"$out"'/AppDir/usr/lib/rs-rearmed/*; do objdump -T "$f" 2>/dev/null; done | grep -o "GLIBC_[0-9.]*" | sort -uV | tail -1)
    echo "the packaged build asks for $need at most; this system has $(ldd --version | head -1 | grep -o "[0-9.]*$")"'
ls -l "$root/$out"/*.AppImage
