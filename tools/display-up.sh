#!/bin/bash
# PC side: push the display modules and run tools/phone/display-up.sh (mainline msm DRM on the
# panel, #9). Run tools/session-up.sh first. Extra args go to the phone as env, e.g.
# tools/display-up.sh DRM_DEBUG=0x06
set -e
cd "$(dirname "$0")/.."
export PYTHONIOENCODING=utf-8 MSYS_NO_PATHCONV=1
PY=.venv/Scripts/python
M=out/day1-efi/modules
$PY tools/push.py $M/drm.ko $M/drm_kms_helper.ko $M/drm_display_helper.ko $M/drm_exec.ko \
	$M/gpu-sched.ko $M/mdt_loader.ko $M/drm_dp_aux_bus.ko $M/ocmem.ko \
	$M/analogix_dp.ko $M/analogix-anx78xx.ko $M/msm.ko \
	$M/panel-microsoft-cityman.ko /tmp/t/mod | grep -c "md5 ok"
$PY tools/push.py tools/phone/display-up.sh /tmp/t | grep -c "md5 ok"
# msm asks for the GPU microcode when it binds the GPU, here, not at gpu-up: push it now and
# point the firmware loader at /tmp/t/fw (the directory gpu-up, wifi-up and bt-up use too)
FW=vendor/linux-firmware-adreno/qcom FWPATH=
if [ -f $FW/a420_pm4.fw ]; then
	$PY tools/push.py $FW/a420_pm4.fw $FW/a420_pfp.fw /tmp/t/fw/qcom | grep -c "md5 ok"
	FWPATH="echo -n /tmp/t/fw > /sys/module/firmware_class/parameters/path;"
fi
$PY tools/shell.py "$FWPATH $* sh /tmp/t/display-up.sh"
