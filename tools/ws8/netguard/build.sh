#!/bin/bash
# Builds the network guard into build/ws8/ (universal: x86_64 for the Rosetta
# game, arm64 for a native one):
#   libnetguard.dylib  refuses non-local connects/sends, name lookups and
#                      URL-opening shell-outs, and logs each (netguard.c)
#   netguard_test      self-test, run with --test on both architectures
#   bind_test          with --test: the iOS binding of the game's imports to the guard (ios/mac/rc_ios_bind.c),
#                      compiled for macOS, every name of the guard's list refused through it
# Usage: build.sh [--test]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../../rs-env.sh"
out="$RS_ROOT/build/ws8"
mkdir -p "$out"
clang -arch x86_64 -arch arm64 -dynamiclib -O1 -Wall -Wextra -mmacosx-version-min=11.0 \
    -o "$out/libnetguard.dylib" "$here/netguard.c"
codesign -f -s - "$out/libnetguard.dylib" 2>/dev/null
echo "built: $out/libnetguard.dylib ($(lipo -archs "$out/libnetguard.dylib"))"
if [[ ${1:-} == --test ]]; then
    clang -arch x86_64 -arch arm64 -O1 -Wall -mmacosx-version-min=11.0 \
        -o "$out/netguard_test" "$here/netguard_test.c"
    codesign -f -s - "$out/netguard_test" 2>/dev/null
    failed=0
    for arch in arm64 x86_64; do
        log=$(mktemp -t netguard)
        echo "== $arch"
        arch "-$arch" -e RS_NETGUARD_LOG="$log" -e DYLD_INSERT_LIBRARIES="$out/libnetguard.dylib" \
            "$out/netguard_test" || failed=1
        [[ $(grep -c '^ *[0-9]* B ' "$log") -eq 17 ]] || { echo "FAIL: expected 17 blocked entries in the log"; cat "$log"; failed=1; }
        rm -f "$log"
    done
    # the iOS app binds the Mac game's imports of these names to the guard: netguard.c's own list, read from it
    names=$(sed -n 's/^INTERPOSE(rs_netguard_[a-z0-9]*, \([a-z0-9]*\));$/\1/p' "$here/netguard.c")
    log=$(mktemp -t netguard)
    clang -O1 -Wall -mmacosx-version-min=11.0 -o "$out/bind_test" "$here/bind_test.c" "$here/netguard.c" \
        "$here/../../../ios/mac/rc_ios_bind.c" -framework CoreFoundation -framework CoreGraphics -framework AudioToolbox
    echo "== the iOS binding"
    # shellcheck disable=SC2086
    RS_NETGUARD_LOG="$log" "$out/bind_test" $names || failed=1
    [[ $(grep -c '^ *[0-9]* B ' "$log") -eq 12 ]] || { echo "FAIL: expected 12 blocked entries in the log"; cat "$log"; failed=1; }
    rm -f "$log"
    [[ $failed -eq 0 ]] && echo "PASS: netguard blocks and logs on arm64 and x86_64, and through the iOS binding" || { echo FAIL; exit 1; }
fi
