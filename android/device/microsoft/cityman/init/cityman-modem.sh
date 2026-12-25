#!/vendor/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Boots the MSM8994 Modem Subsystem (MSS) in safe RAM-only EFS mode for hardware GPS/GNSS
# (QMI_LOC v2, service 16, #18):
# - Strictly copies MODEM_FS1/2/G/C read-only into tmpfs /dev/efs and runs cityman-rmtfs on those
#   RAM copies: eMMC MODEM_FS* partitions are NEVER written.
# - Waits for uptime >= 25 s and battery >= 3650 mV so MSS boot never stacks on early boot/ADSP
#   draw or trips UVLO on a sagging cell.
# - Crash-loop guard in /metadata/cityman/modem-state ("trying" -> "ok" after 60 s; skips once on
#   a prior failed boot; /metadata/cityman/modem-off disables permanently).
# - Opens DATA5_CNTL via DPM and transitions MSS from boot mode 5 ("shutting down") to mode 1
#   ("low power": cellular TX/RX off, GNSS engine active without a SIM).

# - Opt-in via persist.debug.cityman.modem=1 so MSS stays off at idle unless GPS/modem is wanted.
# - Spawns cityman-rmtfs via its own init service (vendor.cityman.rmtfs=1) so init's oneshot
#   cleanup never SIGKILLs rmtfs after this script exits.

D=/metadata/cityman
G=$D/modem-state
EFS=/dev/efs
BYNAME=/dev/block/platform/soc@0/f9824900.mmc/by-name
log() { echo "cityman-modem: $*" > /dev/kmsg; }

find_mss_rproc() {
	for r in /sys/class/remoteproc/remoteproc*; do
		case "$(readlink -f "$r/device" 2>/dev/null)" in
		*fc880000*) echo "$r"; return 0 ;;
		esac
	done
	return 1
}

if [ "${1:-start}" = stop ]; then
	# 1. Tell Radio HAL to disconnect QMUX & stop active WDS calls first
	setprop vendor.cityman.modem.ready 0
	sleep 0.5
	# 2. Tear down rmnet_ipa0 (suspends IPA Pipe 5 + HOLB drop + terminates BAM DMA)
	if [ -d /sys/class/net/rmnet_ipa0 ]; then
		ip link set rmnet_ipa0 down 2>/dev/null || ifconfig rmnet_ipa0 down 2>/dev/null || true
	fi
	# 3. Close DPM hardware data port cleanly while MSS is still running
	/vendor/bin/cityman-ipa-init close >/dev/null 2>&1 || true
	# 4. Unload qcom_ipa_v2 BEFORE stopping MSS (releases BAM pipes while IPA clock is on)
	if [ -d /sys/module/qcom_ipa_v2 ]; then
		rmmod qcom_ipa_v2 2>/dev/null || log "rmmod qcom_ipa_v2 failed: $?"
	fi
	# 5. Stop MSS remoteproc & cityman_rmtfs
	R=$(find_mss_rproc || true)
	if [ -n "$R" ] && [ "$(cat "$R/state" 2>/dev/null)" = running ]; then
		log "stopping MSS ($R)"
		echo stop > "$R/state" 2>/dev/null || log "MSS stop write failed"
	fi
	setprop vendor.cityman.rmtfs 0
	exit 0
fi

if [ -e $D/modem-off ]; then
	log "off ($D/modem-off)"
	exit 0
fi
if [ "$(cat $G 2>/dev/null)" = trying ]; then
	echo skipped > $G
	sync
	log "previous boot did not finish modem bring-up: skipping once"
	exit 0
fi

# Wait until uptime >= 25 s so ADSP, display, GPU, and early init finish first.
while [ "$(cut -d. -f1 /proc/uptime)" -lt 25 ]; do
	sleep 2
done

# Battery voltage safety gate (>= 3650 mV).
VBAT=$(cat /sys/class/power_supply/battery/voltage_now 2>/dev/null || cat /sys/class/power_supply/qcom-pmi8994-fg/voltage_now 2>/dev/null || echo 0)
if [ "$VBAT" -gt 0 ] && [ "$VBAT" -lt 3650000 ]; then
	log "battery voltage too low ($((VBAT / 1000)) mV < 3650 mV); deferring MSS boot"
	exit 0
fi

echo trying > $G
sync

