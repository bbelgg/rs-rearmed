#!/bin/sh
# Translate the Learn & Play PE: run gen_image_pe.py on the game image (win-x86/image/lp_image.py).
# Output: $GEN_DIR/part_*.c, table.c, imports.c, decls.h, manifest.json, build.ninja
#
# env:
#   LP_IMAGE     the game image, built by win-x86/image/lp_image.py (required)
#   GEN_DIR      output directory         (default $LP_BUILD/game/gen)
#   OBJ_DIR      object directory         (default $LP_BUILD/game/obj)
#   LP_JOBS      parallelism              (default: the cores, hw.ncpu on the Mac)
#   LP_PY        python with capstone     (default: python3 from venv or system)
#   RS_NINJA     ninja                    (default: the one next to the python, else ninja on PATH)
#   LP_WRAPPERS  wrapper table at the image base (default: IMAGE without .exe + .wrappers.tsv)
#   LP_IAT       optional: an iat_resolved.json to replace imports.c with (gen_iat_imports.py);
#                unset, imports.c comes from the image's own import directory
#   LP_CFLAGS    extra compiler flags for the generated C (the iOS build's target and SDK: ios/build_lp.sh)
#   RS_BUILD_ONLINE  0: leave out what nothing in the game reaches, 1: translate all of it (default: 0 on Linux, 1 on
#                the Mac, as the installer's: win-x86/install/lp_build.py, leaves_out)
#   RC_TARGET_DIR  the game's tables as tools/targets/targets.py gen --target win-x86 writes them; unset, this
#                script makes them beside GEN_DIR (target/)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
recomp=$root/tools/ws7/recomp

img=${LP_IMAGE:?set LP_IMAGE to the game image built by win-x86/image/lp_image.py}
gen=${GEN_DIR:-${LP_BUILD:?set LP_BUILD or GEN_DIR}/game/gen}
obj=${OBJ_DIR:-$LP_BUILD/game/obj}
jobs=${LP_JOBS:-$(if [ "$(uname -s)" = Darwin ]; then sysctl -n hw.ncpu; else getconf _NPROCESSORS_ONLN; fi)}

# Find python with capstone
if [ -n "${LP_PY:-}" ]; then
  py=$LP_PY
elif [ -x "${RS_BUILD_DIR:-$root/build}/venv/bin/python" ]; then
  py=${RS_BUILD_DIR:-$root/build}/venv/bin/python
else
  py=python3
fi

# Verify capstone is available
"$py" -c "import capstone" 2>/dev/null || {
  echo "error: capstone not found for $py"
  echo "  pip install capstone"
  exit 1
}

mkdir -p "$gen" "$obj"

# Skip file: the functions the built-in fixes define (win-x86/shims/win32_overrides.c), from the tables:
# tools/targets/names/overrides/win32.list with win-x86's addresses
tgt=${RC_TARGET_DIR:-$(dirname "$gen")/target}
[ -n "${RC_TARGET_DIR:-}" ] || "$py" -I "$root/tools/targets/targets.py" gen --target win-x86 "$tgt" >/dev/null
skip="--skip $tgt/skip/win32.skip"
case ${RS_BUILD_ONLINE:-$([ "$(uname -s)" = Darwin ] && echo 1)} in
  1) ;;
  # what nothing in the game reaches: the old online services' code (drops.map), and the code nothing refers to
  *) skip="$skip --skip $tgt/skip/online_code.skip"
     # and Crypto++, whose calls are native on Linux (win-x86/shims/win32_crypto.c); on the Mac they still run
     [ "$(uname -s)" = Darwin ] || skip="$skip --skip $tgt/skip/crypto_code.skip"
     skip="$skip --no-gaps" ;;
esac

# VMProtect import-call sites at the image's base: lp_image.py writes IMAGE.wrappers.tsv
wrap=${LP_WRAPPERS:-${img%.exe}.wrappers.tsv}
wrappers=
[ -f "$wrap" ] && wrappers="--wrappers $wrap"

echo "=== Translating $img → $gen (jobs=$jobs) ==="
# The options are the installer's (win-x86/install/lp_build.py, TRANSLATE_OPTS): -mno-outline keeps the
# machine outliner from splitting the generated code into fragments (docs/windows/details/PERFORMANCE.md). It is for
# clang on arm64, the Mac's; gcc doesn't take it, so Linux leaves it out.
opt=-O2
[ "$(uname -s)" != Darwin ] || opt="-O2 -mno-outline"
"$py" -I "$recomp/build/gen_image_pe.py" "$img" "$gen" \
  --jobs "$jobs" \
  --obj-dir "$obj" \
  --cflags="-w ${LP_CFLAGS:-}" \
  --opt="$opt" \
  --target win-x86 \
  $skip $wrappers

# The image carries its import directory, so imports.c is already the game's IAT. An
# iat_resolved.json (the earlier, wrong-module image's) replaces it only when asked for.
if [ -n "${LP_IAT:-}" ]; then
  echo "=== Generating IAT imports from $LP_IAT ==="
  "$py" -I "$here/gen_iat_imports.py" "$LP_IAT" "$gen"
fi

echo "=== Compiling libgame_rc.a ==="
ninja=${RS_NINJA:-$(dirname "$py")/ninja}
[ -n "${RS_NINJA:-}" ] || [ -x "$ninja" ] || ninja=ninja
"$ninja" -C "$gen" -j "$jobs"

echo "=== Done: $(ls "$obj"/libgame_rc.a 2>/dev/null && echo "$obj/libgame_rc.a" || echo "check build output") ==="
