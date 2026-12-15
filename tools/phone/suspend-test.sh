#!/bin/sh
# Suspend bring-up (#19), BusyBox sh on the phone.
#   sh suspend-test.sh freezer|devices|platform   kernel PM test level: freeze tasks / also
#                                                  suspend drivers / also their late and noirq
#                                                  phases, then the kernel resumes after 5 s
#   sh suspend-test.sh s2idle [seconds]            real suspend-to-idle, PM8994 RTC alarm wakes
#                                                  it after <seconds> (default 15)
# Run it detached, since USB drops while drivers are suspended; it logs to /tmp/susp-<level>.log:
#   setsid sh /tmp/t/suspend-test.sh devices < /dev/null > /dev/null 2>&1 &
# Safety nets:
# - platform and s2idle need the PMIC watchdog armed through suspend, since the APSS watchdog
#   never resets this phone (docs/log.md, 15 Dec):
#     insmod pm8916_wdt.ko keep_in_suspend=1
#     setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
#   A hang anywhere in suspend or resume then ends in a PMIC hard reset within 60 s.
# - Soft and hard lockups panic by default (panic=5 reboots); this also panics on RCU stalls.
# - After resume it waits up to 60 s for the USB gadget to be "configured" again. If it is
#   not: kill the PMIC watchdog feeder (a hard reset within 60 s, whatever happens next), save
#   this log and dmesg to the SD card (relumia/susp-*.txt), then reboot with sysrq-b. Not
#   "reboot -f": that runs every driver's shutdown first, and with USB wedged it never got
#   to the reset (15 Dec, twice), while the living feeder kept the PMIC watchdog quiet.
# Debug settings for every run: callbacks run one at a time (pm_async 0) and are timed
# (pm_print_times), the console keeps printing during suspend (console_suspend N) at
# loglevel 7, so a hang inside suspend leaves the last "calling" line on the screen (the
# kernel shows its suspend console, VT63, until resume has finished).
M=$1; SEC=${2:-15}
P=/sys/power; C=/sys/devices/system/cpu; R=/sys/class/rtc/rtc0
UDC=/sys/class/udc/$(ls /sys/class/udc | head -1)
s2i() { n=0; t=0; for s in $C/cpu*/cpuidle/state*/s2idle; do n=$((n + $(cat $s/usage))); t=$((t + $(cat $s/time))); done; echo "$n $t"; }
case "$M" in
freezer|devices) ;;
platform|s2idle)
	k=$(cat /sys/module/pm8916_wdt/parameters/keep_in_suspend 2>/dev/null)
	if [ "$k" != Y ] || ! ps | grep -v grep | grep -q 'watchdog .*/dev/watchdog1'; then
		echo "refusing $M: PMIC watchdog not armed (keep_in_suspend=$k, see the header)"; exit 2
	fi ;;
*) sed -n '2,25p' "$0"; exit 1 ;;
esac
exec > /tmp/susp-$M.log 2>&1
echo "== $M  start uptime=$(cut -d' ' -f1 /proc/uptime) rtc=$(cat $R/since_epoch 2>/dev/null) udc=$(cat $UDC/state)"
echo 1 > $P/pm_print_times
echo 0 > $P/pm_async
echo N > /sys/module/printk/parameters/console_suspend
echo 1 > /proc/sys/kernel/panic_on_rcu_stall
LVL=$(cut -f1 /proc/sys/kernel/printk); echo 7 > /proc/sys/kernel/printk
set -- $(s2i); n0=$1; t0=$2
case "$M" in
s2idle) echo none > $P/pm_test; echo 0 > $R/wakealarm; echo +$SEC > $R/wakealarm
	echo "alarm at $(cat $R/wakealarm), now $(cat $R/since_epoch)" ;;
*) echo $M > $P/pm_test ;;
esac
[ -f /tmp/boot-dmesg.txt ] || dmesg > /tmp/boot-dmesg.txt
dmesg -c > /dev/null
echo freeze > $P/state; rc=$?
echo none > $P/pm_test
echo $LVL > /proc/sys/kernel/printk
echo "== resumed rc=$rc uptime=$(cut -d' ' -f1 /proc/uptime) rtc=$(cat $R/since_epoch 2>/dev/null)"
set -- $(s2i); echo "s2idle entries=$(($1 - n0)) time_ms=$((($2 - t0) / 1000))"
st=""; for f in success fail failed_suspend failed_resume last_failed_dev; do st="$st $f=$(cat $P/suspend_stats/$f 2>/dev/null)"; done
echo "wakeup_irq=$(cat $P/pm_wakeup_irq 2>/dev/null)$st"
i=0
while [ "$(cat $UDC/state)" != configured ] && [ $i -lt 60 ]; do sleep 1; i=$((i + 1)); done
echo "usb=$(cat $UDC/state) after ${i}s"
dmesg > /tmp/susp-dmesg.txt
grep -iE 'PM:|error|fail|timeout|warn' /tmp/susp-dmesg.txt | grep -v 'calling\|returned 0' | head -40
if [ "$(cat $UDC/state)" != configured ]; then
	echo "USB did not come back: PMIC watchdog feeder off, log to SD, sysrq-b"
	for p in $(ps | grep -v grep | grep 'watchdog .*/dev/watchdog1' | awk '{print $1}'); do kill -9 $p; done
	for D in /sys/block/mmcblk[0-9]; do
		N=$(basename $D); { [ -b /dev/${N}boot0 ] || [ -b /dev/${N}rpmb ]; } && continue
		S=/dev/${N}p1; [ -b $S ] || S=/dev/$N
		mkdir -p /mnt/sd && mount -t vfat -o rw,noatime $S /mnt/sd 2>/dev/null || continue
		mkdir -p /mnt/sd/relumia; F=/mnt/sd/relumia/susp-$M-$(cut -d. -f1 /proc/uptime).txt
		{ cat /tmp/susp-$M.log; echo "== dmesg"; dmesg; } > $F; sync; umount /mnt/sd
		echo "saved $F"; break
	done
	echo b > /proc/sysrq-trigger
fi
echo "== $M done"
