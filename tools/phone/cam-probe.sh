#!/bin/sh
# Power a camera module up as Windows does and look for its sensor on the CCI (#16), RAM-only.
# Pushed to /tmp/t: this script; to /tmp/t/mod: dtov.ko, i2c-qcom-cci.ko, cam_power.ko
# (tools/phone/kmod/cam_power); to /lib/firmware/cityman: cityman-symbols.dtbo and the module's
# overlay (cityman-camrear.dtbo). Needs a shell kernel with the CCI in its DT (#143+).
#   sh cam-probe.sh [camrear [camfront ...]]
#                               power the modules up (in that order; the front camera's ACPI
#                               device depends on the rear one's), scan both CCI masters with pure reads (no
#                               register pointer write), read the SMIA/CCS identification registers
#                               of every address not known before, power it down, unload everything
# The CCI's pull-ups are on LVS1, so nothing answers before the module's supplies are up: the
# addresses known with LVS1 alone (22 Dec, a full scan) are the Hill flash at 0x30 on master 0 and
# an unknown 0x3e on master 1. Pure reads only for the scan: a 16-bit register pointer written to
# an 8-bit device (the Hill flash) would write its register 0, so only new addresses get the 16-bit
# pointer writes of the identification reads.
OVS=${*:-camrear}
M=/tmp/t/mod
cur() { echo $(( $(cat /sys/class/power_supply/battery/current_now) / 1000 )); }
scan() {	# scan <bus>: the 7-bit addresses that ACK a one-byte read
	for a in $(seq 8 119); do
		x=$(printf '0x%02x' $a)
		i2ctransfer -f -y $1 r1@$x >/dev/null 2>&1 && printf '%s ' $x
	done
}
rd() {	# rd <bus> <addr> <reg16> <n>: n bytes from a 16-bit register address
	i2ctransfer -f -y $1 w2@$2 $(( ($3 >> 8) & 0xff )) $(( $3 & 0xff )) r$4 2>&1
}
grep -q i2c_qcom_cci /proc/modules || insmod $M/i2c-qcom-cci.ko || exit 1
sleep 1
BUSES=$(ls -d /sys/bus/platform/devices/fda0c000.cci/i2c-* | sed 's/.*i2c-//' | tr '\n' ' ')
echo "CCI buses: $BUSES"
KNOWN="0x30 0x3e"
echo "current before: $(cur) mA"
grep -q '^dtov ' /proc/modules || insmod $M/dtov.ko
echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply 2>/dev/null
for OV in $OVS; do
	echo cityman/cityman-$OV.dtbo > /sys/module/dtov/parameters/apply || exit 1
done
insmod $M/cam_power.ko
sleep 1
dmesg | grep cam-power | tail -8
echo "current powered: $(cur) mA"
for b in $BUSES; do
	after=$(scan $b); echo "bus $b after: $after"
	for x in $after; do
		case " $KNOWN " in *" $x "*) continue ;; esac
		echo "  $x: model 0x0000: $(rd $b $x 0 2)  rev 0x0002: $(rd $b $x 2 1)  mfr 0x0003: $(rd $b $x 3 1)"
		# the CCI reads at most 8 bytes at a time
		for r in 0 8 16 24 32 40 48 56; do
			echo "  $x: $(printf '0x%04x' $r): $(rd $b $x $r 8)"
		done
	done
done
rmmod cam_power
dmesg | grep cam-power | tail -1
rmmod dtov
rmmod i2c_qcom_cci
echo "current after: $(cur) mA"
