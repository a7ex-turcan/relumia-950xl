#!/vendor/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# The charger's USB input limit (#51) and JEITA FCC/VFLOAT recovery (#34, #47) in Android.
# Owner-approved: ICL 1200 mA (22 Dec 2026), JEITA FCC/VFLOAT restoration (22 Dec 2026).
# - USB ICL (IL_CFG 0x13F2): 1200 mA on CDP/DCP, 500 mA on SDP/unknown/no USB or when hot/cool
# - JEITA FCC/VFLOAT (0x10F2/0x10F4, Microsoft UEFI ChargerApp bands):
#     10..45 C & Good (after cooling <=43 C): t3   = 2000 mA / 4350 mV
#     45..50 C or Warm:                       t4   =  950 mA / 4240 mV (ICL 500 mA)
#      0..10 C or Cool:                       t2   =  950 mA / 4350 mV (ICL 500 mA)
#     >=50 C or <0 C:                         min  =  300 mA / 4200 mV (ICL 500 mA)
#   Restores normal limits after a warm reboot without needing a cool reboot (#34/#47).
# - Hard stop: battery > 4.40 V, Overheat/Cold/Over voltage, or a failed reading/write:
#   ICL -> 500 mA, then idle for the rest of the boot.
# - debug.cityman.chg_ma: 500, 900 or 1200 (default 1200), 0 holds 500 mA.
# - /metadata/cityman/chg-off: disables the governor from the next boot on.
# - SIGTERM (shutdown): ICL -> 500 mA.
# State: debug.cityman.chg_state. Log: kernel log ("cityman-chg:").

P=/sys/class/power_supply/battery
U=/sys/class/power_supply/usb
MA=/sys/module/chg_icl/parameters/ma
JEITA=/sys/module/chg_icl/parameters/jeita
REGS=/sys/module/chg_icl/parameters/regs
log() { echo "cityman-chg: $*" > /dev/kmsg; }
ST=
state() { [ "$ST" = "$*" ] || { ST="$*"; setprop debug.cityman.chg_state "$*"; }; }
idle() { while :; do sleep 3600; done; }

if [ -e /metadata/cityman/chg-off ]; then
	log "off (/metadata/cityman/chg-off): the firmware's limits stay"
	state "off"
	idle
fi
case "$(getprop debug.cityman.chg_state)" in
stopped*) log "restarted after a stop: stays stopped"; idle ;;
esac

i=0
while [ ! -e $P/temp ] && [ $i -lt 60 ]; do sleep 1; i=$((i + 1)); done
[ -e /sys/module/chg_icl ] || insmod /vendor/lib/modules/chg_icl.ko || {
	log "insmod chg_icl failed"; state "stopped: no chg_icl"; idle; }

LIM=0
JBAND=
setlim() {
	[ "$LIM" = "$1" ] && return 0
	if echo "$1" > $MA 2>/dev/null; then
		LIM=$1; log "limit $1 mA ($2): $(cat $REGS)"
		return 0
	fi
	log "the write of $1 mA failed: $(cat $REGS)"
	return 1
}
setjeita() {
	[ "$JBAND" = "$1" ] && return 0
	if echo "$1" > $JEITA 2>/dev/null; then
		JBAND=$1; log "jeita $1 ($2): $(cat $REGS)"
		return 0
	fi
	log "the write of jeita $1 failed: $(cat $REGS)"
	return 1
}
give_up() {
	LIM=0; setlim 500 "stop"
	log "STOP: $1"; state "stopped: $1"; idle
}
trap 'LIM=0; setlim 500 "shutdown"; exit 0' TERM

log "governor up: battery limits $(($(cat $P/constant_charge_current_max) / 1000)) mA" \
	"$(($(cat $P/constant_charge_voltage_max) / 1000)) mV; $(cat $REGS)"
