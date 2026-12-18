#!/bin/bash
# PC side (#9): drive LineageOS's UI over adb and measure its frames. Non-root adb is enough.
#   bash tools/android/fps-bench.sh [label] [scenario...]   writes out/fps/<label>-<time>.txt, prints a summary
# Scenarios (each starts from the home screen; default: settings drawer shade recents):
#   settings  open Settings, 8 flings down and 8 up (the list scrolls by fling, ~600 ms apart)
#   drawer    open the launcher's app drawer, 6 flings, home
#   shade     pull the notification shade down and push it up, 3 times; then the quick settings twice
#   recents   the running apps (KEYCODE_APP_SWITCH), 2 flings through them each way, home; 3 times
#   launch    every launcher app started cold 3 times (am start -W -S): the median TotalTime of each and
#             their sum (slow: ~2 min; not in the default)
# For each: hwui's frame statistics of that app (dumpsys gfxinfo: frames, janky frames, percentiles)
# and the stages of its last ~120 frames (tools/android/framestats.py)
# and SurfaceFlinger's (dumpsys SurfaceFlinger --timestats: frames shown, missed, client composition,
# present-to-present). Clocks and temperatures are sampled before and after, and the battery's voltage
# and current every 0.5 s during each scenario (the lowest voltage and the highest discharge).
set -u
cd "$(dirname "$0")/../.."
ADB="vendor/platform-tools/adb.exe -s cityman950xl"
PY=.venv/Scripts/python; [ -x "$PY" ] || PY=python3
LABEL=${1:-run}
mkdir -p out/fps
OUT=out/fps/$LABEL-$(date +%m%d-%H%M%S).txt
sh_() { $ADB shell "$@" 2>&1 | tr -d '\r'; }
# The gestures below are in pixels of the 1440-wide panel; `input` takes the logical display's
# (`wm size`'s override, if one is set), so they are scaled to its width
W=$(sh_ 'wm size' | awk -F'[ x]' '/size:/ { w = $(NF - 1) } END { print w + 0 }')
[ "$W" -gt 0 ] || W=1440
s() { echo $(($1 * W / 1440)); }
swipe() { # x1 y1 x2 y2 ms
	sh_ "input swipe $(s $1) $(s $2) $(s $3) $(s $4) $5"
}
state() {
	sh_ 'for c in 0 4; do printf "cpu%s %s kHz  " $c $(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_cur_freq 2>/dev/null); done;
	     for d in /sys/class/devfreq/*; do printf "%s %s  " ${d##*/} $(cat $d/cur_freq 2>/dev/null); done; echo;
	     for z in /sys/class/thermal/thermal_zone*; do printf "%s=%s " $(cat $z/type) $(($(cat $z/temp)/1000)); done; echo'
}
# the battery every 0.5 s on the phone, until pwr_end
P=/data/local/tmp/fps-pwr
pwr_start() {
	sh_ "rm -f $P.stop; setsid sh -c 'while [ ! -e $P.stop ]; do echo \$(cat /sys/class/power_supply/battery/voltage_now) \$(cat /sys/class/power_supply/battery/current_now); sleep 0.5; done > $P.txt' < /dev/null > /dev/null 2>&1 &"
}
pwr_end() {
	sh_ "touch $P.stop; sleep 0.6; cat $P.txt" | awk 'NF == 2 { v = $1 / 1000; i = $2 / 1000; n++; sv += v; si += i
		if (!n0++ || v < vmin) vmin = v; if (!n1++ || i < imin) imin = i }
		END { if (n) printf "  battery: %d samples, voltage mean %d mV, lowest %d mV; current mean %d mA, most drawn %d mA\n", n, sv / n, vmin, si / n, imin }'
}
# time at each rate: the GPU (devfreq trans_stat, ms) and both CPU clusters (cpufreq time_in_state,
# 10 ms units), as "<unit> <rate> <time>" lines; tis_mean turns two snapshots into the mean rate of each
tis() {
	sh_ 'awk "/^[ *]*[0-9]+:/ { gsub(/[*:]/, \"\"); print \"gpu\", \$1 / 1000000, \$NF }" /sys/class/devfreq/fdb00000.gpu/trans_stat
	     awk "{ print \"a53\", \$1 / 1000, \$2 * 10 }" /sys/devices/system/cpu/cpufreq/policy0/stats/time_in_state
	     awk "{ print \"a57\", \$1 / 1000, \$2 * 10 }" /sys/devices/system/cpu/cpufreq/policy4/stats/time_in_state'
}
tis_mean() { # before-file after-file
	awk 'NR == FNR { b[$1 " " $2] = $3; next } { d = $3 - b[$1 " " $2]; t[$1] += d; f[$1] += d * $2 }
		END { printf "  clocks: mean GPU %d MHz, A53 %d MHz, A57 %d MHz (time-weighted, idle included)\n",
			t["gpu"] ? f["gpu"] / t["gpu"] : 0, t["a53"] ? f["a53"] / t["a53"] : 0, t["a57"] ? f["a57"] / t["a57"] : 0 }' "$1" "$2"
}
fling() { # x y1 y2 ms
	swipe $1 $2 $1 $3 $4
}
scenario() {
	local name=$1 pkg=$2
	echo "== $name ($pkg)"
	sh_ "dumpsys gfxinfo $pkg reset >/dev/null; dumpsys SurfaceFlinger --timestats -clear -enable >/dev/null"
	tis > out/fps/.tis0
	local pp0; pp0=$(sh_ 'dmesg | grep -c "pp done time out"')
	pwr_start
	case $name in
	settings)
		for i in 1 2 3 4 5 6 7 8; do fling 720 2100 700 150; sleep 0.6; done
		for i in 1 2 3 4 5 6 7 8; do fling 720 700 2100 150; sleep 0.6; done ;;
	drawer)
		fling 720 2300 900 200; sleep 1.2
		for i in 1 2 3; do fling 720 2100 700 150; sleep 0.7; done
		for i in 1 2 3; do fling 720 700 2100 150; sleep 0.7; done ;;
	shade)
		for i in 1 2 3; do fling 720 5 1800 250; sleep 1; fling 720 2400 300 200; sleep 1; done
		for i in 1 2; do fling 720 5 1800 250; sleep 0.8; fling 720 300 2200 250; sleep 1
			fling 720 2400 300 200; sleep 0.6; fling 720 2400 300 200; sleep 1; done ;;
	recents)
		for i in 1 2 3; do sh_ 'input keyevent KEYCODE_APP_SWITCH'; sleep 1.2
			swipe 300 1300 1300 1300 150; sleep 0.7; swipe 300 1300 1300 1300 150; sleep 0.7
			swipe 1300 1300 300 1300 150; sleep 0.7; swipe 1300 1300 300 1300 150; sleep 0.7
			sh_ 'input keyevent KEYCODE_HOME'; sleep 1.2; done ;;
	esac
	sleep 1
	pwr_end
	tis > out/fps/.tis1
	tis_mean out/fps/.tis0 out/fps/.tis1
	# the display engine's 50 ms waits for a command-mode transfer that did not finish (rate-limited
	# message, so a lower bound)
	echo "  display: $(( $(sh_ 'dmesg | grep -c "pp done time out"') - pp0 )) pp-done timeouts (50 ms each)"
	sh_ "dumpsys gfxinfo $pkg" | grep -E '^(Total frames rendered|Janky frames|[0-9]+th percentile|Number Missed Vsync|Number High input latency|Number Slow UI thread|Number Slow bitmap uploads|Number Slow issue draw commands|Number Frame deadline missed)' | sed 's/^/  hwui: /'
	# the stages of the last ~120 frames (UI thread, GL issue, GPU, ...): tools/android/framestats.py
	sh_ "dumpsys gfxinfo $pkg framestats" | tr -d '\r' > "out/fps/.framestats"
	"$PY" tools/android/framestats.py out/fps/.framestats | sed 's/^/  /'
	sh_ 'dumpsys SurfaceFlinger --timestats -dump' | grep -E '^(totalFrames|missedFrames|clientCompositionFrames|displayOnTime|averageFrameDuration|averageRenderEngineTiming|refreshRateSwitches|compositionStrategyChanges)' | sed 's/^/  sf: /'
	# the display's frame rate while it animates: SurfaceFlinger's first (global) present-to-present
	# histogram, intervals under 100 ms only (longer ones are pauses between gestures)
	sh_ 'dumpsys SurfaceFlinger --timestats -dump' | awk '/^presentToPresent histogram/ {getline; n=split($0, b, " ");
		for (i = 1; i <= n; i++) { split(b[i], kv, "="); ms = kv[1]; sub("ms", "", ms); c = kv[2] + 0;
			if (ms + 0 < 100 && ms + 0 > 0) { t += (ms + 0.5) * c; f += c } if (c) h = h " " b[i] }
		printf "  sf: fps while animating %.1f (%d frames); intervals:%s\n", (t ? 1000 * f / t : 0), f, h; exit }'
	sh_ 'dumpsys SurfaceFlinger --timestats -disable >/dev/null'
}
launch() {
	echo "== launch (cold, am start -W -S, median of 3)"
	local apps; apps=$(sh_ 'cmd package query-activities --brief -a android.intent.action.MAIN -c android.intent.category.LAUNCHER' | grep / | sort -u)
	local sum=0 c t
	for c in $apps; do
		t=$(for r in 1 2 3; do sh_ "am start -W -S -n $c" | sed -n 's/^TotalTime: //p'; sh_ 'input keyevent KEYCODE_HOME'; sleep 1; done | sort -n | sed -n 2p)
		printf '  %-60s %s ms\n' "$c" "${t:-?}"
		sum=$((sum + ${t:-0}))
	done
	echo "  launch: sum of medians $sum ms"
}
SCEN=${*:2}
[ -n "$SCEN" ] || SCEN="settings drawer shade recents"
{
	echo "# fps-bench $LABEL $(date '+%Y-%m-%d %H:%M:%S')  kernel $(sh_ 'uname -v' | cut -c1-40)  logical width $W"
	echo "before: $(state | tr '\n' ' ')"
	for sc in $SCEN; do
		sh_ 'input keyevent KEYCODE_HOME'; sleep 1.5
		case $sc in
		settings)
			sh_ 'am start -W -a android.settings.SETTINGS' | grep -E 'TotalTime|WaitTime' | sed 's/^/  launch settings: /'
			sleep 1.5
			scenario settings com.android.settings ;;
		drawer)  scenario drawer com.android.launcher3 ;;
		shade)   scenario shade com.android.systemui ;;
		recents) scenario recents com.android.launcher3 ;;
		launch)  launch ;;
		esac
	done
	sh_ 'input keyevent KEYCODE_HOME'; sleep 0.5
	echo "after: $(state | tr '\n' ' ')"
} | tee "$OUT"
echo "-> $OUT"
