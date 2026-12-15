#!/bin/sh
# EXPERIMENT (issue #19): change a cluster's PLL0 post-divider while the cluster runs on it.
# Usage: taskset -c <cpu in the OTHER cluster> sh cpuclk-div.sh <a53|a57> <2|4>
# Sequence (downstream clock-cpu-8994.c: the divider may only change while its output is unused):
#   lf mux (L2CCC+0x54 bits 2:1) -> XO (0), set USER_CTL bits 9:8 (1 = /2, 3 = /4), lf mux -> PLL0 div (2).
# Frequency only goes DOWN from what the voltage was set for, unless the caller raised the voltage first.
set -e
case $1 in a53) pll=0xf9015000; mux=0xf900d054;; a57) pll=0xf9016000; mux=0xf900f054;; *) echo "usage"; exit 1;; esac
case $2 in 2) pd=1;; 4) pd=3;; *) echo "usage"; exit 1;; esac
m=$(devmem $mux 32); u=$(devmem $((pll + 0x10)) 32)
[ $(( (m >> 3) & 3 )) = 0 ] && [ $(( (m >> 1) & 3 )) = 2 ] || { echo "REFUSED: mux $m not hf=lf, lf=pll0div"; exit 1; }
echo "before mux=$m user_ctl=$u"
devmem $mux 32 $(( m & ~(3 << 1) ))
devmem $((pll + 0x10)) 32 $(( (u & ~(3 << 8)) | (pd << 8) ))
devmem $mux 32 $m
echo "after  mux=$(devmem $mux 32) user_ctl=$(devmem $((pll + 0x10)) 32)"
