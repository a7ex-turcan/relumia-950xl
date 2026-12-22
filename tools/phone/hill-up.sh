#!/bin/sh
# The rear flash through its driver (tools/phone/kmod/hill_led), RAM-only (#17): dtov applies
# cityman-cci.dtso and cityman-hill.dtso, then i2c-qcom-cci and hill_led load (reg_hold is not
# loaded: the driver holds LVS1 only while the torch is on).
#
#   tools/push.py out/day1-efi/modules/dtov.ko out/cci/i2c-qcom-cci.ko out/cci/hill_led.ko /tmp/t/mod
#   tools/push.py out/day1-efi/dtbo/cityman-symbols.dtbo out/cci/cityman-cci.dtbo out/cci/cityman-hill.dtbo /lib/firmware/cityman
#   sh hill-up.sh [max_on_ms]     (default 5000 for tests; 0 = no limit)
#   echo 1 > /sys/bus/i2c/drivers/hill-led/*/torch      (0 off)
#
# Unload: rmmod hill_led i2c_qcom_cci dtov.
M=/tmp/t/mod
FW=/lib/firmware/cityman
for f in $M/dtov.ko $M/i2c-qcom-cci.ko $M/hill_led.ko $FW/cityman-symbols.dtbo $FW/cityman-cci.dtbo $FW/cityman-hill.dtbo; do
	[ -f $f ] || { echo "missing $f"; exit 1; }
done
grep -q '^dtov ' /proc/modules || insmod $M/dtov.ko || exit 1
[ -d /proc/device-tree/__symbols__ ] || echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply
[ -d /proc/device-tree/soc@0/cci@fda0c000 ] || echo cityman/cityman-cci.dtbo > /sys/module/dtov/parameters/apply || exit 1
[ -d /proc/device-tree/soc@0/cci@fda0c000/i2c-bus@0/flash-led@30 ] || echo cityman/cityman-hill.dtbo > /sys/module/dtov/parameters/apply || exit 1
grep -q '^i2c_qcom_cci ' /proc/modules || insmod $M/i2c-qcom-cci.ko || exit 1
grep -q '^hill_led ' /proc/modules || insmod $M/hill_led.ko max_on_ms=${1:-5000} || exit 1
sleep 1
dmesg | grep -iE 'hill|cci|dtov' | tail -5
ls -d /sys/bus/i2c/drivers/hill-led/*-0030 2>/dev/null || { echo "no hill device bound"; exit 1; }
