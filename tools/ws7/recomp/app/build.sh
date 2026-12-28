#!/bin/sh
# Build the arm64 Rocksmith2014.app (native platform shell + translated engine).
#
# usage: tools/ws7/recomp/app/build.sh OUTDIR [--stub] [--jobs N]
#   default  link libgame_rc.a ($RC_OBJ_DIR, build/build.sh) + generated thunks + runtime + shell + seam.
#            Symbols the library does not define are listed in OUTDIR/work/undefined.txt and
#            linked as abort stubs (rc_fail), exactly as tools/ws7/recomp/build/build.sh does.
#   --stub   no translated library: the shell runs with the platform stub hooks (a layout/link check).
# env:  RC_OBJ_DIR     libgame_rc.a directory     (default analysis/ws7/recomp/obj)
#       RC_IMAGE       plain x86_64 image         (default build/steamless/Rocksmith2014_x64_decrypted)
#       RC_THUNKS      pre-generated thunks.c     (default: generated into OUTDIR/work)
#       RC_OVERRIDES   extra .c/.o/.a linked before libgame_rc.a (native overrides; optional;
#                      default: tools/ws7/recomp/overrides/build/liboverrides.a if it exists)
#       RC_PY          python with capstone       (default $RS_BUILD_DIR/venv/bin/python, RS_BUILD_DIR default build)
#       SHIM_STEAM / SHIM_BINK / SHIM_CG   arm64 dylibs to bundle (defaults: first arm64 build found)
#       SHIM_OPENGL    libRSOpenGL.dylib (shims/opengl; default build/shims/opengl/libRSOpenGL.dylib):
#                      the app links it instead of OpenGL.framework (it re-exports the framework) and
#                      bundles it as Contents/MacOS/libRSOpenGL.dylib
#       RS_MSL_CORPUS_FILE  the Metal backend's offline shader corpus (rsmsl-corpus.bin, tools/metal/
#                      build-msl-corpus.sh; default build/metal/msl-corpus/ or build/shims/opengl/msl-corpus/
#                      if one exists): bundled as Contents/Resources/rsmsl-corpus.bin, where libRSOpenGL
#                      looks; optional (without it shaders are translated at run time)
#       RC_TARGET_DIR  the target's generated names (tools/targets/targets.py gen; default: made into
#                      OUTDIR/work/target for RC_TARGET, default mac-x64)
#       RC_UNIT_TEST=1 also build and run test/seam_test (no game needed)
#       RC_GNU_STDCXX  the game's GNU C++ runtime natively (shims/libstdcxx/gnu, the cmake target libstdcxx_gnu):
#                      1 for build/shims/libstdcxx/librsgnustdcxx.a, or that archive's path. Linked whole, so the
#                      runtime binds the game's libstdc++ names to it (rc_image.c), as on iOS, and not to
#                      /usr/lib/libstdc++.6.dylib. Unset (the released app): not linked
#       RC_LTO, RC_LTO_JOBS, RC_LTO_CACHE (default OUTDIR/lto-cache), RC_PGO, RC_PGO_DIR (default
#                      OUTDIR/pgo): see tools/ws7/recomp/build/optflags.sh (libgame_rc.a must be built with the same)
# Output: OUTDIR/Rocksmith2014.app (arm64). It must sit in the game folder (the shell uses the
#         folder holding the .app as the game root); the image is cloned into Contents/Resources.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../../.." && pwd)
out=${1:?usage: build.sh OUTDIR [--stub] [--jobs N]}
shift
stub=0
jobs=$(sysctl -n hw.ncpu)
while [ $# -gt 0 ]; do
  case $1 in
    --stub) stub=1 ;;
    --jobs) jobs=$2; shift ;;
    *) echo "unknown option $1" >&2; exit 64 ;;
  esac
  shift
