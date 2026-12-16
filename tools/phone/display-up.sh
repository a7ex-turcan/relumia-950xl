#!/bin/sh
# Take the display over from UEFI with mainline msm DRM (#9), BusyBox sh. Safe to run again.
# Order matters:
#  1. drm + helpers
#  2. mdss_hold: holds the MDSS clocks/GDSC UEFI left on, because msm's runtime suspends hang
#     this board when they really switch them off (docs/log.md, 16 Dec). Bring-up scaffolding.
#  3. msm (MDP5 + bonded DSI + 20nm DSI PLL), VRAM carveout from CMA (no IOMMU driver)
#  4. panel-microsoft-cityman: binds msm; fbcon moves from efifb to the msm framebuffer
# Expects the modules in /tmp/t/mod (tools/display-up.sh pushes them). DRM_DEBUG=0x06 for logs.
M=/tmp/t/mod
grep -q '^panel_microsoft_cityman ' /proc/modules && { echo "display already up"; exit 0; }
for m in drm drm_kms_helper drm_display_helper drm_exec gpu-sched mdt_loader drm_dp_aux_bus; do
	n=$(echo $m | tr - _)
	grep -q "^$n " /proc/modules && continue
	if [ $m = drm ]; then insmod $M/drm.ko debug=${DRM_DEBUG:-0} || exit 1
	else insmod $M/$m.ko || exit 1; fi
done
grep -q '^mdss_hold ' /proc/modules || insmod $M/mdss_hold.ko || exit 1
grep -q '^msm ' /proc/modules || insmod $M/msm.ko vram=${VRAM:-64M} || exit 1
insmod $M/panel-microsoft-cityman.ko || exit 1
sleep 2
for c in /sys/class/drm/card*-DSI-*; do echo "$(basename $c): $(cat $c/status), $(cat $c/modes)"; done
echo "backlight $(cat /sys/class/backlight/cityman-panel/brightness)/255"
