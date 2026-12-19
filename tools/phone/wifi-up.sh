#!/bin/sh
# Wi-Fi bring-up (#12), BusyBox sh on the phone: the QCA6174 on PCIe1 (cityman-wifi.dtsi).
#   sh wifi-up.sh [moddir] [fwdir]     defaults /tmp/t/mod and /tmp/t/fw
#   PHYONLY=1 sh wifi-up.sh            stop after the PCIe link and bus scan
# 1. insmod the MSM8994 QMP PCIe PHY (patch 0100): the built-in pcie-qcom controller, deferred
#    since boot, then probes: WLAN_EN up, PERST#, PHY table, link training, PCI scan.
# 2. cfg80211, mac80211 (crypto helpers first: busybox has no modprobe), ath, ath10k_core,
#    ath10k_pci (MSI; IRQMODE=1 for legacy INTA, which works too).
# Firmware, from fwdir/ath10k/QCA6174/hw3.0/: firmware-6.bin and board-2.bin from
# linux-firmware, board.bin = W10M's bdwlan30.bin (the endpoint's subsystem IDs are 0:0, so
# board-2.bin has no entry for it).
# Run it only with the PMIC watchdog armed (a new driver may hang the phone):
#   insmod pm8916_wdt.ko; setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
# Prints the PCIe/ath10k kernel messages with anything shaped like a MAC address masked.
MOD=${1:-/tmp/t/mod}; FW=${2:-/tmp/t/fw}
if [ -z "$(ps | grep -v grep | grep 'watchdog .*/dev/watchdog1')" ]; then
	echo "refusing: PMIC watchdog feeder not running (see the header)"; exit 2
fi
mask() { sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'; }
# The QCA6174 must have been off (WLAN_EN low) for more than ~13 s (24 s is enough) before the PHY
# load powers it, or it trains the link but never answers on the bus, until it is off that long
# again (Live 19 Dec, #12). WLAN_EN stays high through a reset and the firmware, until the regulator
# driver drives it low ~0.7 s into the boot, so wait for 30 s of uptime.
while [ "$(cut -d. -f1 /proc/uptime)" -lt 30 ]; do sleep 1; done
echo -n "$FW" > /sys/module/firmware_class/parameters/path
ld() { grep -q "^$(echo $1 | tr - _) " /proc/modules || insmod "$MOD/$1.ko" $2 || echo "insmod $1 failed"; }

ld phy-qcom-qmp-pcie-msm8994
i=0; while [ $i -lt 10 ] && [ -z "$(ls /sys/bus/pci/devices 2>/dev/null)" ]; do sleep 1; i=$((i + 1)); done
dmesg | grep -iE 'pcie|pci |pci:|qmp|phy' | tail -30 | mask
for d in /sys/bus/pci/devices/*; do
	[ -e "$d" ] && echo "$(basename $d) $(cat $d/vendor):$(cat $d/device) class $(cat $d/class)"
done
[ "$PHYONLY" = 1 ] && exit 0
[ -e /sys/bus/pci/devices/0001:01:00.0 ] || { echo "no endpoint at 0001:01:00.0, stopping"; exit 1; }

for m in libaes aes_generic libarc4 ecb ctr ccm crypto_null gcm gf128mul ghash-generic cmac \
	cfg80211 mac80211 ath ath10k_core; do ld $m; done
ld ath10k_pci ${IRQMODE:+irq_mode=$IRQMODE}
i=0; while [ $i -lt 20 ] && [ ! -e /sys/class/net/wlan0 ]; do sleep 1; i=$((i + 1)); done
sleep 2
dmesg | grep -iE 'ath10k|cfg80211|wlan|firmware' | tail -30 | mask
ls /sys/class/net