done
rt=$root/tools/ws7/recomp/runtime
plat=$root/shims/platform
obj=${RC_OBJ_DIR:-$root/analysis/ws7/recomp/obj}
img=${RC_IMAGE:-$root/build/steamless/Rocksmith2014_x64_decrypted}
py=${RC_PY:-${RS_BUILD_DIR:-$root/build}/venv/bin/python}
work=$out/work
. "$root/tools/ws7/recomp/build/optflags.sh"
app=$out/Rocksmith2014.app
mkdir -p "$work" "$app/Contents/MacOS" "$app/Contents/Resources" "$app/Contents/Frameworks/Cg.framework"
tgt=${RC_TARGET_DIR:-$work/target}
[ -n "${RC_TARGET_DIR:-}" ] || "${RC_PY:-python3}" -I "$root/tools/targets/targets.py" gen "$tgt" > /dev/null

# first existing arm64 slice among the candidates; none is not an error here (set -e would end the build
# silently on the assignment): each shim says below what is missing
arm64_of() {
  for f in "$@"; do
    [ -f "$f" ] && lipo -archs "$f" 2>/dev/null | grep -qw arm64 && { echo "$f"; return; }
  done
  return 0
}
shim_steam=${SHIM_STEAM:-$(arm64_of "$root/shims/steam/build/libsteam_api.dylib" "$root/build-rosetta/shims/steam/libsteam_api.dylib")}
shim_bink=${SHIM_BINK:-$(arm64_of "$root/build/shims/bink/libBink2Macx64.dylib" "$root/build-rosetta/shims/bink/libBink2Macx64.dylib")}
shim_cg=${SHIM_CG:-$(arm64_of "$root/build/shims/cg/Cg" "$root/build-rosetta/shims/cg/Cg")}
shim_opengl=${SHIM_OPENGL:-$(arm64_of "$root/build/shims/opengl/libRSOpenGL.dylib" "$root/build-rosetta/shims/opengl/libRSOpenGL.dylib")}
# GL (game, shell, Cg) goes through libRSOpenGL: linked, not only bundled, so it is required.
[ -n "$shim_opengl" ] && [ -f "$shim_opengl" ] ||
  { echo "no arm64 libRSOpenGL.dylib (build the opengl target, or set SHIM_OPENGL)" >&2; exit 1; }

CF="-arch arm64 -O2 -g -mmacosx-version-min=11.0 -fno-strict-aliasing -ffp-contract=off -Wall -Wno-unused-parameter -Wno-unused-function -I$rt -I$plat/include -I$here $rc_pgo"
mkdir -p "$work/o"
cc_obj() {  # src [extra flags]  -> work/o/<base>.o
  src=$1; shift
  b=$(basename "$src"); b=${b%.*}
  case $src in *.S) lto= ;; *) lto=$rc_lto ;; esac
  clang $CF $lto "$@" -c "$src" -o "$work/o/$b.o"
  echo "$work/o/$b.o"
}

objs=""
for s in rsp_engine.c rsp_paths.c rsp_config.c rsp_logic.c rsp_renderer.c rsp_overlay.c rsp_overlay_text.c; do objs="$objs $(cc_obj "$plat/src/$s")"; done
rs_version=$(head -n1 "$root/VERSION")  # the window title's release, as CMake sets it
objs="$objs $(cc_obj "$plat/src/rsp_shell.m" -fno-objc-arc -Wno-deprecated-declarations -DRSP_VERSION="\"$rs_version\"")"
objs="$objs $(cc_obj "$plat/src/rsp_present_metal.m" -fno-objc-arc)"
objs="$objs $(cc_obj "$here/seam_platform.c" -I"$tgt")"
objs="$objs $(cc_obj "$tgt/rc_target.c" -w)"  # the target's name tables for the runtime (rc_hook_add_name)
for s in "$rt"/rc_*.c; do objs="$objs $(cc_obj "$s" -w)"; done
for s in "$rt"/rc_*.S; do objs="$objs $(cc_obj "$s")"; done
FW="-framework AppKit -framework CoreText $shim_opengl -framework CoreVideo -framework IOKit -framework CoreAudio -framework AudioToolbox -framework Metal -framework QuartzCore -framework Foundation -framework CoreFoundation -lobjc -lz"
exe=$app/Contents/MacOS/Rocksmith2014
# rc_main.o names the profile file of a gen build (the image TUs carry the counters only)
pgo_main=$(rc_pgo_main "$out/pgo")
LF="$(rc_lto_link "$out/lto-cache") ${pgo_main:+-fprofile-instr-generate}"

