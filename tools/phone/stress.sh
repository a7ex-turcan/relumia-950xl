#!/bin/sh
# Stability check (issue #19): every listed CPU repeatedly hashes the same RAM file; all hashes must
# match the reference taken before. Temperature is sampled once per second meanwhile.
# touch /tmp/stress.stop to end early (each worker finishes its current hash).
# Usage: sh stress.sh "<cpus>" <rounds> [file_MB]
cpus=$1; rounds=${2:-3}; mb=${3:-32}
[ -f /tmp/stress.bin ] || dd if=/dev/urandom of=/tmp/stress.bin bs=1048576 count="$mb" 2>/dev/null
ref=$(sha256sum /tmp/stress.bin | cut -c1-16)
d=$(dirname "$0"); rm -f /tmp/stress.*.out /tmp/stress.stop
( while [ ! -f /tmp/stress.done ]; do sh "$d/tsens.sh" | cut -d' ' -f1,2; sleep 1; done ) > /tmp/stress.temp &
rm -f /tmp/stress.done
t0=$(cut -d' ' -f1 /proc/uptime)
for c in $cpus; do
  taskset -c "$c" sh -c "i=0; while [ \$i -lt $rounds ] && [ ! -f /tmp/stress.stop ]; do sha256sum /tmp/stress.bin | cut -c1-16; i=\$((i+1)); done" > /tmp/stress.$c.out &
  pids="$pids $!"
done
wait $pids
t1=$(cut -d' ' -f1 /proc/uptime); touch /tmp/stress.done; sleep 1
bad=0; total=0
for c in $cpus; do
  n=$(grep -c . /tmp/stress.$c.out); g=$(grep -c "^$ref$" /tmp/stress.$c.out); total=$((total + n))
  [ "$n" = "$g" ] && [ "$n" -gt 0 ] || { bad=1; echo "cpu$c MISMATCH: $(sort /tmp/stress.$c.out | uniq -c | tr '\n' ' ')"; }
done
echo "ref=$ref cpus=[$cpus] hashes=$total elapsed=$(awk -v a=$t0 -v b=$t1 'BEGIN{printf "%.1f", b-a}')s result=$([ $bad = 0 ] && echo OK || echo FAIL) tmax=$(cut -d= -f2 /tmp/stress.temp | sort -n | tail -1)"
