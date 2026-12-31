#!/bin/sh
# Build the community-mod override module for arm64.
#   usage: tools/ws7/recomp/overrides/mods/build.sh OUTDIR
# Writes OUTDIR/lib/liboverrides_mods.a (the overrides), OUTDIR/lib/liboverrides_crypto_mods.a (the crypto
# module with the DSA verify adapter renamed, to be linked INSTEAD of liboverrides_crypto.a: the mods module
# overrides the same function, sng_verify, and wraps the renamed one) and OUTDIR/mods.skip (gen_image.py --skip).
# It does not need the shims/game libraries or the game image to build. Game names: RC_TARGET_DIR, as in
# ../build.sh, as is RC_PLATFORM_CFLAGS (another platform's compiles).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
ov=$here/..
root=$(cd "$ov/../../../.." && pwd)
rt=$ov/../runtime
. "$ov/../build/optflags.sh"
out=${1:?usage: build.sh OUTDIR}
mkdir -p "$out/lib" "$out/obj/mods" "$out/obj/crypto_mods"
tgt=${RC_TARGET_DIR:-$out/target}
[ -n "${RC_TARGET_DIR:-}" ] || "${RC_PY:-python3}" -I "$root/tools/targets/targets.py" gen "$tgt"

CC="clang -arch arm64 ${RC_PLATFORM_CFLAGS:+$RC_PLATFORM_CFLAGS }-O2 -g0 -Wall -Wno-unused-function -ffp-contract=off -fno-strict-aliasing -I$ov -I$ov/src -I$here -I$rt -I$tgt $rc_lto $rc_pgo"  # RC_LTO, RC_PGO: build/optflags.sh
SH="-I$root/shims/game/include"

