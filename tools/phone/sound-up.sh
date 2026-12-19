#!/bin/sh
# The loudspeaker (#14) in the Linux shell, RAM-only, from a fresh boot of a kernel with the sound
# modules (#107+):
#   1. adsp-up.sh: the ADSP
#   2. apr-up.sh: the qdsp6 modules
#   3. the amplifier (snd-soc-tas2552) and the card (snd-soc-msm8994, patch 0401)
#   4. the routing: MultiMedia1 to QUATERNARY_MI2S_RX, the amp's gain low
# The nodes are in the boot DT (cityman-audio.dtsi, EFIESP's DTB since 19 Dec 21:00).
# PC side first: adsp-up.sh's and apr-up.sh's pushes, plus
#   push.py out/day1-efi/modules/{snd-soc-tas2552,snd-soc-qcom-common,snd-soc-msm8994}.ko
#           tools/phone/sound-up.sh /tmp/t/rp
#   push.py tools/audio/out/{tinyplay,tinycap,tinymix,tinypcminfo} /tmp/t/rp
# Then: ./tinyplay <48 kHz 16-bit stereo wav> -D <card> -d 0
cd /tmp/t/rp || exit 1
die() { echo "sound-up: $*"; exit 1; }
[ -d /proc/device-tree/sound ] || die "no sound node in the boot DT (EFIESP's DTB older than 19 Dec 21:00?)"
grep -q "^qcom_q6v5_pas " /proc/modules || { sh adsp-up.sh > /tmp/adsp-up.log 2>&1 || die "adsp-up failed: $(tail -2 /tmp/adsp-up.log)"; }
# the ADSP's APR channel appears a few seconds after the ADSP boots
for i in $(seq 1 20); do ls /sys/bus/rpmsg/devices 2>/dev/null | grep -q apr_audio_svc && break; sleep 1; done
sh apr-up.sh > /tmp/apr-up.log 2>&1
grep -q "^q6routing " /proc/modules || die "qdsp6 not loaded: $(tail -3 /tmp/apr-up.log)"
for m in snd-soc-tas2552 snd-soc-qcom-common snd-soc-msm8994; do
	grep -q "^$(echo $m | tr - _) " /proc/modules || insmod $m.ko || die "$m"
done
for i in $(seq 1 20); do grep -q "Lumia" /proc/asound/cards 2>/dev/null && break; sleep 0.5; done
cat /proc/asound/cards
C=$(grep -m1 "Lumia" /proc/asound/cards | awk '{print $1}')
[ -n "$C" ] || die "no card: $(dmesg | grep -iE 'msm8994|tas2552|asoc|q6' | tail -5)"
./tinymix -D $C set "QUAT_MI2S_RX Audio Mixer MultiMedia1" 1
./tinymix -D $C set "Speaker Driver Playback Volume" ${GAIN:-8}
echo "card $C ready: ./tinyplay <wav> -D $C -d 0 (MultiMedia1)"
