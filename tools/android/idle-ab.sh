#!/bin/bash
# PC side (#19): a switch's effect on an idle phone with the screen on (home screen, nothing moving).
#   bash tools/android/idle-ab.sh <name> <rounds> <seconds> '<command for A>' '<command for B>'
# Each run: the command in adb's shell, home, 20 s to settle, then <seconds> of the battery's current
# every 2 s and each CPU's busy time from /proc/stat (jiffies not idle or iowait, in % of the run).
# Rounds alternate A B, B A. Non-root adb. Results: out/idle/<name>.txt
set -u
cd "$(dirname "$0")/../.."
ADB="vendor/platform-tools/adb.exe -s cityman950xl"
NAME=$1 ROUNDS=$2 SECS=$3 CMD_A=$4 CMD_B=$5
mkdir -p out/idle
OUT=out/idle/$NAME.txt
: > "$OUT"
run() { # A|B round
	local cmd
	[ "$1" = A ] && cmd=$CMD_A || cmd=$CMD_B
	$ADB shell "$cmd; input keyevent KEYCODE_HOME" >/dev/null 2>&1
	sleep 20
	$ADB shell "
		grep '^cpu[0-9]' /proc/stat > /data/local/tmp/st0
		n=0; sum=0; t0=\$(cat /sys/class/power_supply/battery/temp)
		end=\$((\$(date +%s) + $SECS))
		while [ \$(date +%s) -lt \$end ]; do
			i=\$(cat /sys/class/power_supply/battery/current_now); sum=\$((sum + i)); n=\$((n + 1)); sleep 2
		done
		grep '^cpu[0-9]' /proc/stat > /data/local/tmp/st1
		echo \"current mean \$((sum / n / 1000)) mA over \$n samples; battery \$t0 -> \$(cat /sys/class/power_supply/battery/temp) dC, \$(cat /sys/class/power_supply/battery/capacity) %\"
		paste /data/local/tmp/st0 /data/local/tmp/st1 | awk '{
			b0 = \$2 + \$3 + \$4 + \$7 + \$8; t0 = b0 + \$5 + \$6
			b1 = \$13 + \$14 + \$15 + \$18 + \$19; t1 = b1 + \$16 + \$17
			p = (t1 > t0) ? 100 * (b1 - b0) / (t1 - t0) : 0
			s = s sprintf(\" %s %.1f\", \$1, p)
			if (NR <= 4) a53 += p; else a57 += p }
			END { printf \"busy %%:%s; A53 sum %.1f, A57 sum %.1f\n\", s, a53, a57 }'
	" 2>/dev/null | tr -d '\r' | sed "s/^/$1$2 /" | tee -a "$OUT"
}
for r in $(seq 1 "$ROUNDS"); do
	if [ $((r % 2)) = 1 ]; then run A "$r"; run B "$r"; else run B "$r"; run A "$r"; fi
done
echo "A: $CMD_A" | tee -a "$OUT"
echo "B: $CMD_B" | tee -a "$OUT"
