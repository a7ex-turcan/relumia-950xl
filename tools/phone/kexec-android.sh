#!/bin/sh
# Boot Android from the Linux shell with kexec (#8). RAM-only: nothing in EFIESP, the UEFI variables
# or the boot menu changes, and a reset brings the Linux shell back (the boot menu's default).
# Needs:
# - a Linux shell kernel with CONFIG_KEXEC (#92 on);
# - the Alpine tools chroot in /tmp/alt (kexec-tools; tools/phone/alt.sh);
# - in /tmp/alt/android: Image (the Android kernel, out/android-kernel/Image), ramdisk.img and
#   cmdline.txt (tools/lineage/make-boot-files.sh);
# - the Android partitions written (tools/phone/android-parts.sh, super via tools/write_block.py).
# Start from a fresh boot with only session-up done: TrustZone hands the SMMU's secure page-table
# pool out once, at the first attach, so display-up/gpu-up must not have run (Android's kernel
# brings the display and the GPU up itself).
#   sh kexec-android.sh load   load the kernel and check everything; changes nothing else
#   sh kexec-android.sh go     load, then hand over: the charger back to the firmware's 500 mA, the
#                              PMIC watchdog re-armed at its 127 s maximum, sync, kexec -e
#   OPEN_TIMEOUT=<s>           (default 300) the dead man's switch: Android's kernel feeds a running
#                              watchdog for <s> seconds unless userspace opens it. watchdogd opens
#                              the APSS one; with a system image that has cityman-wdfeed (#46) the
#                              PMIC one is opened at post-fs too, so the switch only fires for a boot
#                              that never gets there (reboot out of Android by hand after a test).
#                              Older images: it resets the phone <s> s into the boot. 0: no switch.
# After the jump the old kernel is gone. Android's kernel (#95 on) has pm8916_wdt and qcom_wdt built
# in: both find their watchdog running and feed it from their probe on, and a panic bites the PMIC
# one (patch 0014), so a hang or a panic resets the phone into the Linux shell. The command line
# adds oops=panic for the bring-up.
A=/tmp/alt/android
die() { echo "!! $*"; exit 1; }
[ -x /tmp/alt/sbin/kexec ] || [ -x /tmp/alt/usr/sbin/kexec ] || die "no kexec in /tmp/alt"
for f in Image ramdisk.img cmdline.txt; do [ -s $A/$f ] || die "$A/$f missing"; done
[ -e /sys/kernel/kexec_loaded ] || die "this kernel has no kexec (CONFIG_KEXEC, Linux shell kernel #92 on)"
# the partitions Android mounts in its first stage
for p in super metadata misc userdata; do
	grep -qx "PARTNAME=$p" /sys/class/block/mmcblk1p*/uevent 2>/dev/null || die "no $p partition on the eMMC"
done
# nothing that the new kernel must initialize first may be up already
for m in msm ath10k_pci; do grep -q "^$m " /proc/modules && die "$m is loaded: reboot, session-up only, then this"; done
CMD="$(cat $A/cmdline.txt) oops=panic"
OPEN_TIMEOUT=${OPEN_TIMEOUT:-300}
[ "$OPEN_TIMEOUT" -gt 0 ] && CMD="$CMD watchdog.open_timeout=$OPEN_TIMEOUT"
echo "kernel  $(sha256sum $A/Image | cut -c1-16) $(wc -c < $A/Image) B"
echo "ramdisk $(sha256sum $A/ramdisk.img | cut -c1-16) $(wc -c < $A/ramdisk.img) B"
echo "cmdline $CMD"
# kexec_load with the running kernel's DT (/sys/firmware/fdt): it carries the EFI system table and
# memory map the stub put there, which the new kernel needs (it boots without the EFI stub)
sh /tmp/t/alt.sh kexec -l /android/Image --initrd=/android/ramdisk.img --command-line="$CMD" || die "kexec -l failed"
[ "$(cat /sys/kernel/kexec_loaded)" = 1 ] || die "not loaded"
echo "loaded"
[ "$1" = go ] || exit 0

# the charger: the governor puts the firmware's 500 mA back and exits; nothing watches it later
U=/sys/class/power_supply/usb/input_current_limit
if ps | grep -v grep | grep -q chg-watch.sh; then
	touch /tmp/chg-watch.stop
	i=0; while ps | grep -v grep | grep -q chg-watch.sh && [ $i -lt 20 ]; do sleep 1; i=$((i + 1)); done
	ps | grep -v grep | grep -q chg-watch.sh && die "charger governor still running"
fi
[ -r $U ] && [ "$(cat $U)" -le 500000 ] || die "USB input limit is $(cat $U 2>/dev/null) uA, not 500 mA"
grep -q '^chg_icl ' /proc/modules && rmmod chg_icl
echo "charger: firmware limit $(($(cat $U) / 1000)) mA"
# the PMIC watchdog: the feeder disarms it on SIGTERM (magic close), so restart it at 127 s
for pid in $(ps | grep -v grep | grep 'watchdog .*/dev/watchdog1' | awk '{print $1}'); do kill $pid; done
sleep 1
setsid watchdog -T 127 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
sleep 2
ps | grep -v grep | grep -q 'watchdog -T 127 .*/dev/watchdog1' || die "PMIC watchdog feeder did not start"
echo "PMIC watchdog: 127 s"
sync
echo "kexec -e at $(cut -d' ' -f1 /proc/uptime)"
sleep 1
sh /tmp/t/alt.sh kexec -e
die "kexec -e returned"
