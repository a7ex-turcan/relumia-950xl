#!/bin/sh
# Charger input-limit and JEITA governor (#11, #34, #47; owner-approved 16 Dec & 22 Dec):
# raises the USB input limit to <target> mA and restores Microsoft's UEFI JEITA FCC/VFLOAT
# bands through chg_icl.ko, watching the battery every 5 s on the phone itself.
#   setsid sh chg-watch.sh [target=1200] [minutes=0 (no end)] [chg_icl.ko] < /dev/null > /dev/null 2>&1 &
# (500, 900 or 1200: chg_icl refuses anything else; 1500 collapsed the PC's port, 16 Dec)
# - battery >= 45.0 C or < 10.0 C: ICL 500 mA, JEITA t4/t2 (or min at >=50 C / <0 C);
#   once 12.0..43.0 C & Good: JEITA t3 (2000 mA / 4350 mV) and ICL <target>
# - battery > 4.40 V, health not Good/Warm/Cool, or a failed reading: 500 mA and exit
# - window over (minutes > 0) or `touch /tmp/chg-watch.stop`: 500 mA and exit
# Log: /tmp/chg-watch.log (a line every 30 s and on every change; last 2000 lines kept).
TARGET=${1:-1200}; MIN=${2:-0}; KO=${3:-/tmp/t/chg_icl.ko}
P=/sys/class/power_supply/battery; U=/sys/class/power_supply/usb; LOG=/tmp/chg-watch.log
MA=/sys/module/chg_icl/parameters/ma; JEITA=/sys/module/chg_icl/parameters/jeita
up() { cut -d' ' -f1 /proc/uptime; }
log() { echo "$(up) $*" >> $LOG; }
load_mod() { [ -e /sys/module/chg_icl ] || insmod $KO 2>> $LOG; }
setlim() {
	if [ -e $MA ]; then
		echo "$1" > $MA 2>> $LOG && LIM=$1 && log "limit set to $1 mA"
	else
		rmmod chg_icl 2>/dev/null; insmod $KO ma=$1 2>> $LOG && LIM=$1 && log "limit set to $1 mA"
	fi
}
setjeita() {
	[ -e $JEITA ] || return 0
	[ "$JBAND" = "$1" ] && return 0
	echo "$1" > $JEITA 2>> $LOG && JBAND=$1 && log "jeita set to $1"
}
stop() { log "STOP: $1"; setlim 500; exit 0; }
rm -f /tmp/chg-watch.stop
log "governor: target $TARGET mA, window ${MIN} min (0 = none)"
load_mod
LIM=500; JBAND=; HOT=0; n=0
end=$(( $(cut -d. -f1 /proc/uptime) + MIN * 60 ))
while :; do
	t=$(cat $P/temp); v=$(cat $P/voltage_now); i=$(cat $P/current_now); h=$(cat $P/health)
	l=$(cat $U/input_current_limit)
	{ [ -z "$t" ] || [ -z "$v" ]; } && stop "reading failed"
	[ "$v" -gt 4400000 ] && stop "battery $v uV > 4.40 V"
	case "$h" in
	Good) ;;
	Warm|Cool) [ $HOT = 0 ] && log "health $h, $t dC: backing off"; HOT=1; [ "$LIM" != 500 ] && setlim 500 ;;
	"Over voltage")
		# False OV from depressed VFLOAT_CFG (#47) when real cell voltage <= 4350 mV
		if [ "$v" -le 4350000 ] && [ -e $JEITA ]; then
			log "depressed VFLOAT caused false OV at $((v / 1000)) mV; recovering JEITA"
			JBAND=
		else
			stop "health $h ($((v / 1000)) mV)"
		fi ;;
	*) stop "health $h" ;;
	esac
	[ -e /tmp/chg-watch.stop ] && stop "stop file"
	[ "$MIN" -gt 0 ] && [ $(cut -d. -f1 /proc/uptime) -ge $end ] && stop "window of $MIN min over"
	if [ "$t" -ge 450 ] || [ "$t" -lt 100 ]; then
		if [ $HOT = 0 ]; then
			HOT=1; log "TEMP: battery $t dC, backing off"; setlim 500
		fi
	elif [ "$t" -le 430 ] && [ "$t" -ge 120 ] && [ "$h" = "Good" ] && [ $HOT = 1 ]; then
		HOT=0; log "normal temp again: battery $t dC"
	fi
	if [ "$t" -ge 500 ] || [ "$t" -lt 0 ]; then
		setjeita min
	elif [ "$t" -ge 450 ] || [ "$h" = "Warm" ] || [ $HOT = 1 ]; then
		setjeita t4
	elif [ "$t" -lt 100 ] || [ "$h" = "Cool" ]; then
		setjeita t2
	else
		setjeita t3
	fi
	[ $HOT = 0 ] && [ "$LIM" != "$TARGET" ] && setlim $TARGET
	if [ $((n % 6)) = 0 ]; then
		log "$(cat $P/capacity)% $((v / 1000)) mV $((i / 1000)) mA $t dC $h $(cat $P/status)" \
			"limit $LIM in force $((l / 1000)) jeita ${JBAND:-fw} online=$(cat $U/online)"
		[ $(wc -l < $LOG) -gt 2200 ] && tail -2000 $LOG > $LOG.tmp && mv $LOG.tmp $LOG
	fi
	n=$((n + 1)); sleep 5
done
