#!/bin/sh
# Copy /tmp/xbl (a tree pushed from the PC, e.g. cityman/android/{Image,ramdisk.img,cmdline.txt})
# onto the eMMC's XBOOTLDR partition (#29), then read every file back from a fresh read-only mount.
#   sh xbootldr-sync.sh            copy over what is there (files absent from /tmp/xbl stay)
#   FORMAT=1 sh xbootldr-sync.sh   format first: FAT32 over the first 120 MiB of the 256 MiB only.
#                                  tools/lineage/logwrap writes its kernel log raw at 128 MiB, which
#                                  must stay outside the filesystem: inside it, FAT allocation moves
#                                  forward with every rewrite and would reach the log area.
# Needs the Alpine tools in /tmp/alt for FORMAT=1 (mkfs.fat).
die() { echo "!! $*"; exit 1; }
S=/tmp/xbl
X=/mnt/xbl
[ -d $S ] || die "no $S"
U=$(grep -lx PARTNAME=xbootldr /sys/class/block/mmcblk*p*/uevent 2>/dev/null | head -1)
[ -n "$U" ] || die "no xbootldr partition"
N=$(basename "$(dirname "$U")")
D=/dev/$N
[ -b "/dev/${N%p*}boot0" ] || die "$D is not on the eMMC"
[ "$(cat /sys/class/block/$N/size)" = 524288 ] || die "$D is not the 256 MiB xbootldr"
grep -q "^$D " /proc/mounts && die "$D is mounted"
if [ "${FORMAT:-0}" = 1 ]; then
	sh /tmp/t/alt.sh mkfs.fat -F 32 -n XBOOTLDR $D 122880 | tail -1 || die "mkfs.fat failed"
fi
mkdir -p $X
mount -t vfat -o rw,noatime $D $X || die "cannot mount $D"
FS_KB=$(df -k $X | awk 'NR == 2 { print $2 }')
[ "$FS_KB" -lt 131072 ] || { umount $X; die "the filesystem ($FS_KB kB) reaches logwrap's area at 128 MiB: FORMAT=1"; }
(cd $S && find . -type f | sort) > /tmp/xbl.list
while read -r f; do
	mkdir -p "$X/$(dirname "$f")"
	cp "$S/$f" "$X/$f" || { umount $X; die "copy $f failed"; }
done < /tmp/xbl.list
sync
umount $X || die "umount failed"
mount -t vfat -o ro $D $X || die "cannot remount $D"
BAD=0
while read -r f; do
	a=$(sha256sum "$S/$f" | cut -d' ' -f1); b=$(sha256sum "$X/$f" | cut -d' ' -f1)
	if [ "$a" = "$b" ]; then echo "ok  $(echo $a | cut -c1-16) $f"; else echo "BAD $f"; BAD=1; fi
done < /tmp/xbl.list
echo "filesystem $FS_KB kB, $(df -k $X | awk 'NR == 2 { print $4 }') kB free"
find $X -type f | sed "s#^$X/#  #"
umount $X
[ $BAD = 0 ] || die "read-back mismatch"
echo "xbootldr written"
