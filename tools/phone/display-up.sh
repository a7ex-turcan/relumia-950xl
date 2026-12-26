#!/bin/sh
# Take the display over from UEFI with mainline msm DRM (#9), BusyBox sh. Safe to run again.
# Order matters:
#  1. drm + helpers
#  2. ocmem (the GPU's GMEM; msm waits for it), then msm (MDP5 + bonded DSI +
#     20nm DSI PLL + the Adreno 430). The display and the GPU each run behind their own SMMU
#     (patches 0035/0036), so msm needs no VRAM carveout. Its runtime PM really powers MDSS
#     down and up (patches 0023/0024 make that safe here). The GPU powers up only once its
#     microcode can be found: tools/phone/gpu-up.sh.
#  3. panel-microsoft-cityman: binds msm; fbcon moves from efifb to the msm framebuffer
# Expects the modules in /tmp/t/mod (tools/display-up.sh pushes them). DRM_DEBUG=0x06 for logs.
M=/tmp/t/mod
grep -q '^panel_microsoft_cityman ' /proc/modules && { echo "display already up"; exit 0; }
for m in drm drm_kms_helper drm_display_helper drm_exec gpu-sched mdt_loader drm_dp_aux_bus; do
	n=$(echo $m | tr - _)
	grep -q "^$n " /proc/modules && continue
	if [ $m = drm ]; then insmod $M/drm.ko debug=${DRM_DEBUG:-0} || exit 1
	else insmod $M/$m.ko || exit 1; fi
done
grep -q '^ocmem ' /proc/modules || insmod $M/ocmem.ko || exit 1
grep -q '^analogix_dp ' /proc/modules || [ ! -f $M/analogix_dp.ko ] || insmod $M/analogix_dp.ko || exit 1
grep -q '^analogix_anx78xx ' /proc/modules || [ ! -f $M/analogix-anx78xx.ko ] || insmod $M/analogix-anx78xx.ko || exit 1
grep -q '^msm ' /proc/modules || insmod $M/msm.ko || exit 1
insmod $M/panel-microsoft-cityman.ko || exit 1
sleep 2
for c in /sys/class/drm/card*-DSI-*; do echo "$(basename $c): $(cat $c/status), $(cat $c/modes)"; done
echo "backlight $(cat /sys/class/backlight/cityman-panel/brightness)/255"
