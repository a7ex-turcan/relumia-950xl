#!/bin/bash
# PC side: keep a record of a LineageOS run on the phone, for resets that leave nothing behind.
#   bash tools/android/watch.sh [interval_s]      (in the background; it stops 10 min after adb loses the phone)
# The phone's own kernel-log copy (/metadata/cityman/kmsg.txt) loses its last seconds when the
# phone resets, and Android's logcat lives in RAM. So this streams `logcat -b all` to the PC, and
# every interval (60 s) samples uptime, memory, the battery, the hottest zones and the CPU and GPU
# clocks into a second file. Both are in out/android/watch-<time>-*.txt (out/ is not committed).
# Non-root adb only. When adb is gone it waits for the phone up to 10 min and starts new files.
set -u -o pipefail
cd "$(dirname "$0")/../.."
ADB="vendor/platform-tools/adb.exe -s cityman950xl"
IV=${1:-60}
mkdir -p out/android
sample='
up=$(cut -d" " -f1 /proc/uptime)
mem=$(grep -E "^(MemFree|MemAvailable|Cached|SwapFree|Shmem|Slab|SUnreclaim|KernelStack|PageTables|VmallocUsed):" /proc/meminfo | tr -s " " | sed "s/ kB//" | tr "\n" " ")
b=/sys/class/power_supply/battery
bat="$(cat $b/capacity)% $(($(cat $b/voltage_now)/1000))mV $(($(cat $b/current_now)/1000))mA $(cat $b/temp) $(cat $b/status)"
hot=$(for z in /sys/class/thermal/thermal_zone*; do echo "$(cat $z/temp 2>/dev/null) $(cat $z/type 2>/dev/null)"; done | sort -rn | head -3 | tr "\n" " ")
f="$(cat /sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq 2>/dev/null)/$(cat /sys/devices/system/cpu/cpufreq/policy4/scaling_cur_freq 2>/dev/null)/$(cat /sys/devices/system/cpu/cpufreq/policy4/scaling_max_freq 2>/dev/null)"
g=$(cat /sys/class/devfreq/*gpu*/cur_freq 2>/dev/null | head -1)
la=$(cut -d" " -f1-3 /proc/loadavg)
echo "$(date +%T) up=$up load=$la cpu=$f gpu=$g bat=$bat hot=$hot mem=$mem"
'
while :; do
	if ! timeout 10 $ADB get-state >/dev/null 2>&1; then
		echo "$(date +%T) watch: no phone; waiting up to 10 min" >&2
		ok=0
		for _ in $(seq 1 60); do
			timeout 10 $ADB get-state >/dev/null 2>&1 && { ok=1; break; }
			ping -n 10 -w 1000 127.0.0.1 >/dev/null
		done
		[ $ok = 1 ] || { echo "$(date +%T) watch: phone gone, stopping" >&2; exit 0; }
	fi
	ts=$(date +%m%d-%H%M%S)
	L=out/android/watch-$ts-logcat.txt S=out/android/watch-$ts-samples.txt
	echo "$(date +%T) watch: $L, $S" >&2
	$ADB logcat -b all -v threadtime > "$L" 2>&1 &
	lc=$!
	while timeout 30 $ADB shell "$sample" 2>/dev/null | tr -d '\r' >> "$S"; do
		ping -n $((IV + 1)) -w 1000 127.0.0.1 >/dev/null
		kill -0 $lc 2>/dev/null || break
	done
	echo "$(date +%T) watch: lost the phone (logcat $(kill -0 $lc 2>/dev/null && echo running || echo ended))" >&2
	kill $lc 2>/dev/null
	ping -n 30 -w 1000 127.0.0.1 >/dev/null
done
