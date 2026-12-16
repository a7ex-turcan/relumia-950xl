#!/bin/sh
# Charger input-limit governor and safety net (#11, owner-approved 16 Dec): raises the USB input
# limit to <target> mA (chg_icl.ko) and watches the battery every 5 s, on the phone itself (it
# works without USB). Needs qcom_pmi8994_fg loaded.
#   setsid sh chg-watch.sh [target=1500] [minutes=0 (no end)] [chg_icl.ko] < /dev/null > /dev/null 2>&1 &
# - battery >= 45.0 C: limit back to 500 mA; once <= 40.0 C again: back to <target>
# - battery > 4.40 V, health not Good, or a failed reading: 500 mA and exit (stays at 500)
# - window over (minutes > 0) or `touch /tmp/chg-watch.stop`: 500 mA and exit
# The hardware charger keeps the firmware's float voltage, charge current and temperature limits;
# the firmware programs 500 mA again on every boot. Log: /tmp/chg-watch.log (a line every 30 s and
# on every change; the last 2000 lines are kept).
TARGET=${1:-1500}; MIN=${2:-0}; KO=${3:-/tmp/t/chg_icl.ko}
P=/sys/class/power_supply/battery; U=/sys/class/power_supply/usb; LOG=/tmp/chg-watch.log
up() { cut -d' ' -f1 /proc/uptime; }
log() { echo "$(up) $*" >> $LOG; }
setlim() { rmmod chg_icl 2>/dev/null; insmod $KO ma=$1 2>> $LOG && LIM=$1 && log "limit set to $1 mA"; }
stop() { log "STOP: $1"; setlim 500; exit 0; }
rm -f /tmp/chg-watch.stop
log "governor: target $TARGET mA, window ${MIN} min (0 = none)"
LIM=500; HOT=0; n=0
end=$(( $(cut -d. -f1 /proc/uptime) + MIN * 60 ))
while :; do
	t=$(cat $P/temp); v=$(cat $P/voltage_now); i=$(cat $P/current_now); h=$(cat $P/health)
	l=$(cat $U/input_current_limit)
	{ [ -z "$t" ] || [ -z "$v" ]; } && stop "reading failed"
	[ "$v" -gt 4400000 ] && stop "battery $v uV > 4.40 V"
	[ "$h" != "Good" ] && stop "health $h"
	[ -e /tmp/chg-watch.stop ] && stop "stop file"
	[ "$MIN" -gt 0 ] && [ $(cut -d. -f1 /proc/uptime) -ge $end ] && stop "window of $MIN min over"
	if [ "$t" -ge 450 ] && [ $HOT = 0 ]; then
		HOT=1; log "HOT: battery $t dC, backing off"; setlim 500
	elif [ "$t" -le 400 ] && [ $HOT = 1 ]; then
		HOT=0; log "cool again: battery $t dC"
	fi
	[ $HOT = 0 ] && [ "$LIM" != "$TARGET" ] && setlim $TARGET
	if [ $((n % 6)) = 0 ]; then
		log "$(cat $P/capacity)% $((v / 1000)) mV $((i / 1000)) mA $t dC $h $(cat $P/status)" \
			"limit $LIM in force $((l / 1000)) online=$(cat $U/online)"
		[ $(wc -l < $LOG) -gt 2200 ] && tail -2000 $LOG > $LOG.tmp && mv $LOG.tmp $LOG
	fi
	n=$((n + 1)); sleep 5
done
