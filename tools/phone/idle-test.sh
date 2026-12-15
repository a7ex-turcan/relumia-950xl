#!/bin/sh
# CPU idle bring-up helper (#19), BusyBox sh on the phone.
#   sh idle-test.sh show                 per CPU and state: usage, rejected, above/below, time (ms)
#   sh idle-test.sh on  "<cpus>" <state> enable state N on the listed CPUs (e.g. "3" or "0 1 2 3")
#   sh idle-test.sh off "<cpus>" <state> disable it again
#   sh idle-test.sh hotplug <cpu> <n>    n CPU_OFF/CPU_ON cycles of one CPU, then a clock check
#   sh idle-test.sh panics               turn soft lockups, RCU stalls and hung tasks into panics
#                                        (panic=5 then reboots into the default Linux entry)
# States start disabled (linux,bringup-disabled, patch 0012). "rejected" counts entries the
# firmware refused or fell through; usage minus rejected is real entries.
S=/sys/devices/system/cpu
case "$1" in
show)
	for c in 0 1 2 3 4 5 6 7; do
		line="cpu$c"
		for s in $S/cpu$c/cpuidle/state*; do
			n=${s##*state}
			line="$line | s$n $(cat $s/disable | sed 's/0/on/;s/1/off/') u=$(cat $s/usage) r=$(cat $s/rejected) a=$(cat $s/above) b=$(cat $s/below) t=$(( $(cat $s/time) / 1000 ))ms"
		done
		echo "$line"
	done ;;
on|off)
	v=0; [ "$1" = off ] && v=1
	for c in $2; do echo $v > $S/cpu$c/cpuidle/state$3/disable; done
	echo "state$3 $1 on cpus $2" ;;
hotplug)
	i=0
	while [ $i -lt $3 ]; do
		echo 0 > $S/cpu$2/online || { echo "offline failed at $i"; exit 1; }
		echo 1 > $S/cpu$2/online || { echo "online failed at $i"; exit 1; }
		i=$((i + 1))
	done
	echo "cpu$2: $3 off/on cycles, online=$(cat $S/online), $(taskset -c $2 /tmp/t/mhz)" ;;
panics)
	for k in softlockup_panic panic_on_rcu_stall hung_task_panic; do echo 1 > /proc/sys/kernel/$k; done
	echo "softlockup/rcu-stall/hung-task panics armed, panic=$(cat /proc/sys/kernel/panic)" ;;
*)
	sed -n '2,10p' "$0" ;;
esac
