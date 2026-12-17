#!/bin/bash
# PC side (#9): measure a switch both ways, in turns, with tools/android/fps-bench.sh. Non-root adb.
#   bash tools/android/ab.sh <name> <rounds> '<command for A>' '<command for B>' [scenario...]
# e.g. bash tools/android/ab.sh damage 2 'setprop debug.mesa.fd.damage 0' 'setprop debug.mesa.fd.damage 1' settings drawer
# Each round runs A, then B (the next round B, then A, so that neither always runs on the hotter phone).
# Before each run the command runs in `adb shell` and the measured apps are stopped (Settings, the
# launcher, which restarts as home): a property read when a process starts takes effect.
# SystemUI is not restarted (it needs root), so a "shade" run measures it as it was.
# Results: out/fps/<name>-A1-*.txt, <name>-B1-*.txt, ...; then a table of the fps lines.
set -u
cd "$(dirname "$0")/../.."
ADB="vendor/platform-tools/adb.exe -s cityman950xl"
NAME=$1 ROUNDS=$2 CMD_A=$3 CMD_B=$4
shift 4
run() { # A|B round [scenario...]
	local ab=$1 round=$2 cmd
	shift 2
	[ "$ab" = A ] && cmd=$CMD_A || cmd=$CMD_B
	$ADB shell "$cmd; am force-stop com.android.settings; am force-stop com.android.launcher3; input keyevent KEYCODE_HOME" >/dev/null 2>&1
	sleep 4
	bash tools/android/fps-bench.sh "$NAME-$ab$round" "$@" >/dev/null 2>&1
}
for r in $(seq 1 "$ROUNDS"); do
	if [ $((r % 2)) = 1 ]; then run A "$r" "$@"; run B "$r" "$@"; else run B "$r" "$@"; run A "$r" "$@"; fi
done
echo "A: $CMD_A"
echo "B: $CMD_B"
for f in $(ls -tr out/fps/"$NAME"-[AB][0-9]*-*.txt | tail -$((2 * ROUNDS))); do
	echo "${f#out/fps/}"
	grep -E '^== |Janky frames|50th|90th|fps while|launch: sum|battery:|clocks:|display:|framestats:| median |over 16.7|^after' "$f" | sed -E 's/intervals:.*//; s/^after: (.{0,150}).*/  after: \1/'
done
