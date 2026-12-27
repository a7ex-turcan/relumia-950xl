#!/bin/bash
# Put the Lumia 950 XL into the LineageOS 24.0 tree (#8): the device tree, the msm8994 SoC files for
# qcom-common, our patches to the tree's sources, the Android kernel and its modules, and the firmware. Run as builder in relumia-build,
# after tools/lineage/sync.sh and an ANDROID=1 kernel build (tools/linux/docker-build.sh):
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/setup-tree.sh
# Copies, not symlinks: Soong wants the sources on the tree's own filesystem. Safe to run again.
# rsync by content (--checksum) without keeping the repo's mtimes (no -t): a changed file gets the
# time of the copy, so ninja rebuilds what depends on it. With -a a file edited before the last
# build but synced after it kept an older mtime than its output and was skipped (17 Dec).
SYNC="rsync -rlp --checksum --delete"
set -euo pipefail
REPO="${REPO:-/mnt/d/Projects/relumia-950xl}"
ASSETS="${ASSETS:-/mnt/d/Projects/relumia-950xl}"
SRC="${SRC:-$HOME/cityman-24.0}"
cd "$SRC"

echo "== device/microsoft/cityman"
mkdir -p device/microsoft
$SYNC "$REPO/android/device/microsoft/cityman/" device/microsoft/cityman/

echo "== device/mainline/qcom-common/soc/msm8994 (not upstream)"
$SYNC "$REPO/android/qcom-common/soc/msm8994/" device/mainline/qcom-common/soc/msm8994/

echo "== source patches (android/patches/<project>/*.patch, applied once, in name order)"
# Each directory under android/patches mirrors a project path in the tree, and its patches are a
# stack. The applied part is the longest first k whose reverses, last to first, apply to a scratch
# copy of the files they touch (a patch alone may not reverse once a later one touches its lines);
# the rest is applied in order. A patch that applies neither way stops the setup (the project
# moved on).
PATCHES="$REPO/android/patches"
if [ -d "$PATCHES" ]; then
	find "$PATCHES" -name '*.patch' | sed "s|^$PATCHES/||; s|/[^/]*\$||" | sort -u | while read -r proj; do
		set -- "$PATCHES/$proj"/*.patch
		n=$#
		files=$(cat "$@" | sed -n 's|^+++ b/||p' | sed 's/[[:space:]].*//' | sort -u)
		k=$n
		while [ $k -gt 0 ]; do
			T=$(mktemp -d)
			for f in $files; do
				[ -e "$proj/$f" ] && { mkdir -p "$T/$(dirname "$f")"; cp "$proj/$f" "$T/$f"; }
			done
			ok=1; i=$k
			while [ $i -ge 1 ]; do
				eval pf=\${$i}
				(cd "$T" && git apply --reverse "$pf" 2>/dev/null) || { ok=0; break; }
				i=$((i - 1))
			done
			rm -rf "$T"
			[ $ok = 1 ] && break
			k=$((k - 1))
		done
		i=1
		for pf in "$@"; do
			if [ $i -le $k ]; then
				echo "   $proj: $(basename "$pf") (already applied)"
			elif git -C "$proj" apply --check "$pf"; then
				git -C "$proj" apply "$pf"
				echo "   $proj: $(basename "$pf") applied"
			else
				echo "!! $proj: $(basename "$pf") does not apply" >&2
				exit 1
			fi
			i=$((i + 1))
		done
	done || exit 1
fi

