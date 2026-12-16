#!/bin/sh
# Battery and charger state from the read-only PMI8994 fuel gauge driver (#11, patch 0203), BusyBox sh.
#   sh battery.sh        two lines: charge, voltage (OCV), current (+ = charging), temperature,
#                        status, health; then the USB input and the firmware's charge limits
# Loads the module first if there is no battery supply yet (FG_KO overrides its path).
P=/sys/class/power_supply/battery
U=/sys/class/power_supply/usb
[ -d $P ] || insmod ${FG_KO:-/tmp/t/mod/qcom_pmi8994_fg.ko} || exit 1
c=$(cat $P/capacity); v=$(cat $P/voltage_now); o=$(cat $P/voltage_ocv)
i=$(cat $P/current_now); t=$(cat $P/temp)
echo "battery: ${c}% $((v / 1000)) mV (OCV $((o / 1000)) mV) $((i / 1000)) mA $((t / 10)).$((t % 10)) C" \
	"$(cat $P/status) ($(cat $P/charge_type)), health $(cat $P/health)"
echo "charger: usb online=$(cat $U/online) type $(sed 's/.*\[\(.*\)\].*/\1/' $U/usb_type)" \
	"input limit $(( $(cat $U/input_current_limit) / 1000 )) mA;" \
	"limits $(( $(cat $P/constant_charge_current_max) / 1000 )) mA," \
	"$(( $(cat $P/constant_charge_voltage_max) / 1000 )) mV, term $(( $(cat $P/charge_term_current) / 1000 )) mA"
