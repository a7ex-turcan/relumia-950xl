#!/system/bin/sh
# Root hook script (tools/android/root.sh, #12): cityman-btaddr's and the Wi-Fi power-up's kernel
# lines, and an 8-character hash of the Bluetooth address (to compare across boots, never the address).
dmesg | grep -E "cityman-btaddr|cityman-wlan" | sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'
echo "address hash $(settings get secure bluetooth_address | sha256sum | cut -c1-8)"