$CC -c "$here/mods.c" -o "$out/obj/mods/mods.o"
# what is one source for both editions (Learn & Play: win-x86/build/build_shims.sh): the switches, the log and the
# start, the frame rate fixes, the notes' timing, the guitar's delay and a third and a fourth
# player, with the game's names looked up at run time as a mod's are
$CC -c "$here/mods_shared.c" -o "$out/obj/mods/mods_shared.o"
$CC -c "$here/framerate.c" -o "$out/obj/mods/framerate.o"
$CC -c "$here/note_timing.c" -o "$out/obj/mods/note_timing.o"
$CC -c "$here/guitar_delay.c" -o "$out/obj/mods/guitar_delay.o"
$CC -c "$here/players.c" -o "$out/obj/mods/players.o"
$CC -c "$here/players_menu.c" -o "$out/obj/mods/players_menu.o"
$CC -c "$here/players_signin.c" -o "$out/obj/mods/players_signin.o"
$CC -c "$here/players_song.c" -o "$out/obj/mods/players_song.o"
$CC -c "$here/players_view.c" -o "$out/obj/mods/players_view.o"
$CC -c "$here/players_camera.c" -o "$out/obj/mods/players_camera.o"
$CC -c "$here/players_colours.c" -o "$out/obj/mods/players_colours.o"
$CC -c "$here/players_skyline.c" -o "$out/obj/mods/players_skyline.o"
$CC -c "$here/players_pause.c" -o "$out/obj/mods/players_pause.o"
$CC -c "$here/players_names.c" -o "$out/obj/mods/players_names.o"
$CC -c "$here/players_text.c" -o "$out/obj/mods/players_text.o"
$CC -c "$here/players_tones.c" -o "$out/obj/mods/players_tones.o"
$CC -c "$here/players_guitars.c" -o "$out/obj/mods/players_guitars.o"
$CC -c "$here/players_tuner.c" -o "$out/obj/mods/players_tuner.o"
$CC -c "$here/players_results.c" -o "$out/obj/mods/players_results.o"
$CC -c "$here/players_nonstop.c" -o "$out/obj/mods/players_nonstop.o"
$CC -c "$here/players_arrangement.c" -o "$out/obj/mods/players_arrangement.o"
$CC -c "$here/players_scene.c" -o "$out/obj/mods/players_scene.o"
$CC -c "$here/players_mixer.c" -o "$out/obj/mods/players_mixer.o"
$CC -c "$here/players_saved.c" -o "$out/obj/mods/players_saved.o"
# what mods are given of the game (runtime/rc_game.h, rc_highway.h, rc_notes.h, rc_play.h, rc_keys.h, rc_button.h, rc_settings.h) and the companion feed
for f in game_state song_chart chart_sng chart_edit highway highway_view highway_parts highway_colours play_speed player_info player_choice scene_draw mods_common mod_keys mod_buttons game_control mod_settings feed; do $CC -I"$root/shims/include" -c "$here/$f.c" -o "$out/obj/mods/$f.o"; done
# this edition's own, apart from the game's tables: the FFT setups the game's import thunks ask for
$CC -c "$here/fftsetup.c" -o "$out/obj/mods/fftsetup.o"
# and the quit's teardown of the two JSON tables (mods.c's num_table_free, json_key_table_free)
$CC -c "$here/quit_tables.c" -o "$out/obj/mods/quit_tables.o"
# RS Re-ARMed's options in the Adv Display Settings menu, the methods in front of the game's (their shared part reads
# a switch as the shell does: rsp_scale.h)
$CC -c "$here/menu_options.c" -o "$out/obj/mods/menu_options.o"
$CC -I"$root/shims/platform/include" -c "$here/menu_options_common.c" -o "$out/obj/mods/menu_options_common.o"
rm -f "$out/lib/liboverrides_mods.a"
ar rcs "$out/lib/liboverrides_mods.a" "$out/obj/mods/game_state.o" "$out/obj/mods/song_chart.o" "$out/obj/mods/highway.o" "$out/obj/mods/highway_view.o" "$out/obj/mods/highway_parts.o" "$out/obj/mods/highway_colours.o" "$out/obj/mods/play_speed.o" "$out/obj/mods/chart_sng.o" "$out/obj/mods/chart_edit.o" "$out/obj/mods/player_info.o" "$out/obj/mods/player_choice.o" "$out/obj/mods/scene_draw.o" "$out/obj/mods/mods_common.o" "$out/obj/mods/mod_keys.o" "$out/obj/mods/mod_buttons.o" "$out/obj/mods/game_control.o" "$out/obj/mods/mod_settings.o" "$out/obj/mods/feed.o" \
    "$out/obj/mods/mods.o" "$out/obj/mods/mods_shared.o" "$out/obj/mods/framerate.o" "$out/obj/mods/note_timing.o" \
    "$out/obj/mods/guitar_delay.o" \
    "$out/obj/mods/players.o" "$out/obj/mods/players_menu.o" "$out/obj/mods/players_signin.o" \
    "$out/obj/mods/players_song.o" "$out/obj/mods/players_view.o" "$out/obj/mods/players_tones.o" "$out/obj/mods/players_guitars.o" \
    "$out/obj/mods/players_scene.o" "$out/obj/mods/players_camera.o" "$out/obj/mods/players_mixer.o" "$out/obj/mods/players_tuner.o" \
    "$out/obj/mods/players_results.o" "$out/obj/mods/players_nonstop.o" "$out/obj/mods/players_arrangement.o" "$out/obj/mods/players_saved.o" "$out/obj/mods/players_colours.o" "$out/obj/mods/players_skyline.o" "$out/obj/mods/players_pause.o" "$out/obj/mods/players_names.o" "$out/obj/mods/players_text.o" \
    "$out/obj/mods/fftsetup.o" "$out/obj/mods/quit_tables.o" "$out/obj/mods/menu_options.o" "$out/obj/mods/menu_options_common.o"

# the crypto module with the DSA verifier renamed (the wrapper in mods.c calls it)
$CC $SH -DRC_FN_rsg_cryptopp_dsa_sha1_verify=rs_crypto_dsa_verify -c "$ov/gen/crypto.c" -o "$out/obj/crypto_mods/crypto.o"
$CC $SH -c "$ov/src/crypto_glue.c" -o "$out/obj/crypto_mods/crypto_glue.o"
rm -f "$out/lib/liboverrides_crypto_mods.a"
ar rcs "$out/lib/liboverrides_crypto_mods.a" "$out/obj/crypto_mods/crypto.o" "$out/obj/crypto_mods/crypto_glue.o"

cp "$tgt/skip/mods.skip" "$out/mods.skip"
echo "overrides/mods: $(grep -vc '^#' "$out/mods.skip") skip entries; libraries in $out/lib"
