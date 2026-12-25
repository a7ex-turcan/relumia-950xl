#!/system/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Stage / inspect USB-C DisplayPort Alt-Mode + HDMI Audio + Desktop Mode on Lumia 950 XL.
# Run as root on Android via: bash tools/android/root.sh dp-enable.sh
#
# SAFETY:
#   - Sink-only UC120 driver (never enables VBUS source or VCONN; never touches BOOST1_B).
#   - Leaves HD3SS460 untouched in Pin Assignment D (2-lane USB3 + 2-lane DP).

MODDIR=/vendor/lib/modules
load_mod() {
	m="$1"
	n=$(echo "$m" | sed 's/\.ko$//; s/-/_/g')
	grep -q "^${n} " /proc/modules && return 0
	if [ -f "$MODDIR/$m" ]; then
		insmod "$MODDIR/$m" && echo "loaded $m" || echo "WARN: failed $m"
	else
		echo "MISSING: $MODDIR/$m"
	fi
}

echo "=== Loading USB-C DP & HDMI Audio modules ==="
for m in snd-soc-hdmi-codec.ko analogix_dp.ko analogix-anx78xx.ko \
	 roles.ko typec.ko tcpm.ko typec_displayport.ko tcpci_cityman_uc120.ko; do
	load_mod "$m"
done

echo "=== DRM connectors ==="
for c in /sys/class/drm/card*-*; do
	[ -e "$c/status" ] && echo "  $(basename "$c"): status=$(cat "$c/status") enabled=$(cat "$c/enabled")"
done

echo "=== UC120 status ==="
for p in /sys/bus/spi/drivers/cityman-uc120/*/status; do
	[ -e "$p" ] && echo "  $p: $(cat "$p")"
done

echo "=== SurfaceFlinger displays ==="
dumpsys SurfaceFlinger --display-id 2>/dev/null || true
