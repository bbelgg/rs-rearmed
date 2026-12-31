#!/bin/bash
# One run of Learn & Play (or with --edition mac, of the Mac game) on an emulator or a phone, played from outside
# through adb: the start, the main menu, a song from the song list to its end, and trips to the home screen and back on
# the way: in the main menu, the song list and the song.
#
#   android/test/smoke.sh [--edition lp|mac] [-s SERIAL] [--out DIR] [--trips N] [--no-song]
#
# The app has to be there with the game's files (android/deploy.py install files). Any home will do: the keys follow the
# game's own names of its screens (its log's "menu:" lines), and the song is the first of the list that opens. A home
# with no profile gets one, named A, with no guitar. The app gets the microphone without being asked.
#
# It fails, and says at which step, when the app's process ends or is another, on a fault or an abort in the log, on a
# black picture, on a picture of the main menu or the song that stands still, and when a screen doesn't come. It ends
# with PASS or FAIL. DIR (default ./android-smoke) gets the pictures, numbered, and the log: they are the game's, so
# they stay on your PC. Look at the pictures: what is drawn wrong is not looked for.
set -uo pipefail
serial=${RS_ANDROID_DEVICE:-${ANDROID_SERIAL:-}} out=android-smoke trips=10 song=1 app=io.github.bbelgg.rsrearmed.learnplay
while [ $# -gt 0 ]; do case $1 in
  --edition) [ "$2" = lp ] || app=io.github.bbelgg.rsrearmed.mac; shift 2 ;;
  -s|--serial) serial=$2; shift 2 ;;
  --out) out=$2; shift 2 ;;
  --trips) trips=$2; shift 2 ;;
  --no-song) song=; shift ;;
  *) sed -n '2,/^set /p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 2 ;;
esac; done
activity=$app/io.github.bbelgg.rsrearmed.RsActivity process=$app:game  # (the game's own; the launcher isn't started)
[ -n "$serial" ] || serial=$(adb devices | awk '$2 == "device" { print $1; n++ } END { exit n != 1 }') ||
  { echo "which device? -s SERIAL, one of:"; adb devices | tail -n +2; exit 2; }
a() { timeout 120 adb -s "$serial" wait-for-device "$@" < /dev/null; }  # (a connection over a network drops now and then)
a shell pm path $app | grep -q . || { echo "$app isn't on $serial: android/deploy.py install files"; exit 2; }
mkdir -p "$out" && rm -f "$out"/*.png "$out"/*.log || exit 2
log=$out/smoke.log
t0=$(date +%s) shots=0 pid='' where=start

done_() { [ -z "${reader:-}" ] || { kill "$reader"; pkill -P "$reader"; wait "$reader"; } 2> /dev/null; }
trap done_ EXIT
fail() {
  a exec-out screencap -p > "$out/failed.png" 2> /dev/null
  echo "FAIL  at $where, $(($(date +%s) - t0)) s: $*"
  grep -aE "$bad" "$log" | tail -5
  echo "      $log, $out/failed.png"
  exit 1
}
# (the fault handler's line, Android's own, an abort's, Java's; an exit of the game's own is seen by its process)
bad='signal [0-9]+: (guest|host) address|SIGSEGV|SIGBUS|SIGABRT|SIGILL|Fatal signal|FATAL EXCEPTION|Abort message|terminating due to'
well() {
  local now
  now=$(a shell pidof $process | tr -d '\r')
  [ -z "$pid" ] && pid=$now
  ! grep -qaE "$bad" "$log" || fail "a fault"
  [ -n "$now" ] || fail "the app ended"
  [ "$now" = "$pid" ] || fail "the app was started again ($pid, then $now)"
}
rest() { local n; for ((n = 0; n < $1; n += 5)); do sleep $(($1 - n < 5 ? $1 - n : 5)); well; done; }
key() { a shell input keyevent "$1"; }
menus() { grep -ac 'menu: ' "$log"; }
menu() { grep -a 'menu: ' "$log" | tail -1 | sed 's/.*menu: \([A-Za-z0-9_]*\).*/\1/'; }

# The screen twice, a second apart: "black", "still" or "fine" (LOOK still: a screen that may stand still). Asked eight
# times before it is believed: the game fades through black, for seconds on a busy PC.
look() {
  local n=0 v
  while :; do
    a exec-out screencap > "$out/.1"; sleep 1; a exec-out screencap > "$out/.2"
    v=$(python3 -I - "$out/.1" "$out/.2" << 'P'
import sys
a, b = (open(f, "rb").read()[16:] for f in sys.argv[1:])
bright = lambda p: sum(1 for x in p[::997 * 4] + p[1::997 * 4] + p[2::997 * 4] if x > 24) / max(1, 3 * len(p[::997 * 4]))
print("black" if bright(a) < 0.01 and bright(b) < 0.01 else "still" if a == b else "fine")
P
)
    [ "$v" = fine ] || [ "$v" = "${1:-}" ] && break
    [ $((n += 1)) -lt 8 ] || fail "the picture is $v"
    sleep 3
  done
  rm -f "$out/.1" "$out/.2"
}
shot() { shots=$((shots + 1)); a exec-out screencap -p > "$out/$(printf %02d $shots)-$1.png"; }

