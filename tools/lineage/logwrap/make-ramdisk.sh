#!/bin/bash
# Android's ramdisk + an LZ4-legacy overlay holding /cityman/init = logwrap (logwrap.c), for a
# debugging kexec with rdinit=/cityman/init added to the command line (#8). Run as builder in the
# relumia-build distro, after compiling logwrap into out/logwrap:
#   MSYS_NO_PATHCONV=1 wsl.exe -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/logwrap/make-ramdisk.sh
# Output: ~/android-boot/logwrap/{ramdisk.img,cmdline.txt}; copy them to out/android-boot/logwrap/.
set -e
R=/mnt/d/Projects/relumia-950xl
H=/home/builder/cityman-24.0/out/host/linux-x86/bin
W=$(mktemp -d)
O=$HOME/android-boot/logwrap
mkdir -p $W/ov/cityman $O
cp $R/out/logwrap $W/ov/cityman/init
chmod 755 $W/ov/cityman/init
(cd $W/ov && find cityman | sort | $H/toybox cpio -o -H newc -R 0:0 > $W/overlay.cpio)
$H/lz4 -l -12 -f -q $W/overlay.cpio $W/overlay.cpio.lz4
cat $R/out/android-boot/xbootldr/cityman/android/ramdisk.img $W/overlay.cpio.lz4 > $O/ramdisk.img
printf '%s rdinit=/cityman/init\n' "$(tr -d '\n' < $R/out/android-boot/cmdline.txt)" > $O/cmdline.txt
$H/lz4 -dc $O/ramdisk.img | $H/toybox cpio -t | grep -qx cityman/init
rm -rf $W
sha256sum $O/ramdisk.img $O/cmdline.txt
