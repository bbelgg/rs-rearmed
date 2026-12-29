#!/bin/bash
# The signature of each of a release's Linux AppImages, by the maintainer's update key, as package.sh signs the
# installer's zip: what an AppImage in use checks before it replaces itself with this one (install_update in
# linux/install/rs_install.py).
#   RS_UPDATE_KEY=/path/to/update.key tools/release/sign-linux.sh
# It needs the AppImages and their lists in OUT ($RS_RELEASE_OUT, else build/release), from linux.sh and
# linux.sh aarch64 at this commit, and signs only the AppImages the lists name. Output, in OUT:
# RS_Re-ARMed-<version>-<arch>.AppImage.sig, which publish.sh uploads. On the Mac, and in the Release workflow's signing
# job, after package.sh; the Linux jobs, which build the AppImages, never have the key.
# Without it the release is made all the same: the AppImages in use then offer its page, and no Update Now.
set -euo pipefail
source "$(dirname "$0")/lib.sh"

[[ -n ${RS_UPDATE_KEY:-} ]] || rel_die "RS_UPDATE_KEY is not set (tools/release/sign.swift)"
[[ -f $RS_UPDATE_KEY ]] || rel_die "no key at $RS_UPDATE_KEY"
public=$(rel_update_public)
[[ -n $public && $(rel_key_public "$RS_UPDATE_KEY") == "$public" ]] \
    || rel_die "RS_UPDATE_KEY is not the key the installers trust (updatePublicKey in the Mac installer's source)"
rel_linux_files "$(rel_version)" "$(git -C "$rel_root" rev-parse HEAD)"
[[ -z $rel_linux_wrong ]] || rel_die "$rel_linux_wrong"
for f in "${rel_linux[@]}"; do
    [[ $f == *.AppImage ]] || continue
    rm -f "$f.sig"
    rel_sign "$RS_UPDATE_KEY" "$f" > "$f.sig" || { rm -f "$f.sig"; rel_die "$(basename "$f") could not be signed"; }
    rel_signed "$f" "$f.sig" \
        || { rm -f "$f.sig"; rel_die "the signature just made of $(basename "$f") does not verify"; }
    echo "$f.sig"
done