HOT=0; n=0; chg_prop=
while :; do
	read -r t < $P/temp 2>/dev/null || t=
	read -r v < $P/voltage_now 2>/dev/null || v=
	read -r h < $P/health 2>/dev/null || h=
	read -r on < $U/online 2>/dev/null || on=
	read -r utype < $U/usb_type 2>/dev/null || utype=
	type=${utype#*[}; type=${type%]*}
	{ [ -z "$t" ] || [ -z "$v" ] || [ -z "$h" ] || [ -z "$on" ]; } && give_up "a reading failed"
	[ "$v" -gt 4400000 ] && give_up "battery $((v / 1000)) mV > 4400"
	read -r r < $REGS 2>/dev/null || r=
	case "$r" in *"FCC_CFG "*) fc=${r#*FCC_CFG }; fc=${fc%% *} ;; *) fc= ;; esac
	case "$r" in *"FV_CFG "*) fv=${r#*FV_CFG }; fv=${fv%% *} ;; *) fv= ;; esac
	case "$h" in
	Good) ;;
	Warm|Cool) [ $HOT = 0 ] && log "health $h, $t dC: backing off"; HOT=1 ;;
	"Over voltage")
		# BAT_IF OV compares VBAT to VFLOAT_CFG; depressed VFLOAT (< 4350 mV, #47) causes
		# false OV on a normal cell. Allow JEITA recovery if real FG voltage is <= 4350 mV.
		if [ "$v" -le 4350000 ] && [ -n "$fv" ] && [ $((16#$fv & 63)) -lt 43 ]; then
			log "depressed FV_CFG $fv caused false OV at $((v / 1000)) mV; recovering JEITA"
		else
			give_up "health $h ($((v / 1000)) mV, FV_CFG $fv)"
		fi ;;
	*) give_up "health $h" ;;
	esac
	if [ "$t" -ge 450 ] || [ "$t" -lt 100 ]; then
		[ $HOT = 0 ] && log "battery $t dC: backing off"; HOT=1
	elif [ $HOT = 1 ] && [ "$t" -le 430 ] && [ "$t" -ge 120 ] && [ "$h" = Good ]; then
		HOT=0; log "normal temp again: $t dC"
	fi

	# Microsoft UEFI ChargerApp JEITA band (restores #34/#47 warm-boot lockout once safe)
	if [ "$t" -ge 500 ] || [ "$t" -lt 0 ]; then
		jwant=min; jwhy="temp $t dC"
	elif [ "$t" -ge 450 ] || [ "$h" = Warm ]; then
		jwant=t4; jwhy="warm $t dC"
	elif [ "$t" -lt 100 ] || [ "$h" = Cool ]; then
		jwant=t2; jwhy="cool $t dC"
	elif [ $HOT = 1 ]; then
		jwant=t4; jwhy="cooling $t dC"
	else
		jwant=t3; jwhy="normal $t dC"
	fi
	# Detect external/firmware drift in FCC_CFG or FV_CFG and re-apply
	case "$jwant" in
	t3) ef=25; ev=43 ;; t4) ef=10; ev=37 ;; t2) ef=10; ev=43 ;; min) ef=0; ev=35 ;;
	esac
	if [ -n "$fc" ] && [ -n "$fv" ]; then
		if [ $((16#$fc & 31)) != "$ef" ] || [ $((16#$fv & 63)) != "$ev" ]; then
			JBAND=
		fi
	fi
	setjeita "$jwant" "$jwhy" || give_up "jeita $jwant failed"

	if [ $((n % 3)) = 0 ] || [ -z "$chg_prop" ]; then
		chg_prop=$(getprop debug.cityman.chg_ma)
	fi
	want=$chg_prop; why="debug.cityman.chg_ma"
	case "$want" in 500|900|1200) ;; 0) want=500 ;; *) want=1200; why="target" ;; esac
	[ "$on" = 1 ] || { want=500; why="no USB"; }
	case "$type" in CDP|DCP) ;; *) [ "$on" = 1 ] && { want=500; why="port $type"; } ;; esac
	[ $HOT = 1 ] && { want=500; why="hot"; }
	# IL_CFG's code (bits 4:0) against the limit set: something else rewriting it is logged and
	# undone (#51 asks what moved the input limit in Android)
	case "$r" in *"IL_CFG "*) c=${r#*IL_CFG }; c=${c%% *} ;; *) c= ;; esac
	case "$LIM" in 500) e=4 ;; 900) e=9 ;; 1200) e=13 ;; *) e= ;; esac
	if [ -n "$e" ] && [ -n "$c" ] && [ $((16#$c & 31)) != "$e" ]; then
		log "IL_CFG is $c, not code $e ($LIM mA): $r"; LIM=0
	fi
	setlim $want "$why" || give_up "the write of $want mA failed"
	state "$LIM mA ($why), jeita $JBAND"

	if [ $((n % 60)) = 0 ]; then
		read -r cap < $P/capacity 2>/dev/null || cap=0
		read -r cur < $P/current_now 2>/dev/null || cur=0
		read -r icl < $U/input_current_limit 2>/dev/null || icl=0
		log "$cap% $((v / 1000)) mV $((cur / 1000)) mA $t dC" \
			"$h, $type online=$on, limit $LIM, in force $((icl / 1000)), jeita $JBAND"
	fi
	n=$((n + 1))
	if [ $HOT = 0 ] && [ "$h" = Good ] && [ "$t" -lt 430 ] && [ "$t" -ge 120 ] && [ "$v" -le 4370000 ]; then
		sleep 10 &
	else
		sleep 5 &
	fi
	wait $!
done