echo "== device/microsoft/cityman-kernel (out/android-kernel)"
K="$REPO/out/android-kernel"
D=device/microsoft/cityman-kernel
rm -rf "$D"
mkdir -p "$D/modules"
cp "$K/Image" "$K/vmlinuz.efi" "$K/cityman.dtb" "$K/kernel.config" "$D/"
for ko in "$K"/modules/*.ko; do
	case "$(basename "$ko" .ko)" in
	# our test and probe modules (tools/phone/kmod), never on Android (chg_icl is: the charger's
	# input limit, loaded by cityman-chg-watch.sh, #51)
	pll_relock|gpu_probe|mdp_ats|mdss_probe|ocmem_lock|ocmem_regs|rpm_probe|smmu_probe|socver) continue ;;
	# audio and modem bring-up tools: DT overlays, raw TrustZone calls, MI2S clocks, APR pings
	dtov|lpass_share|dma_carve|mi2s_clk|q6_ping|slim_id) continue ;;
	# the ADSP reset hunt (#44): kprobes, IMEM reads, a held CX vote
	pas_meta|imem_dump|tz_irqmon|cx_hold) continue ;;
	# the always-on display probes (#49): DCS commands by hand, LAB/IBB writes
	dcs_send|labibb) continue ;;
	# the rear flash and camera test modules (#16, #17): in-tree leds-ms-hill and ccs replace them
	reg_hold|hill_led|cam_power) continue ;;
	# the IMU is an ICM-20x4x (inv_icm20x4x), not the MPU6500 the DT's compatible names
	inv-mpu6050|inv-mpu6050-i2c) continue ;;
	esac
	cp "$ko" "$D/modules/"
done
echo "   $(ls "$D/modules" | wc -l) modules, kernel $(sha256sum "$D/vmlinuz.efi" | cut -c1-16)"

echo "== vendor/microsoft/cityman (firmware + modem helpers; local only, never committed)"
V=vendor/microsoft/cityman
rm -rf "$V"
mkdir -p "$V/firmware/ath10k/QCA6174/hw3.0" "$V/firmware/qca" "$V/firmware/cityman" "$V/bin"
W="$ASSETS/dumps/w10m/firmware"
cp "$ASSETS/out/fw/ath10k/QCA6174/hw3.0/firmware-6.bin" "$ASSETS/out/fw/ath10k/QCA6174/hw3.0/board-2.bin" \
	"$V/firmware/ath10k/QCA6174/hw3.0/"
cp "$W/bdwlan30.bin" "$V/firmware/ath10k/QCA6174/hw3.0/board.bin"     # W10M board data (#12)
cp "$W/rampatch_tlv_3.2.tlv" "$V/firmware/qca/rampatch_00440302.bin"   # BT (#12)
cp "$W/nvm_tlv_3.2.bin" "$V/firmware/qca/nvm_00440302.bin"
cp "$W/qcadsp8994.mbn" "$V/firmware/cityman/qcadsp8994.mbn"             # the ADSP (#14), unmodified
cp "$W/qcvss8994.mbn" "$V/firmware/cityman/qcvss8994.mbn"               # Venus video codec (#42), unmodified
cp "$W/qcdsp28994.mbn" "$V/firmware/cityman/qcdsp28994.mbn"             # the MSS (#18), unmodified
dd if="$W/qcdsp1v28994.mbn" of="$V/firmware/cityman/mba.b00" bs=4096 skip=1 status=none  # MSS MBA (#18)
cp "$ASSETS/tools/modem/out/rmtfs" "$V/bin/cityman-rmtfs"               # RAM-only EFS server (#18)
cp "$ASSETS/tools/modem/out/qmi-peek" "$V/bin/cityman-qmi-peek"         # DPM/DMS low-power helper (#18)
chmod 0755 "$V/bin/cityman-rmtfs" "$V/bin/cityman-qmi-peek"
cat > "$V/Android.bp" << 'EOF'
cc_prebuilt_binary {
    name: "cityman-rmtfs",
    srcs: ["bin/cityman-rmtfs"],
    vendor: true,
    strip: { none: true },
    check_elf_files: false,
}

cc_prebuilt_binary {
    name: "cityman-qmi-peek",
    srcs: ["bin/cityman-qmi-peek"],
    vendor: true,
    strip: { none: true },
    check_elf_files: false,
}
EOF
# the Adreno microcode comes from external/linux-firmware-mainline (linux_firmware_qcom-a420)
{
	echo "# Generated by tools/lineage/setup-tree.sh"
	echo "PRODUCT_COPY_FILES += \\"
	(cd "$V" && find firmware -type f | sort) | while read -r f; do
		echo "    $V/$f:\$(TARGET_COPY_OUT_VENDOR)/$f \\"
	done
	echo ""
} > "$V/cityman-vendor.mk"
echo "   $(grep -c TARGET_COPY_OUT_VENDOR "$V/cityman-vendor.mk") firmware files"

METRO="${METRO_REPO:-$(dirname "$REPO")/metro-reborn}"
M=vendor/microsoft/cityman-metro
if [ -f "$METRO/bootanimation/bootanimation.zip" ]; then
	echo "== vendor/microsoft/cityman-metro (Lineage METRO bootanimation + suite; local only)"
	rm -rf "$M"
	mkdir -p "$M"
	cp "$METRO/bootanimation/bootanimation.zip" "$M/bootanimation.zip"
	METRO_PKGS=""
	cat > "$M/Android.bp" << 'EOF'
// Generated by tools/lineage/setup-tree.sh from metro-reborn
EOF
	stage_apk() {
		local name="$1" src="$2" priv="$3" winlibs="$4" ovr="${5:-}"
		if [ -f "$src" ]; then
			cp "$src" "$M/${name}.apk"
			{
				cat << EOF

android_app_import {
    name: "${name}",
    apk: "${name}.apk",
    presigned: true,
    preprocessed: true,
    product_specific: true,
    privileged: ${priv},
EOF
				if [ -n "$ovr" ]; then
					echo "    overrides: ["
					for o in $ovr; do
						echo "        \"${o}\","
					done
					echo "    ],"
				fi
				if [ "$winlibs" = "true" ]; then
					cat << 'EOF'
    optional_uses_libs: [
        "androidx.window.extensions",
        "androidx.window.sidecar",
    ],
EOF
				fi
				cat << 'EOF'
    dex_preopt: {
        enabled: true,
    },
}
EOF
			} >> "$M/Android.bp"
			METRO_PKGS="${METRO_PKGS} ${name}"
		fi
	}
	stage_apk "MetroLauncher"   "$METRO/launcher/app/build/outputs/apk/release/app-release.apk"         "false" "true"
	stage_apk "MetroCamera"     "$METRO/camera/build/outputs/apk/release/camera-release.apk"            "false" "true"  "Aperture ApertureLensLauncher"
	stage_apk "MetroKeyboard"   "$METRO/keyboard/build/outputs/apk/release/keyboard-release.apk"        "false" "false"
	stage_apk "MetroClock"      "$METRO/clock/build/outputs/apk/release/clock-release.apk"              "false" "true"  "DeskClock"
	stage_apk "MetroPhone"      "$METRO/phone/build/outputs/apk/release/phone-release.apk"              "false" "true"  "Dialer"
	stage_apk "MetroIris"       "$METRO/iris/build/outputs/apk/release/iris-release.apk"                "false" "true"
	stage_apk "MetroSettings"   "$METRO/settings/build/outputs/apk/release/settings-release.apk"        "true"  "true"
	stage_apk "MetroMusic"      "$METRO/music/build/outputs/apk/release/music-release.apk"              "false" "true"  "Twelve"
	stage_apk "MetroMessages"   "$METRO/messages/build/outputs/apk/release/messages-release.apk"        "false" "true"  "messaging"
	stage_apk "MetroSetup"      "$METRO/setup/build/outputs/apk/release/setup-release.apk"              "true"  "true"
	stage_apk "MetroPhotos"     "$METRO/photos/build/outputs/apk/release/photos-release.apk"            "false" "true"  "Glimpse"
	stage_apk "MetroPeople"     "$METRO/people/build/outputs/apk/release/people-release.apk"            "false" "true"  "Contacts"
	stage_apk "MetroCalendar"   "$METRO/calendar/build/outputs/apk/release/calendar-release.apk"        "false" "true"  "Etar"
	stage_apk "MetroWeather"    "$METRO/weather/build/outputs/apk/release/weather-release.apk"          "false" "true"
	stage_apk "MetroCalculator" "$METRO/calculator/build/outputs/apk/release/calculator-release.apk"    "false" "true"  "ExactCalculator"
	stage_apk "MetroRecorder"   "$METRO/recorder/build/outputs/apk/release/recorder-release.apk"        "false" "true"  "Recorder"
	cat > "$M/privapp-permissions-metro.xml" << 'EOF'
<?xml version="1.0" encoding="utf-8"?>
<permissions>
    <privapp-permissions package="io.github.a7exturcan.metrosettings">
        <permission name="android.permission.WRITE_SECURE_SETTINGS"/>
    </privapp-permissions>
    <privapp-permissions package="io.github.a7exturcan.metrosetup">
        <permission name="android.permission.WRITE_SECURE_SETTINGS"/>
    </privapp-permissions>
</permissions>
EOF
	{
		echo "# Generated by tools/lineage/setup-tree.sh"
		echo "PRODUCT_COPY_FILES += \\"
		echo "    $M/privapp-permissions-metro.xml:\$(TARGET_COPY_OUT_PRODUCT)/etc/permissions/privapp-permissions-metro.xml"
		if [ -n "$METRO_PKGS" ]; then
			echo "PRODUCT_PACKAGES +=$METRO_PKGS"
			echo "PRODUCT_DEXPREOPT_SPEED_APPS +=$METRO_PKGS"
		fi
	} > "$M/cityman-metro.mk"
	echo "   staged bootanimation.zip +$METRO_PKGS"
fi
