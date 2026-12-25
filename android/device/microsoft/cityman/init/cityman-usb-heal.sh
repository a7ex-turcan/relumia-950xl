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
# While a USB host is on VBUS the loop holds a kernel wakelock (cityman-usb-host), as Qualcomm's
# dwc3-msm does, so Android never suspends while plugged into a computer; on a wall charger or
# unplugged it lets go within 5 s. Mainline dwc3 soft-disconnects the gadget at every system suspend,
# adbd's FunctionFS goes down with it, and on this link the reconnect after the resume did not come
# back (19 Dec 06:00, a screen-off test: no USB until the owner restarted the phone 9 h later).
#
# After a resume (suspend_stats/success went up) the UDC's "configured" is stale: on 19 Dec it said
# "configured" for 9 h on a dead link, so the loop called it good and nothing acted. So after a
# resume "configured" counts again only once the host has enumerated the gadget, proven by 8 or more
# dwc3 interrupts since the resume (an enumeration raises dozens; an idle link raises none).
#
# "configured" is stale after an unbind too, with no suspend at all: on 20 Dec at 10:40 the gadget
# was unbound 46.6 s into the boot (FunctionFS's unbind, which dwc3 logs as "request ... was not
# queued to ep0out"; the bad boot of 19 Dec 16:05 has it at 40.3 s, good boots never), nothing
# bound it again, and the UDC said "configured" for the next 22 h with no host link, so the loop
# called it good. So "configured" counts only while a gadget is bound to the UDC: its "function"
# file (read under the UDC core's lock, not the configfs gadget's, which stayed held on 19 Dec)
# names the gadget.
#
# Beside the loop runs a watcher that reads no USB file, so whatever holds the loop cannot hold it
# too. The loop leaves a heartbeat in /dev (tmpfs) every pass. When it has not beaten for 60 s, the
# watcher logs where the loop and its children wait (wchan and kernel stack), and every blocked
# task's kernel stack (sysrq w), once.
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
FN=/sys/class/udc/$UDC/function
G=/config/usb_gadget/g1/UDC
U=/sys/class/power_supply/usb
HB=/dev/cityman-usb.hb
WL=/sys/power/wake_lock
WUL=/sys/power/wake_unlock
SUSP=/sys/power/suspend_stats/success
IRQS=/proc/interrupts
SYSRQ=/proc/sysrq-trigger
MAIN=$$

POLG=""
for c in /sys/class/gpio/gpiochip*; do
	case "$(cat $c/label 2>/dev/null)" in *pmic@2:gpio*) POLG=$(($(cat $c/base) + 7)) ;; esac
done

say() { echo "<5>cityman-usb: $*" > /dev/kmsg; }
uptime_s() { read up _ < /proc/uptime; up=${up%.*}; }
kids() { for c in $(pgrep -P $1); do echo $c; kids $c; done; }
# A USB host on VBUS: the charger sees one (SDP/CDP), not a wall charger (DCP). This phone's D+/D-
# are dead, so the charger's detection can end in "other", which the battery driver reports as DCP
# (#38, 20 Dec 10:40: on the PC's port, adb for a few seconds, then no USB, no wakelock and no
# fall-back). So in a VBUS session where the gadget was configured and the dwc3 core took 8 or more
# interrupts (a host enumerating it; a wall charger never does, and a stale "configured" brings no
# interrupts) the port counts as a host until VBUS goes away, whatever the detection said.
hostseen=0
vbase=0
host_now() {
	host=0
	read -r uon < $U/online 2>/dev/null || uon=""
	if [ "$uon" = 1 ]; then
		read -r utype < $U/usb_type 2>/dev/null || utype=""
		case "$utype" in
		*"[DCP]"*)
			hirq=$(dwc3_irqs)
			read -r hst < $STATE 2>/dev/null || hst=""
			if [ $hostseen = 0 ] && [ "$hst" = configured ] &&
				[ $((${hirq:-0} - vbase)) -ge 8 ]; then
				hostseen=1
				say "a host on a port the charger calls DCP (configured, $((${hirq:-0} - vbase)) dwc3 interrupts)"
			fi
			host=$hostseen ;;
		*) host=1 ;;
		esac
	else
		hostseen=0
		hirq=$(dwc3_irqs)
		vbase=${hirq:-0}
	fi
}

# The dwc3 core's interrupts so far, all CPUs summed
dwc3_irqs() {
	awk '/[ \t]dwc3$/ { s = 0; for (i = 2; i <= NF; i++) if ($i ~ /^[0-9]+$/) s += $i; else break; print s; exit }' $IRQS 2>/dev/null
}

