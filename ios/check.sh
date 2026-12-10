#!/bin/sh
# What of the iOS build can be checked without a game (tools/release/scope.py's ios.compile), for the iPhone and the
# simulator each: ios/build_lp.sh's gl, shims and runtime steps; the app's source compiled; a link of all of it in
# which nothing is missing but the game's own (its translation and the DLLs'); and the Xcode project still the one
# its spec (project.yml) makes. No device is needed, and nothing is installed.
#
#   ios/check.sh           the builds go to a temporary folder, removed at the end
#
# Skipped (a line saying so) without Xcode's iOS SDKs; the project's comparison is skipped without XcodeGen.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)

for sdk in iphoneos iphonesimulator; do
  xcrun --sdk $sdk --show-sdk-path >/dev/null 2>&1 || { echo "skipped: no $sdk SDK (Xcode with iOS)"; exit 0; }
done

# build_lp.sh, like win-x86/build/build.sh, splits its flags on spaces, so a checkout whose path has one
# builds through a link from a folder without; quote the scripts' flags if that ever matters beyond this check.
w=$(mktemp -d "${TMPDIR:-/tmp}/rs-ios-check.XXXXXX")
trap 'rm -rf "$w"' EXIT
ln -s "$root" "$w/src"
src=$w/src

for plat in simulator device; do
  if [ $plat = device ]; then sdk=iphoneos; triple=arm64-apple-ios17.0; else
    sdk=iphonesimulator; triple=arm64-apple-ios17.0-simulator; fi
  b=$w/$plat
  LP_IOS_BUILD=$b "$src/ios/build_lp.sh" $plat gl shims runtime
  o=$b/obj
  cc="xcrun --sdk $sdk clang -target $triple"
  echo "===== The app for $plat ====="
  $cc -fobjc-arc -fmodules -O2 -Wall -DLP_VERSION='"check"' -I"$src/ios/compat" -I"$src/win-x86/app" \
    -I"$src/shims/opengl/src" -I"$src/shims/platform/include" -I"$o/gl/inc" -c "$src/ios/app/lp_ios_app.m" -o "$b/app.o"
  echo "===== Link for $plat: only the game's own may be missing ====="
  weak=""
  [ $plat = device ] && weak="-weak_framework MetalFX"
  # shellcheck disable=SC2086
  $cc "$b/app.o" -Wl,-force_load,"$o/librt.a" -Wl,-force_load,"$o/win32_shims.a" "$o/steam/libsteam32.a" \
    -Wl,-force_load,"$o/gl/libRSOpenGL.a" -lc++ -lz -framework Foundation -framework CoreFoundation -framework Metal \
    -framework QuartzCore -framework AudioToolbox -framework AVFAudio -framework CoreAudio -framework ImageIO \
    -framework UniformTypeIdentifiers -framework UIKit $weak -o "$b/app" >"$b/link.log" 2>&1 || true
  # the game's: its functions (W_<address>), its tables (rc32_*) and the DLLs' (<dll>_rc32_mod)
  missing=$(sed -n 's/^ *"\(_[A-Za-z0-9_]*\)".*/\1/p' "$b/link.log" | sort -u |
    grep -Ev '^_(W_[0-9a-f]+|rc32_(mod|imports|imports_len|table_len)|[a-z0-9_]+_rc32_mod)$' || true)
  if [ -n "$missing" ]; then
    echo "missing at link for $plat:" >&2
    echo "$missing" >&2
    exit 1
  fi
  grep -q '"_rc32_mod"' "$b/link.log" || { echo "the link for $plat didn't get as far as the game's symbols" >&2
    cat "$b/link.log" >&2; exit 1; }
done

echo "===== The Xcode project against its spec ====="
if command -v xcodegen >/dev/null 2>&1; then
  mkdir -p "$w/xg/ios"
  cp -R "$root/ios/project.yml" "$root/ios/LearnPlay.xcconfig" "$root/ios/app" "$w/xg/ios/"
  (cd "$w/xg/ios" && xcodegen generate --spec project.yml -q)
  # XcodeGen names the xcconfig's references afresh each time (TEMP_<uuid>)
  norm() { sed 's/TEMP_[0-9A-F-]*/TEMP/g' "$1"; }
  norm "$root/ios/LearnPlay.xcodeproj/project.pbxproj" >"$w/a" && norm "$w/xg/ios/LearnPlay.xcodeproj/project.pbxproj" >"$w/b"
  diff "$w/a" "$w/b" || { echo "ios/LearnPlay.xcodeproj isn't what ios/project.yml makes: xcodegen generate --spec ios/project.yml" >&2; exit 1; }
else
  echo "skipped: no xcodegen (the project wasn't compared with ios/project.yml)"
fi
echo "===== iOS: what can be built without the game builds ====="
