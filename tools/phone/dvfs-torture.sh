#!/bin/sh
# DVFS under load (issue #19): SHA-256 stress on all 8 CPUs while both cpufreq policies hop
# between their frequencies every ~0.2 s. Thermal guard: if any TSENS sensor passes LIMIT C,
# both policies are pinned to their lowest frequency and hopping stops.
# The hop lists (env HOPS0 for the A53, HOPS4 for the A57, in kHz) jump between PLL0 L values,
# so almost every hop relocks a PLL (clk-cpu-8994); they cycle independently.
# CPUS (default all 8) picks the CPUs that run the stress.
# Usage: [CPUS="1 5"] [HOPS0="..."] [HOPS4="..."] sh dvfs-torture.sh <seconds> [limit_C]
d=$(dirname "$0"); dur=${1:-30}; limit=${2:-80}
HOPS0=${HOPS0:-384000 1555200 672000 1248000 960000 1478400 768000 864000 1344000}
HOPS4=${HOPS4:-384000 1958400 633600 1728000 960000 1824000 768000 1440000 864000 1632000 1248000 1536000}
n0=$(echo $HOPS0 | wc -w); n4=$(echo $HOPS4 | wc -w)
C=/sys/devices/system/cpu/cpufreq
for p in 0 4; do echo userspace > $C/policy$p/scaling_governor; done
CPUS=${CPUS:-0 1 2 3 4 5 6 7}
sh "$d/stress.sh" "$CPUS" 1000 > /tmp/torture.stress &
sp=$!
t_end=$(( $(cut -d. -f1 /proc/uptime) + dur )); hops=0; hot=0; tmax=0
while [ "$(cut -d. -f1 /proc/uptime)" -lt $t_end ]; do
  for i in 1 2 3 4 5 6; do
    set -- $HOPS0; shift $(( hops % n0 )); echo $1 > $C/policy0/scaling_setspeed
    set -- $HOPS4; shift $(( hops % n4 )); echo $1 > $C/policy4/scaling_setspeed
    hops=$((hops + 1)); usleep 200000
  done
  t=$(sh "$d/tsens.sh" | sed 's/.*max=\([0-9-]*\).*/\1/'); [ "$t" -gt $tmax ] && tmax=$t
  if [ "$t" -gt $limit ]; then hot=1; break; fi
done
for p in 0 4; do echo 384000 > $C/policy$p/scaling_setspeed; done
touch /tmp/stress.stop; wait $sp; rm -f /tmp/stress.stop
ref=$(sha256sum /tmp/stress.bin | cut -c1-16); bad=0; total=0
for c in $CPUS; do
  n=$(grep -c . /tmp/stress.$c.out); g=$(grep -c "^$ref$" /tmp/stress.$c.out); total=$((total + n))
  [ "$n" = "$g" ] || { bad=1; echo "cpu$c MISMATCH: $(sort /tmp/stress.$c.out | uniq -c | tr '\n' ' ')"; }
done
echo "hops=$hops hashes=$total result=$([ $bad = 0 ] && echo OK || echo FAIL) tmax=$tmax thermal_stop=$hot"
