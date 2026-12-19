#!/bin/sh
# #43: ath10k's WoW suspend gets no answer from the QCA6174 in Android, because AOSP's
# wpa_supplicant template sets wowlan_triggers=magic_pkt. This reproduces that trigger in the
# Linux shell, where a suspend test is safe (suspend-test.sh's dead man's switch, USB comes back):
#   sh wow-test.sh setup [wpadir]   wlan0 up; wpa_supplicant with wowlan_triggers=magic_pkt and no
#                                   network (the trigger is set at its start, as in Android)
#   sh wow-test.sh debug [mask]     ath10k debug on for the next suspend (default 0x26: WMI, HTC and
#                                   BOOT, which logs "boot suspend complete"); mask 0 turns it off
#   sh wow-test.sh log              the ath10k and PM lines from the last suspend entry on
#   sh wow-test.sh stop             stop wpa_supplicant (the trigger stays until wlan0 goes)
# Run after wifi-up.sh. wpadir: Debian's wpa_supplicant bundle, as for wifi-connect.sh.
# Prints nothing with an SSID, and masks anything shaped like a MAC address.
IF=wlan0
CTRL=/tmp/wpa-ctrl
W=${2:-/tmp/t/wpa}
P=/sys/module/ath10k_core/parameters/debug_mask
run() { "$W/ld-linux-aarch64.so.1" --library-path "$W" "$W/$@"; }
mask() { sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'; }

case "$1" in
setup)
	[ -d /sys/class/net/$IF ] || { echo "no $IF: run wifi-up.sh first"; exit 1; }
	ip link set $IF up || exit 1
	printf 'ctrl_interface=%s\nwowlan_triggers=magic_pkt\n' $CTRL > /tmp/wow.conf
	run wpa_supplicant -B -i $IF -D nl80211 -c /tmp/wow.conf -f /tmp/wow-wpa.log -dd -t ||
		{ echo "wpa_supplicant failed"; exit 1; }
	sleep 2
	grep -iE "wowlan" /tmp/wow-wpa.log | cut -d' ' -f2- | mask | head -5
	echo "wpa_supplicant up; the next suspend goes through ath10k's WoW path"
	;;
debug)
	echo ${2:-0x26} > $P && echo "ath10k debug_mask $(cat $P)"
	;;
log)
	n=$(dmesg | grep -n "PM: suspend entry" | tail -1 | cut -d: -f1)
	dmesg | tail -n +${n:-1} | grep -iE "ath10k|PM: |wow|suspend|resume|htc|wmi" | mask | cut -c1-160 | head -${2:-120}
	;;
stop)
	run wpa_cli -p $CTRL -i $IF terminate > /dev/null 2>&1
	echo 0 > $P
	echo stopped
	;;
*)
	sed -n 2,12p "$0"
	;;
esac
