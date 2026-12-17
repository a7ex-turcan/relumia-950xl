#!/bin/bash
# PC side (#9): drive LineageOS's UI over adb and measure its frames. Non-root adb is enough.
#   bash tools/android/fps-bench.sh [label]      writes out/fps/<label>-<time>.txt and prints a summary
# Scenarios (each starts from the home screen):
#   settings  open Settings, 8 flings down and 8 up (the list scrolls by fling, ~600 ms apart)
#   drawer    open the launcher's app drawer, 6 flings, home
# For each: hwui's frame statistics of that app (dumpsys gfxinfo: frames, janky frames, percentiles)
# and SurfaceFlinger's (dumpsys SurfaceFlinger --timestats: frames shown, missed, client composition,
# present-to-present). Clocks and temperatures are sampled before and after.
set -u
cd "$(dirname "$0")/../.."
ADB="vendor/platform-tools/adb.exe -s cityman950xl"
LABEL=${1:-run}
mkdir -p out/fps
OUT=out/fps/$LABEL-$(date +%m%d-%H%M%S).txt
sh_() { $ADB shell "$@" 2>&1 | tr -d '\r'; }
state() {
	sh_ 'for c in 0 4; do printf "cpu%s %s kHz  " $c $(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_cur_freq 2>/dev/null); done;
	     for d in /sys/class/devfreq/*; do printf "%s %s  " ${d##*/} $(cat $d/cur_freq 2>/dev/null); done; echo;
	     for z in /sys/class/thermal/thermal_zone*; do printf "%s=%s " $(cat $z/type) $(($(cat $z/temp)/1000)); done; echo'
}
fling() { # x y1 y2 ms
	sh_ "input swipe $1 $2 $1 $3 $4"
}
scenario() {
	local name=$1 pkg=$2
	echo "== $name ($pkg)"
	sh_ "dumpsys gfxinfo $pkg reset >/dev/null; dumpsys SurfaceFlinger --timestats -clear -enable >/dev/null"
	case $name in
	settings)
		for i in 1 2 3 4 5 6 7 8; do fling 720 2100 700 150; sleep 0.6; done
		for i in 1 2 3 4 5 6 7 8; do fling 720 700 2100 150; sleep 0.6; done ;;
	drawer)
		fling 720 2300 900 200; sleep 1.2
		for i in 1 2 3; do fling 720 2100 700 150; sleep 0.7; done
		for i in 1 2 3; do fling 720 700 2100 150; sleep 0.7; done ;;
	esac
	sleep 1
	sh_ "dumpsys gfxinfo $pkg" | grep -E '^(Total frames rendered|Janky frames|[0-9]+th percentile|Number Missed Vsync|Number High input latency|Number Slow UI thread|Number Slow bitmap uploads|Number Slow issue draw commands|Number Frame deadline missed)' | sed 's/^/  hwui: /'
	sh_ 'dumpsys SurfaceFlinger --timestats -dump' | grep -E '^(totalFrames|missedFrames|clientCompositionFrames|displayOnTime|averageFrameDuration|averageRenderEngineTiming|refreshRateSwitches|compositionStrategyChanges)' | sed 's/^/  sf: /'
	# the display's frame rate while it animates: SurfaceFlinger's first (global) present-to-present
	# histogram, intervals under 100 ms only (longer ones are pauses between gestures)
	sh_ 'dumpsys SurfaceFlinger --timestats -dump' | awk '/^presentToPresent histogram/ {getline; n=split($0, b, " ");
		for (i = 1; i <= n; i++) { split(b[i], kv, "="); ms = kv[1]; sub("ms", "", ms); c = kv[2] + 0;
			if (ms + 0 < 100 && ms + 0 > 0) { t += (ms + 0.5) * c; f += c } if (c) h = h " " b[i] }
		printf "  sf: fps while animating %.1f (%d frames); intervals:%s\n", (t ? 1000 * f / t : 0), f, h; exit }'
	sh_ 'dumpsys SurfaceFlinger --timestats -disable >/dev/null'
}
{
	echo "# fps-bench $LABEL $(date '+%Y-%m-%d %H:%M:%S')  kernel $(sh_ 'uname -v' | cut -c1-40)"
	echo "before: $(state | tr '\n' ' ')"
	sh_ 'input keyevent KEYCODE_HOME'; sleep 1
	sh_ 'am start -W -a android.settings.SETTINGS' | grep -E 'TotalTime|WaitTime' | sed 's/^/  launch settings: /'
	sleep 1.5
	scenario settings com.android.settings
	sh_ 'input keyevent KEYCODE_HOME'; sleep 1.5
	scenario drawer com.android.launcher3
	sh_ 'input keyevent KEYCODE_HOME'; sleep 0.5
	echo "after: $(state | tr '\n' ' ')"
} | tee "$OUT"
echo "-> $OUT"
