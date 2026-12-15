#!/bin/sh
# Thermal throttling check (issue #19): SHA-256 stress on all 8 CPUs with the given cpufreq
# governor, logging once per second: uptime, hottest CPU zone, both policies' frequency and
# both cooling states. Backstop independent of the kernel: above LIMIT C both policies are
# forced to powersave and the run ends. Usage: sh thermal-test.sh <seconds> [governor] [limit_C]
d=$(dirname "$0"); dur=${1:-60}; gov=${2:-performance}; limit=${3:-95}
C=/sys/devices/system/cpu/cpufreq
for p in 0 4; do echo $gov > $C/policy$p/scaling_governor; done
sh "$d/stress.sh" "0 1 2 3 4 5 6 7" 100000 > /tmp/thermal.stress &
sp=$!
t_end=$(( $(cut -d. -f1 /proc/uptime) + dur )); backstop=0; tmax=0
while [ "$(cut -d. -f1 /proc/uptime)" -lt $t_end ]; do
  hot=0; for z in /sys/class/thermal/thermal_zone*; do
    case $(cat $z/type) in cpu*) t=$(( $(cat $z/temp) / 1000 )); [ $t -gt $hot ] && hot=$t;; esac
  done
  [ $hot -gt $tmax ] && tmax=$hot
  cs=""; for c in /sys/class/thermal/cooling_device*; do cs="$cs$(cat $c/cur_state)"; done
  echo "$(cut -d' ' -f1 /proc/uptime) cpu_max=$hot a53=$(cat $C/policy0/scaling_cur_freq) a57=$(cat $C/policy4/scaling_cur_freq) cdev=$cs"
  if [ $hot -gt $limit ]; then backstop=1; break; fi
  sleep 1
done
for p in 0 4; do echo powersave > $C/policy$p/scaling_governor; done
touch /tmp/stress.stop; wait $sp; rm -f /tmp/stress.stop
echo "$(tail -1 /tmp/thermal.stress | sed 's/ tmax=.*//') gov=$gov tmax=$tmax backstop=$backstop"
for p in 0 4; do echo userspace > $C/policy$p/scaling_governor; echo 768000 > $C/policy$p/scaling_setspeed; done
