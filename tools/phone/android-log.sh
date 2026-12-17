#!/bin/sh
# After an Android boot, from the Linux shell: copy Android's kernel logs (init.cityman.rc's
# cityman_klog, from early-init on) off the metadata partition into /tmp (#8):
#   /tmp/android-kmsg.txt       the last Android boot
#   /tmp/android-kmsg-prev.txt  the one before
# Then on the PC: .venv/Scripts/python tools/pull.py /tmp/android-kmsg.txt out/android-logs/
# The mount is read-only. After a reset the ext4 journal is replayed at mount, which writes to
# metadata only (an Android partition, behind W10M's Data). The log reaches the disk up to about
# 5 s before a reset (ext4's commit interval).
die() { echo "android-log: $*"; exit 1; }
P=
for d in /sys/class/block/mmcblk1p*; do
	grep -qx "PARTNAME=metadata" "$d/uevent" 2>/dev/null && P=${d##*/}
done
[ -n "$P" ] || die "no metadata partition"
grep -q "^/dev/$P " /proc/mounts && die "/dev/$P is mounted already"
mkdir -p /tmp/meta
mount -t ext4 -o ro /dev/$P /tmp/meta || die "mount /dev/$P failed"
for f in kmsg kmsg-prev; do
	if [ -f /tmp/meta/cityman/$f.txt ]; then
		cp /tmp/meta/cityman/$f.txt /tmp/android-$f.txt
		echo "/tmp/android-$f.txt: $(wc -l < /tmp/android-$f.txt) lines, $(wc -c < /tmp/android-$f.txt) bytes"
	else
		echo "($f.txt not on metadata)"
	fi
done
ls -la /tmp/meta/cityman 2>/dev/null | tail -n +2
umount /tmp/meta
