#!/system/bin/sh
# Wi-Fi state on LineageOS, as root (#12): run with bash tools/android/root.sh tools/android/root/wifi-diag.sh
# The PCI bus, the network interfaces, the PCIe and Wi-Fi regulators (WLAN_EN is the wlan-en one),
# and the kernel's PCIe/ath10k lines. With RESCAN=1 (below) it also rescans the bus, then removes the
# root port and rescans if the endpoint is still missing. MAC-shaped strings are masked.
RESCAN=1
mask() { sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'; }
devs() { for d in /sys/bus/pci/devices/*; do [ -e "$d" ] && echo "  $(basename $d) $(cat $d/vendor):$(cat $d/device)"; done; }
echo "== pci"; devs
echo "== net"; ls /sys/class/net | tr '\n' ' '; echo
# (no /sys/kernel/debug/gpio: it reads every PMIC GPIO too, and whole-PMIC reads have reset this phone)
echo "== regulators"
for r in /sys/class/regulator/regulator.*; do
	n=$(cat $r/name 2>/dev/null)
	case $n in *wlan* | *l28* | *L28* | *l12* | *L12* | *pcie*) echo "  $n: $(cat $r/state 2>/dev/null) $(cat $r/microvolts 2>/dev/null) uV, users $(cat $r/num_users 2>/dev/null)" ;; esac
done
echo "== dmesg (pci, ath10k)"; dmesg | grep -iE "pcie|pci 0001|pci_bus 0001|ath10k|wlan" | tail -25 | mask
if [ "$RESCAN" = 1 ] && [ ! -e /sys/bus/pci/devices/0001:01:00.0 ]; then
	echo "== rescan"; echo 1 > /sys/bus/pci/rescan; sleep 2; devs
	if [ ! -e /sys/bus/pci/devices/0001:01:00.0 ]; then
		echo "== remove the root port, rescan"
		echo 1 > /sys/bus/pci/devices/0001:00:00.0/remove; sleep 1
		echo 1 > /sys/bus/pci/rescan; sleep 2; devs
	fi
	dmesg | grep -iE "pci 0001|ath10k" | tail -10 | mask
	echo "== net"; ls /sys/class/net | tr '\n' ' '; echo
fi
