#!/bin/sh
# The kernel log that tools/lineage/logwrap left in xbootldr at 128 MiB (#8).
#   sh logwrap-read.sh         copy it to /tmp/android-logwrap.txt (pull it with tools/pull.py)
#   sh logwrap-read.sh clear   zero the 5 MiB area first, before a debugging boot
P=$(grep -lx PARTNAME=xbootldr /sys/class/block/mmcblk1p*/uevent 2>/dev/null | head -1)
[ -n "$P" ] || { echo "no xbootldr partition"; exit 1; }
D=/dev/$(basename "$(dirname "$P")")
[ "$(cat "$(dirname "$P")/size")" = 524288 ] || { echo "$D is not the 256 MiB xbootldr"; exit 1; }
grep -q "^$D " /proc/mounts && { echo "$D is mounted"; exit 1; }
if [ "$1" = clear ]; then
	dd if=/dev/zero of=$D bs=64k seek=2048 count=80 conv=fsync 2>/dev/null && echo "cleared"
	exit
fi
dd if=$D bs=64k skip=2048 count=80 2>/dev/null | tr -d '\0' > /tmp/android-logwrap.txt
echo "$(wc -c < /tmp/android-logwrap.txt) B: $(head -1 /tmp/android-logwrap.txt)"
