#!/bin/sh
# Reboot the phone through UEFI from the Linux shell, with the same handover as kexec-android.sh go:
# the charger governor puts the firmware's 500 mA back and chg_icl is unloaded (no custom charging
# code may outlive the shell), and the PMIC watchdog is re-armed at its 127 s maximum, which covers
# a hang on the way down. The firmware's reset leaves it off (after the 16:23 reboot on 17 Dec, the
# shell ran ~16 min unfed). systemd-boot then boots its default, the LineageOS entry (#29): the
# shell's kernel, whose initramfs kexecs Android from XBOOTLDR unless misc or XBOOTLDR asks for the
# shell (tools/linux/initramfs/init).
#   sh /tmp/t/reboot.sh         reboot (LineageOS by default)
#   sh /tmp/t/reboot.sh shell   reboot into the Linux shell once (/cityman/boot-shell-once on XBOOTLDR)
die() { echo "!! $*"; exit 1; }
U=/sys/class/power_supply/usb/input_current_limit
if ps | grep -v grep | grep -q chg-watch.sh; then
	touch /tmp/chg-watch.stop
	i=0; while ps | grep -v grep | grep -q chg-watch.sh && [ $i -lt 20 ]; do sleep 1; i=$((i + 1)); done
	ps | grep -v grep | grep -q chg-watch.sh && die "charger governor still running"
fi
[ -r $U ] && [ "$(cat $U)" -le 500000 ] || die "USB input limit is $(cat $U 2>/dev/null) uA, not 500 mA"
grep -q '^chg_icl ' /proc/modules && rmmod chg_icl
echo "charger: firmware limit $(($(cat $U) / 1000)) mA"
grep -q '^/dev/mmcblk1' /proc/mounts && die "eMMC partitions mounted: $(grep '^/dev/mmcblk1' /proc/mounts)"
if [ "$1" = shell ]; then
	P=$(grep -lx PARTNAME=xbootldr /sys/class/block/mmcblk1p*/uevent 2>/dev/null | head -1)
	[ -n "$P" ] || die "no xbootldr partition"
	P=/dev/$(basename "$(dirname "$P")")
	mkdir -p /mnt/xbl
	mount -t vfat -o rw,noatime $P /mnt/xbl || die "cannot mount $P"
	touch /mnt/xbl/cityman/boot-shell-once; R=$?
	sync; umount /mnt/xbl
	[ $R = 0 ] || die "could not create boot-shell-once"
	echo "next boot: the Linux shell (boot-shell-once on $P)"
fi
# the feeder disarms the watchdog on SIGTERM (magic close), so restart it at 127 s
for pid in $(ps | grep -v grep | grep 'watchdog .*/dev/watchdog1' | awk '{print $1}'); do kill $pid; done
sleep 1
setsid watchdog -T 127 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
sleep 2
ps | grep -v grep | grep -q 'watchdog -T 127 .*/dev/watchdog1' || die "PMIC watchdog feeder did not start"
echo "PMIC watchdog: 127 s"
sync
echo "reboot at $(cut -d' ' -f1 /proc/uptime)"
sleep 1
reboot -f
