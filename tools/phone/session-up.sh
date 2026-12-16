#!/bin/sh
# Bring a freshly booted phone to the session baseline (BusyBox sh); every step is skipped when
# it is already in place, so it is safe to run again:
#  1. PMIC watchdog armed (pm8916_wdt + a 5 s feeder on /dev/watchdog1, 60 s timeout)
#  2. read-only battery/charger driver (qcom_pmi8994_fg, #11)
#  3. charger input-limit governor (chg-watch.sh, default 1200 mA; CHG_TARGET=500 leaves the
#     firmware's limit alone). Owner-approved 16 Dec; it backs off at 45 C and stops on anything
#     abnormal. 1200 mA is the most this PC port held under full load (1500 mA collapsed).
# Expects the modules in /tmp/t/mod and the scripts in /tmp/t (tools/session-up.sh pushes them).
M=/tmp/t/mod; T=${CHG_TARGET:-1200}
if ! ps | grep -v grep | grep -q 'watchdog .*/dev/watchdog1'; then
	grep -q '^pm8916_wdt ' /proc/modules || insmod $M/pm8916_wdt.ko || exit 1
	setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
	echo "PMIC watchdog armed"
fi
[ -d /sys/class/power_supply/battery ] || insmod $M/qcom_pmi8994_fg.ko || exit 1
if [ "$T" != 500 ] && ! ps | grep -v grep | grep -q 'chg-watch.sh'; then
	setsid sh /tmp/t/chg-watch.sh $T 0 $M/chg_icl.ko < /dev/null > /dev/null 2>&1 &
	echo "charger governor started, target $T mA"
	sleep 3
fi
sh /tmp/t/battery.sh
