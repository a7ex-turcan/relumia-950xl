#!/bin/bash
set -euo pipefail

# Runs inside Docker container relumia-950xl-builder (--cpus=2 --memory=2g)
# Expects /src = unpacked Linux source tree, /repo = relumia-950xl repo root, /build = out-of-tree build dir

SRC=${SRC:-/src}
REPO=${REPO:-/repo}
BUILD=${BUILD:-/build}
OUT=${OUT:-/repo/out/day1-efi}
JOBS=${JOBS:-2}

mkdir -p "$BUILD" "$OUT"

echo "=== 1. Building minimal BusyBox arm64 initramfs ==="
INITRAMFS_DIR="$BUILD/initramfs"
rm -rf "$INITRAMFS_DIR"
mkdir -p "$INITRAMFS_DIR"/{bin,sbin,usr/bin,usr/sbin,proc,sys,dev,tmp,run,mnt,etc,var/lib/misc}

cp /bin/busybox "$INITRAMFS_DIR/bin/busybox"
chmod 0755 "$INITRAMFS_DIR/bin/busybox"
# Verify it is aarch64 static
file "$INITRAMFS_DIR/bin/busybox"

cp "$REPO/tools/linux/initramfs/init" "$INITRAMFS_DIR/init"
# Strip any Windows CRLF just in case
sed -i 's/\r$//' "$INITRAMFS_DIR/init"
chmod 0755 "$INITRAMFS_DIR/init"

# Pre-create essential /bin/sh symlink so #!/bin/sh scripts work
ln -sf busybox "$INITRAMFS_DIR/bin/sh"

(cd "$INITRAMFS_DIR" && find . -print0 | cpio --null -ov --format=newc 2>/dev/null) > "$BUILD/initramfs.cpio"
ls -lh "$BUILD/initramfs.cpio"

echo "=== 2. Configuring minimal arm64 kernel for cityman ==="
export ARCH=arm64
export CROSS_COMPILE=aarch64-linux-gnu-

make -C "$SRC" O="$BUILD/kbuild" allnoconfig
cp "$REPO/tools/linux/cityman_day1.config" "$BUILD/kbuild/day1.fragment"
sed -i 's/\r$//' "$BUILD/kbuild/day1.fragment"
echo "CONFIG_INITRAMFS_SOURCE=\"$BUILD/initramfs.cpio\"" >> "$BUILD/kbuild/day1.fragment"

"$SRC/scripts/kconfig/merge_config.sh" -m -O "$BUILD/kbuild" "$BUILD/kbuild/.config" "$BUILD/kbuild/day1.fragment"
make -C "$SRC" O="$BUILD/kbuild" olddefconfig

# Sanity check critical symbols
echo "=== Critical Kconfig check ==="
grep -E '^CONFIG_(EFI_STUB|EFI_ZBOOT|KERNEL_ZSTD|ACPI|FB_EFI|FONT_TER16x32|MMC_BLOCK_MINORS|MMC_SDHCI_MSM|USB_DWC3_QCOM|USB_DWC3_GADGET|USB_CONFIGFS_RNDIS|QCOM_WDT|MSM_GCC_8994|PINCTRL_MSM8994|SPMI_MSM_PMIC_ARB|REGULATOR_QCOM_SMD_RPM|CHARGER|BATTERY_QCOM)=' "$BUILD/kbuild/.config" || true

echo "=== 3. Compiling vmlinuz.efi + msm8994-msft-lumia-octagon-cityman.dtb (-j$JOBS) ==="
make -C "$SRC" O="$BUILD/kbuild" -j"$JOBS" vmlinuz.efi qcom/msm8994-msft-lumia-octagon-cityman.dtb

echo "=== 4. Exporting artifacts to $OUT ==="
cp "$BUILD/kbuild/arch/arm64/boot/vmlinuz.efi" "$OUT/vmlinuz.efi"
cp "$BUILD/kbuild/arch/arm64/boot/dts/qcom/msm8994-msft-lumia-octagon-cityman.dtb" "$OUT/cityman.dtb"
cp /usr/lib/systemd/boot/efi/systemd-bootaa64.efi "$OUT/BOOTAA64.EFI"
cp "$BUILD/kbuild/.config" "$OUT/kernel.config"

ls -lh "$OUT/vmlinuz.efi" "$OUT/cityman.dtb" "$OUT/BOOTAA64.EFI"
sha256sum "$OUT/vmlinuz.efi" "$OUT/cityman.dtb" "$OUT/BOOTAA64.EFI"
echo "=== DONE ==="
