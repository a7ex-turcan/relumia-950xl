#!/bin/sh
# #48: does a long s2idle survive the PMIC watchdog in Android's state? There nothing in userspace
# opens it: the shell armed it before the kexec, pm8916_wdt's probe finds it running
# (WDOG_HW_RUNNING), sets its timer to the default 32 s, and the kernel feeds it from an hrtimer,
# which cannot run in s2idle. The same state here: right after a kexec (kexec-linux.sh go arms the
# watchdog at 127 s), with no session-up, load pm8916_wdt and no feeder, then suspend.
#   setsid sh wdt-suspend-test.sh <pm8916_wdt.ko> [seconds=90] < /dev/null > /dev/null 2>&1 &
# Back from the suspend it starts the userspace feeder (-T 60), as session-up does.
# Log: /tmp/wdt-suspend.log. A bite mid-suspend resets the phone (POFF1 0x04; the next boot is
# the shell's).
KO=${1:?usage: wdt-suspend-test.sh <pm8916_wdt.ko> [seconds]}; S=${2:-90}; L=/tmp/wdt-suspend.log
log() { echo "$(date +%T) $(cut -d' ' -f1 /proc/uptime) $*" >> $L; sync; }
: > $L
[ -s "$KO" ] || { log "no $KO"; exit 1; }
grep -q '^pm8916_wdt ' /proc/modules && { log "pm8916_wdt already loaded: run this right after a kexec"; exit 1; }
grep -q '^chg_icl ' /proc/modules && { log "chg_icl loaded: no custom charging during the test"; exit 1; }
insmod "$KO" || { log "insmod failed"; exit 1; }
log "pm8916_wdt $(md5sum "$KO" | cut -c1-8) loaded, no userspace feeder: $(dmesg | grep -c 'pm8916') pm8916 lines"
sleep 3
echo 0 > /sys/class/rtc/rtc0/wakealarm
echo +$S > /sys/class/rtc/rtc0/wakealarm
W0=$(date +%s)
log "suspend, RTC alarm at +$S s"
echo mem > /sys/power/state
log "resumed: $(( $(date +%s) - W0 )) s of wall time, suspends $(cat /sys/power/suspend_stats/success) fails $(cat /sys/power/suspend_stats/fail)"
setsid watchdog -T 60 -t 5 /dev/watchdog1 < /dev/null > /dev/null 2>&1 &
sleep 1
log "feeder: $(ps | grep -v grep | grep -c 'watchdog .*/dev/watchdog1')"
