#!/bin/bash
# After a build: gather what the phone needs into ~/android-boot in the distro (#8, #29); builder
# cannot write to D: (drvfs), so the PC copies the small files to out/android-boot/ afterwards:
#   xbootldr/  the XBOOTLDR partition's files, in cityman/android: Image, ramdisk.img and cmdline.txt,
#              which the Linux shell's initramfs boots with kexec_file_load when the boot menu's
#              LineageOS entry passes cityman.boot=android (#29; this firmware's systemd-boot never
#              finds XBOOTLDR, so it holds no boot entries); also vmlinuz.efi and the DTB (an EFI
#              boot of Android's kernel) and the recovery ramdisk. On the phone:
#              tools/phone/xbootldr-sync.sh
#   cmdline.txt, SHA256SUMS
#   super.img  raw (unsparsed), for tools/write_block.py super: 6 GiB, but mostly holes on ext4
#              (on D: it would take all 6 GiB); Windows reads it as
#              \\wsl.localhost\relumia-build\home\builder\android-boot\super.img
#              After a verified write: tools/lineage/super-written.sh, which keeps it as ~/super-live.img,
#              the --base of the next write_block.py (only the changed MiB are written)
# As builder in relumia-build:
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/make-boot-files.sh
set -euo pipefail
SRC="${SRC:-$HOME/cityman-24.0}"
P="$SRC/out/target/product/cityman"
K="$SRC/device/microsoft/cityman-kernel"
O="$HOME/android-boot"
# ~/super-live.img (a hard link to the image last written, tools/lineage/super-written.sh) survives this.
# Until 17 Dec the old super.img moved to ~/super-prev.img here, and a build that was never written
# took the place of the one the phone held: two rebuilds of the same tree differ in their bytes.
rm -rf "$O"
mkdir -p "$O/xbootldr/cityman/android"
A="$O/xbootldr/cityman/android"
cp "$K/Image" "$K/vmlinuz.efi" "$K/cityman.dtb" "$A/"
cp "$P/ramdisk.img" "$A/ramdisk.img"
[ -f "$P/ramdisk-recovery.img" ] && cp "$P/ramdisk-recovery.img" "$A/ramdisk-recovery.img"
# the command line the build used (BoardConfig.mk's BOARD_KERNEL_CMDLINE)
cd "$SRC"
source build/envsetup.sh >/dev/null
lunch "lineage_cityman-$(sed -n 's/^aosp_target_release=//p' vendor/lineage/vars/aosp_target_release)-userdebug" >/dev/null
CMDLINE=$(get_build_var BOARD_KERNEL_CMDLINE)
echo "$CMDLINE" > "$O/cmdline.txt"
cp "$O/cmdline.txt" "$A/cmdline.txt"
# super.img: raw, as it is written to the partition (holes where the sparse image has none)
S="$O"
if file "$P/super.img" | grep -q "Android sparse"; then
	"$SRC/out/host/linux-x86/bin/simg2img" "$P/super.img" "$S/super.img"
else
	cp --sparse=always "$P/super.img" "$S/super.img"
fi
(cd "$S" && sha256sum super.img) > "$O/SHA256SUMS"
cd "$O"
sha256sum xbootldr/cityman/android/* >> SHA256SUMS
ls -la "$O" "$A"
du -h "$S/super.img"
