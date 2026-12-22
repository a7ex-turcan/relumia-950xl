#!/bin/sh
# Bring up MSM8994 CAMSS + Rear 20 MP Sony IMX230 in the Linux shell (#16).
# Requires kernel with cityman-camss.dtsi (patches 0800-0804) and modules in /tmp/t/mod.
#
#   sh cam-up.sh [grab [out.raw] | tpg [out.raw]]
#
# Live 22 Dec 2026: 5344x4016 SRGGB12P (pRCC, 32,192,256 B/frame) via csiphy0
# (data-lanes <3 2 4 0>) -> csid0 -> ispif0 -> vfe0_rdi0 -> vfe_smmu -> /dev/video0.
set -e
M=/tmp/t/mod
CAP=/tmp/t/cam_cap
[ -x /tmp/t/cam-cap ] && CAP=/tmp/t/cam-cap

load_mod() {
	m=$1
	modname=$(echo "$m" | sed 's/\.ko$//; s/-/_/g')
	grep -q "^${modname} " /proc/modules && return 0
	[ -f "$M/$m" ] || { echo "missing $M/$m"; exit 1; }
	insmod "$M/$m"
}

for m in i2c-qcom-cci.ko leds-ms-hill.ko; do
	load_mod "$m"
done
# Let i2c-qcom-cci autosuspend after leds-ms-hill drops LVS1 so cci_init() runs
# fresh once ccs raises LVS1 (avoids master 1 queue 0 timeout on the first xfer).
i=0
while [ "$(cat /sys/devices/platform/soc@0/fda0c000.cci/power/runtime_status 2>/dev/null)" = active ] && [ $i -lt 15 ]; do
	sleep 0.1; i=$((i + 1))
done

for m in \
	mc.ko videodev.ko v4l2-async.ko v4l2-fwnode.ko v4l2-cci.ko \
	videobuf2-common.ko videobuf2-memops.ko videobuf2-dma-sg.ko videobuf2-v4l2.ko \
	ccs-pll.ko ccs.ko rohm-bu242xx.ko qcom-camss.ko; do
	load_mod "$m"
done

sleep 0.3
[ -c /dev/media0 ] || { echo "no /dev/media0"; dmesg | tail -15; exit 1; }
[ -x "$CAP" ] || { echo "cam-cap not found at $CAP (modules loaded OK)"; exit 0; }

# Link IMX230 -> csiphy0(1) -> csid0(10) -> ispif0(34) -> vfe0_rdi0(46) -> /dev/video0
$CAP link /dev/media0 1 1 10 0 1
$CAP link /dev/media0 10 1 34 0 1
$CAP link /dev/media0 34 1 46 0 1

find_subdev() {
	for d in /sys/class/video4linux/v4l-subdev*; do
		[ -f "$d/name" ] || continue
		case "$(cat "$d/name")" in
			$1) echo "/dev/$(basename "$d")"; return 0 ;;
		esac
	done
	return 1
}

SD_PHY=$(find_subdev 'msm_csiphy0')
SD_CSID=$(find_subdev 'msm_csid0')
SD_ISPIF=$(find_subdev 'msm_ispif0')
SD_VFE=$(find_subdev 'msm_vfe0_rdi0')
SD_PA=$(find_subdev '*pixel_array*')

$CAP sfmt "$SD_PHY"   0 5344 4016 0x3012
$CAP sfmt "$SD_CSID"  0 5344 4016 0x3012
$CAP sfmt "$SD_ISPIF" 0 5344 4016 0x3012
$CAP sfmt "$SD_VFE"   0 5344 4016 0x3012

case "${1:-}" in
	tpg)
		$CAP sctrl "$SD_PA" 0x009f0903 2
		$CAP grab /dev/video0 5344 4016 pRCC 2 "${2:--}"
		$CAP sctrl "$SD_PA" 0x009f0903 0
		;;
	grab)
		$CAP sctrl "$SD_PA" 0x009f0903 0
		$CAP sctrl "$SD_PA" 0x00980911 "${EXP:-2000}"
		$CAP sctrl "$SD_PA" 0x009e0903 "${GAIN:-256}"
		$CAP grab /dev/video0 5344 4016 pRCC "${NFRAMES:-2}" "${2:--}"
		;;
	*)
		echo "CAMSS + IMX230 ready ($SD_PA -> /dev/video0, 5344x4016 pRCC)"
		;;
esac