# No system suspend while a host is on VBUS (see above)
held=0
hold() {
	if [ $host = 1 ] && [ $held = 0 ]; then
		echo cityman-usb-host > $WL && held=1 && say "a host on VBUS: wakelock held, no system suspend"
	elif [ $host = 0 ] && [ $held = 1 ]; then
		echo cityman-usb-host > $WUL && held=0 && say "no host on VBUS: wakelock released"
	fi
}

flip() {
	[ -n "$POLG" ] || { echo "no POL gpio"; return; }
	[ -d /sys/class/gpio/gpio$POLG ] || echo $POLG > /sys/class/gpio/export
	read -r pv < /sys/class/gpio/gpio$POLG/value 2>/dev/null || pv=""
	if [ "$pv" = 1 ]; then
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
			# The loop has blocked in the configfs gadget (19 Dec: a cat of g1/UDC in
			# gadget_dev_desc_UDC_show, waiting for the gadget's lock), so whoever holds that lock
			# is stuck too: every blocked task's kernel stack goes to the log. Android's llkd turns
			# the hung-task detector off, which would otherwise have reported it.
			say "every blocked task's kernel stack follows (sysrq w)"
			echo w > $SYSRQ
		fi
		[ $((up - beat)) -lt 60 ] && dumped=0
		if [ "$host" = 1 ] && [ $((up - okt)) -ge 50 ]; then
			fb=$(getprop persist.debug.cityman.usb_fallback_min)
			if [ "${fb:-0}" -gt 0 ] 2>/dev/null && [ $((up - okt)) -ge $((fb * 60)) ]; then
				say "no configured link for $((up - okt)) s with a host on VBUS (the loop ran" \
					"$((up - beat)) s ago): rebooting into the Linux shell"
				sleep 2
				setprop sys.powerctl reboot,bootloader
				sleep 120
			fi
		fi
	done
}

host_now
hold
uptime_s
okt=$up
echo "$up $okt $host" > $HB
read -r susp < $SUSP 2>/dev/null || susp=""
resumed=0
irq0=0
watcher &
say "watching $UDC (POL gpio ${POLG:-none}), watcher $!"
seen=0
last=""
bad=0
wait=30
n=0
tick=0
cfg=$(getprop sys.usb.config)
prev_st=""
prev_fn=""
prev_host=""
while :; do
	sleep 5
	case "$(getprop debug.cityman.usb_rebind)" in
	1) setprop debug.cityman.usb_rebind 0; say "test: re-bind"; rebind; continue ;;
	2) setprop debug.cityman.usb_rebind 0; say "test: $(flip), re-bind"; rebind; continue ;;
	esac
	host_now
	hold
	read -r s < $SUSP 2>/dev/null || s=""
	if [ "$s" != "$susp" ]; then
		susp=$s
		resumed=1
		seen=0
		irq0=$(dwc3_irqs)
		say "resumed from a suspend ($s so far): the gadget was disconnected, so 'configured' counts" \
			"again only once the host enumerates it (dwc3 interrupts from ${irq0:-?})"
	fi
	if [ $resumed = 1 ]; then
		irq=$(dwc3_irqs)
		if [ $((${irq:-0} - ${irq0:-0})) -ge 8 ]; then
			resumed=0
			say "the host enumerated the gadget after the resume ($((irq - irq0)) dwc3 interrupts)"
		fi
	fi
	read -r st < $STATE 2>/dev/null || st=""
	read -r fn < $FN 2>/dev/null || fn=""
	if [ $((tick % 6)) = 0 ] || [ "$st" != "$prev_st" ] || [ "$fn" != "$prev_fn" ] || [ "$host" != "$prev_host" ]; then
		cfg=$(getprop sys.usb.config)
		prev_st=$st
		prev_fn=$fn
		prev_host=$host
	fi
	tick=$((tick + 1))
	[ "$st" = configured ] && [ -n "$fn" ] && [ $resumed = 0 ] && seen=1
	now="'$st', bound to ${fn:-nothing}, host $host, $cfg, configured since the bind $seen, unproven since a resume $resumed"
	[ "$now" != "$last" ] && say "$now"
	last=$now
	good=0
	if [ $host = 0 ] || [ -z "$cfg" ] || [ "$cfg" = none ] ||
		{ [ $resumed = 0 ] && [ -n "$fn" ] && { [ "$st" = configured ] || { [ "$st" = suspended ] && [ $seen = 1 ]; }; }; }; then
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
	say "'$st', bound to ${fn:-nothing}, for ${bad} s with a host on VBUS ($cfg, UDC '$(cat $G)'): ${pol}re-bind $n"
	rebind
	bad=0
	[ $wait -lt 120 ] && wait=$((wait * 2))
done
