#!/bin/bash
# The Linux edition's files of a release: the AppImage, built in a container of Ubuntu 22.04
# (linux/install/container-build.sh) so that it runs there and on every newer system, and beside it the source of the
# FFmpeg in it, which the LGPL asks to go with it (THIRD_PARTY_NOTICES.md).
#   tools/release/linux.sh        on an x86-64 Linux PC with podman or docker; the Release workflow's Linux job runs it
# Output, in OUT ($RS_RELEASE_OUT, else build/release under $RS_BUILD_DIR or the repository):
#   RS_Re-ARMed-<version>-x86_64.AppImage, ffmpeg-<its version>.tar.xz, ffmpeg-bink2.patch
#   linux.txt     the version, the commit, and each file's name, size and SHA-256, which publish.sh checks them against
# Run it at the release commit: the AppImage has VERSION and the commit built in.
set -euo pipefail
source "$(dirname "$0")/lib.sh"

[[ "$(uname -s) $(uname -m)" == "Linux x86_64" ]] || rel_die "the AppImage is built on x86-64 Linux, not $(uname -s) $(uname -m)"
rel_no_game_run
version=$(rel_version)
built=$rel_root/build/linux-release
# (copies a build before this one left: the build puts its FFmpeg source here again)
rm -f "$built"/ffmpeg-*.tar.xz
"$rel_root/linux/install/container-build.sh"
ffmpeg=("$built"/ffmpeg-*.tar.xz)
files=("$built/RS_Re-ARMed-$version-x86_64.AppImage" "${ffmpeg[0]}" "$built/ffmpeg-bink2.patch")
for f in "${files[@]}"; do [[ -s $f ]] || rel_die "the build made no $f"; done

mkdir -p "$rel_out"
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
