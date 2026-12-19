#!/bin/bash
# PC side of a RAM-only kernel test (#29): from a Linux shell that session-up.sh has armed, kexec into
# out/day1-efi/Image (or $1) with kexec-linux.sh (the running command line plus $KARGS, e.g.
# KARGS=cma=...), keep the next boot in the shell (boot-shell-once on XBOOTLDR), wait for the new
# kernel, run session-up.sh on it and restart the kernel log stream's phone side (port 5555, for
# tools/kmsg_stream.py). Run from the repository root in Git Bash.
# INITRD=<cpio on the PC> passes an initramfs to an Image without one built in, e.g.
#   INITRD=out/android-kernel/initramfs-shell.cpio bash tools/phone/kexec-up.sh out/android-kernel/Image
# (LineageOS's kernel with the shell's userspace; session-up.sh's modules then do not load into it:
# its pm8916_wdt is built in, so start the feeder by hand, `setsid watchdog -T 60 -t 5 /dev/watchdog1 &`,
# and take the other modules from out/android-kernel/modules).
# A reset afterwards brings the boot menu's default (LineageOS) back; nothing on the eMMC changes
# but the boot-shell-once flag.
set -euo pipefail
cd "$(dirname "$0")/../.."
IMG=${1:-out/day1-efi/Image}
SH() { MSYS_NO_PATHCONV=1 timeout "${T:-60}" .venv/Scripts/python tools/shell.py "$@"; }
P() { MSYS_NO_PATHCONV=1 .venv/Scripts/python tools/push.py "$@" | tail -1; }
want=$(grep -a -m1 -o "#[0-9][0-9]* SMP PREEMPT" "$IMG" | head -1 | cut -d" " -f1)
echo "kexec-up: $IMG is $want"
if ! SH 'ls /tmp/alt/sbin/kexec /tmp/alt/usr/sbin/kexec 2>/dev/null' | grep -q kexec; then
	P vendor/alpine-tools/alpine-tools-arm64.tar.gz /tmp
	SH 'mkdir -p /tmp/alt/linux && cd /tmp/alt && tar xzf /tmp/alpine-tools-arm64.tar.gz && rm /tmp/alpine-tools-arm64.tar.gz && echo unpacked' | tail -1
fi
P "$IMG" /tmp/alt/linux
KI=""
if [ -n "${INITRD:-}" ]; then P "$INITRD" /tmp/alt/linux; KI="INITRD=/linux/$(basename "$INITRD")"; fi
P tools/phone/kexec-linux.sh tools/phone/alt.sh /tmp/t
SH 'P=$(grep -lx PARTNAME=xbootldr /sys/class/block/mmcblk1p*/uevent | head -1); P=/dev/$(basename $(dirname $P)); mkdir -p /mnt/xbl; mount -t vfat -o rw,noatime $P /mnt/xbl && touch /mnt/xbl/cityman/boot-shell-once && sync && umount /mnt/xbl && echo boot-shell-once set' | tail -1
SH "$KI sh /tmp/t/kexec-linux.sh load ${KARGS:-} 2>&1 | tail -1" | tail -1
SH "$KI setsid sh /tmp/t/kexec-linux.sh go ${KARGS:-} > /dev/null 2>&1 < /dev/null & echo going" | tail -1
for i in $(seq 1 60); do
	ping -n 3 -w 1000 127.0.0.1 >/dev/null
	if T=8 SH 'uname -v' 2>/dev/null | grep -q "^$want "; then echo "kexec-up: on $want at $(date +%T)"; break; fi
	[ "$i" = 60 ] && { echo "kexec-up: $want did not come up"; exit 1; }
done
timeout 150 bash tools/session-up.sh > out/session-up-kexec.log 2>&1 || { echo "kexec-up: session-up failed"; tail -5 out/session-up-kexec.log; exit 1; }
tail -2 out/session-up-kexec.log
SH "setsid sh -c 'while true; do cat /dev/kmsg | nc -l -p 5555; done' < /dev/null > /dev/null 2>&1 & echo kmsg stream on 5555" | tail -1
