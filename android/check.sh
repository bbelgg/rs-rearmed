#!/bin/sh
# What of the Android app can be checked without a game, as ios/check.sh: the stub app built for a phone and for the
# emulator, the gestures' test, the package's signature and alignment, and the offline rule in the package: the only
# permissions are the ones below (INTERNET is not among them, so the kernel gives the app no internet socket), no native
# library of it but the network guard imports one of the guard's names, and no Java of ours names Android's own ways to
# the network. That a package is a release: nothing in it reads a test's switches, and without the network guard's
# filter it doesn't start (app/rs_android_rules.c, held to that by its test). That it has nothing but the app's own
# files. The launcher's settings against the project's lists. That the C of both games' libraries compiles. And
# deploy.py against the app's half of it, on this PC.
# env: build_common.sh's; the builds go to a temporary folder. RS_ANDROID_APK: this APK checked alone, as build_lp.py's
# out/learn-play.apk or build_mac.py's out/mac.apk, with the game's library beside it (files/lib) held to the same.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
[ -d "${ANDROID_HOME:-}" ] && [ -d "${ANDROID_NDK_HOME:-}" ] && [ -d "${RS_SDL_AAR:-}" ] ||
  { echo "skipped: no Android SDK, NDK or SDL package (ANDROID_HOME, ANDROID_NDK_HOME, RS_SDL_AAR)"; exit 0; }
w=$(mktemp -d "${TMPDIR:-/tmp}/rs-android-check.XXXXXX")
trap 'rm -rf "$w"' EXIT
tools=$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)
nm=$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin/llvm-nm)
guard=$(sed -n 's/^INTERPOSE(rs_netguard_[a-z0-9]*, \([a-z0-9]*\));$/\1/p' "$root/tools/ws8/netguard/netguard.c")
[ "$(echo $guard | wc -w)" -ge 12 ] || { echo "the network guard's list wasn't found in netguard.c" >&2; exit 1; }

check_apk() {
  allowed="MODIFY_AUDIO_SETTINGS RECORD_AUDIO"
  got=$("$tools/aapt2" dump permissions "$1" | sed -n "s/^uses-permission: name='android.permission.\([A-Z_]*\)'.*/\1/p" | sort | tr '\n' ' ' | sed 's/ $//')
  all=$("$tools/aapt2" dump permissions "$1" | grep -c "^uses-permission")
  [ "$got" = "$allowed" ] && [ "$all" = 2 ] || { echo "$1 asks for \"$got\" ($all in all), not \"$allowed\" alone" >&2; exit 1; }
  "$tools/zipalign" -c -P 16 4 "$1" || { echo "$1: not aligned for 16 KB pages" >&2; exit 1; }
  rm -rf "$w/x" && mkdir "$w/x" && (cd "$w/x" && unzip -q "$1")
  odd=$(cd "$w/x" && find . -type f | sed 's/^\.\///' | grep -vE '^(AndroidManifest\.xml|classes[0-9]*\.dex|resources\.arsc|res/.*\.xml|assets/(app-id|launcher\.json)|lib/[a-z0-9_-]+/lib[A-Za-z0-9_+]+\.so)$' || true)
  [ -z "$odd" ] && [ ! -f "$w/x/lib/arm64-v8a/libgame.so" ] && [ "$(wc -c < "$1")" -lt 20000000 ] || { echo "$1 has more in it than the app's own files (or is too large for them): $odd" >&2; exit 1; }
  pat=$(echo $guard socket sendmmsg | tr ' ' '|')
  # a library that links the guard has the names itself; SDL's has none (it is built with no network part)
  game=$(dirname "$1")/files/lib/libgame.so
  [ ! -f "$game" ] || cp "$game" "$w/x/lib/arm64-v8a/"
  for so in "$w"/x/lib/*/*.so; do
    bad=$("$nm" -D -u "$so" | grep -E " U ($pat)(@|$)" || true)
    [ -z "$bad" ] || { echo "$so reaches the network past the guard:" >&2; echo "$bad" >&2; exit 1; }
  done
  "$tools/aapt2" dump badging "$1" | grep -q "^ *uses-gl-es: '0x30000'" || { echo "$1 doesn't ask for OpenGL ES 3.0" >&2; exit 1; }
  ! grep -lE 'a build for tests|debug\.env' "$w"/x/lib/*/*.so || { echo "$1 is a build for tests, not a release" >&2; exit 1; }
  echo "$(basename "$1"): two permissions, aligned, the app's own files alone, no native import of the guard's names$([ ! -f "$game" ] || echo ", nor in the game's library"), a release"
}
if [ -n "${RS_ANDROID_APK:-}" ]; then check_apk "$RS_ANDROID_APK"; exit 0; fi

