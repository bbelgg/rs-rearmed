# What ios/deploy_lp.sh and ios/deploy_mac.sh share, sourced by both once they have set plat (device or simulator),
# app (the .app built, or empty), bundle (its identifier), log_out (where `log` puts the log), want_device (a device
# asked for, or empty), home (the Mac app's folder the files come from), bdir (the build folder) and saves (the folders
# of the player's saves, as home has them: "steam", Learn & Play's "steam userdata"), dlc_var (the name of the switch
# that copies dlc/ too) and dlc (its value): the device, the install, launch
# and log steps, the game files' copy, the saves' copy and the pull step.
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

# The app's Documents in the simulator (it runs on this Mac's disk)
sim_docs() {
  xcrun simctl list devices booted | grep -q Booted || { echo "no simulator booted (open Simulator.app)" >&2; exit 1; }
  d=$(xcrun simctl get_app_container booted "$bundle" data 2>/dev/null) || { echo "the app isn't installed in the simulator: the install step first" >&2; exit 1; }
  mkdir -p "$d/Documents"
  echo "$d/Documents"
}

# KB that the folder SRC takes beyond what the folder DST has already (0 when DST is as large)
need_kb() {  # SRC DST
  a=$(du -sk "$1" | cut -f1)
  b=0
  [ -d "$2" ] && b=$(du -sk "$2" | cut -f1)
  echo $((a > b ? a - b : 0))
}

gb() { awk -v k="$1" 'BEGIN { printf "%.1f", k / 1048576 }'; }  # KB as GB

# Refuses (exit 1) when NEED KB don't fit in the FREE KB of PLACE
fits() {  # NEED FREE PLACE
  [ "$1" -le "$2" ] && return
  echo "refused: dlc/ needs $(gb "$1") GB more on $3, which has $(gb "$2") GB free; deploy without $dlc_var=1" \
    "(songs reach the app through the Files app or its song folder: ios/README.md#songs)" >&2
  exit 1
}

# The game files the app reads: the copy in home/game without what only the Mac or Windows game uses (EXCLUDES:
# rsync's --exclude patterns), hard-linked into the build folder (no space taken on the same volume, else copied).
# Without dlc/, the songs, unless $dlc_var=1 (RS_IOS_DLC, Learn & Play's LP_IOS_DLC): a song library can be larger
# than the device, or than this Mac's disk when the game is on another volume. Prints the staged folder.
stage_game() {  # EXCLUDE...
  src=$(cd "$home/game" && pwd -P)
  st=$bdir/ios/deploy/$(basename "$0" .sh)/game
  mkdir -p "$st"
  for x in "$@"; do set -- "$@" --exclude "$x"; shift; done
  [ "$dlc" = 1 ] || set -- "$@" --exclude /dlc
  if [ "$(stat -f %d "$src")" = "$(stat -f %d "$st")" ]; then
    rsync -a --delete --delete-excluded --link-dest="$src" "$@" "$src"/ "$st"/
  else
    [ "$dlc" = 1 ] && [ -d "$src/dlc" ] &&
      fits "$(need_kb "$src/dlc" "$st/dlc")" "$(df -k "$st" | awk 'NR==2{print $4}')" "this Mac's build folder (the game is on another volume, so its files are copied, not linked)"
    rsync -a --delete --delete-excluded "$@" "$src"/ "$st"/
  fi
  # without the songs a note in their place, so that the device has the folder to put them in (devicectl copies no
  # empty folder; a copy adds to the device's, never empties it)
  [ "$dlc" = 1 ] || { mkdir -p "$st/dlc" && echo "Put songs here (the Mac game: *_m.psarc, Learn & Play: *_p.psarc)," \
    "then ENUMERATE in the game's main menu. A deploy leaves them alone." >"$st/dlc/put-songs-here.txt"; }
  echo "$st"
}

