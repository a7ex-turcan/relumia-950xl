#!/bin/sh
# Bring up MSM8994 interconnect scaling (#41) RAM-only in the Linux shell via DT overlay.
#
# Expected files on the phone:
#   /tmp/t/icc/            : dtov.ko, icc-smd-rpm.ko, qnoc-msm8994.ko
#   /lib/firmware/cityman/ : cityman-symbols.dtbo, cityman-icc.dtbo
set -u

M=/tmp/t/icc
FW=/lib/firmware/cityman

[ -f "$FW/cityman-icc.dtbo" ] || { echo "ERROR: missing $FW/cityman-icc.dtbo"; exit 1; }

for m in dtov icc-smd-rpm qnoc-msm8994; do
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

echo "--- applying cityman-icc.dtbo"
[ -d /proc/device-tree/__symbols__ ] || echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply
if [ ! -d /proc/device-tree/soc@0/interconnect@fc380000 ]; then
	echo cityman/cityman-icc.dtbo > /sys/module/dtov/parameters/apply || { echo "ERROR: dtov apply cityman-icc.dtbo failed"; exit 1; }
fi
sleep 1

echo "--- dmesg (icc / qnoc / rpm)"
dmesg | grep -iE 'icc|qnoc|interconnect|smd_rpm|fc380000|fc460000|fc468000|fc470000|fc478000|fc480000' | tail -30

echo "--- mmssnoc / ocmem clocks"
grep -iE 'mmssnoc|axi_clk_src|ocmem' /sys/kernel/debug/clk/clk_summary 2>/dev/null | cut -c1-90

echo "--- interconnect_summary (first 40 lines)"
head -40 /sys/kernel/debug/interconnect/interconnect_summary 2>/dev/null || echo "no debugfs interconnect_summary"