# To the screen whose name fits the pattern $1, within $2 key presses: each screen on the way gets its own key, once it
# has stood for a while (the first seconds of a screen drop keys), and again when nothing came of it
go() {
  local want=$1 n=$2 now seen last='' same=0 i
  while :; do
    now=$(menu) seen=$(menus)
    # shellcheck disable=SC2053
    if [[ $now == $want ]]; then where=$now; return; fi
    [ $((n -= 1)) -ge 0 ] || fail "no $want: the screen is ${now:-none}"
    where="${now:-the start}, on the way to $want"
    if [ "$now" = "$last" ]; then same=$((same + 1)); else same=0; fi
    last=$now
    case $now in
      '') rest 5; n=$((n + 1)); [ $(($(date +%s) - t0)) -lt 420 ] || fail "no title in 7 minutes"; continue ;;
      TitleScreen) rest 12; key ENTER ;;
      TextEntryDialog) rest 3; key A; sleep 2; key ENTER ;;  # (a new profile's name)
      FE_InputSelect) rest 8; key DPAD_DOWN; sleep 1; key DPAD_DOWN; sleep 1; key DPAD_DOWN; sleep 2; key ENTER ;;  # (DISCONNECTED, the last)
      FECalibrationMeter) rest 3; key ESCAPE ;;  # (another input was taken, as a key was dropped: back to the choice)
      MainMenu) rest 12; [ "$(menu)" = MainMenu ] && key ENTER ;;
      LearnASong_Songs) rest 5; [ $same = 0 ] || key DPAD_DOWN; sleep 2; key ENTER ;;
      LearnASong_PreSongTuner) rest 4; key FORWARD_DEL; sleep 3; key ENTER ;;
      *_Pause) rest 3; key ENTER ;;
      *) rest 4; if [ $same = 2 ] || [ $same = 4 ]; then key ESCAPE; else key ENTER; fi ;;  # (some take no Return)
    esac
    for ((i = 0; i < 12; i++)); do sleep 1; [ "$(menus)" = "$seen" ] || break; done
    well
  done
}

trip() {  # to the home screen and back (STILL: from a screen that may stand still)
  local n back
  where="trip $((away + 1)) from $(menu)"
  back=$(grep -ac 'in the foreground' "$log")
  key HOME; rest $((3 + away % 4))
  a shell am start -n $activity > /dev/null 2>&1
  for ((n = 0; n < 15; n++)); do sleep 1; [ "$(grep -ac 'in the foreground' "$log")" -gt "$back" ] && break; done
  [ $n -lt 15 ] || fail "the app didn't come back"
  rest 4; look "${1:-}"
  away=$((away + 1))
}
away=0

a shell input keyevent WAKEUP
a shell am force-stop $app
a shell pm grant $app android.permission.RECORD_AUDIO  # (Android's question would be in the way)
a logcat -c
: > "$log"
follow() {  # (from where it left off: logcat ends when adb's server is started again, by another adb say)
  local since=1
  while :; do
    adb -s "$serial" logcat -v time -v year -T "$since" rs-rearmed:V AndroidRuntime:E DEBUG:F libc:F '*:S' < /dev/null >> "$log" 2>> "$out/adb.log"
    echo "logcat ended ($?), and is started again" >> "$out/adb.log"
    since=$(grep -ao '^20[0-9-]* [0-9:.]*' "$log" | tail -1)
    since=${since:-1}
    sleep 1
  done
}
follow &
reader=$!
a shell am start -W -n $activity | grep -q 'Status: ok' || fail "the app doesn't start"
rest 5
go TitleScreen 5; rest 12; look still; shot title
echo "title after $(($(date +%s) - t0)) s"
go MainMenu 40; rest 12; go MainMenu 10; rest 3; look; shot main-menu  # (a new profile's notices come over it)
echo "main menu after $(($(date +%s) - t0)) s"
in_menu=$((song ? trips * 4 / 10 : trips)) in_list=$((song ? trips * 3 / 10 : 0))
for ((k = 0; k < in_menu; k++)); do trip; done
shot main-menu-back
if [ -n "$song" ]; then
  go LearnASong_Songs 10; rest 5; look still; shot song-list
  for ((k = 0; k < in_list; k++)); do trip still; done
  go '*_Game' 40
  t1=$(date +%s)
  where="the song"
  rest 20; look; shot song
  while [ $away -lt "$trips" ]; do  # (the game pauses the song when its window loses the keyboard: Return is Resume)
    trip still
    [[ $(menu) == *_@(Game|Pause) ]] || fail "the song ended before the trips did"
    go '*_Game' 5; rest 5; look
  done
  shot song-back
  where="the song"
  while [[ $(menu) == *_Game ]]; do
    [ $(($(date +%s) - t1)) -lt 1200 ] || fail "the song didn't end in 20 minutes"
    rest 5
  done
  took=$(($(date +%s) - t1))
  [ $took -ge 60 ] || fail "the song was over after $took s"
  rest 10; look still; shot after-the-song
  echo "a song to its end, $took s"
fi
where="$(menu), at the end"
rest 30  # (the game does much between two screens on its sound's thread)
memory=$(a shell dumpsys meminfo $process | sed -n 's/.*TOTAL PSS: *\([0-9]*\).*/\1/p')
echo "PASS  $away trips to the home screen, no fault, $(($(date +%s) - t0)) s, $((${memory:-0} / 1024)) MB: look at $out"
