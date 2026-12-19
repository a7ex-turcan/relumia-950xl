#!/vendor/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Powers the Wi-Fi chip (#12): loads the MSM8994 QMP PCIe PHY module, so the built-in PCIe
# controller, deferred since the boot, probes: WLAN_EN up, PERST#, link training, bus scan, and
# ath10k_pci (loaded with the other modules) binds the QCA6174 and makes wlan0.
#
# Not before 30 s of uptime. The QCA6174 must have been off (WLAN_EN low) for more than ~13 s
# (24 s is enough) when it is powered, or it trains the PCIe link but never answers on the bus (no
# endpoint, no wlan0) until it has been off that long again; a secondary bus reset does not bring
# it back (Live 19 Dec 2026). WLAN_EN stays high through a reset and the firmware's boot until the
# regulator driver of the first kernel (the Linux shell's, which kexecs this one ~3 s in) drives it
# low ~0.7 s into its boot. Loaded with the other modules at ~11 s, the chip had been off ~14 s.
# Zygote starts at ~26 s and the Wi-Fi service later, so wlan0 is still there before it.
# debug.cityman.wlan_at (seconds of uptime) moves the point, for tests.

AT=$(getprop debug.cityman.wlan_at)
case "$AT" in ''|*[!0-9]*) AT=30;; esac
log() { echo "cityman-wlan: $*" > /dev/kmsg; }

while [ "$(cut -d. -f1 /proc/uptime)" -lt "$AT" ]; do sleep 1; done
log "loading the PCIe PHY at $(cut -d' ' -f1 /proc/uptime) s"
/vendor/bin/modprobe -d /vendor/lib/modules phy-qcom-qmp-pcie-msm8994 || log "modprobe failed: $?"

i=0
while [ $i -lt 20 ] && [ ! -e /sys/class/net/wlan0 ]; do sleep 1; i=$((i + 1)); done
if [ -e /sys/class/net/wlan0 ]; then
	log "wlan0 after $i s"
elif [ -e /sys/bus/pci/devices/0001:01:00.0 ]; then
	log "the endpoint is on the bus, but no wlan0 after $i s"
else
	log "no endpoint on the bus (the chip did not answer)"
fi
