#!/bin/sh
# The Mac edition for iPhone and iPad (experimental: the game, or the stub engine with no game):the platform shell's shared C (shims/platform), libRSOpenGL, the game's
# translation, its overrides and shims and the 64-bit runtime with rc_main.c, compiled for iOS, and an iOS app
# (ios/RSReARMed.xcodeproj: ios/app, ios/mac) that links them, signed by Xcode with the developer's own team.
#
#   ios/build_mac.sh [device|simulator] [STEP...]
#
# Steps (default: gl platform shims overrides image libstdcxx game app, in order):
#   gl        libRSOpenGL, static, without its macOS-only parts (nsgl_hook.m), and the GL headers the others use
#   platform  the shell's C (rsp_engine.c and the rest, rsp_frame.c), rsp_present_metal.m, the iOS audio session, the
#             launcher's work (mac/rsp_ios_launch.c, with Learn & Play's reader of the settings, lp_settings.c)
#   shims     the game's other libraries, made for iOS: shims/game's (obj/game/librs_*.a, which the overrides call),
#             and the Steam, Cg and Bink shims (obj/shims/*.o), each one object whose only global names are its
#             library's API (ld -r), linked into the app in place of the dylibs the Mac app carries; Bink's FFmpeg
#             from shims/bink/build-ffmpeg.sh (ios-arm64, iossim-arm64)
#   overrides tools/ws7/recomp/overrides (and its mods) with RC_PLATFORM_CFLAGS for iOS: obj/ov
#   image     the game's translation: the Mac build's libgame_rc.a (RS_MAC_M4, default ${RS_BUILD_DIR:-build}/m4, as
#             tools/ws7/recomp/app/build-m4.sh makes it), its objects marked as this platform's (ios/retarget.py): the
#             generated C calls nothing but the runtime and three of libc's names, so the same arm64 code is iOS's
#   libstdcxx the GNU C++ runtime the game imports (shims/libstdcxx/gnu), which iOS doesn't have
#   game      the runtime, the target's tables, rc_main.c, the seam, the import thunks, the network guard
#             (tools/ws8/netguard) and what iOS lacks of the game's imports (mac/rc_ios_bind.c, which binds the
#             guard's names to it), as tools/ws7/recomp/app/build.sh links them on the Mac, and the app's bundle
#             (the image, RC_IMAGE): the app the next app step makes is the game's
#   stub      the runtime, the target's tables and rc_main.c with the stub engine, as tools/ws7/recomp/app/build.sh
#             --stub links them on the Mac: the app the next app step makes runs the stub engine
#   app       xcodebuild of the RSReARMed target, signed for the team (device) or not (simulator), with the app's icon
#             (tools/installer/make-icon.swift's pick)
#
# The game's steps need a checkout and a build folder without spaces in their paths (the overrides' build splits its
# flags on them, as tools/ws7/recomp/app/build-m4.sh says) and a Mac build of the game (build-m4.sh) to take the
# translation from.
#
# env:
#   RS_IOS_BUILD  build root (default ${RS_BUILD_DIR:-build}/ios/mac-<platform>)
#   RS_IOS_TEAM   the signing team (default: the account signed in to Xcode's, ios/team.sh)
#   RS_IOS_MIN    the lowest iOS version (default 17.0)
#   RS_IOS_BASIC=1  no entitlements (basic.entitlements), for the memory a free app gets; the default asks for
#                 increased-memory-limit (mac/RSReARMed.entitlements), which a free Apple account is given too
#   RS_JOBS       parallel compiles (default hw.ncpu)
#   RC_PY         a Python for tools/targets (default python3); for the game step's thunks, one with capstone
#                 (default ${RS_BUILD_DIR:-build}/venv/bin/python)
#   RC_IMAGE      the plain x86_64 image (default ${RS_BUILD_DIR:-build}/steamless/Rocksmith2014_x64_decrypted)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
runtime=$root/tools/ws7/recomp/runtime
bdir=${RS_BUILD_DIR:-$root/build}

plat=device
case ${1:-} in device|simulator) plat=$1; shift ;; esac
steps=${*:-gl platform shims overrides image libstdcxx game app}

