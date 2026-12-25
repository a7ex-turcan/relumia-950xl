#!/vendor/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# The loudspeaker (#14): boots the ADSP (qcom_q6v5_pas, Windows' qcadsp8994.mbn from
# /vendor/firmware/cityman), loads its audio services (APR, q6afe, q6asm, q6adm) and the card
# (snd-soc-msm8994 with the TAS2553 amplifier), then routes MultiMedia1, PCM device 0 (the device
# Lineage's mainline audio HAL plays the speaker on: card 0, hw:0,0), to the quaternary MI2S port
# and the amp. The DT nodes are the boot DT's (cityman-audio.dtsi). Started at post-fs; the card is
# up ~10 s later, and the HAL waits up to 30 s for it (vendor.audio.mainline.wait_for_cards_ms).
# The HAL must leave the mixer alone (vendor.audio.mainline.mixer.init=false, device.mk): its
# default "unmute everything, volumes to 100 %" set the amp to +24 dB and routed MultiMedia1 to
# ports this ADSP does not have, so every stream failed to start (19 Dec).
#
# A guard, because a TrustZone reset in a boot that always runs this would be a reset loop
# (LineageOS is the default boot entry): /metadata/cityman/audio-state says "trying" from the start
# of the bring-up until 90 s after the card came up ("ok"). A boot that finds "trying" left over
# skips the audio once ("skipped"), so the next boot is reachable over USB. An audio-off file next
# to it turns the audio off for good (rm it to turn it back on).
#
# The amp's gain stays low (8 of 0-31; the Linux shell's level): no speaker protection runs yet
# (Windows' runs on the ADSP with the amp's I/V sense, MSHW1019). Android's volume is digital.

D=/metadata/cityman
G=$D/audio-state
log() { echo "cityman-audio: $*" > /dev/kmsg; }

if [ -e $D/audio-off ]; then
	log "off ($D/audio-off)"
	exit 0
fi
if [ "$(cat $G 2>/dev/null)" = trying ]; then
	echo skipped > $G
	sync
	log "the last boot did not finish the audio bring-up: no audio in this one"
	exit 0
fi
echo trying > $G
sync

# The ADSP boots as soon as qcom_q6v5_pas binds; APR binds to its channel when the ADSP opens it,
# the q6 drivers to APR's services, SLIMbus NGD + WCD9330 codec to the LPASS SLIMbus controller,
# and the card waits (probe deferral) for all of them. QRTR first: without it qcom_q6v5_pas's
# probe fails ("failed to initialize qmi handle", sysmon), and twice in Android the retry that
# booted the ADSP afterwards reset the phone (19 Dec); with qrtr loaded first the ADSP boots on
# the first probe, as it always has in the Linux shell.
for m in qrtr qrtr-smd qcom_q6v5_pas apr q6core q6afe q6afe-dai q6asm q6asm-dai q6adm q6routing q6voice \
	clk-spmi-pmic-div slimbus regmap-slimbus slim-qcom-ngd-ctrl \
	snd-soc-wcd9330 snd-soc-tas2552 snd-soc-hdmi-codec snd-soc-msm8994; do
	/vendor/bin/modprobe -d /vendor/lib/modules $m || log "modprobe $m failed: $?"
done

i=0
while [ $i -lt 60 ] && ! grep -q "Lumia" /proc/asound/cards 2>/dev/null; do
	sleep 0.5
	i=$((i + 1))
done
if ! grep -q "Lumia" /proc/asound/cards 2>/dev/null; then
	log "no sound card after 30 s (ADSP: $(cat /sys/class/remoteproc/remoteproc0/state 2>/dev/null))"
	echo nocard > $G
	exit 1
fi
C=$(grep -m1 "Lumia" /proc/asound/cards | cut -c1-3 | tr -d ' ')
for n in 1 2 3 4 5 6 7 8 9 10; do [ -e /dev/snd/controlC$C ] && break; sleep 0.2; done
# Safe defaults before the audio HAL opens the UCM2 profile (also usable directly with tinyplay/tinycap)
/vendor/bin/tinymix -D $C "QUAT_MI2S_RX Audio Mixer MultiMedia1" 1 || log "spk route failed"
/vendor/bin/tinymix -D $C "Speaker Driver Playback Volume" 8 || log "spk gain failed"
/vendor/bin/tinymix -D $C "SLIMBUS_0_RX Audio Mixer MultiMedia2" 1 || log "wcd rx route failed"
/vendor/bin/tinymix -D $C "MultiMedia3 Mixer SLIMBUS_0_TX" 1 || log "wcd tx route failed"
/vendor/bin/tinymix -D $C "RX1 Digital Volume" 84 || true
/vendor/bin/tinymix -D $C "RX2 Digital Volume" 84 || true
/vendor/bin/tinymix -D $C "EAR PA Gain" 5 || true
/vendor/bin/tinymix -D $C "HPHL Volume" 16 || true
/vendor/bin/tinymix -D $C "HPHR Volume" 16 || true
/vendor/bin/tinymix -D $C "DEC1 MUX" DMIC1 || true
/vendor/bin/tinymix -D $C "DEC3 MUX" DMIC3 || true
/vendor/bin/tinymix -D $C "DEC1 Volume" 96 || true
/vendor/bin/tinymix -D $C "DEC3 Volume" 96 || true
/vendor/bin/tinymix -D $C "SLIM TX1 MUX" DEC1 || true
/vendor/bin/tinymix -D $C "SLIM TX3 MUX" DEC3 || true
/vendor/bin/tinymix -D $C "AIF1_CAP Mixer SLIM TX1" 1 || true
/vendor/bin/tinymix -D $C "AIF1_CAP Mixer SLIM TX3" 1 || true
log "card $C up at $(cut -d' ' -f1 /proc/uptime) s; audio HAL $(getprop init.svc.vendor.audio-hal-aidl)"

# The HAL looks for its cards when it starts and waits 30 s for them: when it started more than
# 25 s before the card came up, it has gone on without it, so restart it (audioserver follows)
H=$(getprop ro.boottime.vendor.audio-hal-aidl)
if [ -n "$H" ] && [ "$(getprop init.svc.vendor.audio-hal-aidl)" = running ]; then
	H=$(( ${H%?????????} + 0 ))
	U=$(cut -d. -f1 /proc/uptime)
	if [ $((U - H)) -gt 25 ]; then
		log "the audio HAL started at $H s, before the card: restarting it"
		setprop ctl.restart vendor.audio-hal-aidl
	fi
fi

sleep 90
echo ok > $G
sync
