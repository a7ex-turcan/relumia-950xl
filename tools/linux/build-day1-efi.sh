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

# cityman-kexec (#29): boots Android from XBOOTLDR with kexec_file_load. Static, built against the
# kernel tree's nolibc (no C library in the initramfs).
aarch64-linux-gnu-gcc -Os -static -nostdlib -fno-stack-protector -Wall \
	-include "$SRC/tools/include/nolibc/nolibc.h" \
	-o "$INITRAMFS_DIR/bin/cityman-kexec" "$REPO/tools/linux/initramfs/cityman-kexec.c" -lgcc
aarch64-linux-gnu-strip "$INITRAMFS_DIR/bin/cityman-kexec"
ls -l "$INITRAMFS_DIR/bin/cityman-kexec"

(cd "$INITRAMFS_DIR" && find . -print0 | cpio --null -ov --format=newc 2>/dev/null) > "$BUILD/initramfs.cpio"
ls -lh "$BUILD/initramfs.cpio"

echo "=== 1b. Applying repo kernel patches (tools/linux/patches/*.patch) ==="
# $SRC is a persisted volume, so patching must be idempotent and survive a patch
# being edited or removed. Every file the patch set touches is rebuilt in a scratch
# tree from a pristine copy (saved on first sight as <file>.relumia-pristine) plus
# all patches in order, then copied into $SRC only if it differs, so an unchanged
# patch set triggers no recompiles. Files an earlier patch set modified but the
# current one no longer touches are restored. A file a patch creates (absent from
# the pristine tree) is marked <file>.relumia-new and deleted again once no patch
# creates it. Applied before configuring so a patch may add Kconfig symbols.
shopt -s nullglob
PATCHES=("$REPO"/tools/linux/patches/*.patch)
shopt -u nullglob
PTMP=$(mktemp -d)
TOUCHED=$(for p in "${PATCHES[@]}"; do sed -n 's#^+++ b/\([^[:space:]]*\).*#\1#p' "$p" | tr -d '\r'; done | sort -u)
for f in $TOUCHED; do
	mkdir -p "$PTMP/$(dirname "$f")"
	[ -f "$SRC/$f.relumia-new" ] && continue
	if [ ! -f "$SRC/$f.relumia-pristine" ] && [ ! -f "$SRC/$f" ]; then
		mkdir -p "$SRC/$(dirname "$f")"; : > "$SRC/$f.relumia-new"; continue
	fi
	[ -f "$SRC/$f.relumia-pristine" ] || cp -p "$SRC/$f" "$SRC/$f.relumia-pristine"
	cp "$SRC/$f.relumia-pristine" "$PTMP/$f"
done
for p in "${PATCHES[@]}"; do
	echo "  + $(basename "$p")"
	sed 's/\r$//' "$p" | patch -d "$PTMP" -p1 --no-backup-if-mismatch -s
done
for f in $TOUCHED; do
	cmp -s "$PTMP/$f" "$SRC/$f" || { cp "$PTMP/$f" "$SRC/$f"; echo "  ~ updated $f"; }
done
while IFS= read -r -d '' pf; do
	f=${pf#"$SRC/"}; f=${f%.relumia-pristine}
	printf '%s\n' "$TOUCHED" | grep -qxF "$f" && continue
	cmp -s "$pf" "$SRC/$f" || { cp "$pf" "$SRC/$f"; echo "  - restored pristine $f"; }
done < <(find "$SRC" -name '*.relumia-pristine' -print0)
while IFS= read -r -d '' nf; do
	f=${nf#"$SRC/"}; f=${f%.relumia-new}
	printf '%s\n' "$TOUCHED" | grep -qxF "$f" && continue
	rm -f "$SRC/$f" "$nf"; echo "  - removed patch-created $f"
done < <(find "$SRC" -name '*.relumia-new' -print0)
rm -rf "$PTMP"

echo "=== 2. Configuring minimal arm64 kernel for cityman ==="
export ARCH=arm64
export CROSS_COMPILE=aarch64-linux-gnu-

make -C "$SRC" O="$BUILD/kbuild" allnoconfig
cp "$REPO/tools/linux/cityman_day1.config" "$BUILD/kbuild/day1.fragment"
# ANDROID=1: Android's kernel requirements (#8), after ours so that theirs win where both set a
# symbol. Off by default: that kernel is ~6.5 MB, more than EFIESP holds next to Windows' files (#29).
if [ "${ANDROID:-0}" = 1 ]; then
	echo "=== + tools/linux/android.config (ANDROID=1) ==="
	cat "$REPO/tools/linux/android.config" >> "$BUILD/kbuild/day1.fragment"
fi
sed -i 's/\r$//' "$BUILD/kbuild/day1.fragment"
# The Linux shell is built into its kernel. Android's kernel gets none: its ramdisk comes from the
# boot loader (or kexec), and a built-in one would be unpacked underneath it.
if [ "${ANDROID:-0}" = 1 ]; then
	echo 'CONFIG_INITRAMFS_SOURCE=""' >> "$BUILD/kbuild/day1.fragment"
else
	echo "CONFIG_INITRAMFS_SOURCE=\"$BUILD/initramfs.cpio\"" >> "$BUILD/kbuild/day1.fragment"
fi

"$SRC/scripts/kconfig/merge_config.sh" -m -O "$BUILD/kbuild" "$BUILD/kbuild/.config" "$BUILD/kbuild/day1.fragment"
make -C "$SRC" O="$BUILD/kbuild" olddefconfig

# Sanity check critical symbols
echo "=== Critical Kconfig check ==="
grep -E '^CONFIG_(EFI_STUB|EFI_ZBOOT|KERNEL_ZSTD|ACPI|FB_EFI|FONT_TER16x32|MMC_BLOCK_MINORS|MMC_SDHCI_MSM|USB_DWC3_QCOM|USB_DWC3_GADGET|USB_CONFIGFS_RNDIS|QCOM_WDT|MSM_GCC_8994|PINCTRL_MSM8994|SPMI_MSM_PMIC_ARB|REGULATOR_QCOM_SMD_RPM|PHY_QCOM_QUSB2|PHY_QCOM_QMP_USB_MSM8994|CHARGER|BATTERY_QCOM)=' "$BUILD/kbuild/.config" || true

echo "=== 2b. Injecting repo device-tree overlays (tools/linux/dts/*.dtsi) ==="
# Each overlay is one subsystem's DT additions (see docs/multi-agent.md numbering).
# We copy it into the kernel qcom/ dir and append a single #include to the
# cityman .dts, after its base includes. Idempotent: the include is added at
# most once, so repeated incremental builds stay correct.
QDIR="$SRC/arch/arm64/boot/dts/qcom"
CITYMAN_DTS="$QDIR/msm8994-msft-lumia-octagon-cityman.dts"
shopt -s nullglob
for ov in "$REPO"/tools/linux/dts/*.dtsi; do
	bn=$(basename "$ov")
	cp "$ov" "$QDIR/$bn"
	sed -i 's/\r$//' "$QDIR/$bn"
	if ! grep -qF "#include \"$bn\"" "$CITYMAN_DTS"; then
		printf '\n#include "%s"\n' "$bn" >> "$CITYMAN_DTS"
		echo "  + injected #include \"$bn\" into cityman.dts"
	else
		echo "  = #include \"$bn\" already present"
	fi
done
shopt -u nullglob

echo "=== 3. Compiling vmlinuz.efi + msm8994-msft-lumia-octagon-cityman.dtb (-j$JOBS) ==="
make -C "$SRC" O="$BUILD/kbuild" -j"$JOBS" vmlinuz.efi qcom/msm8994-msft-lumia-octagon-cityman.dtb

# Brand-new drivers are built as modules for their first RAM-only tests (CLAUDE.md rule 7):
# the kernel boots without them, and they are pushed to the phone and insmod'ed by hand.
rm -rf "$OUT/modules"
if grep -q '^CONFIG_MODULES=y' "$BUILD/kbuild/.config"; then
	echo "=== 3b. Compiling modules ==="
	make -C "$SRC" O="$BUILD/kbuild" -j"$JOBS" modules
	mkdir -p "$OUT/modules"
	# only what this config builds (modules.order): a driver that went built-in leaves its old .ko
	# in the build dir (pm8916_wdt, 17 Dec)
	sed 's/\.k\?o$/.ko/' "$BUILD/kbuild/modules.order" | while read -r m; do
		cp "$BUILD/kbuild/$m" "$OUT/modules/"
	done
	# Out-of-tree tool modules (tools/phone/kmod/*), built in a scratch copy against this kernel
	for d in "$REPO"/tools/phone/kmod/*/; do
		[ -f "$d/Makefile" ] || continue
		KM=$(mktemp -d); cp -r "$d". "$KM/"
		make -C "$SRC" O="$BUILD/kbuild" M="$KM" modules
		cp "$KM"/*.ko "$OUT/modules/"; rm -rf "$KM"
	done
	ls -l "$OUT/modules"
	# Modules the shell's initramfs loads itself (init): the fuel gauge, for the battery check before
	# LineageOS (#45), and the PMIC watchdog, armed across the jump into it (#46). The cpio again
	# with this build's modules, and the kernel linked again around it
	INITRAMFS_MODULES="qcom_pmi8994_fg.ko pm8916_wdt.ko"
	if [ "${ANDROID:-0}" != 1 ]; then
		echo "=== 3b2. $INITRAMFS_MODULES into the initramfs, kernel linked again ==="
		mkdir -p "$INITRAMFS_DIR/lib/modules"
		for m in $INITRAMFS_MODULES; do cp "$OUT/modules/$m" "$INITRAMFS_DIR/lib/modules/"; done
		(cd "$INITRAMFS_DIR" && find . -print0 | cpio --null -ov --format=newc 2>/dev/null) > "$BUILD/initramfs.cpio"
		ls -lh "$BUILD/initramfs.cpio"
		make -C "$SRC" O="$BUILD/kbuild" -j"$JOBS" vmlinuz.efi
	fi
fi

echo "=== 3c. DT overlays for RAM-only tests (tools/linux/dtso/*.dtso -> $OUT/dtbo) ==="
# Applied to the running kernel by tools/phone/kmod/dtov. The DTB on EFIESP has no __symbols__,
# so cityman-symbols.dtbo carries them: the same source compiled with -@, its /__symbols__ node
# wrapped as a plain node for "/". It matches the live tree only while the DTB matches EFIESP's.
rm -rf "$OUT/dtbo"; mkdir -p "$OUT/dtbo"
DTC="$BUILD/kbuild/scripts/dtc/dtc"
DTMP="$BUILD/kbuild/arch/arm64/boot/dts/qcom/.msm8994-msft-lumia-octagon-cityman.dtb.dts.tmp"
"$DTC" -q -@ -I dts -O dts -o "$BUILD/cityman-sym.dts" "$DTMP"
{
	printf '/dts-v1/;\n/plugin/;\n\n&{/} {\n'
	awk '/^\t__symbols__ \{/ { on = 1 } on { print } on && /^\t\};/ { exit }' "$BUILD/cityman-sym.dts"
	printf '};\n'
} > "$BUILD/cityman-symbols.dtso"
"$DTC" -q -I dts -O dtb -o "$OUT/dtbo/cityman-symbols.dtbo" "$BUILD/cityman-symbols.dtso"
shopt -s nullglob
for so in "$REPO"/tools/linux/dtso/*.dtso; do
	bn=$(basename "$so" .dtso)
	sed 's/\r$//' "$so" > "$BUILD/$bn.dtso"
	cpp -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I "$SRC/include" -I "$SRC/arch/arm64/boot/dts" \
		-I "$SRC/scripts/dtc/include-prefixes" -o "$BUILD/$bn.dtso.pp" "$BUILD/$bn.dtso"
	"$DTC" -@ -I dts -O dtb -o "$OUT/dtbo/$bn.dtbo" "$BUILD/$bn.dtso.pp"
done
shopt -u nullglob
ls -l "$OUT/dtbo"

echo "=== 4. Exporting artifacts to $OUT ==="
cp "$BUILD/kbuild/arch/arm64/boot/vmlinuz.efi" "$OUT/vmlinuz.efi"
# The plain Image: Android's build wants it as TARGET_PREBUILT_KERNEL (tools/lineage/stage-kernel.sh),
# and a new Linux shell kernel is tried RAM-only by kexec from the running one first (#29)
cp "$BUILD/kbuild/arch/arm64/boot/Image" "$OUT/Image"
cp "$BUILD/kbuild/arch/arm64/boot/dts/qcom/msm8994-msft-lumia-octagon-cityman.dtb" "$OUT/cityman.dtb"
cp /usr/lib/systemd/boot/efi/systemd-bootaa64.efi "$OUT/BOOTAA64.EFI"
cp "$BUILD/kbuild/.config" "$OUT/kernel.config"

ls -lh "$OUT/vmlinuz.efi" "$OUT/cityman.dtb" "$OUT/BOOTAA64.EFI"
sha256sum "$OUT/vmlinuz.efi" "$OUT/cityman.dtb" "$OUT/BOOTAA64.EFI"
echo "=== DONE ==="
