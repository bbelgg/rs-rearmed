#!/bin/sh
# The Android app without a game (android/stub): the shared app, SDL, the shared audio layer on AAudio and the network
# guard; and for the driver test the renderer's two libraries and the D3D9 layer with its test, which take the OpenGL
# headers (a Linux PC's Mesa ones: left out without them). Needs no game files.
#   android/build_stub.sh   env: build_common.sh's; RS_ANDROID_BUILD, the build root;
#   RS_ANDROID_TEST=1, a build for tests (app/rs_android_rules.h)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
b=${RS_ANDROID_BUILD:-${RS_BUILD_DIR:-$root/build}/android/stub}
mkdir -p "$b"
. "$here/build_common.sh"
o=$b/obj-$abi
mkdir -p "$o"
flags="-std=gnu11 -O2 -g -fPIC -Wall -Wextra -Wno-unused-parameter -fsigned-char -I$here/app -I$here/compat -I$sdlinc
  ${RS_ANDROID_TEST:+-DRS_ANDROID_TEST} -I$root/linux/compat -I$root/linux/darwin -I$root/shims/coreaudio -I$root/linux/src -I$root/shims/platform/include"
objs= gl=$b/gl-$abi
if [ -f /usr/include/GL/glext.h ]; then
  # (copies of the headers alone in a folder: nothing else of /usr/include is for Android)
  mkdir -p "$gl/include" && cp -R /usr/include/GL /usr/include/KHR "$gl/include/"
  make -s -C "$root/linux" CC="$CC -isystem $gl/include" OUT="$gl" "$gl/libRSOpenGL.so" "$gl/gl/system_gl_table.c" "$gl/gl/glrec_record.inc"
  (cd "$root/linux" && $CC -O2 -g -fPIC -fvisibility=hidden -w -DEGL_EGLEXT_PROTOTYPES -isystem "$gl/include" -Icompat -I"$gl/gl" -Igl \
    -I../shims/platform/include -I../shims/opengl/src -I../shims/include -shared -Wl,-soname,libRSSystemGL.so -o "$b/lib/$abi/libRSSystemGL.so" \
    gl/system_gl.c gl/picture_gl.c gl/render_gl.c gl/gles.c gl/gles_shader.c gl/gles_tex.c gl/glrec.c "$gl/gl/system_gl_table.c" -lEGL -lm -ldl
    objs=
    for f in ../win-x86/test/d3d9_test.c ../win-x86/shims/d3d9/*.c ../win-x86/shims/win32_d3d9.c ../win-x86/shims/win32_frame.c \
             ../win-x86/shims/win32_guestobj.c ../tools/ws7/recomp/runtime/rc32_mem.c \
             ../tools/ws7/recomp/runtime/rc32_image.c ../tools/ws7/recomp/runtime/rc32_teb.c ../tools/ws7/recomp/runtime/rc32_seh.c \
             lp/d3d9_ctx_egl.c; do
      main=
      case $f in */d3d9_test.c) main=-Dmain=rs_d3d9_test_main ;; esac
      $CC -std=gnu11 -O2 -g -fPIC -Wall -Wno-format-truncation $main -DRC_GUEST32 -isystem "$gl/include" -Icompat -include compat/rs_linux.h \
        -I../tools/ws7/recomp/runtime -I../win-x86/shims -I../win-x86/shims/d3d9 -I../shims/opengl/src -I../shims/platform/include \
        -c "$f" -o "$gl/$(basename "$f" .c).o"
      objs="$objs $gl/$(basename "$f" .c).o"
    done
    # a library of its own: libRSOpenGL's names are OpenGL's, and the rest of the app asks the driver itself
    $CC -shared -Wl,-soname,libdrivertest.so -Wl,--no-undefined -o "$b/lib/$abi/libdrivertest.so" $objs "$gl/shims/compat.o" -L"$gl" -lRSOpenGL -ldl -lm)
  cp "$gl/libRSOpenGL.so" "$b/lib/$abi/"
  "$ndkbin/llvm-strip" --strip-unneeded "$b/lib/$abi/libRSOpenGL.so" "$b/lib/$abi/libRSSystemGL.so" "$b/lib/$abi/libdrivertest.so"
else
  echo "no OpenGL headers in /usr/include/GL: the driver test is left out"
fi
for f in android/stub/stub_main android/stub/probe android/app/rs_android_app android/app/rs_android_log android/app/rs_android_touch android/app/rs_android_rules android/app/rs_android_pace android/app/rs_android_hud android/app/rs_android_face_sdl linux/src/sdl_keys android/app/rs_android_deploy android/compat/rs_audio_aaudio \
         linux/darwin/dw linux/darwin/dw_rune linux/darwin/dw_audio linux/darwin/dw_cf shims/coreaudio/rs_audio_input tools/ws8/netguard/netguard_linux \
         linux/compat/compat ${RS_ANDROID_MORE:-}; do
  # shellcheck disable=SC2086
  # (the shared code's Darwin names, in every file but those that answer them and the guard, which has none)
  darwin="-include $root/linux/compat/rs_linux.h"
  case $f in linux/compat/compat|linux/darwin/*|tools/ws8/netguard/netguard_linux) darwin= ;; esac
  $CC $flags $darwin -c "$root/$f.c" -o "$o/$(basename $f).o" || exit 1
  objs="$objs $o/$(basename $f).o"
done
# shellcheck disable=SC2086
$CC -shared -Wl,-soname,libmain.so -Wl,--no-undefined -o "$b/libmain-$abi.so" $objs -L"$sdllib" -lSDL3 -lEGL -lGLESv3 -laaudio -llog -landroid -ldl -lm
cp "$sdllib/libSDL3.so" "$b/lib/$abi/" && cp "$b/libmain-$abi.so" "$b/lib/$abi/libmain.so"  # (the one with its symbols kept, for a crash's addresses)
"$ndkbin/llvm-strip" --strip-unneeded "$b/lib/$abi/libSDL3.so" "$b/lib/$abi/libmain.so"
$CC -shared -fPIC -o "$b/librsprobe-$abi.so" "$here/stub/probe_mod.c" -ldl
java_more=$here/stub/java/io/github/bbelgg/rsrearmed/RsProbe.java
manifest_more='<service android:name="io.github.bbelgg.rsrearmed.RsProbe" android:process=":driver" android:exported="false" />'
# (no launcher: the icon opens the probe itself, in the app's own process)
manifest_edit='/<activity android:name="io.github.bbelgg.rsrearmed.RsLauncher"/,/<\/activity>/d
  s/ android:process=":game"//
  s|<!-- a song opened|<intent-filter><action android:name="android.intent.action.MAIN" /><category android:name="android.intent.category.LAUNCHER" /></intent-filter>&|'
step_dex
step_base "io.github.bbelgg.rsrearmed.${RS_STUB_ID:-probe}" "RS Re-ARMed probe" "$(cat "$root/VERSION")"
python3 -I "$here/pack_apk.py" "$b/base.apk" "$b/stub-$abi.apk" --dex "$b/classes.dex" --lib "$abi=$b/lib/$abi" --key "$b/../key"
