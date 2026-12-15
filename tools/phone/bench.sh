#!/bin/sh
# Tiny CPU-bound shell benchmark, pinned to one CPU: sh bench.sh <cpu> [iterations]
# Prints elapsed seconds (from /proc/uptime, 10 ms resolution). Used to measure relative clock speed.
cpu=${1:-0}; n=${2:-200000}
taskset -c "$cpu" sh -c '
  t0=$(cut -d" " -f1 /proc/uptime); i=0
  while [ $i -lt '"$n"' ]; do i=$((i+1)); done
  t1=$(cut -d" " -f1 /proc/uptime)
  echo "cpu'"$cpu"' n='"$n"' $(awk -v a=$t0 -v b=$t1 "BEGIN{printf \"%.2f\", b-a}") s"'
