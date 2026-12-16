#!/bin/sh
# Safety net while the USB input current limit is raised (#11, owner-approved 16 Dec, attended):
# logs the battery every 5 s and puts the limit back to the firmware's 500 mA (chg_icl.ko ma=500)
# when the battery reaches 45.0 C, exceeds 4.40 V, reports any health but Good, a reading fails,
# or the window ends. Runs on the phone, so it works without USB. Needs qcom_pmi8994_fg loaded.
#   setsid sh chg-watch.sh [minutes=30] [chg_icl.ko=/tmp/t/chg_icl.ko] < /dev/null > /dev/null 2>&1 &
# Log: /tmp/chg-watch.log. Start it before raising the limit.
MIN=${1:-30}; KO=${2:-/tmp/t/chg_icl.ko}
P=/sys/class/power_supply/battery; U=/sys/class/power_supply/usb; LOG=/tmp/chg-watch.log
up() { cut -d' ' -f1 /proc/uptime; }
revert() {
	echo "$(up) REVERT: $1" >> $LOG
	rmmod chg_icl 2>/dev/null
	insmod $KO ma=500 >> $LOG 2>&1
	echo "$(up) limit now $(( $(cat $U/input_current_limit) / 1000 )) mA" >> $LOG
	exit 0
}
echo "$(up) watch $MIN min" >> $LOG
end=$(( $(cut -d. -f1 /proc/uptime) + MIN * 60 ))
while [ $(cut -d. -f1 /proc/uptime) -lt $end ]; do
	t=$(cat $P/temp); v=$(cat $P/voltage_now); i=$(cat $P/current_now); h=$(cat $P/health)
	echo "$(up) $(cat $P/capacity)% $((v / 1000)) mV $((i / 1000)) mA $t dC $h $(cat $P/status)" \
		"icl=$(( $(cat $U/input_current_limit) / 1000 )) online=$(cat $U/online)" >> $LOG
	[ -z "$t" ] || [ -z "$v" ] && revert "reading failed"
	[ "$t" -ge 450 ] && revert "battery $t dC >= 45.0 C"
	[ "$v" -gt 4400000 ] && revert "battery $v uV > 4.40 V"
	[ "$h" != "Good" ] && revert "health $h"
	sleep 5
done
revert "window of $MIN min over"