# The game files to the app's Documents/game: in the simulator a link to the Mac's copy; on a device the staged copy,
# only what changed (about 6 GB the first time). EXCLUDE...: stage_game's.
copy_game() {  # EXCLUDE...
  if [ $plat = simulator ]; then
    docs=$(sim_docs)
    # a link this made before goes; a folder of the player's (songs put in its dlc/) is never removed
    if [ -L "$docs/game" ]; then rm "$docs/game"; elif [ -e "$docs/game" ]; then
      echo "refused: $docs/game is a folder, not this deploy's link to the Mac's copy: move it away first" >&2
      exit 1
    fi
    ln -s "$(cd "$home/game" && pwd -P)" "$docs/game"
    echo "game/: a link to $(cd "$home/game" && pwd -P)"
    return
  fi
  dev=$(device)
  st=$(stage_game "$@")
  # devicectl tells the device's capacity, not its free space: the player checks it
  [ "$dlc" = 1 ] && [ -d "$st/dlc" ] && echo "dlc/ is $(gb "$(du -sk "$st/dlc" | cut -f1)") GB: this can't see the" \
    "device's free space, so check it first (Settings > General > Storage); Control-C stops" && sleep 5
  echo "copying the game files to the device (only what changed; the first time takes a while: keep it unlocked)"
  # Never devicectl's --remove-existing-content: given Documents/game/dlc it emptied the whole of Documents. To take a
  # folder off the device, delete it in the Files app (On My iPhone > the app).
  # one item at a time, each tried again: a long transfer can lose its connection (the device locking, say), and
  # what arrived already is not sent again
  for item in "$st"/* "$st"/.rearmed; do
    [ -e "$item" ] || continue
    n=$(basename "$item")
    for try in 1 2 3; do
      if xcrun devicectl device copy to --device "$dev" --domain-type appDataContainer --domain-identifier "$bundle" \
        --source "$item" --destination "Documents/game/$n" >/dev/null 2>"$bdir/ios/deploy-copy.err"; then
        echo "  $n"
        break
      fi
      [ $try = 3 ] && { echo "  $n: not copied: $(grep -m1 ERROR "$bdir/ios/deploy-copy.err")" >&2; exit 1; }
      echo "  $n: again ($try)"
      sleep 3
    done
  done
}

# FILE... (names in home) to Documents, over the device's: the settings, which are the Mac's
copy_settings() {
  for f in "$@"; do
    [ -f "$home/$f" ] || continue
    if [ $plat = simulator ]; then
      cp "$home/$f" "$(sim_docs)/"
    else
      xcrun devicectl device copy to --device "$(device)" --domain-type appDataContainer --domain-identifier "$bundle" \
        --source "$home/$f" --destination "Documents/$f" >/dev/null
    fi
    echo "$f"
  done
}

# DIR: 0 when the app's Documents/DIR has files (the player's saves on the device), 1 when it has none or no such folder
# (a fresh install), 2 when that couldn't be checked. On a device, Documents is listed first (it exists from the
# install), so a missing folder isn't taken for a failure; a listing whose entries all lack a name it knows is one.
has_on_device() {  # DIR
  if [ $plat = simulator ]; then
    [ -n "$(ls -A "$(sim_docs)/$1" 2>/dev/null)" ]
    return
  fi
  j=$(mktemp)
  for sub in Documents "Documents/$1"; do
    xcrun devicectl device info files --device "$(device)" --domain-type appDataContainer --domain-identifier "$bundle" \
      --subdirectory "$sub" --no-recurse --json-output "$j" >/dev/null 2>&1 || { rm -f "$j"; return 2; }
    n=$(python3 -I -c 'import json,sys
f=json.load(open(sys.argv[1]))["result"]["files"]
k=[str(x.get("relativePath") or x.get("name") or x.get("path") or "").rstrip("/").split("/")[-1] for x in f]
k=[x for x in k if x not in ("",".")]
assert k or not f
print(len(k) if sys.argv[2]=="-" else int(sys.argv[2] in k))' "$j" "$([ "$sub" = Documents ] && echo "$1" || echo -)" 2>/dev/null) \
      || { rm -f "$j"; return 2; }
    case $n in ''|*[!0-9]*) rm -f "$j"; return 2 ;; esac
    [ "$n" -gt 0 ] || { rm -f "$j"; return 1; }
  done
  rm -f "$j"
}

# The saves (each folder of $saves): the device's copy is the player's own there, and doesn't sync with the Mac's. So a
# folder goes to the device only when it has none (the first deploy), never over what it has; and never with stored
# Ubisoft credentials in it (crd: the Mac launcher seeds its own without them, and so must this).
copy_saves() {
  for d in $saves; do
    [ -d "$home/$d" ] || continue
    c=$(find "$home/$d" -name crd -type f | head -1)
    [ -z "$c" ] || { echo "refused: $c holds stored Ubisoft credentials, which never go to the game; delete it and deploy again" >&2; exit 1; }
    s=0; has_on_device "$d" || s=$?
    if [ $s -eq 0 ]; then
      echo "$d/: the app has its own (the device's saves are not copied over; \`$(basename "$0") $plat pull\` brings them here)"
      continue
    fi
    [ $s -eq 1 ] || { echo "$d/: couldn't check the app's saves on the device; stopped, nothing copied over" >&2; exit 1; }
    if [ $plat = simulator ]; then
      rsync -a "$home/$d"/ "$(sim_docs)/$d"/
    else
      xcrun devicectl device copy to --device "$(device)" --domain-type appDataContainer --domain-identifier "$bundle" \
        --source "$home/$d" --destination "Documents/$d" >/dev/null
    fi
    echo "$d/: copied (the device had none)"
  done
}

# The device's saves back to this Mac: each folder of $saves into a dated folder beside the Mac's (home/DIR.<platform>-
# <date>), never over the Mac's own.
step_pull() {
  when=$(date +%Y-%m-%d-%H%M%S)
  for d in $saves; do
    out=$home/$d.$plat-$when
    if [ $plat = simulator ]; then
      docs=$(sim_docs)
      [ -d "$docs/$d" ] || { echo "$d/: the app has none"; continue; }
      mkdir -p "$out" && rsync -a "$docs/$d"/ "$out"/
    else
      s=0; has_on_device "$d" || s=$?
      [ $s -eq 1 ] && { echo "$d/: the app has none"; continue; }
      [ $s -eq 0 ] || { echo "$d/: couldn't check the app's saves on the device; nothing pulled" >&2; exit 1; }
      mkdir -p "$out"
      xcrun devicectl device copy from --device "$(device)" --domain-type appDataContainer --domain-identifier "$bundle" \
        --source "Documents/$d" --destination "$out" >/dev/null
    fi
    echo "$d/ -> $out"
  done
}
