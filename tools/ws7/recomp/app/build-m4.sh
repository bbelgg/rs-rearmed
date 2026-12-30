#!/bin/sh
# Full build: the arm64 app from the recompiled image plus the native overrides.
#
#   tools/ws7/recomp/app/build-m4.sh [OUTDIR]     (default $RS_BUILD_DIR/m4)
#
# 1. builds the override libraries (tools/ws7/recomp/overrides/build.sh);
# 2. makes the skip list: every override module including `online` (offline
#    stub), `audio` (lower guitar latency, overrides/src/audio.h), `mods` (the
#    rsmacfixes and RSBypass patches) and `hooks` (hook
#    points for mods loaded at run time, no code of its own), and un-drops, to
#    a fixpoint, every dropped address that generated code still references;
#    the lists are names (tools/targets/names), resolved through the target's
#    tables into OUTDIR/target (tools/targets/targets.py gen);
# 3. builds the image with that list (tools/ws7/recomp/build/build.sh), makes the Metal shader
#    corpus from the game files (tools/metal/make-corpus.sh, OUTDIR/shaders) and links
#    OUTDIR/app/Rocksmith2014.app (tools/ws7/recomp/app/build.sh), which bundles the corpus.
# Memory order: the whole image is compiled with -DRC_MO_TSO (x86 total store
# order): with only the threaded components fenced (Wwise, Scaleform, efd)
# song loading hangs or reaches a ud2, i.e. game code relies on TSO elsewhere too.
# Optimisation (unset = the default -O2 build; see tools/ws7/recomp/build/optflags.sh):
#   RC_OPT=-O3   the generated C;  RC_O1=FILE  functions compiled alone at -O1 (gen_image.py --o1)
#   RC_LTO=thin  ThinLTO, cache OUTDIR/lto-cache, RC_LTO_JOBS link threads (default 6)
#   RC_PGO=gen   instrumented app, profiles in OUTDIR/pgo (RC_PGO_DIR);  RC_PGO=use:FILE.profdata
#   RC_JOBS=N    compile jobs (default: all cores)
# Target: RC_TARGET (default mac-x64) names the game the image is from (tools/targets/<id>).
# RS_BUILD_ONLINE=0 leaves out what nothing in the game reaches with these modules in: the old online services' code and
#   Crypto++ (drops.map: online_code, crypto_code), a tenth of the C. So far it has been built and played on Linux
#   alone (docs/mac/details/PLAN.md), so the default builds it in.
# Then: tools/play-native/install.sh OUTDIR/app/Rocksmith2014.app
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../../.." && pwd)
build=${RS_BUILD_DIR:-$root/build}
out=${1:-$build/m4}
# The build scripts pass lists of paths as space-separated strings, so their own paths can't have spaces.
case "$root|$out" in *[[:space:]]*)
  echo "error: the repository and build paths must not contain spaces: $root, $out" >&2; exit 1 ;;
esac
mkdir -p "$out"
ov=$root/tools/ws7/recomp/overrides
export RC_LTO_CACHE=${RC_LTO_CACHE:-$out/lto-cache} RC_PGO_DIR=${RC_PGO_DIR:-$out/pgo}
export RC_TARGET=${RC_TARGET:-mac-x64}
# The game folder as the install finds it (tools/rs-env.sh): Steam's library, else Steam's download
RS_GAME_DIR=${RS_GAME_DIR:-$(bash -c '. "$1" && printf %s "$RS_GAME_DIR"' _ "$root/tools/rs-env.sh")}
export RS_GAME_DIR
echo "build: ${RC_OPT:--O2}${RC_LTO:+ lto=$RC_LTO}${RC_PGO:+ pgo=$RC_PGO}${RC_O1:+ o1=$RC_O1} target=$RC_TARGET"
# The target's names and tables: rc_target_names.h, rc_target.c and the skip lists (OUTDIR/target/skip)
"${RC_PY:-${RS_BUILD_DIR:-$root/build}/venv/bin/python}" -I "$root/tools/targets/targets.py" gen "$out/target" > "$out/target.log" 2>&1 ||
  { cat "$out/target.log"; exit 1; }
export RC_TARGET_DIR=$out/target

# Progress for the installer: "progress F LABEL" lines on stdout, F the fraction of the whole build
# (the compilers' own output goes to the logs in OUTDIR).
progress() { printf 'progress %s %s\n' "$1" "$2"; }
progress 0.00 "Building the native libraries"
sh "$ov/build.sh" "$out/ov" > "$out/ov.log" 2>&1 || { tail -20 "$out/ov.log"; exit 1; }
sh "$ov/mods/build.sh" "$out/ov" > "$out/ov-mods.log" 2>&1 || { tail -20 "$out/ov-mods.log"; exit 1; }
lib=$out/ov/lib

