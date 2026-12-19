#!/system/bin/sh
# Root hook script (tools/android/root.sh, #12), a test: give the unconfigured hci0 a random test
# address (hcitest setaddr: MGMT Set Public Address, not printed), so Android's Bluetooth HAL,
# waiting for hci0 in the MGMT index list, can open it. Then the state, with addresses masked.
chmod 0755 /data/local/tmp/hcitest
/data/local/tmp/hcitest hci0 setaddr
sleep 8
dmesg | grep -iE "bluetooth|hci0" | tail -8 | sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'
dumpsys bluetooth_manager | grep -m2 -E "State:|Address:" | sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/(an address)/g'
