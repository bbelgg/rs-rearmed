#!/bin/sh
# The Mac edition for iPhone and iPad (experimental; so far with the stub engine, no game): the platform shell's
# shared C (shims/platform), libRSOpenGL and the 64-bit runtime with rc_main.c, compiled for iOS, and an iOS app
# (ios/RSReARMed.xcodeproj: ios/app, ios/mac) that links them, signed by Xcode with the developer's own team.
#
#   ios/build_mac.sh [device|simulator] [STEP...]
#
# Steps (default: all of them, in order):
#   gl        libRSOpenGL, static, without its macOS-only parts (nsgl_hook.m), and the GL headers the others use
#   platform  the shell's C (rsp_engine.c and the rest, rsp_frame.c), rsp_present_metal.m, the iOS audio session
#   stub      the runtime (tools/ws7/recomp/runtime), the target's tables and rc_main.c with the stub engine, as
#             tools/ws7/recomp/app/build.sh --stub links them on the Mac
#   libstdcxx the GNU C++ runtime the game imports (shims/libstdcxx/gnu), which iOS doesn't have; not a default
#             step yet: obj/librsgnustdcxx.a, which the stub app doesn't link (nothing in it uses the game's C++ names)
#   app       xcodebuild of the RSReARMed target, signed for the team (device) or not (simulator)
#
# env:
#   RS_IOS_BUILD  build root (default ${RS_BUILD_DIR:-build}/ios/mac-<platform>)
#   RS_IOS_TEAM   the signing team (default: the account signed in to Xcode's, ios/team.sh)
#   RS_IOS_MIN    the lowest iOS version (default 17.0)
#   RS_IOS_BASIC=1  no entitlements (basic.entitlements), for the memory a free app gets; the default asks for
#                 increased-memory-limit (mac/RSReARMed.entitlements), which a free Apple account is given too
#   RS_JOBS       parallel compiles (default hw.ncpu)
#   RC_PY         a Python for tools/targets (default python3)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
runtime=$root/tools/ws7/recomp/runtime
bdir=${RS_BUILD_DIR:-$root/build}

plat=device
case ${1:-} in device|simulator) plat=$1; shift ;; esac
steps=${*:-gl platform stub app}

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
  } > "$o/jobs.txt"
  compile "$o" "$obj/librc.a"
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
  libs="-Wl,-force_load,$obj/libplatform.a -Wl,-force_load,$obj/librc.a -Wl,-force_load,$obj/gl/libRSOpenGL.a"
  libs="$libs -Wl,-export_dynamic"
  team=$("$here/team.sh")
  {
    echo "// written by ios/build_mac.sh: not in the repository"
    echo "RS_IOS_LIBS = $libs"
    echo "RS_IOS_BUILD = $b"
    echo "RS_IOS_VERSION = $(cat "$root/VERSION")"
    echo "IPHONEOS_DEPLOYMENT_TARGET = $min"
    [ "${RS_IOS_BASIC:-0}" = 1 ] && echo "RS_IOS_ENTITLEMENTS = basic.entitlements"
    if [ -n "$team" ]; then echo "DEVELOPMENT_TEAM = $team"; fi  # not &&: last in the group, set -e would end here
  } > "$b/mac.xcconfig"
}

step_app() {
  echo "===== The app ($plat) ====="
  write_xcconfig
  xcode_app RSReARMed "$b/mac.xcconfig"
}

for s in $steps; do
  case $s in
    platform|gl|stub|libstdcxx|app) "step_$s" ;;
    *) echo "unknown step $s" >&2; exit 2 ;;
  esac
done
