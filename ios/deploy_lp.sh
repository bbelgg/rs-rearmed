#!/bin/sh
# Put Learn & Play on an iPhone or iPad (or the iOS simulator): the app ios/build_lp.sh built, then the game files,
# the saves and the settings from the Mac app's folder into the app's Documents folder, the folder lp_main.c reads
# on iOS (game/, steam/, userdata/, settings.env, options.env; the logs are written to logs/ there).
#
#   ios/deploy_lp.sh [device|simulator] [STEP...]
#
# Steps (default: install files):
#   install   the app (the device: by USB or the network, unlocked and in Developer Mode)
#   files     the game files and the settings; on a device only what changed is copied again (about 5.5 GB the first
#             time), without dlc/, the songs (they reach the app through the Files app or its song folder, and a
#             deploy leaves those alone); the simulator gets a link to the Mac's copy of the game files. The saves
#             (steam/, userdata/) only when the app has none: the device's are its own from then on, never copied over
#             (never with a crd file)
#   pull      the device's saves back to this Mac, each into a dated folder beside the Mac's (steam.device-<date>),
#             never over the Mac's
#   launch    start the app, its output here (Control-C stops watching, not the app)
#   log       the last run's log from the device (logs/last-run.log), to build/ios/last-run-<platform>.log
#
# env:
#   LP_HOME       the Mac app's folder (default ~/Library/Application Support/RS Re-ARMed/learn-play)
#   LP_IOS_DEVICE the device (a name, UDID or ECID; default the one devicectl lists first)
#   LP_IOS_DLC=1  the Mac's dlc/ folder too (the songs); refused when it doesn't fit in the build folder (when the
#                 game is on another volume); the device's free space isn't known here: it says the size and waits 5 s
#   LP_IOS_BUILD, LP_IOS_TEAM   as ios/build_lp.sh's
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
bdir=${RS_BUILD_DIR:-$root/build}
plat=device
case ${1:-} in device|simulator) plat=$1; shift ;; esac
steps=${*:-install files}
b=${LP_IOS_BUILD:-$bdir/ios/lp-$plat}
home=${LP_HOME:-$HOME/Library/Application Support/RS Re-ARMed/learn-play}
sdkname=iphoneos
[ $plat = simulator ] && sdkname=iphonesimulator
app=$(ls -d "$b"/xcode/Build/Products/Release-$sdkname/*.app 2>/dev/null | head -1 || true)
team=$("$here/team.sh")
bundle=io.github.bbelgg.rs-rearmed.learn-play.ios.$team
[ -n "$app" ] && bundle=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$app/Info.plist")
want_device=${LP_IOS_DEVICE:-}
saves="steam userdata"
dlc_var=LP_IOS_DLC dlc=${LP_IOS_DLC:-0}
log_out=$bdir/ios/last-run-$plat.log
. "$here/deploy_common.sh"

# The game files the app reads: the copy without what only the Windows game, its launcher or the Mac's mods use.
# static.psarc is the title logo's link, which the app makes itself (lp_main.c: title_logo).
step_files() {
  copy_game /Rocksmith2014.exe /RocksmithConfiguration.pdf /UPlay /Tmp /Profile_AutoBackups /uplay_r1_loader.dll \
    /systemdetection.dll '/RSMods.ini*' /rearmed-mods /static.psarc
  copy_saves
  copy_settings settings.env options.env
  echo "copied to $bundle's Documents"
}

for s in $steps; do
  case $s in
    install|files|launch|log|pull) "step_$s" ;;
    *) echo "unknown step $s" >&2; exit 2 ;;
  esac
done
