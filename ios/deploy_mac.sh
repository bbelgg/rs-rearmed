#!/bin/sh
# Put the Mac edition on an iPhone or iPad (or the iOS simulator): the app ios/build_mac.sh built, then the game files,
# the saves and the settings from the Mac app's folder into the app's Documents folder, which the app takes for that
# folder (RS_NATIVE_HOME: game/, steam/, settings.env, options.env, guitar-input.ini; the logs are written to logs/
# there). The app's checks (RS_IOS_ARGS=--init-only or --bind-only) need no game files, and end the app with their
# answer.
#
#   ios/deploy_mac.sh [device|simulator] [STEP...]
#
# Steps (default: install files):
#   install   the app (the device: by USB or the network, unlocked and in Developer Mode)
#   files     the game files (the Mac's copy, without the Mac's app and what the launcher makes) and the settings; on a
#             device only what changed is copied again (7 GB the first time), without dlc/, the songs (they reach the
#             app through the Files app or its song folder, and a deploy leaves those alone); the simulator gets a
#             link to the Mac's copy, whose Rocksmith.ini it then shares. The saves (steam/: the profiles) only when the
#             app has none: the device's are its own from then on, never copied over, and never with a crd file
#             (stored credentials)
#   pull      the device's saves back to this Mac, into a dated folder beside the Mac's (steam.device-<date>), never
#             over the Mac's
#   launch    start the app, its output here (Control-C stops watching, not the app)
#   log       the last run's log from the device (logs/last-run.log), to build/ios/last-run-mac-<platform>.log
#
# env:
#   RS_NATIVE_HOME the Mac app's folder (default ~/Library/Application Support/RS Re-ARMed)
#   RS_IOS_DEVICE  the device (a name, UDID or ECID; default the one devicectl lists first)
#   RS_IOS_DLC=1   the Mac's dlc/ folder too (the songs); refused when it doesn't fit in the build folder (when the
#                  game is on another volume); the device's free space isn't known here: it says the size and waits 5 s
#   RS_IOS_ARGS    the app's arguments at launch: --init-only (the image loaded, its imports bound, its initializers
#                  run) or --bind-only (loaded and bound), each with the unresolved imports in the output
#   RS_IOS_BUILD, RS_IOS_TEAM   as ios/build_mac.sh's
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
bdir=${RS_BUILD_DIR:-$root/build}
plat=device
case ${1:-} in device|simulator) plat=$1; shift ;; esac
steps=${*:-install files}
b=${RS_IOS_BUILD:-$bdir/ios/mac-$plat}
sdkname=iphoneos
[ $plat = simulator ] && sdkname=iphonesimulator
app=$(ls -d "$b"/xcode/Build/Products/Release-$sdkname/*.app 2>/dev/null | head -1 || true)
team=$("$here/team.sh")
bundle=io.github.bbelgg.rs-rearmed.ios.$team
[ -n "$app" ] && bundle=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$app/Info.plist")
want_device=${RS_IOS_DEVICE:-}
home=${RS_NATIVE_HOME:-$HOME/Library/Application Support/RS Re-ARMed}
saves=steam
dlc_var=RS_IOS_DLC dlc=${RS_IOS_DLC:-0}
log_out=$bdir/ios/last-run-mac-$plat.log
. "$here/deploy_common.sh"

# The game files without the Mac's app (the app carries the game) and the backups of it an install leaves beside it
# (Rocksmith2014.app.*, Rocksmith2014.orig), what it writes for itself (Tmp, Profile_AutoBackups), the title logo's
# link and the ini (the launcher's work in the app makes both: a device's Rocksmith.ini is its own), and the Mac's
# mods. Update/ goes: the copy's menu overlay is there (patcharchives.psarc: ENUMERATE, Direct Connect)
step_files() {
  copy_game /Rocksmith2014.app '/Rocksmith2014.app.*' /Rocksmith2014.orig /Tmp /Profile_AutoBackups /static.psarc \
    /Rocksmith.ini /rearmed-mods '/RSMods.ini*'
  copy_saves
  copy_settings settings.env options.env guitar-input.ini
  echo "copied to $bundle's Documents"
}

for s in $steps; do
  case $s in
    install|files|launch|log|pull) "step_$s" ;;
    *) echo "unknown step $s" >&2; exit 2 ;;
  esac
done