for m in qrtr qrtr-smd qmi_helpers mdt_loader qcom_pil_info qcom_common qcom_sysmon \
	qcom_q6v5 rmtfs_mem wwan rpmsg_wwan_ctrl qcom_q6v5_mss; do
	/vendor/bin/modprobe -d /vendor/lib/modules $m || log "modprobe $m failed: $?"
done

i=0
while [ $i -lt 20 ] && [ ! -e /dev/qcom_rmtfs_mem1 ]; do
	sleep 0.5
	i=$((i + 1))
done
if [ ! -e /dev/qcom_rmtfs_mem1 ]; then
	log "no /dev/qcom_rmtfs_mem1 after 10 s"
	echo normtfs > $G
	sync
	exit 1
fi

mkdir -p $EFS
chmod 0700 $EFS
for pair in MODEM_FS1:modem_fs1 MODEM_FS2:modem_fs2 MODEM_FSG:modem_fsg MODEM_FSC:modem_fsc; do
	part=${pair%%:*}
	out=${pair##*:}
	src="$BYNAME/$part"
	if [ -e "$src" ] && [ ! -s "$EFS/$out" ]; then
		dd if="$src" of="$EFS/$out" bs=65536 2>/dev/null || log "copy $part failed"
	fi
done

setprop vendor.cityman.rmtfs 1
i=0
while [ $i -lt 10 ] && ! pidof cityman-rmtfs >/dev/null 2>&1; do
	sleep 0.5
	i=$((i + 1))
done
if ! pidof cityman-rmtfs >/dev/null 2>&1; then
	log "cityman-rmtfs failed to start"
	echo rmtfs_fail > $G
	sync
	exit 1
fi

R=$(find_mss_rproc || true)
if [ -z "$R" ]; then
	log "no MSS remoteproc@fc880000 found"
	echo norproc > $G
	sync
	exit 1
fi

if [ "$(cat "$R/state" 2>/dev/null)" != running ]; then
	log "starting MSS ($R) at $(cut -d' ' -f1 /proc/uptime) s (vbat=$((VBAT / 1000)) mV)"
	echo start > "$R/state" 2>/dev/null || log "MSS start write failed"
fi

i=0
while [ $i -lt 30 ] && [ "$(cat "$R/state" 2>/dev/null)" != running ]; do
	sleep 0.5
	i=$((i + 1))
done
if [ "$(cat "$R/state" 2>/dev/null)" != running ]; then
	log "MSS failed to reach running (state=$(cat "$R/state" 2>/dev/null))"
	echo boot_fail > $G
	sync
	exit 1
fi

# Open DATA5_CNTL via QMI Data Port Mapper and set DMS mode 1 (low power: RF off, GNSS active).
sleep 2
/vendor/bin/cityman-qmi-peek dpm DATA5_CNTL >/dev/null 2>&1 || log "dpm DATA5_CNTL failed"
i=0
while [ $i -lt 20 ] && [ ! -e /dev/wwan0qmi0 ]; do
	sleep 0.5
	i=$((i + 1))
done
if [ -e /dev/wwan0qmi0 ]; then
	chown radio:radio /dev/wwan0qmi0 2>/dev/null || true
	chmod 0660 /dev/wwan0qmi0 2>/dev/null || true
	/vendor/bin/cityman-qmi-peek -d /dev/wwan0qmi0 lowpower >/dev/null 2>&1 || log "DMS lowpower failed"
	log "MSS running in low-power mode (GNSS QMI_LOC + QMUX ready) at $(cut -d' ' -f1 /proc/uptime) s"
else
	log "MSS running (no /dev/wwan0qmi0 yet; GNSS QMI_LOC over QRTR active)"
fi

# Bring up MSM8994 IPA v2.0 data-plane (rmnet_ipa0) + QMI_IPA/QMI_DPM handshake (#18)
if /vendor/bin/modprobe -d /vendor/lib/modules qcom_ipa_v2; then
	i=0
	while [ $i -lt 10 ] && [ ! -d /sys/class/net/rmnet_ipa0 ]; do
		sleep 0.2
		i=$((i + 1))
	done
	if [ -d /sys/class/net/rmnet_ipa0 ]; then
		IPA_OUT=$(/vendor/bin/cityman-ipa-init init 2>&1) || true
		log "IPA v2.0 ready: $IPA_OUT"
	else
		log "qcom_ipa_v2 loaded but rmnet_ipa0 missing"
	fi
else
	log "modprobe qcom_ipa_v2 failed: $? (continuing without packet data)"
fi

setprop vendor.cityman.modem.ready 1
sleep 60
echo ok > $G
sync
