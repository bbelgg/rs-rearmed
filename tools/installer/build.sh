#!/bin/bash
# Build the RS Re-ARMed Installer app bundle.
#   tools/installer/build.sh
#   RS_LP_SEED=/path/to/seed.bin tools/installer/build.sh    (a release: see win-x86/unpack/README.md)
# Output: tools/installer/RS Re-ARMed Installer.app
# The seed of the offline unpacker goes into the bundle's Resources: with it Learn & Play needs no Windows PC.
# It is never in git; without RS_LP_SEED, win-x86/unpack/seed.bin is used when it is there, else the app is built
# without one and Learn & Play falls back to a capture.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
version=$(head -1 "$repo/VERSION")
out="$here/RS Re-ARMed Installer.app"
rm -rf "$out"
mkdir -p "$out/Contents/MacOS" "$out/Contents/Resources"

# What the standalone installer checks its download against: the digest of this commit's source, by the command
# the app itself runs (sourceDigestCommand in the Swift source, read from there so there is one of it).
digest=
digest_cmd=$(sed -n 's/^let sourceDigestCommand = #"\(.*\)"#$/\1/p' "$here/RSReARMedInstaller.swift")
[[ -n $digest_cmd ]] || { echo "error: no sourceDigestCommand line in RSReARMedInstaller.swift" >&2; exit 1; }
if git -C "$repo" rev-parse --verify -q HEAD >/dev/null 2>&1; then
    tree=$(mktemp -d "${TMPDIR:-/tmp}/rs-installer-src.XXXXXX")
    git -C "$repo" archive HEAD | tar -x -C "$tree"
    digest=$(cd "$tree" && bash -c "$digest_cmd")
    rm -rf "$tree"
    [[ $digest =~ ^[0-9a-f]{64}$ ]] || { echo "error: the source digest came out as '$digest'" >&2; exit 1; }
    echo "source digest: $digest ($(git -C "$repo" rev-parse --short HEAD))"
else
    echo "without a source digest (not a git checkout): the standalone download will not be checked"
fi

# (named main.swift, as the file with the program's own lines has to be when there is more than one)
src="$out/Contents/Resources/main.swift"
cp "$here/RSReARMedInstaller.swift" "$src"
sed -i '' "1s/^/let rsVersion = \"$version\"\\nlet rsSourceDigest = \"$digest\"\\n/" "$src"

swiftc -O -o "$out/Contents/MacOS/RS Re-ARMed Installer" \
    "$src" "$here/ThirdPartyMods.swift" \
    -framework AppKit -framework UniformTypeIdentifiers \
    -target arm64-apple-macosx12.0

rm "$src"
# The third-party mods it offers, with the keys their releases are checked with.
cp "$here/mods.json" "$out/Contents/Resources/mods.json"

seed=${RS_LP_SEED:-$repo/win-x86/unpack/seed.bin}
if [[ -f $seed ]]; then
    [[ "$(gzip -dc "$seed" 2>/dev/null | head -c 8)" == LPSEED01 ]] || { echo "error: $seed is not a seed" >&2; exit 1; }
    cp "$seed" "$out/Contents/Resources/seed.bin"
    echo "with the seed: $seed"
elif [[ -n ${RS_LP_SEED:-} ]]; then
    echo "error: no seed at $RS_LP_SEED" >&2
    exit 1
else
    echo "without a seed: Learn & Play will need a capture from a Windows PC"
fi

# App icon, drawn by make-icon.swift.
iconset=$(mktemp -d "${TMPDIR:-/tmp}/rs-installer-icon.XXXXXX")/AppIcon.iconset
mkdir -p "$iconset"
swift "$here/make-icon.swift" "$iconset/icon_512x512@2x.png"
for s in 16 32 128 256 512; do
    sips -z $s $s "$iconset/icon_512x512@2x.png" --out "$iconset/icon_${s}x${s}.png" >/dev/null
    [[ $s == 512 ]] || sips -z $((s * 2)) $((s * 2)) "$iconset/icon_512x512@2x.png" \
        --out "$iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns -o "$out/Contents/Resources/AppIcon.icns" "$iconset"
rm -rf "$(dirname "$iconset")"

cat > "$out/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleExecutable</key><string>RS Re-ARMed Installer</string>
  <key>CFBundleIdentifier</key><string>io.github.bbelgg.rs-rearmed.installer</string>
  <key>CFBundleName</key><string>RS Re-ARMed Installer</string>
  <key>CFBundleDisplayName</key><string>RS Re-ARMed Installer</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$version</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>LSMinimumSystemVersion</key><string>12.0</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF

# On a drive without extended attributes (exFAT, FAT) macOS writes a "._" file next to every file it
# creates; codesign refuses a bundle that holds any. Signing writes new ones (next to the executable
# and _CodeSignature), so they go again after it: the bundle still verifies where it is, but a copy
# of it would not.
find "$out" -name '._*' -delete
codesign --force -s - "$out" || true  # the executable is already signed by the linker
find "$out" -name '._*' -delete
echo "built: $out"
