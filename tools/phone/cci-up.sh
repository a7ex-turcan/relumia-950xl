#!/bin/sh
# The camera's I2C controller (CCI) in the Linux shell, RAM-only (#16, #17): applies
# tools/linux/dtso/cityman-cci.dtso with dtov, loads mainline i2c-qcom-cci, and looks for answers
# on both CCI buses with one-byte reads (register 0x00), nothing written to any chip.
#
#   tools/push.py out/day1-efi/modules/dtov.ko out/cci/i2c-qcom-cci.ko out/cci/reg_hold.ko /tmp/t/mod
#   tools/push.py out/day1-efi/dtbo/cityman-symbols.dtbo out/cci/cityman-cci.dtbo /lib/firmware/cityman
#   sh cci-up.sh [addresses]      (7-bit; default 0x30 0x28: Windows' qcFlash reads register 0x00
#                                  at 8-bit 0x60, then 0x50, for its flash IC's ID; "all" tries
#                                  0x08-0x77)
#
# Live (22 Dec, shell #141): with LVS1 on, CCI master 0 (i2c-6 here) has the rear flash IC at 0x30,
# ID 0x16 = Microsoft's "Hill" (Windows' dispatcher: 0x16 Hill, 0x12 Mansell, 0x03 Rosberg, 0xfe
# the PMIC); master 1 has an unknown chip at 0x3e (reads 0x00). Without LVS1 every transfer times
# out (the bus's pull-ups are on that rail).
#
# After session-up. Set boot-shell-once on XBOOTLDR first: a TrustZone reset (POFF 0x02) would
# otherwise boot Android. Never read CAMSS registers by hand (devmem): the CCI's clocks go off
# with its runtime PM, and an unclocked read hangs the bus.
M=/tmp/t/mod
FW=/lib/firmware/cityman
ADDRS="${*:-0x30 0x28}"
[ "$ADDRS" = all ] && ADDRS=$(i=8; while [ $i -le 119 ]; do printf '0x%02x ' $i; i=$((i + 1)); done)

for f in $M/dtov.ko $M/reg_hold.ko $M/i2c-qcom-cci.ko $FW/cityman-symbols.dtbo $FW/cityman-cci.dtbo; do
	[ -f $f ] || { echo "missing $f"; exit 1; }
done
grep -q '^dtov ' /proc/modules || insmod $M/dtov.ko || exit 1
grep -q '^reg_hold ' /proc/modules || insmod $M/reg_hold.ko || exit 1
[ -d /proc/device-tree/__symbols__ ] || echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply
if [ ! -d /proc/device-tree/soc@0/cci@fda0c000 ] && [ ! -d /proc/device-tree/soc/cci@fda0c000 ]; then
	echo cityman/cityman-cci.dtbo > /sys/module/dtov/parameters/apply || { echo "apply failed"; exit 1; }
fi
sleep 1
D=/sys/kernel/debug; [ -d $D/regulator ] || mount -t debugfs debugfs $D
echo "--- regulators"
grep -E ' lvs1 |cam-vio' $D/regulator/regulator_summary
grep -q '^i2c_qcom_cci ' /proc/modules || insmod $M/i2c-qcom-cci.ko || exit 1
sleep 1
echo "--- kernel"
dmesg | grep -iE 'cci|fda0c000|cam-vio|lvs1|reg.hold' | tail -8
B=""
for a in /sys/bus/i2c/devices/i2c-*; do
	n=$(cat $a/name 2>/dev/null)
	case "$n" in *CCI*|*cci*) B="$B ${a##*-}"; echo "bus ${a##*-}: $n";; esac
done
[ -n "$B" ] || { echo "no CCI buses"; exit 1; }
echo "--- one-byte reads of register 0x00"
for b in $B; do
	for x in $ADDRS; do
		r=$(i2ctransfer -f -y $b w1@$x 0x00 r1 2>&1)
		case "$r" in 0x*) echo "bus $b $x: answers, reg 0x00 = $r";; *) [ "${ALL_ERRORS:-0}" = 1 ] && echo "bus $b $x: $r";; esac
	done
done
echo "--- done (rmmod i2c_qcom_cci; rmmod dtov takes the overlay away)"
