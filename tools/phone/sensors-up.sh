#!/bin/sh
# Sensors (#13), BusyBox sh on the phone: load the IIO core and the sensor drivers (modules), then
# print one reading of every channel of every IIO device.
#   sh sensors-up.sh [moddir]          default /tmp/t/mod
#   sh sensors-up.sh read              only print the readings again
# BLSP1 I2C5 (i2c-2): AK09912 magnetometer 0x0c (ak8975), ZPA2326 barometer 0x5c (polled), and the
# IMU at 0x68, an InvenSense ICM-20x4x (inv_icm20x4x, patch 0200). BLSP2 I2C1 (i2c-4): QPDS-T900
# prox/ALS 0x39 (tsl2772, as "avago,apds9930"). Run it with the PMIC watchdog armed (new drivers):
#   insmod pm8916_wdt.ko; setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
MOD=${1:-/tmp/t/mod}
if [ "$1" != read ]; then
	if [ -z "$(ps | grep -v grep | grep 'watchdog .*/dev/watchdog1')" ]; then
		echo "refusing: PMIC watchdog feeder not running (see the header)"; exit 2
	fi
	ld() { grep -q "^$(echo $1 | tr - _) " /proc/modules || insmod "$MOD/$1.ko" || echo "insmod $1 failed"; }
	for m in industrialio kfifo_buf industrialio-triggered-buffer inv_icm20x4x \
		ak8975 zpa2326 zpa2326_i2c tsl2772; do ld $m; done
	sleep 1
	dmesg | grep -iE "iio|icm|inv_|ak09|ak8975|zpa|tsl2772|apds" | tail -15
fi
for d in /sys/bus/iio/devices/iio:device*; do
	[ -e "$d/name" ] || continue
	echo "== $(basename $d) $(cat $d/name) ($(basename $(readlink -f $d/..)))"
	for f in $d/in_*_raw $d/in_*_input $d/in_*_scale $d/in_*_offset; do
		[ -e "$f" ] && echo "  $(basename $f) $(cat $f 2>&1)"
	done
done
