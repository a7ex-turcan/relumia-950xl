#!/bin/sh
# The rear flash as a torch in the Linux shell (#17), after cci-up.sh (CCI master 0 = the first
# "Qualcomm-CCI" bus, the flash IC "Hill" at 0x30, ID 0x16).
#
#   sh hill-torch.sh on [seconds]   (default 2, at most 30: a background guard turns it off then)
#   sh hill-torch.sh off
#   sh hill-torch.sh regs           (reads 0x00-0x0f)
#
# The values are Windows' own torch ("assist light", qccamflash8994.sys Hill_SetAssistLight at
# 0x409a00): registers 2, 3, 4 (one per LED) = 0xc0, 5 = 0x19, 6 = 0, 7 = 0, then 8 = 0x06 (on);
# off is 8 = 0x03. Windows' power-off adds 5 = 0x04, its power-on 5 = 0x00. Register 9 is a
# status/fault byte, 0x0c a fault byte. Power-on values seen 22 Dec: 02-04 0x50, 05 0xcc,
# 06 0x62, 07 0x8f, 08 0xa0; "off" puts 02-07 back to them.
# Never write 0x08 = 0x05 or 0x0d: Windows uses them for the LED module's one-wire NVM.
# Live (22 Dec): on draws ~157 mA from the battery, 08 reads 0x06, no fault.
B=""
for a in /sys/bus/i2c/devices/i2c-*; do
	case "$(cat $a/name 2>/dev/null)" in *CCI*) B=${a##*-}; break;; esac
done
[ -n "$B" ] || { echo "no CCI bus: run cci-up.sh first"; exit 1; }
A=0x30
w() { i2ctransfer -f -y $B w2@$A $1 $2; }
r() { i2ctransfer -f -y $B w1@$A $1 r1 2>&1; }
[ "$(r 0)" = 0x16 ] || { echo "no Hill at $B-$A (ID $(r 0))"; exit 1; }
cur() { echo $(( $(cat /sys/class/power_supply/battery/current_now 2>/dev/null || echo 0) / 1000 )); }

case "$1" in
on)
	S=${2:-2}; [ "$S" -gt 30 ] && S=30
	( sleep $((S + 3)); i2ctransfer -f -y $B w2@$A 8 0x03 ) > /dev/null 2>&1 &
	echo "before: battery $(cur) mA"
	w 2 0xc0; w 3 0xc0; w 4 0xc0; w 5 0x19; w 6 0x00; w 7 0x00; w 8 0x06
	sleep 1
	echo "on: battery $(cur) mA, 08=$(r 8) 09=$(r 9) 0c=$(r 12)"
	[ "$S" -gt 1 ] && sleep $((S - 1))
	w 8 0x03
	w 2 0x50; w 3 0x50; w 4 0x50; w 5 0xcc; w 6 0x62; w 7 0x8f
	sleep 1
	echo "off: battery $(cur) mA, 08=$(r 8) 09=$(r 9) 0c=$(r 12)"
	;;
off)
	w 8 0x03
	w 2 0x50; w 3 0x50; w 4 0x50; w 5 0xcc; w 6 0x62; w 7 0x8f
	echo "off: 08=$(r 8)"
	;;
regs)
	for x in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do printf "%02x=%s " $x "$(r $x)"; done; echo
	;;
*)
	echo "usage: hill-torch.sh on [seconds] | off | regs"; exit 1
	;;
esac
