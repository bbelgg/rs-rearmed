#!/bin/bash
# The Linux edition's file of a release: the AppImage, built in a container of Ubuntu 22.04
# (linux/install/container-build.sh) so that it runs there and on every newer system. (It plays the videos with the
# game's own Bink library, from the player's copy of the game: no FFmpeg in it, and no source to go beside it.)
#   tools/release/linux.sh        on an x86-64 Linux PC with podman or docker; the Release workflow's Linux job runs it
#   RS_LP_SEED=/path/to/seed.bin tools/release/linux.sh    with the unpacker's seed in the AppImage, for Learn & Play's
#                                 setup (not released on Linux yet, so not required; never in git)
# Output, in OUT ($RS_RELEASE_OUT, else build/release under $RS_BUILD_DIR or the repository):
#   RS_Re-ARMed-<version>-x86_64.AppImage
#   linux.txt     the version, the commit, and the file's name, size and SHA-256, which publish.sh checks it against
# Run it at the release commit: the AppImage has VERSION and the commit built in.
set -euo pipefail
source "$(dirname "$0")/lib.sh"

[[ "$(uname -s) $(uname -m)" == "Linux x86_64" ]] || rel_die "the AppImage is built on x86-64 Linux, not $(uname -s) $(uname -m)"
rel_no_game_run
version=$(rel_version)
built=$rel_root/build/linux-release
"$rel_root/linux/install/container-build.sh"
files=("$built/RS_Re-ARMed-$version-x86_64.AppImage")
for f in "${files[@]}"; do [[ -s $f ]] || rel_die "the build made no $f"; done
seed=$rel_root/build/linux-release/AppDir/usr/share/rs-rearmed/win-x86/unpack/seed.bin
if [[ -n ${RS_LP_SEED:-} ]]; then
    cmp -s "$RS_LP_SEED" "$seed" || rel_die "the AppImage's seed.bin is not $RS_LP_SEED"
    echo "the AppImage carries the seed (Learn & Play's setup)"
else
    [[ ! -e $seed ]] || rel_die "the AppImage carries a seed.bin that RS_LP_SEED did not name"
    echo "the AppImage carries no seed (RS_LP_SEED not set): its Learn & Play setup can't make the code image"
fi

mkdir -p "$rel_out"
# (and the FFmpeg source an older build left there, from before the videos were the game's own Bink library's)
rm -f "$rel_out"/RS_Re-ARMed-*-x86_64.AppImage "$rel_out"/ffmpeg-*.tar.xz "$rel_out/ffmpeg-bink2.patch" "$rel_out/$rel_linux_list"
commit=$(git -C "$rel_root" rev-parse HEAD)
[[ -z $(git -C "$rel_root" status --porcelain) ]] || commit="$commit+uncommitted"
{
    printf 'version %s\ncommit %s\n' "$version" "$commit"
    for f in "${files[@]}"; do
        cp "$f" "$rel_out/"
        printf 'file %s %s %s\n' "$(basename "$f")" "$(stat -c %s "$f")" "$(sha256sum "$f" | cut -d' ' -f1)"
    done
} > "$rel_out/$rel_linux_list"
cat "$rel_out/$rel_linux_list"
