#!/bin/sh
# Step a cpufreq policy through frequencies with the userspace governor; after each step print
# what cpufreq reports, the rail voltage read back from the PMIC, the clock measured on a CPU of
# that cluster (mhz), and the hottest TSENS sensor. Usage: sh cpufreq-test.sh <policy> <kHz ...>
# policy0 = A53 (CPU0-3, rail S8), policy4 = A57 (CPU4-7, rail S11).
d=$(dirname "$0"); pol=$1; shift
P=/sys/devices/system/cpu/cpufreq/policy$pol
case $pol in 0) cpu=1; rail=s8;; 4) cpu=5; rail=s11;; esac
for r in /sys/class/regulator/regulator.*; do [ "$(cat $r/name)" = $rail ] && R=$r; done
echo userspace > $P/scaling_governor
for f in "$@"; do
  echo "$f" > $P/scaling_setspeed
  echo "policy$pol set=$f cur=$(cat $P/scaling_cur_freq) $rail=$(cat $R/microvolts) measured=$(taskset -c $cpu $d/mhz | tr -d '\n') $(sh $d/tsens.sh | cut -d' ' -f2)"
done
