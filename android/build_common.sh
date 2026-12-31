# What the Android builds share, sourced by them once they have set here, root and b (the build root): the SDK's and the
# NDK's tools, the native compilers for $abi, SDL 3's library and Java half, the dex and the unsigned APK of the app's
# own (its manifest, resources and Java: nothing of a game).
#
# env: ANDROID_HOME       the SDK (platforms, build-tools, platform-tools)
#      ANDROID_NDK_HOME   the NDK (r28 or later: its linker aligns libraries for 16 KB pages; tried with r30)
#      RS_ANDROID_ABI     arm64-v8a (default) or x86_64 (the emulator's)
#      RS_SDL_AAR         SDL3-<version>.aar, unpacked: SDL's release for Android (SDL3-devel-<version>-android.zip)
min=${RS_ANDROID_MIN:-30}
target=${RS_ANDROID_TARGET:-36}
abi=${RS_ANDROID_ABI:-arm64-v8a}
case $abi in arm64-v8a) triple=aarch64-linux-android ;; x86_64) triple=x86_64-linux-android ;; *) echo "no such ABI: $abi" >&2; exit 2 ;; esac
[ -d "${ANDROID_HOME:-}" ] && [ -d "${ANDROID_NDK_HOME:-}" ] || { echo "ANDROID_HOME and ANDROID_NDK_HOME: the Android SDK and NDK (android/README.md)" >&2; exit 1; }
ndkbin=$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
tools=$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)
platform=$(ls -d "$ANDROID_HOME"/platforms/android-* | sort -V | tail -1)/android.jar
CC="$ndkbin/clang --target=$triple$min"
CXX="$ndkbin/clang++ --target=$triple$min"
sdl=${RS_SDL_AAR:?the unpacked SDL 3 AAR (android/README.md)}
sdllib=$sdl/prefab/modules/SDL3-shared/libs/android.$abi
sdlinc=$sdl/prefab/modules/SDL3-Headers/include
mkdir -p "$b/lib/$abi"

# The app's Java and SDL's, to one classes.dex ($java_more: a file more, for the stub)
step_dex() {
  rm -rf "$b/classes" && mkdir -p "$b/classes"
  "$JAVA_HOME/bin/javac" -nowarn -Xlint:-options -source 11 -target 11 -classpath "$platform:$sdl/classes.jar" \
    -d "$b/classes" "$here"/app/java/io/github/bbelgg/rsrearmed/*.java ${java_more:+"$java_more"}
  # shellcheck disable=SC2046
  PATH="$JAVA_HOME/bin:$PATH" "$tools/d8" --release --min-api "$min" --lib "$platform" --output "$b" \
    $(find "$b/classes" -name '*.class') "$sdl/classes.jar"
}

# The manifest and the resources, compiled: base.apk. ID LABEL VERSION ($manifest_more: into <application>, and
# $manifest_edit: sed's, for the stub)
step_base() {
  sed -e "s/io\.github\.bbelgg\.rsrearmed\.stub/$1/g" -e "s/android:label=\"RS Re-ARMed\"/android:label=\"$2\"/" \
    -e "s/android:minSdkVersion=\"30\" android:targetSdkVersion=\"36\"/android:minSdkVersion=\"$min\" android:targetSdkVersion=\"$target\"/" \
    -e "s|</application>|${manifest_more:-}</application>|" -e "${manifest_edit:-}" "$here/app/AndroidManifest.xml" > "$b/AndroidManifest.xml"
  rm -rf "$b/res" && cp -r "$here/app/res" "$b/res"
  sed -i "s/#FFE8781E/${RS_ANDROID_ACCENT:-#FFE8781E}/" "$b/res/drawable/icon.xml" "$b/res/values/values.xml"  # (the edition's colour)
  "$tools/aapt2" compile --dir "$b/res" -o "$b/res.zip"
  "$tools/aapt2" link -o "$b/base.apk" -I "$platform" --manifest "$b/AndroidManifest.xml" --version-name "$3" \
    ${RS_ANDROID_DEBUGGABLE:+--debug-mode} "$b/res.zip"
}
