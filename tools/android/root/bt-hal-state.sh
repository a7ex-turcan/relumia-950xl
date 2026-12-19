#!/system/bin/sh
# Root hook script (tools/android/root.sh, #12): where Android's Bluetooth HAL waits, its sockets,
# hci0's flags and the kernel's Bluetooth messages, with anything shaped like an address masked.
P=$(pidof android.hardware.bluetooth-service.default)
echo "HAL pid $P"
for t in /proc/$P/task/*; do echo "  $(cat $t/comm): $(cat $t/wchan)"; done
ls -l /proc/$P/fd 2>/dev/null | grep -oE "(socket|/dev/[a-zA-Z0-9]+).*" | sort | uniq -c
echo "hci0: $(cat /sys/class/bluetooth/hci0/uevent 2>/dev/null | tr '\n' ' ')"
dmesg | grep -iE "bluetooth|hci0|qca" | tail -25 | sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'