# Java of the app's own: nothing that fetches, or has another program fetch
if grep -nE 'java\.net\.(Socket|URL|Http|InetAddress|Datagram)|DownloadManager|WebView|HttpURL|android\.net\.http|openURL|ACTION_VIEW *,' \
  "$here"/app/java/io/github/bbelgg/rsrearmed/*.java "$here"/stub/java/io/github/bbelgg/rsrearmed/*.java; then echo "the app's Java names a way to the network" >&2; exit 1; fi
${HOST_CC:-cc} -Wall -Werror -I"$here/app" "$here/test/touch_test.c" "$here/app/rs_android_touch.c" -lm -o "$w/touch" && "$w/touch" | tail -1
"$here/test/aaudio_unit_test.sh"  # (the sound's, on a made-up AAudio)
for form in "" -DRS_ANDROID_TEST; do  # (a release's rules, and a test build's)
  # shellcheck disable=SC2086
  ${HOST_CC:-cc} -Wall -Werror $form -I"$here/app" "$here/test/rules_test.c" "$here/app/rs_android_rules.c" -o "$w/rules"
  "$w/rules" "$w" 2>/dev/null >"$w/log" || { cat "$w/log" >&2; exit 1; }
  echo "the offline rule's decisions${form:+, in a build for tests}: $(tail -1 "$w/log")"
done
# (the link's own --wrap options, so one that is missing there fails here)
# shellcheck disable=SC2046
${HOST_CC:-cc} -D_GNU_SOURCE -DRC_GUEST32 -I"$root/tools/ws7/recomp/runtime" "$here/test/watched_test.c" "$here/test/watched_game.c" \
  "$here/learn-play/lp_watched.c" $(grep -o -- '-Wl,--wrap=[A-Za-z0-9_]*' "$here/learn-play/lp-link.sh") -o "$w/watched" && "$w/watched"
# shellcheck disable=SC2046
${HOST_CC:-cc} -D_GNU_SOURCE -I"$root/tools/ws7/recomp/runtime" "$here/test/mac_watched_test.c" "$here/test/mac_watched_game.c" \
  "$here/mac/mac_watched.c" $(grep -o -- '-Wl,--wrap=[A-Za-z0-9_]*' "$here/mac/mac-link.sh") -o "$w/mac_watched" && "$w/mac_watched"
${HOST_CC:-cc} -O2 -Wall -Werror -I"$here/app" "$here/test/sha256_test.c" -o "$w/sha256"
for n in 0 55 56 63 64 65 119 120 100000; do
  head -c $n "$here/app/rs_android_app.c" > "$w/data"
  for piece in 1 63 100 65536; do
    [ "$("$w/sha256" $piece < "$w/data")" = "$(sha256sum < "$w/data" | cut -d' ' -f1)" ] || { echo "SHA-256 of $n bytes, $piece at a time: wrong" >&2; exit 1; }
  done
done && echo "sha256_test: the same as sha256sum's"
CC=${HOST_CC:-cc} SDL_INCLUDE="$RS_SDL_AAR/prefab/modules/SDL3-Headers/include" python3 "$here/test/test_deploy.py" 2>"$w/log" || { cat "$w/log" >&2; exit 1; }
echo "test_deploy: $(sed -n 's/^Ran //p' "$w/log")"
python3 "$here/test/test_pack.py" >"$w/log" 2>&1 || { cat "$w/log" >&2; exit 1; }
echo "test_pack: $(sed -n 's/^Ran //p' "$w/log")"
python3 "$here/test/test_settings.py" >"$w/log" 2>&1 || { cat "$w/log" >&2; exit 1; }
echo "test_settings: $(sed -n 's/^Ran //p' "$w/log")"
# The C of both games' libraries, without the game: what the Android port has under #ifdef in the Linux edition's
# sources
if [ -f /usr/include/GL/glext.h ] && command -v pkg-config >/dev/null; then
  for e in lp mac; do
    python3 "$here/build_$e.py" --no-game --sdl "$RS_SDL_AAR" --build "$w/$e" --jobs "${RS_ANDROID_JOBS:-4}" >"$w/log" 2>&1 || { cat "$w/log" >&2; exit 1; }
  done
  echo "both games' libraries: all of their C but the game's compiles"
else echo "both games' libraries: their C not compiled (it needs OpenGL's headers and pkg-config)"; fi
for a in arm64-v8a x86_64; do
  RS_ANDROID_ABI=$a RS_ANDROID_BUILD="$w/$a" "$here/build_stub.sh" >"$w/log" 2>&1 || { cat "$w/log" >&2; exit 1; }
  check_apk "$w/$a/stub-$a.apk"
done
# (and the check above tells the two apart)
RS_ANDROID_TEST=1 RS_ANDROID_ABI=x86_64 RS_ANDROID_BUILD="$w/test" "$here/build_stub.sh" >"$w/log" 2>&1 || { cat "$w/log" >&2; exit 1; }
if (check_apk "$w/test/stub-x86_64.apk") 2>&1 | grep -q 'is a build for tests'; then echo "a build for tests is refused as a release"
else echo "a build for tests passes for a release" >&2; exit 1; fi
if [ -x "${JAVA_HOME:-}/bin/java" ]; then
  "$JAVA_HOME/bin/java" -jar "$tools/lib/apksigner.jar" verify --min-sdk-version 30 "$w/arm64-v8a/stub-arm64-v8a.apk" && echo "the signature is Android's own checker's to its liking"
fi
echo "===== Android: what can be built without the game builds ====="
