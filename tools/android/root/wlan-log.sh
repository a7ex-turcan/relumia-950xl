#!/system/bin/sh
# Root hook script (tools/android/root.sh, #12): the Wi-Fi power-up's kernel messages
# (cityman-wlan.sh, the PCIe link, ath10k), with anything shaped like a MAC address masked.
dmesg | grep -E "cityman-wlan|link up|168c|ath10k|wlan0" | grep -vE "avc:" | tail -25 |
	sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'
