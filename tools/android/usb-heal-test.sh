#!/bin/bash
# Tests android/device/microsoft/cityman/init/cityman-usb-heal.sh off the phone (#38), in a Linux
# with bash, as root (to read /proc/<pid>/stack), e.g. the build distro:
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u root -- bash /mnt/d/Projects/relumia-950xl/tools/android/usb-heal-test.sh
# Android's getprop/setprop and the kernel log are stood in, and the UDC state is a FIFO, so the
# loop's read of it blocks, as the loop blocked on the phone on 18 Dec. Expected within 95 s: the
# watcher logs where the loop waits (a cat in fifo_open), then, the fallback set to 1 minute,
# "rebooting into the Linux shell" and SETPROP sys.powerctl reboot,bootloader.
# With MODE=link the state is a plain file that says "not attached": the loop re-binds at 30 s,
# the fallback reboots at 60 s, and nothing is stuck.
T=/tmp/usb-heal-test
rm -rf $T; mkdir -p $T/usb
if [ "${MODE:-}" = link ]; then echo "not attached" > $T/state; else mkfifo $T/state; fi
echo 1 > $T/usb/online; echo "Unknown SDP DCP [CDP]" > $T/usb/usb_type; : > $T/UDC; : > $T/log
S="$(dirname "$0")/../../android/device/microsoft/cityman/init/cityman-usb-heal.sh"
sed -e "s|^STATE=.*|STATE=$T/state|" -e "s|^G=.*|G=$T/UDC|" -e "s|^U=.*|U=$T/usb|" \
	-e "s|^HB=.*|HB=$T/hb|" -e "s|> /dev/kmsg|>> $T/log|" "$S" > $T/heal.sh
cat > $T/run.sh <<EOS
getprop() {
	case \$1 in
	sys.usb.controller) echo f9200000.usb ;;
	sys.usb.config) echo adb ;;
	persist.debug.cityman.usb_fallback_min) echo 1 ;;
	*) echo ;;
	esac
}
setprop() { echo "SETPROP \$*" >> $T/log; }
. $T/heal.sh
EOS
timeout 95 bash $T/run.sh
sed 's/^<5>//' $T/log
