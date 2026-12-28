#!/bin/bash
# The remote half of a release: the tag, the push, the release with its notes and the installer, checked.
#   tools/release/publish.sh 1.13.0          look only: every check, and what would be sent
#   tools/release/publish.sh 1.13.0 --yes    do it
# Ask the maintainer before --yes (AGENTS.md: any push, tag or release). It needs, from the steps before it:
#   the release commit at HEAD of main ("Release 1.13.0: ..."), a clean tree, VERSION saying 1.13.0
#   OUT/notes-1.13.0.md (bump.py), OUT/RS.Re-ARMed.Installer.app.zip, its .sig and OUT/package.txt (package.sh)
#   the Linux edition's AppImages and their lists, OUT/linux.txt and OUT/linux-aarch64.txt (linux.sh and
#   linux.sh aarch64)
#   their signatures, OUT/RS_Re-ARMed-<version>-<arch>.AppImage.sig (sign-linux.sh). Without one the release still
#   goes out, and that AppImage's users get its page and no Update Now; a wrong one stops it
#   gh and git acting as the account that owns the repository (origin's owner), whichever account gh has active
#   (it takes the owner's token from gh when GH_TOKEN is not set)
# With --yes, in this order, stopping at the first thing that fails:
#   1. the annotated tag v1.13.0, in UTC
#   2. push main, then the tag
#   3. a draft release with the notes, the zip, the zip's signature and the Linux files (arm64's labelled a beta on
#      the page: rel_linux_label)
#   4. all downloaded again: the zip compared with package.txt's SHA-256, the signature checked on it, the Linux
#      files compared with their lists'
#   5. the draft published as the latest release
# A stop after 2 leaves the tag pushed and no release: run it again with --resume, which skips what is done.
set -euo pipefail
source "$(dirname "$0")/lib.sh"

version=${1:-}
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || rel_die "usage: publish.sh VERSION [--yes] [--resume]"
shift
yes=0 resume=0
for a in "$@"; do
    case $a in
        --yes) yes=1 ;;
        --resume) resume=1 ;;
        *) rel_die "unknown option $a" ;;
    esac
done
tag="v$version"
notes="$rel_out/notes-$version.md"
zip="$rel_out/$rel_zip_name"
sig="$rel_out/$rel_sig_name"
g() { git -C "$rel_root" "$@"; }
bad=0
no() { echo "NO   $*"; bad=1; }
ok() { echo "ok   $*"; }

# --- checks ------------------------------------------------------------------------------------------------------
[[ $(g rev-parse --abbrev-ref HEAD) == main ]] && ok "on main" || no "not on main"
[[ -z $(g status --porcelain) ]] && ok "the tree is clean" || no "the tree has uncommitted changes"
[[ $(rel_version) == "$version" ]] && ok "VERSION is $version" || no "VERSION is $(rel_version)"
subject=$(g log -1 --format=%s)
[[ $subject == "Release $version: "* ]] && ok "HEAD is the release commit" || no "HEAD is not \"Release $version: ...\": $subject"
[[ $subject != *"("*"in a line)"* ]] || no "the release commit's subject is still the draft's"
[[ -s $notes ]] && ok "notes: $notes" || no "no notes at $notes (bump.py)"
if [[ -s $zip && -s $rel_out/package.txt ]]; then
    sha=$(awk '$1 == "sha256" { print $2 }' "$rel_out/package.txt")
    [[ -n $sha && $(rel_sha256 "$zip") == "$sha" ]] && ok "the zip is package.txt's" || no "the zip is not the one package.txt describes"
    [[ $(awk '$1 == "version" { print $2 }' "$rel_out/package.txt") == "$version" ]] || no "the zip was made for another version"
    [[ $(awk '$1 == "commit" { print $2 }' "$rel_out/package.txt") == "$(g rev-parse HEAD)" ]] && ok "the zip was made at HEAD" \
        || no "the zip was not made at HEAD with a clean tree: run package.sh again"
