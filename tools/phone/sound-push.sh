#!/bin/bash
# PC side of the loudspeaker in the Linux shell (#14): everything adsp-up.sh, apr-up.sh and
# sound-up.sh need, pushed after a boot (a reboot forgets it all). Run from the repository root in
# Git Bash, after session-up.sh, on a kernel with the sound modules (#107+). Then on the phone:
#   cd /tmp/t/rp && sh sound-up.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
P() { MSYS_NO_PATHCONV=1 .venv/Scripts/python tools/push.py "$@" | tail -1; }
M=${MODDIR:-out/day1-efi/modules}   # MODDIR=out/android-kernel/modules for LineageOS's kernel
ADSP="qrtr qrtr-smd qmi_helpers mdt_loader qcom_pil_info qcom_common qcom_sysmon qcom_q6v5 qcom_q6v5_pas"
APR="soundcore snd snd-timer snd-pcm snd-compress snd-soc-core snd-q6dsp-common qcom_pdr_msg pdr_interface apr q6core q6afe q6afe-clocks q6afe-dai q6asm q6asm-dai q6adm q6routing"
CARD="snd-soc-tas2552 snd-soc-qcom-common snd-soc-msm8994"
F=()
for m in $ADSP $APR $CARD; do
	if [ -f "$M/$m.ko" ]; then F+=("$M/$m.ko"); else echo "sound-push: no $m.ko in $M (built in there?)" >&2; fi
done
P "${F[@]}" out/qrtr-lookup tools/phone/adsp-up.sh tools/phone/apr-up.sh tools/phone/sound-up.sh \
	tools/audio/out/tinyplay tools/audio/out/tinycap tools/audio/out/tinymix tools/audio/out/pcmstep \
	out/amp/tone1k.wav /tmp/t/rp
P dumps/w10m/firmware/qcadsp8994.mbn /lib/firmware/cityman
MSYS_NO_PATHCONV=1 .venv/Scripts/python tools/shell.py 'chmod +x /tmp/t/rp/tiny* /tmp/t/rp/pcmstep /tmp/t/rp/qrtr-lookup; ls /tmp/t/rp | wc -l'
