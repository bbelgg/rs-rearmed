# Shared by tools/release/*.sh. Source it.
rel_here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
rel_root=$(cd "$rel_here/../.." && pwd)
rel_out=${RS_RELEASE_OUT:-${RS_BUILD_DIR:-$rel_root/build}/release}
rel_zip_name="RS.Re-ARMed.Installer.app.zip"
rel_sig_name="$rel_zip_name.sig"
rel_linux_list="linux.txt"
# Each Linux AppImage of a release: its architecture, its list (linux.sh ARCH writes it), and the words the release
# page adds to its name ("" for none). arm64 is a beta: change its words here when it isn't.
rel_linux_arches=(x86_64 aarch64)
rel_linux_list_of() { [[ $1 == x86_64 ]] && echo "$rel_linux_list" || echo "linux-$1.txt"; }
rel_linux_label() { [[ $1 == aarch64 ]] && echo "arm64, beta" || true; }
# rel_linux_upload FILE: FILE as gh release takes it, FILE#LABEL where the page shows its name with those words
rel_linux_upload() {
    local arch label=
    for arch in "${rel_linux_arches[@]}"; do
        [[ $1 != *-$arch.AppImage ]] || label=$(rel_linux_label "$arch")
    done
    echo "$1${label:+#$(basename "$1") ($label)}"
}

rel_die() { echo "error: $*" >&2; exit 1; }

# rel_sha256 FILE: its SHA-256, by sha256sum (Linux) or shasum (macOS, and Linux with perl's); nothing when it can't
rel_sha256() {
    if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi 2>/dev/null | cut -d' ' -f1
}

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
# rel_signed FILE SIG: is SIG that key's signature of FILE? (Ed25519: sign.swift on a Mac; elsewhere OpenSSL 3, with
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

# rel_key_public KEYFILE, rel_sign KEYFILE FILE: the public half of a private key of sign.swift's, and its signature of
# FILE, on stdout: by sign.swift on a Mac, elsewhere by OpenSSL 3, from the raw key in the DER of an Ed25519 private key
# (16 bytes, then the key), in a file that goes at once.
rel_key_public() {
    if [[ $(uname -s) == Darwin ]]; then swift "$rel_here/sign.swift" public "$1"; return; fi
    rel_with_key "$1" pkey -pubout -outform DER | tail -c 32 | base64
}
rel_sign() {
    if [[ $(uname -s) == Darwin ]]; then swift "$rel_here/sign.swift" sign "$1" "$2"; return; fi
    rel_with_key "$1" pkeyutl -sign -rawin -in "$2" -inkey | base64 -w0 && echo
}
# rel_with_key KEYFILE OPENSSL-ARGUMENTS...: openssl with the key's file for the option they end with, or for -in
rel_with_key() {
    local d rc=0 raw=$1
    shift
    d=$(mktemp -d)
    { printf '\x30\x2e\x02\x01\x00\x30\x05\x06\x03\x2b\x65\x70\x04\x22\x04\x20'; tr -d ' \n\r' < "$raw" | base64 -d; } \
        > "$d/key.der" 2> /dev/null || rc=1
    if [[ $rc == 0 && $(wc -c < "$d/key.der") -eq 48 ]]; then
        [[ ${!#} == -inkey ]] && set -- "$@" "$d/key.der" -keyform DER || set -- "$@" -in "$d/key.der" -inform DER
        openssl "$@" 2> /dev/null || rc=1
    else
        rc=1
    fi
    rm -rf "$d"
    return $rc
}

# rel_linux_list_write VERSION COMMIT ARCH FILE...: OUT's list of ARCH's files, as publish.sh checks them.
rel_linux_list_write() {
    local version=$1 commit=$2 arch=$3 f sha lines
    shift 3
    lines=$(printf 'version %s\ncommit %s' "$version" "$commit")
    for f in "$@"; do
        sha=$(rel_sha256 "$f")
        [[ $sha =~ ^[0-9a-f]{64}$ ]] || rel_die "no SHA-256 of $f (neither sha256sum nor shasum read it)"
        lines+=$(printf '\nfile %s %s %s' "$(basename "$f")" "$(wc -c < "$f" | tr -d ' ')" "$sha")
    done
    printf '%s\n' "$lines" > "$rel_out/$(rel_linux_list_of "$arch")"
}

# rel_linux_files VERSION COMMIT: the Linux edition's files in OUT, as tools/release/linux.sh listed them, one list
# for each architecture (linux.txt for x86-64, linux-aarch64.txt for arm64). Sets rel_linux to those that are the
# files listed (by SHA-256), and rel_linux_wrong to a line for each thing that is not as it should be: no list,
# another version's or commit's, a file missing or changed, no AppImage of that architecture.
rel_linux_files() {
    local arch list how kind name size sha f appimage
    rel_linux=()
    rel_linux_wrong=
    for arch in "${rel_linux_arches[@]}"; do
        list="$rel_out/$(rel_linux_list_of "$arch")"
        if [[ $arch == x86_64 ]]; then
            how="tools/release/linux.sh on x86-64 Linux, or the Release workflow's Linux job"
        else
            how="tools/release/linux.sh $arch on Linux, or the Release workflow's $arch job"
        fi
        if [[ ! -s $list ]]; then
            rel_linux_wrong+="no $list ($how)"$'\n'
            continue
        fi
        [[ $(awk '$1 == "version" { print $2 }' "$list") == "$1" ]] \
            || rel_linux_wrong+="the $arch Linux files were made for another version"$'\n'
        [[ $(awk '$1 == "commit" { print $2 }' "$list") == "$2" ]] \
            || rel_linux_wrong+="the $arch Linux files were not made at HEAD with a clean tree: run linux.sh again"$'\n'
        appimage=0
        while read -r kind name size sha; do
            [[ $kind == file ]] || continue
            f="$rel_out/$name"
            if [[ -n $sha && -f $f && $(rel_sha256 "$f") == "$sha" ]]; then
                rel_linux+=("$f")
                [[ $name != *-$arch.AppImage ]] || appimage=1
            else
                rel_linux_wrong+="$name is not the file $(basename "$list") describes"$'\n'
            fi
        done < "$list"
        [[ $appimage == 1 ]] || rel_linux_wrong+="$(basename "$list") lists no $arch AppImage"$'\n'
    done
    rel_linux_wrong=${rel_linux_wrong%$'\n'}
}
