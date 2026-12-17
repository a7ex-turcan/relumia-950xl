#!/bin/bash
# After a build: gather what the phone needs into ~/android-boot in the distro (#8, #29); builder
# cannot write to D: (drvfs), so the PC copies the small files to out/android-boot/ afterwards:
#   xbootldr/  the XBOOTLDR partition's files: the kernel, the DTB, ramdisk.img, the recovery ramdisk,
#              and systemd-boot entries (loader/entries/lineage*.conf)
#   cmdline.txt, SHA256SUMS
#   super.img  raw (unsparsed), for tools/write_block.py super: 6 GiB, but mostly holes on ext4
#              (on D: it would take all 6 GiB); Windows reads it as
#              \\wsl.localhost\relumia-build\home\builder\android-boot\super.img
# As builder in relumia-build:
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/make-boot-files.sh
set -euo pipefail
SRC="${SRC:-$HOME/cityman-24.0}"
P="$SRC/out/target/product/cityman"
K="$SRC/device/microsoft/cityman-kernel"
O="$HOME/android-boot"
rm -rf "$O"
mkdir -p "$O/xbootldr/cityman/android" "$O/xbootldr/loader/entries"
A="$O/xbootldr/cityman/android"
cp "$K/vmlinuz.efi" "$K/cityman.dtb" "$A/"
cp "$P/ramdisk.img" "$A/ramdisk.img"
[ -f "$P/ramdisk-recovery.img" ] && cp "$P/ramdisk-recovery.img" "$A/ramdisk-recovery.img"
# the command line the build used (BoardConfig.mk's BOARD_KERNEL_CMDLINE)
cd "$SRC"
source build/envsetup.sh >/dev/null
lunch "lineage_cityman-$(sed -n 's/^aosp_target_release=//p' vendor/lineage/vars/aosp_target_release)-userdebug" >/dev/null
CMDLINE=$(get_build_var BOARD_KERNEL_CMDLINE)
echo "$CMDLINE" > "$O/cmdline.txt"
VER=$(get_build_var LINEAGE_VERSION)
cat > "$O/xbootldr/loader/entries/lineage.conf" <<EOT
title      LineageOS $VER
sort-key   20-lineage
linux      /cityman/android/vmlinuz.efi
initrd     /cityman/android/ramdisk.img
devicetree /cityman/android/cityman.dtb
options    $CMDLINE
EOT
if [ -f "$A/ramdisk-recovery.img" ]; then
cat > "$O/xbootldr/loader/entries/lineage-recovery.conf" <<EOT
title      LineageOS $VER recovery
sort-key   21-lineage-recovery
linux      /cityman/android/vmlinuz.efi
initrd     /cityman/android/ramdisk-recovery.img
devicetree /cityman/android/cityman.dtb
options    $CMDLINE
EOT
fi
# super.img: raw, as it is written to the partition (holes where the sparse image has none)
S="$O"
if file "$P/super.img" | grep -q "Android sparse"; then
	"$SRC/out/host/linux-x86/bin/simg2img" "$P/super.img" "$S/super.img"
else
	cp --sparse=always "$P/super.img" "$S/super.img"
fi
(cd "$S" && sha256sum super.img) > "$O/SHA256SUMS"
cd "$O"
sha256sum xbootldr/cityman/android/* xbootldr/loader/entries/* >> SHA256SUMS
ls -la "$O" "$A"
du -h "$S/super.img"
