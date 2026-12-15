#!/bin/sh
# Read-only MSM8994 TSENS temperature readout (issue #19 safety net).
# Ported from the downstream msm8974-tsens.c (angler 3.10, tsens_calib_8994_sensors):
#   TSENS TM base 0xfc4a8000, TYPE2 status at +0x1044 + 4*n (code = bits 9:0, valid = bit 14)
#   calibration fuses at QFPROM 0xfc4bc000 + 0xd0/0xd4/0xd8, redundancy select at +0x464
# Usage: sh tsens.sh [interval_s [count]]   (no args: one line)
# Output: "<uptime> max=<C> s0..s15 temps in C" ; prints nothing it cannot read safely.
# Only reads registers; nothing is written.

QF=0xfc4bc000
TS=0xfc4a8000
rd() { devmem "$1" 32; }

redun=$(( ($(rd $((QF + 0x464))) >> 29) & 7 ))
c0=$(rd $((QF + 0xd0))); c1=$(rd $((QF + 0xd4))); c2=$(rd $((QF + 0xd8)))
mode=$(( (c2 >> 20) & 7 ))

# per-sensor 4-bit offsets (primary region)
pt() {
  case $1 in
    0) echo $(( (c0 >> 20) & 15 ));; 1) echo $(( (c0 >> 24) & 15 ));; 2) echo $(( (c0 >> 28) & 15 ));;
    3) echo $(( c1 & 15 ));;         4) echo $(( (c1 >> 4) & 15 ));;  5) echo $(( (c1 >> 8) & 15 ));;
    6) echo $(( (c1 >> 12) & 15 ));; 7) echo $(( (c1 >> 16) & 15 ));; 8) echo $(( (c1 >> 20) & 15 ));;
    9) echo $(( (c1 >> 24) & 15 ));; 10) echo $(( (c1 >> 28) & 15 ));; 11) echo $(( c2 & 15 ));;
    12) echo $(( (c2 >> 4) & 15 ));; 13) echo $(( (c2 >> 8) & 15 ));; 14) echo $(( (c2 >> 12) & 15 ));;
    15) echo $(( (c2 >> 16) & 15 ));;
  esac
}

if [ "$redun" != 3 ] && [ "$mode" = 3 ]; then
  b0=$(( c0 & 0x3ff )); b1=$(( (c0 >> 10) & 0x3ff ))
  slope=$(( (b1 - b0) * 1000 / 90 ))
  cal=2pt
else
  # calibration-less defaults from the downstream DT (qcom,slope) and driver (point 532, base0 0)
  b0=0; cal=nocal
fi
slopes="2901 2846 3200 3200 3200 3200 3200 3200 3200 3200 3200 3200 3200 3200 3200 3200"

one() {
  out=""; max=-999; n=0
  for s in $slopes; do
    if [ $cal = 2pt ]; then sl=$slope; p=$(pt $n); else sl=$s; p=532; fi
    off=$(( (b0 + p) * 1000 - 30 * sl ))
    v=$(rd $((TS + 0x1044 + 4 * n)))
    code=$(( v & 0x3ff )); valid=$(( (v >> 14) & 1 ))
    num=$(( code * 1000 - off ))
    if [ $num -ge 0 ]; then t=$(( (num + sl / 2) / sl )); else t=$(( (num - sl / 2) / sl )); fi
    [ $valid = 1 ] || t="${t}?"
    out="$out $t"
    case $t in *\?) ;; *) [ $t -gt $max ] && max=$t;; esac
    n=$((n + 1))
  done
  echo "$(cut -d' ' -f1 /proc/uptime) max=$max cal=$cal:$out"
}

if [ -z "$1" ]; then one; exit 0; fi
i=0
while [ -z "$2" ] || [ $i -lt "$2" ]; do one; i=$((i + 1)); sleep "$1"; done
