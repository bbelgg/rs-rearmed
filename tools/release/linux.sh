#!/bin/bash
# The Linux edition's files of a release: an AppImage for each architecture, built in a container of Ubuntu 22.04
# (linux/install/container-build.sh) so that it runs there and on every newer system; and the source of the FFmpeg and
# the Wine in them (libRSBink.so, which plays the games' videos, and lp-crt.o, Learn & Play's C runtime), which the LGPL
# asks to be offered where they are (THIRD_PARTY_NOTICES.md). It is the same for both, and goes with the x86-64 one.
#   tools/release/linux.sh        on an x86-64 Linux PC with podman or docker; the Release workflow's Linux job runs it
#   tools/release/linux.sh aarch64    the arm64 AppImage (a beta): on arm64 Linux, or on x86-64 Linux with qemu-user
#                                 registered for arm64 (emulated, which takes much longer); the Release workflow's
#                                 aarch64 job runs it on an arm64 runner. It sets up both games; MAC_GAME=0 makes
#                                 it without the Mac game (linux/install/container-build.sh)
#   RS_LP_SEED=/path/to/seed.bin tools/release/linux.sh    the unpacker's seed, which a release's AppImage carries for
#                                 Learn & Play's setup, as the installer does (package.sh); never in git. Both
#                                 architectures take the same seed.
# Output, in OUT ($RS_RELEASE_OUT, else build/release under $RS_BUILD_DIR or the repository):
#   RS_Re-ARMed-<version>-x86_64.AppImage, or -aarch64.AppImage
#   ffmpeg-<its version>.tar.xz, ffmpeg-bink2.patch, ffmpeg-bink2-exact.patch    (x86_64)
#   wine-<its version>.tar.xz, wine-<its version>-lp.patch, and lp-crt.tar.xz, which is made of them    (x86_64)
#   linux.txt, or linux-aarch64.txt    the version, the commit, and each file's name, size and SHA-256, which
#                                 publish.sh checks it against
# Run it at the release commit: the AppImage has VERSION and the commit built in.
set -euo pipefail
source "$(dirname "$0")/lib.sh"

arch=${1:-x86_64}
machine="$(uname -s) $(uname -m)"
case $arch in
x86_64)
    [[ $machine == "Linux x86_64" ]] || rel_die "the AppImage is built on x86-64 Linux, not $machine"
    built=$rel_root/build/linux-release
    ;;
aarch64)
    # (on x86-64 the container is emulated: qemu-user, registered with binfmt_misc for arm64's programs)
    case $machine in
    "Linux aarch64") ;;
    "Linux x86_64")
        grep -qs '^enabled' /proc/sys/fs/binfmt_misc/qemu-aarch64 \
            || rel_die "no qemu-user for arm64 here (binfmt_misc's qemu-aarch64; on Fedora the package qemu-user-static)"
        ;;
    *) rel_die "the arm64 AppImage is built on Linux, not $machine" ;;
    esac
    built=$rel_root/build/linux-release-aarch64
    ;;
*) rel_die "usage: linux.sh [x86_64|aarch64]" ;;
esac
rel_no_game_run
[[ -n ${RS_LP_SEED:-} && -s $RS_LP_SEED ]] || rel_die "RS_LP_SEED does not name the seed: a release's AppImage carries it"
[[ -z ${LP_CRT:-} && ${LP_MSCRT:-} != 1 ]] || rel_die "a release has the C runtime that target.toml names: no LP_CRT, no LP_MSCRT"
version=$(rel_version)
if [[ $arch == x86_64 ]]; then
    "$rel_root/linux/install/container-build.sh"
else
    "$rel_root/linux/install/container-build.sh" "$arch"
fi
files=("$built/RS_Re-ARMed-$version-$arch.AppImage")
if [[ $arch == x86_64 ]]; then
    ffmpeg=$(sed -n 's/^version=//p' "$rel_root/shims/bink/build-ffmpeg.sh")
    files+=("$built/ffmpeg-$ffmpeg.tar.xz" "$built/ffmpeg-bink2.patch" "$built/ffmpeg-bink2-exact.patch")
    maker=$rel_root/win-x86/crt/wine
    wine=wine-$(sed -n 's/^version=//p' "$maker/build.sh")
    source=$rel_root/build/crt/$wine.tar.xz
    [[ -s $source && $(rel_sha256 "$source") == "$(sed -n 's/^sha256=//p' "$maker/build.sh")" ]] \
        || rel_die "no $source, Wine's source to go with the AppImage: win-x86/crt/wine/make.sh gets it"
    files+=("$source" "$maker/$wine-lp.patch" "$rel_root/build/crt/lp-crt.tar.xz")
fi
[[ -s $built/AppDir/usr/lib/rs-rearmed/learn-play/lp-crt.o ]] || rel_die "the AppImage has no C runtime for Learn & Play (lp-crt.o)"
for f in "${files[@]}"; do [[ -s $f ]] || rel_die "the build made no $f"; done
seed=$built/AppDir/usr/share/rs-rearmed/win-x86/unpack/seed.bin
cmp -s "$RS_LP_SEED" "$seed" || rel_die "the AppImage's seed.bin is not $RS_LP_SEED"
echo "the AppImage carries the seed (Learn & Play's setup)"
if [[ $arch == aarch64 ]]; then
    part=$built/AppDir/usr/lib/rs-rearmed/mac-game/mac-host.o
    if [[ ${MAC_GAME-1} == 1 ]]; then
        [[ -s $part ]] || rel_die "the AppImage has no part of the Mac game ($part)"
        echo "the AppImage carries the Mac game's part (its setup)"
    else
        echo "WITHOUT the Mac game (MAC_GAME=${MAC_GAME-}): this AppImage sets up Learn & Play alone"
    fi
fi

mkdir -p "$rel_out"
list=$(rel_linux_list_of "$arch")
rm -f "$rel_out"/RS_Re-ARMed-*-"$arch".AppImage{,.sig} "$rel_out/$list"
[[ $arch != x86_64 ]] || rm -f "$rel_out"/ffmpeg-*
commit=$(git -C "$rel_root" rev-parse HEAD)
[[ -z $(git -C "$rel_root" status --porcelain) ]] || commit="$commit+uncommitted"
copied=()
for f in "${files[@]}"; do
    cp "$f" "$rel_out/"
    copied+=("$rel_out/$(basename "$f")")
done
rel_linux_list_write "$version" "$commit" "$arch" "${copied[@]}"
cat "$rel_out/$list"
