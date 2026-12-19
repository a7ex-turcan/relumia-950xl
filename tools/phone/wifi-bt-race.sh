#!/bin/sh
# Wi-Fi vs Bluetooth start-up order (#12), BusyBox sh on the phone, in the Linux shell.
# Under LineageOS the PCIe link to the QCA6174 trains but the bus scan finds no endpoint, so ath10k
# never binds and there is no wlan0 (19 Dec). There hci_uart starts the same chip's Bluetooth half
# (BT_EN up, rampatch download) 0.2 s before the PCIe controller raises WLAN_EN, and the scan runs
# 1-2 ms after link-up. In the shell Wi-Fi was brought up with Bluetooth idle and works.
#   sh wifi-bt-race.sh [delay_s|patch]   default 0.2 s; "patch" waits until Bluetooth's rampatch
#                                   download has started (Android's order on 19 Dec: BT set up at
#                                   10.95 s, link 11.36 s, rampatch 11.54 s). /tmp/t/mod and /tmp/t/fw
#                                   as wifi-up.sh / bt-up.sh expect, both scripts in /tmp/t
# 1. bt-up.sh in the background, then after [delay_s] wifi-up.sh with PHYONLY=1 (PHY, link, scan)
# 2. if no endpoint: a bus rescan; if still none: remove the root port and rescan
# Each step prints the PCI devices. Needs the PMIC watchdog feeder (session-up).
D=${1:-0.2}
cd /tmp/t || exit 1
devs() { for d in /sys/bus/pci/devices/*; do [ -e "$d" ] && echo "  $(basename $d) $(cat $d/vendor):$(cat $d/device)"; done; }
echo "== bt-up.sh in the background, wifi PHY after ${D} s"
sh bt-up.sh > /tmp/t/race-bt.log 2>&1 &
if [ "$D" = patch ]; then
	i=0; while [ $i -lt 100 ] && ! dmesg | grep -q "Bluetooth: hci0: setting up"; do sleep 0.2; i=$((i + 1)); done
	dmesg | grep "Bluetooth: hci0: setting up" | tail -1
else
	sleep "$D"
fi
PHYONLY=1 sh wifi-up.sh > /tmp/t/race-wifi.log 2>&1
devs
dmesg | grep -iE 'link up|0001:01|168c|Bluetooth: hci0: (setting|QCA Down)' | tail -8
if [ ! -e /sys/bus/pci/devices/0001:01:00.0 ]; then
	echo "== no endpoint: rescan"
	echo 1 > /sys/bus/pci/rescan; sleep 1; devs
fi
if [ ! -e /sys/bus/pci/devices/0001:01:00.0 ]; then
	echo "== still none: remove the root port, rescan"
	echo 1 > /sys/bus/pci/devices/0001:00:00.0/remove; sleep 1
	echo 1 > /sys/bus/pci/rescan; sleep 1; devs
fi
wait
echo "== bt"; ls /sys/class/bluetooth 2>&1
