#!/bin/bash
# The app on a running emulator with a disc of no game data: emulator.sh APK ISO OUTDIR.  It must start, draw its frames
# and take the touches.  (x86_64: port/android/package.sh kh1.apk x86_64)
set -euo pipefail
APK=$1 ISO=$2 OUT=$3 P=io.github.kh1port
D=/sdcard/Android/data/$P/files
mkdir -p "$OUT"
shot() { # (small and as text too, for who reads only the log)
  adb exec-out screencap -p > "$OUT/$1.png"
  python3 - "$OUT/$1.png" "$1" <<'P' || true
import base64, io, sys
from PIL import Image
b = io.BytesIO()
i = Image.open(sys.argv[1]).convert("RGB")
i.thumbnail((800, 800))
i.save(b, "JPEG", quality=60)
print("picture", sys.argv[2], base64.b64encode(b.getvalue()).decode())
P
}
at() { # the middle of the view with this text
  adb shell uiautomator dump /sdcard/ui.xml >/dev/null
  adb exec-out cat /sdcard/ui.xml | python3 -c '
import re, sys
ui = sys.stdin.read()
m = re.search(r"text=\"%s\"[^>]*?bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]" % re.escape(sys.argv[1]), ui)
if not m: sys.exit("on the screen: %s" % [t for t in re.findall(r"text=\"([^\"]*)\"", ui) if t])
x0, y0, x1, y1 = map(int, m.groups())
print((x0 + x1) // 2, (y0 + y1) // 2)' "$1"
}
fail() {
  shot failed || true
  adb logcat -d > "$OUT/logcat.txt"
  adb exec-out cat $D/output.txt | tail -n 30 || true
  grep -a "FATAL\|DEBUG  \|AndroidRuntime\| kh1 \|SDL" "$OUT/logcat.txt" | tail -n 60 || true
  echo "emulator: $1"
  exit 1
}
adb root >/dev/null 2>&1 || true
adb wait-for-device
adb install -r "$APK" >/dev/null
adb shell settings put global window_animation_scale 0
adb shell settings put secure immersive_mode_confirmations confirmed # (Android's own "viewing full screen" notice)
adb shell am start -W -n $P/.LauncherActivity >/dev/null
sleep 3
adb push "$ISO" $D/game.iso >/dev/null
printf 'discany=1\n' > "$OUT/kh1.cfg"
adb push "$OUT/kh1.cfg" $D/kh1.cfg >/dev/null
U=$(adb shell stat -c %u:%g /data/data/$P | tr -d '\r')
adb shell chown -R "$U" /data/media/0/Android/data/$P/files || true
adb shell am force-stop $P
adb shell am start -W -n $P/.LauncherActivity >/dev/null
sleep 3
shot launcher
XY=$(at Play) || fail "no Play button"
adb shell input tap $XY
sleep 12
shot game
adb shell pidof $P:game >/dev/null || fail "the game closed"
adb shell input swipe 300 800 420 700 400
adb shell input keyevent KEYCODE_HOME
sleep 3
adb shell am start -n $P/.LauncherActivity >/dev/null # (back to the task)
sleep 4
shot resumed
adb shell pidof $P:game >/dev/null || fail "the game did not come back"
adb shell input keyevent KEYCODE_BACK
sleep 2
shot quit
XY=$(at Leave) || XY=$(at LEAVE) || fail "no question before leaving"
adb shell input tap $XY
sleep 3
adb exec-out cat $D/kh1.log | tee "$OUT/kh1.log"
adb exec-out cat $D/output.txt | tail -n 5
grep -q "kh1-gl: OpenGL ES" "$OUT/kh1.log" || fail "no OpenGL ES in the log"
! adb shell pidof $P:game >/dev/null || fail "the game did not leave"
echo "emulator: ok"
