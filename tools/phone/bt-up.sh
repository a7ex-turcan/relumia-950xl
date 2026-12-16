#!/bin/sh
# Bluetooth bring-up (#12), BusyBox sh on the phone: the QCA6174's BT half on UART8.
#   sh bt-up.sh [moddir] [fwdir]     defaults /tmp/t/mod and /tmp/t/fw
# Loads the Bluetooth stack as modules (crypto helpers first: busybox has no modprobe to
# resolve "cmac(aes)", "ecdh", "stdrng" on demand), points the firmware loader at fwdir,
# then binds hci_uart to the "qcom,qca6174-bt" serdev device. Registration powers the
# controller up once: BT_EN high, firmware download, then the kernel powers it off again.
# Firmware for this controller (version 0x00440302, ROM 3.2), from W10M's Drivers folder:
#   fwdir/qca/rampatch_00440302.bin  = rampatch_tlv_3.2.tlv
#   fwdir/qca/nvm_00440302.bin       = nvm_tlv_3.2.bin
# The NVM's BD address is a placeholder, so hci0 stays unconfigured (HCIDEVUP refused)
# until it gets a public address; for tests: /tmp/t/hcitest hci0 setaddr (tools/phone/hcitest.c).
# Run it only with the PMIC watchdog armed (a new driver may hang the phone):
#   insmod pm8916_wdt.ko; setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
# Prints the Bluetooth/serdev kernel messages with anything shaped like a BD address masked.
MOD=${1:-/tmp/t/mod}; FW=${2:-/tmp/t/fw}
if [ -z "$(ps | grep -v grep | grep 'watchdog .*/dev/watchdog1')" ]; then
	echo "refusing: PMIC watchdog feeder not running (see the header)"; exit 2
fi
echo -n "$FW" > /sys/module/firmware_class/parameters/path
for m in libaes aes_generic ecb cmac hmac sha512_generic sha3_generic jitterentropy_rng drbg \
	ecc ecdh_generic bluetooth btqca hci_uart; do
	grep -q "^$m " /proc/modules && continue
	insmod "$MOD/$m.ko" || echo "insmod $m failed"
done
i=0; while [ $i -lt 15 ] && [ ! -e /sys/class/bluetooth/hci0 ]; do sleep 1; i=$((i + 1)); done
sleep 3
ls /sys/class/bluetooth
dmesg | grep -iE 'bluetooth|hci|qca|serdev|serial0|firmware' | tail -40 |
	sed -E 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/xx:xx:xx:xx:xx:xx/g'
