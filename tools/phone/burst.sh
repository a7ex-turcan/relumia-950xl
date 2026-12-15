#!/bin/sh
# Bursty integrity load for CPU idle testing (#19), BusyBox sh on the phone.
#   sh burst.sh <seconds> [sleep_us]
# One worker per CPU: SHA-256 of a 1 MiB file, compare with the reference, sleep, repeat.
# Every burst leaves the CPU idle long enough to enter retention or power collapse, so the
# run crosses thousands of idle entries and exits (and schedutil frequency changes) with
# memory traffic in between. Prints the cpuidle entry counts gained during the run.
# Last line: "bursts=N bad=M result=OK|FAIL"
T=${1:-60}; US=${2:-15000}
S=/sys/devices/system/cpu
F=/tmp/burst.bin
[ -f $F ] || dd if=/dev/urandom of=$F bs=1024 count=1024 2>/dev/null
REF=$(sha256sum < $F | cut -c1-16)
idle_sum() { n=0; for u in $S/cpu*/cpuidle/state[12]/usage; do n=$((n + $(cat $u))); done; echo $n; }
I0=$(idle_sum)
rm -f /tmp/burst.*.log
END=$(( $(cut -d. -f1 /proc/uptime) + T ))
for c in 0 1 2 3 4 5 6 7; do
	taskset -c $c sh -c "ok=0; bad=0; while [ \$(cut -d. -f1 /proc/uptime) -lt $END ]; do
		h=\$(sha256sum < $F | cut -c1-16); if [ \"\$h\" = $REF ]; then ok=\$((ok+1)); else bad=\$((bad+1)); fi
		usleep $US; done; echo \$ok \$bad > /tmp/burst.$c.log" &
	pids="$pids $!"
done
for p in $pids; do wait $p; done
ok=0; bad=0
for c in 0 1 2 3 4 5 6 7; do set -- $(cat /tmp/burst.$c.log); ok=$((ok + $1)); bad=$((bad + $2)); done
echo "ref=$REF seconds=$T sleep_us=$US idle_entries=$(( $(idle_sum) - I0 ))"
r=OK; [ $bad -eq 0 ] && [ $ok -gt 0 ] || r=FAIL
echo "bursts=$((ok + bad)) bad=$bad result=$r"
