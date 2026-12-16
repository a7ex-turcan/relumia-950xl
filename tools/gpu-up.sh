#!/bin/bash
# PC side: push the Adreno microcode, gltest and (ALP=1, first time after each boot) the
# Alpine+Mesa chroot, then run tools/phone/gpu-up.sh (#9). Run tools/display-up.sh first.
# Extra args go to the phone as env, e.g. tools/gpu-up.sh NOGL=1, ALP=1 tools/gpu-up.sh FRAMES=300
set -e
cd "$(dirname "$0")/.."
# 16 Dec: the GPU's first memory fetch resets the phone (its SMMU, ACPI MMU3, is closed to the OS;
# docs/log.md). Pushing the microcode makes msm power the GPU up at the next open of a DRM file.
[ "${I_KNOW_IT_RESETS:-0}" = 1 ] || { echo "the GPU resets the phone until #9's SMMU is solved: I_KNOW_IT_RESETS=1 to try"; exit 1; }
export PYTHONIOENCODING=utf-8 MSYS_NO_PATHCONV=1
PY=.venv/Scripts/python
FW=vendor/linux-firmware-adreno/qcom
A=vendor/alpine-mesa
$PY tools/push.py $FW/a420_pm4.fw $FW/a420_pfp.fw /tmp/t/fw/qcom | grep -c "md5 ok"
$PY tools/push.py tools/phone/gpu-up.sh /tmp/t | grep -c "md5 ok"
if [ "${ALP:-0}" = 1 ]; then
	$PY tools/push.py $A/alpine-mesa-arm64.tar.gz /tmp | grep -c "md5 ok"
	$PY tools/shell.py "mkdir -p /tmp/alp && tar -xzf /tmp/alpine-mesa-arm64.tar.gz -C /tmp/alp && rm /tmp/alpine-mesa-arm64.tar.gz && du -sh /tmp/alp"
	$PY tools/push.py $A/gltest /tmp/alp/usr/local/bin | grep -c "md5 ok"
	$PY tools/shell.py "chmod 755 /tmp/alp/usr/local/bin/gltest"
fi
$PY tools/shell.py "$* sh /tmp/t/gpu-up.sh"
