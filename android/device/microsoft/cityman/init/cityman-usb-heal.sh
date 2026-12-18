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
# failed bind or a link that never trains leaves the phone with no way in. Earlier the same day
# the first bind of a boot had failed once ("couldn't find an available UDC or it's busy").
#
# From early in the boot (init.cityman.rc, on boot), every 5 s: when a USB host is on VBUS (the
# charger sees SDP/CDP, not a wall charger), the gadget has functions (sys.usb.config not none)
# and the UDC has not been "configured" for 30 s, re-bind the UDC. "suspended" counts as a link
# (a sleeping host) only after "configured" since the last bind: on 18 Dec a link with the lanes
# flipped never came back, and nothing was re-bound for 7 min (#38). Each change of the state,
# the host or the functions is logged.
# Every second re-bind first flips the HD3SS460's POL (PMI8994 gpio8, cityman-usb-ss.dtsi: starts
# high, this cable's orientation), so a flipped plug is found too. The wait doubles up to 120 s
# while it fails, and starts over once configured. Each step goes to the kernel log
# ("cityman-usb:").
#
# The last resort, for bring-up and off unless set (it persists): with
#   setprop persist.debug.cityman.usb_fallback_min 10
# a host on VBUS that has had no configured link for 10 minutes of the phone awake, re-binds and
# all, reboots the phone into the Linux shell (the boot loader message adb reboot bootloader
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

POLG=""
for c in /sys/class/gpio/gpiochip*; do
	case "$(cat $c/label 2>/dev/null)" in *pmic@2:gpio*) POLG=$(($(cat $c/base) + 7)) ;; esac
done

say() { echo "<5>cityman-usb: $*" > /dev/kmsg; }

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

say "watching $UDC (POL gpio ${POLG:-none})"
seen=0
last=""
bad=0
wait=30
n=0
fail=0
while :; do
	sleep 5
	case "$(getprop debug.cityman.usb_rebind)" in
	1) setprop debug.cityman.usb_rebind 0; say "test: re-bind"; rebind; continue ;;
	2) setprop debug.cityman.usb_rebind 0; say "test: $(flip), re-bind"; rebind; continue ;;
	esac
	host=0
	if [ "$(cat $U/online 2>/dev/null)" = 1 ]; then
		case "$(cat $U/usb_type 2>/dev/null)" in *"[DCP]"*) ;; *) host=1 ;; esac
	fi
	st=$(cat $STATE 2>/dev/null)
	cfg=$(getprop sys.usb.config)
	[ "$st" = configured ] && seen=1
	now="'$st', host $host, $cfg, configured since the bind $seen"
	[ "$now" != "$last" ] && say "$now"
	last=$now
	if [ $host = 0 ] || [ -z "$cfg" ] || [ "$cfg" = none ] || [ "$st" = configured ] ||
		{ [ "$st" = suspended ] && [ $seen = 1 ]; }; then
		[ $n -gt 0 ] && [ "$st" = configured ] && say "configured again after $n re-binds"
		bad=0
		wait=30
		n=0
		fail=0
		continue
	fi
	bad=$((bad + 5))
	fail=$((fail + 5))
	fb=$(getprop persist.debug.cityman.usb_fallback_min)
	if [ "${fb:-0}" -gt 0 ] 2>/dev/null && [ $fail -ge $((fb * 60)) ]; then
		say "no configured link for $fail s with a host on VBUS ('$st'): rebooting into the Linux shell"
		sleep 2
		setprop sys.powerctl reboot,bootloader
		sleep 60
	fi
	[ $bad -lt $wait ] && continue
	n=$((n + 1))
	pol=""
	[ $((n % 2)) = 0 ] && pol="$(flip), "
	say "'$st' for ${bad} s with a host on VBUS ($cfg, UDC '$(cat $G)'): ${pol}re-bind $n"
	rebind
	bad=0
	[ $wait -lt 120 ] && wait=$((wait * 2))
done
