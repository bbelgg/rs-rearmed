#!/bin/sh
# What of the iOS build can be checked without a game (tools/release/scope.py's ios.compile), for the iPhone and the
# simulator each: ios/build_lp.sh's gl, shims and runtime steps; the app's source compiled; a link of all of it in
# which nothing is missing but the game's own (its translation and the DLLs'); the Mac edition's app, which runs the
# stub engine, built by ios/build_mac.sh's platform and stub steps and linked whole; what of the Mac game's app
# builds without the game (build_mac.sh's shims and overrides steps: shims/game, the Steam, Cg and Bink shims, the
# overrides); the game's GNU C++ runtime (build_mac.sh's libstdcxx step) with its ABI test and import check linked
# against it; that no native code of either app imports a name of the network guard's list (on iOS the guard covers
# the Mac game's imports only, mac/rc_ios_bind.c: what the app itself links must not reach the network); and the
# Xcode project still the one its spec (project.yml) makes. No device is needed, and nothing is
# installed. Bink's FFmpeg is built once per platform into the repository's build/ffmpeg-bink2 and kept there.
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

# The network guard's list (tools/ws8/netguard/netguard.c's interposed names, and socket), and what of FILE... imports
# one of them at link time, "FILE:MEMBER: _NAME" a line: the guard's own object (netguard.o) aside, nothing may.
guard=$(sed -n 's/^INTERPOSE(rs_netguard_[a-z0-9]*, \([a-z0-9]*\));$/\1/p' "$root/tools/ws8/netguard/netguard.c")
[ "$(echo $guard | wc -w)" -ge 12 ] || { echo "the network guard's list wasn't found in netguard.c" >&2; exit 1; }
net_imports() {
  pat=$(echo $guard socket | tr ' ' '|')
  : >"$w/nm.txt"
  for f in "$@"; do  # an input missing (a glob that matched nothing) or unreadable fails the check, never passes it
    [ -f "$f" ] || { echo "no $f to check for network imports" >&2; return 1; }
    xcrun nm -A -u "$f" >>"$w/nm.txt" || { echo "nm couldn't read $f" >&2; return 1; }
  done
  grep -Ev '(^|[:/])netguard\.o:' "$w/nm.txt" | grep -E ": _($pat)"'(\$[A-Za-z0-9_]*)?$' || true
}

