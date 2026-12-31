#!/bin/sh
# The app's sound backend on a made-up AAudio, on this machine (aaudio_unit_test.c). AAudio's header is the NDK's
# (ANDROID_NDK_HOME), found through a folder with nothing else of Android's in it.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
[ -d "${ANDROID_NDK_HOME:-}" ] || { echo "skipped: no NDK (ANDROID_NDK_HOME)"; exit 0; }
w=$(mktemp -d "${TMPDIR:-/tmp}/rs-aaudio-test.XXXXXX")
trap 'rm -rf "$w"' EXIT
ln -s "$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/sysroot/usr/include/aaudio)" "$w/aaudio"
${HOST_CC:-cc} -std=gnu11 -g -Wall -Werror ${RS_TEST_CFLAGS:-} -D_GNU_SOURCE -D'__INTRODUCED_IN(x)=' -D'_Nonnull=' -D'_Nullable=' -D'_Null_unspecified=' \
  -I"$w" -I"$root/android/compat" -I"$root/linux/darwin" -I"$root/shims/coreaudio" -I"$root/linux/compat" \
  "$root/android/test/aaudio_unit_test.c" "$root/android/test/aaudio_fake.c" "$root/android/compat/rs_audio_aaudio.c" \
  -lm -ldl -pthread -o "$w/test"
RS_AUDIO_INPUT_FILE=/dev/null "$w/test" 2>"$w/log" || { cat "$w/log" >&2; exit 1; }