min=${RS_IOS_MIN:-17.0}
b=${RS_IOS_BUILD:-$bdir/ios/mac-$plat}
jobs=${RS_JOBS:-$(sysctl -n hw.ncpu)}
. "$here/build_common.sh"

# compile the jobs file's lines ("OUT COMPILER... SOURCE") in parallel, then archive the objects of DIR into LIB
compile() {
  # shellcheck disable=SC2016
  xargs -P "$jobs" -L 1 sh -c 'out=$1; shift; exec "$@" -c -o "$out"' sh < "$1/jobs.txt"
  rm -f "$2"
  libtool -static -o "$2" "$1"/*.o
}

step_platform() {
  echo "===== The platform shell for $plat ====="
  o=$obj/platform
  p=$root/shims/platform
  mkdir -p "$o" && rm -f "$o"/*.o
  [ -d "$obj/gl/inc/OpenGL" ] || { echo "no GL headers: run the gl step first" >&2; exit 1; }
  inc="-I$p/include -I$p/src -I$obj/gl/inc -I$root/ios/compat"
  {
    for f in rsp_engine rsp_paths rsp_config rsp_logic rsp_renderer rsp_overlay rsp_frame; do
      echo "$o/$f.o $CC -O2 -g -Wall -Wno-unused-parameter $inc $p/src/$f.c"
    done
    echo "$o/rsp_present_metal.o $CC -O2 -g -Wall -fno-objc-arc $inc $p/src/rsp_present_metal.m"
    echo "$o/rs_hal_ios.o $CC -O2 -g -Wall -fobjc-arc $inc $root/ios/compat/rs_hal_ios.m"
    echo "$o/rsp_ios_launch.o $CC -O2 -g -Wall -I$root/win-x86/app $root/ios/mac/rsp_ios_launch.c"
    echo "$o/lp_settings.o $CC -O2 -g -Wall $root/win-x86/app/lp_settings.c"
  } > "$o/jobs.txt"
  compile "$o" "$obj/libplatform.a"
}

step_stub() {
  echo "===== The runtime and rc_main.c, with the stub engine, for $plat ====="
  o=$obj/rc
  tgt=$obj/target
  mkdir -p "$o" && rm -f "$o"/*.o
  "${RC_PY:-python3}" -I "$root/tools/targets/targets.py" gen "$tgt" >/dev/null
  ad=$root/tools/ws7/recomp/app
  rt="$CC -O2 -g -fno-strict-aliasing -ffp-contract=off -I$runtime -I$root/shims/platform/include -I$ad -I$tgt"
  {
    for f in "$runtime"/rc_*.c; do echo "$o/$(basename "$f" .c).o $rt -w $f"; done
    for f in "$runtime"/rc_*.S; do echo "$o/$(basename "$f" .S)_s.o $rt $f"; done
    echo "$o/rc_target.o $rt -w $tgt/rc_target.c"
    echo "$o/rc_main.o $rt -Wall -Wno-unused-function -DRCAPP_STUB $ad/rc_main.c"
    echo "$o/stub_main.o $rt -Wall $ad/stub_main.c"
    echo "$o/rc_ios_bind.o $rt -Wall $here/mac/rc_ios_bind.c"
    echo "$o/netguard.o $CC -O1 -g -Wall -Wextra $root/tools/ws8/netguard/netguard.c"
  } > "$o/jobs.txt"
  compile "$o" "$obj/librc.a"
  echo "-Wl,-force_load,$obj/librc.a" > "$obj/rc-libs.txt"
  rm -rf "${b:?}/bundle"
}

nospace() {
  case "$root|$b" in *[[:space:]]*)
    echo "error: the game's steps need paths without spaces: $root, $b" >&2; exit 1 ;;
  esac
}

# OUT: one object of OBJ... (objects and archives) whose global names are only the library's API (EXPORTS, a file of
# names; "": what its sources didn't hide): the dylib the Mac app carries, as part of the app
ld_r() {  # OUT EXPORTS OBJ...
  out=$1 ex=$2
  shift 2
  xcrun --sdk $sdkname ld -r -arch arm64 ${ex:+-exported_symbols_list "$ex"} "$@" -o "$out"
}

step_shims() {
  echo "===== The game's other libraries for $plat ====="
  nospace
  [ -d "$obj/gl/inc/OpenGL" ] || { echo "no GL headers: run the gl step first" >&2; exit 1; }
  g=$root/shims/game
  o=$obj/game
  mkdir -p "$o/rs_game" "$o/rs_online" "$o/rs_lua51" "$o/rs_png15" "$o/rs_jpeg8"
  rm -f "${o:?}"/*/*.o
  # (shims/game/CMakeLists.txt's flags; on iOS, Lua's os.execute is refused, as the Mac's network guard refuses it)
  {
    for f in "$g"/src/*.c "$g"/src/*.cpp; do
      case $f in
        */online_stub.cpp) continue ;;
        *.cpp) c="$CXX -std=c++17 -fno-exceptions -fno-rtti -Wno-invalid-offsetof" ;;
        *) c="$CC -std=c11" ;;
      esac
      echo "$o/rs_game/$(basename "$f").o $c -O2 -g -ffp-contract=off -Wno-deprecated-declarations -I$g/include $f"
    done
    echo "$o/rs_online/online_stub.o $CXX -std=c++17 -O2 -g -fno-exceptions -fno-rtti -I$g/include $g/src/online_stub.cpp"
    for f in "$g"/third_party/lua-5.1.4-lnum/src/*.c; do
      echo "$o/rs_lua51/$(basename "$f" .c).o $CC -std=gnu89 -O2 -g -fwrapv -ffp-contract=off -w -DLNUM_DOUBLE -DLNUM_INT64 -include $here/mac/lua_ios.h $f"
    done
    for f in "$g"/third_party/libpng-1.5.13/*.c; do
      echo "$o/rs_png15/$(basename "$f" .c).o $CC -std=c11 -O2 -g -w -include math.h $f"
    done
    for f in "$g"/third_party/jpeg-8d/*.c; do
      echo "$o/rs_jpeg8/$(basename "$f" .c).o $CC -std=c11 -O2 -g -ffp-contract=off -w $f"
    done
  } > "$o/jobs.txt"
  # shellcheck disable=SC2016
  xargs -P "$jobs" -L 1 sh -c 'out=$1; shift; exec "$@" -c -o "$out"' sh < "$o/jobs.txt"
  for l in rs_game rs_online rs_lua51 rs_png15 rs_jpeg8; do
    rm -f "$o/lib$l.a"
    libtool -static -o "$o/lib$l.a" "$o/$l"/*.o
  done

  s=$obj/shims
  mkdir -p "$s/steam" "$s/cg" "$s/bink"
  rm -f "${s:?}"/*/*.o
  {
    for f in shim interfaces; do
      echo "$s/steam/$f.o $CXX -std=c++17 -O2 -g -Wall -Wno-unused-parameter -fvisibility=hidden -fno-exceptions $root/shims/steam/src/$f.cpp"
    done
    for f in cg_shim arb_parse arb_glsl; do
      echo "$s/cg/$f.o $CXX -std=c++17 -O2 -g -fvisibility=hidden -I$obj/gl/inc $root/shims/cg/src/$f.cpp"
    done
  } > "$s/jobs.txt"
  # shellcheck disable=SC2016
  xargs -P "$jobs" -L 1 sh -c 'out=$1; shift; exec "$@" -c -o "$out"' sh < "$s/jobs.txt"
  ld_r "$s/steam.o" "" "$s"/steam/*.o
  ld_r "$s/cg.o" "$root/shims/cg/src/cg.exports" "$s"/cg/*.o

  if [ $plat = device ]; then ff=ios-arm64; else ff=iossim-arm64; fi
  fp=$bdir/ffmpeg-bink2
  RS_IOS_MIN=$min bash "$root/shims/bink/build-ffmpeg.sh" "$fp" $ff
  $CC -std=c11 -O2 -g -fvisibility=hidden -I"$fp/$ff/include" -c "$root/shims/bink/bink_shim.c" -o "$s/bink/bink_shim.o"
  ld_r "$s/bink.o" "$root/shims/bink/exports.txt" "$s/bink/bink_shim.o" "$fp/$ff/lib/libavformat.a" \
    "$fp/$ff/lib/libavcodec.a" "$fp/$ff/lib/libavutil.a"
}

step_overrides() {
  echo "===== The game's overrides for $plat ====="
  nospace
  "${RC_PY:-python3}" -I "$root/tools/targets/targets.py" gen "$obj/target" >/dev/null
  ov=$root/tools/ws7/recomp/overrides
  [ -f "$obj/game/librs_game.a" ] || { echo "no shims/game libraries: run the shims step first" >&2; exit 1; }
  (
    export RC_PLATFORM_CFLAGS="-target $triple -isysroot $sdk -I$root/ios/compat" SHIMS_BUILD=$obj/game \
      RC_TARGET_DIR=$obj/target
    sh "$ov/build.sh" "$obj/ov" && sh "$ov/mods/build.sh" "$obj/ov"
  ) > "$obj/ov.log" 2>&1 || { tail -20 "$obj/ov.log"; exit 1; }
}

step_image() {
  echo "===== The game's translation, from the Mac's, for $plat ====="
  m4=${RS_MAC_M4:-$bdir/m4}
  [ -f "$m4/obj/libgame_rc.a" ] || { echo "no $m4/obj/libgame_rc.a: build the Mac app first (build-m4.sh)" >&2; exit 1; }
  mkdir -p "$obj"
  cp -c "$m4/obj/libgame_rc.a" "$obj/libgame_rc.a" 2>/dev/null || cp "$m4/obj/libgame_rc.a" "$obj/libgame_rc.a"
  if [ $plat = device ]; then to=ios; else to=simulator; fi
  python3 -I "$here/retarget.py" "$obj/libgame_rc.a" --to $to --min "$min"
}

step_game() {
  echo "===== The runtime, rc_main.c and the import thunks of the game, for $plat ====="
  nospace
  o=$obj/rc-game
  tgt=$obj/target
  mkdir -p "$o"
  rm -f "${o:?}"/*.o
  py=${RC_PY:-$bdir/venv/bin/python}
  img=${RC_IMAGE:-$bdir/steamless/Rocksmith2014_x64_decrypted}
  [ -f "$img" ] || { echo "no image $img (RC_IMAGE)" >&2; exit 1; }
  for f in librsgnustdcxx.a libgame_rc.a shims/bink.o ov/lib/liboverrides_rt.a; do
    [ -f "$obj/$f" ] || { echo "no $obj/$f: run the libstdcxx, image, shims and overrides steps first" >&2; exit 1; }
  done
  "$py" -I "$root/tools/targets/targets.py" gen "$tgt" >/dev/null
  "$py" -I "$root/tools/ws7/recomp/thunks/gen_thunks.py" "$img" "$o/thunks.c" --report "$o/thunks.json" > "$o/thunks.log" 2>&1 ||
    { echo "thunk generation failed, see $o/thunks.log" >&2; exit 1; }
  ad=$root/tools/ws7/recomp/app
  rt="$CC -O2 -g -fno-strict-aliasing -ffp-contract=off -I$runtime -I$root/shims/platform/include -I$ad -I$tgt"
  {
    for f in "$runtime"/rc_*.c; do echo "$o/$(basename "$f" .c).o $rt -w $f"; done
    for f in "$runtime"/rc_*.S; do echo "$o/$(basename "$f" .S)_s.o $rt $f"; done
    echo "$o/rc_target.o $rt -w $tgt/rc_target.c"
    echo "$o/rc_main.o $rt -Wall -Wno-unused-function $ad/rc_main.c"
    echo "$o/seam_platform.o $rt -Wall -Wno-unused-parameter $ad/seam_platform.c"
    echo "$o/thunks.o $rt -w -DRC_ABI_TRUST $o/thunks.c"
    echo "$o/rc_ios_bind.o $rt -Wall $here/mac/rc_ios_bind.c"
    echo "$o/netguard.o $CC -O1 -g -Wall -Wextra $root/tools/ws8/netguard/netguard.c"
    # the guitar input: with the game only, as it feeds the test input (in the overrides' audio module)
    echo "$o/rs_audio_live_ios.o $CC -O2 -g -Wall -fobjc-arc -I$here/compat -I$root/shims/coreaudio $here/compat/rs_audio_live_ios.m"
  } > "$o/jobs.txt"
  compile "$o" "$obj/librc-game.a"
  # what tools/ws7/recomp/app/build-m4.sh links, in its order: the overrides (crypto_mods in place of crypto), the
  # shims/game libraries, the translation, the GNU C++ runtime; then the shims the Mac app carries as dylibs
  l=$obj/ov/lib
  libs="-Wl,-force_load,$obj/librc-game.a"
  for m in zlib lua png jpeg efd efd_qi crypto_mods online dsp audio mods hooks rt; do
    [ -f "$l/liboverrides_$m.a" ] && libs="$libs $l/liboverrides_$m.a"
  done
  libs="$libs $l/librs_game.a $l/librs_lua51.a $l/librs_png15.a $l/librs_jpeg8.a $l/librs_online.a $obj/libgame_rc.a"
  libs="$libs -Wl,-force_load,$obj/librsgnustdcxx.a $obj/shims/steam.o $obj/shims/cg.o $obj/shims/bink.o"
  echo "$libs" > "$obj/rc-libs.txt"
  # the app's bundle: the image, where rc_main.c looks for it on iOS (beside the executable)
  rm -rf "${b:?}/bundle"
  mkdir -p "$b/bundle"
  cp -c "$img" "$b/bundle/Rocksmith2014.x86_64" 2>/dev/null || cp "$img" "$b/bundle/Rocksmith2014.x86_64"
}

step_libstdcxx() {
  echo "===== The game's GNU C++ runtime for $plat ====="
  o=$obj/libstdcxx
  g=$root/shims/libstdcxx/gnu
  mkdir -p "$o" && rm -f "$o"/*.o
  {
    # (the plain std:: names it declares itself: no libc++ header may be seen, as in shims/libstdcxx/CMakeLists.txt)
    echo "$o/gnu_stdcxx.o $CXX -std=c++11 -O2 -g -Wall -nostdinc++ $g/gnu_stdcxx.cpp"
    echo "$o/gnu_throw.o $CXX -std=c++11 -O2 -g -Wall $g/gnu_throw.cpp"
  } > "$o/jobs.txt"
  compile "$o" "$obj/librsgnustdcxx.a"
}

# The libraries the app links, for the Xcode project (RSReARMed.xcconfig includes the device build's mac.xcconfig)
write_xcconfig() {
  # whole, as the Mac app links these objects: libRSOpenGL's weak "unimplemented" Metal stubs are in members the
  # linker would take first; -export_dynamic keeps what rsp_present_metal.m and the runtime find by dlsym
  [ -f "$obj/rc-libs.txt" ] || { echo "no runtime: run the game or the stub step first" >&2; exit 1; }
  libs="-Wl,-force_load,$obj/libplatform.a $(cat "$obj/rc-libs.txt") -Wl,-force_load,$obj/gl/libRSOpenGL.a"
  libs="$libs -Wl,-export_dynamic"
  team=$("$here/team.sh")
  {
    echo "// written by ios/build_mac.sh: not in the repository"
    echo "RS_IOS_LIBS = $libs"
    echo "RS_IOS_BUILD = $b"
    [ -d "$b/bundle" ] && echo "RS_IOS_BUNDLE = $b/bundle"
    echo "RS_IOS_VERSION = $(cat "$root/VERSION")"
    echo "IPHONEOS_DEPLOYMENT_TARGET = $min"
    [ "${RS_IOS_BASIC:-0}" = 1 ] && echo "RS_IOS_ENTITLEMENTS = basic.entitlements"
    if [ -n "$team" ]; then echo "DEVELOPMENT_TEAM = $team"; fi  # not &&: last in the group, set -e would end here
  } > "$b/mac.xcconfig"
}

step_app() {
  echo "===== The app ($plat) ====="
  # the icon: the project's own pick (the installer's, without its arrow), no game art; into the bundle the app copies
  mkdir -p "$b/bundle" "$b/icon-src"
  swift "$root/tools/installer/make-icon.swift" "$b/icon-src/pick.png" --pick && app_icon_from "$b/icon-src/pick.png" "$b/bundle" ||
    echo "note: no app icon: iOS shows a blank one"
  write_xcconfig
  xcode_app RSReARMed "$b/mac.xcconfig"
}

for s in $steps; do
  case $s in
    platform|gl|shims|overrides|image|libstdcxx|game|stub|app) "step_$s" ;;
    *) echo "unknown step $s" >&2; exit 2 ;;
  esac
done
