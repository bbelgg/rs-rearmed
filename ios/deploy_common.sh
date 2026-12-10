# What ios/deploy_lp.sh and ios/deploy_mac.sh share, sourced by both once they have set plat (device or simulator),
# app (the .app built, or empty), bundle (its identifier), log_out (where `log` puts the log) and want_device (a device
# asked for, or empty): the device, and the install, launch and log steps.
device() {
  if [ -n "$want_device" ]; then echo "$want_device"; return; fi
  j=$(mktemp)
  xcrun devicectl list devices --json-output "$j" >/dev/null 2>&1 || true
  python3 -I -c 'import json,sys
d=json.load(open(sys.argv[1]))["result"]["devices"]
d=[x for x in d if x.get("hardwareProperties",{}).get("platform")=="iOS"]
print(d[0]["hardwareProperties"]["udid"] if d else "")' "$j"
  rm -f "$j"
}

step_install() {
  [ -n "$app" ] || { echo "no app: run ios/$(basename "$0" | sed s/deploy/build/) $plat first" >&2; exit 1; }
  if [ $plat = simulator ]; then
    xcrun simctl list devices booted | grep -q Booted || { echo "no simulator booted (open Simulator.app)" >&2; exit 1; }
    xcrun simctl install booted "$app"
  else
    xcrun devicectl device install app --device "$(device)" "$app"
  fi
  echo "installed $bundle"
}

# RS_IOS_ARGS: the app's arguments (split on spaces), e.g. the Mac edition's --init-only
step_launch() {
  # shellcheck disable=SC2086
  if [ $plat = simulator ]; then
    xcrun simctl launch --console-pty --terminate-running-process booted "$bundle" ${RS_IOS_ARGS:-}
  else
    xcrun devicectl device process launch --device "$(device)" --terminate-existing --console "$bundle" ${RS_IOS_ARGS:-}
  fi
}

step_log() {
  if [ $plat = simulator ]; then
    cp "$(xcrun simctl get_app_container booted "$bundle" data)/Documents/logs/last-run.log" "$log_out"
  else
    xcrun devicectl device copy from --device "$(device)" --domain-type appDataContainer --domain-identifier "$bundle" \
      --source Documents/logs/last-run.log --destination "$log_out" >/dev/null
  fi
  echo "$log_out"
}
