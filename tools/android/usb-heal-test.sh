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
# With MODE=resume the state says "configured" and a suspend is counted at 12 s with no dwc3
# interrupts after it (19 Dec: a dead link whose state stayed "configured"): the loop logs the
# resume, re-binds about 30 s later, and the fallback reboots. MODE=resume-ok adds 40 interrupts
# 8 s after the resume (the host enumerates): "the host enumerated", no re-bind, no reboot.
# MODE=unplug: "configured", then at 12 s the charger sees a wall charger (DCP): "wakelock released".
# Every mode: the wakelock file gets cityman-usb-host (a host on VBUS).
T=/tmp/usb-heal-test${MODE:+-$MODE}
rm -rf $T; mkdir -p $T/usb
case "${MODE:-}" in
link) echo "not attached" > $T/state ;;
resume*|unplug) echo configured > $T/state ;;
*) mkfifo $T/state ;;
esac
echo 0 > $T/susp; : > $T/wake_lock; : > $T/wake_unlock
echo " 53:        100          0          0   GIC-0 163 Level     dwc3" > $T/irqs
echo 1 > $T/usb/online; echo "Unknown SDP DCP [CDP]" > $T/usb/usb_type; : > $T/UDC; : > $T/log
S="$(dirname "$0")/../../android/device/microsoft/cityman/init/cityman-usb-heal.sh"
sed -e "s|^STATE=.*|STATE=$T/state|" -e "s|^G=.*|G=$T/UDC|" -e "s|^U=.*|U=$T/usb|" \
	-e "s|^HB=.*|HB=$T/hb|" -e "s|^WL=.*|WL=$T/wake_lock|" -e "s|^WUL=.*|WUL=$T/wake_unlock|" \
	-e "s|^SUSP=.*|SUSP=$T/susp|" -e "s|^IRQS=.*|IRQS=$T/irqs|" -e "s|^SYSRQ=.*|SYSRQ=$T/sysrq|" -e "s|> /dev/kmsg|>> $T/log|" "$S" > $T/heal.sh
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
case "${MODE:-}" in resume*)
	( sleep 12; echo 1 > $T/susp; echo "TEST: suspend counted" >> $T/log
	  if [ "${MODE:-}" = resume-ok ]; then
		sleep 8; sed -i 's/ 100 / 140 /' $T/irqs; echo "TEST: 40 dwc3 interrupts" >> $T/log
	  fi ) & ;;
unplug) ( sleep 12; echo "Unknown SDP [DCP] CDP" > $T/usb/usb_type; echo "TEST: a wall charger" >> $T/log ) & ;;
esac
. $T/heal.sh
EOS
timeout 95 bash $T/run.sh
sed 's/^<5>//' $T/log
echo "wake_lock: '$(cat $T/wake_lock)', wake_unlock: '$(cat $T/wake_unlock)', UDC writes end with: '$(cat $T/UDC)'"
[ -f $T/sysrq ] && echo "sysrq: '$(cat $T/sysrq)'"
