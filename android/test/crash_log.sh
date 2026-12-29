#!/bin/sh
# The app's log at a crash (android/app/rs_android_log.c), with the stub installed on the device: ended N times in each
# way while four threads write to the log. The next start counts the lines that are missing (stub_main.c's die).
#   android/test/crash_log.sh SERIAL [N] [WAYS]     adb from ANDROID_HOME or the PATH
set -eu
serial=$1 n=${2:-20} ways=${3:-fault bus abort trap exit fail}
app=io.github.bbelgg.rsrearmed.${RS_STUB_ID:-probe}
PATH=${ANDROID_HOME:-/nowhere}/platform-tools:$PATH
b() { adb -s "$serial" "$@"; }
start() { b shell am start -W -n "$app/io.github.bbelgg.rsrearmed.RsActivity" --esa args "die=$1" >/dev/null; }
out=/sdcard/Android/data/$app/files/crash-log.txt
start check; b shell rm -f "$out"; b logcat -b crash -c
for how in $ways; do
  i=0
  while [ $i -lt "$n" ]; do
    i=$((i + 1)) t=0
    b shell am force-stop "$app"
    start "$how"
    while [ -n "$(b shell pidof "$app" || true)" ] && [ $t -lt 60 ]; do
      # (fail's message has one button, and Return presses it)
      if [ "$how" = fail ]; then sleep 1; b shell input keyevent TAB ENTER; fi
      sleep 0.5; t=$((t + 1))
    done
  done
done
start check; sleep 2
b shell cat "$out" | awk '{ w[$1]++; said[$1] += $2; lost[$1] += $3; told[$1] += $4 }
  END { for (k in w) printf "%-6s %d runs, %d lines written, %d lost, %d with the crash in the log\n", k, w[k], said[k], lost[k], told[k] }'
b shell rm -f "$out"
echo "Android's own crash reports: $(b logcat -b crash -d | grep -c 'F DEBUG.*pid: ' || true)"
