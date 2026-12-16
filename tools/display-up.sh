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
	$M/gpu-sched.ko $M/mdt_loader.ko $M/drm_dp_aux_bus.ko $M/ocmem.ko $M/msm.ko \
	$M/panel-microsoft-cityman.ko $M/rpm_probe.ko /tmp/t/mod | grep -c "md5 ok"
$PY tools/push.py tools/phone/display-up.sh /tmp/t | grep -c "md5 ok"
$PY tools/shell.py "$* sh /tmp/t/display-up.sh"
