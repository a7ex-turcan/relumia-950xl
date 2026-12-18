#!/vendor/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Brings Android's USB link back when it does not come up (#36, #38), as the Linux shell's
# initramfs does: the shell re-binds its gadget and alternates the Type-C lane polarity until a
# host enumerates it, while Android's gadget HAL binds once and never retries.
#
# On 17 Dec 2026 at 23:52 LineageOS booted to its lock screen with no USB device on the PC, and
# with nobody at the phone it stayed that way: the link is SuperSpeed only (D+/D- are dead), so a
# failed bind or a link that never trains leaves the phone with no way in. On 18 Dec it happened
# again (about one boot in three): the gadget HAL's bind and a disconnect ~40 s into the boot, and
# the link never came up. This script's loop logged its first state and then nothing more for
# 23 minutes: something it reads or writes stayed blocked (#38).
#
# The loop, from early in the boot (init.cityman.rc, on boot), every 5 s: when a USB host is on
# VBUS (the charger sees SDP/CDP, not a wall charger), the gadget has functions (sys.usb.config not
# none) and the UDC has not been "configured" for 30 s, re-bind the UDC. "suspended" counts as a
# link (a sleeping host) only after "configured" since the last bind. Every second re-bind first
# flips the HD3SS460's POL (PMI8994 gpio8, cityman-usb-ss.dtsi: starts high, this cable's
# orientation), so a flipped plug is found too. The wait doubles up to 120 s while it fails, and
# starts over once configured. Each change of the state, the host or the functions, and each
# step, goes to the kernel log ("cityman-usb:").
#
# Beside the loop runs a watcher that reads no USB file, so whatever holds the loop cannot hold it
# too. The loop leaves a heartbeat in /dev (tmpfs) every pass. When it has not beaten for 60 s, the
# watcher logs where the loop and its children wait (wchan and kernel stack), once.
#
# The last resort is the watcher's too, for bring-up, and off unless set (it persists): with
#   setprop persist.debug.cityman.usb_fallback_min 10
# a host on VBUS with no configured link for 10 minutes, re-binds and all, or a loop that is stuck
# that long, reboots the phone into the Linux shell (the boot loader message adb reboot bootloader
# writes; the shell's initramfs has its own retry, and the boot after it is Android again). Off by
# default: a host that has no SuperSpeed (a USB 2.0 port) can never enumerate this phone.
#
# Tests over adb (the link drops for a moment either way):
#   setprop debug.cityman.usb_rebind 1   re-bind now, polarity as it is: adb back in seconds
#   setprop debug.cityman.usb_rebind 2   flip the polarity and re-bind: the link fails, and the
#                                        loop itself must bring it back: a plain re-bind
#                                        after 30 s, then the flip back after 60 s more

UDC=$(getprop sys.usb.controller)
STATE=/sys/class/udc/$UDC/state
G=/config/usb_gadget/g1/UDC
U=/sys/class/power_supply/usb
HB=/dev/cityman-usb.hb
MAIN=$$

POLG=""
for c in /sys/class/gpio/gpiochip*; do
	case "$(cat $c/label 2>/dev/null)" in *pmic@2:gpio*) POLG=$(($(cat $c/base) + 7)) ;; esac
done

say() { echo "<5>cityman-usb: $*" > /dev/kmsg; }
uptime_s() { read up _ < /proc/uptime; up=${up%.*}; }
kids() { for c in $(pgrep -P $1); do echo $c; kids $c; done; }
# A USB host on VBUS: the charger sees one (SDP/CDP), not a wall charger (DCP)
host_now() {
	host=0
	if [ "$(cat $U/online 2>/dev/null)" = 1 ]; then
		case "$(cat $U/usb_type 2>/dev/null)" in *"[DCP]"*) ;; *) host=1 ;; esac
	fi
}

flip() {
	[ -n "$POLG" ] || { echo "no POL gpio"; return; }
	[ -d /sys/class/gpio/gpio$POLG ] || echo $POLG > /sys/class/gpio/export
	if [ "$(cat /sys/class/gpio/gpio$POLG/value 2>/dev/null)" = 1 ]; then
		echo low > /sys/class/gpio/gpio$POLG/direction && echo "POL low"
	else
		echo high > /sys/class/gpio/gpio$POLG/direction && echo "POL high"
	fi
}

rebind() {
	seen=0
	echo "" > $G
	sleep 1
	echo "$UDC" > $G
}

# The heartbeat: "<uptime> <uptime when the link was last fine> <host on VBUS>"
watcher() {
	dumped=0
	while sleep 10; do
		uptime_s
		read beat okt host < $HB || continue
		if [ $((up - beat)) -ge 60 ] && [ $dumped = 0 ]; then
			dumped=1
			say "the loop has not run for $((up - beat)) s; where it and its children wait:"
			for p in $MAIN $(kids $MAIN); do
				[ -d /proc/$p ] || continue
				cmd=$(tr '\0' ' ' 2>/dev/null < /proc/$p/cmdline | cut -c1-60)
				say "  $p $cmd: $(cat /proc/$p/wchan 2>/dev/null)"
				head -12 /proc/$p/stack 2>/dev/null | while read -r l; do say "    $l"; done
			done
		fi
		[ $((up - beat)) -lt 60 ] && dumped=0
		fb=$(getprop persist.debug.cityman.usb_fallback_min)
		if [ "${fb:-0}" -gt 0 ] 2>/dev/null && [ "$host" = 1 ] && [ $((up - okt)) -ge $((fb * 60)) ]; then
			say "no configured link for $((up - okt)) s with a host on VBUS (the loop ran" \
				"$((up - beat)) s ago): rebooting into the Linux shell"
			sleep 2
			setprop sys.powerctl reboot,bootloader
			sleep 120
		fi
	done
}

host_now
uptime_s
okt=$up
echo "$up $okt $host" > $HB
watcher &
say "watching $UDC (POL gpio ${POLG:-none}), watcher $!"
seen=0
last=""
bad=0
wait=30
n=0
while :; do
	sleep 5
	case "$(getprop debug.cityman.usb_rebind)" in
	1) setprop debug.cityman.usb_rebind 0; say "test: re-bind"; rebind; continue ;;
	2) setprop debug.cityman.usb_rebind 0; say "test: $(flip), re-bind"; rebind; continue ;;
	esac
	host_now
	st=$(cat $STATE 2>/dev/null)
	cfg=$(getprop sys.usb.config)
	[ "$st" = configured ] && seen=1
	now="'$st', host $host, $cfg, configured since the bind $seen"
	[ "$now" != "$last" ] && say "$now"
	last=$now
	good=0
	if [ $host = 0 ] || [ -z "$cfg" ] || [ "$cfg" = none ] || [ "$st" = configured ] ||
		{ [ "$st" = suspended ] && [ $seen = 1 ]; }; then
		good=1
	fi
	uptime_s
	[ $good = 1 ] && okt=$up
	echo "$up $okt $host" > $HB
	if [ $good = 1 ]; then
		[ $n -gt 0 ] && [ "$st" = configured ] && say "configured again after $n re-binds"
		bad=0
		wait=30
		n=0
		continue
	fi
	bad=$((bad + 5))
	[ $bad -lt $wait ] && continue
	n=$((n + 1))
	pol=""
	[ $((n % 2)) = 0 ] && pol="$(flip), "
	say "'$st' for ${bad} s with a host on VBUS ($cfg, UDC '$(cat $G)'): ${pol}re-bind $n"
	rebind
	bad=0
	[ $wait -lt 120 ] && wait=$((wait * 2))
done
