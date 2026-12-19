#!/system/bin/sh
# Root hook script (tools/android/root.sh): a screen-off (suspend) test that needs no hands. USB goes
# when the screen does (#36), so the phone wakes itself: the PM8994 RTC alarm fires after 60 s, and
# this script, which watches the wall clock (CLOCK_MONOTONIC stops in suspend), turns the screen on
# again. It runs in the foreground (init kills a oneshot service's whole cgroup when it exits) inside
# the hook's 120 s limit. root.sh on the PC loses adb with the screen; the log,
# /data/local/tmp/screen-off-test.log, survives a reset. Set persist.debug.cityman.usb_fallback_min
# first, so that a USB which never comes back reboots the phone into the Linux shell
# (cityman-usb-heal.sh).
OFF=60
L=/data/local/tmp/screen-off-test.log
st() { echo "suspends $(cat /sys/power/suspend_stats/success 2>/dev/null) fails $(cat /sys/power/suspend_stats/fail 2>/dev/null), uptime $(cut -d' ' -f1 /proc/uptime)"; }
T=$(( $(date +%s) + OFF ))
echo "$(date) start, $(st)" > $L
echo 0 > /sys/class/rtc/rtc0/wakealarm
echo +$OFF > /sys/class/rtc/rtc0/wakealarm
sync
input keyevent KEYCODE_SLEEP
echo "$(date) screen off" >> $L
sync
while [ $(date +%s) -lt $T ]; do sleep 1; done
echo screen-off-test > /sys/power/wake_lock
input keyevent KEYCODE_WAKEUP
echo "$(date) screen on, $(( $(date +%s) - T )) s past the alarm, $(st)" >> $L
sync
sleep 5
echo screen-off-test > /sys/power/wake_unlock
