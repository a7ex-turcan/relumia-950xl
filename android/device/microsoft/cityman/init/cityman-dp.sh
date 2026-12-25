#!/vendor/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Opt-in USB-C DisplayPort Alt-Mode bring-up for external monitors (#20):
#   setprop persist.debug.cityman.dp 1   -> load TCPM + typec_displayport + UC120
#   setprop persist.debug.cityman.dp 0   -> unload UC120 (leaves PC USB3 untouched)
#
# Default is OFF so remote PC USB 3.0 ADB sessions stay untouched. Crash-loop
# guard in /metadata/cityman/dp-state ("trying" -> "ok" after 30 s) and permanent
# kill switch /metadata/cityman/dp-off.

D=/metadata/cityman
G=$D/dp-state
log() { echo "cityman-dp: $*" > /dev/kmsg; }

if [ "${1:-start}" = stop ]; then
	if [ -d /sys/module/tcpci_cityman_uc120 ]; then
		rmmod tcpci_cityman_uc120 2>/dev/null || log "rmmod tcpci_cityman_uc120 failed: $?"
	fi
	log "USB-C DP Alt-Mode stopped"
	exit 0
fi

if [ -e $D/dp-off ]; then
	log "off ($D/dp-off)"
	exit 0
fi
if [ "$(cat $G 2>/dev/null)" = trying ]; then
	echo skipped > $G
	sync
	log "previous boot did not finish DP bring-up: skipping once"
	exit 0
fi

echo trying > $G
sync

for m in snd-soc-hdmi-codec analogix_dp analogix-anx78xx roles typec tcpm typec_displayport tcpci_cityman_uc120; do
	/vendor/bin/modprobe -d /vendor/lib/modules $m || log "modprobe $m failed: $?"
done

sleep 1
ST=$(cat /sys/bus/spi/devices/spi0.0/status 2>/dev/null || echo "no-uc120")
log "UC120 up: $ST"
case "$ST" in
*orient=CC1*)
	log "NOTE: plug is on CC1 while HD3SS460 is static CC2 (POL=1); flip USB-C plug 180 deg if no video" ;;
esac

# If a USB-PD monitor connects as UFP (waiting for sink DR_Swap), nudge data_role -> host once.
i=0
while [ $i -lt 15 ]; do
	if [ "$(cat /sys/class/typec/port0-partner/supports_usb_power_delivery 2>/dev/null)" = yes ]; then
		DR=$(cat /sys/class/typec/port0/data_role 2>/dev/null || true)
		case "$DR" in
		*"[device]"*)
			log "PD partner attached as [device]; requesting DR_Swap to host for DP Alt-Mode"
			echo host > /sys/class/typec/port0/data_role 2>/dev/null || true
			break ;;
		*"[host]"*)
			log "PD partner already in [host] role"
			break ;;
		esac
	fi
	sleep 1
	i=$((i + 1))
done

sleep 20
echo ok > $G
sync
