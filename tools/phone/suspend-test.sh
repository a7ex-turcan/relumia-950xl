#!/bin/sh
# Suspend bring-up (#19), BusyBox sh on the phone.
#   sh suspend-test.sh freezer|devices|platform   kernel PM test level: freeze tasks / also
#                                                  suspend drivers / also their late and noirq
#                                                  phases, then the kernel resumes after 5 s
#   sh suspend-test.sh s2idle [seconds]            real suspend-to-idle, PM8994 RTC alarm wakes
#                                                  it after <seconds> (default 15; under 45, the
#                                                  PMIC watchdog keeps running in suspend)
# Run it detached, since USB drops while drivers are suspended; it logs to /tmp/susp-<level>.log.
# Keep pinging the phone from the PC meanwhile: packets arriving are how it knows USB is back.
#   setsid sh /tmp/t/suspend-test.sh devices < /dev/null > /dev/null 2>&1 &
# Safety nets:
# - platform and s2idle need the PMIC watchdog armed through suspend: the APSS watchdog is off
#   from the late phase on (qcom_wdt stops it), and slow while CPUs idle (docs/log.md, 15 Dec):
#     insmod pm8916_wdt.ko keep_in_suspend=1
#     setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
# - Dead man's switch: the script kills that feeder before suspending. The driver pets the
#   watchdog on suspend and on resume, so the phone hard-resets 60 s after resume (or 60 s into
#   a hang) unless USB proves alive and the script restarts the feeder. "Alive" means packets
#   from the PC on usb0 within 30 s: the gadget's state file can say "configured" on a dead
#   link. Without proof it saves this log and dmesg to the SD card (relumia/susp-*.txt), then
#   reboots with sysrq-b, not "reboot -f", which runs every driver's shutdown first and with
#   USB wedged never reached the reset (15 Dec).
# - Experiments: /tmp/t/susp-hook.sh (e.g. susp-hook-qscratch.sh), if present, runs with "pre"
#   (before suspend), "post" (after resume) and "dead" (no packets 10 s after resume), into the log.
# - Soft and hard lockups panic by default (panic=5 reboots); this also panics on RCU stalls.
#   DIAG=1 (needs the PMIC watchdog armed) only reports soft lockups and RCU stalls, so they
#   end up in the SD log instead of a panic on a screen nobody can read.
# Debug settings for every run: callbacks run one at a time (pm_async 0) and are timed
# (pm_print_times) in dmesg, and the console keeps printing during suspend (console_suspend
# N). The console loglevel stays as it is: drawing those ~700 lines on the framebuffer
# console took 9 s each way, and the APSS watchdog bit while its feeder was frozen (16 Dec).
M=$1; SEC=${2:-15}
P=/sys/power; C=/sys/devices/system/cpu; R=/sys/class/rtc/rtc0; RX=/sys/class/net/usb0/statistics/rx_packets
UDC=/sys/class/udc/$(ls /sys/class/udc | head -1)
s2i() { n=0; t=0; for s in $C/cpu*/cpuidle/state*/s2idle; do n=$((n + $(cat $s/usage))); t=$((t + $(cat $s/time))); done; echo "$n $t"; }
feeder() { ps | grep -v grep | grep 'watchdog .*/dev/watchdog1' | awk '{print $1}'; }
hook() { [ -f /tmp/t/susp-hook.sh ] && sh /tmp/t/susp-hook.sh "$@"; }
case "$M" in
freezer|devices) ;;
platform|s2idle)
	k=$(cat /sys/module/pm8916_wdt/parameters/keep_in_suspend 2>/dev/null)
	if [ "$k" != Y ] || [ -z "$(feeder)" ]; then
		echo "refusing $M: PMIC watchdog not armed (keep_in_suspend=$k, see the header)"; exit 2
	fi ;;