if [ $stub = 1 ]; then
  objs="$objs $(cc_obj "$here/rc_main.c" -I"$tgt" -DRCAPP_STUB $pgo_main) $(cc_obj "$here/stub_main.c")"
  clang -arch arm64 $LF $objs $FW -Wl,-undefined,error -o "$exe"
else
  [ -f "$obj/libgame_rc.a" ] || { echo "no $obj/libgame_rc.a (run tools/ws7/recomp/build/build.sh, or use --stub)" >&2; exit 1; }
  thunks=${RC_THUNKS:-$work/thunks.c}
  if [ -z "${RC_THUNKS:-}" ]; then
    "$py" -I "$root/tools/ws7/recomp/thunks/gen_thunks.py" "$img" "$thunks" --report "$work/thunks.json" > "$work/thunks.log" 2>&1 ||
      { echo "thunk generation failed, see $work/thunks.log" >&2; exit 1; }
  fi
  objs="$objs $(cc_obj "$here/rc_main.c" -I"$tgt" $pgo_main) $(cc_obj "$thunks" -w -DRC_ABI_TRUST)"
  gnu=""
  case ${RC_GNU_STDCXX:-} in
    "") ;;
    1) gnu=$root/build/shims/libstdcxx/librsgnustdcxx.a ;;
    *) gnu=$RC_GNU_STDCXX ;;
  esac
  if [ -n "$gnu" ]; then
    [ -f "$gnu" ] || { echo "RC_GNU_STDCXX: no such archive: $gnu (build the libstdcxx_gnu target, configured with RS_GNU_STDCXX on, CMake's default)" >&2; exit 1; }
    gnu="-Wl,-force_load,$gnu"
  fi
  ovr=${RC_OVERRIDES:-}
  [ -n "$ovr" ] || { [ -f "$root/tools/ws7/recomp/overrides/build/liboverrides.a" ] && ovr=$root/tools/ws7/recomp/overrides/build/liboverrides.a || true; }
  link() {  # extra objects...
    # -export_dynamic: the runtime stays exported to the mods (rc_hook.h) also when RC_LTO would internalize it
    clang -arch arm64 $LF $objs "$@" $ovr "$obj/libgame_rc.a" $gnu $FW -lc++ -Wl,-stack_size,0x10000000 -Wl,-export_dynamic -Wl,-undefined,error -o "$exe" 2> "$work/link.log"
  }
  if ! link; then
    grep -o '"_[A-Za-z0-9_$.]*"' "$work/link.log" | tr -d '"' | sed 's/^_//' | sort -u > "$work/undefined.txt"
    echo "link: $(wc -l < "$work/undefined.txt") undefined symbols (list: $work/undefined.txt); linking abort stubs"
    head -3 "$work/link.log" | cut -c1-200
    { echo '#include "rc.h"'
      while read s; do echo "void $s(rc_ctx *c) { rc_fail(\"undefined at link: $s\", 0); }"; done < "$work/undefined.txt"
    } > "$work/undef_stubs.c"
    stubo=$(cc_obj "$work/undef_stubs.c" -w)
    link "$stubo" || { echo "link failed"; tail -8 "$work/link.log"; exit 1; }
  else
    : > "$work/undefined.txt"
  fi
  # the image goes into the bundle (APFS clone: no extra space)
  cp -c "$img" "$app/Contents/Resources/Rocksmith2014.x86_64" 2>/dev/null || cp "$img" "$app/Contents/Resources/Rocksmith2014.x86_64"
fi

