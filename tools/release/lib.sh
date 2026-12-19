# Shared by tools/release/*.sh. Source it.
rel_here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
rel_root=$(cd "$rel_here/../.." && pwd)
rel_out=${RS_RELEASE_OUT:-${RS_BUILD_DIR:-$rel_root/build}/release}
rel_zip_name="RS.Re-ARMed.Installer.app.zip"
rel_sig_name="$rel_zip_name.sig"
rel_linux_list="linux.txt"

rel_die() { echo "error: $*" >&2; exit 1; }

# No builds during a game run (AGENTS.md): the Mac game, Learn & Play's, the Linux edition's.
rel_no_game_run() {
    local pids
    pids=$(pgrep -x 'Rocksmith2014|rs2014_lp|rs-rearmed' | tr '\n' ' ' || true)
    [[ -z $pids ]] || rel_die "a game is running (pid ${pids% }): wait for it"
}

rel_version() { head -1 "$rel_root/VERSION"; }

# The key an installed installer checks a newer one against before it replaces itself with it: the public half
# of the maintainer's key, in the installer's source.
rel_update_public() {
    sed -n 's/^let updatePublicKey = "\(.*\)"$/\1/p' "$rel_root/tools/installer/RSReARMedInstaller.swift"
}
# rel_signed ZIP SIG: is SIG that key's signature of ZIP? (Ed25519: sign.swift on a Mac; elsewhere OpenSSL 3, with
# the raw key in the DER of an Ed25519 public key, whose 12 bytes of prefix are MCowBQYDK2VwAyEA in base64)
rel_signed() {
    if [[ $(uname -s) == Darwin ]]; then
        swift "$rel_here/sign.swift" verify "$(rel_update_public)" "$1" "$2" 2> /dev/null
        return
    fi
    local d rc=0
    d=$(mktemp -d)
    printf -- '-----BEGIN PUBLIC KEY-----\nMCowBQYDK2VwAyEA%s\n-----END PUBLIC KEY-----\n' "$(rel_update_public)" > "$d/key.pem"
    tr -d ' \n\r' < "$2" | base64 -d > "$d/sig" 2> /dev/null || rc=1
    [[ $rc == 0 ]] && openssl pkeyutl -verify -pubin -inkey "$d/key.pem" -rawin -in "$1" -sigfile "$d/sig" > /dev/null 2>&1 || rc=1
    rm -rf "$d"
    return $rc
}

# rel_linux_files VERSION COMMIT: the Linux edition's files in OUT, as tools/release/linux.sh listed them in
# linux.txt. Sets rel_linux to those that are the files listed (by SHA-256), and rel_linux_wrong to a line for each
# thing that is not as it should be: no list, another version's or commit's, a file missing or changed, no AppImage.
rel_linux_files() {
    local list="$rel_out/$rel_linux_list" kind name size sha f appimage=0
    rel_linux=()
    rel_linux_wrong=
    if [[ ! -s $list ]]; then
        rel_linux_wrong="no $list (tools/release/linux.sh on x86-64 Linux, or the Release workflow's Linux job)"
        return 0
    fi
    [[ $(awk '$1 == "version" { print $2 }' "$list") == "$1" ]] \
        || rel_linux_wrong+="the Linux files were made for another version"$'\n'
    [[ $(awk '$1 == "commit" { print $2 }' "$list") == "$2" ]] \
        || rel_linux_wrong+="the Linux files were not made at HEAD with a clean tree: run linux.sh again"$'\n'
    while read -r kind name size sha; do
        [[ $kind == file ]] || continue
        f="$rel_out/$name"
        if [[ -f $f && $(shasum -a 256 "$f" | cut -d' ' -f1) == "$sha" ]]; then
            rel_linux+=("$f")
            [[ $name != *-x86_64.AppImage ]] || appimage=1
        else
            rel_linux_wrong+="$name is not the file $rel_linux_list describes"$'\n'
        fi
    done < "$list"
    [[ $appimage == 1 ]] || rel_linux_wrong+="$rel_linux_list lists no AppImage"$'\n'
    rel_linux_wrong=${rel_linux_wrong%$'\n'}
}