else
    no "no zip or package.txt in $rel_out (package.sh)"
fi
# Without it no installed installer takes this release as an update (they would send their users to the page).
if [[ -s $zip && -s $sig ]] && rel_signed "$zip" "$sig"; then
    ok "the zip is signed with the key the installer trusts"
else
    no "no signature of the zip by the installer's key at $sig (package.sh with RS_UPDATE_KEY)"
fi
# The Linux edition's files, each the one linux.sh built and listed.
rel_linux_files "$version" "$(g rev-parse HEAD)"
if [[ -z $rel_linux_wrong ]]; then
    ok "the Linux files were made at HEAD, each the one its list names (${#rel_linux[@]})"
else
    while IFS= read -r line; do no "$line"; done <<< "$rel_linux_wrong"
fi
linux_sigs=()
for f in ${rel_linux[@]+"${rel_linux[@]}"}; do
    [[ $f == *.AppImage ]] || continue
    if [[ ! -e $f.sig ]]; then
        echo "note $(basename "$f") has no signature (sign-linux.sh): those in use will offer the page, not Update Now"
    elif rel_signed "$f" "$f.sig"; then
        linux_sigs+=("$f.sig")
        ok "$(basename "$f") is signed with the key the installers trust"
    else
        no "$(basename "$f").sig is not that file's signature by the installers' key (sign-linux.sh)"
    fi
done
# The release goes out as the account that owns the repository, never as whichever account gh has active: gh
# ignores the repository's git credential, and a machine signed in to several accounts may have another one active.
# On GitHub the workflow's own token makes it (github-actions), which is the repository's too.
owner=$(g remote get-url origin | sed -nE 's#^(https://github\.com/|git@github\.com:)([^/]+)/.*#\2#p')
if [[ -z $owner ]]; then
    no "origin is not a GitHub repository: $(g remote get-url origin)"
elif [[ ${GITHUB_ACTIONS:-} == true ]]; then
    ok "on GitHub Actions: the workflow's token makes the release"
else
    if [[ -z ${GH_TOKEN:-} ]]; then
        GH_TOKEN=$(gh auth token -u "$owner" 2>/dev/null) || GH_TOKEN=""
        export GH_TOKEN
    fi
    who=$( [[ -n $GH_TOKEN ]] && gh api user --jq .login 2>/dev/null || true)
    [[ $who == "$owner" ]] && ok "gh acts as $owner, the repository's owner" \
        || no "gh would act as ${who:-nobody}, not $owner (gh auth login as $owner, or GH_TOKEN of $owner)"
    # The push: what git's credential for github.com answers here, the username only (the token is not shown).
    pusher=$(printf 'protocol=https\nhost=github.com\n\n' | GIT_TERMINAL_PROMPT=0 g credential fill 2>/dev/null \
        | sed -n 's/^username=//p' || true)
    [[ $pusher == "$owner" ]] && ok "git pushes as $owner" \
        || no "git would push as ${pusher:-nobody}, not $owner (this repository's credential.https://github.com.helper)"
fi
have_tag=0
if g rev-parse -q --verify "refs/tags/$tag" >/dev/null; then
    have_tag=1
    [[ $resume == 1 && $(g rev-parse "$tag^{commit}") == "$(g rev-parse HEAD)" ]] && ok "the tag is there, at HEAD (--resume)" \
        || no "the tag $tag exists already"
fi

# What would be pushed reads as main's history should, and gives nothing personal away (AGENTS.md).
g fetch -q origin main
range="origin/main..HEAD"
me="$(g config user.name) <$(g config user.email)>"
while IFS=$'\t' read -r h an ad cd s; do
    [[ -n $h ]] || continue
    [[ $an == "$me" ]] || no "$h is not by the repository's identity"
    [[ $ad == *+0000 && $cd == *+0000 ]] || no "$h has a date outside UTC"
