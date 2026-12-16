#!/bin/sh
# Battery state from the read-only PMI8994 fuel gauge driver (#11, patch 0203), BusyBox sh.
#   sh battery.sh        one line: charge, voltage (OCV), current (+ = charging), temperature
# Loads the module first if there is no battery supply yet (FG_KO overrides its path).
P=/sys/class/power_supply/battery
[ -d $P ] || insmod ${FG_KO:-/tmp/t/mod/qcom_pmi8994_fg.ko} || exit 1
c=$(cat $P/capacity); v=$(cat $P/voltage_now); o=$(cat $P/voltage_ocv)
i=$(cat $P/current_now); t=$(cat $P/temp); s=$(cat $P/status)
echo "battery: ${c}% $((v / 1000)) mV (OCV $((o / 1000)) mV) $((i / 1000)) mA $((t / 10)).$((t % 10)) C $s"