*) sed -n '2,32p' "$0"; exit 1 ;;
esac
exec > /tmp/susp-$M.log 2>&1
echo "== $M  start uptime=$(cut -d' ' -f1 /proc/uptime) rtc=$(cat $R/since_epoch 2>/dev/null) udc=$(cat $UDC/state)"
echo 1 > $P/pm_print_times
echo 0 > $P/pm_async
echo N > /sys/module/printk/parameters/console_suspend
if [ "$DIAG" = 1 ] && [ -n "$(feeder)" ]; then
	echo "DIAG: soft lockups and RCU stalls report only"; echo 0 > /proc/sys/kernel/softlockup_panic
	echo 0 > /proc/sys/kernel/panic_on_rcu_stall
else echo 1 > /proc/sys/kernel/panic_on_rcu_stall; fi
set -- $(s2i); n0=$1; t0=$2
case "$M" in
s2idle) echo none > $P/pm_test; echo 0 > $R/wakealarm; echo +$SEC > $R/wakealarm
	echo "alarm at $(cat $R/wakealarm), now $(cat $R/since_epoch)" ;;
*) echo $M > $P/pm_test ;;
esac
[ -f /tmp/boot-dmesg.txt ] || dmesg > /tmp/boot-dmesg.txt
dmesg -c > /dev/null
hook pre
FEED=$(feeder)
if [ -n "$FEED" ]; then echo "PMIC watchdog feeder $FEED stopped (dead man's switch)"; kill -9 $FEED; fi
echo freeze > $P/state; rc=$?
echo none > $P/pm_test
echo "== resumed rc=$rc uptime=$(cut -d' ' -f1 /proc/uptime) rtc=$(cat $R/since_epoch 2>/dev/null)"
set -- $(s2i); echo "s2idle entries=$(($1 - n0)) time_ms=$((($2 - t0) / 1000))"
st=""; for f in success fail failed_suspend failed_resume last_failed_dev; do st="$st $f=$(cat $P/suspend_stats/$f 2>/dev/null)"; done
echo "wakeup_irq=$(cat $P/pm_wakeup_irq 2>/dev/null)$st"
hook post
rx0=$(cat $RX); i=0; ok=0
while [ $i -lt 30 ]; do
	sleep 1; i=$((i + 1))
	[ "$(cat $RX)" -gt "$rx0" ] && [ "$(cat $UDC/state)" = configured ] && { ok=1; break; }
	[ $i = 10 ] && hook dead
done
echo "usb: state=$(cat $UDC/state) rx_packets $rx0 -> $(cat $RX) after ${i}s, alive=$ok"
if [ $ok = 1 ] && [ -n "$FEED" ]; then
	setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
	echo "PMIC watchdog feeder restarted"
fi
dmesg > /tmp/susp-dmesg.txt
grep -iE 'PM:|error|fail|timeout|warn' /tmp/susp-dmesg.txt | grep -v 'calling\|returned 0' | head -40
if [ $ok = 0 ]; then
	echo "USB did not come back: log to SD, sysrq-b (the PMIC watchdog resets it anyway)"
	for D in /sys/block/mmcblk[0-9]; do
		N=$(basename $D); { [ -b /dev/${N}boot0 ] || [ -b /dev/${N}rpmb ]; } && continue
		S=/dev/${N}p1; [ -b $S ] || S=/dev/$N
		mkdir -p /mnt/sd
		mount -t vfat -o rw,noatime $S /mnt/sd 2>/dev/null || mount -t exfat -o rw,noatime $S /mnt/sd 2>/dev/null || continue
		mkdir -p /mnt/sd/relumia; F=/mnt/sd/relumia/susp-$M-$(cut -d. -f1 /proc/uptime).txt
		{ cat /tmp/susp-$M.log; echo "== dmesg"; dmesg; } > $F; sync; umount /mnt/sd
		echo "saved $F"; break
	done
	echo b > /proc/sysrq-trigger
fi
echo "== $M done"
