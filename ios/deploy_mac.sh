#!/bin/sh
# Put the Mac edition on an iPhone or iPad (or the iOS simulator): the app ios/build_mac.sh built. So far the game's
# app starts only its checks (RS_IOS_ARGS=--init-only or --bind-only, which need no game files, and end the app with
# their answer), and the stub engine's runs; the log is written to Documents/logs/ in the app's folder.
#
#   ios/deploy_mac.sh [device|simulator] [STEP...]
#
# Steps (default: install):
#   install   the app (the device: by USB or the network, unlocked and in Developer Mode)
#   launch    start the app, its output here (Control-C stops watching, not the app)
#   log       the last run's log from the device (logs/last-run.log), to build/ios/last-run-mac-<platform>.log
#
# env:
#   RS_IOS_DEVICE  the device (a name, UDID or ECID; default the one devicectl lists first)
#   RS_IOS_ARGS    the app's arguments at launch: --init-only (the image loaded, its imports bound, its initializers
#                  run) or --bind-only (loaded and bound), each with the unresolved imports in the output
#   RS_IOS_BUILD, RS_IOS_TEAM   as ios/build_mac.sh's
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
bdir=${RS_BUILD_DIR:-$root/build}
plat=device
case ${1:-} in device|simulator) plat=$1; shift ;; esac
steps=${*:-install}
b=${RS_IOS_BUILD:-$bdir/ios/mac-$plat}
sdkname=iphoneos
[ $plat = simulator ] && sdkname=iphonesimulator
app=$(ls -d "$b"/xcode/Build/Products/Release-$sdkname/*.app 2>/dev/null | head -1 || true)
team=$("$here/team.sh")
bundle=io.github.bbelgg.rs-rearmed.ios.$team
[ -n "$app" ] && bundle=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$app/Info.plist")
want_device=${RS_IOS_DEVICE:-}
log_out=$bdir/ios/last-run-mac-$plat.log
. "$here/deploy_common.sh"

for s in $steps; do
  case $s in
    install|launch|log) "step_$s" ;;
    *) echo "unknown step $s" >&2; exit 2 ;;
  esac
done
