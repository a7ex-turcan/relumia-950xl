#!/bin/sh
# Take the display over from UEFI with mainline msm DRM (#9), BusyBox sh. Safe to run again.
# Order matters:
#  1. drm + helpers
#  2. the VDD_GFX vote, ocmem (the GPU's GMEM; msm waits for it), then msm (MDP5 + bonded DSI +
#     20nm DSI PLL + the Adreno 430). The GPU runs behind its own SMMU (patch 0035), but the
#     display has no IOMMU yet, so msm still takes every buffer from a VRAM carveout in CMA
#     (allow_vram_carveout=1 is left over from before the GPU's SMMU). Its runtime PM really
#     powers MDSS down and up (patches 0023/0024 make that safe here). The GPU powers up only
#     once its microcode can be found: tools/phone/gpu-up.sh.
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
# msm attaches the GPU's SMMU at bind, which powers up the GX domain: VDD_GFX (PMI8994 S2, the
# RPM's) must be on first. Nothing in the kernel votes it yet: nominal corner by hand, corner
# and enable only (an RPM voltage request for S2 resets the phone). rpm_probe always fails its
# init on purpose, after sending. VOTE=0 skips it (S2 is on at boot anyway).
if [ "${VOTE:-1}" = 1 ] && [ -f $M/rpm_probe.ko ] && ! grep -q '^msm ' /proc/modules; then
	insmod $M/rpm_probe.ko s2_corn=4 s2_en=1 2>/dev/null
fi
grep -q '^ocmem ' /proc/modules || insmod $M/ocmem.ko || exit 1
grep -q '^msm ' /proc/modules || insmod $M/msm.ko vram=${VRAM:-64M} allow_vram_carveout=1 || exit 1
insmod $M/panel-microsoft-cityman.ko || exit 1
sleep 2
for c in /sys/class/drm/card*-DSI-*; do echo "$(basename $c): $(cat $c/status), $(cat $c/modes)"; done
echo "backlight $(cat /sys/class/backlight/cityman-panel/brightness)/255"
