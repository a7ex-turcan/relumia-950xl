#!/bin/sh
# suspend-test.sh hook (copy it to /tmp/t/susp-hook.sh). Experiment, 16 Dec: does the USB30
# GDSC collapse (platform level) lose the QSCRATCH / femto HS PHY setup that dwc3-qcom writes
# only at probe? It did (docs/log.md); gcc patch 0504 now keeps that GDSC on.
#   pre / post: dump QSCRATCH, the HS PHY CSR and a few dwc3 core registers
#   dead: write the pre-suspend QSCRATCH and CSR values back, then soft-reconnect the gadget
Q=0xf92f8800; CSR=0xf9b3a000; CORE=0xf9200000
D=/sys/bus/platform/devices/f92f8800.usb
UDC=/sys/class/udc/$(ls /sys/class/udc | head -1)
QO="00 04 08 0c 10 14 18 1c 20 24 28 30 34 38 50 54 58 5c ec"
CO="78 90 c4 e8 ec"
KO="c100 c110 c200 c2c0 c700 c704 c70c"   # GSBUSCFG0 GCTL GUSB2PHYCFG GUSB3PIPECTL DCFG DCTL DSTS
dump() {
	for o in $QO; do echo "q $o $(devmem $((Q + 0x$o)) 32)"; done
	for o in $CO; do echo "c $o $(devmem $((CSR + 0x$o)) 32)"; done
	for o in $KO; do echo "k $o $(devmem $((CORE + 0x$o)) 32)"; done
}
case "$1" in
pre|post) dump > /tmp/hook-$1.txt; echo "hook $1:"; tr '\n' ' ' < /tmp/hook-$1.txt; echo ;;
dead)
	[ -f /tmp/hook-post.txt ] && echo "changed by suspend:" && diff /tmp/hook-pre.txt /tmp/hook-post.txt | grep '^[-+][qck]'
	for o in 08 10 14 30 ec; do
		v=$(grep "^q $o " /tmp/hook-pre.txt | cut -d' ' -f3); echo "q $o ffffffff $v" > $D/hsphy_poke
	done
	for o in $CO; do
		v=$(grep "^c $o " /tmp/hook-pre.txt | cut -d' ' -f3); echo "c $o ffffffff $v" > $D/hsphy_poke
	done
	dmesg | grep 'hsphy poke' | tail -10
	echo disconnect > $UDC/soft_connect; sleep 1; echo connect > $UDC/soft_connect
	echo "hook dead: restored, gadget reconnected, state=$(cat $UDC/state)" ;;
esac
