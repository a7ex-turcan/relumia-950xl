#!/bin/sh
# Create the Android partitions in the free space behind Data (docs/android-partitions.md, #8, #29).
#   MODE=pretend sh android-parts.sh     (default: sgdisk --pretend, nothing written)
#   MODE=write   sh android-parts.sh     (writes the GPT, then formats xbootldr and metadata and
#                                         zeroes misc and the start of userdata)
# Refuses unless the disk is exactly as 17 Dec left it: 40 entries, Data (38) ending at 22,904,831,
# and nothing after it. Needs the Alpine tools chroot (tools/phone/alt.sh) and nothing mounted.
A="sh /tmp/t/alt.sh"; D=/dev/mmcblk1
die() { echo "android-parts: $*"; exit 1; }
[ "$(cat /sys/class/block/mmcblk1/size)" = 61071360 ] || die "not the 950 XL's eMMC"
grep -q "^$D" /proc/mounts && die "something on $D is mounted"
n=$(ls -d /sys/class/block/mmcblk1p* | wc -l)
[ "$n" = 40 ] || die "$n partitions, expected 40"
[ "$($A sgdisk -i 38 $D | sed -n 's/^Last sector: \([0-9]*\).*/\1/p')" = 22904831 ] || die "Data does not end at 22904831"
[ "$($A sgdisk -i 38 $D | sed -n "s/^Partition name: '\(.*\)'/\1/p")" = Data ] || die "38 is not Data"
for i in 41 42 43 44 45; do
	$A sgdisk -i $i $D 2>/dev/null | grep -q "^First sector" && die "entry $i already used"
done
XBOOTLDR=BC13C2FF-59E6-4262-A352-B275FD779F9C   # Boot Loader Specification extended boot partition
LINUX=0FC63DAF-8483-4772-8E79-3D69D8477DE4      # Linux filesystem data
P=--pretend; [ "$MODE" = write ] && P=
#  41 xbootldr 256 MiB | 42 misc 1 MiB | 43 metadata 64 MiB | 44 super 6 GiB | 45 userdata, the rest
$A sgdisk $P \
	-n 41:22904832:23429119 -t 41:$XBOOTLDR -c 41:xbootldr \
	-n 42:23429120:23431167 -t 42:$LINUX -c 42:misc \
	-n 43:23431168:23562239 -t 43:$LINUX -c 43:metadata \
	-n 44:23562240:36145151 -t 44:$LINUX -c 44:super \
	-n 45:36145152:61071326 -t 45:$LINUX -c 45:userdata \
	-p $D 2>&1 | grep -vE "GUID|identifier"
[ "$MODE" = write ] || { echo "(pretend: nothing written)"; exit 0; }
$A sgdisk -v $D | grep -E "No problems|problem"
blockdev --rereadpt $D 2>/dev/null || $A partx -a $D 2>/dev/null
sleep 1
for i in 41 42 43 44 45; do
	echo "p$i $(grep PARTNAME /sys/class/block/mmcblk1p$i/uevent 2>/dev/null) $(cat /sys/class/block/mmcblk1p$i/size 2>/dev/null) sectors"
done
[ -b ${D}p45 ] || die "the kernel does not see the new partitions"
# FAT32 over the first 120 MiB only: logwrap writes its raw kernel log at 128 MiB (#29)
$A mkfs.fat -F 32 -n XBOOTLDR ${D}p41 122880 | tail -1
dd if=/dev/zero of=${D}p42 bs=1M count=1 conv=fsync 2>/dev/null && echo "misc zeroed"
$A mkfs.ext4 -q -F -L metadata -b 4096 ${D}p43 && echo "metadata: ext4"
dd if=/dev/zero of=${D}p45 bs=1M count=16 conv=fsync 2>/dev/null && echo "userdata: first 16 MiB zeroed (Android formats it)"
sync