# RC_OV_MODULES selects the override modules (default: all of them); handy for
# bisecting a regression to one module.
modules=${RC_OV_MODULES:-zlib lua png jpeg efd efd_qi crypto online dsp audio mods hooks}
: > "$out/skip.txt"
for m in $modules; do
    # (a module without one would be linked beside the translation of what it defines)
    [ -f "$RC_TARGET_DIR/skip/$m.skip" ] || { echo "no skip file for the override module $m ($RC_TARGET_DIR/skip)" >&2; exit 1; }
    grep -v '^#' "$RC_TARGET_DIR/skip/$m.skip" >> "$out/skip.txt" || true
    if [ "${RS_BUILD_ONLINE:-1}" = 0 ] && [ -f "$RC_TARGET_DIR/skip/${m}_code.skip" ]; then
      grep -v '^#' "$RC_TARGET_DIR/skip/${m}_code.skip" >> "$out/skip.txt" || true
    fi
done

export RC_GEN_DIR=$out/gen RC_OBJ_DIR=$out/obj
echo 100000000-110000000 > "$out/tso-all.txt"
export RC_TSO=$out/tso-all.txt
for it in 1 2 3 4 5 6 7 8; do
  # Translation (gen_image.py: "  N/M functions") is 5-25% of the build, compiling (ninja: "[N/M]")
  # 25-85%; only the first pass reports, later ones recompile a few TUs.
  sh "$root/tools/ws7/recomp/build/build.sh" ${RC_JOBS:+--jobs $RC_JOBS} --skip "$out/skip.txt" ${RC_O1:+--o1 "$RC_O1"} 2>&1 |
    awk -v logf="$out/build.$it.log" -v show=$((it == 1)) '
      function report(f, what) {
        p = int(f * 100)
        if (show && p != last) { last = p; printf "progress %.2f %s\n", f, what; fflush() }
      }
      { print > logf; fflush(logf) }
      /^  [0-9]+\/[0-9]+ functions/ { split($1, a, "/"); report(0.05 + 0.20 * a[1] / a[2], "Translating the game to C") }
      /^\[[0-9]+\/[0-9]+\]/ { split(substr($1, 2), a, "[/\\]]"); report(0.25 + 0.60 * a[1] / a[2], "Compiling the game code") }' || true
  nm -u -A "$RC_OBJ_DIR/libgame_rc.a" 2>/dev/null | awk '{print $NF}' | grep '^_F_' | sed 's/^_F_//' | sort -u > "$out/refs.txt"
  awk '$2 == "drop" { print $1 }' "$out/skip.txt" | sort -u | comm -12 "$out/refs.txt" - > "$out/undrop.txt"
  n=$(wc -l < "$out/undrop.txt" | tr -d ' ')
  echo "image pass $it: $n dropped addresses still referenced"
  [ "$n" = 0 ] && break
  awk 'NR==FNR { u[$1] = 1; next } !($2 == "drop" && ($1 in u))' "$out/undrop.txt" "$out/skip.txt" > "$out/skip.new"
  mv "$out/skip.new" "$out/skip.txt"
done
[ "$n" = 0 ] || { echo "skip list did not converge" >&2; exit 1; }

o=""
# crypto_mods: the crypto module without the DSA verifier, which mods wraps
o=""
for m in $modules rt; do
  case " $modules " in *" mods "*) [ "$m" = crypto ] && m=crypto_mods ;; esac
  [ -f "$lib/liboverrides_$m.a" ] && o="$o $lib/liboverrides_$m.a"
done
# The Metal backend's shader corpus, made from the game files (tools/metal/make-corpus.sh, under a
# minute): build.sh bundles it, the install's shader warm-up compiles it. RS_MSL_CORPUS_FILE: bundle
# that file instead; RS_SHADER_CORPUS=0: none (Metal then translates every shader at run time).
if [ -z "${RS_MSL_CORPUS_FILE:-}" ] && [ "${RS_SHADER_CORPUS:-1}" != 0 ]; then
  progress 0.85 "Preparing the shader corpus"
  if sh "$root/tools/metal/make-corpus.sh" "$out/shaders" > "$out/shaders.log" 2>&1; then
    export RS_MSL_CORPUS_FILE=$out/shaders/msl/rsmsl-corpus.bin
    grep '^programs:\|^scaleform:\|programs in' "$out/shaders.log" || true
  else
    echo "shader corpus: not made (not fatal: Metal translates shaders at run time); see $out/shaders.log"
    tail -3 "$out/shaders.log"
  fi
fi
progress 0.87 "Linking the app"
RC_OVERRIDES="$o $lib/librs_game.a $lib/librs_lua51.a $lib/librs_png15.a $lib/librs_jpeg8.a $lib/librs_online.a" \
  sh "$here/build.sh" "$out/app" ${RC_JOBS:+--jobs $RC_JOBS}
if [ -s "$out/app/work/undefined.txt" ]; then
  echo "link: undefined symbols, see $out/app/work/undefined.txt" >&2
  exit 1
fi
progress 0.97 "Checking the app"
# (a gen build's self-test profile goes to work/, not into OUTDIR/pgo)
LLVM_PROFILE_FILE=$out/app/work/init-only-%p%c.profraw \
  "$out/app/Rocksmith2014.app/Contents/MacOS/Rocksmith2014" --init-only 2>&1 | grep 'init-only:'
echo "app: $out/app/Rocksmith2014.app"
