#!/bin/sh
# Read-only dump of the MSM8994 CPU clock registers (issue #19).
# Register map from the downstream clock-cpu-8994.c (angler 3.10):
#   c0 = A53 cluster PLLs at 0xf9015000 (PLL0 +0x00, PLL1 "PLLA" +0x40)
#   c1 = A57 cluster PLLs at 0xf9016000 (same layout)
#   cci PLL at 0xf9011000; cluster muxes at L2CCC + 0x54 (A53 0xf900d000, A57 0xf900f000)
# Only reads; the CCI mux (0xf9112000) is secure-only and is not touched.
r() { printf '%s %-10s 0x%08x\n' "$1" "$2" "$(devmem "$1" 32)"; }
for base in 0xf9015000 0xf9016000 0xf9011000; do
  for pll in 0x00 0x40; do
    [ "$base" = 0xf9011000 ] && [ "$pll" = 0x40 ] && continue
    for reg in 0x00:MODE 0x04:L 0x08:ALPHA 0x0c:ALPHA_U 0x10:USER_CTL 0x14:CONFIG 0x1c:STATUS; do
      off=${reg%%:*}; name=${reg#*:}
      r "$(printf '0x%08x' $((base + pll + off)))" "$name"
    done
  done
done
for mux in 0xf900d054 0xf900f054; do r "$mux" MUX; done