cp "$here/Info.plist" "$app/Contents/Info.plist"
# The localized display name (honoured only while Info.plist's display name is the bundle's file name).
mkdir -p "$app/Contents/Resources/en.lproj"
cp "$here/en.lproj/InfoPlist.strings" "$app/Contents/Resources/en.lproj/"
# the original app's icon (CFBundleIconFile RS2014.icns), so the Dock shows it
game_res="${RS_GAME_DIR:-$(bash -c '. "$1" && printf %s "$RS_GAME_DIR"' _ "$root/tools/rs-env.sh")}/Rocksmith2014.app/Contents/Resources"
[ -f "$game_res/RS2014.icns" ] && cp "$game_res/RS2014.icns" "$app/Contents/Resources/" || echo "warning: no RS2014.icns in $game_res" >&2
printf 'APPL????' > "$app/Contents/PkgInfo"
[ -n "$shim_steam" ] && cp "$shim_steam" "$app/Contents/MacOS/libsteam_api.dylib" || echo "warning: no arm64 libsteam_api.dylib" >&2
[ -n "$shim_bink" ] && cp "$shim_bink" "$app/Contents/MacOS/libBink2Macx64.dylib" || echo "warning: no arm64 libBink2Macx64.dylib" >&2
[ -n "$shim_cg" ] && cp "$shim_cg" "$app/Contents/Frameworks/Cg.framework/Cg" || echo "warning: no arm64 Cg" >&2
cp "$shim_opengl" "$app/Contents/MacOS/libRSOpenGL.dylib"
# the shader corpus is data: Contents/Resources (a non-code file in Contents/MacOS breaks the bundle's
# signature seal); libRSOpenGL finds it there as ../Resources/rsmsl-corpus.bin
rm -f "$app/Contents/MacOS/rsmsl-corpus.bin" "$app/Contents/Resources/rsmsl-corpus.bin"
if [ -n "${RS_MSL_CORPUS_FILE:-}" ]; then
  [ -f "$RS_MSL_CORPUS_FILE" ] || { echo "RS_MSL_CORPUS_FILE: no such file: $RS_MSL_CORPUS_FILE" >&2; exit 1; }
  corpus=$RS_MSL_CORPUS_FILE
elif [ "${RS_SHADER_CORPUS:-1}" != 0 ]; then
  corpus=$(for f in "$root/build/metal/msl-corpus/rsmsl-corpus.bin" "$root/build/shims/opengl/msl-corpus/rsmsl-corpus.bin"; do
    [ -f "$f" ] && { echo "$f"; break; }; done || true)
else
  corpus=
fi
if [ -n "$corpus" ]; then cp "$corpus" "$app/Contents/Resources/rsmsl-corpus.bin"
else echo "note: no rsmsl-corpus.bin (Metal translates shaders at run time); set RS_MSL_CORPUS_FILE" >&2; fi
shims="$app/Contents/MacOS/libsteam_api.dylib $app/Contents/MacOS/libBink2Macx64.dylib $app/Contents/MacOS/libRSOpenGL.dylib $app/Contents/Frameworks/Cg.framework/Cg"
# lipo -thin when a fat shim was found, so every bundled Mach-O is arm64
for f in $shims; do
  [ -f "$f" ] && [ "$(lipo -archs "$f")" != arm64 ] && lipo -thin arm64 "$f" -output "$f.thin" && mv "$f.thin" "$f"
done
for f in $shims; do [ -f "$f" ] && codesign --force -s - "$f" 2>/dev/null || true; done
# On a drive without extended attributes (exFAT, FAT) macOS writes a "._" file next to every file it
# creates, the shims signed just above included; codesign refuses a bundle that holds any. Signing
# writes new ones (next to the executable and _CodeSignature), so they go again after it: the bundle
# still verifies where it is, but a copy of it would not.
find "$app" -name '._*' -delete
codesign --force -s - "$exe"  # its errors stay visible: under set -e a failure ends the build here
find "$app" -name '._*' -delete
echo "built $app"
lipo -archs "$exe"

if [ "${RC_UNIT_TEST:-0}" = 1 ]; then sh "$here/test/build.sh" "$out/test"; fi