done < <(g log --format='%h%x09%an <%ae>%x09%ad%x09%cd%x09%s' --date=iso "$range")
if g log -p --format='%B' "$range" | grep -v '^-' | grep -E '/Users/[a-z]{2,}|/Volumes/[A-Z][a-z]+/|@(gmail|icloud|outlook)\.' | head -5 | grep . ; then
    no "the unpushed commits name a home path, a volume or an address (above)"
else
    ok "no home paths, volumes or addresses in the unpushed commits"
fi
echo
echo "To be pushed ($(g rev-list --count "$range") commits; read that each is one piece of work):"
g log --format='  %h %s' "$range"
echo
echo "Tag $tag, release \"RS Re-ARMed $version\", $rel_zip_name ($(awk '$1 == "size" { print $2 }' "$rel_out/package.txt" 2>/dev/null) bytes)"
for arch in "${rel_linux_arches[@]}"; do
    label=$(rel_linux_label "$arch")
    awk -v label="${label:+, $label}" '$1 == "file" { print "  and " $2 " (" $3 " bytes" label ")" }' \
        "$rel_out/$(rel_linux_list_of "$arch")" 2>/dev/null || true
done

[[ $bad == 0 ]] || rel_die "not ready (the NO lines above)"
if [[ $yes == 0 ]]; then
    echo "Ready. Nothing was sent: --yes does it, after the maintainer's go-ahead."
    exit 0
fi

# --- the release ---------------------------------------------------------------------------------------------------
uploads=()
for f in "${rel_linux[@]}"; do uploads+=("$(rel_linux_upload "$f")"); done
uploads+=(${linux_sigs[@]+"${linux_sigs[@]}"})
if [[ $have_tag == 0 ]]; then
    TZ=UTC g tag -a "$tag" -m "RS Re-ARMed $version"
fi
g push origin main
g push origin "$tag"
if gh release view "$tag" >/dev/null 2>&1; then
    [[ $resume == 1 ]] || rel_die "a release for $tag exists already"
    gh release upload "$tag" "$zip" "$sig" "${uploads[@]}" --clobber
else
    gh release create "$tag" --draft --verify-tag --title "RS Re-ARMed $version" --notes-file "$notes" "$zip" "$sig" \
        "${uploads[@]}"
fi
back=$(mktemp -d "${TMPDIR:-/tmp}/rs-release.XXXXXX")
patterns=(--pattern "$rel_zip_name" --pattern "$rel_sig_name")
for f in "${rel_linux[@]}" ${linux_sigs[@]+"${linux_sigs[@]}"}; do patterns+=(--pattern "$(basename "$f")"); done
gh release download "$tag" "${patterns[@]}" --dir "$back"
got=$(rel_sha256 "$back/$rel_zip_name")
signed=0
rel_signed "$back/$rel_zip_name" "$back/$rel_sig_name" && signed=1
linux_changed=
for f in "${rel_linux[@]}"; do
    name=$(basename "$f")
    want=$(rel_sha256 "$f")
    [[ -n $want && -f $back/$name && $(rel_sha256 "$back/$name") == "$want" ]] \
        || linux_changed="$linux_changed $name"
done
for f in ${linux_sigs[@]+"${linux_sigs[@]}"}; do
    name=$(basename "$f")
    rel_signed "$back/${name%.sig}" "$back/$name" || linux_changed="$linux_changed $name"
done
rm -rf "$back"
[[ $got == "$sha" ]] || rel_die "the uploaded zip is $got, not $sha: the release stays a draft"
[[ $signed == 1 ]] || rel_die "the uploaded signature does not verify on the uploaded zip: the release stays a draft"
[[ -z $linux_changed ]] || rel_die "uploaded, these are not the files built:$linux_changed: the release stays a draft"
gh release edit "$tag" --draft=false --latest
echo "published: $(gh release view "$tag" --json url --jq .url)"
echo "sha256 $sha (confirmed by download, with its signature)"
