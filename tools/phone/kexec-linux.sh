#!/bin/sh
# RAM-test a new Linux shell kernel (#29): kexec from this shell into /tmp/alt/linux/Image (the plain
# Image of a day-1 build, out/day1-efi/Image, initramfs built in) with this boot's command line plus
# the arguments given. Nothing on the eMMC changes; a reset brings the boot menu's default back.
#   sh kexec-linux.sh load [args]   load and check only
#   sh kexec-linux.sh go [args]     load, then hand over as kexec-android.sh go does: the charger back
#                                   to the firmware's 500 mA, the PMIC watchdog re-armed at 127 s, kexec -e
# e.g. sh kexec-linux.sh go cityman.boot=android   (its initramfs then boots LineageOS from XBOOTLDR)
# INITRD=/linux/<cpio> (a path inside /tmp/alt) passes an initramfs, for an Image without one built in,
# e.g. LineageOS's kernel (out/android-kernel/Image) with the shell's initramfs-shell.cpio.
# The new kernel gets this one's DT (/sys/firmware/fdt), and a new DT cannot be RAM-tested this way:
# kexec-tools uses kexec_file_load, which on arm64 always hands on the running DT and ignores --dtb,
# and the kexec_load syscall (-c, which takes --dtb) did not boot here: the phone reset (POFF 0x02),
# also with the live FDT plus the new properties (17 Dec, #9). Its own pm8916_wdt is a module: unless
# LineageOS starts (its kernel feeds the running PMIC watchdog) or session-up runs within 127 s, the
# PMIC watchdog resets the phone into the boot menu's default.
die() { echo "!! $*"; exit 1; }
MODE=$1; shift
case "$MODE" in load|go) ;; *) die "usage: kexec-linux.sh load|go [args]";; esac
K=/tmp/alt/linux/Image
[ -x /tmp/alt/sbin/kexec ] || [ -x /tmp/alt/usr/sbin/kexec ] || die "no kexec in /tmp/alt"
[ -s $K ] || die "$K missing"
for m in msm ath10k_pci; do grep -q "^$m " /proc/modules && die "$m is loaded: reboot, session-up only, then this"; done
CMD="$(cat /proc/cmdline) $*"
echo "kernel  $(sha256sum $K | cut -c1-16) $(wc -c < $K) B"
echo "cmdline $CMD"
[ -z "$INITRD" ] || [ -s "/tmp/alt$INITRD" ] || die "/tmp/alt$INITRD missing"
echo "initrd  ${INITRD:-built in}"
sh /tmp/t/alt.sh kexec -l /linux/Image ${INITRD:+--initrd=$INITRD} --command-line="$CMD" || die "kexec -l failed"
[ "$(cat /sys/kernel/kexec_loaded)" = 1 ] || die "not loaded"
echo "loaded"
[ "$MODE" = go ] || exit 0

U=/sys/class/power_supply/usb/input_current_limit
if ps | grep -v grep | grep -q chg-watch.sh; then
	touch /tmp/chg-watch.stop
	i=0; while ps | grep -v grep | grep -q chg-watch.sh && [ $i -lt 20 ]; do sleep 1; i=$((i + 1)); done
	ps | grep -v grep | grep -q chg-watch.sh && die "charger governor still running"
fi
[ -r $U ] && [ "$(cat $U)" -le 500000 ] || die "USB input limit is $(cat $U 2>/dev/null) uA, not 500 mA"
grep -q '^chg_icl ' /proc/modules && rmmod chg_icl
echo "charger: firmware limit $(($(cat $U) / 1000)) mA"
# the feeder disarms the PMIC watchdog on SIGTERM (magic close), so restart it at 127 s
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