for plat in simulator device; do
  if [ $plat = device ]; then sdk=iphoneos; triple=arm64-apple-ios17.0; else
    sdk=iphonesimulator; triple=arm64-apple-ios17.0-simulator; fi
  b=$w/$plat
  LP_IOS_BUILD=$b "$src/ios/build_lp.sh" $plat gl shims runtime
  o=$b/obj
  cc="xcrun --sdk $sdk clang -target $triple"
  echo "===== The app for $plat ====="
  for f in app/rs_ios_app learn-play/lp_ios; do
    $cc -fobjc-arc -fmodules -O2 -Wall -DLP_VERSION='"check"' -I"$src/ios/app" -I"$src/ios/compat" -I"$src/win-x86/app" \
      -I"$src/shims/opengl/src" -I"$src/shims/platform/include" -I"$o/gl/inc" -c "$src/ios/$f.m" -o "$b/$(basename $f).o"
  done
  echo "===== Link for $plat: only the game's own may be missing ====="
  weak=""
  [ $plat = device ] && weak="-weak_framework MetalFX"
  # shellcheck disable=SC2086
  $cc "$b/rs_ios_app.o" "$b/lp_ios.o" -Wl,-force_load,"$o/librt.a" -Wl,-force_load,"$o/win32_shims.a" "$o/steam/libsteam32.a" \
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

  # the Mac edition: with the stub engine nothing is missing at all
  m=$b/mac
  mkdir -p "$m/obj" && ln -s "$o/gl" "$m/obj/gl"  # build_common.sh's gl step, the same for both
  RS_IOS_BUILD=$m "$src/ios/build_mac.sh" $plat platform stub shims overrides
  echo "===== The Mac edition's app for $plat, linked ====="
  # (the OpenGLES module UIKit brings sees a -D, not rsp_ios.m's #define)
  $cc -fobjc-arc -fmodules -O2 -Wall -DGLES_SILENCE_DEPRECATION -I"$src/ios/app" -I"$src/ios/compat" \
    -I"$src/shims/platform/include" -I"$src/shims/platform/src" -I"$m/obj/gl/inc" -c "$src/ios/mac/rsp_ios.m" \
    -o "$m/rsp_ios.o"
  # the guitar input, which the game step links (the stub has no test input to feed)
  $cc -fobjc-arc -O2 -Wall -I"$src/ios/compat" -I"$src/shims/coreaudio" -c "$src/ios/compat/rs_audio_live_ios.m" \
    -o "$m/rs_audio_live_ios.o"
  # shellcheck disable=SC2086
  $cc "$b/rs_ios_app.o" "$m/rsp_ios.o" -Wl,-force_load,"$m/obj/libplatform.a" -Wl,-force_load,"$m/obj/librc.a" \
    -Wl,-force_load,"$m/obj/gl/libRSOpenGL.a" -Wl,-export_dynamic -lc++ -lz -framework Foundation \
    -framework CoreFoundation -framework Metal -framework QuartzCore -framework AudioToolbox -framework AVFAudio \
    -framework CoreAudio -framework ImageIO -framework UniformTypeIdentifiers -framework UIKit $weak -o "$m/app"

  # the GNU C++ runtime the game imports: the ABI test and the import check (shims/libstdcxx's ctests) link with
  # it as the app will, every name they use found in it or in iOS's libc++ (they run on the Mac and, by hand, in
  # the simulator)
  RS_IOS_BUILD=$m "$src/ios/build_mac.sh" $plat libstdcxx
  echo "===== The GNU C++ runtime's tests for $plat, linked ====="
  t=$src/shims/libstdcxx/test
  gnu="-Wl,-force_load,$m/obj/librsgnustdcxx.a -Wl,-export_dynamic -lc++"
  $cc -O2 -c "$t/interop_libcxx.cpp" -o "$m/interop.o"
  $cc -O2 -std=c++11 -nostdinc++ -c "$t/abi_test.cpp" -o "$m/abi_test.o"
  # shellcheck disable=SC2086
  $cc -nostdlib++ "$m/abi_test.o" "$m/interop.o" $gnu -o "$m/libstdcxx_abi_test"
  # shellcheck disable=SC2086
  $cc -O2 "$t/gnu_bind.c" $gnu -o "$m/libstdcxx_gnu_bind"

  echo "===== Native code for $plat: nothing imports the network guard's names but the guard ====="
  net=$(net_imports "$b/rs_ios_app.o" "$b/lp_ios.o" "$o/librt.a" "$o/win32_shims.a" "$o/steam/libsteam32.a" \
    "$o/gl/libRSOpenGL.a" "$m/rsp_ios.o" "$m/rs_audio_live_ios.o" "$m/obj/libplatform.a" "$m/obj/librc.a" "$m"/obj/game/*.a \
    "$m"/obj/shims/*.o "$m"/obj/ov/lib/*.a "$m/obj/librsgnustdcxx.a")
  [ -z "$net" ] || { echo "native code of the app reaches the network past the guard:" >&2; echo "$net" >&2; exit 1; }
  xcrun nm -A -u "$m/obj/librc.a" | grep -q 'netguard.o: _connect$' ||
    { echo "the guard isn't in the Mac edition's runtime (librc.a)" >&2; exit 1; }
done

echo "===== The Xcode project against its spec ====="
if command -v xcodegen >/dev/null 2>&1; then
  mkdir -p "$w/xg/ios"
  rsync -a --exclude RSReARMed.xcodeproj "$root/ios/" "$w/xg/ios/"
  (cd "$w/xg/ios" && xcodegen generate --spec project.yml -q)
  # XcodeGen names the xcconfigs' references afresh each time (TEMP_<uuid>), and so orders them by chance
  norm() { sed 's/TEMP_[0-9A-F-]*/TEMP/g' "$1" | sort; }
  norm "$root/ios/RSReARMed.xcodeproj/project.pbxproj" >"$w/a" && norm "$w/xg/ios/RSReARMed.xcodeproj/project.pbxproj" >"$w/b"
  diff "$w/a" "$w/b" || { echo "ios/RSReARMed.xcodeproj isn't what ios/project.yml makes: xcodegen generate --spec ios/project.yml" >&2; exit 1; }
else
  echo "skipped: no xcodegen (the project wasn't compared with ios/project.yml)"
fi
echo "===== iOS: what can be built without the game builds ====="
