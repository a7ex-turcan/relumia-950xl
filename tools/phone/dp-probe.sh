#!/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Live Phase 1 & Phase 2 USB-C DisplayPort Alt-Mode hardware probe for Lumia 950 XL
# (cityman) in the Day-1 RAM-only Linux shell.
#
# SAFETY:
#   - NEVER touches HD3SS460 (EN=1, AMSEL=0, POL=1 -> Pin Assignment D untouched;
#     PC USB 3.0 RNDIS link stays up throughout).
#   - NEVER touches PMI8994 BOOST1_B or PMI8994 GPIO 5 (VBUS source FET).
set -e

STEP="${1:-all}"
chmod +x /tmp/dp/dp-bench

load_mod() {
	m="$1"
	n=$(echo "$m" | sed 's/\.ko$//; s/-/_/g')
	grep -q "^${n} " /proc/modules && return 0
	insmod "/tmp/t/mod/$m"
}

find_i2c_bus() {
	for dev in /sys/bus/i2c/devices/i2c-*; do
		rp=$(readlink -f "$dev" 2>/dev/null || true)
		case "$rp" in
		*f9967000.i2c*)
			echo "${dev##*/i2c-}"
			return 0
			;;
		esac
	done
	return 1
}

find_pmi_base() {
	for chip in /sys/class/gpio/gpiochip*; do
		lbl=$(cat "$chip/label" 2>/dev/null || true)
		case "$lbl" in
		*pmic@2:gpio@c000*)
			cat "$chip/base"
			return 0
			;;
		esac
	done
	return 1
}

if [ "$STEP" = "phase1" ] || [ "$STEP" = "all" ]; then
	echo "=== [Phase 1] Applying DT overlay cityman-usbc-dp-phase12.dtbo ==="
	mkdir -p /lib/firmware/cityman
	cp /tmp/dp/*.dtbo /lib/firmware/cityman/
	if ! grep -q '^dtov ' /proc/modules; then
		insmod /tmp/t/mod/dtov.ko
		echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply
		echo cityman/cityman-usbc-dp-phase12.dtbo > /sys/module/dtov/parameters/apply
	fi

	echo "=== [Phase 1A] Rebinding blsp2_spi4 (gpio53..56 CS0) & probing UC120 ==="
	if [ -e /sys/bus/platform/drivers/spi_qup/f9966000.spi ]; then
		echo f9966000.spi > /sys/bus/platform/drivers/spi_qup/unbind
		sleep 1
		echo f9966000.spi > /sys/bus/platform/drivers/spi_qup/bind
	fi
	for m in usbcore.ko roles.ko typec.ko tcpm.ko tcpci_cityman_uc120.ko; do
		load_mod "$m"
	done
	sleep 1
	for p in /sys/bus/spi/drivers/cityman-uc120/*/status; do
		[ -e "$p" ] && echo "  UC120 ($p): $(cat "$p")"
	done
	dmesg | grep -iE 'uc120|spi_qup|f9966000|dtov' | tail -n 20

	echo "=== [Phase 1B] Powering ANX7816 (DIV_CLK3 + PMI GPIO 6/7) & reading 0x39 ID ==="
	PMI_BASE=$(find_pmi_base)
	I2C_BUS=$(find_i2c_bus)
	echo "  PMI8994 base=$PMI_BASE, blsp2_i2c5=i2c-$I2C_BUS"
	# PMI8994 GPIO 6 = base+5 (PD active-high -> 0 = ON), GPIO 7 = base+6 (RESET_N -> 1 = run)
	G_PD=$((PMI_BASE + 5))
	G_RST=$((PMI_BASE + 6))
	echo "$G_PD" > /sys/class/gpio/export 2>/dev/null || true
	echo "$G_RST" > /sys/class/gpio/export 2>/dev/null || true
	echo out > "/sys/class/gpio/gpio$G_RST/direction"
	echo 0 > "/sys/class/gpio/gpio$G_RST/value"
	echo out > "/sys/class/gpio/gpio$G_PD/direction"
	echo 0 > "/sys/class/gpio/gpio$G_PD/value"
	usleep 25000
	echo 1 > "/sys/class/gpio/gpio$G_RST/value"
	usleep 10000
	/tmp/dp/dp-bench anx-id "$I2C_BUS" || true
fi

if [ "$STEP" = "phase2" ] || [ "$STEP" = "all" ]; then
	echo "=== [Phase 2] Loading ICC + DRM/MSM + 20nm HDMI PHY/PLL + MDP5 INTF3 ==="
	for m in icc-smd-rpm.ko qnoc-msm8994.ko \
		 drm.ko drm_kms_helper.ko drm_display_helper.ko drm_exec.ko \
		 gpu-sched.ko mdt_loader.ko drm_dp_aux_bus.ko ocmem.ko msm.ko \
		 panel-microsoft-cityman.ko; do
		load_mod "$m"
	done
	sleep 2
	dmesg | grep -iE 'hdmi|fd9a|mdp5|msm_drm' | tail -n 30
	echo "=== DRM connectors ==="
	for c in /sys/class/drm/card*-*; do
		[ -e "$c/status" ] && echo "  $(basename "$c"): status=$(cat "$c/status") enabled=$(cat "$c/enabled")"
	done
	I2C_BUS=$(find_i2c_bus)
	echo "=== Live 1920x1080@60 (148.5 MHz) HDMI scanout -> ANX7816 RX_P0 0x14 ==="
	/tmp/dp/dp-bench hdmi-scanout "$I2C_BUS" || true
	echo "=== Post-scanout dmesg & clk_summary ==="
	dmesg | grep -iE 'hdmi|fd9a|20nm|pll' | tail -n 20
	grep -iE 'hdmi|extp|div_clk3' /sys/kernel/debug/clk/clk_summary 2>/dev/null || true
fi
