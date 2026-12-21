#!/bin/sh
# Bring up Qualcomm Venus hardware video codec (#42) RAM-only in the Linux shell.
# Run ONLY AFTER display-up.sh AND gpu-up.sh (so MDSS has powered up and TrustZone
# already has its secure SMMU page-table pool from GPU bind, avoiding the 0035 reset).
#
# Expected files on the phone:
#   /tmp/t/venus/  : kernel modules (dtov, mc, videodev, v4l2-*, videobuf2-*, mdt_loader, venus-*)
#   /lib/firmware/cityman/ : cityman-symbols.dtbo, cityman-venus.dtbo, qcvss8994.mbn
set -u

M=/tmp/t/venus
FW=/lib/firmware/cityman

grep -q '^msm ' /proc/modules || { echo "ERROR: msm not loaded — run display-up.sh + gpu-up.sh first"; exit 1; }
dmesg | grep -q 'iommu sec: pgtable' || { echo "ERROR: TZ SMMU pgtable pool not initialized yet — run gpu-up.sh (NOGL=1) first"; exit 1; }
[ -f "$FW/qcvss8994.mbn" ] || { echo "ERROR: missing $FW/qcvss8994.mbn"; exit 1; }
[ -f "$FW/cityman-venus.dtbo" ] || { echo "ERROR: missing $FW/cityman-venus.dtbo"; exit 1; }

MODS_BASE="dtov mc videodev v4l2-dv-timings videobuf2-common videobuf2-memops videobuf2-dma-contig videobuf2-v4l2 v4l2-mem2mem mdt_loader"
for m in $MODS_BASE; do
	n=$(echo "$m" | tr - _)
	grep -q "^$n " /proc/modules && continue
	if [ -f "$M/$m.ko" ]; then
		insmod "$M/$m.ko" || { echo "ERROR: insmod $m.ko failed"; exit 1; }
	elif [ -f "/tmp/t/mod/$m.ko" ]; then
		insmod "/tmp/t/mod/$m.ko" || { echo "ERROR: insmod /tmp/t/mod/$m.ko failed"; exit 1; }
	else
		echo "ERROR: missing $m.ko"
		exit 1
	fi
done

echo "--- step 1: applying cityman-venus.dtbo (venus_iommu probe only, venus-core not loaded yet)"
[ -d /proc/device-tree/__symbols__ ] || echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply
if [ ! -d /proc/device-tree/soc/video-codec@fdc00000 ]; then
	echo cityman/cityman-venus.dtbo > /sys/module/dtov/parameters/apply || { echo "ERROR: dtov apply cityman-venus.dtbo failed"; exit 1; }
fi
sleep 1
echo "--- step 1 ok; dmesg tail:"
dmesg | grep -iE 'dtov|venus|fdc8c000|fdc00000|iommu' | tail -15

echo "--- step 2: insmod venus-core, venus-dec, venus-enc"
for m in venus-core venus-dec venus-enc; do
	n=$(echo "$m" | tr - _)
	grep -q "^$n " /proc/modules && continue
	insmod "$M/$m.ko" || { echo "ERROR: insmod $m.ko failed"; exit 1; }
done

sleep 2
echo "--- /dev/video*"
ls -la /dev/video* 2>/dev/null || echo "none"
for v in /sys/class/video4linux/video*; do
	[ -e "$v/name" ] && echo "  $(basename "$v"): $(cat "$v/name")"
done
echo "--- dmesg (venus / iommu / firmware)"
dmesg | grep -iE 'venus|fdc00000|fdc8c000|qcvss|v4l2|iommu' | tail -40
echo "--- genpd (venus)"
grep -iE 'venus|vddcx' /sys/kernel/debug/pm_genpd/pm_genpd_summary 2>/dev/null | head -12
echo "--- clk (venus)"
grep -iE 'venus|vcodec' /sys/kernel/debug/clk/clk_summary 2>/dev/null | cut -c1-90
